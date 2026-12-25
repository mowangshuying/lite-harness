#ifndef WEBRULES_H
#define WEBRULES_H

// WebRules.h - pure judgment single source for the web_fetch tool (network batch).
//
// Why a header at all: the IO side (WebFetcher.cpp) links Qt6::Network, so under the
// QtCore-only rule it cannot enter the test target. Everything that decides what the model
// ends up reading - whether a URL is acceptable, whether a host is ours to refuse, how many
// bytes may arrive, what HTML becomes when it is text - lives here, where tst_webrules pins
// it. The alternative is discovering a wrong answer later as a confident hallucination about
// a page nobody verified. Same split as ImageAttach.h, UpdateRules.h, ProjectInstructions.h.
//
// Zero IO by construction: no QFile, no sockets, and deliberately no DNS. Not resolving
// names is what keeps this side-effect free and testable; the cost is registered at
// hostGuard() - a hostname that happens to resolve to an internal address passes this gate.

#include <QByteArray>
#include <QChar>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include "AgentConstants.h"
#include "ImageAttach.h"
#include "WebEncoding.h" // decode(bytes, contentType): declared-charset decoding, BOM first

namespace WebRules {

// ---------------------------------------------------------------------------
// Displayable failure strings (single source for the IO side and for the tests).
//
// Every one starts with "Error: " because that prefix is how RecoveryRules::isToolFailureText
// recognises a failed tool call, which in turn is how the UI paints the card red and how the
// model is told the call did not work. A fetch failure that loses the prefix is not a nicer
// message, it is a success-shaped lie in the transcript. Tool output is C-class (it lands in
// history.json), so none of these may be wrapped in tr(): the wording is wire format.
// ---------------------------------------------------------------------------

inline QString urlRejectedText(const QString &clause)
{
    return QStringLiteral("Error: web_fetch rejected the URL: ") + clause;
}

inline QString blockedHostText(const QString &host, const QString &clause)
{
    return QStringLiteral("Error: web_fetch refused the host \"%1\": ").arg(host) + clause;
}

inline QString networkFailureText(const QString &reason)
{
    return QStringLiteral("Error: web_fetch could not reach the URL: ") + reason;
}

inline QString timeoutText()
{
    return QStringLiteral("Error: web_fetch timed out after %1 ms and was aborted")
        .arg(AgentConst::kWebTimeoutMs);
}

inline QString httpStatusText(int status, const QString &url)
{
    return QStringLiteral("Error: web_fetch got HTTP %1 for %2 (the body is not returned)")
        .arg(status)
        .arg(url);
}

inline QString tooManyRedirectsText(const QString &url)
{
    return QStringLiteral("Error: web_fetch stopped after %1 redirects for %2 (a redirect "
                          "loop is not a page)")
        .arg(AgentConst::kWebMaxRedirects)
        .arg(url);
}

inline QString downgradeText(const QString &from, const QString &to)
{
    return QStringLiteral("Error: web_fetch refused the redirect from %1 to %2: dropping "
                          "from https to http would send the request in the clear")
        .arg(from, to);
}

inline QString unsupportedText(const QString &label)
{
    return QStringLiteral("Error: web_fetch cannot read %1 content: it is binary or "
                          "non-textual, is not saved anywhere, and has no text extraction. "
                          "Point url at an HTML or plain-text page instead")
        .arg(label);
}

inline QString emptyBodyText()
{
    return QStringLiteral("Error: web_fetch got the page but extracted no text from it "
                          "(the document is empty or its content is not text)");
}

// ---------------------------------------------------------------------------
// URL validation and normalization
// ---------------------------------------------------------------------------

enum class UrlIssue
{
    None,
    Empty,
    HasWhitespace,
    HasControlChar,
    TooLong,
    NotHttp,
    HasUserInfo,
    MissingHost
};

// A bare "example.com/page" is what models write constantly. Refusing it would turn every
// fetch into a retry round-trip, so the scheme is filled in as https - never http: silently
// downgrading to plaintext because a string lacked a prefix is the worse failure. The
// normalized URL is echoed in the receipt, so the substitution is not hidden from the model.
inline QString normalizeUrl(const QString &raw)
{
    QString text = raw.trimmed();
    if (text.isEmpty())
        return text;
    if (text.startsWith(QLatin1String("//")))
        return QStringLiteral("https:") + text;      // protocol-relative link
    if (text.contains(QLatin1String("://")))
        return text;
    return QStringLiteral("https://") + text;
}

// True only when the authority component carries a user or password. Empty-string
// userinfo ("https://@host/") is not credentials and is left through, as in browsers.
inline bool hasUserInfo(const QUrl &url)
{
    return !url.userName().isEmpty() || !url.password().isEmpty();
}

inline UrlIssue urlIssue(const QString &normalized)
{
    if (normalized.isEmpty())
        return UrlIssue::Empty;
    if (normalized.size() > AgentConst::kWebMaxUrlLength)
        return UrlIssue::TooLong;

    for (const QChar ch : normalized) {
        if (ch == QLatin1Char(' ') || ch == QLatin1Char('\t'))
            return UrlIssue::HasWhitespace;
        if (ch.unicode() < 0x21 || ch.unicode() == 0x7F)
            return UrlIssue::HasControlChar;
    }

    const QUrl url(normalized, QUrl::StrictMode);
    if (!url.isValid()) // Qt 6 removed QUrl::error(); StrictMode + isValid() is the same gate
        return UrlIssue::NotHttp;
    const QString scheme = url.scheme().toLower();
    // file:/data:/javascript:/mailto: are the interesting ones this rejects: they are how a
    // "fetch" turns into reading the user's disk or injecting a script, and every one of them
    // is a string the model can produce from a page it just read.
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return UrlIssue::NotHttp;
    // Credentials in a URL get written into history.json and resent on every later turn. A
    // page that needs them is not this tool's business. Judged on the parsed authority
    // components (same test as opencode's `url.username || url.password`), NOT on a raw
    // '@' scan of the whole string: the path and the query are full of legitimate '@'
    // (cdn.jsdelivr.net/gh/sst/opencode@dev/..., mailto links in a query string), and a
    // whole-string scan refused every one of them with "credentials are not accepted".
    if (hasUserInfo(url))
        return UrlIssue::HasUserInfo;
    if (url.host().isEmpty())
        return UrlIssue::MissingHost;
    return UrlIssue::None;
}

inline QString urlIssueClause(UrlIssue issue)
{
    switch (issue) {
    case UrlIssue::Empty: return QStringLiteral("it is empty");
    case UrlIssue::HasWhitespace: return QStringLiteral("it contains whitespace");
    case UrlIssue::HasControlChar: return QStringLiteral("it contains control characters");
    case UrlIssue::TooLong: return QStringLiteral("it is longer than the allowed URL size");
    case UrlIssue::NotHttp: return QStringLiteral("only the http and https schemes are supported");
    case UrlIssue::HasUserInfo: return QStringLiteral("user:pass@ credentials are not accepted");
    case UrlIssue::MissingHost: return QStringLiteral("it has no host");
    case UrlIssue::None: break;
    }
    return QString();
}

// One-call port for the IO side: empty return means accepted (normalized URL in outUrl),
// otherwise the return value is the displayable error. Returning a string instead of
// throwing matches every other executor here - a failure is output handed back to the model.
inline QString checkedUrl(const QString &raw, QString *outUrl)
{
    const QString normalized = normalizeUrl(raw);
    const UrlIssue issue = urlIssue(normalized);
    if (issue != UrlIssue::None)
        return urlRejectedText(urlIssueClause(issue));
    if (outUrl)
        *outUrl = normalized;
    return QString();
}

// ---------------------------------------------------------------------------
// SSRF / local-host protection (literal-address judgment only - read hostGuard)
// ---------------------------------------------------------------------------

enum class HostGuard
{
    Allowed,
    Loopback,
    PrivateRange,
    LinkLocal,
    Unspecified,
    UniqueLocal,
    Reserved
};

inline QString hostGuardClause(HostGuard guard)
{
    switch (guard) {
    case HostGuard::Loopback: return QStringLiteral("it points at this machine");
    case HostGuard::PrivateRange: return QStringLiteral("it points at a private network range");
    case HostGuard::LinkLocal: return QStringLiteral("it points at a link-local address, which "
                                                     "is where cloud instance-metadata services live");
    case HostGuard::Unspecified: return QStringLiteral("it points at the unspecified address");
    case HostGuard::UniqueLocal: return QStringLiteral("it points at an IPv6 unique-local address");
    case HostGuard::Reserved: return QStringLiteral("it points at a reserved address range "
                                                    "(multicast / unassigned)");
    case HostGuard::Allowed: break;
    }
    return QString();
}

// inet_aton-shaped parsing: 1 to 4 parts, each decimal, octal (leading 0) or hex (0x). The
// multi-form support is not pedantry - stacks resolve "2130706433" and "0x7f.1" to loopback,
// so a decimal-only parser is bypassed by a URL no human can read. Returns false for
// hostnames and IPv6, so the caller can distinguish "not a literal" from "a literal that is safe".
inline bool parseIpv4Literal(const QString &host, quint32 *outAddress)
{
    const QStringList parts = host.split(QLatin1Char('.'));
    if (parts.isEmpty() || parts.size() > 4)
        return false;

    quint32 value = 0;
    const int count = parts.size();
    for (int i = 0; i < count; ++i) {
        const QString &part = parts.at(i);
        if (part.isEmpty() || part.size() > 10)
            return false;

        int radix = 10;
        int digits = 0;
        if (part.startsWith(QLatin1String("0x")) || part.startsWith(QLatin1String("0X"))) {
            radix = 16;
            digits = 2;
        } else if (part.size() > 1 && part.at(0) == QLatin1Char('0')) {
            radix = 8;
            digits = 1;
        }
        if (digits >= part.size())
            return false;

        bool ok = false;
        const quint64 octet = part.mid(digits).toULongLong(&ok, radix);
        if (!ok)
            return false;

        // The last part absorbs every remaining byte, which is why "10.1" means 10.0.0.1.
        const quint64 limit = (i == count - 1) ? ((1ULL << (8 * (4 - i))) - 1ULL) : 255ULL;
        if (octet > limit)
            return false;

        if (i < count - 1)
            value |= static_cast<quint32>(octet) << (8 * (3 - i));
        else
            value |= static_cast<quint32>(octet);
    }

    if (outAddress)
        *outAddress = value;
    return true;
}

inline HostGuard ipv4Guard(quint32 address)
{
    const quint32 first = address >> 24;
    const quint32 second = (address >> 16) & 0xFFu;
    if (first == 127)
        return HostGuard::Loopback;              // 127.0.0.0/8, not only .1
    if (first == 10)
        return HostGuard::PrivateRange;          // 10.0.0.0/8
    if (first == 172 && second >= 16 && second <= 31)
        return HostGuard::PrivateRange;          // 172.16.0.0/12
    if (first == 192 && second == 168)
        return HostGuard::PrivateRange;          // 192.168.0.0/16
    if (first == 169 && second == 254)
        return HostGuard::LinkLocal;             // 169.254.169.254 metadata endpoint
    if (first == 100 && second >= 64 && second <= 127)
        return HostGuard::PrivateRange;          // 100.64.0.0/10 shared address space (CGNAT)
    if (first == 198 && second >= 18 && second <= 19)
        return HostGuard::PrivateRange;          // 198.18.0.0/15 benchmarking
    if (first >= 224 && first <= 239)
        return HostGuard::Reserved;              // 224.0.0.0/4 multicast
    if (first >= 240)
        return HostGuard::Reserved;              // 240.0.0.0/4 reserved + 255.255.255.255 broadcast
    if (address == 0)
        return HostGuard::Unspecified;           // 0.0.0.0, and the bare "0" form
    return HostGuard::Allowed;
}

inline bool parseHexGroups(const QString &chunk, QVector<quint16> *out)
{
    const QStringList tokens = chunk.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        if (token.size() > 4)
            return false;
        bool ok = false;
        const uint value = token.toUInt(&ok, 16);
        if (!ok || value > 0xFFFFu)
            return false;
        out->append(static_cast<quint16>(value));
    }
    return true;
}

// IPv6 is normalized to eight 16-bit groups before anything is compared, because "::1" and
// "0:0:0:0:0:0:0:1" are the same address and a string prefix test catches neither form of the
// loopback one. Malformed text returns false; the caller then treats the host as a name
// (Allowed), which is the honest outcome - we did not decide it is safe, we could not read it.
inline bool parseIpv6Groups(const QString &hostIn, quint16 *groups)
{
    for (int i = 0; i < 8; ++i)
        groups[i] = 0;

    QString text = hostIn;
    const int zone = text.indexOf(QLatin1Char('%'));
    if (zone >= 0)
        text = text.left(zone);          // a zone id is not part of the address

    quint32 embedded = 0;
    bool hasEmbedded = false;
    if (text.contains(QLatin1Char('.'))) {
        const int lastColon = text.lastIndexOf(QLatin1Char(':'));
        if (lastColon <= 0)
            return false;
        if (!parseIpv4Literal(text.mid(lastColon + 1), &embedded))
            return false;
        hasEmbedded = true;
        text = text.left(lastColon);     // "::ffff:1.2.3.4" now reads as "::ffff"
        // "::1.2.3.4" collapses to a single ':' once the dotted tail is stripped, which erases
        // the compression marker and makes the address unparseable - and an unparseable address
        // is one the host guard cannot classify, i.e. a localhost form that slips past the
        // blocklist. Restore the marker.
        if (text == QLatin1String(":"))
            text = QStringLiteral("::");
    }

    const int dc = text.indexOf(QLatin1String("::"));
    const bool compressed = (dc >= 0);
    QVector<quint16> head;
    QVector<quint16> tail;
    if (compressed) {
        if (text.indexOf(QLatin1String("::"), dc + 1) >= 0)
            return false;                          // two "::" is not one address
        if (!parseHexGroups(text.left(dc), &head))
            return false;
        if (!parseHexGroups(text.mid(dc + 2), &tail))
            return false;
    } else {
        if (!parseHexGroups(text, &head))
            return false;
    }

    if (hasEmbedded) {
        tail.append(static_cast<quint16>(embedded >> 16));
        tail.append(static_cast<quint16>(embedded & 0xFFFFu));
    }

    const int total = head.size() + tail.size();
    if (compressed) {
        if (total >= 8)
            return false;              // "::" must stand for at least one zero group
    } else if (total != 8) {
        return false;
    }

    for (int i = 0; i < head.size(); ++i)
        groups[i] = head.at(i);
    for (int i = 0; i < tail.size(); ++i)
        groups[8 - tail.size() + i] = tail.at(i);
    return true;
}

inline HostGuard hostGuard(const QString &hostIn)
{
    QString host = hostIn.trimmed().toLower();
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')))
        host = host.mid(1, host.size() - 2);
    if (host.endsWith(QLatin1Char('.')))
        host.chop(1);                       // "localhost." is localhost
    if (host.isEmpty())
        return HostGuard::Allowed;          // urlIssue already rejected MissingHost

    if (host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost")))
        return HostGuard::Loopback;

    quint32 address = 0;
    if (parseIpv4Literal(host, &address))
        return ipv4Guard(address);

    if (host.contains(QLatin1Char(':'))) {
        quint16 groups[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        if (parseIpv6Groups(host, groups)) {
            bool allZero = true;
            bool onlyLastIsOne = true;
            for (int i = 0; i < 8; ++i) {
                if (groups[i] != 0)
                    allZero = false;
                const quint16 expected = (i == 7) ? static_cast<quint16>(1) : static_cast<quint16>(0);
                if (groups[i] != expected)
                    onlyLastIsOne = false;
            }
            if (onlyLastIsOne)
                return HostGuard::Loopback;                  // ::1
            if (allZero)
                return HostGuard::Unspecified;               // ::
            const quint16 top = groups[0];
            if ((top & 0xFE00u) == 0xFC00u)
                return HostGuard::UniqueLocal;               // fc00::/7
            if ((top & 0xFFC0u) == 0xFE80u)
                return HostGuard::LinkLocal;                 // fe80::/10
            if ((top & 0xFFC0u) == 0xFEC0u)
                return HostGuard::PrivateRange;              // fec0::/10 site-local (deprecated, still private)
            if ((top & 0xFF00u) == 0xFF00u)
                return HostGuard::Reserved;                 // ff00::/8 multicast
            // NAT64 64:ff9b::/96 与 6to4 2002::/16 都把 IPv4 嵌在固定组里：按内嵌地址过同一张 v4 门
            // （64:ff9b::7f00:1 就是 127.0.0.1；只按前缀放行会让整个 v4 私网经转义进入）。
            if (groups[0] == 0x0064u && groups[1] == 0xFF9Bu)
                return ipv4Guard((static_cast<quint32>(groups[6]) << 16) | groups[7]);
            if (top == 0x2002u)
                return ipv4Guard((static_cast<quint32>(groups[1]) << 16) | groups[2]);
            // v4-mapped (::ffff:a.b.c.d) and v4-compatible (::a.b.c.d) both put the address in
            // the last two groups; parseIpv6Groups filled them from the literal tail.
            if (top == 0 && (groups[5] == 0xFFFFu || groups[5] == 0))
                return ipv4Guard((static_cast<quint32>(groups[6]) << 16) | groups[7]);
        }
    }

    return HostGuard::Allowed;
}

// The combined port the IO side calls: normalized URL in, empty string or the refusal text.
inline QString hostGuardTextFor(const QString &normalizedUrl)
{
    const QUrl url(normalizedUrl, QUrl::StrictMode);
    const HostGuard guard = hostGuard(url.host());
    if (guard == HostGuard::Allowed)
        return QString();
    return blockedHostText(url.host(QUrl::FullyDecoded), hostGuardClause(guard));
}

// Honest boundary of this gate: it reads the address the caller typed. A name such as
// "internal.corp.example" that resolves to 10.0.0.5 passes, because resolving means doing
// DNS here - IO, non-deterministic, and a second lookup that can disagree with the one the
// HTTP stack performs (a rebinding race no pure header can close). Registered in AGENTS.md.
inline bool isBlockedHost(const QString &host)
{
    return hostGuard(host) != HostGuard::Allowed;
}

// ---------------------------------------------------------------------------
// Redirect policy
// ---------------------------------------------------------------------------

inline bool withinRedirectBudget(int followed)
{
    return followed >= 0 && followed < AgentConst::kWebMaxRedirects;
}

// https -> http is the downgrade that matters; http -> https and same-scheme hops are
// ordinary. Qt's default NoLessStrictRedirectPolicy already refuses this on its own, so this
// port is the second line and it also judges the pair the IO side actually observed.
inline bool allowsSchemeDowngrade(const QString &fromUrl, const QString &toUrl)
{
    const QString from = fromUrl.toLower();
    const QString to = toUrl.toLower();
    if (!from.startsWith(QLatin1String("https://")))
        return true;
    return to.startsWith(QLatin1String("https://"));
}

// A redirect that crosses into a blocked host is what the hop ceiling alone does not stop:
// any public page may answer 302 -> 169.254.169.254. The IO side checks every target.
inline bool redirectTargetAllowed(const QString &toUrl)
{
    const QUrl url(toUrl, QUrl::StrictMode);
    if (!url.isValid()) // Qt 6 removed QUrl::error(); StrictMode + isValid() is the same gate
        return false;
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https"))
        return false;
    if (hasUserInfo(url))
        return false;
    if (url.host().isEmpty())
        return false;
    return !isBlockedHost(url.host());
}

// ---------------------------------------------------------------------------
// Request identity (the three headers a page sees before it decides to answer)
// ---------------------------------------------------------------------------

// Deliberately NOT UpdateRules::userAgentFor(): that string ends in
// "(self-update-check)" and is the identity the release server sees; a page that
// reads it learns nothing true about this request. What matters for a fetch is the
// shape: GitHub's API and a long tail of CDN front-ends refuse requests whose UA is
// not browser-shaped, so the prefix is the common Gecko-compatible one and the
// product still identifies itself honestly instead of pretending to be Chrome
// (same construction as opencode's "compatible; OpenCode-User/1.0").
inline QString browserUserAgentFor(const QString &version)
{
    return QStringLiteral("Mozilla/5.0 AppleWebKit/537.36 (KHTML, like Gecko); compatible; "
                          "lite-harness/")
        + (version.isEmpty() ? QStringLiteral("unknown") : version);
}

// Second identity, used once when a Cloudflare-managed site answers the browser-shaped
// UA with a managed challenge: the bare product name is what the challenge layer
// whitelists for known agents. Mirrors opencode's retry with UA "opencode".
inline QString plainUserAgent()
{
    return QStringLiteral("lite-harness");
}

// Content negotiation for "an HTML page first, text is fine too". Servers that pick a
// representation by Accept answer 406 to a request that sends none, which Qt does by
// default. Ordered like opencode's html format.
inline QString acceptHeader()
{
    return QStringLiteral("text/html;q=1.0, application/xhtml+xml;q=0.9, text/plain;q=0.8, "
                          "*/*;q=0.1");
}

// Derived from the system locale name ("zh_CN", "en_US") so a multi-language site
// answers in the language the user runs, with English as the usual fallback. An
// English locale collapses onto opencode's constant rather than repeating "en"
// at two weights. Takes the locale name as an argument to stay a pure function.
inline QString acceptLanguageHeader(const QString &localeName)
{
    QString full = localeName.trimmed();
    full.replace(QLatin1Char('_'), QLatin1Char('-'));
    const int dash = full.indexOf(QLatin1Char('-'));
    const QString language = (dash > 0) ? full.left(dash) : full;
    if (language.isEmpty())
        return QStringLiteral("en-US,en;q=0.9");
    if (language.compare(QLatin1String("en"), Qt::CaseInsensitive) == 0)
        return full + QStringLiteral(",en;q=0.9");
    return full + QLatin1Char(',') + language + QStringLiteral(";q=0.9,en;q=0.8");
}

// ---------------------------------------------------------------------------
// Size and length gates
// ---------------------------------------------------------------------------

enum class SizeGate
{
    Ok,
    NoContent,
    TooLarge
};

inline bool withinByteCap(qint64 bytes)
{
    return bytes > 0 && bytes <= AgentConst::kWebMaxBytes;
}

inline SizeGate sizeGate(qint64 bytes)
{
    // A negative count means "no body at all" (an aborted or empty reply), not a size, so it
    // shares the empty branch instead of pretending to exceed a cap.
    if (bytes <= 0)
        return SizeGate::NoContent;
    if (bytes > AgentConst::kWebMaxBytes)
        return SizeGate::TooLarge;
    return SizeGate::Ok;
}

inline QString sizeGateText(SizeGate gate, qint64 bytes)
{
    if (gate == SizeGate::TooLarge) {
        return QStringLiteral("Error: web_fetch refused a body larger than %1 bytes (it "
                              "reached at least %2 bytes) - the download was aborted before "
                              "it finished")
            .arg(AgentConst::kWebMaxBytes)
            .arg(bytes);
    }
    return emptyBodyText();
}

// The model's max_chars argument, clamped. Absent / non-numeric / <= 0 all mean "not
// specified" and fall back to the default rather than to the minimum: a model that sends
// max_chars=0 meant nothing by it, and silently returning 200 characters would read as "the
// page is short". Out-of-range values are clamped, not rejected - the request is legitimate,
// only the number is wrong.
inline int maxCharsFromArg(const QJsonValue &arg)
{
    if (arg.isDouble()) {
        // 先在 double 域钳位再转整型：超出 int 范围的 double 直接 static_cast 是 UB（MSVC 折成
        // INT_MIN → 落默认 20000 而非约定的「钳到上限」）。
        const double d = arg.toDouble();
        if (d <= 0)
            return AgentConst::kWebMaxCharsDefault;
        if (d >= AgentConst::kWebMaxCharsMax)
            return AgentConst::kWebMaxCharsMax;
        return qBound(AgentConst::kWebMaxCharsMin, static_cast<int>(d), AgentConst::kWebMaxCharsMax);
    }
    if (arg.isString()) {
        bool ok = false;
        const int requested = arg.toString().trimmed().toInt(&ok);
        if (!ok || requested <= 0)
            return AgentConst::kWebMaxCharsDefault;
        return qBound(AgentConst::kWebMaxCharsMin, requested, AgentConst::kWebMaxCharsMax);
    }
    return AgentConst::kWebMaxCharsDefault;
}

// ---------------------------------------------------------------------------
// Output format
// ---------------------------------------------------------------------------

// What the model asked to receive for an HTML page. Markdown is the default because it
// keeps the structure the model acts on (headings, link targets, fences). HTML is the
// explicit opt-in for the pages whose useful part markdown discards: data-* attributes,
// inline <script> JSON, og:* meta tags. Non-HTML bodies ignore the flag - they are already
// handed over verbatim, so the two values mean the same thing for them.
enum class OutputFormat
{
    Markdown,
    Html
};

// The "Format:" receipt line's value. Also what the model reads back, so the spelling is
// the argument spelling.
inline QString formatLabel(OutputFormat format)
{
    return format == OutputFormat::Html ? QStringLiteral("html") : QStringLiteral("markdown");
}

// The model's format argument. Anything but the literal "html" (case-insensitive, trimmed)
// is markdown: an unrecognised value is a typo, and refusing the fetch over it would turn a
// working request into an error for no safety gain - the default IS the safe output.
inline OutputFormat formatFromArg(const QJsonValue &arg)
{
    if (arg.isString()
        && arg.toString().trimmed().compare(QLatin1String("html"), Qt::CaseInsensitive) == 0)
        return OutputFormat::Html;
    return OutputFormat::Markdown;
}

// Cut to maxChars without splitting a surrogate pair: an orphaned high surrogate is not a
// character, and Qt turns it into U+FFFD - a corrupt final word in whatever the model is
// about to quote back.
inline QString clampToBudget(const QString &text, int maxChars)
{
    if (maxChars <= 0)
        return QString();
    if (text.size() <= maxChars)
        return text;
    int cut = maxChars;
    if (QChar::isHighSurrogate(text.at(cut - 1).unicode()))
        --cut;
    return text.left(cut);
}

// ---------------------------------------------------------------------------
// Content type dispatch
// ---------------------------------------------------------------------------

enum class ContentKind
{
    Html,
    PlainText,
    Image,
    Pdf,
    OtherBinary,
    Unknown
};

inline QString kindLabel(ContentKind kind)
{
    switch (kind) {
    case ContentKind::Html: return QStringLiteral("html");
    case ContentKind::PlainText: return QStringLiteral("text");
    case ContentKind::Image: return QStringLiteral("image");
    case ContentKind::Pdf: return QStringLiteral("pdf");
    case ContentKind::OtherBinary: return QStringLiteral("binary");
    case ContentKind::Unknown: break;
    }
    return QStringLiteral("unknown");
}

inline bool isReadableKind(ContentKind kind)
{
    return kind == ContentKind::Html || kind == ContentKind::PlainText;
}

// Declared type first: a server claiming text/html is honoured even when the bytes look odd,
// because that is what a browser does too. Only the genuinely vague types fall through to
// sniffing. Note the text/* catch-all sits before application/json: an API answer served as
// text/plain is content, and JSON is text the model can read.
inline ContentKind kindForContentType(const QString &contentType)
{
    const QString type = contentType.trimmed().toLower();
    if (type.isEmpty())
        return ContentKind::Unknown;
    const QString main = type.section(QLatin1Char(';'), 0, 0).trimmed();
    if (main.isEmpty())
        return ContentKind::Unknown;
    if (main == QLatin1String("text/html") || main == QLatin1String("application/xhtml+xml")
        || main == QLatin1String("text/xhtml"))
        return ContentKind::Html;
    if (main.startsWith(QLatin1String("text/")))
        return ContentKind::PlainText;
    if (main.startsWith(QLatin1String("image/")))
        return ContentKind::Image;
    if (main == QLatin1String("application/pdf"))
        return ContentKind::Pdf;
    if (main.startsWith(QLatin1String("application/json"))
        || main.startsWith(QLatin1String("application/x-ndjson"))
        || main == QLatin1String("application/xml")
        || main.startsWith(QLatin1String("application/javascript"))
        || main.startsWith(QLatin1String("application/x-javascript")))
        return ContentKind::PlainText;
    if (main.startsWith(QLatin1String("application/"))
        || main.startsWith(QLatin1String("audio/"))
        || main.startsWith(QLatin1String("video/"))
        || main.startsWith(QLatin1String("font/"))
        || main.startsWith(QLatin1String("multipart/")))
        return ContentKind::OtherBinary;
    return ContentKind::Unknown;
}

// Full dispatch. Image magic comes from ImageAttach::mimeFor on purpose: one magic table for
// "is this a picture" across paste, attachments and fetch means a new format is supported in
// exactly one place instead of three that drift.
inline ContentKind dispatchKind(const QString &contentType, const QByteArray &head)
{
    const ContentKind declared = kindForContentType(contentType);
    if (declared != ContentKind::Unknown)
        return declared;

    if (!ImageAttach::mimeFor(head).isEmpty())
        return ContentKind::Image;
    if (head.startsWith(QByteArrayLiteral("%PDF")))
        return ContentKind::Pdf;

    // A UTF-16 body with no declared type announces itself by its mark alone, and under the
    // NUL check below it would read as binary. Decode the head as text and let the same
    // text sniff decide. Only an even number of code units counts (odd = not UTF-16).
    QString text;
    const WebEncoding::Bom bom = WebEncoding::bomOf(head);
    if ((bom == WebEncoding::Bom::Utf16Le || bom == WebEncoding::Bom::Utf16Be)
        && head.size() >= 4 && head.size() % 2 == 0) {
        text = WebEncoding::decodeUtf16(head.mid(2), bom == WebEncoding::Bom::Utf16Be).toLower();
    } else {
        if (head.contains('\0'))
            return ContentKind::OtherBinary;
        text = QString::fromUtf8(head).toLower();
    }
    if (text.isEmpty())
        return ContentKind::Unknown;

    QString trimmed = text;
    while (!trimmed.isEmpty() && (trimmed.startsWith(QChar(0xFEFF))
                                  || trimmed.startsWith(QLatin1Char(' '))
                                  || trimmed.startsWith(QLatin1Char('\n'))
                                  || trimmed.startsWith(QLatin1Char('\t'))
                                  || trimmed.startsWith(QLatin1Char('\r'))))
        trimmed.remove(0, 1);

    if (trimmed.startsWith(QLatin1String("<!doctype html"))
        || trimmed.startsWith(QLatin1String("<html"))
        || trimmed.contains(QLatin1String("<body"))
        || trimmed.contains(QLatin1String("<head")))
        return ContentKind::Html;

    // fromUtf8 replaces invalid sequences with U+FFFD rather than failing, so counting them
    // is the text/binary sniff. One stray byte in a mostly-ASCII page stays text; a real
    // binary stream is mostly garbage.
    const int replacements = trimmed.count(QChar(0xFFFD));
    if (replacements > trimmed.size() / 8)
        return ContentKind::OtherBinary;
    return ContentKind::PlainText;
}

// Body bytes to a string when the caller has no content type to go on: UTF-8 (hence ASCII).
// Kept as the byte-identical form the receipt tests pin; the engine uses the two-argument
// overload below, which honours a declared charset instead of assuming one.
inline QString decodeBody(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes);
}

// Body bytes to a string by DECLARED charset - BOM, then the HTTP Content-Type, then
// <meta charset>, then UTF-8. The decision surface is WebEncoding.h; this wrapper exists so
// the engine keeps one "decode" name for the body (WebRules is what WebFetcher already
// includes for every other body decision).
inline QString decodeBody(const QByteArray &bytes, const QString &contentType)
{
    return WebEncoding::decode(bytes, contentType);
}

// CR removal for the passthrough branch (plain text, json, ...). HTML goes through
// htmlToText, which drops CR while it walks the string; a plain body is handed over
// verbatim, so it needs this pass or every CRLF document arrives with an invisible
// second character per line break. CR alone carries no information once the bytes are a
// QString - the line break survives as LF. Idempotent by construction.
inline QString stripCarriageReturns(const QString &text)
{
    if (!text.contains(QLatin1Char('\r')))
        return text; // the common case: no copy at all
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        if (ch != QLatin1Char('\r'))
            out += ch;
    }
    return out;
}

// ---------------------------------------------------------------------------
// HTML entities
// ---------------------------------------------------------------------------

struct NamedEntity
{
    const char *name;
    char16_t ch;   // 0 means remove: a soft hyphen has no place in extracted prose
};

// Case-sensitive on purpose: HTML named references are case-sensitive (&amp; yes, &AMP; no),
// so leniency here would decode strings a browser leaves literal and quietly change what the
// page says. Anything unknown stays verbatim - visible noise beats a silent substitution.
inline bool namedEntity(const QString &body, QString *out)
{
    static const NamedEntity table[] = {
        { "amp", u'&' }, { "lt", u'<' }, { "gt", u'>' }, { "quot", u'"' }, { "apos", u'\'' },
        { "nbsp", u'\u00A0' }, { "ensp", u'\u2002' }, { "emsp", u'\u2003' },
        { "thinsp", u'\u2009' }, { "shy", u'\0' },
        { "copy", u'\u00A9' }, { "reg", u'\u00AE' }, { "trade", u'\u2122' },
        { "hellip", u'\u2026' }, { "mdash", u'\u2014' }, { "ndash", u'\u2013' },
        { "minus", u'\u2212' }, { "middot", u'\u00B7' }, { "bull", u'\u2022' },
        { "deg", u'\u00B0' }, { "plusmn", u'\u00B1' }, { "times", u'\u00D7' },
        { "divide", u'\u00F7' }, { "sect", u'\u00A7' }, { "para", u'\u00B6' },
        { "larr", u'\u2190' }, { "uarr", u'\u2191' }, { "rarr", u'\u2192' },
        { "darr", u'\u2193' }, { "harr", u'\u2194' }, { "prime", u'\u2032' },
        { "Prime", u'\u2033' }, { "lsquo", u'\u2018' }, { "rsquo", u'\u2019' },
        { "ldquo", u'\u201C' }, { "rdquo", u'\u201D' }, { "laquo", u'\u00AB' },
        { "raquo", u'\u00BB' }, { "euro", u'\u20AC' }, { "pound", u'\u00A3' },
        { "yen", u'\u00A5' }, { "cent", u'\u00A2' }, { "curren", u'\u00A4' },
        { "frac12", u'\u00BD' }, { "frac14", u'\u00BC' }, { "frac34", u'\u00BE' },
        { "sup1", u'\u00B9' }, { "sup2", u'\u00B2' }, { "sup3", u'\u00B3' },
        { "alpha", u'\u03B1' }, { "beta", u'\u03B2' }, { "gamma", u'\u03B3' },
        { "delta", u'\u03B4' }, { "pi", u'\u03C0' }, { "mu", u'\u03BC' },
        { "ne", u'\u2260' }, { "le", u'\u2264' }, { "ge", u'\u2265' },
        { "infin", u'\u221E' }
    };
    for (const NamedEntity &entry : table) {
        if (body == QLatin1String(entry.name)) {
            *out = (entry.ch == u'\0') ? QString() : QString(QChar(entry.ch));
            return true;
        }
    }
    return false;
}

inline QString decodeEntities(const QString &text)
{
    QString out;
    out.reserve(text.size());
    int i = 0;
    const int n = text.size();
    while (i < n) {
        const QChar c = text.at(i);
        if (c != QLatin1Char('&')) {
            out += c;
            ++i;
            continue;
        }
        // Bounded scan for the terminator: without a window, one stray '&' in prose ("A & B")
        // would hunt for a ';' across the rest of the paragraph.
        int semi = -1;
        const int limit = qMin(n, i + 12);
        for (int j = i + 1; j < limit; ++j) {
            const QChar d = text.at(j);
            if (d == QLatin1Char(';')) {
                semi = j;
                break;
            }
            if (!(d.isLetterOrNumber() || d == QLatin1Char('#')))
                break;
        }
        if (semi < 0) {
            out += c;
            ++i;
            continue;
        }

        const QString body = text.mid(i + 1, semi - i - 1);
        const QString verbatim = text.mid(i, semi - i + 1);
        if (body.isEmpty()) {
            out += verbatim;
            i = semi + 1;
            continue;
        }

        if (body.at(0) == QLatin1Char('#')) {
            const bool hex = body.size() > 1
                && (body.at(1) == QLatin1Char('x') || body.at(1) == QLatin1Char('X'));
            const QString digits = hex ? body.mid(2) : body.mid(1);
            bool ok = false;
            const uint value = hex ? digits.toUInt(&ok, 16) : digits.toUInt(&ok, 10);
            // Zero is not a character, a lone surrogate would corrupt the QString we hand to
            // the document, and over-long values are the same class of nonsense.
            if (!ok || digits.isEmpty() || value == 0u || value > 0x10FFFFu
                || (value >= 0xD800u && value <= 0xDFFFu)) {
                out += verbatim;
                i = semi + 1;
                continue;
            }
            if (value <= 0xFFFFu) {
                out += QChar(static_cast<char16_t>(value));
            } else {
                out += QChar(QChar::highSurrogate(value));
                out += QChar(QChar::lowSurrogate(value));
            }
            i = semi + 1;
            continue;
        }

        QString replacement;
        if (!namedEntity(body, &replacement)) {
            out += verbatim;
            i = semi + 1;
            continue;
        }
        out += replacement;
        i = semi + 1;
    }
    return out;
}

// ---------------------------------------------------------------------------
// HTML -> text
// ---------------------------------------------------------------------------

inline bool isAsciiLetter(QChar ch)
{
    return (ch.unicode() >= u'a' && ch.unicode() <= u'z')
        || (ch.unicode() >= u'A' && ch.unicode() <= u'Z');
}

inline bool isTagNameChar(QChar ch)
{
    const ushort u = ch.unicode();
    return (u >= u'a' && u <= u'z') || (u >= u'A' && u <= u'Z') || (u >= u'0' && u <= u'9')
        || ch == QLatin1Char('-') || ch == QLatin1Char('_') || ch == QLatin1Char(':');
}

struct TagScan
{
    QString name;
    bool closing = false;
    int end = 0;   // index just past '>'
};

// Attribute values may contain '>' (<a title="a > b">), which a naive indexOf('>') splits in
// the middle of the tag, then reads the tail of the attribute as page text. Quote tracking is
// the whole fix and costs nothing.
inline bool scanTag(const QString &src, int start, TagScan *out)
{
    int i = start + 1;
    bool closing = false;
    if (i < src.size() && src.at(i) == QLatin1Char('/')) {
        closing = true;
        ++i;
    }
    const int nameStart = i;
    while (i < src.size() && isTagNameChar(src.at(i)))
        ++i;
    if (i == nameStart)
        return false;

    const QString name = src.mid(nameStart, i - nameStart).toLower();
    QChar quote;
    for (; i < src.size(); ++i) {
        const QChar ch = src.at(i);
        if (!quote.isNull()) {
            if (ch == quote)
                quote = QChar();
            continue;
        }
        if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
            quote = ch;
            continue;
        }
        if (ch == QLatin1Char('>')) {
            out->name = name;
            out->closing = closing;
            out->end = i + 1;
            return true;
        }
    }
    return false;   // unterminated tag, or a quote left open to EOF
}

// Index of "</name" where the next character cannot continue the name, so "</paragraph>" is
// not taken as the end of "<para>".
inline int findCloseTag(const QString &src, int from, const QString &name)
{
    const QString needle = QStringLiteral("</") + name;
    int pos = from;
    while (pos < src.size()) {
        pos = src.indexOf(needle, pos, Qt::CaseInsensitive);
        if (pos < 0)
            return -1;
        const int after = pos + needle.size();
        if (after >= src.size() || !isTagNameChar(src.at(after)))
            return pos;
        pos = after;
    }
    return -1;
}

// Same for the opening form, used while counting nesting depth. The needle carries the name,
// so "</name" cannot match it (the character after '<' is '/', not the first name letter).
inline int findOpenTag(const QString &src, int from, const QString &name)
{
    const QString needle = QStringLiteral("<") + name;
    int pos = from;
    while (pos < src.size()) {
        pos = src.indexOf(needle, pos, Qt::CaseInsensitive);
        if (pos < 0)
            return -1;
        const int after = pos + needle.size();
        if (after >= src.size() || !isTagNameChar(src.at(after)))
            return pos;
        pos = after;
    }
    return -1;
}

inline int indexPastTagEnd(const QString &src, int tagStart)
{
    const int gt = src.indexOf(QLatin1Char('>'), tagStart);
    return (gt < 0) ? src.size() : gt + 1;
}

// Line breaks a tag boundary contributes. Two = paragraph separation (this is what makes a
// documentation page readable to a model instead of one long line); one = soft break; zero =
// inline. Unlisted tags are inline - the conservative default, because guessing wrong here
// adds whitespace, not lost content.
inline int blockBreaksFor(const QString &name)
{
    static const QStringList paragraph = {
        QStringLiteral("p"), QStringLiteral("div"), QStringLiteral("pre"),
        QStringLiteral("blockquote"), QStringLiteral("h1"), QStringLiteral("h2"),
        QStringLiteral("h3"), QStringLiteral("h4"), QStringLiteral("h5"),
        QStringLiteral("h6"), QStringLiteral("table"), QStringLiteral("thead"),
        QStringLiteral("tbody"), QStringLiteral("tfoot"), QStringLiteral("ul"),
        QStringLiteral("ol"), QStringLiteral("dl"), QStringLiteral("section"),
        QStringLiteral("article"), QStringLiteral("aside"), QStringLiteral("header"),
        QStringLiteral("footer"), QStringLiteral("nav"), QStringLiteral("main"),
        QStringLiteral("figure"), QStringLiteral("figcaption"), QStringLiteral("form"),
        QStringLiteral("fieldset"), QStringLiteral("address"), QStringLiteral("details"),
        QStringLiteral("summary"), QStringLiteral("dialog"), QStringLiteral("body"),
        QStringLiteral("html"), QStringLiteral("hr")
    };
    static const QStringList line = {
        QStringLiteral("li"), QStringLiteral("tr"), QStringLiteral("dt"),
        QStringLiteral("dd"), QStringLiteral("br")
    };
    if (paragraph.contains(name))
        return 2;
    if (line.contains(name))
        return 1;
    return 0;
}

// Elements whose children are never prose for this purpose. script/style are raw text in
// HTML - the first closing tag wins and nesting is not a thing - so they close on first
// match. The rest are ordinary containers and count depth.
inline bool isRawSkipElement(const QString &name)
{
    static const QStringList names = { QStringLiteral("script"), QStringLiteral("style") };
    return names.contains(name);
}

inline bool isContainerSkipElement(const QString &name)
{
    static const QStringList names = {
        QStringLiteral("head"), QStringLiteral("title"), QStringLiteral("template"),
        QStringLiteral("svg"), QStringLiteral("iframe"), QStringLiteral("noscript"),
        QStringLiteral("canvas"), QStringLiteral("video"), QStringLiteral("audio"),
        QStringLiteral("select"), QStringLiteral("textarea"), QStringLiteral("math")
    };
    return names.contains(name);
}

// Tables must not collapse into one run-on line: cells separate with a space, rows with a
// newline. Without that, a plan table reads "Basic $9 Pro $19" and the model happily assigns
// the wrong price to the wrong plan.
inline bool isCellTag(const QString &name)
{
    return name == QLatin1String("td") || name == QLatin1String("th");
}

inline QString htmlToText(const QString &html)
{
    // Local writer type: header-only code must not leak a class into every TU that includes
    // this header.
    struct Writer {
        QString out;
        int pendingBreaks = 0;   // 1 or 2, flushed before the next visible glyph
        bool pendingSpace = false;
        bool inPre = false;
        bool preLeadingBreak = true;

        void addBreaks(int count)
        {
            if (count <= 0)
                return;
            if (inPre) {
                out += QString(count, QLatin1Char('\n'));
                pendingBreaks = 0;
                pendingSpace = false;
                return;
            }
            // Breaks separate content. A block tag at the very start of a document (the normal
            // case: <html><body><p>) must not open the extracted text with blank lines, or every
            // leading-whitespace judgement downstream fires on the payload instead of the page.
            if (out.isEmpty())
                return;
            if (pendingBreaks < count)
                pendingBreaks = count;
            pendingSpace = false;
        }

        void addSpace()
        {
            if (inPre) {
                out += QLatin1Char(' ');
                return;
            }
            if (!out.isEmpty() && pendingBreaks == 0)
                pendingSpace = true;
        }

        void glyphs(const QString &decoded)
        {
            for (const QChar ch : decoded) {
                if (ch == QLatin1Char('\r'))
                    continue;              // CR is a line-ending artifact, never content
                if (inPre) {
                    // The verbatim branch appends immediately, so anything still pending from
                    // the tag that opened <pre> (or from the block before it) has to be
                    // committed here or the code block glues itself to the preceding text.
                    if (pendingBreaks > 0) {
                        out += QString(pendingBreaks, QLatin1Char('\n'));
                        pendingBreaks = 0;
                        pendingSpace = false;
                    }
                    if (preLeadingBreak) {
                        // HTML drops the first newline right after <pre>; keeping it would
                        // start every code block with a blank line.
                        if (ch == QLatin1Char('\n'))
                            continue;
                        preLeadingBreak = false;
                    }
                    out += ch;
                    continue;
                }
                const ushort u = ch.unicode();
                if (u == u' ' || u == u'\t' || u == u'\n' || u == 0x00A0 || u == 0x2002
                    || u == 0x2003 || u == 0x2009) {
                    if (!out.isEmpty() && pendingBreaks == 0)
                        pendingSpace = true;
                    continue;
                }
                if (pendingBreaks > 0) {
                    out += QString(pendingBreaks, QLatin1Char('\n'));
                    pendingBreaks = 0;
                    pendingSpace = false;
                } else if (pendingSpace) {
                    out += QLatin1Char(' ');
                    pendingSpace = false;
                }
                out += ch;
            }
        }
    };

    Writer w;
    int i = 0;
    const int n = html.size();
    while (i < n) {
        if (html.at(i) != QLatin1Char('<')) {
            // Text is decoded in bulk up to the next '<': an entity never spans a tag
            // boundary, and decoding a run beats re-entering the scanner per character.
            int next = html.indexOf(QLatin1Char('<'), i);
            if (next < 0)
                next = n;
            w.glyphs(decodeEntities(html.mid(i, next - i)));
            i = next;
            continue;
        }

        if (html.mid(i, 4) == QLatin1String("<!--")) {
            const int end = html.indexOf(QLatin1String("-->"), i + 4);
            // Unterminated comment: an HTML parser also treats the remainder as a comment,
            // so dropping it is fidelity, not loss.
            i = (end < 0) ? n : end + 3;
            continue;
        }
        if (html.mid(i, 2) == QLatin1String("<!") || html.mid(i, 2) == QLatin1String("<?")) {
            i = indexPastTagEnd(html, i);          // doctype / processing instruction
            continue;
        }

        const bool nextIsSlash = (i + 1 < n) && (html.at(i + 1) == QLatin1Char('/'));
        const int nameAt = i + 1 + (nextIsSlash ? 1 : 0);
        if (nameAt >= n || !isAsciiLetter(html.at(nameAt))) {
            // Not a tag: a literal '<' in prose ("if a < b"). Emitting it as text is the only
            // answer that loses nothing; dropping it would silently edit the page.
            w.glyphs(QStringLiteral("<"));
            ++i;
            continue;
        }

        TagScan tag;
        if (!scanTag(html, i, &tag)) {
            // An unterminated tag runs to the end of the document, so there is no following
            // content to preserve. Consuming the remainder matches a browser.
            i = n;
            continue;
        }
        i = tag.end;

        if (!tag.closing) {
            if (isRawSkipElement(tag.name)) {
                const int close = findCloseTag(html, i, tag.name);
                // An unterminated raw-text element swallows the rest of the document, exactly as
                // a browser parses it. Resuming the scan here would leak CSS or JS into the
                // answer, which is the one thing this branch exists to prevent.
                if (close < 0) {
                    i = n;
                    continue;
                }
                i = indexPastTagEnd(html, close);
                continue;
            }
            if (isContainerSkipElement(tag.name)) {
                int depth = 1;
                int pos = i;
                int closeAt = -1;
                while (pos < html.size() && depth > 0) {
                    const int open = findOpenTag(html, pos, tag.name);
                    const int close = findCloseTag(html, pos, tag.name);
                    if (close < 0)
                        break;
                    if (open >= 0 && open < close) {
                        ++depth;
                        pos = open + tag.name.size() + 1;
                    } else {
                        --depth;
                        if (depth == 0) {
                            closeAt = close;
                            break;
                        }
                        pos = close + tag.name.size() + 2;
                    }
                }
                // Unbalanced container: skip the opening tag only and keep parsing, so an
                // unclosed <template> cannot delete the rest of the page.
                if (closeAt >= 0)
                    i = indexPastTagEnd(html, closeAt);
                continue;
            }
        } else if (isRawSkipElement(tag.name) || isContainerSkipElement(tag.name)) {
            // A stray closing tag for a skipped element (its opening partner was the real
            // boundary) - nothing to do, its content was already dropped.
            continue;
        }

        if (tag.name == QLatin1String("pre")) {
            if (!tag.closing) {
                w.addBreaks(2);
                w.inPre = true;
                w.preLeadingBreak = true;
            } else {
                w.inPre = false;
                w.preLeadingBreak = false;
                w.addBreaks(2);
            }
            continue;
        }
        if (isCellTag(tag.name)) {
            w.addSpace();
            continue;
        }
        w.addBreaks(blockBreaksFor(tag.name));
    }

    while (w.out.endsWith(QLatin1Char(' ')) || w.out.endsWith(QLatin1Char('\n')))
        w.out.chop(1);
    return w.out;
}

inline QString collapseSpaces(const QString &text)
{
    QStringList words;
    QString current;
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if (u == u' ' || u == u'\t' || u == u'\n' || u == u'\r' || u == 0x00A0) {
            if (!current.isEmpty()) {
                words.append(current);
                current.clear();
            }
            continue;
        }
        current += ch;
    }
    if (!current.isEmpty())
        words.append(current);
    return words.join(QLatin1Char(' '));
}

// The page <title>, for the receipt header. Empty is a normal answer (plenty of documents
// have no title); the caller omits the line instead of printing "Title: ".
inline QString pageTitle(const QString &html)
{
    const int open = findOpenTag(html, 0, QStringLiteral("title"));
    if (open < 0)
        return QString();
    const int from = indexPastTagEnd(html, open);
    const int close = findCloseTag(html, from, QStringLiteral("title"));
    const int end = (close < 0) ? html.size() : close;
    if (end <= from)
        return QString();
    // Decode first, then collapse: "&amp;&nbsp;&amp;" is one space in a browser and must read
    // the same way here.
    return collapseSpaces(decodeEntities(html.mid(from, end - from)));
}

// ---------------------------------------------------------------------------
// Receipt shape (pure string assembly, so the header the model reads is pinned too)
// ---------------------------------------------------------------------------

// `format` names the extraction that produced the body ("markdown" for an HTML page, "text"
// for a plain body). It is optional and omitted when empty, so a caller that has nothing to
// say about the shape gets the byte-identical receipt it always got. The line exists because
// a model that sees "# Heading" and "[link](url)" needs to know it is looking at markdown
// before it decides to quote or follow it.
inline QString successReceipt(const QString &url, int status, const QString &contentType,
                             const QString &title, ContentKind kind, const QString &fullText,
                             int maxChars, const QString &format = QString())
{
    const QString body = clampToBudget(fullText, maxChars);
    QStringList lines;
    lines << QStringLiteral("Fetched: ") + url;
    if (status > 0)
        lines << QStringLiteral("Status: %1").arg(status);
    if (!contentType.trimmed().isEmpty())
        lines << QStringLiteral("Content-Type: ") + contentType.trimmed();
    lines << QStringLiteral("Kind: ") + kindLabel(kind);
    if (!format.trimmed().isEmpty())
        lines << QStringLiteral("Format: ") + format.trimmed();
    if (!title.trimmed().isEmpty())
        lines << QStringLiteral("Title: ") + title;

    if (body.size() < fullText.size()) {
        // Worded like ProjectInstructions::formatSection on purpose: a truncated receipt that
        // does not say so reads as "I have the whole page", and the model then answers about
        // the part we dropped.
        lines << QStringLiteral("Extracted: %1 characters (first %1 of %2 characters shown)")
                     .arg(body.size())
                     .arg(fullText.size());
    } else {
        lines << QStringLiteral("Extracted: %1 characters").arg(body.size());
    }

    return lines.join(QLatin1Char('\n')) + QStringLiteral("\n---\n") + body;
}

// Plain-text pages bypass extraction but not the receipt or the budget: the header is what
// tells the model the fetch worked, and silent truncation would apply to text just the same.
inline QString plainReceipt(const QString &url, int status, const QString &contentType,
                           const QString &text, int maxChars)
{
    return successReceipt(url, status, contentType, QString(), ContentKind::PlainText,
                          text, maxChars);
}

} // namespace WebRules

#endif // WEBRULES_H
