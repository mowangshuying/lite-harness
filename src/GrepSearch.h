#pragma once

// GrepSearch.h —— 内容检索判据单源（header-only，仅 QtCore，零 IO）。
//
// 抽头理由（同 BashRunner / WebRules / MemoryRecall / TodoState 先例）：grep 的执行体长在
// `AgentLoopFileTools.cpp`，该 TU include `AgentLoop.h`（QObject + QOpenAi/Qt6::Network 世界），
// 按「仅允许 QtCore-only 引擎进测试清单」的硬纪律进不了 ctest。而 grep 的三条承重判据
// ——glob 模式转正则、二进制文件跳过、命中与上下文的输出形态——全是纯函数，抽头后可直测。
//
// globToRegex 自 `AgentLoopFileTools.cpp` 的匿名 ns 迁入本头：它是 glob 与 grep **共用**的模式
// 翻译口。留在 .cpp 里等于「glob 的匹配语义零直测」，而 grep 若要复用就得复制一份正则构造
// ——两处漂移的后果是「glob 能列出的文件 grep 匹配不到」，这条只能靠同源 + 断言防。
//
// 纪律：本头不读盘、不遍历目录、不碰沙箱围栏——遍历与 safePathIn 过滤归
// `AgentLoopFileTools.cpp::runGrepIn`（与 runGlobIn 同形）。

#include "AgentConstants.h"
#include "LineEnding.h"

#include <QByteArray>
#include <QChar>
#include <QList>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>

namespace GrepSearch {

// glob 模式转正则（自 runGlobIn 迁入，语义逐字不变）：
// "**" 匹配任意层级路径；"**/" 允许零层或多层目录；"*" 匹配单层内任意字符（不跨 '/'）；
// "?" 匹配单个非 '/' 字符；其余字符按字面量转义。
inline QRegularExpression globToRegex(const QString &pattern)
{
    QString rx;
    const int size = pattern.size();
    for (int i = 0; i < size; ++i)
    {
        const QChar c = pattern.at(i);
        if (c == QLatin1Char('*'))
        {
            if (i + 1 < size && pattern.at(i + 1) == QLatin1Char('*'))
            {
                if (i + 2 < size && pattern.at(i + 2) == QLatin1Char('/'))
                {
                    rx += QStringLiteral("(?:.*/)?"); // "**/" → 零或多层目录
                    i += 2;
                }
                else
                {
                    rx += QStringLiteral(".*"); // 末尾 "**" → 任意剩余（含 '/'）
                    ++i;
                }
            }
            else
            {
                rx += QStringLiteral("[^/]*"); // "*" → 单层通配
            }
        }
        else if (c == QLatin1Char('?'))
        {
            rx += QStringLiteral("[^/]");
        }
        else
        {
            rx += QRegularExpression::escape(QString(c));
        }
    }

    QRegularExpression re(QRegularExpression::anchoredPattern(rx));
    re.setPatternOptions(QRegularExpression::CaseInsensitiveOption); // Windows 文件系统大小写不敏感
    return re;
}

// 二进制判定：样本里出现 NUL 即判二进制（UTF-16 / 图片 / 压缩包 / 可执行体的共同特征）。
// 不引图像插件、不判 MIME——发布包 imageformats 条目数因机器而异（ImageAttach.h 同款取舍）。
// 只读样本不读全文：判定成本恒定，且 NUL 在文件头部出现的概率足以拦住绝大多数二进制文件。
inline bool isBinarySample(const QByteArray &sample)
{
    return sample.contains('\0');
}

// 行切分（口径同 runReadFileIn 的 QTextStream 逐行读：末尾换行不产生空行）。
// 入参须已归一到 LF（LineEnding::toLf），否则 CRLF 文件每行尾都挂一个裸 '\r'。
inline QStringList splitLines(const QString &text)
{
    QStringList lines;
    int start = 0;
    const int size = text.size();
    for (int i = 0; i < size; ++i)
    {
        if (text.at(i) == QLatin1Char('\n'))
        {
            lines.append(text.mid(start, i - start));
            start = i + 1;
        }
    }
    if (start < size)
        lines.append(text.mid(start)); // 末段无换行：产出最后一行（与 readLine 口径一致）
    return lines;
}

// 单文件命中行号（不重叠、按序）；达 maxHitsPerFile 即停止扫描该文件。
inline QList<int> hitLines(const QString &text, const QRegularExpression &re, int maxHitsPerFile)
{
    const QStringList lines = splitLines(LineEnding::toLf(text));
    QList<int> hits;
    for (int i = 0; i < lines.size(); ++i)
    {
        if (re.match(lines.at(i)).hasMatch())
        {
            hits.append(i);
            if (hits.size() >= maxHitsPerFile)
                break;
        }
    }
    return hits;
}

// 单文件输出块（grep 形态）：命中行 `path:行号:正文`，上下文行 `path-行号-正文`，
// 相邻命中区间合并（共享上下文不重复输出行），区间之间以 `--` 分隔。
// 返回空串 = 该文件无命中（调用方不追加块）。
inline QString formatBlock(const QString &relPath, const QString &text,
                           const QRegularExpression &re, int contextLines,
                           int maxHitsPerFile, int *hitsOut)
{
    const QStringList lines = splitLines(LineEnding::toLf(text));
    QList<int> hits;
    for (int i = 0; i < lines.size(); ++i)
    {
        if (re.match(lines.at(i)).hasMatch())
        {
            hits.append(i);
            if (hits.size() >= maxHitsPerFile)
                break;
        }
    }
    if (hitsOut)
        *hitsOut = hits.size();
    if (hits.isEmpty())
        return QString();

    // 展开上下文并合并相邻/重叠区间：两个命中相隔 ≤ 2×context 时共享上下文，
    // 逐命中各输出一块会把同一行打印两次（grep 的合并语义，非装饰）
    QList<QPair<int, int>> groups; // 闭区间 [start,end]，0-based 行号
    for (int idx : hits)
    {
        const int s = qMax(0, idx - contextLines);
        const int e = qMin(lines.size() - 1, idx + contextLines);
        if (!groups.isEmpty() && groups.last().second + 1 >= s)
            groups.last().second = qMax(groups.last().second, e);
        else
            groups.append(qMakePair(s, e));
    }

    const QSet<int> hitSet(hits.begin(), hits.end());
    QStringList out;
    for (int g = 0; g < groups.size(); ++g)
    {
        if (g > 0)
            out.append(QStringLiteral("--"));
        for (int i = groups.at(g).first; i <= groups.at(g).second; ++i)
        {
            const QString sep = hitSet.contains(i) ? QStringLiteral(":") : QStringLiteral("-");
            out.append(relPath + sep + QString::number(i + 1) + sep + lines.at(i));
        }
    }
    return out.join(QLatin1Char('\n'));
}

// 全局输出装配：空命中给可判定「无命中」文本（回空串会被 isToolFailure 判成功、
// 模型读到空白以为搜到了东西——与 runGlobIn 的 "(no matches)" 同口径）；
// 命中上限与遍历上限各自一条截断说明，两者分开可见（窄化方向的建议不同）。
inline QString render(const QStringList &fileBlocks, bool hitCapReached, bool scanTruncated)
{
    QStringList shown = fileBlocks;
    if (shown.isEmpty())
        shown.append(QStringLiteral("(no matches)"));
    if (hitCapReached)
        shown.append(QStringLiteral("...(truncated: hit limit reached; narrow the pattern)"));
    if (scanTruncated)
        shown.append(QStringLiteral("...(truncated: scan limits reached; narrow the pattern)"));
    return shown.join(QLatin1Char('\n'));
}

} // namespace GrepSearch
