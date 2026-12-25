#ifndef WEBSEARCHER_H
#define WEBSEARCHER_H

#include <QObject>
#include <QByteArray>
#include <QElapsedTimer>
#include <QString>
#include <QUrl>
#include <QVector>

#include <functional>

#include "WebSearchRules.h"

QT_BEGIN_NAMESPACE
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
QT_END_NAMESPACE

// web_search engine: one request per RequestSpec, one terminal callback. (network batch)
//
// Deliberately thin, and deliberately not a place for judgment - same split as WebFetcher:
// provider selection, the fail-closed config gate, request assembly, response parsing and
// every failure wording live in WebSearchRules.h (header-only, pinned by
// tst_websearchrules). This class links Qt6::Network and therefore cannot enter the
// QtCore-only test target; putting judgment here would enlarge the untested area instead
// of shrinking it.
//
// The spec list is the fallback chain: primary first, optional fallback second. Normally
// both entries are never used - the first success ends the Request. Only a primary answer
// of 429/5xx (WebSearchRules::shouldFallback) moves to the next entry, and only once
// (m_switched): a fallback that is itself rate limited reports its own failure rather than
// starting over at the primary, so a chain can never loop. The budget is ONE budget for
// the whole search: the fallback attempt runs on whatever the primary left of
// kWebTimeoutMs (restartTimerWithRemainingBudget, same rule as WebFetcher's redirect hops).
// Which backend produced the delivered line is the model's to know too: the receipt's
// Provider row and the failure wording both read the spec that actually answered.
//
// Hard constraints honoured here, because they are repo-wide red lines:
//   - zero threads: everything is QNetworkReply signals + one QTimer on the GUI thread.
//   - zero nested event loops: the caller hands specs in and gets the result delivered
//     later through AgentLoop's tool-result backfill, never by blocking here.
//   - no redirects, ever: an API endpoint answering 30x is folded by the non-2xx branch of
//     WebSearchRules::terminalFailure. Unlike web_fetch there is no redirect chain to
//     re-validate, because a search API has no business redirecting.
//
// Lifetime: `parent` is the anchor. When it dies, so does the request and its reply; the
// callback then never fires. Callers must pass something that outlives the request
// (AgentLoop passes itself and clears its slot on cancel/finish).
namespace WebSearch {

// On success: `ok` true with the raw body plus status/content-type for the pure-side
// gates. On failure: `ok` false and `errorText` is a WebSearchRules error line that
// starts with "Error: " (the single prefix AgentLoop::isToolFailure understands). Nothing
// here throws, and nothing here pops a dialog.
struct Result
{
    bool ok = false;
    int status = 0;
    QString contentType;
    QString errorText;
    QByteArray body;
    // 实际应答方：主机 429/5xx 切备机后它 ≠ 主机 provider。消费侧必须按**它**解析信封与写回执，
    // 否则备机的成功回答被按主机形状解析成「形状变了」错误（成功伪装失败）。
    WebSearchRules::Provider provider = WebSearchRules::Provider::Unknown;
};

class Request : public QObject
{
    Q_OBJECT

public:
    // `specs` is the already-assembled transport plan (see WebSearchRules::buildRequest):
    // one entry for the primary, optionally a second for the fallback. Never empty - the
    // wiring site guarantees it and the class does not defend against an empty vector.
    // Returns the live object so the caller can cancel(); it deletes itself once delivered.
    static Request *send(const QVector<WebSearchRules::RequestSpec> &specs, QObject *parent,
                         std::function<void(const Result &)> done);

    // Abandon silently: the terminal callback will not fire.
    void cancel();

private:
    explicit Request(QObject *parent);

    // One-time setup for the whole search: manager, timer, clock, then the first attempt.
    void start(const QVector<WebSearchRules::RequestSpec> &specs);

    // One attempt against m_specs.at(m_index): resets the per-attempt state, assembles the
    // QNetworkRequest, opens the reply.
    void sendAttempt();

    // Carries the total timeout budget across attempts. finishReply stops the timer before
    // any re-send, so without this the fallback attempt would run with no deadline at all.
    // Returns false when the budget is already spent, in which case the caller must deliver
    // the primary's own failure instead of sending.
    bool restartTimerWithRemainingBudget();

    // Accumulates bytes as they arrive and trips the cap mid-download. Waiting for
    // finished() to look at the size would mean the oversized body is already in memory.
    void onReadyRead();

    void finishReply();

    // Single terminal exit: latches, tears the reply down, hands the result over,
    // self-destructs.
    void deliver(const Result &result);

    QNetworkAccessManager *m_manager = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;   // monotonic start of the whole search, for the cross-attempt budget
    QByteArray m_body;

    QVector<WebSearchRules::RequestSpec> m_specs;
    int m_index = 0;         // which spec the live reply belongs to
    bool m_switched = false; // the fallback has been sent to (at most once per Request)
    int m_primaryStatus = 0; // what the primary answered when it was skipped

    // Which backend the live attempt goes to, carried on the spec. Only used to pick the
    // failure wording (the local daemon gets "start it with `open-websearch serve`").
    WebSearchRules::Provider m_provider = WebSearchRules::Provider::Unknown;

    bool m_overflow = false;  // byte cap tripped mid-download
    bool m_timedOut = false;
    bool m_delivered = false; // first-wins latch, shared by every terminal path

    std::function<void(const Result &)> m_callback;
};

} // namespace WebSearch

#endif // WEBSEARCHER_H
