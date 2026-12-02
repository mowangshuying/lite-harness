#include "AgentLoop.h"

#include "AgentLoopInternal.h"
#include "ToolNames.h"
#include "WebFetcher.h"
#include "WebRules.h"

#include <QJsonObject>
#include <QPointer>

// ============================================================================
// AgentLoopWeb.cpp - host wiring for the web_fetch tool (network batch).
//
// Why this file exists at all: web_fetch is the fourth tool whose answer cannot
// be produced inside executeTool's call frame (after bash / task / workflow).
// Two hard repo rules force the shape - no threads, and no nested event loops -
// so "GET and wait" is not available, and the only honest option is to hand the
// result back later through onToolFinished, the same collection point the
// workflow engine already uses.
//
// Deliberately NOT registered in mainToolHandlers(): that table is synchronous
// and is shared with the SubAgent file-tool base, so a handler entry there would
// either block the GUI thread or silently return nothing. Like connect_mcp and
// workflow, web_fetch is Lead-only and reaches the engine through the special
// case in executeTool.
//
// Lifetime: WebFetch::Request is a child of this AgentLoop, so destroying the
// loop destroys the request and its callback can never fire against a dead page.
// The single-flight slot plus Request's own delivery latch is what keeps a
// cancelled fetch from writing a second result for the same tool_use id:
// cancel() drops the stored callback before aborting the reply, so the teardown
// that follows has nothing to call.
//
// Failure never throws and never opens a dialog: the text is either a receipt or
// an "Error: ..." line built by WebRules, the one prefix AgentLoop::isToolFailure
// keys off, so the model always receives something it can act on.
// ============================================================================

void AgentLoop::startWebFetch(const QJsonObject &toolCall, const QJsonObject &args)
{
    const QString summary = AgentLoopDetail::toolSummary(ToolNames::WEB_FETCH, args);

    // A second web_fetch while one is in flight would race for the slot and
    // leave the first tool_use without a paired result. Refold as a tool error
    // so the model can retry - same treatment startWorkflowRun gives.
    if (m_activeWeb)
    {
        onToolFinished(toolCall, ToolNames::WEB_FETCH, summary,
                       QStringLiteral("Error: another web_fetch is already running"));
        return;
    }

    const QString url = args.value(QStringLiteral("url")).toString();
    const int maxChars = WebRules::maxCharsFromArg(args.value(QStringLiteral("max_chars")));

    // Recorded before the request starts, so a stop during name resolution or
    // the redirect chain still finds a tool_use id to pair with "(stopped)".
    m_pendingWebCall = toolCall;

    WebFetch::Request *request = WebFetch::Request::fetch(
        url, maxChars, this,
        [this, toolCall, summary](const WebFetch::Result &result)
        {
            // Clear the slot before collecting: onToolFinished may end this turn
            // and a follow-up tool call in the same batch must see a free slot.
            m_activeWeb.clear();
            m_pendingWebCall = QJsonObject();
            // 交付侧卸载（判据单源 WebOffload::shouldOffload）：正文超阈值时落盘换预览。
            // 管线自带的 0.6×T' 档对网页正文恒不触发（差一到两个数量级），receipt 于是
            // 自交付起滞留 history.json、此后每轮重发——一次抓取按轮数倍乘。
            // 失败串在这里天然直通：shouldOffload 先挡 isToolFailureText，`Error:` 前缀
            // 绝不能被 <persisted-output> 裹掉（那会把一次失败的抓取洗成成功）。
            const QString delivered = m_compact.offloadWebFetch(
                toolCall.value(QStringLiteral("id")).toString(), result.text);
            onToolFinished(toolCall, ToolNames::WEB_FETCH, summary, delivered);
        });

    m_activeWeb = request;
}

// Settle an in-flight fetch on stop() and on destruction (same zero-emit
// discipline as cancelActiveWorkflow / cancelSubAgent: no user visible signal
// may fire from the destructor window, so the pairing goes straight to history).
void AgentLoop::cancelActiveWebFetch()
{
    if (!m_activeWeb)
        return;

    // Slot first: cancel() tears the reply down, which can still run the finish
    // handler, and the request must no longer be reachable as "the active one".
    WebFetch::Request *request = m_activeWeb;
    m_activeWeb.clear();

    if (!m_pendingWebCall.isEmpty())
    {
        QJsonObject result = AgentLoopDetail::makeToolResult(
            m_pendingWebCall.value(QStringLiteral("id")).toString(),
            QStringLiteral("(stopped)"));
        m_messages.append(result);
        m_pendingWebCall = QJsonObject();
    }

    request->cancel();
}
