#pragma once

// EncodingGuard.h —— 文本文件编码合法性判据单源（header-only，仅 QtCore，零 IO）。
//
// 为什么需要它（三处行为不一致的收敛，缺陷审查批发现）：
//   `edit_file` 早有 UTF-8 往返守卫（GBK 文件拒绝编辑，防 fromUtf8 的 U+FFFD 在写回时
//   永久毁文件），但 `read_file` 无守卫（非 UTF-8 文件交一串 U+FFFD 乱码，模型不知道
//   自己看到的是受损文本），`write_file` 更会静默转码（覆盖 GBK 文件落盘变 UTF-8——
//   用户磁盘上的文件被静默改变编码，属越界修改，同 LineEnding.h 里「覆盖写顺手删掉
//   BOM 属越界修改」同款哲学）。三面收敛后的分工：
//     edit  → 拒绝（写回是破坏性操作，宁拒不毁）
//     read  → 警告不拒绝（只读无破坏，但模型必须知道内容受损，不得引用乱码）
//     write → 拒绝覆盖（转码即越界；出路 = bash 转码或删除重建）
//   措辞留各消费点内联（与 edit 其余错误串同风格），本头只管**判定**。
//
// 往返判定口径（单源）：`QString::fromUtf8(bytes).toUtf8() == bytes`。非法字节解码成
// U+FFFD 后写回不再是原字节 → 不等 → 判非 UTF-8。Qt6 解码遵循 WHATWG-4：非法序列
// 产一个 U+FFFD 并继续，故「中部一个坏字节」也能被往返抓到。**BOM 必须先剥**：
// fromUtf8 会吃掉前导 BOM，不剥则带 BOM 的合法文件被判非 UTF-8（edit 曾踩的坑，
// 在这里统一处理，消费点无需各自关心）。
//
// 窗口截断坑（read 分页窗口 / write 头部采样特有）：窗口会在**多字节字符中间**截断，
// 尾部残留半个序列解码出伪 U+FFFD——不剥离会把「合法 UTF-8 文件 + 窗口边界截断」
// 误判为非 UTF-8。`stripTruncatedTail` 负责剥：从尾部回找前导字节，不足所需续字节
// 数即剥（UTF-8 序列最长 4 字节，回看上限 3）。整文件路径永不截断，不走剥离。

#include "LineEnding.h" // BOM 判定单源（bom()/hasBom()）：编码标注与编码合法性同域相邻

#include <QByteArray>
#include <QString>

namespace EncodingGuard {

// 剥离窗口尾部不完整的 UTF-8 序列。空输入原样返回；末尾连续 4 个续字节在合法 UTF-8
// 里结构上不可能（最长序列 4 字节且必有前导）——原样返回交给往返判定，不越权「修复」。
inline QByteArray stripTruncatedTail(const QByteArray &bytes)
{
    int lead = -1;
    const int n = bytes.size();
    for (int back = 0; back < 4 && n - 1 - back >= 0; ++back) {
        const uchar b = uchar(bytes.at(n - 1 - back));
        if ((b & 0xC0) != 0x80) {
            lead = n - 1 - back;
            break;
        }
    }
    if (lead < 0)
        return bytes;
    const uchar b = uchar(bytes.at(lead));
    int need = 0; // 该前导字节要求的序列总长
    if ((b & 0x80) == 0)
        need = 1; // ASCII
    else if ((b & 0xE0) == 0xC0)
        need = 2;
    else if ((b & 0xF0) == 0xE0)
        need = 3;
    else if ((b & 0xF8) == 0xF0)
        need = 4;
    else
        return bytes; // 非法前导（0xF8+）——真非法字节，交给往返判定，不在剥离层修
    if (n - lead < need)
        return bytes.left(lead); // 序列不完整 = 窗口边界截断，剥掉防伪 U+FFFD 干扰判定
    return bytes;
}

// 整文件/整读场景（edit_file 校验、read_file 小文件路径）：BOM 剥离 + 往返判定。
// 整文件以裸前导字节结尾就是非法（前导必有续字节），**不**做尾部剥离。
inline bool isWholeFileUtf8(const QByteArray &raw)
{
    const QByteArray body = LineEnding::hasBom(raw) ? raw.mid(LineEnding::bom().size()) : raw;
    return QString::fromUtf8(body).toUtf8() == body;
}

// 窗口/头部采样场景（read_file 大文件分页窗口、write_file 行尾探测样本）：
// 先剥 BOM，再剥尾部截断序列（防窗口边界伪 U+FFFD），再往返判定。
inline bool isWindowUtf8(const QByteArray &raw)
{
    const QByteArray body = LineEnding::hasBom(raw) ? raw.mid(LineEnding::bom().size()) : raw;
    const QByteArray whole = stripTruncatedTail(body);
    return QString::fromUtf8(whole).toUtf8() == whole;
}

} // namespace EncodingGuard
