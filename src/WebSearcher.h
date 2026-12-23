#ifndef WEBSEARCHER_H
#define WEBSEARCHER_H

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QUrl>

#include <functional>

#include "WebSearchRules.h"

QT_BEGIN_NAMESPACE
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
QT_END_NAMESPACE

// web_search engine: one request (GET or POST), one terminal callback. (network batch)
//
// Deliberately thin, and deliberately not a place for judgment - same split as WebFetcher:
// provider selection, the fail-closed config gate, request assembly, response parsing and
// every failure wording live in WebSearchRules.h (header-only, pinned by
// tst_websearchrules). This class links Qt6::Network and therefore cannot enter the
// QtCore-only test target; putting judgment here would enlarge the untested area instead
// of shrinking it.
//
// Hard constraints honoured here, because they are repo-wide red lines:
//   - zero threads: everything is QNetworkReply signals + one QTimer on the GUI thread.
//   - zero nested event loops: the caller hands a RequestSpec in and gets the result
//     delivered later through AgentLoop's tool-result backfill, never by blocking here.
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
};

class Request : public QObject
{
    Q_OBJECT

public:
    // `spec` is the already-assembled transport plan (see WebSearchRules::buildRequest).
    // Returns the live object so the caller can cancel(); it deletes itself once delivered.
    static Request *send(const WebSearchRules::RequestSpec &spec, QObject *parent,
                         std::function<void(const Result &)> done);

    // Abandon silently: the terminal callback will not fire.
    void cancel();

private:
    explicit Request(QObject *parent);

    void start(const WebSearchRules::RequestSpec &spec);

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
    QByteArray m_body;

    // Which backend this request goes to, carried in on the spec. Only used to pick the
    // failure wording (the local daemon gets "start it with `open-websearch serve`").
    WebSearchRules::Provider m_provider = WebSearchRules::Provider::Unknown;

    bool m_overflow = false;  // byte cap tripped mid-download
    bool m_timedOut = false;
    bool m_delivered = false; // first-wins latch, shared by every terminal path

    std::function<void(const Result &)> m_callback;
};

} // namespace WebSearch

#endif // WEBSEARCHER_H
