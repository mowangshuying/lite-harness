#pragma once

// 工具调用读侧判据纯头（零 IO、纯 QtCore；命名沿 QOpenAiRules.h/SubAgentRules.h 先例）：
// 自 AgentLoopTools.cpp（namespace AgentLoopDetail）逐字抽出——AgentLoop 家族 17 TU 带 moc
// 且经 AgentLoop.h 链 QOpenAi.h（Qt6::Network），物理上进不了只链 Qt6::Core 的测试目标
//（agents-tests「零覆盖名单」最后一项的判据面），抽到本头由 tst_toolcallrules 直测。
// AgentLoopInternal.h 经 using 把名字引入 AgentLoopDetail，全仓 AgentLoopDetail::* 调用点
// 写法不变；AgentLoopTools.cpp 只留 makeToolResult/snapshotMessages 与工具分发本体。
//
// 禁翻区口径：toolSummary 的固定文案（"update task list"/"task list"/"schedule cron " 等）
// 是 lcc s05-s13 钩子摘要语义的原文或登记偏差（逐条见函数内注释），QStringLiteral 原样
// 不 tr()；parseToolCall 的 errorText 是回填给模型的自纠文案（含 C 前缀约定），同样禁翻。

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>

#include "ToolNames.h"

namespace ToolCallRules {

// 工具调用的关键参数摘要（lcc s02 tool_use info：bash→command、glob→pattern、文件工具→path；
// s05 起 todo_write 为固定文案；s06 起 task→prompt；s07 起 load_skill→name，对齐 lcc 日志语义）
inline QString toolSummary(const QString &toolName, const QJsonObject &args)
{
    if (toolName == ToolNames::BASH)
        return args.value(QStringLiteral("command")).toString();
    if (toolName == ToolNames::GLOB)
        return args.value(QStringLiteral("pattern")).toString();
    if (toolName == ToolNames::GREP)
        return args.value(QStringLiteral("pattern")).toString(); // 摘要取正则，同 glob 取模式
    if (toolName == ToolNames::READ_FILE || toolName == ToolNames::WRITE_FILE
        || toolName == ToolNames::EDIT_FILE)
        return args.value(QStringLiteral("path")).toString();
    if (toolName == ToolNames::RESTORE_FILE)
        return args.value(QStringLiteral("path")).toString(); // 摘要取路径，同文件三件套
    if (toolName == ToolNames::TODO_WRITE)
        return QStringLiteral("update task list"); // lcc s06 原文（hooks.py）已去掉末尾冒号
    if (toolName == ToolNames::TASK)
        return args.value(QStringLiteral("prompt")).toString();
    if (toolName == ToolNames::LOAD_SKILL)
        return args.value(QStringLiteral("name")).toString(); // lcc s07：摘要取技能名
    // lcc s10 任务图：create_task→subject；list_tasks→自拟固定短文本（仿 todo_write 风格，登记偏差）；
    // update/get/claim/complete_task→task_id（toolUseInfo 不加对应分支——lcc s10 hooks.py 字节不变）
    if (toolName == ToolNames::CREATE_TASK)
        return args.value(QStringLiteral("subject")).toString();
    if (toolName == ToolNames::LIST_TASKS)
        return QStringLiteral("task list");
    if (toolName == ToolNames::UPDATE_TASK || toolName == ToolNames::GET_TASK
        || toolName == ToolNames::CLAIM_TASK || toolName == ToolNames::COMPLETE_TASK)
        return args.value(QStringLiteral("task_id")).toString();
    // lcc s12 定时任务：摘要取 cron 表达式/固定短文本/job_id（仿 s10 风格，lcc 无对应钩子文案）
    if (toolName == ToolNames::SCHEDULE_CRON)
        return QStringLiteral("schedule cron ") + args.value(QStringLiteral("cron")).toString();
    if (toolName == ToolNames::LIST_CRONS)
        return QStringLiteral("cron list");
    if (toolName == ToolNames::CANCEL_CRON)
        return QStringLiteral("cancel cron ") + args.value(QStringLiteral("job_id")).toString();
    // lcc s13 Agent Teams：摘要取队友名/收件人/固定短文本（仿 s10/s12 风格，lcc 无对应钩子文案）
    if (toolName == ToolNames::SPAWN_TEAMMATE)
        return args.value(QStringLiteral("name")).toString();
    if (toolName == ToolNames::LIST_TEAMMATES)
        return QStringLiteral("teammate list");
    if (toolName == ToolNames::SEND_MESSAGE)
        return QStringLiteral("to ") + args.value(QStringLiteral("to")).toString();
    if (toolName == ToolNames::REQUEST_SHUTDOWN)
        return args.value(QStringLiteral("teammate")).toString();
    if (toolName == ToolNames::REQUEST_PLAN)
        return args.value(QStringLiteral("teammate")).toString();
    if (toolName == ToolNames::REVIEW_PLAN)
        return args.value(QStringLiteral("request_id")).toString();
    if (toolName == ToolNames::CREATE_WORKTREE)
        return args.value(QStringLiteral("name")).toString();
    if (toolName == ToolNames::CONNECT_MCP)
        return args.value(QStringLiteral("name")).toString(); // s14: 仿 load_skill 取 name（lcc 无对应，lite 自拟先例）
    if (toolName == ToolNames::WORKFLOW)
        return args.value(QStringLiteral("name")).toString(); // s16: 仿 connect_mcp 取工作流名作摘要（lcc s16 42a555d 工具名即参数）
    // the URL is what identifies a fetch, the way a path identifies a file read.
    if (toolName == ToolNames::WEB_FETCH)
        return args.value(QStringLiteral("url")).toString();
    // the query is what identifies a search, the way a URL identifies a fetch.
    if (toolName == ToolNames::WEB_SEARCH)
        return args.value(QStringLiteral("query")).toString();
    return QString();
}

// tool_call 的读取口径（arguments 为流式拼装出的 JSON 字符串）。主循环、钩子链、子代理与
// 历史回放共用本组函数，避免各处手写 function.name / function.arguments 取值与 JSON 解析。

// 工具名 / arguments 原文
inline QString callToolName(const QJsonObject &toolCall)
{
    return toolCall.value(QStringLiteral("function")).toObject()
               .value(QStringLiteral("name")).toString();
}

inline QString callToolArgsText(const QJsonObject &toolCall)
{
    return toolCall.value(QStringLiteral("function")).toObject()
               .value(QStringLiteral("arguments")).toString();
}

// 一次工具调用的解析结果：name 与 args 是权威读法；errorText 非空即 arguments JSON 非法
// （此时 args 为空对象），其内容就是应当回填给模型的错误文案——主循环与子代理同源。
struct ToolCallView
{
    QString name;
    QString argsText;
    QJsonObject args;
    QString errorText;
    bool ok() const { return errorText.isEmpty(); }
};

// 严格解析：空/纯空白 arguments 视作空对象（无参工具的合法路径，COMPACT/list_tasks 不受影响）；
// 非法 JSON 不再静默变空对象（此前空跑会带着缺字段的 args 误入 handler），改为在 errorText 里
// 给出回填文案并携带原始参数前 100 字符，便于模型自纠。
inline ToolCallView parseToolCall(const QJsonObject &toolCall)
{
    ToolCallView view;
    view.name = callToolName(toolCall);
    view.argsText = callToolArgsText(toolCall);
    if (view.argsText.trimmed().isEmpty())
        return view;

    QJsonParseError parseErr{};
    const QJsonDocument argsDoc = QJsonDocument::fromJson(view.argsText.toUtf8(), &parseErr);
    if (argsDoc.isObject())
    {
        view.args = argsDoc.object();
        return view;
    }
    view.errorText = QStringLiteral("Error: invalid tool arguments JSON (%1): %2")
                         .arg(parseErr.errorString(), view.argsText.left(100));
    return view;
}

// 宽容解析：非法/空一律得空对象，供钩子链与历史回放这类只读预览路径使用
inline QJsonObject parseToolArgsText(const QString &argsText)
{
    if (argsText.trimmed().isEmpty())
        return QJsonObject();
    return QJsonDocument::fromJson(argsText.toUtf8()).object();
}

// 钩子链便捷读法：等价 parseToolCall(toolCall).args
inline QJsonObject callToolArgs(const QJsonObject &toolCall)
{
    return parseToolCall(toolCall).args;
}

} // namespace ToolCallRules
