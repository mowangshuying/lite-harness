#pragma once

// EditMissHint.h —— edit_file **失配时**的定位判据单源（header-only，仅 QtCore，零 IO）。
//
// 抽头理由（同 ReadPaging / GrepSearch / EditCheckpoint / BashDenyList 先例）：判据长在
// `AgentLoopFileTools.cpp`（include `AgentLoop.h`，进不了 QtCore-only 测试目标），而定位、
// 投票、措辞全是纯函数，抽头后可直测——`tst_editmishint` 直接 include 生产头。
//
// 为什么需要它：`Error: text not found in <path>` 是本工具最高频的失败，而它把「重读文件、
// 自己找差异」的活全推回模型——一次失配 = 一次 read_file 往返 + 一轮上下文膨胀。参照
// opencode `edit.ts` 的 `missHint`：失配时直接回「文件里最接近的行」，下一轮就能改对。
//
// **归一化只进比较域，绝不进写回域**（本头的承重纪律）：`normalize`/`key` 只用来「找最像的
// 行」，不参与匹配替换——写回字节仍由 `LineEnding::replaceOnce`/`replaceAll` 决定。opencode
// 把同形字符归一同时用在匹配上，为此不得不为偏移映射另写二分查找（`countBefore`）；lite
// 刻意不跟（糟粕：归一化匹配会让「改的是哪段字节」不可判读）。见台账「不搬清单」。
//
// 与 opencode 的两处口径差异（有意）：
//   ① 行号自带口径——opencode 的 read 输出带行号，故其 hint 行号能直接对上；**lite 的
//      read_file 不带行号**，所以措辞必须明说「行号按文件计」，并接上分页协议给
//      `read_file offset=N` 的续读指引，否则行号是个无处对齐的悬空数字。
//   ② 不设「已授权 read」权限门——opencode 的 hint 会吐文件内容，故须先判读权限；lite 的
//      edit_file 能走到失配，前提就是它已把整个文件读进内存，权限门在此处恒真，照搬即死代码。

#include "AgentConstants.h"
#include "GrepSearch.h" // 行切分单源（与 read_file / grep 同口径：末尾换行不产空行），禁另立一份切分
#include "LineEnding.h" // splitLines 入参须先归一到 LF，否则 CRLF 文件每行尾挂一个裸 '\r'

#include <QChar>
#include <QHash>
#include <QString>
#include <QStringList>

namespace EditMissHint {

// 同形字符折叠：模型从 read 输出抄来的文本常在引号/破折号/空格上与文件原文不同码位
// （尤其中文工程里的全角与弯引号）。只折叠这几类，不做大小写、不做全角字母数字——
// 折叠面越宽，「最像」越接近「谁都不像」。
inline QChar foldChar(QChar c)
{
    switch (c.unicode()) {
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: // ‘ ’ ‚ ‛
        return QLatin1Char('\'');
    case 0x201C: case 0x201D: case 0x201E: case 0x201F: // “ ” „ ‟
        return QLatin1Char('"');
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: // ‐ ‑ ‒ –
    case 0x2014: case 0x2015: case 0x2212:              // — ― −
        return QLatin1Char('-');
    default:
        // NBSP / 窄空格族 / U+3000 一律按空格看待（QChar::isSpace 覆盖这些码位）。
        // 注意：这与 PasteText.h「U+3000 刻意保留」不冲突——那是输入框粘贴的写回域，
        // 本头只算比较域，不改文件一个字节。
        if (c.isSpace())
            return QLatin1Char(' ');
        return c;
    }
}

inline QString normalize(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (QChar c : text)
        out.append(foldChar(c));
    return out;
}

// 比较键：归一 + 连续空白压成单空格 + 去首尾空白。行尾空白在 read 输出里看不见，
// 模型抄不准它，故比较域必须对行尾空白不敏感。
inline QString key(const QString &line)
{
    const QString n = normalize(line);
    QString out;
    out.reserve(n.size());
    bool pendingSpace = false;
    for (QChar c : n) {
        if (c == QLatin1Char(' ')) {
            pendingSpace = !out.isEmpty();
            continue;
        }
        if (pendingSpace)
            out.append(QLatin1Char(' '));
        pendingSpace = false;
        out.append(c);
    }
    return out;
}

// 该行是否值得投票：必须含字母或数字。纯符号行（`}`、`);`、分隔线）与空行在源码里
// 海量重复，放进投票就是噪声主导。
inline bool distinct(const QString &line)
{
    for (QChar c : line)
        if (c.isLetterOrNumber())
            return true;
    return false;
}

// 投票推断 old_string 在文件里的起始行（0-based；-1 = 定不出来）。
// 每行 old_string 去文件里找同键行，在 `文件行号 - 行内序号` 上投票——投的正是
// 「old_string 从哪一行开始」。过半数一致才认（`votes * 2 >= wanted`），否则宁可不给提示：
// 猜错的定位比不提示更费轮次。
inline int voteStartLine(const QStringList &fileLines, const QStringList &oldLines, int *votesOut)
{
    QHash<QString, QList<int>> positions;
    for (int i = 0; i < fileLines.size(); ++i) {
        const QString k = key(fileLines.at(i));
        if (!distinct(k))
            continue;
        positions.insert(k, positions.value(k) + QList<int>{i});
    }

    QHash<int, int> votes;
    int wanted = 0;
    for (int offset = 0; offset < oldLines.size(); ++offset) {
        const QString k = key(oldLines.at(offset));
        if (!distinct(k))
            continue;
        ++wanted;
        for (int index : positions.value(k))
            votes[index - offset] = votes.value(index - offset) + 1;
    }

    int bestLine = -1;
    int bestVotes = 0;
    for (auto it = votes.cbegin(); it != votes.cend(); ++it) {
        // 平票取更小行号：QHash 遍历序随进程哈希种子逐次漂移，`>` 严格大于会让平票结果
        // 同一输入不同会话指向不同行；取小行号既确定，也更贴近「从文件头往下读」的上下文习惯。
        if (it.value() > bestVotes || (it.value() == bestVotes && it.key() < bestLine)) {
            bestVotes = it.value();
            bestLine = it.key();
        }
    }
    if (wanted == 0 || bestVotes * 2 < wanted || bestLine < 0 || bestLine >= fileLines.size()) {
        if (votesOut)
            *votesOut = 0;
        return -1;
    }
    if (votesOut)
        *votesOut = bestVotes;
    return bestLine;
}

// 「new_string 已在文件里」提示：重复编辑同一处是失配的第二大成因（上一轮其实已应用，
// 模型却以为没成）。太短的 new_string 满文件都是，提示它只会误导，故设长度门。
inline QString alreadyAppliedHint(const QString &source, const QString &newString,
                                  int minChars = AgentConst::kEditHintMinNewChars)
{
    // 长度门按 trim 后计（首尾空白不算内容）。
    if (key(newString).length() < minChars)
        return QString();
    // 包含判定用 normalize 而**不是** key：key 会折叠空白，那会让 `a b` 与 `ab` 互相
    // 认成已应用——空白差异就宣称「已应用」是假提示，模型会据此放弃一次本可成功的
    // 编辑，比不提示更费轮次。同形字符折叠保留（引号/破折号是抄写差异，空白不是）。
    // 比较域先归一 LF（调用方传原样文本）：normalize 把 `\r`、`\n` 各折成一个空格，CRLF 行尾
    // 变两个空格而 LF 的 new_string 只有一个，contains 恒假——CRLF 是本仓主导行尾，不归一则
    // 「已应用」提示在最常见环境下永不触发（同函数 closestLinesHint 的调用方已先 toLf）。
    if (!normalize(LineEnding::toLf(source)).contains(normalize(LineEnding::toLf(newString))))
        return QString();
    return QStringLiteral("new_string 已存在于该文件中——这次编辑很可能已经应用过了，"
                          "请先用 read_file 确认当前内容，不要重复编辑。");
}

// 最接近的行族（带行号，1-based）。只从第一个匹配行起展示到最后一个匹配行，
// 上限 kEditHintMaxLines 行——给多了等于把整个文件吐进上下文，也等于允许模型
// 用「补长的 old_string」套出匹配区之后的内容。
inline QString closestLinesHint(const QString &oldString, const QStringList &fileLines,
                                int maxLines = AgentConst::kEditHintMaxLines,
                                int maxLineChars = AgentConst::kEditHintMaxLineChars)
{
    const QStringList oldLines = GrepSearch::splitLines(LineEnding::toLf(oldString));
    if (oldLines.isEmpty())
        return QString();

    int votes = 0;
    const int start = voteStartLine(fileLines, oldLines, &votes);
    if (start < 0)
        return QString();

    // 展示区间 = 投票起点上 old_string 实际对得上的那些行（首现到末现），不越过 maxLines
    int first = -1;
    int last = -1;
    for (int offset = 0; offset < oldLines.size(); ++offset) {
        const int at = start + offset;
        if (at < 0 || at >= fileLines.size())
            continue;
        const QString want = key(oldLines.at(offset));
        if (want.isEmpty() || key(fileLines.at(at)) != want)
            continue;
        if (first < 0)
            first = at;
        last = at;
    }
    if (first < 0)
        return QString();

    const int from = first;
    const int to = qMin(last + 1, from + qMax(1, maxLines));

    QString out = QStringLiteral("文件中最接近的内容（行号按文件计，read_file 输出不带行号；"
                                 "要读该处用 read_file offset=%1）：\n").arg(from + 1);
    for (int i = from; i < to; ++i) {
        QString line = fileLines.at(i);
        if (line.length() > maxLineChars)
            line = line.left(maxLineChars) + QStringLiteral("…");
        out += QStringLiteral("%1: %2\n").arg(i + 1).arg(line);
    }
    out.chop(1); // 去尾部换行：调用方拼在错误串末尾，不留空行
    return out;
}

} // namespace EditMissHint
