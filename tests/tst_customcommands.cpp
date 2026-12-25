// tst_customcommands.cpp - 用户自定义斜杠命令纯头判据（CustomCommands.h + LitePaths commands 目录）。
//
// 本套件钉五件事：
//   ① 命令名/文件名判据：`<name>.md` → name；非法字符拒收；与内置命令同名（保留名）拒收；
//   ② frontmatter 解析：description 平面标量（含引号/冒号后无空白不算/无 frontmatter 整体正文）；
//      空正文的命令不注册（展开出来是空消息）；缺 description 由正文首行推导；
//   ③ 模板展开：$ARGUMENTS / $1..$9 / 越界空串 / 无占位符时参数追加 / 其余 $ 原样；
//   ④ /help 自定义命令段：空表空串、非空按行列出，插在内置清单尾注之前（无参形态逐字节不变）；
//   ⑤ 接线与隔离（读源码）：纯头不 include AgentLoop.h；run() 在内置命令之后、goal 分流之前
//      展开用户命令；/help 把自定义段交给 renderHelp；目录单源 LitePaths::commandsDir。
//
// 零夹具恒跑：不碰 IO（源码读仅走 LITE_REPO_ROOT，与 tst_slashcommands 同口径）。

#include "TestHarness.h"

#include "CustomCommands.h"
#include "LitePaths.h"
#include "SlashCommands.h"

#include <QFile>
#include <QString>
#include <QStringList>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

QString readRepoFile(const QString &rel, bool *ok)
{
    *ok = false;
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty())
        return QString();
    QFile f(root + QLatin1Char('/') + rel);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    const QString text = QString::fromUtf8(f.readAll());
    f.close();
    *ok = !text.isEmpty();
    return text;
}

// 剥注释：断言「字面量已不在代码里」时必须只看代码，否则注释里对旧写法的说明文字
// （本批恰好在 GoalManager.cpp 留了「≡ `== "/goal"`」这样的等价性登记注释）会自证失败。
// 字符串/字符字面量里的 // 与 /* 不当注释；换行保留（按行相邻判断用）。
QString stripComments(const QString &src)
{
    QString out;
    out.reserve(src.size());
    bool inLine = false;
    bool inBlock = false;
    bool inStr = false;
    bool inChr = false;
    for (qsizetype i = 0; i < src.size(); ++i)
    {
        const QChar c = src.at(i);
        const QChar n = (i + 1 < src.size()) ? src.at(i + 1) : QChar();
        if (inLine)
        {
            if (c == QLatin1Char('\n'))
            {
                inLine = false;
                out += c;
            }
            continue;
        }
        if (inBlock)
        {
            if (c == QLatin1Char('*') && n == QLatin1Char('/'))
            {
                inBlock = false;
                ++i;
            }
            continue;
        }
        if (inStr)
        {
            out += c;
            if (c == QLatin1Char('\\') && i + 1 < src.size())
            {
                out += src.at(++i);
                continue;
            }
            if (c == QLatin1Char('"'))
                inStr = false;
            continue;
        }
        if (inChr)
        {
            out += c;
            if (c == QLatin1Char('\\') && i + 1 < src.size())
            {
                out += src.at(++i);
                continue;
            }
            if (c == QLatin1Char('\''))
                inChr = false;
            continue;
        }
        if (c == QLatin1Char('/') && n == QLatin1Char('/'))
        {
            inLine = true;
            ++i;
            continue;
        }
        if (c == QLatin1Char('/') && n == QLatin1Char('*'))
        {
            inBlock = true;
            ++i;
            continue;
        }
        if (c == QLatin1Char('"'))
            inStr = true;
        else if (c == QLatin1Char('\''))
            inChr = true;
        out += c;
    }
    return out;
}

// ---- ① 文件名 → 命令名 ----
void testNameFromFileName()
{
    check(CustomCommands::nameFromFileName(QStringLiteral("review.md"))
              == QStringLiteral("review"),
          "customcommands: review.md maps to command name review");
    check(CustomCommands::nameFromFileName(QStringLiteral("Review.md"))
              == QStringLiteral("Review"),
          "customcommands: command names keep their case (matching is case-sensitive)");
    check(CustomCommands::nameFromFileName(QStringLiteral("my-cmd_2.md"))
              == QStringLiteral("my-cmd_2"),
          "customcommands: letters/digits/_/- are all accepted");
    check(CustomCommands::nameFromFileName(QStringLiteral("review.MD"))
              == QStringLiteral("review"),
          "customcommands: the .md suffix is matched case-insensitively");
    check(CustomCommands::nameFromFileName(QStringLiteral("review.txt")).isEmpty(),
          "customcommands: non-.md files are ignored");
    check(CustomCommands::nameFromFileName(QStringLiteral(".md")).isEmpty(),
          "customcommands: a bare .md has no name");
    check(CustomCommands::nameFromFileName(QStringLiteral("-bad.md")).isEmpty(),
          "customcommands: a leading dash is not a valid command name");
    check(CustomCommands::nameFromFileName(QStringLiteral("a b.md")).isEmpty(),
          "customcommands: whitespace is not a valid command name character");
    check(CustomCommands::nameFromFileName(QStringLiteral("a/b.md")).isEmpty(),
          "customcommands: path separators are not a valid command name character");
    // 保留名：与内置命令同名者不注册（内置分支先判，注册了也永远打不到）
    const QStringList reserved = { QStringLiteral("help"), QStringLiteral("version"),
                                   QStringLiteral("about"), QStringLiteral("compact"),
                                   QStringLiteral("goal"), QStringLiteral("clear") };
    for (const QString &name : reserved)
    {
        check(CustomCommands::isReservedName(name),
              "customcommands: builtin command names are reserved");
        check(CustomCommands::nameFromFileName(name + QStringLiteral(".md")).isEmpty(),
              "customcommands: a file shadowing a builtin command is refused");
    }
    check(!CustomCommands::isReservedName(QStringLiteral("review")),
          "customcommands: an ordinary name is not reserved");
    check(CustomCommands::isValidName(QStringLiteral("x"))
              && !CustomCommands::isValidName(QString()),
          "customcommands: single-char name ok, empty name refused");
}

// ---- ② frontmatter 解析 ----
void testParseDocument()
{
    // 带 frontmatter + description
    {
        const QString doc = QStringLiteral(
            "---\n"
            "description: 审查当前改动\n"
            "---\n"
            "请审查以下改动：\n$ARGUMENTS\n");
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("review.md"), doc);
        check(cmd.name == QStringLiteral("review"), "customcommands: parsed name");
        check(cmd.description == QStringLiteral("审查当前改动"),
              "customcommands: description comes from the frontmatter");
        check(cmd.body == QStringLiteral("请审查以下改动：\n$ARGUMENTS"),
              "customcommands: body is the trimmed remainder after the closing ---");
    }
    // 引号包裹的 description（成对引号剥掉）
    {
        const QString doc = QStringLiteral(
            "---\n"
            "description: \"带 引号 的说明\"\n"
            "---\n"
            "body\n");
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("x.md"), doc);
        check(cmd.description == QStringLiteral("带 引号 的说明"),
              "customcommands: matching outer quotes are stripped from description");
    }
    // `descriptionX:` 不是 description 键；冒号后无空白也不算
    {
        const QString doc = QStringLiteral(
            "---\n"
            "descriptionX: 不该取这行\n"
            "---\n"
            "body\n");
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("x.md"), doc);
        check(cmd.description == QStringLiteral("body"),
              "customcommands: descriptionX is not the description key; falls back to body");
    }
    // 无 frontmatter：整份内容都是正文，description 取正文首行
    {
        const QString doc = QStringLiteral("第一行就是说明\n第二行正文\n");
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("plain.md"), doc);
        check(cmd.name == QStringLiteral("plain"), "customcommands: no-frontmatter name");
        check(cmd.body == QStringLiteral("第一行就是说明\n第二行正文"),
              "customcommands: without frontmatter the whole file is the body");
        check(cmd.description == QStringLiteral("第一行就是说明"),
              "customcommands: a missing description falls back to the first body line");
    }
    // 没有闭合的 ---：整体视为正文（与 SKILL.md 解析同口径）
    {
        const QString doc = QStringLiteral("---\ndescription: x\n正文\n");
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("open.md"), doc);
        check(cmd.body.startsWith(QStringLiteral("---")),
              "customcommands: an unclosed frontmatter is treated as body");
    }
    // 空正文：不注册
    {
        const CustomCommands::Command cmd = CustomCommands::parseDocument(
            QStringLiteral("empty.md"), QStringLiteral("---\ndescription: x\n---\n\n"));
        check(cmd.name.isEmpty(), "customcommands: a command with an empty body is refused");
    }
    // 保留名：解析即拒
    {
        const CustomCommands::Command cmd = CustomCommands::parseDocument(
            QStringLiteral("help.md"), QStringLiteral("hi\n"));
        check(cmd.name.isEmpty(), "customcommands: parseDocument refuses reserved names too");
    }
    // CRLF + BOM
    {
        const QString doc = QString(QChar(0xFEFF)) + QStringLiteral(
            "---\r\ndescription: crlf\r\n---\r\nbody line\r\n");
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("win.md"), doc);
        check(cmd.description == QStringLiteral("crlf"),
              "customcommands: CRLF frontmatter parses");
        check(cmd.body == QStringLiteral("body line"),
              "customcommands: CRLF body is trimmed cleanly");
    }
    // description 过长截断（60 码元 + ...）
    {
        const QString longLine(100, QLatin1Char('a'));
        const CustomCommands::Command cmd =
            CustomCommands::parseDocument(QStringLiteral("long.md"), longLine);
        check(cmd.description.size() == 63 && cmd.description.endsWith(QStringLiteral("...")),
              "customcommands: a long derived description is truncated to 60 + ...");
    }
}

// ---- ③ 模板展开 ----
void testExpand()
{
    using CustomCommands::expand;
    check(expand(QStringLiteral("请审查：$ARGUMENTS"), QStringLiteral("  diff  ")) 
              == QStringLiteral("请审查：diff"),
          "customcommands: $ARGUMENTS is replaced by the trimmed argument text");
    check(expand(QStringLiteral("A $1 B $2"), QStringLiteral("one two")) 
              == QStringLiteral("A one B two"),
          "customcommands: $1/$2 take positional arguments");
    check(expand(QStringLiteral("$1|$2|$3"), QStringLiteral("only")) 
              == QStringLiteral("only||"),
          "customcommands: out-of-range positional arguments expand to empty");
    check(expand(QStringLiteral("$ARGUMENTS and $1"), QStringLiteral("a b")) 
              == QStringLiteral("a b and a"),
          "customcommands: $ARGUMENTS and positional placeholders can mix");
    // 无占位符而参数非空：参数追加到末尾（空行分隔），不静默丢弃
    check(expand(QStringLiteral("do the thing"), QStringLiteral("with args")) 
              == QStringLiteral("do the thing\n\nwith args"),
          "customcommands: arguments are appended when the template has no placeholder");
    // 无占位符且无参数：原样
    check(expand(QStringLiteral("do the thing"), QString()) 
              == QStringLiteral("do the thing"),
          "customcommands: no placeholder and no arguments leaves the template intact");
    // 其余 $ 原样（$0 / $x / 孤立 $）
    check(expand(QStringLiteral("$0 $x $ end"), QStringLiteral("arg")) 
              == QStringLiteral("$0 $x $ end\n\narg"),
          "customcommands: unknown $-forms are preserved verbatim");
    // 占位符存在但参数为空：不追加、占位符替换成空串
    check(expand(QStringLiteral("run $ARGUMENTS now"), QString()) 
              == QStringLiteral("run  now"),
          "customcommands: an empty argument string expands $ARGUMENTS to empty");
    // positionalArgs 空白切分
    const QStringList pos = CustomCommands::positionalArgs(QStringLiteral("  a\tb  c "));
    check(pos.size() == 3 && pos.value(0) == QStringLiteral("a")
              && pos.value(1) == QStringLiteral("b") && pos.value(2) == QStringLiteral("c"),
          "customcommands: positional arguments split on runs of whitespace");
}

// ---- ④ /help 自定义段 ----
void testHelpSection()
{
    check(CustomCommands::renderHelpSection({}).isEmpty(),
          "customcommands: an empty command list renders no help section");

    CustomCommands::Command a;
    a.name = QStringLiteral("review");
    a.description = QStringLiteral("审查当前改动");
    CustomCommands::Command b;
    b.name = QStringLiteral("bare");
    const QString section = CustomCommands::renderHelpSection({ a, b });
    check(section.contains(QStringLiteral("/review - 审查当前改动")),
          "customcommands: the section lists /name - description");
    check(section.contains(QStringLiteral("/bare")),
          "customcommands: a description-less command is still listed");
    check(section.split(QLatin1Char('\n')).size() == 3,
          "customcommands: section = title + one line per command");

    // 插在内置清单尾注之前；无参形态逐字节不变（tst_slashcommands 的行数断言不受影响）
    const QString plain = SlashCommands::renderHelp();
    const QString withExtra = SlashCommands::renderHelp(section);
    check(withExtra.contains(section),
          "customcommands: the custom section appears in the rendered help");
    check(withExtra.startsWith(plain.left(plain.indexOf(QLatin1Char('\n')) + 1)),
          "customcommands: the builtin listing head is unchanged when a section is added");
    check(withExtra.endsWith(plain.mid(plain.lastIndexOf(QLatin1Char('\n')) + 1)),
          "customcommands: the footer line stays last");
    check(withExtra.indexOf(section) < withExtra.lastIndexOf(QLatin1Char('\n')),
          "customcommands: the custom section is inserted before the footer");
    check(plain.split(QLatin1Char('\n')).size() == 10,
          "customcommands: renderHelp() with no extra section keeps its pinned 10 lines");
}

// ---- ⑤ 目录单源 ----
void testCommandsDir()
{
    const QString root = QStringLiteral("D:/pkg/config");
    const QString store = LitePaths::storeRootFor(root);
    check(LitePaths::commandsDirFor(root) == store + QStringLiteral("/commands"),
          "customcommands: commands dir is <root>/.lite-harness/commands");
    check(LitePaths::commandsDirFor(root) != LitePaths::skillsDirFor(root),
          "customcommands: commands dir is distinct from the skills dir");
    check(LitePaths::commandsDirFor(root) != LitePaths::sessionsRootFor(root),
          "customcommands: commands dir is a global sibling of sessions (not per-session)");
}

// ---- ⑥ 接线与隔离（读源码） ----
void testWiringAndIsolation()
{
    bool okHeader = false;
    bool okLoop = false;
    bool okCmds = false;
    bool okCatalog = false;
    bool okPaths = false;
    const QString header = readRepoFile(QStringLiteral("src/CustomCommands.h"), &okHeader);
    const QString loop = readRepoFile(QStringLiteral("src/AgentLoop.cpp"), &okLoop);
    const QString cmds = readRepoFile(QStringLiteral("src/AgentLoopCommands.cpp"), &okCmds);
    const QString catalog = readRepoFile(QStringLiteral("src/CommandCatalog.cpp"), &okCatalog);
    const QString paths = readRepoFile(QStringLiteral("src/LitePaths.h"), &okPaths);
    if (!okHeader || !okLoop || !okCmds || !okCatalog || !okPaths)
    {
        TestHarness::skip("customcommands: SKIP (repo sources unreadable at this path)\n");
        return;
    }

    // 纯头绝不 include AgentLoop.h（否则 moc + Qt6::Network 拖进 QtCore-only 测试目标）
    // 剥注释后判：头注释里「本头绝不 include AgentLoop.h」这句说明文字不能自证失败
    const QString headerCode = stripComments(header);
    check(!headerCode.contains(QStringLiteral("AgentLoop.h")),
          "customcommands: the pure header does not reach into AgentLoop.h");
    check(headerCode.contains(QStringLiteral("QCoreApplication::translate")),
          "customcommands: help text goes through translate (i18n)");

    // 扫描器走目录单源 + 解析走纯头（扫描口本批抽到 CommandCatalog.cpp：输入框 `/` 补全弹窗
    // 与 AgentLoop 共用同一份目录遍历，两处各抄一遍就是「补得出、发不出去」的分叉温床）
    check(cmds.contains(QStringLiteral("LitePaths::commandsDir()")),
          "customcommands: the scanner reads the commands dir through LitePaths");
    check(cmds.contains(QStringLiteral("CommandCatalog::scanDir")),
          "customcommands: AgentLoop::scanCommands delegates to the shared catalog scanner");
    check(catalog.contains(QStringLiteral("CustomCommands::parseDocument")),
          "customcommands: the scanner parses through the pure header");
    check(catalog.contains(QStringLiteral("canonicalFilePath")),
          "customcommands: the scanner keeps the escape guard (canonical path inside the root)");

    // 宿主接线：/help 带上自定义段、run() 入口重扫、展开在 goal 分流之前
    const QString loopCode = stripComments(loop);
    check(loopCode.contains(QStringLiteral("CustomCommands::renderHelpSection")),
          "customcommands: /help renders the custom command section");
    check(loopCode.contains(QStringLiteral("scanCommands()")),
          "customcommands: run() rescans the commands dir");
    const int expandAt = loopCode.indexOf(QStringLiteral("tryExpandUserCommand"));
    const int goalAt = loopCode.indexOf(QStringLiteral("m_goal.parseInput"));
    check(expandAt >= 0 && goalAt >= 0 && expandAt < goalAt,
          "customcommands: user commands expand after builtins and before goal routing");

    // LitePaths 派生口存在且走 storeRootFor（.lite-harness 中间层仍只拼一次）
    check(paths.contains(QStringLiteral("commandsDirFor")),
          "customcommands: LitePaths exposes commandsDirFor");
    check(paths.contains(QStringLiteral("QStringLiteral(\"commands\")")),
          "customcommands: the commands leaf is spelled once in LitePaths");
}

} // namespace

int tst_customcommands()
{
    const int before = TestHarness::failCount();

    testNameFromFileName();
    testParseDocument();
    testExpand();
    testHelpSection();
    testCommandsDir();
    testWiringAndIsolation();

    return TestHarness::failCount() - before;
}
