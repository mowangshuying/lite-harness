#pragma once

// TeammateRuntime 判据纯头（零 IO、纯 QtCore）：自 TeammateRuntime.cpp 逐字抽出。
// TeammateRuntime.cpp include AgentTeamsManager/MessageBus/TaskStore 等编排依赖且带
// moc，进不了只链 Qt6::Core 的测试目标（agents-tests「零覆盖名单」登记项）；发往 LLM
// 的 C 类串（system prompt、任务卡三段——lcc 逐字对齐的禁翻区）、上下文锚簿记算术、
// 信箱托盘与 shutdown ack 形态抽到本头由 tst_teamrules 直测，TeammateRuntime.cpp 留
// 薄壳转发。
//
// 先例：ContextTrim.h（成组裁剪内核，同为 TeammateRuntime 抽头批产物，tst_contexttrim 直测）。
// 禁翻区口径：本头所有串均为发往 LLM 的 C 类串或协议契约字面量，QStringLiteral 原样
// 不 tr()；lcc 逐字对齐的段落（含空行形态）勿「规整」。

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include "AgentConstants.h" // AgentConst::estimateTokens（锚外推的单源估算）

namespace TeammateRules {

// system prompt（lcc :811-821 逐字 + 修④ prompt 硬约束段；禁翻区，勿 tr 勿规整）
inline QString systemPrompt(const QString &name, const QString &role)
{
    return QStringLiteral(
               "You are '%1', a %2. Use tools to complete the assigned Task, then "
               "call complete_task and report a concise result. If the first user "
               "message contains [Assigned task], that Task is already claimed; do "
               "not call claim_task for it again. When asked for a plan, call "
               "submit_plan and wait for approval before bash or file changes. "
               "File and shell tools use the Task's working directory; that "
               "directory is not a sandbox. The runtime delivers your final text "
"to Lead. Use send_message only for intermediate coordination, and "
                "address the coordinator as 'lead'.")
        // 修④ prompt 硬约束（有意偏离 lcc，防队友无限工具循环）：完成判定与收尾契约。
        // 要点：只有任务 description 里的交付物真实产出后才算完成；结束报告必须是无
        // 工具调用的纯文本总结回合；不得提前 complete_task，也不得在交付后再灌水工具。
        .arg(name, role)
        + QStringLiteral(
            " Treat the task as finished only when every deliverable named in the "
            "task description actually exists and no further tool call would change "
            "your report. When done, call complete_task, then end your turn with a "
            "plain-text summary that contains NO tool calls — that final text-only "
            "message is delivered to Lead as your result. Do not call complete_task "
            "before the deliverables exist, and do not keep issuing tool calls after "
            "they do: if the next round would only restate facts already written, "
            "stop and finish instead of looping. While your plan is pending approval, "
            "do not run file/shell tools or call complete_task.");
}

// 任务卡段（lcc :829-832 逐字，含前导空行；空 description 无分支照拼空行）。
// Gate② FIND-H 修复通道：description 行恢复的判据本体。
inline QString assignedTaskSection(const QString &id, const QString &subject,
                                   const QString &description, const QString &cwd)
{
    return QStringLiteral("\n\n[Assigned task %1] %2\n%3\nWork directory: %4")
        .arg(id, subject, description, cwd);
}

// 自拉活段（lcc :1015-1021 逐字；appendUser 独立成条故无前导空行）
inline QString autoClaimSection(const QString &id, const QString &subject,
                                const QString &description, const QString &cwd)
{
    return QStringLiteral("[Auto-claimed task %1] %2\n%3\nWork directory: %4")
        .arg(id, subject, description, cwd);
}

// [Plan required] 段（lcc :836-837 逐字，含前导空行）
inline QString planRequiredSection()
{
    return QStringLiteral(
        "\n\n[Plan required] Submit a plan and wait for Lead approval before "
        "changing files or using bash.");
}

// 锚外推（lcc 无锚：队友回合增量仅来自 m_messages 尾部追加，锚外推 = 锚 prompt_tokens
// + 锚后每条消息估算，与主循环 estimatedContextTokens 同口径）。锚有效（prompt>0 &&
// 未改写 && 0<=count<=size）返回外推值；锚无效返回 -1（调用方回落全量估算——全量估算
// 依赖 CompactManager（链 Network 进不了测试目标），故不进本头，薄壳侧按 -1 分支处理）。
inline qint64 anchorExtrapolatedTokens(const QVector<QJsonObject> &messages,
                                       qint64 anchorPromptTokens, int anchorMessageCount,
                                       bool rewrittenSinceAnchor)
{
    if (anchorPromptTokens <= 0 || rewrittenSinceAnchor || anchorMessageCount < 0
        || anchorMessageCount > messages.size()) {
        return -1;
    }
    qint64 total = anchorPromptTokens;
    for (int i = anchorMessageCount; i < messages.size(); ++i) {
        total += AgentConst::estimateTokens(
            QString::fromUtf8(QJsonDocument(messages.at(i)).toJson(QJsonDocument::Compact)));
    }
    return qMax<qint64>(0, total);
}

// 锚采纳守卫（adoptUsageAnchor 顶部）：prompt_tokens<=0 / countAtSend<0 / 越界 → 拒锚。
// countAtSend 必须与请求体一致（发送时 messages.size()，不含 system——宿主侧单独下发）。
inline bool anchorAdoptable(double promptTokens, int countAtSend, int messageCount)
{
    return !(promptTokens <= 0 || countAtSend < 0 || countAtSend > messageCount);
}

// shutdown ack JSON 形态（lcc :915-917 逐字：request_id + approve=true）
inline QJsonObject shutdownAck(const QString &requestId)
{
    QJsonObject ack;
    ack.insert(QStringLiteral("request_id"), requestId);
    ack.insert(QStringLiteral("approve"), true);
    return ack;
}

// shutdown 回执文本（lcc :916 逐字）
inline QString shutdownAcknowledgedText()
{
    return QStringLiteral("Shutdown acknowledged.");
}

// 信箱类型归一（lcc handle_inbox :905：空 type 视作 "message"）
inline QString inboxTypeName(const QString &type)
{
    return type.isEmpty() ? QStringLiteral("message") : type;
}

// 托盘条目三文案（lcc handle_inbox 逐字）
inline QString trayFromMessage(const QString &from, const QString &content)
{
    return QStringLiteral("[Message from %1] %2").arg(from, content);
}

inline QString trayPlanRequired(const QString &content)
{
    return QStringLiteral("[Plan required] %1").arg(content);
}

// ── OpenAI 消息形态三件（与 SubAgent/AgentLoop 全仓消息形状同源；append* 三函数的
// 薄壳依据——形态即协议契约，钉死 role 字面量 / tool_calls 条件插入 / tool 三键）──
inline QJsonObject userMessage(const QString &content)
{
    QJsonObject msg;
    msg.insert(QStringLiteral("role"), QStringLiteral("user"));
    msg.insert(QStringLiteral("content"), content);
    return msg;
}

// 有意偏离（信封形态，登记）：lcc Anthropic content-block 列表 → lite OpenAI 形
// {role, content[, tool_calls]}。
inline QJsonObject assistantMessage(const QString &text, const QJsonArray &toolCalls)
{
    QJsonObject msg;
    msg.insert(QStringLiteral("role"), QStringLiteral("assistant"));
    msg.insert(QStringLiteral("content"), text);
    if (!toolCalls.isEmpty()) {
        msg.insert(QStringLiteral("tool_calls"), toolCalls);
    }
    return msg;
}

// tool 产物形态（lcc :971-974 的 tool_result 块是同一事实的另一种信封）
inline QJsonObject toolResultMessage(const QString &callId, const QString &output)
{
    QJsonObject msg;
    msg.insert(QStringLiteral("role"), QStringLiteral("tool"));
    msg.insert(QStringLiteral("tool_call_id"), callId);
    msg.insert(QStringLiteral("content"), output);
    return msg;
}

} // namespace TeammateRules
