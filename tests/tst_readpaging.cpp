// ============================================================================
// tst_readpaging —— read_file 分页判据纯头（ReadPaging.h）直测。
//
// 为什么判据在纯头：runReadFileIn 长在 AgentLoopFileTools.cpp，include AgentLoop.h
// （moc + QOpenAi 链 Qt6::Network）进不了只链 Qt6::Core 的测试目标——同 GrepSearch.h /
// EditCheckpoint.h 的抽头先例。「读哪几行、怎么标注」全是纯函数，IO 侧只交字节。
//
// 参照 opencode read-filesystem.ts 的分页协议（offset/limit/next、超长行摘录、
// NUL 二进制拒读），lite 三处有意偏差登记在 ReadPaging.h 头注与台账。
//
// 接线组沿 tst_bubbleledger / tst_slashcommands 先例：读生产源码剥注释后断言
// （IO 侧进不了测试 TU，但「判据有没有被真的调用」必须钉——判据全对却没人调，
// 模型看到的还是旧行为）。LITE_REPO_ROOT 编译期注入，缺失即诚实 skip。
// ============================================================================

#include "TestHarness.h"

#include "ReadPaging.h"

#include <QByteArray>
#include <QFile>
#include <QString>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

// 剥注释（同 tst_bubbleledger 的纪律）：本批在 runReadFileIn 里留了长注释解释
// 分页取舍，注释里复述了 GrepSearch::isBinarySample 等字面串——不剥注释，
// 接线断言会被注释自证命中。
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

// 取 runReadFileIn 函数体（从签名到下一个顶层 QString AgentLoop:: 定义前）。
QString functionBody(const QString &code, const QString &signature)
{
    const int start = code.indexOf(signature);
    if (start < 0)
        return QString();
    const int next = code.indexOf(QStringLiteral("\nQString AgentLoop::"), start + signature.size());
    return next < 0 ? code.mid(start) : code.mid(start, next - start);
}

void testClampLimit()
{
    // limit 归一（opencode Math.min(page.limit || MAX_READ_LINES, MAX_READ_LINES) 同款）
    check(ReadPaging::clampLimit(0) == AgentConst::kReadFileMaxLines, "clamp: 缺省 0 → 2000");
    check(ReadPaging::clampLimit(-7) == AgentConst::kReadFileMaxLines, "clamp: 负数 → 2000");
    check(ReadPaging::clampLimit(AgentConst::kReadFileMaxLines) == AgentConst::kReadFileMaxLines,
          "clamp: 恰 2000 不动");
    check(ReadPaging::clampLimit(AgentConst::kReadFileMaxLines + 1) == AgentConst::kReadFileMaxLines,
          "clamp: 2001 → 2000（封顶）");
    check(ReadPaging::clampLimit(10) == 10, "clamp: 10 原样");
    check(ReadPaging::clampLimit(1) == 1, "clamp: 1 原样");
}

void testResolveWindow()
{
    // 缺省从头
    ReadPaging::Window w = ReadPaging::resolveWindow(0, 2000, 5);
    check(w.firstLine == 1 && w.lineCount == 5 && !w.pastEnd, "window: offset 0 → 全 5 行");
    w = ReadPaging::resolveWindow(0, 3, 5);
    check(w.firstLine == 1 && w.lineCount == 3, "window: limit 3 → 前 3 行");
    // 正 offset
    w = ReadPaging::resolveWindow(3, 3, 10);
    check(w.firstLine == 3 && w.lineCount == 3, "window: offset 3 limit 3");
    w = ReadPaging::resolveWindow(9, 3, 10);
    check(w.firstLine == 9 && w.lineCount == 2, "window: 尾部不足 limit 按实数收");
    w = ReadPaging::resolveWindow(10, 3, 10);
    check(w.firstLine == 10 && w.lineCount == 1, "window: offset 恰等总行数");
    // 正 offset 越界 → 回交尾部一页（opencode past-end 语义）
    w = ReadPaging::resolveWindow(11, 3, 10);
    check(w.pastEnd && w.firstLine == 8 && w.lineCount == 3, "window: 越界回交尾 3 行");
    w = ReadPaging::resolveWindow(11, 20, 10);
    check(w.pastEnd && w.firstLine == 1 && w.lineCount == 10, "window: 越界且 limit>总行 → 全文");
    // 负 offset = 从尾部倒数
    w = ReadPaging::resolveWindow(-4, 10, 10);
    check(w.firstLine == 7 && w.lineCount == 4, "window: offset -4 → 第 7 行起 4 行");
    w = ReadPaging::resolveWindow(-50, 10, 10);
    check(w.firstLine == 1 && w.lineCount == 10, "window: 负越界钳到第 1 行");
    w = ReadPaging::resolveWindow(-4, 2, 10);
    check(w.firstLine == 7 && w.lineCount == 2, "window: 负 offset 仍受 limit 钳");
    // 空文件
    w = ReadPaging::resolveWindow(0, 2000, 0);
    check(w.firstLine == 1 && w.lineCount == 0, "window: 空文件零行");
    w = ReadPaging::resolveWindow(5, 3, 0);
    check(w.lineCount == 0, "window: 空文件带 offset 仍零行");
}

void testClipOversized()
{
    const int ex = AgentConst::kReadLineExcerptChars;
    const QString shortLine = QStringLiteral("hello");
    check(ReadPaging::clipOversizedLine(shortLine, 1, ex) == shortLine, "clip: 短行原样");
    const QString exact(ex, QLatin1Char('x'));
    check(ReadPaging::clipOversizedLine(exact, 1, ex) == exact, "clip: 恰等上限不摘录（边界 > 非 >=）");
    const QString longLine(ex + 1, QLatin1Char('y'));
    const QString clipped = ReadPaging::clipOversizedLine(longLine, 42, ex);
    check(clipped.startsWith(QString(ex, QLatin1Char('y'))), "clip: 保留恰 ex 个头部字符");
    check(clipped.contains(QStringLiteral("第 42 行超长")), "clip: 标注带行号");
    check(clipped.contains(QString::number(longLine.size())), "clip: 标注带全长");
}

void testNotes()
{
    // 措辞单源：next 指针必须可操作（模型照着 offset=N 续读，不需要自己数行）
    const QString more = ReadPaging::moreLinesNote(7, 8);
    check(more.contains(QStringLiteral("offset=8")) && more.contains(QStringLiteral("7")),
          "note: moreLines 带剩余数与 next");
    check(ReadPaging::byteCapNote(200000, 2001).contains(QStringLiteral("offset=2001")),
          "note: byteCap 带 next");
    check(ReadPaging::limitNote(2001).contains(QStringLiteral("offset=2001")), "note: limit 带 next");
    const QString past = ReadPaging::pastEndNote(999999, 120);
    check(past.contains(QStringLiteral("999999")) && past.contains(QStringLiteral("120")),
          "note: pastEnd 如实报请求与总行数");
    check(ReadPaging::scanBudgetNote(8000000, 500000).startsWith(QStringLiteral("Error:")),
          "note: 扫描预算折叠为 Error: 前缀（isToolFailure 判据）");
    check(ReadPaging::binaryNote(QStringLiteral("a.bin")).startsWith(QStringLiteral("Error:")),
          "note: 二进制折叠为 Error: 前缀");
    check(ReadPaging::binaryNote(QStringLiteral("a.bin")).contains(QStringLiteral("a.bin")),
          "note: 二进制点名路径");
}

void testWiring()
{
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty()) {
        TestHarness::skip("readpaging wiring: SKIP (LITE_REPO_ROOT not injected)\n");
        return;
    }
    QFile f(root + QLatin1Char('/') + QStringLiteral("src/AgentLoopFileTools.cpp"));
    if (!f.open(QIODevice::ReadOnly)) {
        TestHarness::skip("readpaging wiring: SKIP (AgentLoopFileTools.cpp unreadable)\n");
        return;
    }
    const QString code = stripComments(QString::fromUtf8(f.readAll()));
    f.close();

    const QString body = functionBody(code, QStringLiteral("QString AgentLoop::runReadFileIn"));
    check(!body.isEmpty(), "wiring: runReadFileIn 函数体可定位");
    check(body.contains(QStringLiteral("GrepSearch::isBinarySample")),
          "wiring: 二进制嗅探调用单源判据");
    check(body.contains(QStringLiteral("ReadPaging::binaryNote")), "wiring: 拒读走措辞单源");
    check(body.contains(QStringLiteral("ReadPaging::clampLimit")), "wiring: limit 走归一单源");
    check(body.contains(QStringLiteral("ReadPaging::resolveWindow")), "wiring: 小文件窗口走纯判据");
    check(body.contains(QStringLiteral("seekLineStart")), "wiring: 大文件按行定位");
    check(body.contains(QStringLiteral("ReadPaging::clipOversizedLine")), "wiring: 超长行摘录接线");
    check(body.contains(QStringLiteral("ReadPaging::fitLinesToCharBudget"))
              && body.indexOf(QStringLiteral("ReadPaging::fitLinesToCharBudget"))
                  > body.indexOf(QStringLiteral("ReadPaging::clipOversizedLine"))
              && body.contains(QStringLiteral("ReadPaging::charBudgetNote")),
          "wiring: 字符预算裁窗接线，且在超长行摘录之后、裁后重算 next");
    check(body.contains(QStringLiteral("ReadPaging::limitNote"))
              && body.contains(QStringLiteral("ReadPaging::byteCapNote")),
          "wiring: 两类截断措辞各就各位");
    check(!body.contains(QStringLiteral("QTextStream")),
          "wiring: 旧 QTextStream 切行已让位给 splitLines 单源");

    // schema 两面都必须暴露 offset（队友与宿主共用 handler，能力必须同步开放）
    QFile sf(root + QLatin1Char('/') + QStringLiteral("src/ToolSchema.h"));
    QFile tf(root + QLatin1Char('/') + QStringLiteral("src/AgentTeamTools.h"));
    const bool sok = sf.open(QIODevice::ReadOnly);
    const bool tok = tf.open(QIODevice::ReadOnly);
    check(sok && tok, "wiring: 两张 schema 可读");
    if (sok && tok) {
        const QString schema = QString::fromUtf8(sf.readAll());
        const QString team = QString::fromUtf8(tf.readAll());
        const int at = schema.indexOf(QStringLiteral("ToolNames::READ_FILE"));
        check(at >= 0 && schema.mid(at, 900).contains(QStringLiteral("offset")),
              "wiring: 主表 read_file 暴露 offset");
        const int tat = team.indexOf(QStringLiteral("\"read_file\""));
        check(tat >= 0 && team.mid(tat, 700).contains(QStringLiteral("offset")),
              "wiring: 队友表 read_file 暴露 offset");
    }
}

// 字符预算裁窗：按行累加（每行 +1 换行）取不超过预算的最大前缀；至少 1 行；note 带 next 指针。
void testCharBudgetFit()
{
    check(ReadPaging::fitLinesToCharBudget({}, 100) == 0, "budget: empty window fits zero lines");
    QStringList ten;
    for (int i = 0; i < 10; ++i)
        ten.append(QString(10, QLatin1Char('x')));
    check(ReadPaging::fitLinesToCharBudget(ten, 35) == 3, "budget: 11 chars/line, 35 -> 3 lines");
    check(ReadPaging::fitLinesToCharBudget(ten, 33) == 3, "budget: exact fit counts (33 -> 3)");
    check(ReadPaging::fitLinesToCharBudget(ten, 32) == 2, "budget: one short of exact fit (32 -> 2)");
    check(ReadPaging::fitLinesToCharBudget(ten, 44) == 4, "budget: 44 -> 4 lines");
    check(ReadPaging::fitLinesToCharBudget(ten, 1000) == 10, "budget: everything fits");
    check(ReadPaging::fitLinesToCharBudget(ten, 0) == 1, "budget: zero budget still keeps the first line");
    check(ReadPaging::fitLinesToCharBudget(QStringList{QString(500, QLatin1Char('y'))}, 10) == 1,
          "budget: oversized first line is kept (excerpt handles it)");
    // 组合承诺：裁窗后 join 的长度 ≤ 预算（首行超预算的例外除外）
    const int fit = ReadPaging::fitLinesToCharBudget(ten, 35);
    check(ten.mid(0, fit).join(QLatin1Char('\n')).size() <= 35, "budget: joined prefix within budget");
    const QString note = ReadPaging::charBudgetNote(894);
    check(note.startsWith(QLatin1Char('\n')) && note.contains(QStringLiteral("offset=894")),
          "budget: note is appended after the body and carries the next pointer");
    // 与 limit/byteCap 两族措辞互不含混：预算说明不得谎报剩余行数
    check(!note.contains(QStringLiteral("还有")), "budget: note does not claim a remaining line count");
}

} // namespace

int tst_readpaging()
{
    const int before = TestHarness::failCount();
    testClampLimit();
    testResolveWindow();
    testClipOversized();
    testCharBudgetFit();
    testNotes();
    testWiring();
    return TestHarness::failCount() - before;
}
