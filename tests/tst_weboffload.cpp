// tst_weboffload.cpp - direct tests for src/WebOffload.h (web_fetch 交付侧卸载判据).
//
// 为什么这个套件存在：offloadWebFetch 的落盘动作在 CompactManager.cpp，该 TU include
// QOpenAi.h、随主程序链 Qt6::Network，进不了只链 Qt6::Core 的 lite-harness-tests（与
// ContextTrim.h 抽头当年「内核藏在 TeammateRuntime.cpp 里零直测」同一个病）。判据已抽进
// 纯头，本套件即把那条安全关键的判据钉死——它管的是「一次成功的抓取会不会被写成失败」。
//
// 断言分三组，方向各不相同：
//   ① 直通侧（shouldOffload=false）：短页、恰好等于阈值、失败串、已卸载形态。
//      失败串那组是本套件最重的一条——`Error:` 前缀是宿主唯一的失败信号
//      （RecoveryRules::isToolFailureText 四前缀），一旦被 <persisted-output> 换形裹掉，
//      失败的抓取就伪装成成功，模型会当正文读、答出页面上不存在的内容。
//   ② 卸载侧（shouldOffload=true）：默认满额正文必须触发。kWebMaxCharsDefault 若被调到
//      阈值以下，本功能静默失效而无人报错，故把两者的关系直接钉成断言。
//   ③ 接线侧（读源码）：offloadWebFetch 与宿主调用点都在 IO TU 里、无法执行，退而钉
//      「判据确实被引、字面量确实只剩一处」（tst_bubbleledger / tst_agentsize 同型先例）。
//
// 零夹具恒跑：WebOffload 不做 IO、不读配置，故不依赖 LITE_TEST_TMPROOT；③ 组读不到仓库
// 根时按既有口径 SKIP（不计失败），与 tst_bubbleledger 一致。

#include "TestHarness.h"

#include "WebOffload.h"

#include "AgentConstants.h"
#include "AgentRecovery.h"
#include "WebRules.h"

#include <QChar>
#include <QFile>
#include <QString>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;   // 同 tst_webrules/tst_bubbleledger/tst_agentsize 口径

// 造 n 个非 CJK 码元（estimateTokens 按 4 字符=1 token 向上取整）
QString asciiRun(qsizetype n)
{
    return QString(n, QLatin1Char('a'));
}

// 造 n 个 CJK 码元（estimateTokens 按 1:1 计）——同一阈值下两种语言的字符规模差 4 倍，
// 这正是阈值必须落在 token 域而非字符域的原因，两组边界各钉一条防口径回退。
QString cjkRun(qsizetype n)
{
    return QString(n, QChar(0x4E2D)); // 「中」，落在 isCjkCodePoint 的首段范围内
}

QString readRepoFile(const QString &root, const QString &rel, bool *ok)
{
    *ok = false;
    if (root.isEmpty())
        return QString();
    QFile f(root + QLatin1Char('/') + rel);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    const QString text = QString::fromUtf8(f.readAll());
    f.close();
    *ok = !text.isEmpty();
    return text;
}

void testPassThroughSide()
{
    check(!WebOffload::shouldOffload(QString()),
          "weboffload: empty output passes through");
    check(!WebOffload::shouldOffload(QStringLiteral("Fetched: example.com\n---\nshort body")),
          "weboffload: short receipt passes through");
    // 阈值是严格大于：恰好等于阈值的正文留着不动，免得边界线上反复落盘换形。
    check(!WebOffload::shouldOffload(asciiRun(8000)),
          "weboffload: exactly at the token threshold passes through");
    check(WebOffload::shouldOffload(asciiRun(8001)),
          "weboffload: one token over the threshold offloads");
    check(!WebOffload::shouldOffload(cjkRun(AgentConst::kWebOffloadTokenThreshold)),
          "weboffload: CJK run at the threshold passes through (threshold is token-domain)");
    check(WebOffload::shouldOffload(cjkRun(AgentConst::kWebOffloadTokenThreshold + 1)),
          "weboffload: CJK run one token over offloads");
    // 同一 token 阈值下 ASCII 要 8001 字符才触发、CJK 只要 2001 字符：折算口径没被写反。
    check(!WebOffload::shouldOffload(cjkRun(2001 - 1)),
          "weboffload: CJK 2000 chars is exactly at threshold, not over");
}

void testFailureNeverOffloads()
{
    // 陷阱①：四条失败前缀各自超长，仍必须原样交还（判据单源 RecoveryRules）。
    const QString bulk = asciiRun(9000);
    check(!WebOffload::shouldOffload(QStringLiteral("Error: web_fetch rejected the URL: ") + bulk),
          "weboffload: Error: receipt is never offloaded");
    check(!WebOffload::shouldOffload(QStringLiteral("Permission denied: interactive approval") + bulk),
          "weboffload: Permission denied receipt is never offloaded");
    check(!WebOffload::shouldOffload(QStringLiteral("Blocked: ") + bulk),
          "weboffload: Blocked: receipt is never offloaded");
    check(!WebOffload::shouldOffload(QStringLiteral("Unknown tool: ") + bulk),
          "weboffload: Unknown tool: receipt is never offloaded");
    // 反向：正文里内嵌小写 error: 不算失败前缀（判据大小写敏感是刻意的），照常卸载。
    check(WebOffload::shouldOffload(QStringLiteral("Fetched: example.com\nerror: in body\n") + bulk),
          "weboffload: an embedded lowercase error: in the body is not a failure prefix");
    // 失败串即便短也不该走到阈值比较——这里钉的是「先挡失败」的顺序，不是长度。
    check(!WebOffload::shouldOffload(QStringLiteral("Error: web_fetch timed out after 15000 ms")),
          "weboffload: short failure line passes through untouched");
}

void testAlreadyOffloadedShapeIsIdempotent()
{
    // 陷阱①的另一半：已卸载形态再走一次判据必须为 false，否则每次请求都会把
    // <persisted-output> 套娃落盘（persistedOutputPath 的 first-wins 识别同口径）。
    const QString shaped = WebOffload::persistedOpenTag()
        + QStringLiteral("Full output: C:/tmp/tool-results/call_1.txt\nPreview:\n")
        + asciiRun(9000);
    check(!WebOffload::shouldOffload(shaped),
          "weboffload: an already-persisted shape is not re-offloaded");
    // 开标签逐字符钉死：它是管线侧 extractPersistedCandidate 的识别式，改字形即两侧失配。
    check(WebOffload::persistedOpenTag() == QStringLiteral("<persisted-output>\n"),
          "weboffload: open tag keeps its exact literal shape (newline included)");
    check(shaped.startsWith(WebOffload::persistedOpenTag()),
          "weboffload: assembled shape really begins with the single-source open tag");
}

void testKeepOriginalOnFailure()
{
    const QString original = QStringLiteral("Fetched: example.com\n---\n") + asciiRun(9000);
    // 陷阱②：落盘失败串若被交还，isToolFailureText 会把一次成功的抓取判成失败卡。
    const QString ioFailed =
        QStringLiteral("Error: failed to persist tool output: call_9");
    check(WebOffload::keepOriginalOnFailure(original, ioFailed) == original,
          "weboffload: a failed persist falls back to the original body, not an Error: line");
    const QString persisted = WebOffload::persistedOpenTag()
        + QStringLiteral("Full output: C:/tmp/tool-results/call_9.txt\nPreview:\nhead\n")
        + QStringLiteral("</persisted-output>");
    check(WebOffload::keepOriginalOnFailure(original, persisted) == persisted,
          "weboffload: a successful persist is handed back as-is");
    // 空串不是失败：交回空串说明上游没产出，此时保留原样同样安全。
    check(WebOffload::keepOriginalOnFailure(original, QString()) == original,
          "weboffload: an empty persist result keeps the original");
}

void testThresholdAgainstFetchBudget()
{
    // 红线：默认满额正文必须触发卸载，否则本功能静默失效（阈值形同虚设）。
    const QString fullAscii = asciiRun(AgentConst::kWebMaxCharsDefault);
    check(AgentConst::estimateTokens(fullAscii) > AgentConst::kWebOffloadTokenThreshold,
          "weboffload: a default-budget ASCII page exceeds the offload threshold");
    check(WebOffload::shouldOffload(fullAscii),
          "weboffload: a default-budget ASCII page really offloads");
    const QString fullCjk = cjkRun(AgentConst::kWebMaxCharsDefault);
    check(WebOffload::shouldOffload(fullCjk),
          "weboffload: a default-budget CJK page really offloads");
    // 下界页（max_chars=kWebMaxCharsMin）不该被折腾：它本来就是模型主动只要个头。
    check(!WebOffload::shouldOffload(asciiRun(AgentConst::kWebMaxCharsMin)),
          "weboffload: a minimum-budget page is left alone");
    // 预览必须显著小于阈值，否则落盘换形省不下 token（白付一次 IO 与一次回读）。
    check(AgentConst::estimateTokens(asciiRun(AgentConst::kWebOffloadPreviewChars))
              < AgentConst::kWebOffloadTokenThreshold,
          "weboffload: the retained preview is well under the offload threshold");
    check(AgentConst::kWebOffloadPreviewChars < AgentConst::kWebMaxCharsDefault,
          "weboffload: preview chars stay below the default extraction budget");
    // 阈值字面值钉死（同 tst_agentconst 对 kWebMaxChars* 的口径）：动它必须是有意的。
    check(AgentConst::kWebOffloadTokenThreshold == 2000,
          "weboffload: offload token threshold is the pinned 2000");
    check(AgentConst::kWebOffloadPreviewChars == 1500,
          "weboffload: offload preview length is the pinned 1500");
}

void testRealReceiptShape()
{
    // 走真实的 successReceipt 组装，确认卸载判据作用在交付形态上而非手搓串上。
    const QString receipt = WebRules::successReceipt(
        QStringLiteral("https://example.com/docs"), 200,
        QStringLiteral("text/html; charset=utf-8"), QStringLiteral("Docs"),
        WebRules::ContentKind::Html, asciiRun(AgentConst::kWebMaxCharsDefault),
        AgentConst::kWebMaxCharsDefault);
    check(!receipt.startsWith(QStringLiteral("Error:")),
          "weboffload: the assembled receipt is a success shape");
    check(WebOffload::shouldOffload(receipt),
          "weboffload: a full-size real receipt is offloaded");
    const QString small = WebRules::successReceipt(
        QStringLiteral("https://example.com/x"), 200, QStringLiteral("text/plain"),
        QString(), WebRules::ContentKind::PlainText, QStringLiteral("tiny"), 20000);
    check(!WebOffload::shouldOffload(small),
          "weboffload: a small real receipt passes through");
}

void testWiringInSource()
{
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    bool okCm = false;
    bool okWeb = false;
    bool okConst = false;
    const QString cm = readRepoFile(root, QStringLiteral("src/CompactManager.cpp"), &okCm);
    const QString web = readRepoFile(root, QStringLiteral("src/AgentLoopWeb.cpp"), &okWeb);
    const QString cn = readRepoFile(root, QStringLiteral("src/AgentConstants.h"), &okConst);
    if (!okCm || !okWeb || !okConst)
    {
        TestHarness::skip("weboffload: SKIP (repo sources unreadable at this path)\n");
        return;
    }

    // 交付侧入口确实引了两条判据（而不是自己抄一份阈值比较）。
    check(cm.contains(QStringLiteral("WebOffload::shouldOffload")),
          "weboffload: offloadWebFetch consults WebOffload::shouldOffload");
    check(cm.contains(QStringLiteral("WebOffload::keepOriginalOnFailure")),
          "weboffload: offloadWebFetch consults WebOffload::keepOriginalOnFailure");
    check(cm.contains(QStringLiteral("kWebOffloadPreviewChars")),
          "weboffload: offloadWebFetch takes its preview length from AgentConst");
    // 盘形单源：开标签字面量在管线侧只剩 WebOffload.h 一处，CompactManager.cpp 里必须为 0。
    check(!cm.contains(QStringLiteral("<persisted-output>")),
          "weboffload: CompactManager.cpp no longer carries the open-tag literal inline");
    check(cm.contains(QStringLiteral("WebOffload::persistedOpenTag")),
          "weboffload: the persist chain reads the single-source open tag");
    // 宿主接线：web_fetch 的交付点必须过 offloadWebFetch，否则判据是死码。
    check(web.contains(QStringLiteral("m_compact.offloadWebFetch")),
          "weboffload: the web_fetch delivery point routes through offloadWebFetch");
    // 阈值与 max_chars 同族落在常量单源头（散进 .cpp 即第二处口径）。
    check(cn.contains(QStringLiteral("kWebOffloadTokenThreshold"))
              && cn.contains(QStringLiteral("kWebOffloadPreviewChars")),
          "weboffload: both offload constants live in AgentConstants.h");
}

} // namespace

int tst_weboffload()
{
    const int before = TestHarness::failCount();

    testPassThroughSide();
    testFailureNeverOffloads();
    testAlreadyOffloadedShapeIsIdempotent();
    testKeepOriginalOnFailure();
    testThresholdAgainstFetchBudget();
    testRealReceiptShape();
    testWiringInSource();

    return TestHarness::failCount() - before;
}
