// tst_agentssplit.cpp —— 项目指令拆分判据纯头直测（src/AgentsSplit.h）
// 被测：围栏状态机切分 / H1·H2·H3 归属 / 多 H1 降级 / slug 生成与撞名 / 索引与模块渲染 /
// 单模块截断 / CRLF 归一。
//
// 本套件为什么必须存在（不是凑覆盖率）：这四条判据全部「跑得出但喂错料」——
//   · 围栏代码块里的 `## 某命令` 被当标题切开：模块正文被拦腰斩断，模型读到半条命令，
//     且没有任何报错（`## ` 出现在 powershell 块里是本仓 AGENTS.md 的常态形态）；
//   · 无 `##` 的短文档也被硬拆：索引 + 一个模块的额外往返比整份注入更贵，字节等价性丢失；
//   · slug 撞名/非法字符：后写覆盖前写，一条规则凭空消失，索引里看不出少了一条；
//   · 索引不带加载纪律与模块目录：模型不知道去哪读，退回「凭索引臆测规则」——比不拆分更糟。
// 四条在冒烟里都看不出来（请求照样发、回复照样像模像样），只能逐条断言。
//
// 零夹具依赖：本头零 IO、零 QCoreApplication 依赖，任何环境全量执行。
// 落盘接线（AgentLoopInstructions.cpp）不在本套件口径内，验证手段是编译期等价 + 冒烟。

#include "TestHarness.h"

#include "AgentsSplit.h"
#include "AgentConstants.h"

#include <QString>
#include <QStringList>

namespace {

using TestHarness::check; // 本套件断言密度高，逐条写 TestHarness:: 前缀会淹没判据本身

const QString kSource = QStringLiteral("D:/proj/repo/AGENTS.md");
const QString kModulesDir =
    QStringLiteral("D:/pkg/config/.lite-harness/sessions/ce0b7305/.agents");

} // namespace

int tst_agentssplit()
{
    const int failBefore = TestHarness::failCount();

    // ---- ① 基本切分：H1 作标题、导语进索引、每个 H2 一个模块、H3 留在模块内 ----
    const QString doc = QStringLiteral(
        "# Project Rules\n"
        "\n"
        "Intro line one.\n"
        "Intro line two.\n"
        "\n"
        "## Build\n"
        "\n"
        "cmake --build build\n"
        "\n"
        "### Notes\n"
        "\n"
        "nested note\n"
        "\n"
        "## Tests\n"
        "\n"
        "ctest -C Release\n");
    const AgentsSplit::Result r = AgentsSplit::split(doc);
    check(r.splittable, "split: two H2 modules are splittable");
    check(r.title == QStringLiteral("Project Rules"), "split: the first H1 becomes the index title");
    check(r.preamble == QStringLiteral("Intro line one.\nIntro line two."),
          "split: preamble between H1 and the first module is carried into the index");
    check(r.modules.size() == 2, "split: one module per H2");
    check(r.modules.at(0).title == QStringLiteral("Build"), "split: module title comes from the H2 line");
    check(r.modules.at(0).body.startsWith(QStringLiteral("## Build")),
          "split: module body keeps its own heading line (self-describing file)");
    check(r.modules.at(0).body.contains(QStringLiteral("### Notes")),
          "split: H3 and deeper stay inside their module");
    check(!r.modules.at(0).body.contains(QStringLiteral("## Tests")),
          "split: the next H2 never leaks into the previous module");
    check(r.modules.at(0).fileName == QStringLiteral("agents-build.md"),
          "split: module file name is agents-<slug>.md");
    check(r.modules.at(1).fileName == QStringLiteral("agents-tests.md"),
          "split: each module gets its own file name");
    check(!r.modules.at(1).body.contains(QStringLiteral("nested note")),
          "split: content before the next H2 belongs to exactly one module");

    // ---- ② 拆分门槛：无 H2 / 只有一个模块都回退整份注入（与改造前字节等价）----
    const QString flat = QStringLiteral("# Only\n\nno headings here\n");
    const AgentsSplit::Result flatResult = AgentsSplit::split(flat);
    check(!flatResult.splittable, "split: a document without H2 is not splittable");
    check(flatResult.modules.isEmpty(), "split: no H2 means no module files at all");
    const QString one = QStringLiteral("# T\n\n## Only\n\nbody\n");
    check(!AgentsSplit::split(one).splittable,
          "split: a single module is not worth the extra round trip (full injection)");
    check(AgentsSplit::split(QString()).modules.isEmpty(),
          "split: empty input yields no modules");
    check(!AgentsSplit::split(QStringLiteral("  \n\t\n")).splittable,
          "split: whitespace-only input is not splittable");

    // ---- ③ 围栏状态机：``` / ~~~ / 缩进 / 未闭合，围栏内的 '#' 一律不是标题 ----
    const QString fenced = QStringLiteral(
        "# T\n"
        "\n"
        "## Build\n"
        "\n"
        "```powershell\n"
        "## this is a comment, not a heading\n"
        "cmake --build build\n"
        "```\n"
        "\n"
        "## Tests\n"
        "\n"
        "~~~\n"
        "## still a comment\n"
        "~~~\n");
    const AgentsSplit::Result fencedResult = AgentsSplit::split(fenced);
    check(fencedResult.modules.size() == 2,
          "split: fenced '##' lines are not module boundaries");
    check(fencedResult.modules.at(0).body.contains(QStringLiteral("## this is a comment")),
          "split: ``` fence content stays in its module");
    check(fencedResult.modules.at(1).body.contains(QStringLiteral("## still a comment")),
          "split: ~~~ fences are honoured too");

    const QString unclosed = QStringLiteral("# T\n\n## A\n\n```\n## not a heading\n## B\n");
    const AgentsSplit::Result unclosedResult = AgentsSplit::split(unclosed);
    check(unclosedResult.modules.size() == 1,
          "split: an unclosed fence swallows the rest (no phantom module)");
    check(!unclosedResult.splittable,
          "split: unclosed fence leaves a single module -> full-injection fallback");

    const QString indentedFence = QStringLiteral(
        "# T\n\n## A\n\n   ```\n## inside fence\n   ```\n\n## B\n\nb\n");
    const AgentsSplit::Result indentedResult = AgentsSplit::split(indentedFence);
    check(indentedResult.modules.size() == 2,
          "split: a fence indented by 3 spaces still opens a fence");
    check(indentedResult.modules.at(0).body.contains(QStringLiteral("## inside fence")),
          "split: indented fence content is not treated as a heading");

    // 4+ 空格缩进的 '##' 是缩进代码块，不是标题（CommonMark 口径）
    const QString codeLine = QStringLiteral("# T\n\n## A\n\n    ## code block line\n\n## B\n\nb\n");
    const AgentsSplit::Result codeResult = AgentsSplit::split(codeLine);
    check(codeResult.modules.size() == 2,
          "split: a 4-space indented '##' is code, not a heading");
    check(codeResult.modules.at(0).body.contains(QStringLiteral("    ## code block line")),
          "split: indented code line stays inside its module");

    // ---- ④ 标题识别：闭合序列、'#' 后须空格、空标题 ----
    check(AgentsSplit::headingOf(QStringLiteral("## foo ##")).title == QStringLiteral("foo"),
          "heading: ATX closing sequence is stripped");
    check(AgentsSplit::headingOf(QStringLiteral("## C#")).title == QStringLiteral("C#"),
          "heading: a trailing '#' without a space is content, not a closing sequence");
    check(!AgentsSplit::headingOf(QStringLiteral("#hashtag")).is,
          "heading: '#' must be followed by a space/tab/EOL");
    check(!AgentsSplit::headingOf(QStringLiteral("    ## four spaces")).is,
          "heading: 4-space indent is an indented code block");
    check(AgentsSplit::headingOf(QStringLiteral("###")).is
              && AgentsSplit::headingOf(QStringLiteral("###")).title.isEmpty(),
          "heading: a bare '###' is an empty heading, not a paragraph");
    check(!AgentsSplit::headingOf(QStringLiteral("####### seven")).is,
          "heading: more than 6 '#' is not a heading");

    // ---- ⑤ 多 H1：首个作标题，其余降级为模块边界（内容不丢）----
    const QString multiH1 =
        QStringLiteral("# First\n\n## A\n\na\n\n# Second\n\nb\n\n## C\n\nc\n");
    const AgentsSplit::Result multiH1Result = AgentsSplit::split(multiH1);
    check(multiH1Result.title == QStringLiteral("First"),
          "split: only the first H1 becomes the index title");
    check(multiH1Result.modules.size() == 3,
          "split: a second H1 demotes to a module boundary (no content dropped)");
    check(multiH1Result.modules.at(1).title == QStringLiteral("Second"),
          "split: demoted H1 keeps its own text as the module title");

    // ---- ⑥ slug：中文关键词 → 英文、ASCII 词、无词回退序号、撞名 -2 ----
    check(AgentsSplit::slugFor(QStringLiteral("关键约定"), 0) == QStringLiteral("key-conventions"),
          "slug: the longest Chinese keyword wins (关键约定 before 约定)");
    check(AgentsSplit::slugFor(QStringLiteral("架构（src/）"), 0) == QStringLiteral("architecture"),
          "slug: Chinese keyword maps to an English slug");
    check(AgentsSplit::slugFor(QStringLiteral("Git 提交"), 0) == QStringLiteral("commit"),
          "slug: Chinese keyword inside a mixed title still maps");
    check(AgentsSplit::slugFor(QStringLiteral("Build & Test"), 0) == QStringLiteral("build-test"),
          "slug: pure-ASCII title joins its words");
    check(AgentsSplit::slugFor(QStringLiteral("Alpha Beta Gamma Delta"), 0)
              == QStringLiteral("alpha-beta-gamma"),
          "slug: at most three ASCII words");
    check(AgentsSplit::slugFor(QStringLiteral("完全未知的标题"), 4) == QStringLiteral("module-05"),
          "slug: unknown Chinese title falls back to module-<index>");
    check(AgentsSplit::fileNameFor(QStringLiteral("git-commit"))
              == QStringLiteral("agents-git-commit.md"),
          "fileNameFor: agents-<slug>.md is the only shape");

    const QString dupDoc =
        QStringLiteral("# T\n\n## 约定\n\na\n\n## 约定\n\nb\n");
    const AgentsSplit::Result dupResult = AgentsSplit::split(dupDoc);
    check(dupResult.modules.size() == 2, "split: duplicate titles still yield two modules");
    check(dupResult.modules.at(0).fileName == QStringLiteral("agents-conventions.md"),
          "split: first duplicate keeps the plain name");
    check(dupResult.modules.at(1).fileName == QStringLiteral("agents-conventions-2.md"),
          "split: second duplicate gets -2 instead of overwriting the first");

    // ---- ⑦ 索引渲染：generated 标记、标题、导语、加载纪律、模块清单、正文不泄漏 ----
    const QString index = AgentsSplit::renderIndex(r, kSource, kModulesDir);
    check(index.startsWith(QStringLiteral("<!-- generated from ") + kSource),
          "index: generated marker names the source file");
    check(index.contains(QStringLiteral("# Project Rules")),
          "index: source H1 becomes the index title");
    check(index.contains(QStringLiteral("Intro line one.")),
          "index: preamble is carried over (rules are never lost in the split)");
    check(index.contains(QStringLiteral("Read a module with read_file")),
          "index: load discipline is stated (static system prompt cannot carry it)");
    check(index.contains(kModulesDir),
          "index: absolute modules directory is named (model must not guess)");
    check(index.contains(QStringLiteral("- `agents-build.md` — Build (")),
          "index: each module gets one line with its file name and title");
    check(index.contains(QStringLiteral(" chars)")),
          "index: module size is visible (helps decide whether to load it)");
    check(!index.contains(QStringLiteral("cmake --build build")),
          "index: module bodies never leak into the index (that is the whole point)");
    check(AgentsSplit::renderIndex(AgentsSplit::Result(), kSource, kModulesDir).isEmpty(),
          "index: a non-splittable result renders no index");

    // ---- ⑧ 模块渲染：首行来源注释、'--' 换形、正文逐字 ----
    const QString module = AgentsSplit::renderModule(QStringLiteral("A -- B"),
                                                     QStringLiteral("## A -- B\nbody"));
    check(module.startsWith(QStringLiteral("<!-- from AGENTS.md § A - - B")),
          "module: header comment is generated and '--' is neutralised (invalid in HTML comments)");
    check(module.endsWith(QStringLiteral("## A -- B\nbody\n")),
          "module: body is appended verbatim after the header");
    check(AgentsSplit::renderModule(QStringLiteral("Empty"), QString()).endsWith(QStringLiteral("-->\n")),
          "module: an empty body still yields a readable file");

    // ---- ⑨ 单模块截断：预算内原样、超限可见残篇、非正预算不设上限 ----
    const QString big(100, QLatin1Char('x'));
    check(AgentsSplit::truncateBody(big, 100) == big,
          "truncate: size == budget is not truncated (off-by-one gate)");
    const QString cut = AgentsSplit::truncateBody(big, 10);
    check(cut.contains(QStringLiteral("first 10 of 100 characters")),
          "truncate: residual marker reports shown/total honestly");
    check(cut.startsWith(QString(10, QLatin1Char('x'))),
          "truncate: only the first budget chars are kept");
    check(cut.size() < big.size() + 200,
          "truncate: marker is bounded (no runaway footer)");
    check(AgentsSplit::truncateBody(big, 0) == big,
          "truncate: zero budget means no cap, not no content");
    check(AgentsSplit::truncateBody(big, -1) == big,
          "truncate: negative budget means no cap, not no content");

    // ---- ⑩ CRLF 归一：标题仍识别、模块正文不含 '\r' ----
    const QString crlf =
        QStringLiteral("# T\r\n\r\n## A\r\n\r\na\r\n\r\n## B\r\n\r\nb\r\n");
    const AgentsSplit::Result crlfResult = AgentsSplit::split(crlf);
    check(crlfResult.title == QStringLiteral("T"), "crlf: headings are recognised with CRLF endings");
    check(crlfResult.modules.size() == 2, "crlf: module boundaries survive CRLF input");
    check(!crlfResult.modules.at(0).body.contains(QLatin1Char('\r')),
          "crlf: module bodies are normalised to LF");
    check(!crlfResult.preamble.contains(QLatin1Char('\r')),
          "crlf: preamble is normalised to LF");

    // ---- ⑪ 常量契约：索引预算必须小于模块预算，目录名是隐藏目录 ----
    check(AgentConst::kAgentsIndexCharBudget > 0,
          "agentconst: index budget is positive");
    check(AgentConst::kAgentsIndexCharBudget < AgentConst::kAgentsModuleCharBudget,
          "agentconst: index budget stays below the per-module budget");
    check(AgentConst::kAgentsDirName == QStringLiteral(".agents"),
          "agentconst: the split directory name is .agents");
    check(AgentConst::kAgentsModuleCharBudget == AgentConst::kProjectInstructionsCharBudget,
          "agentconst: per-module cap matches the full-injection cap (same truncation discipline)");

    return TestHarness::failCount() - failBefore;
}