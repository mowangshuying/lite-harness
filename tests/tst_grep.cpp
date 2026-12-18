// tst_grep.cpp —— 内容检索判据单源直测（src/GrepSearch.h，header-only 零 CMake 改动即入 ctest，
// 仿 tst_webrules / tst_memoryrules / tst_bashrunner 先例）。
//
// 抽头动机：grep 的执行体长在 AgentLoopFileTools.cpp（include AgentLoop.h，链 Qt6::Network +
// QObject 世界），按「仅允许 QtCore-only 引擎进测试清单」的硬纪律进不了 ctest。而 grep 的承重
// 判据——glob 模式转正则、二进制嗅探、行切分口径、命中与上下文的装配——全是纯函数。
//
// 为什么必须测：globToRegex 自 runGlobIn 迁入本头后成为 glob 与 grep **共用**的翻译口，
// 它一旦漂移，用户看到的是「glob 列得出的文件 grep 匹配不到」——两个工具互相打脸，
// 而编译与既有测试全绿。上下文的合并规则（相邻命中共享上下文）是 grep 的语义本体，
// 逐命中各出一块会把同一行打印两次，这条只能靠断言钉。
//
// 零夹具恒跑：遍历与沙箱围栏归 runGrepIn（本套件刻意不碰盘），判据全为纯函数。

#include "TestHarness.h"

#include "GrepSearch.h"

#include <QByteArray>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace {

using TestHarness::check;

} // namespace

int tst_grep()
{
    const int before = TestHarness::failCount();

    // ---- ① glob 模式转正则（自 runGlobIn 迁入，glob 与 grep 共用同一翻译口）----
    const QRegularExpression star = GrepSearch::globToRegex(QStringLiteral("*.cpp"));
    check(star.match(QStringLiteral("main.cpp")).hasMatch(), "glob: *.cpp matches main.cpp");
    check(!star.match(QStringLiteral("src/main.cpp")).hasMatch(),
          "glob: single star does not cross a slash");
    const QRegularExpression dd = GrepSearch::globToRegex(QStringLiteral("**/*.cpp"));
    check(dd.match(QStringLiteral("src/deep/main.cpp")).hasMatch(), "glob: ** matches deep path");
    check(dd.match(QStringLiteral("main.cpp")).hasMatch(), "glob: **/ allows zero levels");
    const QRegularExpression q = GrepSearch::globToRegex(QStringLiteral("a?c"));
    check(q.match(QStringLiteral("abc")).hasMatch(), "glob: ? matches one char");
    check(!q.match(QStringLiteral("a/c")).hasMatch(), "glob: ? does not match a slash");
    check(GrepSearch::globToRegex(QStringLiteral("A.C")).match(QStringLiteral("a.c")).hasMatch(),
          "glob: case-insensitive (Windows filesystem is)");
    check(!GrepSearch::globToRegex(QStringLiteral("a.c")).match(QStringLiteral("axc")).hasMatch(),
          "glob: literal dot does NOT match an arbitrary char (escaped, not a raw regex)");

    // ---- ② 二进制嗅探（NUL 判据，不引图像插件、不判 MIME）----
    check(GrepSearch::isBinarySample(QByteArray("a\0b", 3)), "binary: NUL in sample is binary");
    check(!GrepSearch::isBinarySample(QByteArray("plain text")), "binary: plain text is not binary");
    check(!GrepSearch::isBinarySample(QByteArray()), "binary: empty sample is not binary");

    // ---- ③ 行切分（末尾换行不产生空行，与 read_file 的 QTextStream 逐行读同口径）----
    check(GrepSearch::splitLines(QStringLiteral("a\nb"))
              == QStringList{QStringLiteral("a"), QStringLiteral("b")},
          "split: two lines");
    check(GrepSearch::splitLines(QStringLiteral("a\nb\n"))
              == QStringList{QStringLiteral("a"), QStringLiteral("b")},
          "split: trailing newline produces no empty line");
    check(GrepSearch::splitLines(QStringLiteral("a")) == QStringList{QStringLiteral("a")},
          "split: single line without newline");
    check(GrepSearch::splitLines(QStringLiteral("")).isEmpty(), "split: empty text yields no lines");

    // ---- ④ formatBlock：命中行 `path:行:正文`，上下文行 `path-行-正文` ----
    const QString text = QStringLiteral("l1\nl2\nl3\nl4\nl5");
    int hits = 0;
    const QString block = GrepSearch::formatBlock(QStringLiteral("a.txt"), text,
                                                  QRegularExpression(QStringLiteral("l3")), 1, 50, &hits);
    check(hits == 1, "block: one hit counted");
    // grep 的形态本体：命中行 `path:行:正文`（两个冒号），上下文行 `path-行-正文`（两个连字符）。
    // 期望值按 grep 逐字写、不是按实现写——这条钉的是「输出像 grep」：若实现把命中行写成
    // `path:行-正文`（混用分隔符），用户/模型读到的就是非标准形态，且与上下文行无法区分。
    check(block == QStringLiteral("a.txt-2-l2\na.txt:3:l3\na.txt-4-l4"),
          "block: context on both sides, hit line uses the grep form path:line:content");

    int h0 = 0;
    const QString none = GrepSearch::formatBlock(QStringLiteral("a.txt"), text,
                                                 QRegularExpression(QStringLiteral("zzz")), 1, 50, &h0);
    check(none.isEmpty() && h0 == 0, "block: no match yields empty block and zero hits");

    int h1 = 0;
    check(GrepSearch::formatBlock(QStringLiteral("a.txt"), text,
                                  QRegularExpression(QStringLiteral("l3")), 0, 50, &h1)
              == QStringLiteral("a.txt:3:l3"),
          "block: context 0 emits the hit line only");

    // 相邻命中**合并**：共享上下文不重复输出行、区间之间不插分隔符（grep 语义本体）
    int h2 = 0;
    const QString merged = GrepSearch::formatBlock(QStringLiteral("a.txt"),
                                                   QStringLiteral("l1\nl2\nl3\nl4"),
                                                   QRegularExpression(QStringLiteral("l[23]")), 1, 50, &h2);
    check(h2 == 2, "block: two hits counted");
    check(merged == QStringLiteral("a.txt-1-l1\na.txt:2:l2\na.txt:3:l3\na.txt-4-l4"),
          "block: adjacent hits merge with no duplicated line and no separator");

    // 远距命中之间插 `--`（上下文不覆盖到对方，必须分段）
    int h3 = 0;
    const QString far = GrepSearch::formatBlock(QStringLiteral("a.txt"),
                                                QStringLiteral("l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8"),
                                                QRegularExpression(QStringLiteral("l2|l7")), 1, 50, &h3);
    check(far.contains(QStringLiteral("--")), "block: far-apart hits separated by --");

    // 上下文越界钳到文件首/末行（不产出负行号、不产出空行）
    int h4 = 0;
    const QString edge = GrepSearch::formatBlock(QStringLiteral("a.txt"), QStringLiteral("l1\nl2"),
                                                 QRegularExpression(QStringLiteral("l1")), 5, 50, &h4);
    check(edge == QStringLiteral("a.txt:1:l1\na.txt-2-l2"),
          "block: context clamped to file bounds at the head");

    // 单文件命中上限（防一个文件的密集命中吃掉全局额度、把其余文件全挤掉）
    int h5 = 0;
    GrepSearch::formatBlock(QStringLiteral("a.txt"), QStringLiteral("x\nx\nx\nx\nx"),
                            QRegularExpression(QStringLiteral("x")), 0, 3, &h5);
    check(h5 == 3, "block: per-file cap stops counting at the limit");

    // CRLF 归一先于切分（否则每行尾挂一个裸 \r，正文被污染）
    int h6 = 0;
    check(GrepSearch::formatBlock(QStringLiteral("a.txt"), QStringLiteral("a\r\nb\r\nc"),
                                  QRegularExpression(QStringLiteral("b")), 0, 50, &h6)
              == QStringLiteral("a.txt:2:b"),
          "block: CRLF normalized, no stray CR in emitted text");

    // ---- ⑤ render：空命中给可判定文本；两条截断说明各自独立可见 ----
    check(GrepSearch::render(QStringList{}, false, false) == QStringLiteral("(no matches)"),
          "render: empty result says (no matches), not an empty string");
    const QString r = GrepSearch::render({QStringLiteral("a.txt:1-x")}, true, true);
    check(r.startsWith(QStringLiteral("a.txt:1-x")), "render: blocks come before the notes");
    check(r.contains(QStringLiteral("hit limit")), "render: hit-cap note visible");
    check(r.contains(QStringLiteral("scan limits")), "render: scan-cap note visible");
    check(GrepSearch::render({QStringLiteral("b")}, false, false) == QStringLiteral("b"),
          "render: no notes when nothing was truncated");
    check(GrepSearch::render(QStringList{}, true, false).contains(QStringLiteral("hit limit")),
          "render: hit-cap note shown even when there are no blocks");

    return TestHarness::failCount() - before;
}
