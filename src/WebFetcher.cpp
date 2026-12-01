#include "WebFetcher.h"

#include "AgentConstants.h"
#include "UpdateRules.h"
#include "WebRules.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace WebFetch {

Request *Request::fetch(const QString &url, int maxChars, QObject *parent,
                        std::function<void(const Result &)> done)
{
    Request *request = new Request(parent);
    request->m_callback = std::move(done);
    request->start(url, maxChars);
    return request;
}

Request::Request(QObject *parent)
    : QObject(parent)
{
}

void Request::start(const QString &url, int maxChars)
{
    m_maxChars = maxChars;

    // Validated before a socket is opened. Both clauses come from WebRules so the string
    // the model reads is the same one the unit tests pin.
    QString target;
    QString problem = WebRules::checkedUrl(url, &target);
    if (problem.isEmpty())
        problem = WebRules::hostGuardTextFor(target);
    if (!problem.isEmpty()) {
        // Delivered on the next tick, never inline: whoever called fetch() is typically
        // still storing the returned pointer, so a synchronous callback would be routed
        // into a slot that is not connected yet. Same reason ModelListFetcher defers.
        QTimer::singleShot(0, this, [this, problem] { deliver(false, problem); });
        return;
    }

    m_originText = target;
    m_origin = QUrl(target, QUrl::StrictMode);

    // One manager per request, parented to this object: a cancelled fetch then cannot leave
    // a live socket owned by something long-lived, reading into buffers nobody waits for.
    m_manager = new QNetworkAccessManager(this);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        m_timedOut = true;
        if (m_reply)
            m_reply->abort();   // abort lands in finishReply(), which folds it into the timeout text
    });
    // Total budget for the whole fetch including every hop. Idle-only timeouts do not
    // survive a server that trickles bytes forever without finishing.
    m_timer->start(AgentConst::kWebTimeoutMs);

    sendHop(m_origin);
}

void Request::sendHop(const QUrl &target)
{
    QNetworkRequest request(target);
    // GitHub's API refuses a request with no User-Agent, and a plain HTTP server is free to
    // do the same - the failure would otherwise look like a dead site. Version string comes
    // from the same single source the updater sends.
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      UpdateRules::userAgentFor(QCoreApplication::applicationVersion()));
    // Manual is the security-relevant choice, not a style one. See WebFetcher.h.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);

    m_body.clear();
    m_overflow = false;

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, &Request::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &Request::finishReply);
}

void Request::onReadyRead()
{
    if (!m_reply)
        return;

    m_body += m_reply->readAll();

    // Judged against bytes actually accumulated, never against Content-Length: chunked
    // responses send no length, and a server that lies about one is exactly the case the
    // cap exists for. Aborting here still lands in finishReply(), where the overflow flag
    // decides which text the model gets.
    if (m_body.size() > AgentConst::kWebMaxBytes) {
        m_overflow = true;
        m_reply->abort();
    }
}

void Request::followRedirect(const QUrl &from, const QUrl &location)
{
    // Relative Location headers ("/docs/latest") are legal and common. resolved() returns
    // the argument untouched when it is already absolute.
    const QUrl target = from.resolved(location);
    const QString targetText = target.toString(QUrl::FullyEncoded);

    // Budget first: a chain that loops between two perfectly valid hosts should read as
    // "too many redirects", not as a complaint about whichever host happened to be next.
    if (!WebRules::withinRedirectBudget(m_hops + 1)) {
        deliver(false, WebRules::tooManyRedirectsText(m_originText));
        return;
    }

    // The hop gets the full first-hop gauntlet again - scheme, userinfo, host, private
    // address. This is the whole reason redirects are not left to Qt.
    QString normalized;
    QString problem = WebRules::checkedUrl(targetText, &normalized);
    if (problem.isEmpty())
        problem = WebRules::hostGuardTextFor(normalized);
    if (!problem.isEmpty()) {
        deliver(false, problem);
        return;
    }
    if (!WebRules::allowsSchemeDowngrade(from.toString(), normalized)) {
        deliver(false, WebRules::downgradeText(from.toString(), normalized));
        return;
    }

    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    ++m_hops;
    sendHop(QUrl(normalized, QUrl::StrictMode));   // timer intentionally not restarted
}

void Request::finishReply()
{
    if (!m_reply)
        return;
    if (m_timer)
        m_timer->stop();

    QNetworkReply *reply = m_reply;
    const QUrl hop = reply->url();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorText = reply->errorString();
    const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    const bool overflow = m_overflow;
    const bool timedOut = m_timedOut;

    if (!location.isEmpty() && status >= 300 && status < 400) {
        followRedirect(hop, location);   // owns the teardown of this reply
        return;
    }

    // Everything the terminal path needs is already copied above; nothing touches `reply`
    // after this point, so the deleteLater cannot race a late attribute read.
    reply->disconnect(this);
    reply->deleteLater();
    m_reply = nullptr;

    QString failure;
    if (overflow)
        failure = WebRules::sizeGateText(WebRules::SizeGate::TooLarge, m_body.size());
    else if (timedOut)
        failure = WebRules::timeoutText();
    else if (status <= 0)
        failure = WebRules::networkFailureText(errorText);   // no HTTP response: DNS/connect/TLS
    else if (status < 200 || status >= 300)
        failure = WebRules::httpStatusText(status, m_originText);
    else if (error != QNetworkReply::NoError)
        failure = WebRules::networkFailureText(errorText);   // headers said 200, transport disagreed

    if (!failure.isEmpty()) {
        deliver(false, failure);
        return;
    }

    const WebRules::ContentKind kind =
        WebRules::dispatchKind(contentType, m_body.left(AgentConst::kWebSniffBytes));
    if (!WebRules::isReadableKind(kind)) {
        // Not written to disk, not handed over as bytes: a screenshot or a PDF arriving in
        // a text field is noise the model would only guess about.
        deliver(false, WebRules::unsupportedText(WebRules::kindLabel(kind)));
        return;
    }

    const QString decoded = WebRules::decodeBody(m_body);
    const bool isHtml = (kind == WebRules::ContentKind::Html);
    const QString title = isHtml ? WebRules::pageTitle(decoded) : QString();
    // Plain text keeps its own line structure; the only thing dropped is CR, which carries
    // no information once the body is a QString.
    const QString extracted = isHtml ? WebRules::htmlToText(decoded)
                                     : WebRules::stripCarriageReturns(decoded);

    // An empty extraction is its own failure, not a success with an empty body: "fetched
    // successfully, here is nothing" invites the model to conclude the page was blank.
    if (extracted.trimmed().isEmpty()) {
        deliver(false, WebRules::emptyBodyText());
        return;
    }

    deliver(true, WebRules::successReceipt(m_originText, status, contentType, title, kind,
                                           extracted, m_maxChars));
}

void Request::deliver(bool ok, const QString &text)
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

    Result result;
    result.ok = ok;
    result.text = text;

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

} // namespace WebFetch
