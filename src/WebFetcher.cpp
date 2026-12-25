#include "WebFetcher.h"

#include "AgentConstants.h"
#include "WebFetchDecide.h" // s18.9 测试切口批：编排层纯决策抽头（tst_webfetchdecide 直测）
#include "WebMarkdown.h"    // HTML→Markdown 管线（零 IO 纯头，tst_webmarkdown 直测）
#include "WebRules.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace WebFetch {

Request *Request::fetch(const QString &url, int maxChars, WebRules::OutputFormat format,
                        QObject *parent, std::function<void(const Result &)> done)
{
    Request *request = new Request(parent);
    request->m_callback = std::move(done);
    request->start(url, maxChars, format);
    return request;
}

Request::Request(QObject *parent)
    : QObject(parent)
{
}

void Request::start(const QString &url, int maxChars, WebRules::OutputFormat format)
{
    m_maxChars = maxChars;
    m_format = format;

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
    // survive a server that trickles bytes forever without finishing. m_clock is the anchor
    // the budget is measured against, because finishReply stops the timer before it re-sends
    // and a hop that forgot to restart it would run without any deadline at all.
    m_clock.start();
    m_timer->start(AgentConst::kWebTimeoutMs);

    sendHop(m_origin);
}

void Request::sendHop(const QUrl &target)
{
    QNetworkRequest request(target);
    // Browser-shaped identity, honestly labelled. UpdateRules::userAgentFor() is the updater's
    // string and ends in "(self-update-check)", which tells a page nothing true about this
    // request; what a fetch needs from the shape is the Gecko prefix GitHub's API and a long
    // tail of CDN front-ends expect to see, plus the product name so a site owner can find us.
    // The bare product name is the one retry UA (Cloudflare managed challenges).
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      m_plainUserAgent
                          ? WebRules::plainUserAgent()
                          : WebRules::browserUserAgentFor(
                                QCoreApplication::applicationVersion()));
    // Content negotiation: Qt sends no Accept at all, and a server choosing between an HTML
    // page and a JSON error is then free to pick whichever it likes.
    request.setRawHeader("Accept", WebRules::acceptHeader().toUtf8());
    request.setRawHeader("Accept-Language",
                         WebRules::acceptLanguageHeader(QLocale::system().name()).toUtf8());
    // Manual is the security-relevant choice, not a style one. See WebFetcher.h.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);

    m_body.clear();
    m_overflow = false;
    m_lengthChecked = false;

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, &Request::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &Request::finishReply);
}

void Request::onReadyRead()
{
    if (!m_reply)
        return;

    // Declared-length pre-check, once per hop: a server that says it will send 40 MB should not
    // make us buffer 2 MB of it first. This only moves the failure earlier - under Qt's
    // transparent gzip the declared number is the compressed size, so the accumulated-bytes
    // gate below stays the authority.
    if (!m_lengthChecked) {
        m_lengthChecked = true;
        m_declaredBytes =
            m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        if (WebFetchDecide::declaredLengthOverflow(m_declaredBytes)) {
            m_overflow = true;
            m_reply->abort();
            return;
        }
    }

    m_body += m_reply->readAll();

    // Judged against bytes actually accumulated, never against Content-Length: chunked
    // responses send no length, and a server that lies about one is exactly the case the
    // cap exists for. Aborting here still lands in finishReply(), where the overflow flag
    // decides which text the model gets.
    if (WebFetchDecide::bodyOverflow(m_body.size())) {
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
    // 入参是「已跟随数」（withinRedirectBudget(followed) 语义，tst_webrules 钉 (0)/(4) 真、
    // (5) 假）：原写 m_hops+1 把上限偷成 4，且第 5 跳被拒时文案仍说「stopped after 5」。
    if (!WebRules::withinRedirectBudget(m_hops)) {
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
    // The budget carries across hops instead of resetting: five redirects must not buy five
    // full timeouts. Without the restart this hop would run with no deadline at all, since
    // finishReply stopped the timer before getting here.
    if (!restartTimerWithRemainingBudget())
        return;   // budget already spent: folded to the timeout line, nothing goes out
    sendHop(QUrl(normalized, QUrl::StrictMode));
}

bool Request::restartTimerWithRemainingBudget()
{
    if (!m_timer)
        return true;
    const qint64 left = AgentConst::kWebTimeoutMs - m_clock.elapsed();
    if (left <= 0) {
        deliver(false, WebRules::timeoutText());
        return false;
    }
    m_timer->start(int(left));
    return true;
}

void Request::retryWithPlainUserAgent(const QUrl &target)
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_plainUserAgent = true;
    if (!restartTimerWithRemainingBudget())
        return;
    sendHop(target);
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
    // "cf-mitigated" is not a registered header, so QNetworkRequest has no enum slot for it;
    // rawHeader reads it by name. Captured here because nothing may touch `reply` after the
    // teardown below.
    const QString cfMitigated = QString::fromLatin1(reply->rawHeader("cf-mitigated"));
    const bool overflow = m_overflow;
    const bool timedOut = m_timedOut;

    if (WebFetchDecide::shouldFollowRedirect(location, status)) {
        followRedirect(hop, location);   // owns the teardown of this reply
        return;
    }

    // A managed challenge is the site saying "I do not recognise this client", not "you may
    // not have this". One retry under the bare product name is what opencode does for the same
    // 403, and it is bounded to once by m_plainUserAgent so a challenge that never lifts cannot
    // loop. It is not a redirect, so it does not spend the redirect budget.
    if (WebFetchDecide::shouldRetryAsPlainUserAgent(status, cfMitigated, m_plainUserAgent)) {
        retryWithPlainUserAgent(hop);    // owns the teardown of this reply
        return;
    }

    // Everything the terminal path needs is already copied above; nothing touches `reply`
    // after this point, so the deleteLater cannot race a late attribute read.
    reply->disconnect(this);
    reply->deleteLater();
    m_reply = nullptr;

    const QString failure = WebFetchDecide::terminalFailure(
        overflow, timedOut, status, errorText,
        error != QNetworkReply::NoError,
        // The declared length is the honest number when the pre-check tripped before any
        // byte arrived; otherwise it is the accumulated size.
        qMax<qint64>(m_body.size(), m_declaredBytes), m_originText);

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

    // By declared charset (BOM > Content-Type > <meta charset> > UTF-8), so a GBK / Big5 /
    // Shift-JIS page arrives as text instead of replacement characters. The content type is
    // the one this hop's response declared; the decision surface is WebEncoding.h.
    const QString decoded = WebRules::decodeBody(m_body, contentType);
    const bool isHtml = (kind == WebRules::ContentKind::Html);
    const QString title = isHtml ? WebRules::pageTitle(decoded) : QString();
    // HTML goes through the markdown pipeline: link targets, code-fence boundaries and list
    // nesting are the three things plain-text extraction discards, and they are exactly what
    // the model needs for its next action (follow a link, quote a snippet, name a section).
    // An empty result falls back to WebRules::htmlToText - a converter that missed the page is
    // recoverable, a page delivered as nothing is not. `hop` (not the origin) is the base, so
    // relative hrefs resolve against the document that actually contains them.
    // Before either runs, selectContent drops the nav/aside/footer chrome and narrows to
    // <main>/<article> when present: the character budget is cut after conversion, so chrome
    // spent first is body lost later. The title still comes from the whole page.
    QString extracted;
    QString format;
    if (isHtml) {
        if (m_format == WebRules::OutputFormat::Html) {
            // The document as received after decoding, and nothing else: no tag is dropped,
            // no link rewritten, no chrome stripped. This is the opt-in for what markdown
            // throws away (data-* attributes, inline <script> JSON, og:* meta tags). Only CR
            // goes, same as the plain-text branch - a line break survives as LF, so nothing is
            // lost - and the byte/char gates below still apply: a page that is mostly <script>
            // simply reaches the budget sooner, which is the model's choice to have made.
            extracted = WebRules::stripCarriageReturns(decoded);
            format = WebRules::formatLabel(WebRules::OutputFormat::Html);
        } else {
            const QString content = WebMarkdown::selectContent(decoded);
            extracted = WebMarkdown::convert(content, hop);
            if (extracted.trimmed().isEmpty())
                extracted = WebRules::htmlToText(content);
            else
                format = WebRules::formatLabel(WebRules::OutputFormat::Markdown);
        }
    } else {
        // Plain text keeps its own line structure; the only thing dropped is CR, which carries
        // no information once the body is a QString.
        extracted = WebRules::stripCarriageReturns(decoded);
    }

    // An empty extraction is its own failure, not a success with an empty body: "fetched
    // successfully, here is nothing" invites the model to conclude the page was blank.
    if (extracted.trimmed().isEmpty()) {
        deliver(false, WebRules::emptyBodyText());
        return;
    }

    deliver(true, WebRules::successReceipt(m_originText, status, contentType, title, kind,
                                           extracted, m_maxChars, format));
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
