#include "AgentLoop.h"

#include "AgentLoopInternal.h"
#include "ToolNames.h"
#include "WebFetcher.h"
#include "WebRules.h"
#include "WebSearchRules.h"

#include <QJsonObject>
#include <QPointer>

// ============================================================================
// AgentLoopWeb.cpp - host wiring for the web_fetch / web_search tools (network batch).
//
// Why this file exists at all: web_fetch is the fourth tool whose answer cannot
// be produced inside executeTool's call frame (after bash / task / workflow), and
// web_search is the fifth, wired identically. Two hard repo rules force the shape - no
// threads, and no nested event loops - so "GET and wait" is not available, and the only
// honest option is to hand the result back later through onToolFinished, the same
// collection point the workflow engine already uses.
//
// Deliberately NOT registered in mainToolHandlers(): that table is synchronous
// and is shared with the SubAgent file-tool base, so a handler entry there would
// either block the GUI thread or silently return nothing. Like connect_mcp and
// workflow, both web tools are Lead-only and reach their engines through the special
// cases in executeTool.
//
// Lifetime: WebFetch::Request / WebSearch::Request are children of this AgentLoop, so
// destroying the loop destroys the request and its callback can never fire against a
// dead page. The single-flight slots plus each Request's own delivery latch are what
// keep a cancelled call from writing a second result for the same tool_use id: cancel()
// drops the stored callback before aborting the reply, so the teardown that follows has
// nothing to call. The two tools hold SEPARATE slots on purpose - a search and a fetch
// in the same batch may run concurrently without racing, while a second call of the same
// tool folds into an "Error: another ... is already running" line.
//
// Failure never throws and never opens a dialog: the text is either a receipt or
// an "Error: ..." line built by WebRules / WebSearchRules, the one prefix
// AgentLoop::isToolFailure keys off, so the model always receives something it can act on.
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
    const WebRules::OutputFormat format =
        WebRules::formatFromArg(args.value(QStringLiteral("format")));

    // Recorded before the request starts, so a stop during name resolution or
    // the redirect chain still finds a tool_use id to pair with "(stopped)".
    m_pendingWebCall = toolCall;

    WebFetch::Request *request = WebFetch::Request::fetch(
        url, maxChars, format, this,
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

// ---- web_search: provider-backed search, same wiring family as web_fetch above ----
//
// Config gate before anything else, and fail-closed on a half-configured search: the three
// keys are read once here and the model gets "Error: web_search is not configured: ..." plus
// what to set, the same philosophy as the McpManager default policy. An empty provider is the
// one deliberate pass-through - it resolves to the default open-websearch backend (local
// daemon, no credential), so a fresh install searches instead of guaranteed-erroring.
// resolveProvider (not providerForName) is what carries that default; calling the pure name
// lookup here would put Unknown back on the wire and re-break the default path.
// The endpoint is user configuration, not model input, so the WebRules literal-IP SSRF guard
// deliberately does not apply (the default daemon is 127.0.0.1, and a self-hosted SearXNG on
// the LAN is half the reason that backend exists; registered in WebSearchRules.h).
void AgentLoop::startWebSearch(const QJsonObject &toolCall, const QJsonObject &args)
{
    const QString summary = AgentLoopDetail::toolSummary(ToolNames::WEB_SEARCH, args);

    // Single-flight guard, same race as web_fetch: a second web_search while one is in
    // flight would race for the slot and leave the first tool_use without a paired result.
    if (m_activeWebSearch)
    {
        onToolFinished(toolCall, ToolNames::WEB_SEARCH, summary,
                       QStringLiteral("Error: another web_search is already running"));
        return;
    }

    const QString providerStored = AgentConst::webSearchProviderValue();
    const WebSearchRules::Provider provider = WebSearchRules::resolveProvider(providerStored);
    const QString clause = WebSearchRules::configurationProblem(
        providerStored, AgentConst::webSearchEndpointValue(), AgentConst::webSearchApiKeyValue());
    if (!clause.isEmpty())
    {
        onToolFinished(toolCall, ToolNames::WEB_SEARCH, summary,
                       WebSearchRules::notConfiguredText(clause));
        return;
    }

    const QString query = args.value(QStringLiteral("query")).toString().trimmed();
    if (query.isEmpty())
    {
        onToolFinished(toolCall, ToolNames::WEB_SEARCH, summary,
                       WebSearchRules::queryProblemText());
        return;
    }

    const int maxResults =
        WebSearchRules::maxResultsFromArg(args.value(QStringLiteral("max_results")));

    // Recorded before the request starts, so a stop during name resolution or the
    // transfer still finds a tool_use id to pair with "(stopped)".
    m_pendingWebSearchCall = toolCall;

    const WebSearchRules::RequestSpec primarySpec = WebSearchRules::buildRequest(
        provider, AgentConst::webSearchEndpointValue(), AgentConst::webSearchApiKeyValue(),
        query, maxResults);

    // Primary + optional fallback, in order. The fallback's own gate runs BEFORE anything
    // leaves: a half-configured fallback (brave without key, searxng without endpoint, a
    // typo) is refused exactly like a half-configured primary rather than silently dropped
    // - a backup that quietly does not exist is discovered at the moment it was needed. An
    // empty fallback key means "no fallback" and, unlike the primary, does NOT resolve to
    // the default daemon (configurationProblem's empty-means-default applies only to the
    // primary, hence the isEmpty guard here rather than inside it).
    QVector<WebSearchRules::RequestSpec> specs;
    specs.append(primarySpec);

    const QString fallbackStored = AgentConst::webSearchFallbackProviderValue();
    if (!fallbackStored.isEmpty()) {
        const QString fallbackClause = WebSearchRules::configurationProblem(
            fallbackStored, AgentConst::webSearchFallbackEndpointValue(),
            AgentConst::webSearchFallbackApiKeyValue(), true);
        if (!fallbackClause.isEmpty()) {
            onToolFinished(toolCall, ToolNames::WEB_SEARCH, summary,
                           WebSearchRules::fallbackNotConfiguredText(fallbackClause));
            return;
        }
        const WebSearchRules::Provider fallback = WebSearchRules::resolveProvider(fallbackStored);
        if (WebSearchRules::fallbackUsable(provider, fallback)) {
            specs.append(WebSearchRules::buildRequest(
                fallback, AgentConst::webSearchFallbackEndpointValue(),
                AgentConst::webSearchFallbackApiKeyValue(), query, maxResults));
        }
    }

    WebSearch::Request *request = WebSearch::Request::send(
        specs, this,
        [this, toolCall, summary, provider, query, maxResults](const WebSearch::Result &result)
        {
            // Clear the slot before collecting: onToolFinished may end this turn
            // and a follow-up tool call in the same batch must see a free slot.
            m_activeWebSearch.clear();
            m_pendingWebSearchCall = QJsonObject();

            QString delivered;
            if (!result.ok)
            {
                delivered = result.errorText;
            }
            else
            {
                // 判据全走纯头：内容类型闸 → 形状卫兵解析 → 回执装配（同 WebRules
                // 在 web_fetch 交付侧的地位）。交付侧复用 offloadWebFetch 卸载档——
                // 满额 web_search 回执与满额网页正文同属「单条结果相对对话太大」，
                // 没有理由两套口径；失败串在 shouldOffload 先挡，Error: 前缀绝不会被
                // <persisted-output> 裹掉。
                const QString gate =
                    WebSearchRules::responseProblem(result.contentType, result.body);
                QString parseClause;
                QVector<WebSearchRules::SearchResult> results;
                // 解析与回执都按**实际应答方**（备机 429/5xx 切换后 provider ≠ 主机）；
                // Unknown 回落主机（未切换的失败/旧路径）。
                const WebSearchRules::Provider answered =
                    result.provider == WebSearchRules::Provider::Unknown ? provider
                                                                        : result.provider;
                if (!gate.isEmpty())
                    delivered = WebSearchRules::badResponseText(gate);
                else if (!WebSearchRules::parseResponse(answered, result.body, &results,
                                                        &parseClause))
                    delivered = WebSearchRules::badResponseText(parseClause);
                else
                {
                    const QString receipt = WebSearchRules::formatReceipt(
                        query, answered, results, maxResults, AgentConst::kWebMaxCharsDefault);
                    delivered = m_compact.offloadWebFetch(
                        toolCall.value(QStringLiteral("id")).toString(), receipt);
                }
            }
            onToolFinished(toolCall, ToolNames::WEB_SEARCH, summary, delivered);
        });

    m_activeWebSearch = request;
}

// Settle an in-flight search on stop() and on destruction. Verbatim mirror of
// cancelActiveWebFetch above - slot first, "(stopped)" pairing written straight into
// history, zero emit (destructor window red-line family).
void AgentLoop::cancelActiveWebSearch()
{
    if (!m_activeWebSearch)
        return;

    WebSearch::Request *request = m_activeWebSearch;
    m_activeWebSearch.clear();

    if (!m_pendingWebSearchCall.isEmpty())
    {
        QJsonObject result = AgentLoopDetail::makeToolResult(
            m_pendingWebSearchCall.value(QStringLiteral("id")).toString(),
            QStringLiteral("(stopped)"));
        m_messages.append(result);
        m_pendingWebSearchCall = QJsonObject();
    }

    request->cancel();
}
