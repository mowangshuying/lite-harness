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
// Provider abstraction: one search, four backends, one uniform result shape.
//   brave         - GET api.search.brave.com/res/v1/web/search, token header, web.results[]
//   tavily        - POST api.tavily.com/search, bearer header, JSON body, results[].content
//   searxng       - GET <user endpoint>/search?format=json, results[].content (flat shape)
//   openwebsearch - POST <daemon endpoint>/search, JSON body, data.results[].description
//                   (envelope shape: {status, data, error, hint})
// Brave and SearXNG are GETs; Tavily and open-webSearch are POSTs, so the engine takes a
// method flag. openwebsearch is the **default** backend: an empty webSearchProvider resolves
// to it (no key, no endpoint needed - it is a local daemon the user starts themselves), so a
// fresh install has a working search path instead of a guaranteed Error line. The fail-closed
// gate still covers everything else: an unknown provider name, a key-requiring backend
// without its key, and a scheme-less endpoint all still refuse to send a request.
//
// Fail-closed philosophy (same as the McpManager default policy): a half-configured search
// never sends a request. The model reads "Error: web_search is not configured: ..." and can
// tell the user what to set; a success-shaped zero-result answer for a missing API key would
// be a lie the user pays for in trust. The one deliberate exception is the empty-provider
// case: it resolves to the default open-websearch backend, which needs no credential and
// talks to a daemon on the user's own machine, so there is no key to be missing and no
// third party to leak a query to. Unknown provider names are NOT covered by that exception.
//
// Registered deviation from WebRules: the endpoint is USER configuration, not model input,
// so the literal-IP SSRF guard deliberately does not apply - the default backend is literally
// 127.0.0.1, and a self-hosted SearXNG on the LAN is half the reason that other backend
// exists. The model only controls the query, which is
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
#include <QDateTime>
#include <QJsonArray>
#include <QRegularExpression>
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
    OpenWebSearch,
    Unknown
};

// Pure name lookup: empty and unknown both give Unknown. The default-backend rule lives in
// resolveProvider, not here - keeping this a function of its argument is what lets the
// settings page ask "is this stored string a real provider name" without inheriting the
// default, and lets the tests pin the two questions separately.
inline Provider providerForName(const QString &name)
{
    const QString key = name.trimmed().toLower();
    if (key == QLatin1String("brave"))
        return Provider::Brave;
    if (key == QLatin1String("tavily"))
        return Provider::Tavily;
    if (key == QLatin1String("searxng"))
        return Provider::SearXng;
    if (key == QLatin1String("openwebsearch"))
        return Provider::OpenWebSearch;
    return Provider::Unknown;
}

// Stored value -> backend to use. An empty value is the default path (open-websearch local
// daemon); a non-empty unknown value stays Unknown so configurationProblem can fail closed
// on it. Conflating the two would silently swallow a typo like "brave2" behind the default.
inline Provider resolveProvider(const QString &providerStored)
{
    const Provider provider = providerForName(providerStored);
    if (provider == Provider::Unknown && providerStored.trimmed().isEmpty())
        return Provider::OpenWebSearch;
    return provider;
}

inline QString providerName(Provider provider)
{
    switch (provider) {
    case Provider::Brave: return QStringLiteral("brave");
    case Provider::Tavily: return QStringLiteral("tavily");
    case Provider::SearXng: return QStringLiteral("searxng");
    case Provider::OpenWebSearch: return QStringLiteral("openwebsearch");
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
           + QStringLiteral(". Set webSearchProvider (openwebsearch, brave, tavily or searxng) "
                            "plus webSearchApiKey or webSearchEndpoint in config.json, then retry");
}

// The fallback's version of notConfiguredText: names the fallback's own three keys and
// names the way out that does not involve setting anything (clear the provider key). Reusing
// the primary's text here would send the user to fix keys that are already fine.
inline QString fallbackNotConfiguredText(const QString &clause)
{
    return QStringLiteral("Error: web_search fallback is not configured: ") + clause
           + QStringLiteral(". Set webSearchFallbackProvider (openwebsearch, brave, tavily or "
                            "searxng) plus webSearchFallbackApiKey or webSearchFallbackEndpoint "
                            "in config.json, or clear webSearchFallbackProvider to disable the "
                            "fallback, then retry");
}

inline QString queryProblemText()
{
    return QStringLiteral("Error: web_search needs a non-empty query");
}

inline QString networkFailureText(const QString &reason, Provider provider = Provider::Unknown)
{
    if (provider == Provider::OpenWebSearch)
        // The default backend is a process the user has to start, so a refused connection is
        // almost always "the daemon is not running" - naming the command turns the failure
        // into one action instead of a dead end.
        return QStringLiteral("Error: web_search could not reach the open-websearch daemon: ")
               + reason
               + QStringLiteral(" - start it with `open-websearch serve`, or point "
                                "webSearchEndpoint at a running daemon");
    return QStringLiteral("Error: web_search could not reach the search endpoint: ") + reason;
}

inline QString timeoutText()
{
    return QStringLiteral("Error: web_search timed out after %1 ms and was aborted")
        .arg(AgentConst::kWebTimeoutMs);
}

// Status-specific failure text, because the model's next action depends on which one it is:
// a 401 means "ask the user to fix the key", a 429 means "wait and retry", a bare "HTTP 429"
// invites a retry this second and burns the same quota again. opencode splits 401/429 out of
// its generic branch for the same reason (its httpErrors map). Anything unrecognised keeps the
// original wording, so an unexpected status never loses the honest "body is not parsed".
inline QString httpStatusText(int status, int retryAfterSeconds = -1)
{
    switch (status) {
    case 401:
        return QStringLiteral("Error: web_search was rejected by the endpoint (HTTP 401): the "
                              "API key in webSearchApiKey is missing, wrong or expired - do not "
                              "retry until it is fixed");
    case 403:
        return QStringLiteral("Error: web_search was refused by the endpoint (HTTP 403): the key "
                              "is accepted but not allowed (check the plan/permissions, or for "
                              "searxng that the instance allows format=json)");
    case 429:
        if (retryAfterSeconds >= 0)
            return QStringLiteral("Error: web_search was rate limited (HTTP 429): retry after "
                                  "about %1 seconds").arg(retryAfterSeconds);
        return QStringLiteral("Error: web_search was rate limited (HTTP 429): retry later rather "
                              "than immediately");
    case 402:
    case 432:
        return QStringLiteral("Error: web_search needs payment or has no quota left (HTTP %1): "
                              "check the account's credits, or switch webSearchProvider")
            .arg(status);
    default:
        break;
    }
    return QStringLiteral("Error: web_search got HTTP %1 from the search endpoint (the body "
                          "is not parsed; redirects are not followed)")
        .arg(status);
}

// Retry-After, both legal forms (RFC 9110): a delta in seconds, or an HTTP-date. Returns -1 for
// "absent, unparsable, or negative" - a server that sends a date in the past is not promising
// anything, and inventing a wait from it would be worse than saying "retry later". Takes the
// clock as an argument to stay a pure function (the IO side passes
// QDateTime::currentMSecsSinceEpoch()).
inline int retryAfterSeconds(const QString &headerValue, qint64 nowMSecs)
{
    const QString value = headerValue.trimmed();
    if (value.isEmpty())
        return -1;
    bool ok = false;
    const qint64 seconds = value.toLongLong(&ok);
    if (ok)
        return (seconds >= 0 && seconds <= 24 * 3600) ? int(seconds) : -1;
    // IMF-fixdate（RFC 9110 §5.7.1 服务器**必须**发的形态）以 "GMT" 收尾，而 Qt 的 RFC2822Date
    // 解析只认 ±hhmm 时区——不归一则整个 HTTP-date 分支是死码（测试用 toString 自产 +0800 才绿）。
    QString rfc2822 = value;
    const QRegularExpression gmtSuffix(QStringLiteral("\\s+(GMT|UTC)$"),
                                       QRegularExpression::CaseInsensitiveOption);
    if (gmtSuffix.match(rfc2822).hasMatch())
        rfc2822.replace(gmtSuffix, QStringLiteral(" +0000"));
    const QDateTime when = QDateTime::fromString(rfc2822, Qt::RFC2822Date);
    if (!when.isValid())
        return -1;
    const qint64 delta = when.toMSecsSinceEpoch() - nowMSecs;
    if (delta <= 0)
        return -1;
    return int(qMin<qint64>(24 * 3600, (delta + 999) / 1000));   // round a partial second up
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
// openwebsearch needs nothing at all - it is the default backend and its endpoint falls back
// to the local daemon's base - but a scheme-less endpoint set by hand is still refused.
// `fallback` changes only WHICH KEYS the clauses name (the fallback gate reuses this
// judgment word for word but points the user at the Fallback key set); the primary form
// keeps its byte-identical output.
inline QString configurationProblem(const QString &providerStored, const QString &endpoint,
                                    const QString &apiKey, bool fallback = false)
{
    const QString providerKey = fallback ? QStringLiteral("webSearchFallbackProvider")
                                         : QStringLiteral("webSearchProvider");
    const QString endpointKey =
        fallback ? QStringLiteral("webSearchFallbackEndpoint") : QStringLiteral("webSearchEndpoint");
    const QString apiKeyKey =
        fallback ? QStringLiteral("webSearchFallbackApiKey") : QStringLiteral("webSearchApiKey");

    // Empty is no longer an error: it resolves to the default backend. A non-empty unknown
    // value still fails closed - swallowing "brave2" behind the default would hide a typo.
    const Provider provider = resolveProvider(providerStored);
    if (provider == Provider::Unknown)
        return QStringLiteral(
                   "%1 \"%2\" is not one of openwebsearch/brave/tavily/searxng")
            .arg(providerKey, providerStored.trimmed());

    if (provider == Provider::SearXng) {
        const QString trimmed = endpoint.trimmed();
        if (trimmed.isEmpty())
            return QStringLiteral("%1 is empty (required for searxng: the base "
                                  "URL of your instance)")
                .arg(endpointKey);
        const QString lower = trimmed.toLower();
        if (!lower.startsWith(QLatin1String("http://")) && !lower.startsWith(QLatin1String("https://")))
            return QStringLiteral("%1 must start with http:// or https://").arg(endpointKey);
        return QString();
    }

    if (provider == Provider::OpenWebSearch) {
        const QString trimmed = endpoint.trimmed();
        const QString lower = trimmed.toLower();
        if (!trimmed.isEmpty() && !lower.startsWith(QLatin1String("http://"))
            && !lower.startsWith(QLatin1String("https://")))
            return QStringLiteral("%1 must start with http:// or https://").arg(endpointKey);
        return QString();
    }

    if (apiKey.trimmed().isEmpty())
        return QStringLiteral("%1 is empty (required for %2)").arg(apiKeyKey, providerName(provider));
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
        // 同 WebRules::maxCharsFromArg：double 域先钳位，超 int 范围的 static_cast 是 UB。
        const double d = arg.toDouble();
        if (d <= 0)
            return AgentConst::kWebSearchMaxResultsDefault;
        if (d >= AgentConst::kWebSearchMaxResultsMax)
            return AgentConst::kWebSearchMaxResultsMax;
        return qBound(1, static_cast<int>(d), AgentConst::kWebSearchMaxResultsMax);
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
    // Carried so the transport layer can hand the backend identity back to terminalFailure
    // (the daemon's "it is not running" wording differs from a hosted API's) without
    // threading a second argument through Request::send.
    Provider provider = Provider::Unknown;
};

// The base URL gains /search unless the user already ended the endpoint with it. Shared by
// SearXNG (GET) and open-webSearch (POST) - both are "<base>/search". Trailing slashes are
// stripped first so "http://host:8888/" and "http://host:8888" land on the same URL instead
// of double-appending the path.
inline QString searchUrlFor(const QString &endpoint)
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
    spec.provider = provider;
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
        QUrl url(searchUrlFor(endpoint));
        QUrlQuery queryItems;
        queryItems.addQueryItem(QStringLiteral("q"), query);
        queryItems.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
        url.setQuery(queryItems);
        spec.url = url;
        spec.headers.append({ QStringLiteral("Accept"), QStringLiteral("application/json") });
    } else if (provider == Provider::OpenWebSearch) {
        // The local open-websearch daemon: POST <base>/search, JSON body, no auth header.
        // An empty endpoint falls back to the daemon's own default base (measured
        // DEFAULT_PORT=3210 in its localDaemon.js - the README's PORT=3000 is the MCP HTTP
        // listener, a different axis, so it is not what belongs here).
        // `limit` is the daemon's key name (its range is 1-50; our clamp is 1-10, inside it).
        spec.isPost = true;
        spec.url = QUrl(searchUrlFor(endpoint.trimmed().isEmpty()
                                          ? AgentConst::kWebSearchDaemonEndpoint
                                          : endpoint));
        spec.headers.append({ QStringLiteral("Content-Type"), QStringLiteral("application/json") });
        spec.headers.append({ QStringLiteral("Accept"), QStringLiteral("application/json") });
        QJsonObject body;
        body.insert(QStringLiteral("query"), query);
        body.insert(QStringLiteral("limit"), maxResults);
        spec.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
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
    // Publication date as the provider wrote it (Brave page_age, Tavily published_date,
    // SearXNG publishedDate), kept verbatim: normalising "3 days ago" and "2024-01-02T00:00:00Z"
    // into one shape would mean guessing a timezone and an "as of", and a wrong date is worse
    // than a raw one the model can read. Empty is the normal case (SearXNG often omits it).
    QString published;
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
        result.published = entry.value(QLatin1String("page_age")).toString().trimmed();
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
        // Tavily and SearXNG disagree on the casing of the same idea; take whichever is there
        // rather than picking one and silently losing the other's dates.
        result.published = entry.value(QLatin1String("published_date")).toString().trimmed();
        if (result.published.isEmpty())
            result.published = entry.value(QLatin1String("publishedDate")).toString().trimmed();
        if (result.url.isEmpty())
            continue;
        out.append(result);
    }
    return out;
}

// open-webSearch wraps its payload in an envelope: {status, data:{results[]}, error, hint}.
// The entry fields are title/url/description (not `content` like Tavily/SearXNG), and the
// daemon reports no publication date, so `published` stays empty - the receipt omits the
// line rather than inventing one.
inline QVector<SearchResult> parseEnvelopeResults(const QJsonObject &data)
{
    QVector<SearchResult> out;
    const QJsonArray array = data.value(QLatin1String("results")).toArray();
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

    if (provider == Provider::OpenWebSearch) {
        // Envelope first: a daemon error answer is {"status":"error","error":{...}} and must
        // not read as "searched, found nothing". The message is the daemon's own words, kept
        // verbatim for the same reason the other dates are - rewriting it would be guessing.
        const QJsonObject data = root.value(QLatin1String("data")).toObject();
        if (!data.value(QLatin1String("results")).isArray()) {
            // error 既可能是 {message} 对象，也可能直接是字符串（守护进程/版本差异）——
            // 只按对象取会让原话被丢、退回泛化子句，模型拿不到真实原因。
            const QJsonValue err = root.value(QLatin1String("error"));
            const QString message = (err.isString() ? err.toString()
                                                    : err.toObject().value(QLatin1String("message")).toString())
                                       .trimmed();
            if (clause) {
                if (!message.isEmpty())
                    *clause = QStringLiteral("the daemon reported an error: %1")
                                  .arg(message);
                else
                    *clause = QStringLiteral("no data.results array in the response (shape "
                                             "changed or an error payload)");
            }
            return false;
        }
        if (out)
            *out = parseEnvelopeResults(data);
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
        // Only when present: a date the provider never gave must not look like a fact about
        // the page, and an empty "Published: " line spends a line on nothing.
        if (!result.published.isEmpty())
            block += QStringLiteral("   Published: ") + result.published + QLatin1Char('\n');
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
        // "no results" alone reads as a terminal answer; the model tends to stop and report
        // failure. Naming the next action (opencode's NO_RESULTS does the same) turns the empty
        // case into one more tool call instead.
        resultsLine += QStringLiteral(" (no results; rephrase the query or try fewer terms)");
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

// ---------------------------------------------------------------------------
// Fallback provider (primary answered 429/5xx -> switch once, never twice)
// ---------------------------------------------------------------------------

// Whether the resolved fallback earns a request spec at all. Unknown stays out (the gate
// has already refused it by the time this is consulted - this is the second lock, not the
// first) and a fallback equal to the primary is dropped rather than "retried": the same
// quota would answer the same 429 again, and the receipt would claim a fallback ran.
inline bool fallbackUsable(Provider primary, Provider fallback)
{
    return fallback != Provider::Unknown && fallback != primary;
}

// The statuses that move a search to the fallback. Rate limiting (429) and the server-side
// family (5xx) say "this backend, right now", which a different backend plausibly answers.
// Everything else says something a switch cannot fix: 401/403 are the user's key or the
// instance's format=json setting, other 4xx is the request itself, and no HTTP response
// (status 0) is this machine's network - the fallback would hit the same dead socket.
inline bool shouldFallback(int status)
{
    return status == 429 || (status >= 500 && status <= 599);
}

// The terminal line when the primary was skipped and the fallback then failed too. Both
// facts go in one line because each alone misleads: the primary's status alone reads as
// "nothing else was tried", the fallback's error alone hides why a fallback answered at all.
// "Error: " is re-attached rather than prepended so the result still opens with the one
// prefix isToolFailureText keys off - a failed search must never render as a success.
inline QString withFallbackNote(const QString &fallbackFailure, Provider primary,
                                int primaryStatus, Provider fallback)
{
    QString detail = fallbackFailure.trimmed();
    const QString prefix = QStringLiteral("Error: ");
    if (detail.startsWith(prefix))
        detail = detail.mid(prefix.size()).trimmed();
    return prefix
           + QStringLiteral("%1 answered HTTP %2, fallback %3 then failed: %4")
                 .arg(providerName(primary))
                 .arg(primaryStatus)
                 .arg(providerName(fallback))
                 .arg(detail);
}

// Priority order mirrors WebFetchDecide::terminalFailure verbatim (overflow > timeout >
// no HTTP response > non-2xx > 200-but-transport-error; the why lives on that header).
// Only the wording differs - web_search family, no origin URL to quote (the endpoint is
// user config, not something the model chose).
inline QString terminalFailure(bool overflow, bool timedOut, int status, const QString &errorText,
                               bool transportError, int retryAfterSeconds = -1,
                               Provider provider = Provider::Unknown)
{
    if (overflow)
        return QStringLiteral("Error: web_search refused a response larger than %1 bytes - the "
                              "download was aborted before it finished")
            .arg(AgentConst::kWebMaxBytes);
    if (timedOut)
        return timeoutText();
    if (status <= 0)
        return networkFailureText(errorText, provider);
    if (status < 200 || status >= 300)
        return httpStatusText(status, retryAfterSeconds);
    if (transportError)
        return networkFailureText(errorText, provider);
    return QString();
}

} // namespace WebSearchRules

#endif // WEBSEARCHRULES_H
