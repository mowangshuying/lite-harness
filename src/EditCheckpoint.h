#pragma once

// EditCheckpoint.h —— 编辑快照判据单源（header-only，仅 QtCore，零 IO）。
//
// 抽头理由（同 GrepSearch / WebRules / BashRunner / TodoState 先例）：写前快照的落盘动作长在
// `AgentLoopFileTools.cpp`（include `AgentLoop.h`，进不了 QtCore-only 测试目标），而三条承重
// 判据——路径→快照键映射、台账行的渲染/解析、按文件裁剪最旧快照——全是纯函数，抽头后可直测。
//
// 为什么需要快照：`edit_file` 已有三道防线（空 old_string 拒、5MB 上限、多处命中拒），但改坏了
// **没有回退口**——WorktreeManager 有隔离区，主循环没有。快照把「大改」变成可逆动作，这是
// agent 敢动大文件的前提。
//
// 落点 `<会话根>/.checkpoint/`（目录名单源 `AgentConst::kCheckpointDirName`）：
//   `<key>.<seq>.orig`   原文副本（seq 零填充 4 位，字典序即写入序）
//   `ledger.jsonl`       台账，一行一次写：{"p":绝对路径,"f":快照文件名,"n":字节数}
// 删会话即连带清快照（同 `.attachments` 那条裁决），**不做跨会话共享缓存**。
//
// 纪律：本头不读盘、不建目录——mkpath 与读写时机归 AgentLoopFileTools.cpp 消费点
// （同 LitePaths.h「只做字符串派生」的分工）。

#include "AgentConstants.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace EditCheckpoint {

// 路径→键：绝对路径的 SHA1（**大小写不敏感**——Windows 文件系统同口径，
// `D:/Work/A.cpp` 与 `d:/work/a.cpp` 是同一个文件，必须落同一个键，否则同一文件的两条
// 恢复点会分家、restore 只认其中一半）。
inline QString keyForPath(const QString &absPath)
{
    const QByteArray raw = absPath.toLower().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha1).toHex());
}

// 快照文件名：seq 零填充到 4 位，保证字典序 == 写入序（超过 9999 条时字典序失效，
// 但单文件上限 kCheckpointMaxPerFile 远小于它，不可达）。
inline QString snapshotFileName(const QString &key, int seq)
{
    return QStringLiteral("%1.%2.orig")
        .arg(key, QString::number(seq).rightJustified(4, QLatin1Char('0')));
}

// 台账行渲染（Compact JSON，一行一写，逐行追加——同 .journal.jsonl 的追加纪律）
inline QString renderLedgerLine(const QString &absPath, const QString &fileName, qint64 bytes)
{
    QJsonObject o;
    o[QStringLiteral("p")] = absPath;
    o[QStringLiteral("f")] = fileName;
    o[QStringLiteral("n")] = bytes;
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

// 台账行解析：坏行（非 JSON / 非对象）置 ok=false 返回空对象。
// 脏台账整行丢弃、不参与计数——降级为空表，同 ActivityLedger::readDaily 的纪律。
inline QJsonObject parseLedgerLine(const QString &line, bool *ok)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &err);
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

// 某文件的最近快照文件名（台账序最后一条；无则空串）。
inline QString latestSnapshot(const QStringList &lines, const QString &absPath)
{
    QString last;
    for (const QString &line : lines)
    {
        bool ok = false;
        const QJsonObject o = parseLedgerLine(line, &ok);
        if (!ok)
            continue;
        if (o.value(QStringLiteral("p")).toString() == absPath)
            last = o.value(QStringLiteral("f")).toString();
    }
    return last;
}

// 台账裁剪：同文件只保留最近 maxPerFile 条，返回**应删除**的快照文件名（旧→新序）。
// 入参是台账全量行；不删台账行本身（追加式台账的删除=重写整文件，与逐行追加纪律冲突），
// 只删快照正文——台账里指向已删正文的行是惰性的，restore 时按名查盘自然查不到。
inline QStringList pruneLedger(const QStringList &lines, int maxPerFile, const QString &absPath)
{
    QStringList files; // 该文件的快照文件名，按台账序（旧→新）
    for (const QString &line : lines)
    {
        bool ok = false;
        const QJsonObject o = parseLedgerLine(line, &ok);
        if (!ok)
            continue;
        if (o.value(QStringLiteral("p")).toString() == absPath)
            files.append(o.value(QStringLiteral("f")).toString());
    }
    if (files.size() <= maxPerFile)
        return QStringList();
    return files.mid(0, files.size() - maxPerFile);
}

} // namespace EditCheckpoint
