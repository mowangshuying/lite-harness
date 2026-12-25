#pragma once

// read_file 分页判据单源（header-only、纯 QtCore、零 IO，纪律同 GrepSearch.h / EditCheckpoint.h）：
// 窗口算术 / 超长行摘录 / 截断措辞。IO 侧（AgentLoopFileTools.cpp::runReadFileIn）只做
// 「读字节、切行、交判据」，一切「读哪几行、怎么标注」的决策在本头——AgentLoop 家族带 Q_OBJECT
// 与 QOpenAi 依赖进不了只链 Qt6::Core 的测试目标，判据不外提就等于零直测。
//
// 参照 opencode read-filesystem.ts 的分页协议（offset/limit/next、超长行摘录、NUL 二进制拒读），
// 三处有意偏差（成因见台账）：
//  ① lite 保留读入上限 kReadFileMaxBytes 与扫描预算 kReadFileScanMaxBytes——opencode 有流式
//     分块与线程模型，lite 零线程同步读必须封顶，否则深 offset 定位把主线程冻住；
//  ② 无媒体分支——图片走附件通道（ImageAttach.h），不在 read_file 里塞 base64；
//  ③ next 指针写进中文说明串而非结构化字段——工具输出是字符串（B1 折叠纪律），
//     措辞必须可操作：模型照着 offset=N 续读即可，不需要自己数行。

#include "AgentConstants.h"

#include <QString>
#include <QtGlobal>

namespace ReadPaging {

// limit 归一：缺省/非正 → kReadFileMaxLines；超界钳到 kReadFileMaxLines
// （opencode Math.min(page.limit || MAX_READ_LINES, MAX_READ_LINES) 同款）。
inline int clampLimit(int requested)
{
    if (requested <= 0 || requested > AgentConst::kReadFileMaxLines)
        return AgentConst::kReadFileMaxLines;
    return requested;
}

// 行窗口（1-based 闭区间 [firstLine, firstLine+lineCount-1]）。
// offset 语义（opencode PageInput 同款）：0/缺省 = 从头；正 = 1-based 起始行；
// 负 = 从尾部倒数（-100 → 最后 100 行起）；正 offset 越界不报错，回交尾部一页并置 pastEnd。
struct Window {
    int firstLine = 1;
    int lineCount = 0;
    bool pastEnd = false;
};

inline Window resolveWindow(qint64 offset, int limit, int totalLines)
{
    Window w;
    if (totalLines <= 0)
        return w; // 空文件：零行窗口（调用方交 "(no output)" 兜底）
    if (offset < 0) {
        const qint64 back = -offset;
        w.firstLine = int(qMax<qint64>(1, totalLines - back + 1));
    } else if (offset > totalLines) {
        w.pastEnd = true;
        w.firstLine = qMax(1, totalLines - limit + 1);
    } else if (offset > 0) {
        w.firstLine = int(offset);
    }
    w.lineCount = qMin(limit, totalLines - w.firstLine + 1);
    return w;
}

// 超长行摘录（opencode EXCERPT_CHARS 语义）：单行超过 excerptChars 只留头部 + 行内标注。
// 一行 minified JS 就能吃满整页预算，摘录把「一行毁一页」降为「一行占一行」。
inline QString clipOversizedLine(const QString &line, int lineNo, int excerptChars)
{
    if (line.size() <= excerptChars)
        return line;
    return line.left(excerptChars)
        + QStringLiteral("… [第 %1 行超长：共 %2 字符，仅显示前 %3 字符]")
              .arg(lineNo)
              .arg(line.size())
              .arg(excerptChars);
}

// ---- 截断措辞单源（全部后置追加在 truncateOutput 之后：先拼进正文会被 50000 字符
// 展示线吃掉，警告必须可见——同旧字节警告的纪律）----

// 小文件路径：剩余行数已知，next 指针给出确切续读行。
inline QString moreLinesNote(int remaining, qint64 nextOffset)
{
    return QStringLiteral("\n... (还有 %1 行未显示，续读用 offset=%2)").arg(remaining).arg(nextOffset);
}

// 大文件路径：剩余行数未知（没扫全文），只给 next 指针。
inline QString byteCapNote(qint64 maxBytes, qint64 nextOffset)
{
    return QStringLiteral("\n[警告：文件超过 %1 字节，仅读取窗口；续读用 offset=%2]")
        .arg(maxBytes)
        .arg(nextOffset);
}

// 大文件路径的「本页已满」：窗口里还有完整行但 limit 用尽——剩余总数未知，
// 不谎报「还有 N 行」（那是小文件路径才有的精确数），只给 next 指针。
inline QString limitNote(qint64 nextOffset)
{
    return QStringLiteral("\n... [本页已满，续读用 offset=%1]").arg(nextOffset);
}

// 正 offset 越界：已回交尾部一页，如实说明（opencode "offset past the end" 同款语义）。
inline QString pastEndNote(qint64 requested, qint64 totalLines)
{
    return QStringLiteral("\n[offset %1 超过文件末尾（共 %2 行），已回交尾部]").arg(requested).arg(totalLines);
}

// 扫描预算耗尽仍未到达 offset：折叠为失败串（"Error:" 前缀是 isToolFailure 判据），
// 并给出可操作出路——grep 定位比盲扫便宜。
inline QString scanBudgetNote(qint64 budget, qint64 offset)
{
    return QStringLiteral("Error: 扫描超过 %1 字节仍未到达 offset=%2，请先用 grep 定位行号")
        .arg(budget)
        .arg(offset);
}

// 二进制拒读（opencode BinaryFileError 同款）：NUL 嗅探判据在 GrepSearch::isBinarySample。
inline QString binaryNote(const QString &path)
{
    return QStringLiteral("Error: 二进制文件不可读: %1").arg(path);
}

// ---- 字符预算裁窗 ----
// 展示层 truncateOutput 按 kOutputCharLimit 硬切且无标记，与分页协议脱节：2000 行 × 66 字符
// 的窗口会被砍到 893 行，而 note 按 2000 行算——第 894~2000 行要么静默消失（窗口=全文时零
// 提示），要么被 next 指针跳过（next=2001）。裁窗在**超长行摘录之后**按行累加（每行计
// length+1 换行），取不超过预算的最大前缀，next 指针由裁后行数算——展示内容与续读指针恒衔接。
// 至少保留 1 行：首行本身超预算的情形已由 clipOversizedLine 摘录兜底，返回 0 行等于交白页。
inline int fitLinesToCharBudget(const QStringList &lines, int charBudget)
{
    qsizetype used = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const qsizetype need = lines.at(i).size() + 1;
        if (i > 0 && used + need > charBudget)
            return i;
        used += need;
    }
    return lines.size();
}

// 预算裁窗的「本页已满」：剩余行数按路径可能已知也可能未知，统一只给 next 指针。
inline QString charBudgetNote(qint64 nextOffset)
{
    return QStringLiteral("\n... [本页已达字符预算，续读用 offset=%1]").arg(nextOffset);
}

} // namespace ReadPaging
