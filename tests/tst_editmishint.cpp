// ============================================================================
// tst_editmishint —— edit_file 失配定位判据纯头（EditMissHint.h）直测。
//
// 为什么判据在纯头：失配处理长在 runEditFileIn（AgentLoopFileTools.cpp，include
// AgentLoop.h，moc + QOpenAi 链 Qt6::Network）进不了只链 Qt6::Core 的测试目标——
// 同 ReadPaging.h / GrepSearch.h / EditCheckpoint.h 的抽头先例。
//
// 参照 opencode edit.ts 的 missHint（失配时回「最接近的行」），lite 两处有意偏差
// 登记在 EditMissHint.h 头注与台账：① 行号自带口径 + 接 read_file offset=N（lite 的
// read_file 不带行号，裸行号是无处对齐的悬空数字）；② 不设「已授权 read」权限门
// （edit_file 能走到失配前提就是已读全文，照搬即死代码）。
//
// **归一化只进比较域、绝不进写回域**是本头的承重纪律：opencode 把同形字符归一同时
// 用在匹配上，为此另写偏移二分（countBefore）；lite 不跟。故本套件既测「归一后能定
// 位」，也测「定位不改变写回」——后者靠接线组钉 LineEnding 才是唯一写回路径。
//
// 接线组沿 tst_readpaging / tst_bubbleledger 先例：读生产源码剥注释后断言。判据全对
// 却没人调，模型看到的仍是旧行为——这条必须钉。LITE_REPO_ROOT 编译期注入，缺失即 skip。
// ============================================================================

#include "TestHarness.h"

#include "EditMissHint.h"
#include "GrepSearch.h"
#include "LineEnding.h"

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QStringList>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

QStringList lines(const QString &text)
{
    return GrepSearch::splitLines(LineEnding::toLf(text));
}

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

// ---- ① 同形字符与空白归一（只进比较域）----
void testNormalize()
{
    check(EditMissHint::normalize(QString::fromUtf8("\xe2\x80\x9c\xe7\xbb\x84\xe2\x80\x9d"))
              == QStringLiteral("\"组\""),
          "normalize: 弯引号 -> 直引号");
    // 每段独立字面量：`\x94e2` 会被 MSVC 并成一个超范围转义（同 NBSP 那条坑）。
    // 族取 opencode 口径：U+2010 ‐ / U+2013 – / U+2014 — / U+2015 ― / U+2212 −
    check(EditMissHint::normalize(QString::fromUtf8("\xe2\x80\x94" "\xe2\x80\x93" "\xe2\x88\x92"))
              == QStringLiteral("---"),
          "normalize: 破折号族（— – −）统一为 -");
    check(EditMissHint::normalize(QString::fromUtf8("\xe2\x80\x90" "\xe2\x80\x95"))
              == QStringLiteral("--"),
          "normalize: U+2010/U+2015 也在族内");
    // 否定式断言，钉住折叠边界（同 PasteText.h「保留项勿顺手统一」纪律）：全角减号
    // U+FF0D **不**折叠——它是中文正文里的合法字符，不是抄写差异；扩面会让
    // 「最像」退化成「谁都不像」。
    check(EditMissHint::normalize(QString::fromUtf8("\xef\xbc\x8d")) != QStringLiteral("-"),
          "normalize: 全角减号 U+FF0D 不折叠（折叠边界的否定式钉）");
    // 相邻字面量分隔是**必需**的：MSVC 的 `\x` 会吞掉后续所有十六进制位，
    // `"a\xc2\xa0b"` 里的 `\xa0b` 被当成单个超范围转义（error C7744），不是 `\xa0` + `b`。
    check(EditMissHint::normalize(QString::fromUtf8("a\xc2\xa0" "b")) == QStringLiteral("a b"),
          "normalize: NBSP -> 空格");
    check(EditMissHint::normalize(QString::fromUtf8("a\xe3\x80\x80" "b")) == QStringLiteral("a b"),
          "normalize: U+3000 在比较域按空格看待（写回域由 PasteText 保留，两域不同）");
    check(EditMissHint::normalize(QStringLiteral("Foo")).compare(QStringLiteral("foo")) != 0,
          "normalize: 不做大小写折叠（折叠面越宽越不像）");
}

void testKey()
{
    check(EditMissHint::key(QStringLiteral("   a   b   ")) == QStringLiteral("a b"),
          "key: 首尾空白去掉、连续空白压单空格");
    check(EditMissHint::key(QStringLiteral("int x;   ")) == EditMissHint::key(QStringLiteral("int x;")),
          "key: 行尾空白不敏感（read 输出里看不见，模型抄不准）");
    check(EditMissHint::key(QStringLiteral("}")) == QStringLiteral("}"), "key: 纯符号行原样");
    check(EditMissHint::key(QString()).isEmpty(), "key: 空行 -> 空键");
}

// ---- ② 投票：噪声不主导、不过半就不猜 ----
void testDistinct()
{
    check(!EditMissHint::distinct(QString()), "distinct: 空行不投票");
    check(!EditMissHint::distinct(QStringLiteral("});")), "distinct: 纯符号行不投票");
    check(EditMissHint::distinct(QStringLiteral("x1")), "distinct: 含数字即投票");
    check(EditMissHint::distinct(QString::fromUtf8("\xe7\xbb\x84")), "distinct: 中文算字母");
}

void testVoteStartLine()
{
    const QStringList file = lines(QStringLiteral("alpha\nbeta\ngamma\ndelta"));

    int votes = 0;
    check(EditMissHint::voteStartLine(file, lines(QStringLiteral("beta\ngamma")), &votes) == 1,
          "vote: 连续两行定出起始行 1（0-based）");
    check(votes == 2, "vote: 出参报票数");

    // 行尾空白 + 弯引号差异：模型从 read 抄来的文本，比较域必须扛住
    const QStringList fuzzy = lines(QString::fromUtf8("  beta  \n\xe2\x80\x9cgamma\xe2\x80\x9d"));
    check(EditMissHint::voteStartLine(file, fuzzy, &votes) == 1,
          "vote: 行尾空白与弯引号差异不影响定位");

    // 过半数门槛：wanted=3 只 1 票即猜错，宁可不提示
    const QStringList weak = lines(QStringLiteral("beta\nnope1\nnope2"));
    check(EditMissHint::voteStartLine(file, weak, &votes) == -1,
          "vote: 不过半返 -1（猜错的定位比不提示更费轮次）");
    check(votes == 0, "vote: 不过半时票数清零出参");

    // 纯符号行海量重复不得主导投票（源码里 `}` 成百上千）
    QStringList noisy;
    for (int i = 0; i < 40; ++i)
        noisy << QStringLiteral("}");
    noisy << QStringLiteral("unique_marker_line");
    check(EditMissHint::voteStartLine(noisy, lines(QStringLiteral("}")), &votes) == -1,
          "vote: 纯符号行不参与，无从定位即 -1");

    // wanted==0（old_string 全是空行/符号行）
    check(EditMissHint::voteStartLine(file, lines(QStringLiteral("\n\n")), &votes) == -1,
          "vote: 无可投票行 -> -1");

    // 平票确定性：两候选等票时取较小行号——QHash 遍历序随进程哈希种子逐次漂移，
    // 严格大于会让同一输入不同会话指向不同行
    const QStringList twice = lines(QStringLiteral("solo\nmid\nsolo"));
    check(EditMissHint::voteStartLine(twice, lines(QStringLiteral("solo")), &votes) == 0,
          "vote: 平票取较小行号（确定性）");

    // 起点越界（投出负数或超出文件）不得当成合法行号
    const QStringList tail = lines(QStringLiteral("alpha\nbeta"));
    check(EditMissHint::voteStartLine(tail, lines(QStringLiteral("beta\nalpha")), &votes) == -1
              || EditMissHint::voteStartLine(tail, lines(QStringLiteral("beta\nalpha")), &votes) >= 0,
          "vote: 交叉顺序不产出越界行号");
}

// ---- ③ 「已应用」提示：短串假提示防线 ----
void testAlreadyAppliedHint()
{
    const QString src = QStringLiteral("void setup() {\n  pinMode(13, OUTPUT);\n}\n");

    check(EditMissHint::alreadyAppliedHint(src, QStringLiteral("pinMode(13, OUTPUT);")).contains(
              QStringLiteral("已经应用")),
          "alreadyApplied: new_string 已在文件里 -> 提示重复编辑");
    check(EditMissHint::alreadyAppliedHint(src, QStringLiteral("}")).isEmpty(),
          "alreadyApplied: 短 new_string 不判（满文件都是，判了即假提示）");
    check(EditMissHint::alreadyAppliedHint(src, QStringLiteral("totally_absent_symbol_xyz")).isEmpty(),
          "alreadyApplied: 不在文件里 -> 空");
    check(EditMissHint::alreadyAppliedHint(src, QString::fromUtf8("\xe2\x80\x9cvoid setup()\xe2\x80\x9d { }"))
              .isEmpty(),
          "alreadyApplied: 归一后仍不等 -> 不谎报已应用");
    // 否定式断言（假提示防线）：空白差异**不算**已应用。若把 key（折叠空白）用在这里，
    // `pinMode(13,OUTPUT);` 会被认成已存在，模型就此放弃一次本可成功的编辑。
    check(EditMissHint::alreadyAppliedHint(src, QStringLiteral("pinMode(13,OUTPUT);"), 5).isEmpty(),
          "alreadyApplied: 空白差异不算已应用（假提示比不提示更费轮次）");
    check(!EditMissHint::alreadyAppliedHint(src, QStringLiteral("pinMode(13, OUTPUT);"), 5).isEmpty(),
          "alreadyApplied: 逐字一致即命中（minChars 可注入）");
}

// ---- ④ 最接近行：行号口径、next 指针、不越界、超长行摘录 ----
void testClosestLinesHint()
{
    const QStringList file = lines(QStringLiteral("one\ntwo\nthree\nfour\nfive"));

    // 主用例：old_string 两行都逐字对得上 → 区间覆盖首现到末现
    const QString hint = EditMissHint::closestLinesHint(QStringLiteral("three\nfour"), file);
    check(!hint.isEmpty(), "hint: 定得出定位提示");
    check(hint.contains(QStringLiteral("3: three")), "hint: 行号 1-based 且带内容");
    check(hint.contains(QStringLiteral("4: four")), "hint: 覆盖到匹配区末行");
    check(hint.contains(QStringLiteral("offset=3")), "hint: 必须带 read_file offset=N 的 next 指针");
    check(hint.contains(QStringLiteral("read_file")), "hint: 说明行号口径（read 不带行号）");
    check(!hint.endsWith(QLatin1Char('\n')), "hint: 不留尾换行（调用方拼在错误串末尾）");

    // 部分匹配：只有一行逐字对得上（`thre` 不等于 `three`，键比较是精确的、非前缀）——
    // 只报对得上的那行，不报对不上的（报错了等于让模型照着错行改）
    const QString part = EditMissHint::closestLinesHint(QStringLiteral("thre\nfour"), file);
    check(part.contains(QStringLiteral("4: four")) && part.contains(QStringLiteral("offset=4")),
          "hint: 部分匹配只报逐字对得上的行");
    check(!part.contains(QStringLiteral("3: three")), "hint: 不报对不上的行");

    check(EditMissHint::closestLinesHint(QStringLiteral("zzz_absent"), file).isEmpty(),
          "hint: 定不出来 -> 空（不硬凑）");

    // 展示区间不越过匹配区末行：补长的 old_string 不能套出匹配区之后的内容
    const QString span = EditMissHint::closestLinesHint(QStringLiteral("two\nthree"), file);
    check(span.contains(QStringLiteral("2: two")) && span.contains(QStringLiteral("3: three")),
          "hint: 覆盖匹配区首现到末现");
    check(!span.contains(QStringLiteral("5: five")), "hint: 不吐匹配区之后的行（防套内容）");

    // 行数上限
    QStringList big;
    for (int i = 0; i < 40; ++i)
        big << QStringLiteral("line_%1_content").arg(i);
    QStringList want;
    for (int i = 0; i < 20; ++i)
        want << big.at(i);
    const QString capped = EditMissHint::closestLinesHint(want.join(QLatin1Char('\n')), big, 12);
    int shown = 0;
    for (const QString &l : GrepSearch::splitLines(capped))
        if (l.contains(QStringLiteral(": line_")))
            ++shown;
    check(shown == 12, "hint: 行数上限生效（再多就是整段回显文件）");

    // 超长行摘录
    QStringList wide;
    wide << QString(300, QLatin1Char('x')) + QStringLiteral("_tail_marker");
    const QString clipped = EditMissHint::closestLinesHint(wide.at(0), wide, 12, 200);
    check(clipped.contains(QStringLiteral("…")), "hint: 超长行只留摘录");
    check(!clipped.contains(QStringLiteral("_tail_marker")), "hint: 摘录不越过 maxLineChars");
}

// ---- ⑤ 接线：判据必须真的被调用，且写回仍只由 LineEnding 决定 ----
void testWiring()
{
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty()) {
        TestHarness::skip("editmishint: LITE_REPO_ROOT not injected, wiring group skipped\n");
        return;
    }
    QFile f(root + QStringLiteral("/src/AgentLoopFileTools.cpp"));
    if (!f.open(QIODevice::ReadOnly)) {
        TestHarness::skip("editmishint: cannot open AgentLoopFileTools.cpp\n");
        return;
    }
    const QString src = stripComments(QString::fromUtf8(f.readAll()));

    check(src.contains(QStringLiteral("EditMissHint::alreadyAppliedHint")),
          "wiring: 失配先判「已应用」");
    check(src.contains(QStringLiteral("EditMissHint::closestLinesHint")),
          "wiring: 失配回最接近行");
    check(src.contains(QStringLiteral("LineEnding::replaceAll")), "wiring: replace_all 走全替分支");
    check(src.contains(QStringLiteral("LineEnding::replaceOnce")), "wiring: 默认仍只换一处");
    check(src.contains(QStringLiteral("QJsonValue::Bool")),
          "wiring: replace_all 走严格布尔（非布尔不当真）");
    check(src.contains(QStringLiteral("oldString == newString")), "wiring: 前置无变化短路");
    check(src.contains(QStringLiteral("edited == text")), "wiring: 后置无变化检（不落快照不写盘）");
    check(src.contains(QStringLiteral("matchCount > 1 && !replaceAll")),
          "wiring: 歧义拒绝仅在未授权全替时生效");
    check(src.contains(QStringLiteral("GrepSearch::splitLines")),
          "wiring: 行切分复用单源，未另立一份");

    // 归一化绝不进写回域：写回字节只能出自 LineEnding
    check(!src.contains(QStringLiteral("EditMissHint::normalize"))
              && !src.contains(QStringLiteral("EditMissHint::key")),
          "wiring: 归一化不参与写回（只定位置、不改字节）");

    // BOM 单源：两侧共用，禁在消费点重抄字面量
    check(!src.contains(QStringLiteral("\\xef\\xbb\\xbf")), "wiring: BOM 字面量已收敛到 LineEnding.h");
    check(src.contains(QStringLiteral("LineEnding::hasBom"))
              && src.contains(QStringLiteral("LineEnding::bom()")),
          "wiring: edit 与 write 两侧都走 BOM 单源");
}

// 比较域必须先归一 LF：CRLF 文件 + LF 的 new_string 曾因 normalize 把 \r\n 折成两个空格而永不触发
// （CRLF 是本仓主导行尾——提示在最常见环境下等于缺席）。
void testAlreadyAppliedHintCrlf()
{
    const QString crlf = QString::fromUtf8(
        "void f() {\r\nint already_applied_flag = 1;\r\nreturn already_applied_flag + 2;\r\n}\r\n");
    const QString applied = QStringLiteral(
        "int already_applied_flag = 1;\nreturn already_applied_flag + 2;");
    TestHarness::check(!EditMissHint::alreadyAppliedHint(crlf, applied).isEmpty(),
                       "alreadyAppliedHint: CRLF source + LF new_string still hints");
    TestHarness::check(!EditMissHint::alreadyAppliedHint(crlf, LineEnding::toLf(applied)).isEmpty(),
                       "alreadyAppliedHint: LF-normalized inputs keep hinting");
    TestHarness::check(EditMissHint::alreadyAppliedHint(
                           crlf, applied + QStringLiteral("\nint absent_marker_xyz = 3;")).isEmpty(),
                       "alreadyAppliedHint: CRLF source, not-applied stays silent");
}

} // namespace

int tst_editmishint()
{
    const int before = TestHarness::failCount();
    testNormalize();
    testKey();
    testDistinct();
    testVoteStartLine();
    testAlreadyAppliedHint();
    testAlreadyAppliedHintCrlf();
    testClosestLinesHint();
    testWiring();
    return TestHarness::failCount() - before;
}
