// tst_subagentrules.cpp —— SubAgent 判据纯头直测（src/SubAgentRules.h，header-only 零 CMake 改动）
// 被测：filterSubTools 白名单过滤与 bash 剥参 / system prompt / 停跑与兜底文案
//
// 本套件的存在意义：SubAgent.cpp include AgentLoop.h（friend ToolHandler）与 QOpenAi.h
//（链 Qt6::Network），物理上进不了只链 Qt6::Core 的测试目标——工具白名单（哪些工具允许
// 子代理用）、bash 的 run_in_background schema 剥除（子代理禁后台）、轮次预算停跑文案这些
// 判据错了会导致行为回归（子代理拿到不该有的工具、后台漏洞重开），改造前却一条断言都没有。
// 判据抽到纯头后由本套件钉死；SubAgent.cpp 留薄壳转发。
//
// 覆盖面边界（勿高估）：测的是**过滤与文案判据本体**，不是 SubAgent 的执行接线
//（executeTool 的后台降级日志、权限路由、bash 进程链）——那些在链 Network 的 TU，验证
// 手段仍是冒烟。schema 层剥参与执行层禁后台是双保险，本套件只钉 schema 这一层。
//
// 零夹具依赖（不读 LITE_TEST_TMPROOT），任何环境全量执行。

#include "TestHarness.h"

#include "SubAgentRules.h"
#include "ToolNames.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace {

// 构造一个工具定义条目（OpenAI tools 信封：{type:function, function:{name, parameters}}）
QJsonObject toolEntry(const QString &name, const QJsonObject &parameters = QJsonObject())
{
    QJsonObject fn;
    fn.insert(QStringLiteral("name"), name);
    fn.insert(QStringLiteral("parameters"), parameters);
    QJsonObject entry;
    entry.insert(QStringLiteral("type"), QStringLiteral("function"));
    entry.insert(QStringLiteral("function"), fn);
    return entry;
}

// 按 function.name 找条目（找不到返回空对象）
QJsonObject entryNamed(const QJsonArray &arr, const QString &name)
{
    for (const QJsonValue &v : arr) {
        const QJsonObject fn = v.toObject().value(QStringLiteral("function")).toObject();
        if (fn.value(QStringLiteral("name")).toString() == name) {
            return v.toObject();
        }
    }
    return QJsonObject();
}

} // namespace

int tst_subagentrules()
{
    const int before = TestHarness::failCount();
    auto check = [](bool ok, const char *what) { TestHarness::check(ok, what); };

    // ── ① filterSubTools：白名单 6 件保留、非白名单剔除 ──────────────────
    {
        // 手工造「全量」定义（真实全量是 AgentLoop::createToolsDefinition，进不了本目标；
        // 白名单过滤判据只需入参形态，不需真身）。
        QJsonArray all;
        all.append(toolEntry(ToolNames::BASH));
        all.append(toolEntry(ToolNames::READ_FILE));
        all.append(toolEntry(ToolNames::WRITE_FILE));
        all.append(toolEntry(ToolNames::EDIT_FILE));
        all.append(toolEntry(ToolNames::GLOB));
        all.append(toolEntry(ToolNames::GREP));
        // 非白名单：todo_write/task（主循环专属）、send_message（队友协议件）、mcp__ 前缀
        all.append(toolEntry(QStringLiteral("todo_write")));
        all.append(toolEntry(QStringLiteral("task")));
        all.append(toolEntry(QStringLiteral("send_message")));
        all.append(toolEntry(QStringLiteral("mcp__srv__tool")));
        // 无名条目（畸形）：同样剔除
        QJsonObject nameless;
        nameless.insert(QStringLiteral("type"), QStringLiteral("function"));
        all.append(nameless);

        const QJsonArray sub = SubAgentRules::filterSubTools(all);
        check(sub.size() == 6, "白名单过滤：恰好保留 6 件");
        const QStringList expectNames = {
            ToolNames::BASH, ToolNames::READ_FILE, ToolNames::WRITE_FILE,
            ToolNames::EDIT_FILE, ToolNames::GLOB, ToolNames::GREP,
        };
        bool orderOk = true;
        for (int i = 0; i < sub.size(); ++i) {
            const QString n = sub.at(i).toObject()
                                  .value(QStringLiteral("function"))
                                  .toObject()
                                  .value(QStringLiteral("name"))
                                  .toString();
            if (n != expectNames.at(i))
                orderOk = false;
        }
        check(orderOk, "白名单过滤：输出保持输入顺序且恰为 6 白名单");
        check(entryNamed(sub, QStringLiteral("todo_write")).isEmpty()
                  && entryNamed(sub, QStringLiteral("task")).isEmpty()
                  && entryNamed(sub, QStringLiteral("send_message")).isEmpty()
                  && entryNamed(sub, QStringLiteral("mcp__srv__tool")).isEmpty(),
              "白名单过滤：todo_write/task/send_message/mcp__ 全部剔除");
    }

    // ── ② filterSubTools：bash schema 剥 run_in_background（子代理禁后台·schema 层）──
    {
        QJsonObject params;
        params.insert(QStringLiteral("type"), QStringLiteral("object"));
        QJsonObject props;
        props.insert(QStringLiteral("command"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}});
        props.insert(QStringLiteral("run_in_background"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")}});
        props.insert(QStringLiteral("timeout"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("number")}});
        params.insert(QStringLiteral("properties"), props);
        params.insert(QStringLiteral("required"),
                      QJsonArray{QStringLiteral("command")});

        QJsonArray all;
        all.append(toolEntry(ToolNames::BASH, params));

        const QJsonArray sub = SubAgentRules::filterSubTools(all);
        check(sub.size() == 1, "bash 剥参：白名单 bash 保留");
        const QJsonObject outFn = sub.at(0).toObject()
                                      .value(QStringLiteral("function"))
                                      .toObject();
        const QJsonObject outProps = outFn.value(QStringLiteral("parameters"))
                                         .toObject()
                                         .value(QStringLiteral("properties"))
                                         .toObject();
        check(!outProps.contains(QStringLiteral("run_in_background")),
              "bash 剥参：properties 剔除 run_in_background");
        check(outProps.contains(QStringLiteral("command"))
                  && outProps.contains(QStringLiteral("timeout")),
              "bash 剥参：command/timeout 属性保留");
        const QJsonArray outRequired = outFn.value(QStringLiteral("parameters"))
                                           .toObject()
                                           .value(QStringLiteral("required"))
                                           .toArray();
        check(outRequired.size() == 1
                  && outRequired.at(0).toString() == QStringLiteral("command"),
              "bash 剥参：required 原样保留（run_in_background 本就不在内）");
        check(outFn.value(QStringLiteral("parameters"))
                      .toObject()
                      .value(QStringLiteral("type"))
                      .toString() == QStringLiteral("object"),
              "bash 剥参：parameters.type=object 原样保留");
        // 信封其余键（type:function / function.name）不受剥参影响
        const QJsonObject outEntry = sub.at(0).toObject();
        check(outEntry.value(QStringLiteral("type")).toString() == QStringLiteral("function")
                  && outFn.value(QStringLiteral("name")).toString() == ToolNames::BASH,
              "bash 剥参：信封 type/function.name 原样保留");
    }

    // ── ③ filterSubTools：非 bash 白名单工具原样透传 ─────────────────────
    {
        QJsonObject params;
        params.insert(QStringLiteral("type"), QStringLiteral("object"));
        QJsonObject props;
        props.insert(QStringLiteral("file_path"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}});
        params.insert(QStringLiteral("properties"), props);

        QJsonArray all;
        const QJsonObject readEntry = toolEntry(ToolNames::READ_FILE, params);
        all.append(readEntry);
        all.append(toolEntry(ToolNames::BASH)); // 混入 bash 验证不影响他人

        const QJsonArray sub = SubAgentRules::filterSubTools(all);
        check(sub.size() == 2, "透传：两件白名单都保留");
        // 非 bash 条目逐字段相等（QJsonObject 值比较，隐式共享不改动）
        check(sub.at(0).toObject() == readEntry,
              "透传：read_file 条目与输入逐字段相等（不被改写）");
        const QJsonObject globOnly = entryNamed(sub, ToolNames::READ_FILE);
        check(!globOnly.isEmpty()
                  && globOnly.value(QStringLiteral("function"))
                         .toObject()
                         .value(QStringLiteral("parameters"))
                         .toObject()
                         .value(QStringLiteral("properties"))
                         .toObject()
                         .contains(QStringLiteral("file_path")),
              "透传：read_file 的 schema 原样（不经 bash 剥参分支）");
    }

    // ── ④ filterSubTools：空入参与全非白名单 ────────────────────────────
    {
        check(SubAgentRules::filterSubTools(QJsonArray()).isEmpty(),
              "空入参：返回空数组");
        QJsonArray none;
        none.append(toolEntry(QStringLiteral("send_message")));
        none.append(toolEntry(QStringLiteral("todo_write")));
        check(SubAgentRules::filterSubTools(none).isEmpty(),
              "全非白名单：返回空数组");
    }

    // ── ⑤ systemPrompt：workDir 插值与两段形态（有意偏差：句间空格规整，见纯头注释）──
    {
        const QString sp = SubAgentRules::systemPrompt(QStringLiteral("D:/w/alpha"));
        check(sp.startsWith(QStringLiteral("You are a coding agent at ")),
              "systemPrompt：开头锚点句");
        check(sp.contains(QStringLiteral("D:/w/alpha")),
              "systemPrompt：workDir 已插值");
        check(!sp.contains(QStringLiteral("%1")), "systemPrompt：无残留占位符");
        check(sp.contains(QStringLiteral("Complete the given task")),
              "systemPrompt：任务执行指令在位");
        check(sp.endsWith(QStringLiteral("return a concise final answer.")),
              "systemPrompt：结尾锚点句（收尾契约在位）");
        check(sp == SubAgentRules::systemPrompt(QStringLiteral("D:/w/alpha")),
              "systemPrompt：纯函数（同入参同输出）");
        check(SubAgentRules::systemPrompt(QString()) == SubAgentRules::systemPrompt(QString()),
              "systemPrompt：空 workDir 无分支（照拼空串）");
    }

    // ── ⑥ 预算停跑与兜底文案（lcc 对齐的禁翻区字面量）────────────────────
    {
        check(SubAgentRules::turnBudgetStopText(7)
                  == QStringLiteral("Subagent stopped after 7 turns without a final answer."),
              "turnBudgetStopText：逐字形态（7 轮插值）");
        check(SubAgentRules::turnBudgetStopText(1)
                  == QStringLiteral("Subagent stopped after 1 turns without a final answer."),
              "turnBudgetStopText：1 轮无单复数分支（lcc f-string 同形）");
        check(SubAgentRules::noSummaryFallback() == QStringLiteral("(no summary)"),
              "noSummaryFallback：兜底文案逐字");
        check(SubAgentRules::apiFailedText(QStringLiteral("boom"))
                  == QStringLiteral("Error: subagent API call failed: boom"),
              "apiFailedText：前缀与消息拼接逐字");
        check(SubAgentRules::apiFailedText(QString())
                  == QStringLiteral("Error: subagent API call failed: "),
              "apiFailedText：空消息仍保留承重前缀（可判定性）");
        check(SubAgentRules::apiFailedText(QStringLiteral("x"))
                      .startsWith(QStringLiteral("Error: ")),
              "apiFailedText：Error: 承重前缀在位（主循环折叠失败文案族）");
    }

    return TestHarness::failCount() - before;
}
