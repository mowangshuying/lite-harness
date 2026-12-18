#include "AgentLoop.h"

#include "AgentLoopInternal.h"
#include "AppSettings.h"
#include "ToolNames.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QVariant>

// ============================================================================
// AgentLoopMcp.cpp - 宿主接线：connect_mcp 与 mcp__* 工具调用（s18.9 stdio 批）。
//
// 为什么这两个都走 executeTool 的异步特判、不进 handler 表：MCP stdio 是请求-响应两拍
// （initialize → tools/list、tools/call → 回包）。handler 表是同步的、且与子代理文件工具基座
// 共用，同步条目进去要么阻塞 GUI 线程、要么恒返回空——仓规禁线程与嵌套事件循环。形态同
// bash / task / workflow / web_fetch 四个先例：答案无法在 executeTool 调用帧内产出。
//
// 收口点：onToolFinished，每个 tool_use 恰好一次。悬挂的 connect/call 会让 tool_use 没有配对
// tool_result，下一请求 400——所以启动失败/超时/进程退出/正常完成四条终局都必须回调。
//
// 析构窗口红线：cancelActiveMcp 丢弃回调、不触发，把待决 tool_use 直写历史配对
// （同 cancelActiveWebFetch / cancelActiveWorkflow 一族）。
// ============================================================================

void AgentLoop::startMcpConnect(const QJsonObject &toolCall, const QJsonObject &args)
{
    const QString summary = AgentLoopDetail::toolSummary(ToolNames::CONNECT_MCP, args);
    const QString name = args.value(QStringLiteral("name")).toString();
    if (name.trimmed().isEmpty())
    {
        // 参数缺失在宿主侧折叠（引擎的同步 runConnectMcp 有同款判据，异步路径必须自带——
        // 空名起不了进程，交给引擎会得到「未知名」，把配置问题洗成命名问题）
        onToolFinished(toolCall, ToolNames::CONNECT_MCP, summary,
                       QStringLiteral("Error: connect_mcp requires a non-empty 'name'"));
        return;
    }

    m_pendingMcpCalls.append(toolCall);
    m_mcp.connectAsync(name, [this, toolCall, summary](const QString &text) {
        // 先摘待决再收口：同一批里稍后的 stop 不得把它配两次
        m_pendingMcpCalls.removeAll(toolCall);
        onToolFinished(toolCall, ToolNames::CONNECT_MCP, summary, text);
    });
}

void AgentLoop::startMcpCall(const QJsonObject &toolCall, const QJsonObject &args)
{
    const QString toolName = AgentLoopDetail::callToolName(toolCall);
    const QString summary = AgentLoopDetail::toolSummary(toolName, args);

    m_pendingMcpCalls.append(toolCall);
    m_mcp.callToolAsync(toolName, args, [this, toolCall, toolName, summary](const QString &text) {
        m_pendingMcpCalls.removeAll(toolCall);
        onToolFinished(toolCall, toolName, summary, text);
    });
}

void AgentLoop::cancelActiveMcp()
{
    if (m_pendingMcpCalls.isEmpty() && !m_mcp.hasPendingRequests())
        return;

    // 先丢回调：cancelAll 断信号 + kill，处理链不得再跑（析构窗口零 emit）
    m_mcp.cancelAll();

    // 每个待决 tool_use 配 "(stopped)" 直写历史，不 emit（同 cancelSubAgent 纪律）
    for (const QJsonObject &call : m_pendingMcpCalls)
    {
        QJsonObject result = AgentLoopDetail::makeToolResult(
            call.value(QStringLiteral("id")).toString(), QStringLiteral("(stopped)"));
        m_messages.append(result);
    }
    m_pendingMcpCalls.clear();
}

void AgentLoop::loadMcpServers()
{
    // config.json 键 `app/mcpServers`：[{name, command, args}]。装配期只灌定义、不起进程
    // （同 WorkflowManager「构造不 mkdir」的取舍：装配期不产生副作用）。
    // 空 name/command 在装载点拒收——setServerDefinitions 的拒收判据是「无 command」，
    // 空名走的是另一条文案，在这里先挡掉免得一次配置错误产生两条互相矛盾的日志。
    const QVariant stored = AppSettings::value(QStringLiteral("mcpServers"));
    const QVariantList list = stored.toList();
    QList<McpServerDef> defs;
    for (const QVariant &v : list)
    {
        const QVariantMap m = v.toMap();
        McpServerDef def;
        def.name = m.value(QStringLiteral("name")).toString().trimmed();
        def.command = m.value(QStringLiteral("command")).toString().trimmed();
        const QVariantList args = m.value(QStringLiteral("args")).toList();
        for (const QVariant &a : args)
            def.arguments.append(a.toString());
        def.stdio = true;
        if (def.name.isEmpty() || def.command.isEmpty())
            continue;
        defs.append(def);
    }
    m_mcp.setServerDefinitions(defs);
}
