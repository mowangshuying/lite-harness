#pragma once

// McpProtocol.h —— MCP stdio 传输层判据单源（header-only，仅 QtCore，零 IO、零进程）。
//
// 抽头理由（同 WebRules / GrepSearch / MemoryRecall 先例）：McpManager 的连接态长在
// `McpManager.cpp`（QProcess 信号 + QTimer + 回调），形态上进不了「纯函数直测」；而 MCP 的
// 全部承重面——帧构造、换行分帧、响应配对、tools/list 解析、tools/call 取文、错误帧判定
// ——都是纯函数，抽头后才有直测面。
//
// 分帧纪律（MCP stdio 规范）：每条消息一行 JSON、以 '\n' 结尾。读侧按 '\n' 切，
// **不完整的尾段留在缓冲区等下一批字节**——按字节数猜消息边界会把一条消息劈成两条解析，
// 表现为「工具清单少几个」且全程无报错。
//
// 失败一律折叠为 "Error: " 前缀文本（B1 约定，`AgentLoop::isToolFailure` 的判据前缀）：
// 一次失败的 tools/call 若被洗成空串，模型读到的是「工具什么都没返回」而不是「调用失败」。

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

namespace McpProtocol {

// MCP 协议版本串（2024-11-05 是 stdio 传输的现行版本标识，逐字发给 server）。
inline const QString kProtocolVersion = QStringLiteral("2024-11-05");

// 帧构造：带 id（请求）/ 不带 id（通知）。结尾换行是分帧的一部分，不是装饰。
inline QByteArray requestFrame(int id, const QString &method, const QJsonObject &params)
{
    QJsonObject o;
    o[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    o[QStringLiteral("id")] = id;
    o[QStringLiteral("method")] = method;
    o[QStringLiteral("params")] = params;
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}

inline QByteArray notificationFrame(const QString &method, const QJsonObject &params)
{
    QJsonObject o;
    o[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    o[QStringLiteral("method")] = method;
    o[QStringLiteral("params")] = params;
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}

inline QJsonObject initializeParams(const QString &clientName, const QString &clientVersion)
{
    QJsonObject client;
    client[QStringLiteral("name")] = clientName;
    client[QStringLiteral("version")] = clientVersion;
    QJsonObject params;
    params[QStringLiteral("protocolVersion")] = kProtocolVersion;
    params[QStringLiteral("clientInfo")] = client;
    params[QStringLiteral("capabilities")] = QJsonObject();
    return params;
}

// 分帧：切出完整帧，未完成的尾段交回缓冲区等下一批字节。
// 空行丢弃（某些 server 会在 stdout 打空行，空行不是消息）。
inline QStringList completeFrames(const QByteArray &buffer, QByteArray *rest)
{
    const int last = buffer.lastIndexOf('\n');
    if (last < 0)
    {
        if (rest)
            *rest = buffer;
        return QStringList();
    }
    if (rest)
        *rest = buffer.mid(last + 1);
    const QString text = QString::fromUtf8(buffer.left(last + 1));
    QStringList frames;
    int start = 0;
    for (int i = 0; i < text.size(); ++i)
    {
        if (text.at(i) == QLatin1Char('\n'))
        {
            const QString f = text.mid(start, i - start);
            if (!f.trimmed().isEmpty())
                frames.append(f);
            start = i + 1;
        }
    }
    return frames;
}

inline QJsonObject parseFrame(const QString &frame, bool *ok)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(frame.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (ok)
            *ok = false;
        return QJsonObject();
    }
    if (ok)
        *ok = true;
    return doc.object();
}

// 响应帧的 id（-1 = 无 id，即通知/进度/日志，不参与配对）。
// 只认 double：JSON 里的 id 是数字，字符串 id 不是本引擎发出的形态，认它会让「server 自报的
// 字符串 id」被当成配对键，与我们的整型 id 永不相交——悬挂请求就永不收口。
inline int frameId(const QJsonObject &obj)
{
    const QJsonValue v = obj.value(QStringLiteral("id"));
    return v.isDouble() ? v.toInt() : -1;
}

// 错误帧 → 可判定文本；非错误帧返回空串。
inline QString errorText(const QJsonObject &obj)
{
    if (!obj.contains(QStringLiteral("error")))
        return QString();
    const QJsonObject e = obj.value(QStringLiteral("error")).toObject();
    return QStringLiteral("Error: MCP %1 (code %2)")
        .arg(e.value(QStringLiteral("message")).toString(),
             QString::number(e.value(QStringLiteral("code")).toInt()));
}

// tools/list 结果 → 工具清单。
struct DiscoveredTool
{
    QString rawName;        // server 上报的原始名（策略表键用它，非净化拼名）
    QString description;
    QJsonObject parameters; // inputSchema（OpenAI 域转译，同 McpManager 偏差4）
};

inline QList<DiscoveredTool> toolsFromListResult(const QJsonObject &result)
{
    QList<DiscoveredTool> out;
    const QJsonArray arr = result.value(QStringLiteral("tools")).toArray();
    for (const QJsonValue &v : arr)
    {
        const QJsonObject t = v.toObject();
        const QString name = t.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            continue; // 无名工具整条丢弃（注册接缝会拒空名，收下等于把一次解析失败藏起来）
        DiscoveredTool d;
        d.rawName = name;
        d.description = t.value(QStringLiteral("description")).toString();
        d.parameters = t.value(QStringLiteral("inputSchema")).toObject();
        out.append(d);
    }
    return out;
}

// tools/call 结果 → 交还模型的文本：content 数组里的 text 项按序拼接。
// `isError` 为真时加 "Error: " 前缀——这条是 isToolFailure 的判据，缺它会把一次失败的
// 工具调用洗成「工具返回了空结果」，模型据此判定功能正常。
inline QString toolCallText(const QJsonObject &result)
{
    const QJsonArray content = result.value(QStringLiteral("content")).toArray();
    QStringList parts;
    for (const QJsonValue &v : content)
    {
        const QJsonObject c = v.toObject();
        if (c.value(QStringLiteral("type")).toString() == QStringLiteral("text"))
            parts.append(c.value(QStringLiteral("text")).toString());
    }
    const QString joined = parts.join(QLatin1Char('\n'));
    if (result.value(QStringLiteral("isError")).toBool())
        return joined.isEmpty() ? QStringLiteral("Error: MCP tool reported an error")
                                : QStringLiteral("Error: %1").arg(joined);
    return joined.isEmpty() ? QStringLiteral("(no output)") : joined;
}

} // namespace McpProtocol
