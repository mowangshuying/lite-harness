// tst_toolcallrules.cpp —— 工具调用读侧判据纯头直测（src/ToolCallRules.h，header-only 零 CMake 改动）
// 被测：toolSummary 逐工具摘要口径 / callToolName·callToolArgsText 读法 /
//       parseToolCall 严格解析（errorText 文案与 100 字符截断）/ parseToolArgsText 宽容解析
//
// 本套件的存在意义：AgentLoop 家族 17 TU 带 moc 且经 AgentLoop.h 链 QOpenAi.h
//（Qt6::Network），物理上进不了只链 Qt6::Core 的测试目标——这组判据是「agents-tests
// 零覆盖名单」的最后一块。toolSummary 的固定文案（"update task list"/"schedule cron " 等）
// 是工具卡摘要与 lcc 钩子语义的承重字面量；parseToolCall 的 errorText 是回填给模型的自纠
// 文案（C 类禁翻区）——摘要拼错只是卡片难看，errorText 拼错即「本地全绿、线上模型带病自纠」。
// 判据抽到纯头后由本套件钉死；AgentLoopTools.cpp 留协议装配与工具分发本体。
//
// 覆盖面边界（勿高估）：测的是**读侧判据本体**，不是 executeTool 的分发接线
//（钩子链、异步特判、onToolFinished 回填）——那些仍在链 Network 的 TU，验证手段是冒烟。
//
// 零夹具依赖（不读 LITE_TEST_TMPROOT），任何环境全量执行。

#include "TestHarness.h"

#include "ToolCallRules.h"
#include "ToolNames.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace {

QJsonObject call(const QString &name, const QString &argsText)
{
    QJsonObject fn;
    fn.insert(QStringLiteral("name"), name);
    fn.insert(QStringLiteral("arguments"), argsText);
    QJsonObject c;
    c.insert(QStringLiteral("function"), fn);
    return c;
}

// 参数类工具的摘要口径表：{工具名, 取参键}
struct SummaryCase
{
    const char *tool;
    const char *key;
};
const SummaryCase kSummaryCases[] = {
    {"bash", "command"},   {"glob", "pattern"},      {"grep", "pattern"},
    {"read_file", "path"}, {"write_file", "path"},   {"edit_file", "path"},
    {"restore_file", "path"},                        {"task", "prompt"},
    {"load_skill", "name"},                          {"create_task", "subject"},
    {"update_task", "task_id"},                      {"get_task", "task_id"},
    {"claim_task", "task_id"},                       {"complete_task", "task_id"},
    {"spawn_teammate", "name"},                      {"request_shutdown", "teammate"},
    {"request_plan", "teammate"},                    {"review_plan", "request_id"},
    {"create_worktree", "name"},                     {"connect_mcp", "name"},
    {"workflow", "name"},   {"web_fetch", "url"},    {"web_search", "query"},
};

} // namespace

int tst_toolcallrules()
{
    using namespace ToolCallRules;
    const int before = TestHarness::failCount();
    auto check = [](bool ok, const char *what) { TestHarness::check(ok, what); };

    // ── ① toolSummary：参数类工具逐条（摘要 = args 里对应键的字符串值）──────
    for (const SummaryCase &sc : kSummaryCases)
    {
        QJsonObject args;
        args.insert(QLatin1String(sc.key), QStringLiteral("v_") + QLatin1String(sc.key));
        const QString got = toolSummary(QLatin1String(sc.tool), args);
        check(got == QStringLiteral("v_") + QLatin1String(sc.key),
              QStringLiteral("toolSummary：%1 → %2").arg(QLatin1String(sc.tool), QLatin1String(sc.key))
                  .toUtf8().constData());
    }

    // ── ② toolSummary：固定文案类（lcc 语义原文，禁翻区字面量）────────────
    {
        check(toolSummary(ToolNames::TODO_WRITE, QJsonObject())
                  == QStringLiteral("update task list"),
              "toolSummary：todo_write 固定文案（无末尾冒号）");
        check(toolSummary(ToolNames::LIST_TASKS, QJsonObject()) == QStringLiteral("task list"),
              "toolSummary：list_tasks 固定文案");
        check(toolSummary(ToolNames::LIST_CRONS, QJsonObject()) == QStringLiteral("cron list"),
              "toolSummary：list_crons 固定文案");
        check(toolSummary(ToolNames::LIST_TEAMMATES, QJsonObject()) == QStringLiteral("teammate list"),
              "toolSummary：list_teammates 固定文案");
        check(toolSummary(ToolNames::SCHEDULE_CRON, QJsonObject{{QStringLiteral("cron"), QStringLiteral("0 0 1 * * *")}})
                  == QStringLiteral("schedule cron 0 0 1 * * *"),
              "toolSummary：schedule_cron 前缀 + cron 表达式");
        check(toolSummary(ToolNames::CANCEL_CRON, QJsonObject{{QStringLiteral("job_id"), QStringLiteral("job7")}})
                  == QStringLiteral("cancel cron job7"),
              "toolSummary：cancel_cron 前缀 + job_id");
        check(toolSummary(ToolNames::SEND_MESSAGE, QJsonObject{{QStringLiteral("to"), QStringLiteral("alice")}})
                  == QStringLiteral("to alice"),
              "toolSummary：send_message 前缀 + 收件人");
    }

    // ── ③ toolSummary：缺参与未知工具（空串 = 无摘要可展示）───────────────
    {
        check(toolSummary(ToolNames::BASH, QJsonObject()).isEmpty(),
              "toolSummary：已知工具缺参数键 → 空串");
        check(toolSummary(QStringLiteral("no_such_tool"), QJsonObject{{QStringLiteral("x"), QStringLiteral("y")}})
                  .isEmpty(),
              "toolSummary：未知工具 → 空串（不误读任意键）");
        check(toolSummary(ToolNames::COMPACT, QJsonObject()).isEmpty(),
              "toolSummary：compact 无摘要分支（钩子前特判工具）");
    }

    // ── ④ callToolName / callToolArgsText：function 信封读取口径 ───────────
    {
        const QJsonObject c = call(ToolNames::READ_FILE, QStringLiteral("{\"path\":\"a\"}"));
        check(callToolName(c) == ToolNames::READ_FILE, "callToolName：正常读法");
        check(callToolArgsText(c) == QStringLiteral("{\"path\":\"a\"}"), "callToolArgsText：正常读法");
        check(callToolName(QJsonObject()).isEmpty(), "callToolName：缺 function 键 → 空串");
        check(callToolArgsText(QJsonObject()).isEmpty(), "callToolArgsText：缺 function 键 → 空串");
        check(callToolName(QJsonObject{{QStringLiteral("function"), QStringLiteral("not-an-object")}})
                  .isEmpty(),
              "callToolName：function 非对象 → 空串（不崩）");
    }

    // ── ⑤ parseToolCall：空/纯空白/缺参 → ok 且 args 空对象（无参工具合法路径）──
    {
        const ToolCallView empty = parseToolCall(call(ToolNames::LIST_TASKS, QString()));
        check(empty.ok(), "parseToolCall：空 arguments → ok");
        check(empty.args.isEmpty(), "parseToolCall：空 arguments → args 空对象");
        check(empty.name == ToolNames::LIST_TASKS, "parseToolCall：name 照常透传");
        check(parseToolCall(call(ToolNames::COMPACT, QStringLiteral("   \t\n"))).ok(),
              "parseToolCall：纯空白 arguments → ok（trim 判定）");
        check(parseToolCall(QJsonObject()).ok(), "parseToolCall：无 arguments 键 → ok");
    }

    // ── ⑥ parseToolCall：非法 JSON → errorText 回填文案（模型自纠口径）────
    {
        const ToolCallView bad = parseToolCall(call(ToolNames::WRITE_FILE, QStringLiteral("{bad json")));
        check(!bad.ok(), "parseToolCall：非法 JSON → !ok");
        check(bad.errorText.startsWith(QStringLiteral("Error: invalid tool arguments JSON")),
              "parseToolCall：errorText 承重前缀逐字");
        check(bad.errorText.contains(QStringLiteral("{bad json")),
              "parseToolCall：errorText 携带原始参数（便于自纠）");
        check(bad.args.isEmpty(), "parseToolCall：失败路径 args 保持空对象");
        check(parseToolCall(call(ToolNames::GREP, QStringLiteral("[1,2]"))).errorText
                  .startsWith(QStringLiteral("Error: invalid tool arguments JSON")),
              "parseToolCall：JSON 数组非对象 → errorText（仅认 object）");
        check(parseToolCall(call(ToolNames::GREP, QStringLiteral("42"))).errorText
                  .startsWith(QStringLiteral("Error: invalid tool arguments JSON")),
              "parseToolCall：JSON 标量非对象 → errorText");
    }

    // ── ⑦ parseToolCall：>100 字符原始参数截断（前 100 在、第 101 不在）────
    {
        QString longArgs = QStringLiteral("{\"k\":\"");
        for (int i = 0; i < 150; ++i)
            longArgs += QLatin1Char('x');
        longArgs += QLatin1Char('"');
        // 上面这串本身就是非法 JSON（缺闭括号），errorText 携带其前 100 字符
        const QString err = parseToolCall(call(ToolNames::EDIT_FILE, longArgs)).errorText;
        check(err.contains(longArgs.left(100)), "parseToolCall：errorText 含原始参数前 100 字符");
        check(!err.contains(longArgs.right(60)), "parseToolCall：第 101 字符起被截断");
    }

    // ── ⑧ parseToolCall：合法对象 → args 命中 ─────────────────────────────
    {
        const ToolCallView good = parseToolCall(
            call(ToolNames::WRITE_FILE, QStringLiteral("{\"path\":\"a.txt\",\"content\":\"hi\"}")));
        check(good.ok(), "parseToolCall：合法对象 → ok");
        check(good.args.value(QStringLiteral("path")).toString() == QStringLiteral("a.txt"),
              "parseToolCall：args 键值命中");
        check(good.errorText.isEmpty(), "parseToolCall：成功路径 errorText 为空");
    }

    // ── ⑨ parseToolArgsText：宽容解析（只读预览路径，非法一律空对象）──────
    {
        check(parseToolArgsText(QString()).isEmpty(), "parseToolArgsText：空串 → 空对象");
        check(parseToolArgsText(QStringLiteral("  ")).isEmpty(), "parseToolArgsText：纯空白 → 空对象");
        check(parseToolArgsText(QStringLiteral("{bad")).isEmpty(), "parseToolArgsText：非法 JSON → 空对象");
        check(parseToolArgsText(QStringLiteral("[1]")).isEmpty(),
              "parseToolArgsText：数组 → 空对象（object() 对非对象得空）");
        check(parseToolArgsText(QStringLiteral("{\"a\":1}"))
                  .value(QStringLiteral("a")).toInt() == 1,
              "parseToolArgsText：合法对象命中");
    }

    // ── ⑩ callToolArgs：等价 parseToolCall().args（含失败路径空对象）──────
    {
        check(callToolArgs(call(ToolNames::TASK, QStringLiteral("{\"prompt\":\"p\"}")))
                  .value(QStringLiteral("prompt")).toString() == QStringLiteral("p"),
              "callToolArgs：成功路径命中");
        check(callToolArgs(call(ToolNames::TASK, QStringLiteral("{bad"))).isEmpty(),
              "callToolArgs：失败路径 → 空对象（钩子链安全读法）");
    }

    // ── ⑪ ToolCallView::ok() 语义（errorText 空即 ok）──────────────────────
    {
        ToolCallView v;
        check(v.ok(), "ToolCallView：默认构造 ok（errorText 空）");
        v.errorText = QStringLiteral("x");
        check(!v.ok(), "ToolCallView：errorText 非空即 !ok");
    }

    return TestHarness::failCount() - before;
}
