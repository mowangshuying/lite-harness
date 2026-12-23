#pragma once

// s18.9 测试切口批：WebFetcher.cpp 编排层的纯决策抽头（WebFetcher 链 Qt6::Network
// 不得进测试目标——AGENTS 硬纪律；本头只 include WebRules.h + AgentConstants.h，
// QtCore-only，tst_webfetchdecide 直测）。
// 三块 WebFetcher 独有的承重判据：终局失败折叠的**优先级序**（溢出 > 超时 > 无 HTTP
// 响应 > 非 2xx > 200 但 transport 错——顺序决定模型读到哪句失败文案）、重定向判定、
// body 溢出边界。文案单源仍在 WebRules.h（tst_webrules 钉文案本身，本头钉「哪种情况
// 给哪句」的折叠顺序）。

#include "AgentConstants.h"
#include "WebRules.h"

#include <QString>
#include <QUrl>

namespace WebFetchDecide
{

// 这跳是否应转重定向（finishReply 终局路径的最先分支）。
// 3xx 且带 Location 才跟随；非 3xx 的 Location 与无 Location 的 3xx 都不是重定向。
inline bool shouldFollowRedirect(const QUrl &location, int status)
{
    return !location.isEmpty() && status >= 300 && status < 400;
}

// body 累积溢出判定（onReadyRead 每拍判）：按实际累积字节判，绝不按 Content-Length
//（chunked 无长度、谎报长度的服务器正是闸门存在的理由）。边界：恰好等于上限不触发。
inline bool bodyOverflow(qint64 accumulatedBytes)
{
    return accumulatedBytes > AgentConst::kWebMaxBytes;
}

// Content-Length 预检（首拍 readyRead 判一次）：声明长度已超上限就不必等字节堆满。只做
// 「提前失败」，不替代累积判——Qt 透明解压 gzip 时声明的是压缩后长度，解压后仍可能超限，
// bodyOverflow 继续按实际累积字节兜底。未知/缺失（-1 或 0）不触发；恰等于上限不触发。
inline bool declaredLengthOverflow(qint64 declaredContentLength)
{
    return declaredContentLength > AgentConst::kWebMaxBytes;
}

// Cloudflare 托管挑战重试判据（参照 opencode webfetch 的 isCloudflareChallenge 回退）：
// 403 且响应头 `cf-mitigated: challenge`，说明站点拒的不是本请求而是「不认识的 UA」，
// 换裸产品名 UA 重发**恰一次**。alreadyRetried 为真即不再试，避免 403 循环烧满总计时预算。
inline bool shouldRetryAsPlainUserAgent(int status, const QString &mitigatedHeader,
                                        bool alreadyRetried)
{
    return !alreadyRetried && status == 403
           && mitigatedHeader.trimmed().compare(QStringLiteral("challenge"),
                                                Qt::CaseInsensitive) == 0;
}

// 终局失败折叠：返回非空 = 该串直接交付模型；空串 = 走成功路径（kind 分派与提取）。
// 优先级承重（顺序不可换）：溢出优先于超时（abort 落回 finishReply 时两标志可能同时
// 置位，用户该读「体积问题」而非「超时」）；超时优先于 HTTP 状态（总计时预算烧尽的
// 5xx 半包不该读作服务器错误）；无 HTTP 响应（DNS/连接/TLS）优先于非 2xx；
// 200 但 transport 报错（headers 说成功、传输层不同意）仍折叠为网络失败。
inline QString terminalFailure(bool overflow, bool timedOut, int status,
                               const QString &errorText, bool transportError,
                               qint64 bodySize, const QString &originText)
{
    if (overflow)
        return WebRules::sizeGateText(WebRules::SizeGate::TooLarge, bodySize);
    if (timedOut)
        return WebRules::timeoutText();
    if (status <= 0)
        return WebRules::networkFailureText(errorText); // 无 HTTP 响应：DNS/连接/TLS
    if (status < 200 || status >= 300)
        return WebRules::httpStatusText(status, originText);
    if (transportError)
        return WebRules::networkFailureText(errorText); // headers 说 200，传输层不同意
    return QString();
}

} // namespace WebFetchDecide
