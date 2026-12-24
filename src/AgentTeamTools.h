#pragma once

// s18.9 测试切口批：队友侧 10 工具 schema 工厂从 AgentLoopTeam.cpp 抽出的纯头单源
// （MemoryRules.h 先例：具名 namespace + inline）。原 TU include AgentLoop.h（QOpenAi/
// QObject 世界）进不了 QtCore-only 测试目标；schema 工厂是该 TU 唯一的纯函数，D5 决策
// 与 lcc parity 全压在它上面——抽头后 tst_agentteamtools 直测。
// ⚠ 禁翻区：全部 QStringLiteral、永不 tr()（发往 LLM，纪律同主表 createToolsDefinition）。

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace AgentLoopTeam
{

// 队友侧 10 工具 schema（lcc TEAMMATE_TOOLS agent_teams_manager.py :100-212 逐字：
// base 五件 bash/read_file/write_file/edit_file/glob + send_message + submit_plan +
// list_tasks/claim_task/complete_task 借用件）。
// 决策 D5：与 AgentLoop::createToolsDefinition 的主表缓存分立——主表是 Lead 面 26 工具
//（动态 mcp__ 工具经 McpManager::assemble 每轮追加，不在此静态主表）；队友面刻意不含
// create_task/update_task/spawn/worktree/load_skill/compact/todo_write（只有 Lead 能改
// 依赖图、派活、开隔离区；lcc :188 注释同义）。
// 信封为 lite OpenAI function 形态（lcc anthropic input_schema 的转写，口径同主表）。
inline QJsonArray teammateToolsDefinition()
{
    // 函数局部 static：首次调用构建、此后零成本（原 .cpp 形态逐字保留）。
    static const QJsonArray cached = [] {
        auto prop = [](const QString &type) {
            QJsonObject o;
            o[QStringLiteral("type")] = type;
            return o;
        };
        auto tool = [&prop](const QString &name, const QString &description,
                            const QList<QPair<QString, QString>> &props,
                            const QStringList &required) {
            QJsonObject properties;
            for (const auto &p : props)
                properties.insert(p.first, prop(p.second));
            QJsonObject parameters;
            parameters[QStringLiteral("type")] = QStringLiteral("object");
            parameters[QStringLiteral("properties")] = properties;
            if (!required.isEmpty()) {
                QJsonArray req;
                for (const QString &r : required)
                    req.append(r);
                parameters[QStringLiteral("required")] = req;
            }
            QJsonObject function;
            function[QStringLiteral("name")] = name;
            function[QStringLiteral("description")] = description;
            function[QStringLiteral("parameters")] = parameters;
            QJsonObject item;
            item[QStringLiteral("type")] = QStringLiteral("function");
            item[QStringLiteral("function")] = function;
            return item;
        };

        QJsonArray tools;
        // —— 基五件（lcc _TEAMMATE_BASE_TOOLS；bash 无 run_in_background——队友不建后台台账）
        tools.append(tool(QStringLiteral("bash"), QStringLiteral("Run a shell command."),
                          {qMakePair(QString(QStringLiteral("command")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("command")}));
        // Gate③ NIT-2：desc 逐字对齐 lcc :113/:122（无句号；bash "Run a shell
        // command." lcc :103 原文带句号，lite 保持带句号=正确 parity）
        // props 有意偏离 lcc：加 offset（分页判据单源 ReadPaging.h，队友与宿主共用
        // runReadFileIn，能力必须同步开放；desc 平价不动，分页语义由截断措辞自带 next 指针传达）
        tools.append(tool(QStringLiteral("read_file"), QStringLiteral("Read file contents"),
                          {qMakePair(QString(QStringLiteral("path")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("offset")),
                                     QString(QStringLiteral("integer"))),
                           qMakePair(QString(QStringLiteral("limit")),
                                     QString(QStringLiteral("integer")))},
                          {QStringLiteral("path")}));
        tools.append(tool(QStringLiteral("write_file"), QStringLiteral("Write content to a file"),
                          {qMakePair(QString(QStringLiteral("path")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("content")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("path"), QStringLiteral("content")}));
        // 加 replace_all 属性、desc 保持 lcc 逐字平价不动（口径同 read_file 的 offset：
        // 队友面 desc 是平价件，新语义由工具返回措辞自带——歧义错误里明写
        // 「或置 replace_all=true 全替」，模型从回执学到用法，不靠 desc 预告知）
        tools.append(tool(QStringLiteral("edit_file"),
                          QStringLiteral("Replace exact text in a file once."),
                          {qMakePair(QString(QStringLiteral("path")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("old_string")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("new_string")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("replace_all")),
                                     QString(QStringLiteral("boolean")))},
                          {QStringLiteral("path"), QStringLiteral("old_string"),
                           QStringLiteral("new_string")}));
        tools.append(tool(QStringLiteral("glob"),
                          QStringLiteral("Find files matching a glob pattern; ** matches recursively."),
                          {qMakePair(QString(QStringLiteral("pattern")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("pattern")}));
        // grep：队友与子代理同享内容检索（探索是队友的本职，白名单加它的理由见 ToolNames.h 注释）。
        // 描述与主表 grep 的语义同源，措辞按队友面口径精简（lcc parity 不适用于 lite 自有工具）。
        tools.append(tool(QStringLiteral("grep"),
                          QStringLiteral("Search file contents under the workspace with a regular expression."),
                          {qMakePair(QString(QStringLiteral("pattern")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("path")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("glob")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("pattern")}));
        // —— 团队协作五件（submit_plan 不在 ToolNames：引擎匿名 ns 单源，此处 schema 字面量）
        tools.append(tool(QStringLiteral("send_message"),
                          QStringLiteral("Send an intermediate message to 'lead' or an active teammate."),
                          {qMakePair(QString(QStringLiteral("to")),
                                     QString(QStringLiteral("string"))),
                           qMakePair(QString(QStringLiteral("content")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("to"), QStringLiteral("content")}));
        tools.append(tool(QStringLiteral("submit_plan"),
                          QStringLiteral("Submit a work plan for Lead approval."),
                          {qMakePair(QString(QStringLiteral("plan")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("plan")}));
        // list_tasks：空 properties 且不写 required 键（lcc 同型；tool 工厂对空
        // required 列表即省略该键，口径同主表 list_tasks 手搓件）
        tools.append(tool(QStringLiteral("list_tasks"),
                          QStringLiteral("List tasks with status, owner, and dependencies."),
                          {}, {}));
        tools.append(tool(QStringLiteral("claim_task"),
                          QStringLiteral("Claim a pending task whose dependencies are complete."),
                          {qMakePair(QString(QStringLiteral("task_id")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("task_id")}));
        tools.append(tool(QStringLiteral("complete_task"),
                          QStringLiteral("Complete the task claimed by this agent."),
                          {qMakePair(QString(QStringLiteral("task_id")),
                                     QString(QStringLiteral("string")))},
                          {QStringLiteral("task_id")}));
        return tools;
    }();
    return cached;
}

} // namespace AgentLoopTeam
