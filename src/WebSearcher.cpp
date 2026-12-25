#include "WebSearcher.h"

#include "AgentConstants.h"
#include "UpdateRules.h"
#include "WebFetchDecide.h" // bodyOverflow 边界单源复用（按实际累积字节判，恒在上限不触发）

#include <QCoreApplication>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace WebSearch {

Request *Request::send(const QVector<WebSearchRules::RequestSpec> &specs, QObject *parent,
                       std::function<void(const Result &)> done)
{
    Request *request = new Request(parent);
    request->m_callback = std::move(done);
    request->start(specs);
    return request;
}

Request::Request(QObject *parent)
    : QObject(parent)
{
}

void Request::start(const QVector<WebSearchRules::RequestSpec> &specs)
{
    m_specs = specs;

    // One manager per request, parented to this object: a cancelled search then cannot
    // leave a live socket owned by something long-lived, reading into buffers nobody
    // waits for. Same reason WebFetcher defers.
    m_manager = new QNetworkAccessManager(this);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        m_timedOut = true;
        if (m_reply)
            m_reply->abort();   // abort lands in finishReply(), which folds it into the timeout text
    });
    // Total budget for the whole search, fallback attempt included (QTimer, restarted only
    // with the remainder - see restartTimerWithRemainingBudget). Same cap as web_fetch: an
    // idle-only timeout does not survive a server that trickles bytes forever.
    m_clock.start();
    m_timer->start(AgentConst::kWebTimeoutMs);

    sendAttempt();
}

void Request::sendAttempt()
{
    const WebSearchRules::RequestSpec &spec = m_specs.at(m_index);
    m_provider = spec.provider;

    QNetworkRequest request(spec.url);
    // Same identity string the updater and web_fetch send - one UA per product.
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      UpdateRules::userAgentFor(QCoreApplication::applicationVersion()));
    // Manual is the honest choice even with no redirect following: a 30x must arrive at
    // finishReply() as a status code so the fold names it, not silently swapped for a
    // second request Qt decided to send.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    for (const auto &header : spec.headers)
        request.setRawHeader(header.first.toUtf8(), header.second.toUtf8());

    // Per-attempt state: a fallback attempt starts with a clean buffer, and a primary whose
    // download tripped the cap must not carry that flag into the fallback's verdict.
    m_body.clear();
    m_overflow = false;
    m_timedOut = false;

    m_reply = spec.isPost ? m_manager->post(request, spec.body) : m_manager->get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, &Request::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &Request::finishReply);
}

bool Request::restartTimerWithRemainingBudget()
{
    if (!m_timer)
        return true;
    const qint64 left = AgentConst::kWebTimeoutMs - m_clock.elapsed();
    if (left <= 0)
        return false;
    m_timer->start(int(left));
    return true;
}

void Request::onReadyRead()
{
    if (!m_reply)
        return;

    m_body += m_reply->readAll();

    // Judged against bytes actually accumulated, never against Content-Length: chunked
    // responses send no length, and a server that lies about one is exactly the case the
    // cap exists for. Boundary single-sourced with web_fetch via WebFetchDecide.
    if (WebFetchDecide::bodyOverflow(m_body.size())) {
        m_overflow = true;
        m_reply->abort();
    }
}

void Request::finishReply()
{
    if (!m_reply)
        return;
    if (m_timer)
        m_timer->stop();

    QNetworkReply *reply = m_reply;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorText = reply->errorString();
    // Raw header rather than the enum: the value may be a delta or an HTTP-date, and the
    // parsing (including "a past date is not a promise") is WebSearchRules' job, not here.
    const int retryAfter = WebSearchRules::retryAfterSeconds(
        QString::fromLatin1(reply->rawHeader("Retry-After")),
        QDateTime::currentMSecsSinceEpoch());
    const bool overflow = m_overflow;
    const bool timedOut = m_timedOut;

    // Everything the terminal path needs is already copied above; nothing touches `reply`
    // after this point, so the deleteLater cannot race a late attribute read.
    reply->disconnect(this);
    reply->deleteLater();
    m_reply = nullptr;

    // m_provider comes from the spec that was sent, so the default backend's "the daemon is
    // not running" wording reaches the model instead of a generic unreachable line.
    const QString failure = WebSearchRules::terminalFailure(
        overflow, timedOut, status, errorText, error != QNetworkReply::NoError, retryAfter,
        m_provider);
    if (!failure.isEmpty()) {
        // Fallback switch: primary (by construction m_index == 0 here, since a switched
        // Request never switches again) answered 429/5xx and a second spec exists. Budget
        // first - a fallback that cannot run is not "tried", so the flags roll back and the
        // primary's own line is what the model reads.
        if (!m_switched && WebSearchRules::shouldFallback(status) && m_index + 1 < m_specs.size()) {
            m_switched = true;
            m_primaryStatus = status;
            ++m_index;
            if (restartTimerWithRemainingBudget()) {
                m_body.clear();
                sendAttempt();
                return;
            }
            m_switched = false;
            --m_index;
        }

        Result result;
        result.ok = false;
        result.status = status;
        result.provider = m_provider;
        result.errorText =
            m_switched
                ? WebSearchRules::withFallbackNote(failure, m_specs.first().provider,
                                                   m_primaryStatus, m_provider)
                : failure;
        deliver(result);
        return;
    }

    Result result;
    result.ok = true;
    result.status = status;
    result.contentType = contentType;
    result.provider = m_provider;
    result.body = m_body;
    deliver(result);
}

void Request::deliver(const Result &result)
{
    if (m_delivered)
        return;
    m_delivered = true;

    if (m_timer)
        m_timer->stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }

    // Moved out before the callback runs: whoever re-enters (a caller that immediately
    // sends the next turn) must not find a second live handler to fire.
    auto callback = std::move(m_callback);
    m_callback = nullptr;
    if (callback)
        callback(result);

    deleteLater();
}

void Request::cancel()
{
    if (m_delivered)
        return;

    // Latched before abort(): the teardown below still reaches finishReply(), and an
    // unlatched cancel would deliver a user's "stop" as if it were an answer.
    m_delivered = true;

    if (m_timer)
        m_timer->stop();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    // No callback by contract. AgentLoop owns the tool-result pairing for a stopped turn
    // and writes "(stopped)" itself (the zero-emit discipline of the other async tools).
    m_callback = nullptr;

    deleteLater();
}

} // namespace WebSearch
