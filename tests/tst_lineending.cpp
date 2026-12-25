// LineEnding.h 行尾口径单测：直接 include 生产头，测的是真实编译产物而非复制的算法。
//
// 覆盖的回归点全部是实际踩过的坑：
//   · CRLF 文件 + 从 read_file 输出抄来的 LF 多行 old_string 必须命中（曾必然 text not found）
//   · 写回不得混入裸 LF（曾产出混合行尾、污染 git diff）
//   · LF 文件不得被转成 CRLF
//   · 多处命中必须报出次数，供 edit_file 拒绝歧义编辑

#include "TestHarness.h"

#include "LineEnding.h"

#include <QByteArray>
#include <QString>

namespace {

using LineEnding::Style;

// 把行尾可视化，失败时便于肉眼定位（<CR>/<LF> 显式打印）
QString vis(const QString &s)
{
    QString out = s;
    out.replace(QLatin1String("\r"), QLatin1String("<CR>"));
    out.replace(QLatin1String("\n"), QLatin1String("<LF>\n"));
    return out;
}

void testDominant()
{
    TestHarness::check(LineEnding::dominant(QStringLiteral("a\r\nb\r\n")) == Style::Crlf,
                       "dominant: 全 CRLF -> Crlf");
    TestHarness::check(LineEnding::dominant(QStringLiteral("a\nb\n")) == Style::Lf, "dominant: 全 LF -> Lf");
    TestHarness::check(LineEnding::dominant(QString()) == Style::Lf, "dominant: 空文本 -> Lf");
    TestHarness::check(LineEnding::dominant(QStringLiteral("abc")) == Style::Lf, "dominant: 无换行 -> Lf");
    TestHarness::check(LineEnding::dominant(QStringLiteral("a\r\nb\nc\r\n")) == Style::Crlf,
                       "dominant: CRLF 多数 -> Crlf");
    TestHarness::check(LineEnding::dominant(QStringLiteral("a\nb\r\n")) == Style::Crlf,
                       "dominant: 平局偏 Crlf（Windows 优先裁决）");
    TestHarness::check(LineEnding::dominant(QStringLiteral("a\nb\nc\r\n")) == Style::Lf,
                       "dominant: LF 多数 -> Lf");
}

void testToLfAndApply()
{
    TestHarness::check(LineEnding::toLf(QStringLiteral("a\r\nb")) == QStringLiteral("a\nb"), "toLf: CRLF 折叠");
    TestHarness::check(LineEnding::toLf(QStringLiteral("a\rb")) == QStringLiteral("a\rb"),
                       "toLf: 孤立 CR 不动（不误伤正文 CR 字面量）");
    TestHarness::check(LineEnding::apply(QStringLiteral("a\nb"), Style::Crlf) == QStringLiteral("a\r\nb"),
                       "apply: LF -> CRLF");
    TestHarness::check(LineEnding::apply(QStringLiteral("a\r\nb"), Style::Crlf) == QStringLiteral("a\r\nb"),
                       "apply: 幂等，不产生 CR CR LF");
    TestHarness::check(LineEnding::apply(QStringLiteral("a\r\nb"), Style::Lf) == QStringLiteral("a\nb"),
                       "apply: Lf 风格归一");
}

void testReplaceOnceCoreRegression()
{
    // 核心缺陷回归：CRLF 文件 + LF 多行 old_string
    const QString text = QStringLiteral("alpha\r\nbeta\r\ngamma\r\n");
    bool matched = false;
    int count = 0;
    const QString out =
        LineEnding::replaceOnce(text, QStringLiteral("alpha\nbeta"), QStringLiteral("ALPHA\nBETA-2"), &matched, &count);
    TestHarness::check(matched, "replaceOnce: CRLF 文件 + LF 多行 old_string 命中");
    TestHarness::check(count == 1, "replaceOnce: 唯一命中计数为 1");
    TestHarness::check(out == QStringLiteral("ALPHA\r\nBETA-2\r\ngamma\r\n"), "replaceOnce: 结果按 CRLF 渲染");
    TestHarness::check(out.count(QLatin1String("\r\n")) == out.count(QLatin1Char('\n')),
                       "replaceOnce: 结果无裸 LF（不产出混合行尾）");
    if (out != QStringLiteral("ALPHA\r\nBETA-2\r\ngamma\r\n"))
        std::printf("  实际结果: %s", qPrintable(vis(out)));
}

void testReplaceOnceLfFileUnchanged()
{
    const QString text = QStringLiteral("alpha\nbeta\ngamma\n");
    bool matched = false;
    int count = 0;
    const QString out =
        LineEnding::replaceOnce(text, QStringLiteral("alpha\nbeta"), QStringLiteral("ALPHA\nBETA-2"), &matched, &count);
    TestHarness::check(matched && count == 1, "replaceOnce: LF 文件命中");
    TestHarness::check(out == QStringLiteral("ALPHA\nBETA-2\ngamma\n"), "replaceOnce: LF 文件不被转成 CRLF");
}

void testReplaceOnceSingleLineNoRegression()
{
    const QString text = QStringLiteral("alpha\r\nbeta\r\n");
    bool matched = false;
    int count = 0;
    const QString out = LineEnding::replaceOnce(text, QStringLiteral("beta"), QStringLiteral("BETA"), &matched, &count);
    TestHarness::check(matched && out == QStringLiteral("alpha\r\nBETA\r\n"), "replaceOnce: 单行替换不退化");
    TestHarness::check(count == 1, "replaceOnce: 单行唯一命中计数为 1");
}

void testReplaceOnceNotFound()
{
    bool matched = true;
    int count = -1;
    LineEnding::replaceOnce(QStringLiteral("a\r\nb\r\n"), QStringLiteral("zzz"), QStringLiteral("y"), &matched, &count);
    TestHarness::check(!matched, "replaceOnce: 未命中回 matched=false");
    TestHarness::check(count == 0, "replaceOnce: 未命中回 matchCount=0");
}

void testReplaceOnceOnlyFirst()
{
    // 「只替换第一处」语义保留（对齐 lcc str.replace(old, new, 1)）；歧义由调用方按 count 拒绝
    bool matched = false;
    int count = 0;
    const QString out = LineEnding::replaceOnce(QStringLiteral("x\nx\nx\n"), QStringLiteral("x"),
                                                QStringLiteral("y"), &matched, &count);
    TestHarness::check(matched, "replaceOnce: 重复串命中");
    TestHarness::check(out == QStringLiteral("y\nx\nx\n"), "replaceOnce: 只替换第一处");
    TestHarness::check(count == 3, "replaceOnce: 命中次数如实报 3（供 edit_file 拒绝歧义）");
}

void testReplaceOnceMixedEndings()
{
    // 混合行尾文件走 LF 归一化回退，写回按主导行尾归一（2 CRLF vs 1 裸 LF -> 主导 Crlf）
    const QString text = QStringLiteral("a\r\nb\nc\r\n");
    bool matched = false;
    int count = 0;
    const QString out = LineEnding::replaceOnce(text, QStringLiteral("b\nc"), QStringLiteral("B\nC"), &matched, &count);
    TestHarness::check(matched && count == 1, "replaceOnce: 混合行尾经归一化回退命中");
    TestHarness::check(out == QStringLiteral("a\r\nB\r\nC\r\n"), "replaceOnce: 混合行尾写回归一为主导行尾");
}

void testReplaceOnceNullOutParams()
{
    const QString out = LineEnding::replaceOnce(QStringLiteral("a\nb\n"), QStringLiteral("a"), QStringLiteral("z"),
                                                nullptr, nullptr);
    TestHarness::check(out == QStringLiteral("z\nb\n"), "replaceOnce: 出参均为 nullptr 不崩且正常替换");
}

void testCountOccurrences()
{
    TestHarness::check(LineEnding::countOccurrences(QStringLiteral("a\r\na\r\na"), QStringLiteral("a"), 0) == 3,
                       "countOccurrences: 不重叠计数 3");
    TestHarness::check(LineEnding::countOccurrences(QStringLiteral("aaa"), QStringLiteral("aa"), 0) == 1,
                       "countOccurrences: 不重叠语义（aaa 中 aa 只算 1 次）");
    TestHarness::check(LineEnding::countOccurrences(QStringLiteral("abc"), QStringLiteral(""), 0) == 1,
                       "countOccurrences: 空 needle 返回 1 而非死循环");
}

// replaceAll / replaceLimited（edit_file 的 replace_all 分支）
void testReplaceAll()
{
    bool matched = false;
    int count = 0;

    // 全替：三处都换，且出参仍报**替换前**的命中总数
    QString out = LineEnding::replaceAll(QStringLiteral("a x b x c x"),
                                         QStringLiteral("x"), QStringLiteral("y"),
                                         &matched, &count);
    TestHarness::check(matched && count == 3, "replaceAll: 命中总数照实报 3");
    TestHarness::check(out == QStringLiteral("a y b y c y"), "replaceAll: 三处全换");

    // 命中总数不受 maxCount 截断——调用方靠这个数判歧义，报小了会让歧义门静默失效
    out = LineEnding::replaceLimited(QStringLiteral("a x b x c x"), QStringLiteral("x"),
                                     QStringLiteral("y"), 2, &matched, &count);
    TestHarness::check(count == 3, "replaceLimited: matchCount 是替换前总数，不受 maxCount 截断");
    TestHarness::check(out == QStringLiteral("a y b y c x"), "replaceLimited: 只换前 2 处");

    // new 含 old：续扫必须跳过刚换上的 replacement，否则命中自己写的段落即死循环
    out = LineEnding::replaceAll(QStringLiteral("p q"), QStringLiteral("p"),
                                 QStringLiteral("p_1"), &matched, &count);
    TestHarness::check(out == QStringLiteral("p_1 q"), "replaceAll: new 含 old 不自匹配（死循环防线）");

    // 删除场景（漏替防线）：替换后串变短，「边改边找」的续扫起点会越过紧跟的下一个
    // 命中——扫描与替换必须解耦（命中位置全在原文上找，结果串按段拼接）
    out = LineEnding::replaceAll(QStringLiteral("aa"), QStringLiteral("a"),
                                 QStringLiteral(""), &matched, &count);
    TestHarness::check(matched && count == 2, "replaceAll: 删除场景命中数照实报 2");
    TestHarness::check(out.isEmpty(), "replaceAll: \"aa\" 删 \"a\" 两处 -> 空串（漏替防线）");
    out = LineEnding::replaceAll(QStringLiteral("aXaa"), QStringLiteral("a"),
                                 QStringLiteral(""), &matched, &count);
    TestHarness::check(count == 3 && out == QStringLiteral("X"), "replaceAll: 三处删除只留 X");
    // 收缩替换（replacement 比 old 短）：不重叠计数口径下不漏替
    out = LineEnding::replaceAll(QStringLiteral("aaa"), QStringLiteral("aa"),
                                 QStringLiteral("a"), &matched, &count);
    TestHarness::check(count == 1 && out == QStringLiteral("aa"),
                       "replaceAll: 重叠命中按不重叠口径只换首处");
    // CRLF 文件删除：写回不混裸 LF
    out = LineEnding::replaceAll(QStringLiteral("x\r\ny\r\nx\r\n"), QStringLiteral("x"),
                                 QStringLiteral(""), &matched, &count);
    TestHarness::check(count == 2 && out == QStringLiteral("\r\ny\r\n\r\n"),
                       "replaceAll: CRLF 删除不混裸 LF");

    // CRLF 文件全替：两级匹配与行尾还原对全替同样成立（写回不得混入裸 LF）
    out = LineEnding::replaceAll(QStringLiteral("a\r\nx\r\nb\r\nx\r\n"), QStringLiteral("x"),
                                 QStringLiteral("y"), &matched, &count);
    TestHarness::check(count == 2, "replaceAll: CRLF 文件命中 2 处");
    TestHarness::check(out == QStringLiteral("a\r\ny\r\nb\r\ny\r\n"),
                       "replaceAll: CRLF 写回不混裸 LF");

    // 未命中：出参归零、返回空串（调用方须折叠成可判定错误）
    out = LineEnding::replaceAll(QStringLiteral("abc"), QStringLiteral("zz"),
                                 QStringLiteral("y"), &matched, &count);
    TestHarness::check(!matched && count == 0 && out.isEmpty(), "replaceAll: 未命中 -> 出参归零 + 空串");

    // replaceOnce 仍是限次 1（签名与语义不变，旧断言不破）
    out = LineEnding::replaceOnce(QStringLiteral("a x b x"), QStringLiteral("x"),
                                  QStringLiteral("y"), &matched, &count);
    TestHarness::check(out == QStringLiteral("a y b x") && count == 2,
                       "replaceOnce: 仍只换第一处，命中总数仍报 2");
}

// BOM 单源（edit_file 与 write_file 共用，禁在消费点重抄字面量）
void testBom()
{
    const QByteArray withBom = LineEnding::bom() + QByteArray("int x;");
    TestHarness::check(LineEnding::hasBom(withBom), "bom: 带 BOM 判真");
    TestHarness::check(!LineEnding::hasBom(QByteArray("int x;")), "bom: 无 BOM 判假");
    TestHarness::check(!LineEnding::hasBom(QByteArray()), "bom: 空字节判假");
    TestHarness::check(LineEnding::bom().size() == 3 && LineEnding::bom() == QByteArray("\xef\xbb\xbf", 3),
                       "bom: 恰三字节 EF BB BF");
    // 承重事实：fromUtf8 会吃掉 BOM，故判定必须在解码之前按原始字节做
    TestHarness::check(QString::fromUtf8(withBom).toUtf8() != withBom,
                       "bom: fromUtf8 吃掉 BOM（往返不等）——判定必须先于解码");
}


} // namespace

// 空 old_string 函数内自保：indexOf("") 恒 0，曾让 replaceOnce 静默前插、replaceAll 以 INT_MAX
// 次循环追加（实质挂死/OOM）——防线不寄托在调用方纪律上。
void testReplaceEmptyOld()
{
    bool matched = true;
    int count = 7;
    TestHarness::check(LineEnding::replaceOnce(QStringLiteral("abc"), QString(), QStringLiteral("!"),
                                               &matched, &count)
                               == QStringLiteral("abc")
                           && !matched && count == 0,
                       "replaceOnce: empty old_string is a no-op");
    matched = true;
    count = 7;
    TestHarness::check(LineEnding::replaceAll(QStringLiteral("abc"), QString(), QStringLiteral("!"),
                                              &matched, &count)
                               == QStringLiteral("abc")
                           && !matched && count == 0,
                       "replaceAll: empty old_string is a no-op (no INT_MAX append loop)");
    TestHarness::check(LineEnding::replaceOnce(QStringLiteral("abc"), QString(), QStringLiteral("!"),
                                               nullptr, nullptr)
                               == QStringLiteral("abc"),
                       "replaceOnce: empty old_string tolerates null out params");
    // 控制组：非空 old_string 行为不变
    matched = false;
    count = 0;
    TestHarness::check(LineEnding::replaceOnce(QStringLiteral("abc"), QStringLiteral("b"),
                                               QStringLiteral("!"), &matched, &count)
                               == QStringLiteral("a!c")
                           && matched && count == 1,
                       "replaceOnce: non-empty old_string still replaces");
}

// 混合行尾文件的歧义计数：同一 old_string 在 LF 归一化域另有命中时，只按主导行尾域计数会漏报
// 并静默替换「行尾形式碰巧匹配」的那一处（改哪一处取决于行尾形式而非文件顺序）。
void testReplaceOnceMixedEndingsAmbiguity()
{
    const QString mixed = QString::fromUtf8("A\r\nfoo\nbar\r\nB\r\nfoo\r\nbar\r\nEnd"); // 4 CRLF vs 1 裸 LF
    bool matched = false;
    int count = 0;
    LineEnding::replaceOnce(mixed, QStringLiteral("foo\nbar"), QStringLiteral("X"), &matched, &count);
    TestHarness::check(matched && count == 2, "replaceOnce: mixed endings count both LF-domain hits (ambiguity gate)");
    const QString pure = QString::fromUtf8("A\r\nfoo\r\nbar\r\nB\r\n");
    LineEnding::replaceOnce(pure, QStringLiteral("foo\nbar"), QStringLiteral("X"), &matched, &count);
    TestHarness::check(matched && count == 1, "replaceOnce: pure CRLF file still counts exactly one hit");
}

int tst_lineending()
{
    const int before = TestHarness::failCount();
    testDominant();
    testToLfAndApply();
    testReplaceOnceCoreRegression();
    testReplaceOnceLfFileUnchanged();
    testReplaceOnceSingleLineNoRegression();
    testReplaceOnceNotFound();
    testReplaceOnceOnlyFirst();
    testReplaceOnceMixedEndings();
    testReplaceOnceNullOutParams();
    testCountOccurrences();
    testReplaceAll();
    testBom();
    testReplaceEmptyOld();
    testReplaceOnceMixedEndingsAmbiguity();
    return TestHarness::failCount() - before;
}
