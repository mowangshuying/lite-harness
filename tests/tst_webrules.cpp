// tst_webrules.cpp - direct tests for src/WebRules.h (web_fetch network batch).
//
// Why this suite exists: WebFetcher.cpp links Qt6::Network and therefore cannot enter the
// QtCore-only test target, so the entire "what does the model get to read" decision surface
// was pulled into a pure header precisely so it could be tested here. Every gate that the
// network side consumes is asserted against its literal values, never against a re-typed
// formula.
//
// Negative assertions outnumber the positive ones on purpose (same discipline as
// tst_imageattach's name-shape group and tst_updaterules' zip-slip group): the failure modes
// of this module are "refused something it should have fetched" (annoying, visible) and far
// worse "fetched something it should have refused" (a localhost port scan dressed up as
// documentation reading, a 400 MB download, an unhandled crash mid-parse).
//
// Zero fixture: WebRules performs no IO and no name resolution, so nothing here depends on
// LITE_TEST_TMPROOT and the whole group runs in every environment.

#include "TestHarness.h"

#include "WebRules.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonValue>
#include <QString>
#include <QStringList>

namespace {

using WebRules::ContentKind;
using WebRules::HostGuard;
using WebRules::SizeGate;
using WebRules::UrlIssue;
using TestHarness::check;

// Shared assumption of the gate groups below: the caps live in AgentConstants.h and the
// boundary tests are written against them. If a constant moves, these assertions move with
// it because they read the same single source instead of re-typing a literal.
void testUrlNormalization()
{
    // A scheme-less host is what models type most often. Assuming https rather than
    // rejecting is the decision; these three pins are the whole contract of that decision.
    check(WebRules::normalizeUrl(QStringLiteral("example.com/x"))
              == QStringLiteral("https://example.com/x"),
          "webrules: bare host gains https");
    check(WebRules::normalizeUrl(QStringLiteral("  example.com  "))
              == QStringLiteral("https://example.com"),
          "webrules: surrounding blanks trimmed");
    check(WebRules::normalizeUrl(QStringLiteral("//example.com/a"))
              == QStringLiteral("https://example.com/a"),
          "webrules: protocol-relative gains https");
    // Already-specified schemes pass through untouched - including the one this tool will
    // later refuse on purpose. Normalization is not validation; conflating the two is how a
    // validator ends up silently rewriting the thing it was supposed to reject.
    check(WebRules::normalizeUrl(QStringLiteral("http://example.com"))
              == QStringLiteral("http://example.com"),
          "webrules: existing http scheme preserved");
    check(WebRules::normalizeUrl(QStringLiteral("file:///etc/passwd"))
              == QStringLiteral("file:///etc/passwd"),
          "webrules: non-http scheme not rewritten");
    check(WebRules::normalizeUrl(QString()).isEmpty(),
          "webrules: empty input stays empty");
    check(WebRules::normalizeUrl(QStringLiteral("   ")).isEmpty(),
          "webrules: blank input collapses to empty");
}

void testUrlValidation()
{
    check(WebRules::urlIssue(WebRules::normalizeUrl(QStringLiteral("example.com/docs")))
              == UrlIssue::None,
          "webrules: bare https host accepted");
    check(WebRules::urlIssue(QStringLiteral("https://example.com/a?b=1#frag")) == UrlIssue::None,
          "webrules: query and fragment accepted");
    check(WebRules::urlIssue(QStringLiteral("http://example.com:8080/x")) == UrlIssue::None,
          "webrules: explicit port accepted");

    // Empty and blank are the two shapes of "the model passed nothing".
    check(WebRules::urlIssue(QString()) == UrlIssue::Empty,
          "webrules: empty rejected");
    // Blank input is only empty *after* normalization: urlIssue itself is a per-character
    // checker and never trims (the host always feeds it normalizeUrl's output, which does).
    check(WebRules::urlIssue(WebRules::normalizeUrl(QStringLiteral("   "))) == UrlIssue::Empty,
          "webrules: blanks rejected as empty");
    check(WebRules::urlIssue(QStringLiteral("   ")) == UrlIssue::HasWhitespace,
          "webrules: urlIssue does not trim, it reports");

    // Whitespace inside a URL is never accidental in a useful way: it is either a truncated
    // copy-paste or an injection attempt.
    check(WebRules::urlIssue(QStringLiteral("https://exa mple.com")) == UrlIssue::HasWhitespace,
          "webrules: inner space rejected");
    check(WebRules::urlIssue(QStringLiteral("https://exa\tmple.com")) == UrlIssue::HasWhitespace,
          "webrules: inner tab rejected");
    check(WebRules::urlIssue(QStringLiteral("https://exa\nmple.com")) == UrlIssue::HasControlChar,
          "webrules: inner newline rejected as control");
    // A raw CR is the request-splitting character. It must not reach the wire, and the
    // message must name the problem rather than say "invalid URL".
    check(WebRules::urlIssue(QStringLiteral("https://example.com/a\r\nX-Injected: 1"))
              == UrlIssue::HasControlChar,
          "webrules: CRLF injection rejected as control");
    check(WebRules::urlIssue(QString::fromUtf8("https://example.com/a\x01" "b"))
              == UrlIssue::HasControlChar,
          "webrules: low control byte rejected");

    // Oversized: the ceiling is a constant, so the test moves with it.
    check(WebRules::urlIssue(QStringLiteral("https://example.com/")
                             + QString(AgentConst::kWebMaxUrlLength, QLatin1Char('a')))
              == UrlIssue::TooLong,
          "webrules: oversized URL rejected");
    check(WebRules::urlIssue(QStringLiteral("https://example.com/")
                             + QString(AgentConst::kWebMaxUrlLength - 20, QLatin1Char('a')))
              == UrlIssue::None,
          "webrules: just under the size ceiling accepted");

    // Everything that is not http/https: the point of listing them individually is that a
    // regression turning "scheme is unconstrained" back on shows up as exactly one red
    // assertion naming which family leaked.
    check(WebRules::urlIssue(QStringLiteral("file:///etc/passwd")) == UrlIssue::NotHttp,
          "webrules: file scheme rejected");
    check(WebRules::urlIssue(QStringLiteral("gopher://example.com/1")) == UrlIssue::NotHttp,
          "webrules: gopher scheme rejected");
    check(WebRules::urlIssue(QStringLiteral("ftp://example.com/x")) == UrlIssue::NotHttp,
          "webrules: ftp scheme rejected");
    // The data URL shape that would exfiltrate a whole file into the request line.
    check(WebRules::urlIssue(QStringLiteral("data:text/html;base64,PHNjcmlwdD4="))
              == UrlIssue::NotHttp,
          "webrules: data scheme rejected");
    check(WebRules::urlIssue(QStringLiteral("javascript:alert(1)")) == UrlIssue::NotHttp,
          "webrules: javascript scheme rejected");
    check(WebRules::urlIssue(QStringLiteral("vscode://file/etc")) == UrlIssue::NotHttp,
          "webrules: custom protocol rejected");
    // Case must not open a hole: QUrl lowercases the scheme, so the check is case-insensitive
    // by construction and this pin catches a future rewrite that compares raw text.
    check(WebRules::urlIssue(QStringLiteral("HTTPS://example.com")) == UrlIssue::None,
          "webrules: uppercase scheme normalized");

    // Credentials in a URL are never needed for documentation reading, and Qt propagates
    // them onto every same-host redirect.
    check(WebRules::urlIssue(QStringLiteral("https://user:pass@example.com"))
              == UrlIssue::HasUserInfo,
          "webrules: password in URL rejected");
    check(WebRules::urlIssue(QStringLiteral("https://user@example.com")) == UrlIssue::HasUserInfo,
          "webrules: user-only info rejected");
    // The judgment is on the parsed authority, not a raw '@' scan. jsdelivr-style version
    // specifiers and email-ish path segments are legal URL content, and a whole-string scan
    // refused them (this harness lost a real fetch to "cdn.jsdelivr.net/gh/sst/opencode@dev/…").
    check(WebRules::urlIssue(QStringLiteral("https://cdn.jsdelivr.net/gh/sst/opencode@dev/x.ts"))
              == UrlIssue::None,
          "webrules: '@' in the path is not credentials");
    check(WebRules::urlIssue(QStringLiteral("https://e.com/a?mailto=x@y.dev")) == UrlIssue::None,
          "webrules: '@' in the query is not credentials");
    check(WebRules::urlIssue(QStringLiteral("https://user:pass@e.com/a@b"))
              == UrlIssue::HasUserInfo,
          "webrules: real credentials still rejected when the path also has an '@'");

    // "example.com:8080" is a host:port pair, not a URL: QUrl reads it as a relative reference
    // with scheme "example.com". The documented decision is to assume https for anything
    // scheme-less, so what matters is that the composed path yields a fetchable URL.
    check(WebRules::normalizeUrl(QStringLiteral("example.com:8080"))
              == QStringLiteral("https://example.com:8080"),
          "webrules: bare host:port gains https");
    check(WebRules::urlIssue(WebRules::normalizeUrl(QStringLiteral("example.com:8080")))
              == UrlIssue::None,
          "webrules: bare host:port is fetchable after normalization");

    // Malformed authority shapes must fall out as a rejection, never as a crash or an
    // "accepted" verdict with a garbage destination.
    check(WebRules::urlIssue(QStringLiteral("https://")) == UrlIssue::MissingHost,
          "webrules: scheme only rejected");
    check(WebRules::urlIssue(QStringLiteral("https://:8080/x")) == UrlIssue::MissingHost,
          "webrules: empty authority rejected");
    check(WebRules::urlIssue(QStringLiteral("not a url at all")) == UrlIssue::HasWhitespace,
          "webrules: prose rejected");
}

void testCheckedUrl()
{
    QString target;
    check(WebRules::checkedUrl(QStringLiteral("example.com/a"), &target).isEmpty()
              && target == QStringLiteral("https://example.com/a"),
          "webrules: checkedUrl returns normalized on success");

    const QString bad = WebRules::checkedUrl(QStringLiteral("file:///etc/passwd"), &target);
    check(bad.startsWith(QStringLiteral("Error: ")),
          "webrules: checkedUrl failure text is Error: prefixed");
    check(bad.contains(QStringLiteral("web_fetch")),
          "webrules: checkedUrl failure names the tool");
    check(bad.contains(QStringLiteral("http")),
          "webrules: checkedUrl failure states the scheme rule");

    QString untouched = QStringLiteral("sentinel");
    WebRules::checkedUrl(QStringLiteral(""), &untouched);
    check(untouched == QStringLiteral("sentinel"),
          "webrules: checkedUrl leaves the output on failure");
}

void testHostGuard()
{
    // Loopback, in the forms a human would actually type.
    check(WebRules::hostGuard(QStringLiteral("localhost")) == HostGuard::Loopback,
          "webrules: localhost is loopback");
    check(WebRules::hostGuard(QStringLiteral("LOCALHOST")) == HostGuard::Loopback,
          "webrules: host guard is case-insensitive");
    check(WebRules::hostGuard(QStringLiteral("api.localhost")) == HostGuard::Loopback,
          "webrules: .localhost suffix is loopback");
    check(WebRules::hostGuard(QStringLiteral("127.0.0.1")) == HostGuard::Loopback,
          "webrules: 127.0.0.1 is loopback");
    check(WebRules::hostGuard(QStringLiteral("127.255.255.255")) == HostGuard::Loopback,
          "webrules: whole 127/8 is loopback");
    check(WebRules::hostGuard(QStringLiteral("::1")) == HostGuard::Loopback,
          "webrules: IPv6 ::1 is loopback");
    check(WebRules::hostGuard(QStringLiteral("[::1]")) == HostGuard::Loopback,
          "webrules: bracketed IPv6 literal guarded");
    check(WebRules::hostGuard(QStringLiteral("0:0:0:0:0:0:0:1")) == HostGuard::Loopback,
          "webrules: expanded IPv6 loopback guarded");

    // The private ranges - the actual reason this guard exists, since internal admin
    // interfaces are the interesting targets.
    check(WebRules::hostGuard(QStringLiteral("10.0.0.1")) == HostGuard::PrivateRange,
          "webrules: 10/8 private");
    check(WebRules::hostGuard(QStringLiteral("10.255.255.255")) == HostGuard::PrivateRange,
          "webrules: 10/8 upper bound private");
    check(WebRules::hostGuard(QStringLiteral("172.16.0.1")) == HostGuard::PrivateRange,
          "webrules: 172.16/12 lower bound private");
    check(WebRules::hostGuard(QStringLiteral("172.31.255.255")) == HostGuard::PrivateRange,
          "webrules: 172.16/12 upper bound private");
    // The boundary pair that catches an off-by-one on the mask: 172.32 is NOT private.
    check(WebRules::hostGuard(QStringLiteral("172.32.0.1")) == HostGuard::Allowed,
          "webrules: 172.32 is not private");
    check(WebRules::hostGuard(QStringLiteral("192.168.1.1")) == HostGuard::PrivateRange,
          "webrules: 192.168/16 private");
    check(WebRules::hostGuard(QStringLiteral("192.167.1.1")) == HostGuard::Allowed,
          "webrules: 192.167 is not private");

    // Link-local carries the cloud metadata endpoint; getting this wrong is how a "read the
    // docs" request turns into stolen instance credentials.
    check(WebRules::hostGuard(QStringLiteral("169.254.169.254")) == HostGuard::LinkLocal,
          "webrules: metadata address is link-local");
    check(WebRules::hostGuard(QStringLiteral("169.254.1.1")) == HostGuard::LinkLocal,
          "webrules: 169.254/16 link-local");
    check(WebRules::hostGuard(QStringLiteral("fe80::1")) == HostGuard::LinkLocal,
          "webrules: IPv6 link-local blocked");
    check(WebRules::hostGuard(QStringLiteral("fc00::1")) == HostGuard::UniqueLocal,
          "webrules: IPv6 unique-local blocked");
    check(WebRules::hostGuard(QStringLiteral("fd12:3456::1")) == HostGuard::UniqueLocal,
          "webrules: IPv6 ULA second value blocked");

    // 纵深网段（字面 IP 门补齐）：CGNAT 100.64/10、基准测试 198.18/15 归私网；组播/保留/广播
    // 归 Reserved；边界对钉住掩码差一。
    check(WebRules::hostGuard(QStringLiteral("100.64.0.1")) == HostGuard::PrivateRange,
          "webrules: 100.64/10 lower bound private");
    check(WebRules::hostGuard(QStringLiteral("100.127.255.255")) == HostGuard::PrivateRange,
          "webrules: 100.64/10 upper bound private");
    check(WebRules::hostGuard(QStringLiteral("100.63.255.255")) == HostGuard::Allowed,
          "webrules: 100.63 is not CGNAT");
    check(WebRules::hostGuard(QStringLiteral("100.128.0.1")) == HostGuard::Allowed,
          "webrules: 100.128 is not CGNAT");
    check(WebRules::hostGuard(QStringLiteral("198.18.0.1")) == HostGuard::PrivateRange
              && WebRules::hostGuard(QStringLiteral("198.19.255.255")) == HostGuard::PrivateRange,
          "webrules: 198.18/15 benchmarking private");
    check(WebRules::hostGuard(QStringLiteral("198.20.0.1")) == HostGuard::Allowed,
          "webrules: 198.20 is not benchmarking");
    check(WebRules::hostGuard(QStringLiteral("224.0.0.1")) == HostGuard::Reserved
              && WebRules::hostGuard(QStringLiteral("239.255.255.255")) == HostGuard::Reserved,
          "webrules: 224/4 multicast reserved");
    check(WebRules::hostGuard(QStringLiteral("240.0.0.1")) == HostGuard::Reserved
              && WebRules::hostGuard(QStringLiteral("255.255.255.255")) == HostGuard::Reserved,
          "webrules: 240/4 reserved and broadcast reserved");
    check(WebRules::hostGuard(QStringLiteral("223.255.255.255")) == HostGuard::Allowed,
          "webrules: just below multicast still allowed");
    check(WebRules::hostGuard(QStringLiteral("fec0::1")) == HostGuard::PrivateRange
              && WebRules::hostGuard(QStringLiteral("feff::1")) == HostGuard::PrivateRange,
          "webrules: fec0::/10 site-local private");
    check(WebRules::hostGuard(QStringLiteral("ff02::1")) == HostGuard::Reserved,
          "webrules: ff00::/8 multicast reserved");
    check(WebRules::hostGuard(QStringLiteral("64:ff9b::7f00:1")) == HostGuard::Loopback,
          "webrules: NAT64 embedded 127.0.0.1 blocked via v4 gate");
    check(WebRules::hostGuard(QStringLiteral("64:ff9b::a00:1")) == HostGuard::PrivateRange,
          "webrules: NAT64 embedded 10.0.0.1 blocked via v4 gate");
    check(WebRules::hostGuard(QStringLiteral("64:ff9b::808:808")) == HostGuard::Allowed,
          "webrules: NAT64 embedded public address allowed");
    check(WebRules::hostGuard(QStringLiteral("2002:7f00:1::")) == HostGuard::Loopback,
          "webrules: 6to4 embedded 127.0.0.1 blocked via v4 gate");
    check(WebRules::hostGuard(QStringLiteral("2002:808:808::")) == HostGuard::Allowed,
          "webrules: 6to4 embedded public address allowed");
    check(!WebRules::hostGuardTextFor(QStringLiteral("http://224.0.0.1/")).isEmpty(),
          "webrules: reserved range gets refusal text");

    // "Unspecified" as a destination means "this host" on several stacks.
    check(WebRules::hostGuard(QStringLiteral("0.0.0.0")) == HostGuard::Unspecified,
          "webrules: 0.0.0.0 unspecified");
    check(WebRules::hostGuard(QStringLiteral("::")) == HostGuard::Unspecified,
          "webrules: IPv6 unspecified");
    check(WebRules::hostGuard(QStringLiteral("0")) == HostGuard::Unspecified,
          "webrules: bare zero host is the unspecified address");

    // Integer IP forms: every stack that accepts them resolves these to loopback / 10.0.0.1.
    // Without this, the guard is decoration - the address is blocked only in the notation
    // the user happened to write.
    check(WebRules::hostGuard(QStringLiteral("2130706433")) == HostGuard::Loopback,
          "webrules: decimal IPv4 literal resolves");
    check(WebRules::hostGuard(QStringLiteral("0x7f000001")) == HostGuard::Loopback,
          "webrules: hex IPv4 literal resolves");
    check(WebRules::hostGuard(QStringLiteral("127.1")) == HostGuard::Loopback,
          "webrules: two-part shorthand loopback");
    check(WebRules::hostGuard(QStringLiteral("10.1")) == HostGuard::PrivateRange,
          "webrules: two-part shorthand private");
    check(WebRules::hostGuard(QStringLiteral("0177.0.0.1")) == HostGuard::Loopback,
          "webrules: octal IPv4 octet resolves");
    check(WebRules::hostGuard(QStringLiteral("0x7f.0.0.1")) == HostGuard::Loopback,
          "webrules: hex IPv4 octet resolves");

    // IPv6 mapped and compatible forms: a firewall-reading human writes these to slip past a
    // prefix-string check, and the string "not-an-ip" must still resolve to Allowed so the
    // blocklist cannot be used to silence an ordinary host by malforming it.
    check(WebRules::hostGuard(QStringLiteral("::ffff:127.0.0.1")) == HostGuard::Loopback,
          "webrules: IPv4-mapped IPv6 loopback");
    check(WebRules::hostGuard(QStringLiteral("::ffff:10.0.0.1")) == HostGuard::PrivateRange,
          "webrules: IPv4-mapped IPv6 private");
    check(WebRules::hostGuard(QStringLiteral("::127.0.0.1")) == HostGuard::Loopback,
          "webrules: IPv4-compatible IPv6 loopback");
    check(WebRules::hostGuard(QStringLiteral("2001:db8::1")) == HostGuard::Allowed,
          "webrules: documentation IPv6 allowed");
    check(WebRules::hostGuard(QStringLiteral("example.com")) == HostGuard::Allowed,
          "webrules: ordinary domain allowed");
    check(WebRules::hostGuard(QStringLiteral("8.8.8.8")) == HostGuard::Allowed,
          "webrules: ordinary IPv4 allowed");
    check(WebRules::hostGuard(QStringLiteral("example.com.")) == HostGuard::Allowed,
          "webrules: trailing dot does not bypass the guard");
    check(WebRules::hostGuard(QStringLiteral("localhost.")) == HostGuard::Loopback,
          "webrules: trailing dot on localhost still loopback");
    // A zone id changes nothing about which host this is, but a naive parser reads "::1%lo"
    // as an unknown token and lets it through.
    check(WebRules::hostGuard(QStringLiteral("fe80::1%eth0")) == HostGuard::LinkLocal,
          "webrules: IPv6 zone id stripped before judging");
    // Malformed addresses must not become a bypass, and must not crash either.
    check(WebRules::hostGuard(QStringLiteral("999.999.999.999")) == HostGuard::Allowed,
          "webrules: out-of-range octets are not a literal IP");
    check(WebRules::hostGuard(QStringLiteral("10.0.0")) == HostGuard::PrivateRange,
          "webrules: three-part address still resolves privately");
    check(WebRules::hostGuard(QString()) == HostGuard::Allowed,
          "webrules: empty host not blocked here (validator owns it)");

    check(WebRules::isBlockedHost(QStringLiteral("127.0.0.1")),
          "webrules: isBlockedHost true for loopback");
    check(!WebRules::isBlockedHost(QStringLiteral("example.com")),
          "webrules: isBlockedHost false for public host");
}

void testHostGuardText()
{
    // The clause must state the reason for each rejection family. A model that gets back a
    // bare "not allowed" cannot decide whether to rephrase the URL or give up, so it retries.
    const QString loopback = WebRules::hostGuardClause(HostGuard::Loopback);
    check(!loopback.isEmpty(),
          "webrules: loopback clause explains itself");
    check(!WebRules::hostGuardClause(HostGuard::PrivateRange).isEmpty(),
          "webrules: private clause present");
    check(!WebRules::hostGuardClause(HostGuard::LinkLocal).isEmpty(),
          "webrules: link-local clause present");
    check(!WebRules::hostGuardClause(HostGuard::Unspecified).isEmpty(),
          "webrules: unspecified clause present");
    check(!WebRules::hostGuardClause(HostGuard::UniqueLocal).isEmpty(),
          "webrules: unique-local clause present");
    // "Allowed" must not produce a refusal line: an accidental non-empty string here would
    // turn every normal fetch into a rejection.
    check(WebRules::hostGuardClause(HostGuard::Allowed).isEmpty(),
          "webrules: allowed host has no clause");

    const QString line =
        WebRules::blockedHostText(QStringLiteral("127.0.0.1"), loopback);
    check(line.startsWith(QStringLiteral("Error: ")),
          "webrules: blocked host text is Error: prefixed");
    check(line.contains(QStringLiteral("web_fetch")),
          "webrules: blocked host text names the tool");
    check(line.contains(QStringLiteral("127.0.0.1")),
          "webrules: blocked host text quotes the host");

    // URL-level entry point used by the network side, including the IPv6 bracket form.
    check(WebRules::hostGuardTextFor(QStringLiteral("https://example.com/x")).isEmpty(),
          "webrules: no text for a public URL");
    check(WebRules::hostGuardTextFor(QStringLiteral("http://127.0.0.1:8080/admin"))
              .startsWith(QStringLiteral("Error: ")),
          "webrules: text for a loopback URL");
    check(WebRules::hostGuardTextFor(QStringLiteral("http://[::1]:6379/"))
              .startsWith(QStringLiteral("Error: ")),
          "webrules: text for a bracketed IPv6 URL");
    check(WebRules::hostGuardTextFor(QStringLiteral("http://169.254.169.254/latest/meta-data/"))
              .startsWith(QStringLiteral("Error: ")),
          "webrules: text for a metadata URL");
    check(WebRules::hostGuardTextFor(QString()).isEmpty(),
          "webrules: empty URL yields no host text");
}

void testRedirectRules()
{
    check(WebRules::withinRedirectBudget(0), "webrules: redirect budget at zero");
    check(WebRules::withinRedirectBudget(AgentConst::kWebMaxRedirects - 1),
          "webrules: redirect budget at the last allowed hop");
    check(!WebRules::withinRedirectBudget(AgentConst::kWebMaxRedirects),
          "webrules: redirect budget excludes the ceiling");
    check(!WebRules::withinRedirectBudget(AgentConst::kWebMaxRedirects + 1),
          "webrules: redirect budget past the ceiling");
    // A negative count would mean an unchecked "no redirects yet" sentinel reaching the
    // budget test; treating it as out of budget fails closed.
    check(!WebRules::withinRedirectBudget(-1), "webrules: negative redirect count refused");

    // Upgrades and same-scheme hops are fine; only https -> http is refused.
    check(WebRules::allowsSchemeDowngrade(QStringLiteral("https://a.com"),
                                          QStringLiteral("https://b.com")),
          "webrules: https to https allowed");
    check(WebRules::allowsSchemeDowngrade(QStringLiteral("http://a.com"),
                                          QStringLiteral("https://a.com")),
          "webrules: upgrade to https allowed");
    check(WebRules::allowsSchemeDowngrade(QStringLiteral("http://a.com"),
                                          QStringLiteral("http://b.com")),
          "webrules: http to http allowed");
    check(!WebRules::allowsSchemeDowngrade(QStringLiteral("https://a.com"),
                                           QStringLiteral("http://a.com/x")),
          "webrules: https to http refused");

    const QString downgrade = WebRules::downgradeText(QStringLiteral("https://a.com"),
                                                      QStringLiteral("http://a.com/x"));
    check(downgrade.startsWith(QStringLiteral("Error: ")),
          "webrules: downgrade text is Error: prefixed");
    check(downgrade.contains(QStringLiteral("http://a.com/x")),
          "webrules: downgrade text quotes the target");
    const QString loops = WebRules::tooManyRedirectsText(QStringLiteral("https://a.com"));
    check(loops.startsWith(QStringLiteral("Error: ")),
          "webrules: redirect-loop text is Error: prefixed");
    check(loops.contains(QStringLiteral("https://a.com")),
          "webrules: redirect-loop text quotes the URL");

    // The hop checks a redirect target with the same eyes as the original URL. Without this
    // the guard would be decoration: a public host answering "302 -> http://127.0.0.1/admin"
    // would walk straight through.
    check(WebRules::redirectTargetAllowed(QStringLiteral("https://other.com/page")),
          "webrules: ordinary redirect target allowed");
    check(!WebRules::redirectTargetAllowed(QStringLiteral("http://127.0.0.1/admin")),
          "webrules: redirect to loopback refused");
    check(!WebRules::redirectTargetAllowed(QStringLiteral("http://169.254.169.254/")),
          "webrules: redirect to metadata refused");
    check(!WebRules::redirectTargetAllowed(QStringLiteral("file:///etc/passwd")),
          "webrules: redirect to file refused");
    check(!WebRules::redirectTargetAllowed(QStringLiteral("https://user:pw@example.com")),
          "webrules: redirect with credentials refused");
    check(!WebRules::redirectTargetAllowed(QString()),
          "webrules: empty redirect target refused");
    // Uppercase scheme must not slip through a case-sensitive rejection branch.
    check(!WebRules::redirectTargetAllowed(QStringLiteral("FILE:///etc/passwd")),
          "webrules: uppercase non-http scheme refused");
    // A redirect pointing back at a different public host is still fine even if the source
    // was an IP literal; the rule is about the target, not about trust established earlier.
    check(WebRules::redirectTargetAllowed(QStringLiteral("https://8.8.8.8")),
          "webrules: redirect to public IPv4 allowed");
}

void testSizeGate()
{
    check(WebRules::withinByteCap(1), "webrules: single byte within cap");
    check(WebRules::withinByteCap(AgentConst::kWebMaxBytes),
          "webrules: exactly the cap is within");
    check(!WebRules::withinByteCap(AgentConst::kWebMaxBytes + 1),
          "webrules: one byte over the cap is out");
    // Zero and negative: a size-0 body is not "small", it is empty, and must not read as a
    // successfully fetched page.
    check(!WebRules::withinByteCap(0), "webrules: zero bytes not within cap");
    check(!WebRules::withinByteCap(-1), "webrules: negative bytes not within cap");

    check(WebRules::sizeGate(AgentConst::kWebMaxBytes) == SizeGate::Ok,
          "webrules: gate ok at the cap");
    check(WebRules::sizeGate(AgentConst::kWebMaxBytes + 1) == SizeGate::TooLarge,
          "webrules: gate too large one byte over");
    check(WebRules::sizeGate(0) == SizeGate::NoContent, "webrules: gate no content at zero");
    check(WebRules::sizeGate(-5) == SizeGate::NoContent,
          "webrules: negative treated as no content, not as too large");
    check(WebRules::sizeGate(4096) == SizeGate::Ok, "webrules: ordinary size ok");

    const QString tooLarge = WebRules::sizeGateText(SizeGate::TooLarge, 4000000);
    check(tooLarge.startsWith(QStringLiteral("Error: ")),
          "webrules: size text Error: prefixed");
    check(tooLarge.contains(QStringLiteral("web_fetch")), "webrules: size text names tool");
    check(WebRules::sizeGateText(SizeGate::TooLarge, 4000000)
              .contains(QStringLiteral("bytes")),
          "webrules: size text states the unit");
    // The number the user sees must be the configured ceiling, not a re-typed literal, or a
    // future cap change silently makes every size message wrong.
    check(tooLarge.contains(QString::number(AgentConst::kWebMaxBytes)),
          "webrules: size text quotes the configured cap");
    check(WebRules::sizeGateText(SizeGate::Ok, 100) != tooLarge,
          "webrules: ok gate produces no refusal");
    check(WebRules::sizeGateText(SizeGate::NoContent, 0) != tooLarge,
          "webrules: no-content gate not reported as too large");
}

void testCharBudget()
{
    check(WebRules::maxCharsFromArg(QJsonValue()) == AgentConst::kWebMaxCharsDefault,
          "webrules: absent max_chars uses the default");
    check(WebRules::maxCharsFromArg(QJsonValue(QJsonValue::Null)) == AgentConst::kWebMaxCharsDefault,
          "webrules: null max_chars uses the default");
    // Models pass numbers as strings about as often as as numbers; rejecting the string form
    // would silently ignore what the caller asked for.
    check(WebRules::maxCharsFromArg(QJsonValue(5000.0)) == 5000,
          "webrules: numeric max_chars honoured");
    check(WebRules::maxCharsFromArg(QJsonValue(QStringLiteral("5000"))) == 5000,
          "webrules: string max_chars honoured");
    check(WebRules::maxCharsFromArg(QJsonValue(QStringLiteral(" 5000 "))) == 5000,
          "webrules: string max_chars trimmed");
    check(WebRules::maxCharsFromArg(QJsonValue(1)) == AgentConst::kWebMaxCharsMin,
          "webrules: tiny budget clamped up");
    check(WebRules::maxCharsFromArg(QJsonValue(-100)) == AgentConst::kWebMaxCharsDefault,
          "webrules: zero-or-less falls back to default, not to minimum");
    check(WebRules::maxCharsFromArg(QJsonValue(0)) == AgentConst::kWebMaxCharsDefault,
          "webrules: explicit zero means unset");
    check(WebRules::maxCharsFromArg(QJsonValue(1000000000.0)) == AgentConst::kWebMaxCharsMax,
          "webrules: huge budget clamped down");
    check(WebRules::maxCharsFromArg(QJsonValue(QStringLiteral("banana")))
              == AgentConst::kWebMaxCharsDefault,
          "webrules: unparseable budget uses default");
    check(WebRules::maxCharsFromArg(QJsonValue(true)) == AgentConst::kWebMaxCharsDefault,
          "webrules: boolean budget ignored");
    check(WebRules::maxCharsFromArg(QJsonValue(QJsonArray())) == AgentConst::kWebMaxCharsDefault,
          "webrules: array budget ignored");
    check(WebRules::maxCharsFromArg(QJsonValue(1.5)) == 200,
          "webrules: fractional budget clamped, not rounded up");

    // Clamping must never cut between the two halves of a surrogate pair: an orphaned high
    // surrogate corrupts every character after the cut, which is worse than losing one char.
    const QString astral = QStringLiteral("ab") + QString::fromUcs4(U"😀")
                           + QStringLiteral("cd");
    check(WebRules::clampToBudget(astral, 3).size() == 2,
          "webrules: cut steps back off a high surrogate");
    check(WebRules::clampToBudget(astral, 3).endsWith(QStringLiteral("ab")),
          "webrules: stepped-back budget keeps whole pairs");
    check(WebRules::clampToBudget(astral, 4).size() == 4,
          "webrules: cut landing between pairs keeps them");
    check(WebRules::clampToBudget(QStringLiteral("short"), 100) == QStringLiteral("short"),
          "webrules: text under budget returned whole");
    check(WebRules::clampToBudget(QStringLiteral("abcdef"), 3) == QStringLiteral("abc"),
          "webrules: plain text cut at budget");
    check(WebRules::clampToBudget(QString(), 10).isEmpty(),
          "webrules: empty text stays empty");
    check(WebRules::clampToBudget(QStringLiteral("abc"), 0).isEmpty(),
          "webrules: zero budget yields nothing to show");
    check(WebRules::clampToBudget(QStringLiteral("abc"), -5).isEmpty(),
          "webrules: negative budget yields nothing, never the text");
}

void testContentKind()
{
    check(WebRules::kindForContentType(QStringLiteral("text/html")) == ContentKind::Html,
          "webrules: text/html is html");
    check(WebRules::kindForContentType(QStringLiteral("TEXT/HTML; charset=utf-8"))
              == ContentKind::Html,
          "webrules: html detected case-insensitively with parameters");
    check(WebRules::kindForContentType(QStringLiteral("application/xhtml+xml"))
              == ContentKind::Html,
          "webrules: xhtml is html");
    check(WebRules::kindForContentType(QStringLiteral("text/plain")) == ContentKind::PlainText,
          "webrules: text/plain passthrough");
    check(WebRules::kindForContentType(QStringLiteral("application/json"))
              == ContentKind::PlainText,
          "webrules: json passthrough");
    check(WebRules::kindForContentType(QStringLiteral("image/png")) == ContentKind::Image,
          "webrules: image refused by kind");
    check(WebRules::kindForContentType(QStringLiteral("application/pdf")) == ContentKind::Pdf,
          "webrules: pdf refused by kind");
    check(WebRules::kindForContentType(QStringLiteral("application/zip"))
              == ContentKind::OtherBinary,
          "webrules: zip refused as binary");
    check(WebRules::kindForContentType(QStringLiteral("video/mp4")) == ContentKind::OtherBinary,
          "webrules: video refused as binary");
    check(WebRules::kindForContentType(QString()) == ContentKind::Unknown,
          "webrules: missing content type is unknown");
    check(WebRules::kindForContentType(QStringLiteral("   ")) == ContentKind::Unknown,
          "webrules: blank content type is unknown");
    check(WebRules::kindForContentType(QStringLiteral("nonsense")) == ContentKind::Unknown,
          "webrules: unrecognized type is unknown not html");

    // A missing charset parameter must not change the kind.
    check(WebRules::kindForContentType(QStringLiteral("text/html;")) == ContentKind::Html,
          "webrules: html with bare parameter");
    check(WebRules::kindForContentType(QStringLiteral("text/plain;charset=UTF-8"))
              == ContentKind::PlainText,
          "webrules: text parameter form still text");

    check(WebRules::isReadableKind(ContentKind::Html), "webrules: html readable");
    check(WebRules::isReadableKind(ContentKind::PlainText), "webrules: text readable");
    // Sniffing happens earlier (dispatchKind), so a kind that is still Unknown here means there
    // was nothing to sniff at all. The gate is fail-closed: an unclassified body must not be
    // dumped into the conversation as if it were text.
    check(!WebRules::isReadableKind(ContentKind::Unknown),
          "webrules: unknown is not readable after sniffing");
    check(WebRules::dispatchKind(QString(), QByteArray()) == ContentKind::Unknown,
          "webrules: empty body with no type stays unknown");
    check(WebRules::dispatchKind(QString(), QByteArrayLiteral("<html><body>Hi"))
              == ContentKind::Html,
          "webrules: missing type sniffed as html from markup");
    check(!WebRules::isReadableKind(ContentKind::Image), "webrules: image not readable");
    check(!WebRules::isReadableKind(ContentKind::Pdf), "webrules: pdf not readable");
    check(!WebRules::isReadableKind(ContentKind::OtherBinary), "webrules: binary not readable");

    // Labels feed the refusal message, so each family must be nameable.
    check(!WebRules::kindLabel(ContentKind::Html).isEmpty(), "webrules: html labelled");
    check(!WebRules::kindLabel(ContentKind::Image).isEmpty(), "webrules: image labelled");
    check(!WebRules::kindLabel(ContentKind::Pdf).isEmpty(), "webrules: pdf labelled");
    check(!WebRules::kindLabel(ContentKind::OtherBinary).isEmpty(),
          "webrules: binary labelled");
    check(WebRules::kindLabel(ContentKind::Html) != WebRules::kindLabel(ContentKind::Pdf),
          "webrules: labels distinguish families");

    const QString unsupported = WebRules::unsupportedText(WebRules::kindLabel(ContentKind::Pdf));
    check(unsupported.startsWith(QStringLiteral("Error: ")),
          "webrules: unsupported text Error: prefixed");
    check(unsupported.contains(WebRules::kindLabel(ContentKind::Pdf)),
          "webrules: unsupported text echoes the kind");
    check(unsupported.contains(QStringLiteral("not saved")),
          "webrules: unsupported text promises nothing was written");

    // The declared type wins: an HTML page whose body starts with binary noise is still HTML
    // per the server, and trusting the sniff over the header would mis-file real documents.
    check(WebRules::dispatchKind(QStringLiteral("text/html"), QByteArray("\x89" "PNG junk", 8))
              == ContentKind::Html,
          "webrules: declared type wins over sniff");
    check(WebRules::dispatchKind(QStringLiteral("text/plain"),
                                 QByteArray("hello", 5)) == ContentKind::PlainText,
          "webrules: declared text wins over sniff");
    check(WebRules::dispatchKind(QStringLiteral("image/jpeg"), QByteArray("junk"))
              == ContentKind::Image,
          "webrules: declared image wins over sniff");
}

void testSniffing()
{
    // No declared type: the head has to speak for itself. Reuse of the image magic table is
    // the point - two tables would eventually disagree about what a PNG is.
    check(WebRules::dispatchKind(QString(), QByteArray("\x89" "PNG\r\n\x1a\n" "junk", 12))
              == ContentKind::Image,
          "webrules: PNG magic sniffed");
    check(WebRules::dispatchKind(QString(), QByteArray("\xff\xd8\xff" "junk", 5))
              == ContentKind::Image,
          "webrules: JPEG magic sniffed");
    check(WebRules::dispatchKind(QString(), QByteArray("%PDF-1.7", 8)) == ContentKind::Pdf,
          "webrules: PDF magic sniffed");
    check(WebRules::dispatchKind(QString(), QByteArray("<!DOCTYPE html>\n<p>Hi</p>", 20))
              == ContentKind::Html,
          "webrules: doctype sniffed as html");
    check(WebRules::dispatchKind(QString(), QByteArray("<html><body>x</body></html>", 25))
              == ContentKind::Html,
          "webrules: html element sniffed");
    check(WebRules::dispatchKind(QString(), QByteArray("just words, no markup", 21))
              == ContentKind::PlainText,
          "webrules: plain text sniffed");
    check(WebRules::dispatchKind(QString(), QByteArray()) == ContentKind::Unknown,
          "webrules: empty head is unknown");
    // A NUL byte in the first bytes is the classic binary marker; reading it as text would
    // hand the model a wall of replacement characters.
    check(WebRules::dispatchKind(QString(), QByteArray("ab\x00" "cd", 4))
              != ContentKind::PlainText,
          "webrules: NUL byte not sniffed as text");
    check(WebRules::dispatchKind(QStringLiteral("application/octet-stream"),
                                 QByteArray("anything")) == ContentKind::OtherBinary,
          "webrules: octet-stream declared binary");
}

void testEncodingFallback()
{
    // UTF-8 is assumed because it dominates the web, but the server may lie or the page may
    // be legacy. Invalid sequences must be replaced, never crash and never truncate.
    const QString utf8 = WebRules::decodeBody(
        QByteArray("中文", 6));
    check(utf8 == QStringLiteral("中文"), "webrules: utf-8 body decoded");

    const QString broken = WebRules::decodeBody(QByteArray("\xff\xfe" "abc", 5));
    check(!broken.isEmpty(), "webrules: invalid utf-8 still yields text");
    check(broken.contains(QStringLiteral("abc")),
          "webrules: bytes after invalid utf-8 survive");

    check(WebRules::decodeBody(QByteArray()).isEmpty(), "webrules: empty body decodes empty");

    // Plain-text passthrough must normalize line endings the same way the HTML path does,
    // otherwise a CRLF page reaches history with stray CR characters.
    const QString crlf = WebRules::stripCarriageReturns(QStringLiteral("a\r\nb"));
    check(!crlf.contains(QLatin1Char('\r')), "webrules: CR removed from passthrough body");
    check(crlf == QStringLiteral("a\nb"), "webrules: CRLF becomes single LF");
    check(WebRules::stripCarriageReturns(QStringLiteral("a\rb")) == QStringLiteral("ab"),
          "webrules: lone CR dropped, not converted");
    check(WebRules::stripCarriageReturns(QStringLiteral("clean")) == QStringLiteral("clean"),
          "webrules: CR-free text returned unchanged");
}

void testEntityDecoding()
{
    check(WebRules::decodeEntities(QStringLiteral("a&amp;b")) == QStringLiteral("a&b"),
          "webrules: amp decoded");
    check(WebRules::decodeEntities(QStringLiteral("&lt;tag&gt;")) == QStringLiteral("<tag>"),
          "webrules: lt gt decoded");
    check(WebRules::decodeEntities(QStringLiteral("&quot;x&quot;")) == QStringLiteral("\"x\""),
          "webrules: quot decoded");
    check(WebRules::decodeEntities(QStringLiteral("&#39;")) == QStringLiteral("'"),
          "webrules: numeric apostrophe decoded");
    check(WebRules::decodeEntities(QStringLiteral("&apos;")) == QStringLiteral("'"),
          "webrules: named apostrophe decoded");
    // nbsp must become the no-break space itself; the HTML walker then turns it into a
    // separator. Decoding it to a plain space here would erase information, leaving it as
    // an unknown entity would leave the literal "&nbsp;" in the text.
    check(WebRules::decodeEntities(QStringLiteral("a&nbsp;b")).contains(QChar(0x00A0)),
          "webrules: nbsp decoded to U+00A0");
    // 中 = U+4E2D = 20013, 文 = U+6587 = 25991. The decimal digits must be the real code points,
    // not the hex glyphs read as decimal.
    check(WebRules::decodeEntities(QStringLiteral("&#20013;&#25991;")) == QStringLiteral("中文"),
          "webrules: decimal entities decoded");
    check(WebRules::decodeEntities(QStringLiteral("&#x4E2D;&#x6587;")) == QStringLiteral("中文"),
          "webrules: hexadecimal entities decoded");
    // Astral character: must survive as a whole surrogate pair. An entity that produces half
    // a pair corrupts the rest of the document.
    const QString astral = WebRules::decodeEntities(QStringLiteral("&#x1F600;"));
    check(astral == QString::fromUcs4(U"😀"), "webrules: astral entity decoded to pair");
    check(!QChar(astral.at(0)).isLowSurrogate() && astral.at(1).isLowSurrogate(),
          "webrules: astral entity pair is ordered");

    // Out-of-range and illegal values must be left verbatim. Replacing them with U+FFFD
    // would fabricate damage; mapping them to a wrap-around code point would fabricate a
    // different character.
    check(WebRules::decodeEntities(QStringLiteral("&#x110000;")) == QStringLiteral("&#x110000;"),
          "webrules: over-max entity kept verbatim");
    check(WebRules::decodeEntities(QStringLiteral("&#xD800;")) == QStringLiteral("&#xD800;"),
          "webrules: surrogate-range entity kept verbatim");
    check(WebRules::decodeEntities(QStringLiteral("&#0;")) == QStringLiteral("&#0;"),
          "webrules: NUL entity kept verbatim");
    check(WebRules::decodeEntities(QStringLiteral("&#;")) == QStringLiteral("&#;"),
          "webrules: empty numeric entity kept verbatim");
    check(WebRules::decodeEntities(QStringLiteral("&#abc;")) == QStringLiteral("&#abc;"),
          "webrules: non-numeric entity kept verbatim");

    // Unknown named entities and entity-shaped noise stay as written: silently dropping the
    // '&' or the ';' would change the text.
    check(WebRules::decodeEntities(QStringLiteral("&nosuchthing;"))
              == QStringLiteral("&nosuchthing;"),
          "webrules: unknown entity kept verbatim");
    check(WebRules::decodeEntities(QStringLiteral("a & b")) == QStringLiteral("a & b"),
          "webrules: bare ampersand kept");
    check(WebRules::decodeEntities(QStringLiteral("x &amp")) == QStringLiteral("x &amp"),
          "webrules: entity without semicolon kept");
    // The window is bounded: an unterminated "&" near the end of a long document must not
    // scan to the end of the buffer for each occurrence.
    check(WebRules::decodeEntities(QStringLiteral("&ampx")) == QStringLiteral("&ampx"),
          "webrules: near-miss entity not decoded");
    check(WebRules::decodeEntities(QString()).isEmpty(), "webrules: empty entity input");
    check(WebRules::decodeEntities(QStringLiteral("&amp;&lt;&gt;")) == QStringLiteral("&<>"),
          "webrules: consecutive entities decoded");
    // Case matters in the entity grammar: "&AMP;" is not "&amp;".
    check(WebRules::decodeEntities(QStringLiteral("&AMP;")) == QStringLiteral("&AMP;"),
          "webrules: uppercase named entity not silently decoded");
}

void testHtmlToText()
{
    // Noise elements: their content is code, not prose. A model reading CSS declarations as
    // documentation text is the failure this whole path exists to prevent.
    check(!WebRules::htmlToText(QStringLiteral("<script>var x = 1;</script><p>Real</p>"))
               .contains(QStringLiteral("var")),
          "webrules: script content dropped");
    check(WebRules::htmlToText(QStringLiteral("<script>var x = 1;</script><p>Real</p>"))
              .contains(QStringLiteral("Real")),
          "webrules: content after script kept");
    check(!WebRules::htmlToText(QStringLiteral("<style>a > b { color: red }</style>Hi"))
               .contains(QStringLiteral("color")),
          "webrules: style content dropped");
    // The classic raw-text trap: "</script>" inside a JS string literal ends the element, so
    // the trailing "var y = 2;" is markup noise, and the paragraph after it must still be
    // collected.
    check(WebRules::htmlToText(QStringLiteral("<script>var s = \"</script>\"); var y = 2;"
                                             "</script><p>After</p>"))
              .contains(QStringLiteral("After")),
          "webrules: script with embedded close tag recovers");
    check(!WebRules::htmlToText(QStringLiteral("<noscript>Enable JS</noscript>Ok"))
               .contains(QStringLiteral("Enable")),
          "webrules: noscript content dropped");
    check(!WebRules::htmlToText(QStringLiteral("<template><div>hidden</div></template>Shown"))
               .contains(QStringLiteral("hidden")),
          "webrules: template content dropped");
    check(!WebRules::htmlToText(QStringLiteral("<svg><text>NOT TEXT</text></svg>After"))
               .contains(QStringLiteral("NOT")),
          "webrules: svg content dropped");

    // Unclosed skip elements are where an extractor either loses the rest of the page or
    // leaks code into the answer. Both behaviours appear in the wild; the choice here is
    // registered in WebRules.h: a raw-text element without a close tag is treated as
    // unterminated noise, a container skip falls back to plain inline skipping.
    check(WebRules::htmlToText(QStringLiteral("<style>p{color:red}")).isEmpty(),
          "webrules: unclosed style yields nothing");
    check(WebRules::htmlToText(QStringLiteral("<script>x</scr>")).isEmpty(),
          "webrules: script without a close tag is raw-text noise to the end");

    // Comments never belong in the answer.
    check(!WebRules::htmlToText(QStringLiteral("<!-- secret -->Visible"))
               .contains(QStringLiteral("secret")),
          "webrules: comment dropped");
    check(WebRules::htmlToText(QStringLiteral("<!-- secret -->Visible"))
              .contains(QStringLiteral("Visible")),
          "webrules: content after comment kept");
    // Unterminated comment: the rest of the document is inside the comment as far as a
    // parser can tell, so "A" is all that survives. Asserting the value (rather than some
    // "did not crash" proxy) is what pins the degrade path.
    check(WebRules::htmlToText(QStringLiteral("A<!-- unterminated")) == QStringLiteral("A"),
          "webrules: unterminated comment drops the remainder");
    check(WebRules::htmlToText(QStringLiteral("A<!-- c -->B")) == QStringLiteral("AB"),
          "webrules: comment between words leaves them adjacent");

    // Structure. Paragraph separation is worth a blank line because a model uses the blank
    // line to tell "two facts" from "one run-on sentence".
    check(WebRules::htmlToText(QStringLiteral("<p>a</p><p>b</p>")) == QStringLiteral("a\n\nb"),
          "webrules: paragraphs separated by blank line");
    check(WebRules::htmlToText(QStringLiteral("<h1>T</h1><p>B</p>")) == QStringLiteral("T\n\nB"),
          "webrules: heading separated from body");
    check(WebRules::htmlToText(QStringLiteral("<ul><li>one</li><li>two</li></ul>"))
              == QStringLiteral("one\ntwo"),
          "webrules: list items on separate lines");
    check(WebRules::htmlToText(QStringLiteral("<a href=\"x.html?a=1>2\">Link</a>"))
              == QStringLiteral("Link"),
          "webrules: unquoted attribute with inner close bracket");
    check(WebRules::htmlToText(QStringLiteral("<p title=\"a > b\">Text</p>"))
              == QStringLiteral("Text"),
          "webrules: quoted attribute with inner close bracket");

    // Whitespace collapse: HTML's own rendering collapses runs, and reproducing the source's
    // indentation is what turns a page into 10x of noise.
    check(WebRules::htmlToText(QStringLiteral("<p>  many    spaces \n here </p>"))
              == QStringLiteral("many spaces here"),
          "webrules: inner whitespace collapsed");
    check(WebRules::htmlToText(QStringLiteral("<div>\n\n  a \n\n  b \n\n</div>"))
              == QStringLiteral("a b"),
          "webrules: newline runs collapsed to a space");
    check(WebRules::htmlToText(QStringLiteral("  <p>x</p>  ")).startsWith(QStringLiteral("x")),
          "webrules: leading whitespace trimmed");
    check(!WebRules::htmlToText(QStringLiteral("<p>x</p>   ")).endsWith(QLatin1Char(' ')),
          "webrules: trailing whitespace trimmed");

    // <pre> is the counter-example, and the reason the collapse rule has an exception: code
    // samples are the content people fetch documentation pages for, and re-flowing them
    // destroys exactly the information being sought.
    const QString pre = WebRules::htmlToText(QStringLiteral("<pre>line1\n  line2</pre>"));
    check(pre.contains(QStringLiteral("line1\n  line2")), "webrules: pre keeps newlines/indent");
    // The newline right after <pre> is dropped (HTML spec), but the indent that follows it is
    // content: a browser shows those spaces, so re-flowing them here would destroy exactly the
    // alignment the code sample is being fetched for.
    check(WebRules::htmlToText(QStringLiteral("<pre>\n  keep\n   indent</pre>"))
              == QStringLiteral("  keep\n   indent"),
          "webrules: first newline after pre dropped, rest verbatim");
    check(WebRules::htmlToText(QStringLiteral("<p>a</p><pre>x\n y</pre><p>b</p>"))
              .contains(QStringLiteral("b")),
          "webrules: content after pre kept");
    check(WebRules::htmlToText(QStringLiteral("<pre>&amp;&lt;</pre>")) == QStringLiteral("&<"),
          "webrules: entities decoded inside pre");

    // Tables: the row/cell grid is meaning. Flattening a table into one run of words makes a
    // pricing page unreadable, which is the single most common reason a model asks for a URL.
    const QString table = WebRules::htmlToText(QStringLiteral(
        "<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>"));
    check(table == QStringLiteral("a b\nc d"), "webrules: table keeps rows and cells");
    check(WebRules::htmlToText(QStringLiteral("<table><thead><tr><th>H1</th><th>H2</th></tr>"
                                             "<tbody><tr><td>v1</td><td>v2</td></tr></tbody>"
                                             "</table>"))
              .contains(QStringLiteral("H1 H2")),
          "webrules: header row cells separated");

    // Unclosed and mis-nested markup is the normal case on real sites, not an edge case.
    check(WebRules::htmlToText(QStringLiteral("<p>Text<p>More")) == QStringLiteral("Text\n\nMore"),
          "webrules: unclosed paragraph still separates");
    check(WebRules::htmlToText(QStringLiteral("<div><span>a<b>b")) == QStringLiteral("ab"),
          "webrules: unterminated nesting still yields text");
    check(WebRules::htmlToText(QStringLiteral("<p>a</p")) == QStringLiteral("a"),
          "webrules: tag without close bracket still yields text");
    check(WebRules::htmlToText(QStringLiteral("<p>if (a < b) then</p>"))
              == QStringLiteral("if (a < b) then"),
          "webrules: relational operator not parsed as a tag");
    check(WebRules::htmlToText(QStringLiteral("a <3 b")).contains(QStringLiteral("<3")),
          "webrules: less-than before non-letter kept literally");
    check(WebRules::htmlToText(QStringLiteral("<IMG SRC=\"x.png\" alt=\"Alt text\"><p>Body</p>"))
              == QStringLiteral("Body"),
          "webrules: image element contributes no text");
    check(WebRules::htmlToText(QStringLiteral("Hello")) == QStringLiteral("Hello"),
          "webrules: bare text unchanged");
    check(WebRules::htmlToText(QString()).isEmpty(), "webrules: empty html yields empty text");
    // A '<' that cannot start a tag stays in the text: source snippets are legitimate page
    // content and silently eating them would corrupt the answer, not just shorten it.
    check(WebRules::htmlToText(QStringLiteral("<>")) == QStringLiteral("<>"),
          "webrules: bare angle pair stays literal");
    // Case must not be a hole in the noise filter: uppercase tags are everywhere in older
    // pages and in hand-written templates.
    check(!WebRules::htmlToText(QStringLiteral("<SCRIPT>evil()</SCRIPT>Shown"))
               .contains(QStringLiteral("evil")),
          "webrules: uppercase script dropped");
    check(WebRules::htmlToText(QStringLiteral("<P>a</P><P>b</P>")) == QStringLiteral("a\n\nb"),
          "webrules: uppercase paragraph structure kept");

    // Entities inside the flow, and content that must survive intact.
    check(WebRules::htmlToText(QStringLiteral("<p>a&amp;b</p>")) == QStringLiteral("a&b"),
          "webrules: entity decoded in extraction");
    check(WebRules::htmlToText(QStringLiteral("<p>中文内容 mixed 更多</p>"))
              == QStringLiteral("中文内容 mixed 更多"),
          "webrules: CJK text untouched");
    check(WebRules::htmlToText(QStringLiteral("<p>ok 👍 done</p>"))
              == QStringLiteral("ok 👍 done"),
          "webrules: emoji surrogate pair untouched");
    check(WebRules::htmlToText(QStringLiteral("<p>a&nbsp;b</p>")) == QStringLiteral("a b"),
          "webrules: nbsp becomes a separator");
    check(WebRules::htmlToText(QStringLiteral("<p>&nosuch;</p>")) == QStringLiteral("&nosuch;"),
          "webrules: unknown entity survives verbatim in extraction");

    // Head content is navigation chrome, not the answer.
    check(!WebRules::htmlToText(QStringLiteral("<head><title>T</title></head><p>B</p>"))
               .contains(QStringLiteral("T")),
          "webrules: title not duplicated into body");
    check(WebRules::htmlToText(QStringLiteral("<html><head><meta charset=\"utf-8\">"
                                             "<title>T</title></head><body><p>B</p></body></html>"))
              == QStringLiteral("B"),
          "webrules: full document yields body only");
    check(!WebRules::htmlToText(QStringLiteral("<iframe src=\"x\"></iframe>Body")).contains("x"),
          "webrules: iframe attribute content dropped");
}

void testPageTitle()
{
    check(WebRules::pageTitle(QStringLiteral("<title>Hello &amp; World</title>"))
              == QStringLiteral("Hello & World"),
          "webrules: title decoded");
    check(WebRules::pageTitle(QStringLiteral("<TITLE>UPPER</TITLE>")) == QStringLiteral("UPPER"),
          "webrules: uppercase title element");
    check(WebRules::pageTitle(QStringLiteral("<head>\n  <title>\n   Spaced \n</title>\n</head>"))
              == QStringLiteral("Spaced"),
          "webrules: title whitespace collapsed");
    check(WebRules::pageTitle(QStringLiteral("<p>no title here</p>")).isEmpty(),
          "webrules: missing title is empty, not a guess");
    check(WebRules::pageTitle(QString()).isEmpty(), "webrules: empty document has no title");
    // An unclosed <title> must not make the extractor walk off the end of the buffer.
    check(WebRules::pageTitle(QStringLiteral("<title>Truncated")) == QStringLiteral("Truncated"),
          "webrules: unclosed title still returned");
    check(WebRules::pageTitle(QStringLiteral("<titleless>x</titleless>")).isEmpty(),
          "webrules: element name prefix match not taken for title");
    // <title> is RCDATA in HTML: an element inside it is not a tag, it is the literal text a
    // browser shows. Pinning that reading keeps the receipt title honest about what the page
    // actually said instead of quietly rewriting it.
    check(WebRules::pageTitle(QStringLiteral("<title>a<b>b</b>c</title>"))
              == QStringLiteral("a<b>b</b>c"),
          "webrules: title keeps inner markup as character data");
    check(WebRules::pageTitle(QStringLiteral("<title>Tom &amp; Jerry</title>"))
              == QStringLiteral("Tom & Jerry"),
          "webrules: title decodes entities");
}

void testFailureTexts()
{
    // These strings are what the model reads when a fetch fails. Two properties matter and
    // are the reason they are pinned here rather than left to the network TU: every one must
    // carry the single failure prefix the agent loop keys off, and every one must name the
    // tool so a transcript of twenty tools is still readable.
    check(WebRules::networkFailureText(QStringLiteral("Host not found"))
              .startsWith(QStringLiteral("Error: ")),
          "webrules: network failure Error: prefixed");
    check(WebRules::networkFailureText(QStringLiteral("Host not found"))
              .contains(QStringLiteral("Host not found")),
          "webrules: network failure keeps the reason");
    check(WebRules::timeoutText().startsWith(QStringLiteral("Error: ")),
          "webrules: timeout Error: prefixed");
    check(WebRules::timeoutText().contains(QString::number(AgentConst::kWebTimeoutMs)),
          "webrules: timeout states the configured budget");
    check(WebRules::httpStatusText(404, QStringLiteral("https://a.com/x"))
              .startsWith(QStringLiteral("Error: ")),
          "webrules: http status Error: prefixed");
    check(WebRules::httpStatusText(404, QStringLiteral("https://a.com/x"))
              .contains(QStringLiteral("404")),
          "webrules: http status reports the code");
    check(WebRules::httpStatusText(500, QStringLiteral("https://a.com"))
              .contains(QStringLiteral("https://a.com")),
          "webrules: http status reports the URL");
    check(WebRules::emptyBodyText().startsWith(QStringLiteral("Error: ")),
          "webrules: empty body Error: prefixed");
    // Nothing here may contain a stray newline: a tool result is one logical record.
    check(!WebRules::networkFailureText(QStringLiteral("x")).contains(QLatin1Char('\n')),
          "webrules: failure line is single-line");
    check(!WebRules::httpStatusText(403, QStringLiteral("u")).contains(QLatin1Char('\n')),
          "webrules: status line is single-line");
}

void testReceipt()
{
    const QString body = QStringLiteral("Title line\n\nBody text");
    const QString receipt = WebRules::successReceipt(QStringLiteral("https://example.com/a"), 200,
                                                     QStringLiteral("text/html"),
                                                     QStringLiteral("Some Page"),
                                                     ContentKind::Html, body, 5000);

    // Header fields the model needs to judge what it is reading, then the text itself.
    check(receipt.contains(QStringLiteral("https://example.com/a")),
          "webrules: receipt states the url");
    check(receipt.contains(QStringLiteral("200")), "webrules: receipt states the status");
    check(receipt.contains(QStringLiteral("text/html")),
          "webrules: receipt states the content type");
    check(receipt.contains(QStringLiteral("Some Page")), "webrules: receipt states the title");
    check(receipt.contains(body), "webrules: receipt carries the extracted text");

    // The honesty marker: when text is missing the reply must say so, otherwise the model
    // reports "the page does not mention X" about content it was never shown.
    const QString long_body(300, QLatin1Char('x'));
    const QString cut = WebRules::successReceipt(QStringLiteral("https://e.com"), 200,
                                                 QStringLiteral("text/html"), QString(),
                                                 ContentKind::Html, long_body, 100);
    check(cut.contains(QStringLiteral("100 of 300")), "webrules: truncated receipt shows both counts");
    check(!cut.contains(QString(300, QLatin1Char('x'))),
          "webrules: truncated receipt does not leak the whole body");
    const QString whole = WebRules::successReceipt(QStringLiteral("https://e.com"), 200,
                                                   QStringLiteral("text/html"), QString(),
                                                   ContentKind::Html,
                                                   QStringLiteral("short"), 5000);
    check(!whole.contains(QStringLiteral("of")),
          "webrules: untruncated receipt claims no truncation");

    // A zero status means the code was never observed (a transport error folded into a
    // receipt-shaped call). Printing "HTTP 0" would be a fabricated fact.
    const QString noStatus = WebRules::successReceipt(QStringLiteral("https://e.com"), 0,
                                                      QStringLiteral("text/plain"), QString(),
                                                      ContentKind::PlainText,
                                                      QStringLiteral("x"), 500);
    check(!noStatus.contains(QStringLiteral("Status:")),
          "webrules: zero status omitted rather than fabricated");

    // Plain-text pages have no title and no extraction step; the receipt shape must not
    // invent either.
    const QString plain = WebRules::plainReceipt(QStringLiteral("https://e.com/a.txt"), 200,
                                                 QStringLiteral("text/plain"),
                                                 QStringLiteral("hello"), 500);
    check(plain.contains(QStringLiteral("hello")), "webrules: plain receipt carries body");
    check(!plain.contains(QStringLiteral("None")), "webrules: plain receipt invents no title");

    // The optional format line: present when the caller says how the body was produced, and
    // byte-identical to the old receipt when it does not. Every assertion above calls the
    // 7-argument form, so "no regression" there is structural, not a hope.
    const QString md = WebRules::successReceipt(QStringLiteral("https://e.com"), 200,
                                                QStringLiteral("text/html"), QString(),
                                                ContentKind::Html, QStringLiteral("# H"), 500,
                                                QStringLiteral("markdown"));
    check(md.contains(QStringLiteral("Format: markdown")),
          "webrules: receipt names the extraction format when given one");
    check(!whole.contains(QStringLiteral("Format:")),
          "webrules: an unnamed format prints no Format line (old shape unchanged)");
    check(!WebRules::successReceipt(QStringLiteral("https://e.com"), 200, QString(), QString(),
                                    ContentKind::PlainText, QStringLiteral("x"), 500,
                                    QStringLiteral("   "))
               .contains(QStringLiteral("Format:")),
          "webrules: a whitespace-only format is not a format");
}

// Request identity: three headers the IO side sends verbatim. Pinned here because the whole
// point of moving them out of WebFetcher.cpp is that a change to any of them is a test-visible
// decision, not an edit nobody notices.
void testRequestIdentity()
{
    const QString ua = WebRules::browserUserAgentFor(QStringLiteral("s18.9"));
    check(ua.startsWith(QStringLiteral("Mozilla/5.0 AppleWebKit/537.36")),
          "webrules: fetch UA is browser-shaped (CDN front-ends refuse anything else)");
    check(ua.contains(QStringLiteral("lite-harness/s18.9")),
          "webrules: fetch UA names the product honestly (a site owner can find us)");
    check(!ua.contains(QStringLiteral("self-update-check")),
          "webrules: fetch identity is NOT the updater's (that string says something else)");
    check(WebRules::browserUserAgentFor(QString()).contains(QStringLiteral("unknown")),
          "webrules: empty version degrades to 'unknown', never an empty UA");
    // The retry identity must be distinguishable, or a log cannot tell the two attempts apart.
    check(WebRules::plainUserAgent() == QStringLiteral("lite-harness"),
          "webrules: retry UA is the bare product name");
    check(!ua.contains(WebRules::plainUserAgent() + QLatin1Char(';')),
          "webrules: the two identities are not the same string");

    const QString accept = WebRules::acceptHeader();
    check(accept.startsWith(QStringLiteral("text/html;q=1.0")),
          "webrules: Accept prefers an HTML page");
    check(accept.contains(QStringLiteral("*/*;q=0.1")),
          "webrules: Accept keeps a wildcard tail so a JSON API is not a hard 406");

    // Accept-Language is derived from the system locale, never hardcoded to one language.
    check(WebRules::acceptLanguageHeader(QStringLiteral("zh_CN"))
              == QStringLiteral("zh-CN,zh;q=0.9,en;q=0.8"),
          "webrules: zh_CN expands to full+language+english fallback");
    check(WebRules::acceptLanguageHeader(QStringLiteral("en_US"))
              == QStringLiteral("en-US,en;q=0.9"),
          "webrules: an English locale does not list 'en' at two weights");
    check(WebRules::acceptLanguageHeader(QString()) == QStringLiteral("en-US,en;q=0.9"),
          "webrules: an empty locale still sends a usable header");
    check(!WebRules::acceptLanguageHeader(QStringLiteral("de_DE")).contains(QLatin1Char('_')),
          "webrules: locale underscores are normalized to the hyphen form HTTP wants");
}

} // namespace

// ---- 组：输出格式参数（format=html 原样交付批）----
// 判据方向：默认恒 markdown、只有字面 "html" 命中、其它一切（拼错/空/非字符串）落默认而非报错——
// 安全面在默认侧，为一个拼写错误拒掉整次抓取只会把能用的请求变成错误。
namespace {

void testFormatFromArg()
{
    using WebRules::OutputFormat;
    check(WebRules::formatFromArg(QJsonValue()) == OutputFormat::Markdown,
          "webrules: format 缺省为 markdown");
    check(WebRules::formatFromArg(QJsonValue(QStringLiteral("html"))) == OutputFormat::Html,
          "webrules: format=html 命中");
    check(WebRules::formatFromArg(QJsonValue(QStringLiteral("  HTML "))) == OutputFormat::Html,
          "webrules: format trim + 大小写不敏感");
    check(WebRules::formatFromArg(QJsonValue(QStringLiteral("markdown"))) == OutputFormat::Markdown,
          "webrules: format=markdown 即默认");
    check(WebRules::formatFromArg(QJsonValue(QStringLiteral("text"))) == OutputFormat::Markdown,
          "webrules: format 拼错（text）落默认，不拒");
    check(WebRules::formatFromArg(QJsonValue(QString())) == OutputFormat::Markdown,
          "webrules: format 空串落默认");
    check(WebRules::formatFromArg(QJsonValue(1)) == OutputFormat::Markdown,
          "webrules: format 非字符串落默认");

    // 回执 Format 行的值 = 参数拼写，模型读回的就是它发出的那个词。
    check(WebRules::formatLabel(OutputFormat::Html) == QStringLiteral("html"),
          "webrules: formatLabel html 逐字");
    check(WebRules::formatLabel(OutputFormat::Markdown) == QStringLiteral("markdown"),
          "webrules: formatLabel markdown 逐字");

    // 交付面：Format 行只在 format 非空时出现，且落在 Kind 行之后（successReceipt 现有顺序）。
    const QString receipt = WebRules::successReceipt(
        QStringLiteral("https://example.com/"), 200, QStringLiteral("text/html"),
        QStringLiteral("T"), WebRules::ContentKind::Html, QStringLiteral("<p>x</p>"), 1000,
        WebRules::formatLabel(OutputFormat::Html));
    check(receipt.contains(QStringLiteral("\nFormat: html\n")),
          "webrules: html 格式的回执带 Format: html 行");
    check(receipt.indexOf(QStringLiteral("Kind: html")) < receipt.indexOf(QStringLiteral("Format: html")),
          "webrules: Format 行在 Kind 行之后");
}

} // namespace

// ---- 组：UTF-16 嗅探 + 声明转码接线（WebEncoding 批，WebRules 侧只钉接入面）----
// WebEncoding.h 自身的判据（BOM / 声明提取 / 代码页表 / 真实转码向量 / 优先级链）在
// tst_webencoding；这里只钉两件事：① 无声明类型的 UTF-16 体不再被判成二进制；
// ② 两参 decodeBody 委托到声明转码，而单参旧形态逐字节不变（旧用例继续钉它）。
namespace {

QByteArray toUtf16Le(const QString &text)
{
    QByteArray out;
    for (const QChar ch : text) {
        out += static_cast<char>(ch.unicode() & 0xFF);
        out += static_cast<char>(ch.unicode() >> 8);
    }
    return out;
}

void testUtf16SniffAndDeclaredDecode()
{
    check(WebRules::dispatchKind(QString(), QByteArray("\xFF\xFE") + toUtf16Le(QStringLiteral("<html><body>x</body></html>")))
              == ContentKind::Html,
          "webrules: UTF-16LE HTML with no declared type sniffs as html, not binary");
    check(WebRules::dispatchKind(QString(), QByteArray("\xFE\xFF") + toUtf16Le(QStringLiteral("hello")))
              == ContentKind::PlainText,
          "webrules: UTF-16BE text with no declared type sniffs as text");
    // An odd-length head cannot be UTF-16 code units, so it takes the byte path - where the
    // ASCII code units of "ab" arrive as NULs and read as binary. That is the honest verdict
    // for a truncated UTF-16 body nobody declared; it is not "text".
    check(WebRules::dispatchKind(QString(), QByteArray("\xFF\xFE") + toUtf16Le(QStringLiteral("ab")) + QByteArray("\x41", 1))
              == ContentKind::OtherBinary,
          "webrules: an odd-length UTF-16 head falls to the byte path and reads as binary");
    check(WebRules::dispatchKind(QString(), QByteArray("\x00\x01\x00\x02", 4)) == ContentKind::OtherBinary,
          "webrules: NUL-bearing non-UTF-16 bytes are still binary");

    // Two-argument decodeBody honours a declaration; one-argument form is unchanged.
    check(WebRules::decodeBody(QByteArray("\xD6\xD0\xCE\xC4", 4), QStringLiteral("text/html; charset=gbk"))
              == QStringLiteral("中文"),
          "webrules: decodeBody(bytes, contentType) transcodes GBK");
    check(WebRules::decodeBody(QByteArray("\xD6\xD0\xCE\xC4", 4)) != QStringLiteral("中文"),
          "webrules: decodeBody(bytes) still assumes UTF-8 (byte-identical legacy form)");
    check(WebRules::decodeBody(QByteArray("中文", 6), QStringLiteral("text/html")) == QStringLiteral("中文"),
          "webrules: two-argument decodeBody on UTF-8 with no charset");
}

} // namespace

// max_chars 的 double 域钳位：超 int 范围的值曾 static_cast 成 INT_MIN 落默认（UB），约定是钳到上限
void testMaxCharsClamp()
{
    check(WebRules::maxCharsFromArg(QJsonValue(2147483648.0)) == AgentConst::kWebMaxCharsMax,
          "maxCharsFromArg: beyond-int clamps to max (no UB)");
    check(WebRules::maxCharsFromArg(QJsonValue(1e300)) == AgentConst::kWebMaxCharsMax,
          "maxCharsFromArg: 1e300 clamps to max");
    check(WebRules::maxCharsFromArg(QJsonValue(2147483647.0)) == AgentConst::kWebMaxCharsMax,
          "maxCharsFromArg: INT_MAX clamps to max");
    check(WebRules::maxCharsFromArg(QJsonValue(500)) == 500, "maxCharsFromArg: in-range unchanged");
    check(WebRules::maxCharsFromArg(QJsonValue(-3.0)) == AgentConst::kWebMaxCharsDefault,
          "maxCharsFromArg: negative falls back to default");
}

int tst_webrules()
{
    const int before = TestHarness::failCount();

    testUrlNormalization();
    testUrlValidation();
    testCheckedUrl();
    testHostGuard();
    testHostGuardText();
    testRedirectRules();
    testSizeGate();
    testCharBudget();
    testMaxCharsClamp();
    testContentKind();
    testSniffing();
    testEncodingFallback();
    testEntityDecoding();
    testHtmlToText();
    testPageTitle();
    testFailureTexts();
    testReceipt();
    testRequestIdentity();
    testFormatFromArg();
    testUtf16SniffAndDeclaredDecode();

    return TestHarness::failCount() - before;
}
