// tst_qopenairules.cpp —— QOpenAi 传输层纯判据单源（src/QOpenAiRules.h，纯 QtCore）
// 被测：重试判定（可重试先于 4xx 的口径）/ 指数退避（钳制防位移 UB）/ 尾斜杠归一与
//       端点拼装 / 错误体解析核（残体合并、JSON error.message+[code]、非 JSON 截 400、
//       空体回落）/ 529 换模三条件。
//
// 为什么必须测：QOpenAi.cpp 链 Qt6::Network 进不了测试目标，这五组判据原先锁在其匿名
// namespace 里零直测——它们全是行为红线承重件：429 落在 [400,500) 区间内若判定顺序错，
// 指数退避链路成死代码（429 恰是 LLM API 最常见的瞬态错误）；位移钳制错了是大数 UB；
// 错误体解析错则 4xx 只给 "Unknown error"、限流原因全丢；529 换模三条件错则要么永不
// 换模要么无限换模。抽头后逐字等价 + 本套件钉死。
// 零夹具恒跑。

#include "TestHarness.h"

#include "QOpenAiRules.h"

#include <QByteArray>
#include <QString>

namespace {

using TestHarness::check;

} // namespace

int tst_qopenairules()
{
    const int beforeFails = TestHarness::failCount();

    // ---- ① isRetryableStatus：仅 429 与 >=500（含 529）；4xx/0/2xx/399 不可重试 ----
    check(QOpenAiRules::isRetryableStatus(429), "429 可重试");
    check(QOpenAiRules::isRetryableStatus(500), "500 可重试");
    check(QOpenAiRules::isRetryableStatus(502), "502 可重试");
    check(QOpenAiRules::isRetryableStatus(503), "503 可重试");
    check(QOpenAiRules::isRetryableStatus(529), "529 可重试");
    check(QOpenAiRules::isRetryableStatus(599), "599 可重试");
    check(!QOpenAiRules::isRetryableStatus(400), "400 不可重试（可重试判定先于 4xx 分支的口径基础）");
    check(!QOpenAiRules::isRetryableStatus(401), "401 不可重试");
    check(!QOpenAiRules::isRetryableStatus(403), "403 不可重试");
    check(!QOpenAiRules::isRetryableStatus(404), "404 不可重试");
    check(!QOpenAiRules::isRetryableStatus(422), "422 不可重试");
    check(!QOpenAiRules::isRetryableStatus(428), "428 不可重试");
    check(!QOpenAiRules::isRetryableStatus(0), "0（无状态码）不可重试");
    check(!QOpenAiRules::isRetryableStatus(200), "200 不可重试");
    check(!QOpenAiRules::isRetryableStatus(399), "399 不可重试");

    // ---- ② retryDelayMs：1s,2s,4s… 封顶 64s；指数钳 [0,6] 防位移 UB ----
    check(QOpenAiRules::retryDelayMs(1) == 1000, "第 1 次重试 = 1000ms");
    check(QOpenAiRules::retryDelayMs(2) == 2000, "第 2 次重试 = 2000ms");
    check(QOpenAiRules::retryDelayMs(3) == 4000, "第 3 次重试 = 4000ms");
    check(QOpenAiRules::retryDelayMs(4) == 8000, "第 4 次重试 = 8000ms");
    check(QOpenAiRules::retryDelayMs(5) == 16000, "第 5 次重试 = 16000ms");
    check(QOpenAiRules::retryDelayMs(6) == 32000, "第 6 次重试 = 32000ms");
    check(QOpenAiRules::retryDelayMs(7) == 64000, "第 7 次重试 = 64000ms（封顶）");
    check(QOpenAiRules::retryDelayMs(8) == 64000, "第 8 次重试钳到 64000ms（指数 >=32 即 UB，必须钳）");
    check(QOpenAiRules::retryDelayMs(100) == 64000, "超大序号钳到 64000ms");
    check(QOpenAiRules::retryDelayMs(0) == 1000, "序号 0 钳到指数 0 = 1000ms");
    check(QOpenAiRules::retryDelayMs(-3) == 1000, "负序号钳到指数 0 = 1000ms（负数位移同为 UB）");

    // ---- ③ trimTrailingSlashes：去全部尾斜杠 ----
    check(QOpenAiRules::trimTrailingSlashes(QStringLiteral("https://api.example.com/v1"))
              == QStringLiteral("https://api.example.com/v1"), "无尾斜杠不变");
    check(QOpenAiRules::trimTrailingSlashes(QStringLiteral("https://api.example.com/v1/"))
              == QStringLiteral("https://api.example.com/v1"), "单个尾斜杠去除");
    check(QOpenAiRules::trimTrailingSlashes(QStringLiteral("https://api.example.com/v1///"))
              == QStringLiteral("https://api.example.com/v1"), "多个尾斜杠全去除");
    check(QOpenAiRules::trimTrailingSlashes(QStringLiteral("https://api.example.com//v1/"))
              == QStringLiteral("https://api.example.com//v1"), "只去尾部、中间斜杠不动");
    check(QOpenAiRules::trimTrailingSlashes(QStringLiteral("/")).isEmpty(), "纯斜杠 → 空串");
    check(QOpenAiRules::trimTrailingSlashes(QString()).isEmpty(), "空串 → 空串");
    check(QOpenAiRules::trimTrailingSlashes(QStringLiteral("https://x.com")) == QStringLiteral("https://x.com"),
          "无斜杠域名不变");

    // ---- ④ endpointFor：Chat → /chat/completions；legacy → /completions；先归一再拼 ----
    check(QOpenAiRules::endpointFor(QStringLiteral("https://api.example.com/v1"), false)
              == QStringLiteral("https://api.example.com/v1/chat/completions"), "Chat 端点");
    check(QOpenAiRules::endpointFor(QStringLiteral("https://api.example.com/v1"), true)
              == QStringLiteral("https://api.example.com/v1/completions"), "legacy 补全端点");
    check(QOpenAiRules::endpointFor(QStringLiteral("https://api.example.com/v1/"), false)
              == QStringLiteral("https://api.example.com/v1/chat/completions"), "尾斜杠基址先归一再拼");
    check(QOpenAiRules::endpointFor(QStringLiteral(""), false)
              == QStringLiteral("/chat/completions"), "空基址只剩端点路径");

    // ---- ⑤ parseErrorBody：残体合并 / JSON error.message(+code) / 非 JSON 截 400 / 空体回落 ----
    check(QOpenAiRules::parseErrorBody(
              QByteArray("{\"error\":{\"message\":\"rate limited\"}}\n"), QByteArray(), QByteArray(),
              QStringLiteral("fallback")) == QStringLiteral("rate limited"),
          "JSON 体取 error.message（pendingFrame 单行带尾换行的形态）");
    check(QOpenAiRules::parseErrorBody(
              QByteArray("{\"error\":{\"message\":\"bad key\",\"code\":\"invalid_api_key\"}}"),
              QByteArray(), QByteArray(), QStringLiteral("fallback"))
              == QStringLiteral("bad key [invalid_api_key]"),
          "message + code → \"msg [code]\"");
    check(QOpenAiRules::parseErrorBody(
              QByteArray("{\"error\":{\"message\":\"bad key\",\"code\":\"\"}}"), QByteArray(),
              QByteArray(), QStringLiteral("fallback")) == QStringLiteral("bad key"),
          "code 空串不附括号（与缺 code 键同形态）");
    check(QOpenAiRules::parseErrorBody(QByteArray("plain gateway error"), QByteArray(),
                                       QByteArray(), QStringLiteral("fallback"))
              == QStringLiteral("plain gateway error"),
          "非 JSON 体原样直呈");
    const QByteArray longBody(401, 'x');
    const QString truncated = QOpenAiRules::parseErrorBody(longBody, QByteArray(), QByteArray(),
                                                           QStringLiteral("fallback"));
    check(truncated.size() == 400, "非 JSON 体截到 400 字节");
    check(truncated == QString::fromUtf8(longBody.left(400)), "截断保留前 400 字节");
    check(QOpenAiRules::parseErrorBody(QByteArray("{\"error\":{\"message\":"),
                                       QByteArray("\"merged\"}}"), QByteArray(),
                                       QStringLiteral("fallback"))
              == QStringLiteral("merged"),
          "pendingFrame+buffer 双源以 '\\n' 拼回后整体解析");
    check(QOpenAiRules::parseErrorBody(QByteArray(), QByteArray(),
                                       QByteArray("{\"error\":{\"message\":\"from tail\"}}"),
                                       QStringLiteral("fallback")) == QStringLiteral("from tail"),
          "tail（reply->readAll 形态）参与合并");
    check(QOpenAiRules::parseErrorBody(QByteArray(), QByteArray(), QByteArray(),
                                       QStringLiteral("network failed")) == QStringLiteral("network failed"),
          "空体回落 fallback");
    check(QOpenAiRules::parseErrorBody(QByteArray("  \n"), QByteArray(),
                                       QByteArray("{\"error\":{\"message\":\"trimmed ok\"}}"),
                                       QStringLiteral("fallback")) == QStringLiteral("trimmed ok"),
          "残体首尾空白 trimmed 后仍按 JSON 解析");
    check(QOpenAiRules::parseErrorBody(QByteArray("{\"error\":{}}"), QByteArray(), QByteArray(),
                                       QStringLiteral("fallback")) == QStringLiteral("fallback"),
          "error 对象无 message 回落 fallback");

    // ---- ⑥ shouldSwitchFallback：达界 && 配置非空 && 未消耗，三条件缺一不可 ----
    check(QOpenAiRules::shouldSwitchFallback(2, 2, QStringLiteral("backup-model"), false),
          "恰达界 + 已配置 + 未消耗 → 换模");
    check(QOpenAiRules::shouldSwitchFallback(5, 2, QStringLiteral("backup-model"), false),
          "超界同样成立（不再触达由 usedFallback 挡）");
    check(!QOpenAiRules::shouldSwitchFallback(1, 2, QStringLiteral("backup-model"), false),
          "未达界不换模");
    check(!QOpenAiRules::shouldSwitchFallback(2, 2, QString(), false),
          "后备模型为空（禁用）不换模");
    check(!QOpenAiRules::shouldSwitchFallback(2, 2, QStringLiteral("backup-model"), true),
          "换模机会已消耗（每流至多一次）不换模");
    check(!QOpenAiRules::shouldSwitchFallback(1, 2, QString(), true),
          "三条件齐缺不换模");

    return TestHarness::failCount() - beforeFails;
}
