// tst_agentteamtools.cpp —— 队友侧 10 工具 schema 判据（AgentTeamTools.h 抽头批）。
// AgentLoopTeam.cpp 首个可测切口：该 TU include AgentLoop.h（QOpenAi/QObject 世界）
// 进不了 QtCore-only 测试目标，而 schema 工厂是其中唯一纯函数——D5 决策（Lead 独占件
// 不上队友面）与 lcc TEAMMATE_TOOLS :100-212 逐字 parity 全压在它上面，此前零覆盖。
// 零夹具恒跑，不发任何请求。
#include "AgentTeamTools.h"
#include "TestHarness.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

int tst_agentteamtools()
{
    const int before = TestHarness::failCount();
    const QJsonArray tools = AgentLoopTeam::teammateToolsDefinition();

    // —— ① 数量与名字集合（submit_plan/send_message 不在 ToolNames.h：引擎匿名 ns
    //      单源，此处集合用字面量，不拿 ToolNames 全集对比）——
    TestHarness::check(tools.size() == 11, "agents: exactly 11 teammate tools");
    QStringList names;
    for (const auto &v : tools) {
        names << v.toObject()[QStringLiteral("function")]
                    .toObject()[QStringLiteral("name")].toString();
    }
    QStringList expectedSorted = {
        QStringLiteral("bash"), QStringLiteral("read_file"),
        QStringLiteral("write_file"), QStringLiteral("edit_file"), QStringLiteral("glob"),
        QStringLiteral("grep"),
        QStringLiteral("send_message"), QStringLiteral("submit_plan"),
        QStringLiteral("list_tasks"), QStringLiteral("claim_task"),
        QStringLiteral("complete_task")};
    expectedSorted.sort();
    names.sort();
    TestHarness::check(names == expectedSorted, "agents: tool name set verbatim");

    // —— ② D5：Lead 独占件与动态 mcp__ 前缀零出现 ——
    const QString joined = names.join(QStringLiteral(","));
    TestHarness::check(!joined.contains(QStringLiteral("create_task")),
                       "agents: no lead-only create_task");
    TestHarness::check(!joined.contains(QStringLiteral("update_task")),
                       "agents: no lead-only update_task");
    TestHarness::check(!joined.contains(QStringLiteral("spawn")), "agents: no lead-only spawn");
    TestHarness::check(!joined.contains(QStringLiteral("worktree")),
                       "agents: no lead-only worktree");
    TestHarness::check(!joined.contains(QStringLiteral("load_skill")),
                       "agents: no lead-only load_skill");
    TestHarness::check(!joined.contains(QStringLiteral("compact")),
                       "agents: no lead-only compact");
    TestHarness::check(!joined.contains(QStringLiteral("todo_write")),
                       "agents: no lead-only todo_write");
    TestHarness::check(!joined.contains(QStringLiteral("mcp__")),
                       "agents: no dynamic mcp__ entry");

    // —— ③ 信封形态：type=function / function 三键 / parameters.type=object ——
    for (const auto &v : tools) {
        const QJsonObject item = v.toObject();
        const bool envelope =
            item[QStringLiteral("type")].toString() == QStringLiteral("function")
            && item.contains(QStringLiteral("function"));
        TestHarness::check(envelope, "agents: OpenAI function envelope");
        const QJsonObject fn = item[QStringLiteral("function")].toObject();
        const bool shape = !fn[QStringLiteral("name")].toString().isEmpty()
                           && !fn[QStringLiteral("description")].toString().isEmpty()
                           && fn[QStringLiteral("parameters")]
                                      .toObject()[QStringLiteral("type")].toString()
                                  == QStringLiteral("object");
        TestHarness::check(shape, "agents: name/description/parameters.object shape");
    }

    // —— ④ required 约定：list_tasks 刻意省略 required 键（lcc 同型），其余 10 个非空 ——
    int withRequired = 0;
    QJsonObject listTasksParams;
    for (const auto &v : tools) {
        const QJsonObject fn = v.toObject()[QStringLiteral("function")].toObject();
        const QJsonObject params = fn[QStringLiteral("parameters")].toObject();
        if (fn[QStringLiteral("name")].toString() == QStringLiteral("list_tasks"))
            listTasksParams = params;
        else if (params.contains(QStringLiteral("required"))
                 && params[QStringLiteral("required")].toArray().size() > 0)
            ++withRequired;
    }
    TestHarness::check(!listTasksParams.contains(QStringLiteral("required")),
                       "agents: list_tasks omits required key (lcc parity)");
    TestHarness::check(withRequired == 10, "agents: other 10 tools carry non-empty required");

    // —— ⑤ bash 判据：恰一个 command 属性、无 run_in_background（队友不建后台台账）——
    QJsonObject bashFn;
    for (const auto &v : tools) {
        const QJsonObject fn = v.toObject()[QStringLiteral("function")].toObject();
        if (fn[QStringLiteral("name")].toString() == QStringLiteral("bash"))
            bashFn = fn;
    }
    const QJsonObject bashProps =
        bashFn[QStringLiteral("parameters")].toObject()[QStringLiteral("properties")].toObject();
    TestHarness::check(bashProps.size() == 1 && bashProps.contains(QStringLiteral("command")),
                       "agents: bash has exactly {command}");
    TestHarness::check(!bashProps.contains(QStringLiteral("run_in_background")),
                       "agents: bash carries no run_in_background");

    // —— ⑥ desc parity 抽查（Gate③ NIT-2 逐字：句号有无是承重细节）——
    const auto desc = [&tools](const QString &name) -> QString {
        for (const auto &v : tools) {
            const QJsonObject fn = v.toObject()[QStringLiteral("function")].toObject();
            if (fn[QStringLiteral("name")].toString() == name)
                return fn[QStringLiteral("description")].toString();
        }
        return QString();
    };
    TestHarness::check(desc(QStringLiteral("bash")) == QStringLiteral("Run a shell command."),
                       "agents: bash desc keeps trailing period (lcc :103)");
    TestHarness::check(desc(QStringLiteral("read_file")) == QStringLiteral("Read file contents"),
                       "agents: read_file desc has no period (lcc :113 parity)");
    TestHarness::check(desc(QStringLiteral("edit_file"))
                           == QStringLiteral("Replace exact text in a file once."),
                       "agents: edit_file desc verbatim");
    TestHarness::check(desc(QStringLiteral("submit_plan"))
                           == QStringLiteral("Submit a work plan for Lead approval."),
                       "agents: submit_plan desc verbatim");

    // —— ⑦ 缓存稳定性：函数局部 static，两次调用逐字相等 ——
    const QString once = QString::fromUtf8(QJsonDocument(tools).toJson(QJsonDocument::Compact));
    const QString twice = QString::fromUtf8(
        QJsonDocument(AgentLoopTeam::teammateToolsDefinition()).toJson(QJsonDocument::Compact));
    TestHarness::check(once == twice && !once.isEmpty(),
                       "agents: cached definition stable across calls");

    return TestHarness::failCount() - before;
}
