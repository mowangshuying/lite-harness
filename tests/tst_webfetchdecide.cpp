// tst_webfetchdecide.cpp —— WebFetcher 编排层纯决策判据（WebFetchDecide.h 抽头批）。
// WebFetcher 链 Qt6::Network 进不了测试目标（AGENTS 硬纪律）；本套件钉的是
// 「哪种情况给哪句失败文案」的折叠优先级与边界——文案本身由 tst_webrules 钉。
// 零夹具恒跑，不发任何真实网络请求。
#include "AgentConstants.h"
#include "WebFetchDecide.h"
#include "WebRules.h"
#include "TestHarness.h"
#include <QUrl>

int tst_webfetchdecide()
{
    const int before = TestHarness::failCount();

    // —— ① shouldFollowRedirect：3xx 且带 Location 才跟随（300/399 边界含）——
    TestHarness::check(WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 301),
                       "redirect: 301 with location follows");
    TestHarness::check(WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 302),
                       "redirect: 302 follows");
    TestHarness::check(WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 399),
                       "redirect: 399 (top of 3xx) follows");
    TestHarness::check(WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 300),
                       "redirect: 300 (bottom of 3xx) follows");
    TestHarness::check(!WebFetchDecide::shouldFollowRedirect(QUrl(), 301),
                       "redirect: 3xx without location does not follow");
    TestHarness::check(!WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 200),
                       "redirect: 200 with location does not follow");
    TestHarness::check(!WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 299),
                       "redirect: 299 (just below 3xx) does not follow");
    TestHarness::check(!WebFetchDecide::shouldFollowRedirect(
                           QUrl(QStringLiteral("https://x/2")), 400),
                       "redirect: 400 (just above 3xx) does not follow");

    // —— ② bodyOverflow：边界钉在「大于」，恰好等于上限不触发 ——
    const qint64 cap = AgentConst::kWebMaxBytes;
    TestHarness::check(!WebFetchDecide::bodyOverflow(cap), "overflow: exactly at cap is fine");
    TestHarness::check(WebFetchDecide::bodyOverflow(cap + 1), "overflow: cap+1 trips");
    TestHarness::check(!WebFetchDecide::bodyOverflow(0), "overflow: empty body is fine");

    // —— ③ terminalFailure 折叠优先级（顺序承重）——
    // 溢出优先于超时：abort 落回时两标志可同时置位，模型该读「体积」而非「超时」
    {
        const QString f = WebFetchDecide::terminalFailure(
            true, true, 500, QStringLiteral("op timed out"), false, cap + 5,
            QStringLiteral("https://x/"));
        TestHarness::check(f == WebRules::sizeGateText(WebRules::SizeGate::TooLarge, cap + 5),
                           "fold: overflow wins over timedOut even when both latched");
    }
    // 超时优先于 HTTP 状态：总计预算烧尽的 5xx 半包不读作服务器错误
    {
        const QString f = WebFetchDecide::terminalFailure(
            false, true, 503, QString(), false, 100, QStringLiteral("https://x/"));
        TestHarness::check(f == WebRules::timeoutText(), "fold: timedOut wins over http 503");
    }
    // 无 HTTP 响应优先于非 2xx：DNS/连接/TLS 折叠为网络失败（reason 透传）
    {
        const QString reason = QStringLiteral("Connection refused");
        const QString f = WebFetchDecide::terminalFailure(
            false, false, 0, reason, true, 0, QStringLiteral("https://x/"));
        TestHarness::check(f == WebRules::networkFailureText(reason),
                           "fold: status<=0 folds as network failure with reason");
    }
    // 非 2xx → httpStatus 文案（含 origin）
    {
        const QString origin = QStringLiteral("https://x/missing");
        const QString f = WebFetchDecide::terminalFailure(
            false, false, 404, QString(), false, 10, origin);
        TestHarness::check(f == WebRules::httpStatusText(404, origin),
                           "fold: 404 folds as http status with origin");
    }
    // 200 但 transport 错（headers 说成功、传输层不同意）
    {
        const QString reason = QStringLiteral("connection closed");
        const QString f = WebFetchDecide::terminalFailure(
            false, false, 200, reason, true, 500, QStringLiteral("https://x/"));
        TestHarness::check(f == WebRules::networkFailureText(reason),
                           "fold: 200 + transport error folds as network failure");
    }
    // 干净 2xx：空串 = 成功路径（kind 分派继续）
    TestHarness::check(WebFetchDecide::terminalFailure(
                           false, false, 200, QString(), false, 500,
                           QStringLiteral("https://x/")).isEmpty(),
                       "fold: clean 200 returns empty (success path)");
    TestHarness::check(WebFetchDecide::terminalFailure(
                           false, false, 299, QString(), false, 1,
                           QStringLiteral("https://x/")).isEmpty(),
                       "fold: 299 (top of 2xx) returns empty");
    // 3xx 但无 Location 时走终局（不跟随）：折叠为 httpStatus 而非重定向
    TestHarness::check(WebFetchDecide::terminalFailure(
                           false, false, 300, QString(), false, 1,
                           QStringLiteral("https://x/"))
                       == WebRules::httpStatusText(300, QStringLiteral("https://x/")),
                       "fold: 300 without location folds as http status (terminal)");

    // —— ④ declaredLengthOverflow：Content-Length 预检只是「提前失败」，边界与溢出一致 ——
    // 未知/缺失（Qt 取不到头时是 0）绝不触发：那是「没有长度」，不是「长度为 0」。
    TestHarness::check(!WebFetchDecide::declaredLengthOverflow(-1),
                       "precheck: unknown declared length does not trip");
    TestHarness::check(!WebFetchDecide::declaredLengthOverflow(0),
                       "precheck: absent header (0) does not trip");
    TestHarness::check(!WebFetchDecide::declaredLengthOverflow(AgentConst::kWebMaxBytes),
                       "precheck: exactly at the cap does not trip");
    TestHarness::check(WebFetchDecide::declaredLengthOverflow(AgentConst::kWebMaxBytes + 1),
                       "precheck: one over the cap trips");
    // 预检与累积判共用同一个上限常量，两条闸门不会各说一套。
    TestHarness::check(WebFetchDecide::declaredLengthOverflow(AgentConst::kWebMaxBytes + 1)
                           == WebFetchDecide::bodyOverflow(AgentConst::kWebMaxBytes + 1),
                       "precheck: same boundary as the accumulated-bytes gate");

    // —— ⑤ shouldRetryAsPlainUserAgent：Cloudflare 托管挑战换 UA 恰一次 ——
    // 判据是「403 且点名 challenge」，不是「任何 403」：普通权限 403 换 UA 再打一次只是浪费预算。
    TestHarness::check(WebFetchDecide::shouldRetryAsPlainUserAgent(403,
                           QStringLiteral("challenge"), false),
                       "retry: 403 + challenge retries once");
    TestHarness::check(!WebFetchDecide::shouldRetryAsPlainUserAgent(403,
                           QStringLiteral("challenge"), true),
                       "retry: never a second time (a challenge that will not lift must not loop)");
    TestHarness::check(!WebFetchDecide::shouldRetryAsPlainUserAgent(403, QString(), false),
                       "retry: a plain 403 is a refusal, not a challenge");
    TestHarness::check(!WebFetchDecide::shouldRetryAsPlainUserAgent(200,
                           QStringLiteral("challenge"), false),
                       "retry: only 403 carries the challenge meaning");
    TestHarness::check(!WebFetchDecide::shouldRetryAsPlainUserAgent(403,
                           QStringLiteral("block"), false),
                       "retry: other cf-mitigated values do not trigger a retry");
    // 头值大小写与空白不敏感（HTTP 头值不该由拼法决定语义）
    TestHarness::check(WebFetchDecide::shouldRetryAsPlainUserAgent(403,
                           QStringLiteral("  Challenge "), false),
                       "retry: header value is trimmed and case-insensitive");

    return TestHarness::failCount() - before;
}
