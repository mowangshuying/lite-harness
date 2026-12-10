#pragma once

// s18.9 测试切口批：召回链纯逻辑从 MemoryManager.cpp 抽出的单源（MemoryRules.h 先例：
// 具名 namespace + inline，函数体逐字搬运）。MemoryManager 本 TU include QOpenAi.h
//（Qt6::Network）进不了 QtCore-only 测试目标；LLM 失败回落的关键词打分、召回提示词
// 构建与 LLM 回复解析是承重判据（分词正则逐字 lcc memory_manager.py :270-291，
// "不做改进"）——抽头后 tst_memoryrecall 直测。
// 常量随函数体迁移：.cpp 匿名 ns 同名条目已删除（单一真值源）；extract/consolidate
// 侧常量与 IO helper 仍留在 MemoryManager.cpp 匿名 ns。

#include "MemoryManager.h"
#include "MemoryRules.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <utility>
#include <QtMath>

namespace MemoryRecall
{

// 召回链字符预算与上限（lcc 类常量的等价集中定义，仅召回链用到的随函数体迁入）
constexpr int kRecallMaxItems = 5;               // select_relevant_memories 默认 max_items
constexpr qsizetype kRecallCatalogChars = 12000; // 召回提示词的 catalog[:12000]
constexpr qsizetype kRecentCharLimit = 4000;     // recent_user_text 的 [:4000]
constexpr int kDialogueMaxMessages = 12;         // dialogue_text 的 max_messages
constexpr qsizetype kDialogueCharLimit = 8000;   // dialogue_text 的 [:8000]

inline QString recentUserText(const QVector<QJsonObject> &messages, int maxTurns)
{
    // lcc recent_user_text（:248-261）：倒序取最近 maxTurns 条非空 user 文本，正序拼接后截断
    QStringList turns;
    for (qsizetype i = messages.size() - 1; i >= 0 && turns.size() < maxTurns; --i)
    {
        const QJsonObject &message = messages.at(i);
        if (message.value(QStringLiteral("role")).toString() != QLatin1String("user"))
            continue;
        const QString text = MemoryRules::messageText(message).trimmed();
        if (!text.isEmpty())
            turns.append(text);
    }
    QStringList ordered;
    for (qsizetype i = turns.size() - 1; i >= 0; --i)
        ordered.append(turns.at(i));
    return ordered.join(QLatin1Char('\n')).left(kRecentCharLimit);
}

inline QString dialogueText(const QVector<QJsonObject> &messages)
{
    // lcc dialogue_text（:359-365）：最近 12 条消息里文本非空者拼 "role: text"，截断 8000
    QStringList lines;
    const qsizetype begin = qMax(qsizetype(0), messages.size() - qsizetype(kDialogueMaxMessages));
    for (qsizetype i = begin; i < messages.size(); ++i)
    {
        const QJsonObject &message = messages.at(i);
        const QString text = MemoryRules::messageText(message).trimmed();
        if (text.isEmpty())
            continue;
        const QString role = message.value(QStringLiteral("role")).toString(QStringLiteral("unknown"));
        lines.append(QStringLiteral("%1: %2").arg(role, text));
    }
    return lines.join(QLatin1Char('\n')).left(kDialogueCharLimit);
}

inline QStringList keywordMemorySelection(const QVector<MemoryManager::MemoryRecord> &records,
                                          const QString &query, int maxItems)
{
    // lcc keyword_memory_selection（:270-291）：分词命中计分，分数降序/文件名升序取前 maxItems
    //（分词正则逐字移植 lcc，不做"改进"：英文数字下划线 3+ 或 CJK 2+）
    QSet<QString> words;
    static const QRegularExpression wordRe(
        QStringLiteral("[a-z0-9_]{3,}|[\\x{4e00}-\\x{9fff}]{2,}"));
    QRegularExpressionMatchIterator iterator = wordRe.globalMatch(query.toLower());
    while (iterator.hasNext())
        words.insert(iterator.next().captured());

    QVector<QPair<int, QString>> ranked;
    for (const MemoryManager::MemoryRecord &record : records)
    {
        const QString catalogText =
            (record.name + QLatin1Char(' ') + record.description).toLower();
        int score = 0;
        for (const QString &word : std::as_const(words))
        {
            if (catalogText.contains(word))
                ++score;
        }
        if (score > 0)
            ranked.append(qMakePair(score, record.filename));
    }
    std::sort(ranked.begin(), ranked.end(),
              [](const QPair<int, QString> &left, const QPair<int, QString> &right) {
                  if (left.first != right.first)
                      return left.first > right.first;
                  return left.second < right.second;
              });
    QStringList files;
    for (qsizetype i = 0; i < ranked.size() && i < maxItems; ++i)
        files.append(ranked.at(i).second);
    return files;
}

inline QString buildRecallPrompt(const QVector<MemoryManager::MemoryRecord> &records,
                                 const QString &query)
{
    // lcc select_relevant_memories :313-322 的提示词构建段（catalog 拼接 + 模板，
    // 逐字移植自迁移前同步链）
    QStringList catalogParts;
    for (qsizetype i = 0; i < records.size(); ++i)
    {
        // lcc f"{index}: {' '.join(name.split())} - {' '.join(description.split())}"（仅空白折叠，不降小写）
        catalogParts.append(QStringLiteral("%1: %2 - %3")
                                .arg(i)
                                .arg(MemoryRules::collapseWhitespace(records.at(i).name),
                                     MemoryRules::collapseWhitespace(records.at(i).description)));
    }
    const QString catalog = catalogParts.join(QLatin1Char('\n'));

    // 提示词逐字移植 lcc :317-322
    return QStringLiteral(
               "Select memory records that are relevant to the current user request. "
               "Return only a JSON array of catalog indices, such as [0, 2]. "
               "Return [] when none are relevant.\n\n"
               "Current request:\n%1\n\nMemory catalog:\n%2")
        .arg(query, catalog.left(kRecallCatalogChars));
}

inline QStringList parseRecallSelection(const QString &reply,
                                        const QVector<MemoryManager::MemoryRecord> &records)
{
    // lcc select_relevant_memories :326-336 的结果处理段：解析 JSON 索引数组
    //（逐字移植自迁移前同步链）
    QStringList selected;
    const QJsonArray indices = MemoryRules::extractJsonArray(reply);
    for (const QJsonValue &value : indices)
    {
        // lcc isinstance(index, int)：JSON 数值统一为 double，仅取整数部分；
        // Python bool 是 int 的 quirk 不复刻（true/false 非 Double 类型，在 lite 被跳过，登记偏差）
        if (!value.isDouble())
            continue;
        const double number = value.toDouble();
        if (number != qFloor(number) || number < 0 || number >= double(records.size()))
            continue;
        const QString &filename = records.at(int(number)).filename;
        if (!selected.contains(filename))
            selected.append(filename);
        if (selected.size() == kRecallMaxItems)
            break;
    }
    return selected;
}

} // namespace MemoryRecall
