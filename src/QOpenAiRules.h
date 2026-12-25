#pragma once

// QOpenAi 传输层纯判据单源（零 IO、纯 QtCore）：自 QOpenAi.cpp 匿名 namespace 逐字抽出，
// 抽头手法同 ProviderSpec.h / ToolCallAccum.h 先例——QOpenAi.cpp 链 Qt6::Network 进不了
// 测试目标（tests 只链 Qt6::Core），重试判定/退避时长/端点拼装/错误体解析/529 换模这五组
// 判据原先锁在 .cpp 里零直测，抽到本头后 tst_qopenairules 直测。QOpenAi.cpp 侧只留薄壳
// 接线（parseErrorDetail 取 reply 尾巴），判据本体一律以本头为准。
//
// 逐字等价口径：除 endpointFor 的 mode 形参从 ChatStream::Mode 改为 bool（本头刻意不
// include QOpenAi.h，避免枚举双源；调用点传 `d->mode == Mode::LegacyCompletion`）外，
// 其余函数体与抽出前逐字节一致——行为红线（「可重试判定先于 4xx」「指数钳制 [0,6] 防
// 位移 UB」「错误体须在 cleanupReply 前读」）不由本头改变。

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1Char>
#include <QString>
#include <QtGlobal>

namespace QOpenAiRules {

// 仅 5xx 与 429 可重试
inline bool isRetryableStatus(int httpStatus)
{
    return httpStatus == 429 || httpStatus >= 500;
}

// 指数退避：第 n 次重试（从 1 起）等待 1000 * 2^(n-1) 毫秒（1s, 2s, 4s...）。
// 指数钳制到 [0,6]（最大 64s）：n 过大时 1<<(n-1) 位移 ≥32 为 UB，负数位移同为 UB
inline int retryDelayMs(int retryNumber)
{
    const int exponent = qBound(0, retryNumber - 1, 6);
    return 1000 * (1 << exponent);
}

// base URL 归一：去掉全部尾部斜杠（endpointFor 与 setUrl 共用，消除两份重复实现）
inline QString trimTrailingSlashes(const QString &url)
{
    QString base = url;
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    return base;
}

// 由基础 URL（不含端点路径）拼出具体端点。legacyCompletion=true 走 /completions
// （legacy 补全），否则 /chat/completions（Chat）。
inline QString endpointFor(const QString &baseUrl, bool legacyCompletion)
{
    const char *suffix = legacyCompletion ? "/completions" : "/chat/completions";
    return trimTrailingSlashes(baseUrl) + QString::fromLatin1(suffix);
}

// 服务端错误体解析核（4xx 硬错误与 5xx/429 重试耗尽两条路径共用）：合并全部残体来源
// ——pendingFrame 存已成行但未遇帧边界派发的行（错误体单行带尾部 '\n' 时全文在此）、
// buffer 存未成行残段、tail 取尚未交付的尾巴（QOpenAi.cpp 侧在 cleanupReply 前以
// reply->readAll() 取出传入，故本函数不触网络对象）。
// 修3 结论沿用：errorString() 对 4xx 常是 "Unknown error"，可判定信息只在响应体里。
// JSON 体取 error.message（有 code 则附 [code]）；非 JSON 体截 400 字节直呈（utf8 断字符
// 由替换符兜底，诊断用途可接受）；体为空回退 fallback。
inline QString parseErrorBody(const QByteArray &pendingFrame, const QByteArray &buffer,
                              const QByteArray &tail, const QString &fallback)
{
    QByteArray body = pendingFrame;
    if (!body.isEmpty() && !buffer.isEmpty())
        body += '\n';
    body.append(buffer);
    body.append(tail);
    const QByteArray errBody = body.trimmed();
    const QJsonDocument errDoc = QJsonDocument::fromJson(errBody);
    if (errDoc.isObject())
    {
        const QJsonObject errObj = errDoc.object().value(QStringLiteral("error")).toObject();
        const QString msg = errObj.value(QStringLiteral("message")).toString();
        const QString code = errObj.value(QStringLiteral("code")).toString();
        if (!msg.isEmpty())
            return code.isEmpty() ? msg : msg + QStringLiteral(" [") + code + QStringLiteral("]");
    }
    else if (!errBody.isEmpty())
    {
        return QString::fromUtf8(errBody.left(400));
    }
    return fallback;
}

// s15 过载换模判定（lcc s15 af26862 recovery.py withRetry：连续 529 达界且配置了
// fallbackModel → 换模重试，每流至多一次）。三条件缺一不可：计数达 threshold（界值
// AgentConst::kMaxConsecutive529 由调用点传入，本头不绑常量）、后备模型非空（空=禁用）、
// 换模机会未消耗（usedFallback，每流至多一次）。
inline bool shouldSwitchFallback(int consecutive529, int threshold,
                                 const QString &fallbackModelId, bool usedFallback)
{
    return consecutive529 >= threshold && !fallbackModelId.isEmpty() && !usedFallback;
}

} // namespace QOpenAiRules
