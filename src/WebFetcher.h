#ifndef WEBFETCHER_H
#define WEBFETCHER_H

#include <QObject>
#include <QByteArray>
#include <QElapsedTimer>
#include <QString>
#include <QUrl>

#include <functional>

#include "WebRules.h" // OutputFormat (the receipt's format line is decided here, not by the engine)

QT_BEGIN_NAMESPACE
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
QT_END_NAMESPACE

// web_fetch engine: one GET, one terminal callback. (network batch)
//
// Deliberately thin, and deliberately not a place for judgment. Every decision - is this
// URL ours to fetch, is this host a private one, how many bytes may arrive, what does
// this content type become, how does HTML turn into text - lives in WebRules.h, which is
// header-only and pinned by tests/tst_webrules.cpp. This class links Qt6::Network and
// therefore cannot enter the QtCore-only test target; putting judgement here would enlarge
// the untested area instead of shrinking it. Same split as ModelListFetcher (its head
// comment states the reason for the shape this class copies).
//
// Hard constraints honoured here, because they are repo-wide red lines:
//   - zero threads: everything is QNetworkReply signals + one QTimer on the GUI thread.
//   - zero nested event loops: the caller hands work in and gets the result delivered
//     later through AgentLoop's tool-result backfill, never by blocking here.
//   - redirects are followed MANUALLY. Qt's default policy would hop for us, and a hop is
//     a second URL choice made by someone else: a public host answering "302 -> http://127.0.0.1:8080/admin"
//     walks straight through a guard that only looked at the first URL. Each hop therefore
//     re-runs the whole URL + host + redirect-budget check before the next request goes out.
//
// Lifetime: `parent` is the anchor. When it dies, so does the request and its reply; the
// callback then never fires. Callers must pass something that outlives the fetch (AgentLoop
// passes itself and clears its slot on cancel/finish).
namespace WebFetch {

// Exactly one of the two, always a string the model can read as-is: on success the formatted
// receipt (header lines + extracted text), on failure a WebRules error line that starts with
// "Error: " (the single prefix AgentLoop::isToolFailure understands). Nothing here throws,
// and nothing here pops a dialog. Namespace scope rather than nested in Request so the host
// TU can name it without reaching into the class.
struct Result
{
    bool ok = false;
    QString text;
};

class Request : public QObject
{
    Q_OBJECT

public:
    // `maxChars` is the already-clamped extraction budget (see WebRules::maxCharsFromArg);
    // `format` is the already-resolved output shape (see WebRules::formatFromArg).
    // Returns the live object so the caller can cancel(); it deletes itself once delivered.
    static Request *fetch(const QString &url, int maxChars, WebRules::OutputFormat format,
                          QObject *parent, std::function<void(const Result &)> done);

    // Abandon silently: the terminal callback will not fire.
    void cancel();

private:
    explicit Request(QObject *parent);

    void start(const QString &url, int maxChars, WebRules::OutputFormat format);
    void sendHop(const QUrl &target);

    // Accumulates bytes as they arrive and trips the cap mid-download. Waiting for finished()
    // to look at the size would mean the oversized body is already in memory.
    void onReadyRead();

    void followRedirect(const QUrl &from, const QUrl &location);
    void finishReply();

    // Re-issue the same URL under the bare product UA. Not a redirect: it must not spend the
    // redirect budget, and it happens exactly once (WebRules::plainUserAgent).
    void retryWithPlainUserAgent(const QUrl &target);

    // Carries the total timeout budget across hops. finishReply stops the timer before any
    // re-send, so without this a redirect (or a UA retry) leaves the rest of the chain with no
    // deadline at all - the opposite of the "total budget, not idle" rule start() sets up.
    // Returns false when the budget is already spent, in which case the caller must fold to
    // the timeout line instead of sending.
    bool restartTimerWithRemainingBudget();

    // Single terminal exit: latches, tears the reply down, hands the result over, self-destructs.
    void deliver(bool ok, const QString &text);

    QNetworkAccessManager *m_manager = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;   // monotonic start of the whole fetch, for the cross-hop budget
    QByteArray m_body;

    QUrl m_origin;            // the URL the caller asked for (quoted in every error line)
    QString m_originText;
    int m_maxChars = 0;
    WebRules::OutputFormat m_format = WebRules::OutputFormat::Markdown;
    int m_hops = 0;           // redirects already followed
    bool m_overflow = false;  // byte cap tripped mid-download
    bool m_timedOut = false;
    bool m_lengthChecked = false;   // Content-Length pre-check runs once per hop
    bool m_plainUserAgent = false;  // already retried once under the bare product UA
    qint64 m_declaredBytes = 0;     // what the server said the body would be (-1 = unknown)
    bool m_delivered = false; // first-wins latch, shared by every terminal path

    std::function<void(const Result &)> m_callback;
};

} // namespace WebFetch

#endif // WEBFETCHER_H
