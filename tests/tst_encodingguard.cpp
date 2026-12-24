// ============================================================================
// tst_encodingguard —— 文本编码合法性判据纯头（EncodingGuard.h）直测。
//
// 为什么判据在纯头：三面接线长在 runReadFileIn / runEditFileIn / runWriteFileIn
// （AgentLoopFileTools.cpp，include AgentLoop.h 进不了只链 Qt6::Core 的测试目标）——
// 同 ReadPaging.h / EditMissHint.h / LineEnding.h 的抽头先例。
//
// 三面行为分工（收敛前的不一致见头注）：edit 拒绝（破坏性）/ read 警告不拒绝（只读
// 无破坏但必须告知受损）/ write 拒绝覆盖（转码即越界）。本套件守判据本身 + 接线组钉
// 三面真的各就各位。
//
// **窗口截断防误判是本头的承重判据**：分页窗口与探测窗口都会在多字节字符中间截断，
// 尾部残留半个序列解码出伪 U+FFFD——不剥离会把「合法 UTF-8 文件 + 窗口边界截断」
// 误判为非 UTF-8（read 每页都挂警告、write 直接拒写，误判即功能性事故）。
//
// 字节字面量一律相邻分隔（"a" "\xE4"）：MSVC 的 \x 会吞后续所有十六进制位
// （error C7744，上批实测踩过，登记在台账）。
//
// 接线组沿 tst_readpaging / tst_editmishint 先例：读生产源码剥注释后断言。
// LITE_REPO_ROOT 编译期注入，缺失即诚实 skip。
// ============================================================================

#include "TestHarness.h"

#include "EncodingGuard.h"
#include "LineEnding.h"

#include <QByteArray>
#include <QFile>
#include <QString>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

// ---- ① 截断尾剥离：剥「窗口边界的半个序列」，不碰真非法 ----
void testStripTruncatedTail()
{
    check(EncodingGuard::stripTruncatedTail(QByteArray()).isEmpty(), "strip: 空输入 -> 空");
    check(EncodingGuard::stripTruncatedTail(QByteArray("abc")) == QByteArray("abc"),
          "strip: 纯 ASCII 尾不剥");
    // 完整序列不剥：三字节「中」与两字节 é
    check(EncodingGuard::stripTruncatedTail(QByteArray("a" "\xE4\xB8\xAD")) ==
              QByteArray("a" "\xE4\xB8\xAD"),
          "strip: 完整 3 字节序列尾不剥");
    check(EncodingGuard::stripTruncatedTail(QByteArray("a" "\xC3\xA9")) == QByteArray("a" "\xC3\xA9"),
          "strip: 完整 2 字节序列尾不剥");
    // 截断剥：前导在但续字节不足
    check(EncodingGuard::stripTruncatedTail(QByteArray("ab" "\xE4\xB8")) == QByteArray("ab"),
          "strip: 2 字节截断（3 字节序列的前 2）-> 剥截断序列、保留完整前缀 ab");
    check(EncodingGuard::stripTruncatedTail(QByteArray("ab" "\xE4")) == QByteArray("ab"),
          "strip: 1 字节裸前导 -> 剥掉");
    check(EncodingGuard::stripTruncatedTail(QByteArray("x" "\xF0\x9F")) == QByteArray("x"),
          "strip: 4 字节序列截到 2 -> 剥掉");
    // 结构性非法不在剥离层修，原样交往返判定
    check(EncodingGuard::stripTruncatedTail(QByteArray("ab" "\x80\x80\x80\x80")) ==
              QByteArray("ab" "\x80\x80\x80\x80"),
          "strip: 尾部 4 连续续字节（合法 UTF-8 不可能）-> 原样交往返");
    check(EncodingGuard::stripTruncatedTail(QByteArray("a" "\xF8\x80\x80")) ==
              QByteArray("a" "\xF8\x80\x80"),
          "strip: 非法前导 0xF8 -> 原样交往返（不越权修复）");
}

// ---- ② 窗口判定：防「合法文件 + 窗口边界截断」误判是承重用例 ----
void testIsWindowUtf8()
{
    check(EncodingGuard::isWindowUtf8(QByteArray("hello world")), "window: 纯 ASCII -> true");
    check(EncodingGuard::isWindowUtf8(QByteArray("hello " "\xE4\xB8\xAD\xE6\x96\x87")),
          "window: 合法多字节 -> true");
    check(EncodingGuard::isWindowUtf8(QByteArray("abc" "\xE4\xB8")),
          "window: 尾部截断剥后合法 -> true（防误判承重：不剥会把合法文件判非 UTF-8）");
    check(EncodingGuard::isWindowUtf8(LineEnding::bom() + QByteArray("x")),
          "window: BOM 剥离后合法 -> true（fromUtf8 吃 BOM，不先剥必误判）");
    check(!EncodingGuard::isWindowUtf8(QByteArray("ab" "\xFF" "cd")),
          "window: 中部真非法字节 -> false");
    // GBK「中文」= D6 D0 CE C4：每个字节单独看都像截断尾巴，剥不干净、往返必不等
    check(!EncodingGuard::isWindowUtf8(QByteArray("\xD6\xD0" "\xCE\xC4")), "window: GBK 双字节 -> false");
    check(!EncodingGuard::isWindowUtf8(QByteArray("ab" "\x80\x80\x80\x80")),
          "window: 4 连续续字节 -> false（剥离层不修，往返判）");
}

// ---- ③ 整文件判定：与窗口口径的关键差异——整文件以裸前导结尾就是非法（前导必有续字节） ----
void testIsWholeFileUtf8()
{
    check(EncodingGuard::isWholeFileUtf8(QByteArray()), "whole: 空文件 -> true");
    check(EncodingGuard::isWholeFileUtf8(QByteArray("plain text")), "whole: 纯 ASCII -> true");
    check(EncodingGuard::isWholeFileUtf8(LineEnding::bom() + QByteArray("int x;")),
          "whole: BOM 合法文件 -> true（edit 曾被误判的坑，判据统一后不可复发）");
    check(!EncodingGuard::isWholeFileUtf8(QByteArray("\xD6\xD0" "\xCE\xC4")),
          "whole: GBK -> false（写回会把非法字节永久替换为 U+FFFD）");
    check(!EncodingGuard::isWholeFileUtf8(QByteArray("ab" "\xE4")),
          "whole: 整文件以裸前导结尾 -> false（前导必有续字节，这与窗口口径刻意不同："
          "窗口尾部可能是截断，整文件尾部只能是真非法）");
    check(EncodingGuard::isWholeFileUtf8(QByteArray("a" "\xE4\xB8\xAD" "b")),
          "whole: 合法中文正文 -> true");
}

// ---- ④ 接线：三面各就各位，措辞族语义正确 ----
QString stripComments(const QString &src)
{
    QString out;
    out.reserve(src.size());
    bool inLine = false;
    bool inBlock = false;
    for (int i = 0; i < src.size(); ++i) {
        const QChar c = src.at(i);
        const QChar n = i + 1 < src.size() ? src.at(i + 1) : QChar();
        if (inLine) {
            if (c == QLatin1Char('\n'))
                inLine = false;
            continue;
        }
        if (inBlock) {
            if (c == QLatin1Char('*') && n == QLatin1Char('/')) {
                inBlock = false;
                ++i;
            }
            continue;
        }
        if (c == QLatin1Char('/') && n == QLatin1Char('/')) {
            inLine = true;
            ++i;
            continue;
        }
        if (c == QLatin1Char('/') && n == QLatin1Char('*')) {
            inBlock = true;
            ++i;
            continue;
        }
        out.append(c);
    }
    return out;
}

void testWiring()
{
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty()) {
        TestHarness::skip("encodingguard: LITE_REPO_ROOT not injected, wiring group skipped\n");
        return;
    }
    QFile f(root + QStringLiteral("/src/AgentLoopFileTools.cpp"));
    if (!f.open(QIODevice::ReadOnly)) {
        TestHarness::skip("encodingguard: cannot open AgentLoopFileTools.cpp\n");
        return;
    }
    const QString src = stripComments(QString::fromUtf8(f.readAll()));

    check(src.contains(QStringLiteral("EncodingGuard::isWholeFileUtf8")),
          "wiring: 整文件判定被调用（edit 校验 / read 小文件）");
    check(src.contains(QStringLiteral("EncodingGuard::isWindowUtf8")),
          "wiring: 窗口判定被调用（read 大文件窗口 / write 头部采样）");
    check(!src.contains(QStringLiteral("text.toUtf8() != body")),
          "wiring: edit 不再内联往返比较（判据已收敛单源，双写源会静默失配）");

    // 三面分工：write 拒绝走 Error: 前缀（isToolFailure 判据），read 警告**不含** Error:
    // （警告不是失败，折叠成失败会让 isToolFailure 把可读内容当工具错误处理）
    const int writeReject = src.indexOf(QStringLiteral("按头部 %2 字节采样判定"));
    check(writeReject >= 0, "wiring: write 编码拒绝存在");
    const int rejectPrefix = src.lastIndexOf(QStringLiteral("Error: "), writeReject);
    check(rejectPrefix >= 0 && writeReject - rejectPrefix < 400,
          "wiring: write 拒绝串带 Error: 前缀");
    const int readWarn = src.indexOf(QStringLiteral("乱码处显示为 U+FFFD"));
    check(readWarn >= 0, "wiring: read 非 UTF-8 警告存在");
    const QString warnSeg = src.mid(qMax(0, readWarn - 300), 460);
    check(!warnSeg.contains(QStringLiteral("Error: ")),
          "wiring: read 警告串不含 Error: 前缀（警告 != 失败）");

    // 编码拒绝先于快照：拒绝路径不落快照（白占 kCheckpointMaxPerFile 额度，同 edit 纪律）
    const int guardCall = src.indexOf(QStringLiteral("isWindowUtf8(headBytes)"));
    const int snapshot = src.indexOf(QStringLiteral("saveSnapshot(checkpointDir, abs, orig"));
    check(guardCall >= 0 && snapshot >= 0 && guardCall < snapshot,
          "wiring: write 编码判定先于快照（拒绝路径零副作用）");
}

} // namespace

int tst_encodingguard()
{
    const int before = TestHarness::failCount();
    testStripTruncatedTail();
    testIsWindowUtf8();
    testIsWholeFileUtf8();
    testWiring();
    return TestHarness::failCount() - before;
}
