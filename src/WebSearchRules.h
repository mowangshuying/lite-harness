#ifndef WEBSEARCHRULES_H
#define WEBSEARCHRULES_H

// WebSearchRules.h - pure judgment single source for the web_search tool (network batch).
//
// Same split as WebRules.h: the IO side (WebSearcher.cpp) links Qt6::Network and cannot
// enter the QtCore-only test target, so everything that decides what the model ends up
// reading lives here where tst_websearchrules pins it. Zero IO by construction - no
// sockets, no QSettings reads; the three config values arrive as plain strings from the
// caller (AgentConst::webSearch*Value() at the wiring site), which keeps this header a
// pure function of its arguments.
//
// Provider abstraction: one search, three backends, one uniform result shape.
//   brave   - GET api.search.brave.com/res/v1/web/search, token header, web.results[]
//   tavily  - POST api.tavily.com/search, bearer header, JSON body, results[].content
//   searxng - GET <user endpoint>/search?format=json, results[].content (flat shape)
// Brave and SearXNG are GETs; Tavily is the only POST, so the engine takes a method flag.
//
// Fail-closed philosophy (same as the McpManager default policy): an unconfigured or
// half-configured search never sends a request. The model reads "Error: web_search is not
// configured: ..." and can tell the user what to set; a success-shaped zero-result answer
// for a missing API key would be a lie the user pays for in trust.
//
// Registered deviation from WebRules: the endpoint is USER configuration, not model input,
// so the literal-IP SSRF guard deliberately does not apply - a self-hosted SearXNG on the
// LAN is half the reason that backend exists. The model only controls the query, which is
// URL-encoded into a single parameter (or a JSON body field), so it cannot escape into the
// host or a second parameter. 3xx responses are not followed at all: an API endpoint that
// redirects is folded by the non-2xx branch instead of re-running a redirect gauntlet.
//
// Every failure string starts with "Error: " - that prefix is how RecoveryRules::
// isToolFailureText recognises a failed call (red card, model-visible failure). Tool
// output is C-class (history.json wire format), so none of this is wrapped in tr().

#include "AgentConstants.h"
#include "WebRules.h" // WebRules::clampToBudget (same character-budget domain as web_fetch)

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>
#include <QUrlQuery>
#include <QVector>

namespace WebSearchRules {

// ---------------------------------------------------------------------------
// Provider identity
// ---------------------------------------------------------------------------

enum class Provider
{
    Brave,
    Tavily,
    SearXng,
    Unknown
};

inline Provider providerForName(const QString &name)
{
    const QString key = name.trimmed().toLower();
    if (key == QLatin1String("brave"))
        return Provider::Brave;
    if (key == QLatin1String("tavily"))
        return Provider::Tavily;
    if (key == QLatin1String("searxng"))
        return Provider::SearXng;
    return Provider::Unknown;
}

inline QString providerName(Provider provider)
{
    switch (provider) {
    case Provider::Brave: return QStringLiteral("brave");
    case Provider::Tavily: return QStringLiteral("tavily");
    case Provider::SearXng: return QStringLiteral("searxng");
    case Provider::Unknown: break;
    }
    return QStringLiteral("unknown");
}

// ---------------------------------------------------------------------------
// Displayable failure strings (single source for the IO side and for the tests)
// ---------------------------------------------------------------------------

inline QString notConfiguredText(const QString &clause)
{
    return QStringLiteral("Error: web_search is not configured: ") + clause
           + QStringLiteral(". Set webSearchProvider (brave, tavily or searxng) plus "
                            "webSearchApiKey or webSearchEndpoint in config.json, then retry");
}

inline QString queryProblemText()
{
    return QStringLiteral("Error: web_search needs a non-empty query");
}

inline QString networkFailureText(const QString &reason)
{
    return QStringLiteral("Error: web_search could not reach the search endpoint: ") + reason;
}

inline QString timeoutText()
{
    return QStringLiteral("Error: web_search timed out after %1 ms and was aborted")
        .arg(AgentConst::kWebTimeoutMs);
}

inline QString httpStatusText(int status)
{
    return QStringLiteral("Error: web_search got HTTP %1 from the search endpoint (the body "
                          "is not parsed; redirects are not followed)")
        .arg(status);
}

inline QString badResponseText(const QString &clause)
{
    return QStringLiteral("Error: web_search could not read the endpoint response: ") + clause;
}

// ---------------------------------------------------------------------------
// Configuration gate (fail-closed; pure judgment over the three stored values)
// ---------------------------------------------------------------------------

// Empty return means configured; otherwise the return value is the clause handed to
// notConfiguredText. brave/tavily need the API key (endpoint optional - the official
// default applies); searxng needs the endpoint (no sensible default exists) and refuses
// scheme-less addresses instead of guessing http or https on the user's behalf.
inline QString configurationProblem(const QString &providerStored, const QString &endpoint,
                                    const QString &apiKey)
{
    if (providerStored.trimmed().isEmpty())
        return QStringLiteral("webSearchProvider is empty (expected brave, tavily or searxng)");

    const Provider provider = providerForName(providerStored);
    if (provider == Provider::Unknown)
        return QStringLiteral("webSearchProvider \"%1\" is not one of brave/tavily/searxng")
            .arg(providerStored.trimmed());

    if (provider == Provider::SearXng) {
        const QString trimmed = endpoint.trimmed();
        if (trimmed.isEmpty())
            return QStringLiteral("webSearchEndpoint is empty (required for searxng: the base "
                                  "URL of your instance)");
        const QString lower = trimmed.toLower();
        if (!lower.startsWith(QLatin1String("http://")) && !lower.startsWith(QLatin1String("https://")))
            return QStringLiteral("webSearchEndpoint must start with http:// or https://");
        return QString();
    }

    if (apiKey.trimmed().isEmpty())
        return QStringLiteral("webSearchApiKey is empty (required for %1)")
            .arg(providerName(provider));
    return QString();
}

// ---------------------------------------------------------------------------
// Tool arguments
// ---------------------------------------------------------------------------

// The model's max_results argument, clamped. Same shape as WebRules::maxCharsFromArg:
// absent / non-numeric / <= 0 mean "not specified" and fall back to the default (a model
// sending 0 meant nothing by it); out-of-range values are clamped, not rejected.
inline int maxResultsFromArg(const QJsonValue &arg)
{
    if (arg.isDouble()) {
        const int requested = static_cast<int>(arg.toDouble());
        if (requested <= 0)
            return AgentConst::kWebSearchMaxResultsDefault;
        return qBound(1, requested, AgentConst::kWebSearchMaxResultsMax);
    }
    if (arg.isString()) {
        bool ok = false;
        const int requested = arg.toString().trimmed().toInt(&ok);
        if (!ok || requested <= 0)
            return AgentConst::kWebSearchMaxResultsDefault;
        return qBound(1, requested, AgentConst::kWebSearchMaxResultsMax);
    }
    return AgentConst::kWebSearchMaxResultsDefault;
}

// ---------------------------------------------------------------------------
// Request assembly (pure: URL/headers/body, transport-free)
// ---------------------------------------------------------------------------

struct RequestSpec
{
    bool isPost = false;
    QUrl url;
    QList<QPair<QString, QString>> headers;
    QByteArray body;
};

// The SearXNG base URL gains /search unless the user already ended the endpoint with it.
// Trailing slashes are stripped first so "http://host:8888/" and "http://host:8888" land
// on the same URL instead of double-appending the path.
inline QString searxngSearchUrl(const QString &endpoint)
{
    QString base = endpoint.trimmed();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    if (base.endsWith(QLatin1String("/search"), Qt::CaseInsensitive))
        return base;
    return base + QStringLiteral("/search");
}

inline RequestSpec buildRequest(Provider provider, const QString &endpoint, const QString &apiKey,
                                const QString &query, int maxResults)
{
    RequestSpec spec;
    if (provider == Provider::Brave) {
        QUrl url(endpoint.trimmed().isEmpty() ? AgentConst::kWebSearchBraveEndpoint
                                              : endpoint.trimmed());
        QUrlQuery queryItems;
        queryItems.addQueryItem(QStringLiteral("q"), query);
        queryItems.addQueryItem(QStringLiteral("count"), QString::number(maxResults));
        url.setQuery(queryItems);
        spec.url = url;
        spec.headers.append({ QStringLiteral("X-Subscription-Token"), apiKey.trimmed() });
        spec.headers.append({ QStringLiteral("Accept"), QStringLiteral("application/json") });
    } else if (provider == Provider::Tavily) {
        spec.isPost = true;
        spec.url = QUrl(endpoint.trimmed().isEmpty() ? AgentConst::kWebSearchTavilyEndpoint
                                                     : endpoint.trimmed());
        spec.headers.append({ QStringLiteral("Authorization"),
                              QStringLiteral("Bearer ") + apiKey.trimmed() });
        spec.headers.append({ QStringLiteral("Content-Type"), QStringLiteral("application/json") });
        QJsonObject body;
        body.insert(QStringLiteral("query"), query);
        body.insert(QStringLiteral("max_results"), maxResults);
        spec.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
    } else if (provider == Provider::SearXng) {
        QUrl url(searxngSearchUrl(endpoint));
        QUrlQuery queryItems;
        queryItems.addQueryItem(QStringLiteral("q"), query);
        queryItems.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
        url.setQuery(queryItems);
        spec.url = url;
        spec.headers.append({ QStringLiteral("Accept"), QStringLiteral("application/json") });
    }
    return spec;
}

// ---------------------------------------------------------------------------
// Response gates
// ---------------------------------------------------------------------------

// A search API answers in JSON. An HTML answer is a captcha or login page - content the
// parsers must never read, because reading a captcha as "0 results" hides the real
// problem. The text/* family is therefore NOT blanket-accepted: text/html is the most
// common declared type on the open web and exactly the one that must not through; only
// text/plain earns the mislabeled-JSON tolerance. A server that forgets its Content-Type
// gets one sniff: leading '{' or '['.
inline bool bodyLooksLikeJson(const QByteArray &head)
{
    const QByteArray trimmed = head.trimmed();
    return trimmed.startsWith('{') || trimmed.startsWith('[');
}

inline QString responseProblem(const QString &contentType, const QByteArray &body)
{
    const QString main = contentType.trimmed().toLower().section(QLatin1Char(';'), 0, 0).trimmed();
    if (main == QLatin1String("application/json") || main == QLatin1String("text/plain"))
        return QString();
    if (main.isEmpty())
        return bodyLooksLikeJson(body.left(AgentConst::kWebSniffBytes))
                   ? QString()
                   : QStringLiteral("the endpoint declared no content type and the body does "
                                    "not look like JSON");
    return QStringLiteral("the endpoint returned %1 instead of JSON (a captcha or login page "
                          "is the usual cause)")
        .arg(main);
}

// ---------------------------------------------------------------------------
// Response parsing
// ---------------------------------------------------------------------------

struct SearchResult
{
    QString title;
    QString url;
    QString snippet;
};

// One parse entry point per response family. Entries without a URL are skipped rather
// than kept: a result the model cannot follow up with web_fetch is noise that spends
// budget on nothing.
inline QVector<SearchResult> parseBraveResults(const QJsonObject &root)
{
    QVector<SearchResult> out;
    const QJsonArray array = root.value(QLatin1String("web"))
                                 .toObject()
                                 .value(QLatin1String("results"))
                                 .toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject entry = value.toObject();
        SearchResult result;
        result.title = entry.value(QLatin1String("title")).toString().trimmed();
        result.url = entry.value(QLatin1String("url")).toString().trimmed();
        result.snippet = entry.value(QLatin1String("description")).toString().trimmed();
        if (result.url.isEmpty())
            continue;
        out.append(result);
    }
    return out;
}

// Tavily and SearXNG share the flat shape: results[].title/url/content.
inline QVector<SearchResult> parseFlatResults(const QJsonObject &root)
{
    QVector<SearchResult> out;
    const QJsonArray array = root.value(QLatin1String("results")).toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject entry = value.toObject();
        SearchResult result;
        result.title = entry.value(QLatin1String("title")).toString().trimmed();
        result.url = entry.value(QLatin1String("url")).toString().trimmed();
        result.snippet = entry.value(QLatin1String("content")).toString().trimmed();
        if (result.url.isEmpty())
            continue;
        out.append(result);
    }
    return out;
}

// Parse + shape guard in one port. Empty return on ok=true means zero results; ok=false
// carries the clause for badResponseText. The shape guard is what separates a legitimate
// zero-hit answer (the expected container exists, possibly empty) from an error payload
// such as Tavily's {"detail":"..."} that would otherwise read as "searched, found
// nothing" - a success-shaped lie about whether the search worked at all.
inline bool parseResponse(Provider provider, const QByteArray &body, QVector<SearchResult> *out,
                          QString *clause)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (doc.isNull()) {
        if (clause)
            *clause = QStringLiteral("the body is not valid JSON (%1)")
                          .arg(parseError.errorString());
        return false;
    }
    if (!doc.isObject()) {
        if (clause)
            *clause = QStringLiteral("the top level of the response is not a JSON object");
        return false;
    }
    const QJsonObject root = doc.object();

    if (provider == Provider::Brave) {
        const QJsonValue web = root.value(QLatin1String("web"));
        if (!web.isObject()
            || !web.toObject().value(QLatin1String("results")).isArray()) {
            if (clause)
                *clause = QStringLiteral("no web.results array in the response (shape changed "
                                         "or an error payload)");
            return false;
        }
        if (out)
            *out = parseBraveResults(root);
        return true;
    }

    if (!root.value(QLatin1String("results")).isArray()) {
        if (clause)
            *clause = QStringLiteral("no results array in the response (shape changed or an "
                                     "error payload)");
        return false;
    }
    if (out)
        *out = parseFlatResults(root);
    return true;
}

// ---------------------------------------------------------------------------
// Receipt assembly
// ---------------------------------------------------------------------------

// Numbered blocks so the model can cite "result 3" and point web_fetch at a chosen URL.
// requestedMax caps the block count; maxChars drops whole trailing blocks rather than
// cutting mid-snippet. Both caps speak honestly: the Results line counts blocks actually
// present ("Results: 1 (first 1 of 4 results shown)"), and budget omissions get their own
// marker - a receipt that claims more than it carries reads as "that was all there was".
// The final clampToBudget is the safety net for the pathological case where even the first
// block exceeds the budget alone (a marker on a cut-off sentence is still better than an
// unbounded receipt).
inline QString formatReceipt(const QString &query, Provider provider,
                             const QVector<SearchResult> &all, int requestedMax, int maxChars)
{
    const int total = all.size();
    const int cap = qBound(0, qMin(total, requestedMax), total);

    QString body;
    int included = 0;
    int omittedForBudget = 0;
    for (int i = 0; i < cap; ++i) {
        const SearchResult &result = all.at(i);
        QString block;
        block += QStringLiteral("%1. %2\n")
                     .arg(i + 1)
                     .arg(result.title.isEmpty() ? QStringLiteral("(untitled)") : result.title);
        block += QStringLiteral("   ") + result.url + QLatin1Char('\n');
        if (!result.snippet.isEmpty())
            block += QStringLiteral("   ") + result.snippet + QLatin1Char('\n');
        block += QLatin1Char('\n');
        if (maxChars > 0 && !body.isEmpty() && body.size() + block.size() > maxChars) {
            omittedForBudget = cap - i;
            break;
        }
        body += block;
        ++included;
    }

    QStringList header;
    header << QStringLiteral("Searched: ") + query;
    header << QStringLiteral("Provider: ") + providerName(provider);
    QString resultsLine = QStringLiteral("Results: %1").arg(included);
    if (total == 0)
        resultsLine += QStringLiteral(" (no results)");
    else if (included < total)
        resultsLine += QStringLiteral(" (first %1 of %2 results shown)").arg(included).arg(total);
    header << resultsLine;

    QString out = header.join(QLatin1Char('\n')) + QStringLiteral("\n\n") + body;
    if (omittedForBudget > 0)
        out += QStringLiteral("(%1 more results omitted to fit the character budget)\n")
                   .arg(omittedForBudget);
    return WebRules::clampToBudget(out, maxChars > 0 ? maxChars : out.size());
}

// ---------------------------------------------------------------------------
// Terminal failure folding (transport layer verdict -> model-readable line)
// ---------------------------------------------------------------------------

// Priority order mirrors WebFetchDecide::terminalFailure verbatim (overflow > timeout >
// no HTTP response > non-2xx > 200-but-transport-error; the why lives on that header).
// Only the wording differs - web_search family, no origin URL to quote (the endpoint is
// user config, not something the model chose).
inline QString terminalFailure(bool overflow, bool timedOut, int status, const QString &errorText,
                               bool transportError)
{
    if (overflow)
        return QStringLiteral("Error: web_search refused a response larger than %1 bytes - the "
                              "download was aborted before it finished")
            .arg(AgentConst::kWebMaxBytes);
    if (timedOut)
        return timeoutText();
    if (status <= 0)
        return networkFailureText(errorText);
    if (status < 200 || status >= 300)
        return httpStatusText(status);
    if (transportError)
        return networkFailureText(errorText);
    return QString();
}

} // namespace WebSearchRules

#endif // WEBSEARCHRULES_H
