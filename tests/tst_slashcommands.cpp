// tst_slashcommands.cpp - direct tests for src/SlashCommands.h（用户斜杠命令单源）。
//
// 为什么这个套件存在：本批之前全仓没有命令注册表，`/goal` 是散在 GoalManager.cpp 里的字面量
// （`== "/goal"`、`startsWith("/goal ")` 以及与之长度耦合的 `mid(6)`）。加 `/help` 若直接再写
// 一份字面量，就成了第四处独立副本——命令名一改即静默错位（mid(6) 截掉真实参数首字符）。
// 本头收为单源后，本套件钉四件事：
//   ① 判定语义与改造前**逐字节等价**（GoalManager 回归面必须为零，尤其 argumentOf ≡ mid(6)）；
//   ② /help 渲染出的清单真的覆盖每条命令（漏一行即「有命令但清单里没有」）；
//   ③ 接线与隔离（读源码断言，tst_bubbleledger / tst_weboffload 同型先例）：
//      GoalManager 不再持字面量、宿主确实早退回显、两个信号共用同一个槽、
//      且本头绝不 include AgentLoop.h——后者一旦破防，moc + Qt6::Network 会被拖进
//      只链 Qt6::Core 的测试目标，整套判据从「可直测」退化为「零直测」。
//   ④ 回显走纯文本渲染（读源码）：清单的 '\n' 在纯头里是对的（②的 split==7 已钉），但气泡
//      默认 setMarkdown 会把软换行折叠成空格——「清单正确而界面挤成一行」两头都绿、只有
//      用户看得见，故必须在渲染层单独钉。
//
// i18n 口径：测试 exe 不建 QCoreApplication 实例（见 tst_worktree.cpp 的条件创建先例），
// 而 QCoreApplication::translate 在无实例时直接返回源文，故本套件断言的是**中文源文**——
// 这恰好让「源文改动」在 ctest 里可见，而英文译文的正确性由 .ts 审计与冒烟负责（登记边界）。
//
// 零夹具恒跑：不碰 IO、不读配置、不发网络，不依赖 LITE_TEST_TMPROOT。

#include "TestHarness.h"

#include "SlashCommands.h"

#include "AgentRecovery.h" // isToolFailureText：回显串绝不可命中失败前缀

#include <QChar>
#include <QFile>
#include <QString>
#include <QStringList>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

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
            if (c == QLatin1Char('\n')) { inLine = false; out += c; }
            continue;
        }
        if (inBlock)
        {
            if (c == QLatin1Char('*') && n == QLatin1Char('/')) { inBlock = false; ++i; }
            else if (c == QLatin1Char('\n')) { out += c; }
            continue;
        }
        if (inStr || inChr)
        {
            const QChar stop = inStr ? QLatin1Char('"') : QLatin1Char('\'');
            if (c == QLatin1Char('\\')) { out += c; if (i + 1 < src.size()) { out += src.at(++i); } continue; }
            if (c == stop) inStr = inChr = false;
            out += c;
            continue;
        }
        if (c == QLatin1Char('/') && n == QLatin1Char('/')) { inLine = true; ++i; continue; }
        if (c == QLatin1Char('/') && n == QLatin1Char('*')) { inBlock = true; ++i; continue; }
        if (c == QLatin1Char('"')) inStr = true;
        else if (c == QLatin1Char('\'')) inChr = true;
        out += c;
    }
    return out;
}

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

// ---- ① 命令名与判定：与改造前逐字节等价 ----
void testCommandNames()
{
    check(SlashCommands::goal() == QStringLiteral("/goal"),
          "slashcommands: goal command name keeps its exact literal");
    check(SlashCommands::help() == QStringLiteral("/help"),
          "slashcommands: help command name keeps its exact literal");
    check(SlashCommands::version() == QStringLiteral("/version"),
          "slashcommands: version command name keeps its exact literal");
    check(SlashCommands::about() == QStringLiteral("/about"),
          "slashcommands: about command name keeps its exact literal");
    check(SlashCommands::compact() == QStringLiteral("/compact"),
          "slashcommands: compact command name keeps its exact literal");
    // 五条命令两两互不相同：若有人把两个名字改成同值，宿主分支会互相遮蔽（先判者吞掉后者）
    check(SlashCommands::goal() != SlashCommands::help()
              && SlashCommands::goal() != SlashCommands::version()
              && SlashCommands::goal() != SlashCommands::compact()
              && SlashCommands::goal() != SlashCommands::about()
              && SlashCommands::help() != SlashCommands::version()
              && SlashCommands::help() != SlashCommands::compact()
              && SlashCommands::help() != SlashCommands::about()
              && SlashCommands::version() != SlashCommands::compact()
              && SlashCommands::version() != SlashCommands::about()
              && SlashCommands::compact() != SlashCommands::about(),
          "slashcommands: the five commands are pairwise distinct");
}

// ---- /about 渲染：软件简介 ----
// 与 /version 的分工必须钉住：/version 只答「什么版本」，/about 答「这是什么软件」，
// 而两者的版本行**同源**（renderAbout 首行直接复用 renderVersion，不另拼一遍品牌串）。
void testAboutRendering()
{
    const QString about = SlashCommands::renderAbout(QStringLiteral("s9.9.9"));
    check(about.contains(QStringLiteral("s9.9.9")),
          "slashcommands: renderAbout carries the injected version string verbatim");
    // 首行逐字等于 renderVersion 的输出：品牌+版本串的拼装点只允许有一个，
    // 哪天 renderVersion 改形态（加平台、加构建号），/about 必须跟着变而不是分叉。
    check(about.split(QLatin1Char('\n')).value(0)
              == SlashCommands::renderVersion(QStringLiteral("s9.9.9")),
          "slashcommands: renderAbout reuses renderVersion as its first line (single brand/version shape)");
    check(about.contains(QStringLiteral("lite-harness")),
          "slashcommands: renderAbout names the product");
    // 简介要真的说清「这是什么」：绑三个内容词而不是整句译文（译文不在 ctest 覆盖面内）
    check(about.contains(QStringLiteral("harness"))
              && about.contains(QStringLiteral("Qt6"))
              && about.contains(QStringLiteral("LLM")),
          "slashcommands: renderAbout actually describes what the software is");
    // 指路两条都在：命令清单入口 /help 与完整介绍入口（设置页「关于」）。
    // 少了前者用户不知道还有什么命令，少了后者这段简介就成了唯一（且更短）的说法。
    check(about.contains(SlashCommands::help()),
          "slashcommands: renderAbout points at /help for the command listing");
    check(about.contains(QStringLiteral("设置页")),
          "slashcommands: renderAbout points at the settings page for the full description");
    // 行数有界：版本行 + 定位 + 形态 + /help 指路 + 设置页指路 = 5。与 /help 清单那条同型，
    // 存在的意义就是「加了行但没人复核」。
    check(about.split(QLatin1Char('\n')).size() == 5,
          "slashcommands: about notice has the pinned line count");
    // 刻意不写具体 Qt 版本号（第三个版本字面量，工具链一改即过期，与版本号单源同族）
    check(!about.contains(QStringLiteral("Qt 6")) && !about.contains(QStringLiteral("Qt6 6")),
          "slashcommands: about never hardcodes a Qt toolchain version");
    // 空版本兜底：与 renderVersion 同一条红线（首行不得悬空成「lite-harness 」带尾空格）
    const QString empty = SlashCommands::renderAbout(QString());
    check(empty.split(QLatin1Char('\n')).value(0) == SlashCommands::renderVersion(QString()),
          "slashcommands: about falls back through renderVersion when the version is unset");
    check(!empty.endsWith(QLatin1Char(' ')) && empty.contains(QStringLiteral("未知")),
          "slashcommands: about with an unset version shows the placeholder, not a husk");
    // 回显串绝不命中失败前缀（与 /help /version 同一条红线），且不是单行——它是分行简介
    check(!RecoveryRules::isToolFailureText(about) && !RecoveryRules::isToolFailureText(empty),
          "slashcommands: about output never looks like a tool failure string");
    check(about.contains(QLatin1Char('\n')),
          "slashcommands: about is a multi-line notice (the plain-text channel keeps its breaks)");
}

// ---- /version 渲染：版本串由宿主传入，本头不碰 LITE_VERSION 宏 ----
void testVersionRendering()
{
    // 正常形态：传入的版本串逐字出现在输出里（本仓运行时真值是 s 前缀串，此处用构造串断言）
    const QString shown = SlashCommands::renderVersion(QStringLiteral("s9.9.9"));
    check(shown.contains(QStringLiteral("s9.9.9")),
          "slashcommands: renderVersion carries the injected version string verbatim");
    check(shown.contains(QStringLiteral("lite-harness")),
          "slashcommands: renderVersion names the product (same shape as the sidebar footer)");
    // 空串兜底：applicationVersion() 未设时不得输出「lite-harness 」这种带尾空格的空值——
    // 用户敲 /version 就是来看版本的，静默空值比报错更糟。
    const QString empty = SlashCommands::renderVersion(QString());
    check(!empty.endsWith(QLatin1Char(' ')),
          "slashcommands: an unset version never leaves a trailing-space husk");
    check(empty.contains(QStringLiteral("未知")),
          "slashcommands: an unset version falls back to the placeholder");
    check(empty != SlashCommands::renderVersion(QStringLiteral("s9.9.9")),
          "slashcommands: the unset form differs from a real version");
    // 回显串不得命中失败前缀（与 /help 同一条红线）
    check(!RecoveryRules::isToolFailureText(shown) && !RecoveryRules::isToolFailureText(empty),
          "slashcommands: version output never looks like a tool failure string");
    // 单行输出：/version 只报版本，不该混进清单或多行换行
    check(!shown.contains(QLatin1Char('\n')),
          "slashcommands: version notice is a single line");
}

void testBareAndArgument()
{
    // isBare：精确相等，`/goalx` 与 `/goal ` （尾空格，宿主已 trim 故不该出现）都不算裸命令
    check(SlashCommands::isBare(QStringLiteral("/goal"), SlashCommands::goal()),
          "slashcommands: bare /goal matches");
    check(!SlashCommands::isBare(QStringLiteral("/goalx"), SlashCommands::goal()),
          "slashcommands: /goalx is not bare /goal");
    check(!SlashCommands::isBare(QStringLiteral("/goal x"), SlashCommands::goal()),
          "slashcommands: /goal with argument is not bare");
    check(!SlashCommands::isBare(QString(), SlashCommands::goal()),
          "slashcommands: empty is not a command");

    // hasArgument：命令后必须紧跟空白——`/goalx` 不命中，这正是旧 startsWith("/goal ") 的语义
    check(SlashCommands::hasArgument(QStringLiteral("/goal clear"), SlashCommands::goal()),
          "slashcommands: /goal clear is the argument form");
    check(!SlashCommands::hasArgument(QStringLiteral("/goal"), SlashCommands::goal()),
          "slashcommands: bare form is not the argument form");
    check(!SlashCommands::hasArgument(QStringLiteral("/goalx y"), SlashCommands::goal()),
          "slashcommands: /goalx y does not match /goal prefix");
    check(!SlashCommands::hasArgument(QStringLiteral("go"), SlashCommands::goal()),
          "slashcommands: shorter-than-command input does not match");
    // 大小写敏感是刻意的：宿主不做 lower，`/GOAL` 当普通消息发给模型（与改造前一致）
    check(!SlashCommands::isBare(QStringLiteral("/GOAL"), SlashCommands::goal()),
          "slashcommands: command matching stays case-sensitive as before");
}

void testArgumentOfMatchesLegacyMid()
{
    // 红线：GoalManager 旧写法是 `stripped.mid(6).trimmed()`，6 与 "/goal " 长度耦合。
    // argumentOf 用 goal().size()+1 现算，必须与旧式**逐字节等价**，否则本批就是行为回归。
    const QStringList cases = {
        QStringLiteral("/goal clear"),
        QStringLiteral("/goal   spaced  out  "),
        QStringLiteral("/goal x"),
        QStringLiteral("/goal 已达成则停"),
        QStringLiteral("/goal "),
        QStringLiteral("/goal"),
        QStringLiteral("/goal a b c"),
    };
    for (const QString &input : cases)
    {
        const qsizetype legacy = SlashCommands::goal().size() + 1; // 旧写死的 6
        const QString legacyValue = input.mid(legacy).trimmed();
        check(SlashCommands::argumentOf(input, SlashCommands::goal()) == legacyValue,
              "slashcommands: argumentOf is byte-identical to the legacy mid(6).trimmed()");
    }
    // 内部多余空格由 trimmed 收掉、但词间空格保留（参数是目标条件文本，不能压掉）
    check(SlashCommands::argumentOf(QStringLiteral("/goal a  b"), SlashCommands::goal())
              == QStringLiteral("a  b"),
          "slashcommands: inner spacing of the condition is preserved");
}

// ---- ② /help 渲染：清单确实覆盖每条命令，且不被误判为失败 ----
void testRenderHelpCoversCommands()
{
    const QString help = SlashCommands::renderHelp();
    check(!help.isEmpty(), "slashcommands: renderHelp produces text");
    check(help.contains(SlashCommands::help()),
          "slashcommands: the listing mentions /help itself");
    check(help.contains(SlashCommands::goal()),
          "slashcommands: the listing mentions /goal");
    // 六个别名逐个在场——漏一个即「有该用法但清单没教」
    const QStringList aliases = { QStringLiteral("clear"), QStringLiteral("stop"),
        QStringLiteral("off"), QStringLiteral("reset"),
        QStringLiteral("none"), QStringLiteral("cancel") };
    for (const QString &alias : aliases)
    {
        check(help.contains(alias),
              "slashcommands: the listing carries every /goal clear alias");
    }
    // 回显串绝不能命中失败前缀，否则宿主 ok=false、气泡按失败渲染
    check(!RecoveryRules::isToolFailureText(help),
          "slashcommands: help output never looks like a tool failure string");
    // 无 QCoreApplication 实例时 translate 返回源文：本套件断言的中文源文在此可见
    check(help.contains(QStringLiteral("可用命令")),
          "slashcommands: help renders the Chinese source text without an app instance");
    // 行数有界：标题 + 8 条命令行 + 尾注 = 10。此前依次钉过 6→7→8→9，本批加 /clear 同步——
    // 这条断言的存在意义就是「加了命令但清单没跟着改」与「清单改了但没人复核」都当场红。
    check(help.split(QLatin1Char('\n')).size() == 10,
          "slashcommands: help listing has the pinned line count (add a case when a command lands)");
    // 清单必须覆盖 /compact：这条与前两条不同，它**会**调模型，漏行即「命令能用但清单没教」
    check(help.contains(SlashCommands::compact()),
          "slashcommands: the listing mentions /compact");
    // 清单必须覆盖 /about：/about 是零模型回显（与 /help /version 同族），漏行即「命令能用但清单没教」
    check(help.contains(SlashCommands::about()),
          "slashcommands: the listing mentions /about");
    // 清单必须覆盖 /clear：破坏性最强的一条（历史不可恢复），漏行即「命令能用但清单没教」；
    // 措辞两半都要在（清什么 + 会话本体保留），用户误触前至少在清单里见过代价与边界
    check(help.contains(SlashCommands::clear()),
          "slashcommands: the listing mentions /clear");
    check(help.contains(QStringLiteral("不可恢复")) && help.contains(QStringLiteral("会话本体保留")),
          "slashcommands: the /clear listing states irreversibility and what is kept");
    // /clear 排在 entries 末位（破坏性最强放最后，/goal 用法行之前）：位置一挪，行数钉
    // 与「同族回显聚前段」的先后钉都失锚——显式登记插入纪律
    check(help.indexOf(SlashCommands::clear()) > help.indexOf(SlashCommands::goal()),
          "slashcommands: /clear is listed after /goal (most destructive at the end)");
    // /about 排在 /compact 之前（同族回显聚在清单前段）。这条钉的是**插入位置**而非只有存在性：
    // 位置一挪，下面按 value(4) 取 /compact 行的断言就会取错行而假绿/假红，故显式登记先后。
    check(help.indexOf(SlashCommands::about()) < help.indexOf(SlashCommands::compact()),
          "slashcommands: /about is listed before /compact (echo commands group together)");
    // 代价必须在清单里说出来：/help /version /about 是零模型调用，/compact 不是。用户若以为四条
    // 一样免费，就会在长会话里反复敲它，反而多烧 token。措辞改动即断言变红（刻意绑「模型」
    // 与「摘要」两个词，而不是绑整句译文——译文本身不在 ctest 覆盖面内）。
    const QString compactLine = help.split(QLatin1Char('\n')).value(4);
    check(compactLine.contains(SlashCommands::compact())
              && compactLine.contains(QStringLiteral("模型"))
              && compactLine.contains(QStringLiteral("摘要")),
          "slashcommands: the /compact listing line states it costs one model call");
    // 清单必须覆盖 /version：漏一行即「命令能用但清单没教」，与 /help 自身那条同源风险
    check(help.contains(SlashCommands::version()),
          "slashcommands: the listing mentions /version");
    // 命令名是用户要照着敲的字面量，不得被翻译路径改写（源文里 /goal 前后是空格与冒号）
    check(help.contains(QStringLiteral("/help -")),
          "slashcommands: command names are emitted verbatim, not wrapped or altered");
}

// ---- ③ 接线与隔离（读源码） ----
void testWiringAndIsolation()
{
    bool okHeader = false;
    bool okGoal = false;
    bool okLoop = false;
    bool okPage = false;
    bool okReq = false;
    bool okHist = false;
    const QString header = readRepoFile(QStringLiteral("src/SlashCommands.h"), &okHeader);
    const QString goalMgr = readRepoFile(QStringLiteral("src/GoalManager.cpp"), &okGoal);
    const QString loop = readRepoFile(QStringLiteral("src/AgentLoop.cpp"), &okLoop);
    const QString page = readRepoFile(QStringLiteral("src/ChatSessionPage.cpp"), &okPage);
    const QString req = readRepoFile(QStringLiteral("src/AgentLoopRequest.cpp"), &okReq);
    const QString hist = readRepoFile(QStringLiteral("src/AgentLoopHistory.cpp"), &okHist);
    if (!okHeader || !okGoal || !okLoop || !okPage || !okReq || !okHist)
    {
        TestHarness::skip("slashcommands: SKIP (repo sources unreadable at this path)\n");
        return;
    }

    // 隔离红线：本头绝不 include AgentLoop.h——那会把 moc + Qt6::Network 拖进 QtCore-only
    // 测试目标，本套件整套判据从「可直测」退化为「零直测」（ToolSchema.h 当年抽头同一理由）。
    const QString headerCode = stripComments(header);
    check(!headerCode.contains(QStringLiteral("AgentLoop.h")),
          "slashcommands: the pure header does not reach into AgentLoop.h");
    check(headerCode.contains(QStringLiteral("QCoreApplication::translate")),
          "slashcommands: help text goes through translate (i18n), not a hardcoded English string");

    // GoalManager 不再自己持字面量，且取参不再写死长度
    const QString goalCode = stripComments(goalMgr);
    check(!goalCode.contains(QStringLiteral("\"/goal\"")),
          "slashcommands: GoalManager.cpp no longer carries the /goal literal");
    check(!goalCode.contains(QStringLiteral("\"/goal \"")),
          "slashcommands: GoalManager.cpp no longer carries the /goal-with-space literal");
    check(!goalCode.contains(QStringLiteral("mid(6)")),
          "slashcommands: GoalManager.cpp no longer uses the length-coupled mid(6)");
    check(goalCode.contains(QStringLiteral("SlashCommands::goal()")),
          "slashcommands: GoalManager reads the command name from the single source");
    check(goalCode.contains(QStringLiteral("SlashCommands::argumentOf")),
          "slashcommands: GoalManager takes arguments through the single source");

    // 宿主确实早退，且走的是本地回显信号（不是把 /help 发给模型）
    const QString loopCode = stripComments(loop);
    check(loopCode.contains(QStringLiteral("SlashCommands::renderHelp")),
          "slashcommands: the host renders help through SlashCommands");
    check(loopCode.contains(QStringLiteral("emit commandNotice")),
          "slashcommands: help is echoed locally via commandNotice");
    // /clear 接线三钉：run() 拦截走单源且只发请求信号（确认交互归 UI 层）；clearSession
    // 执行体长在 history TU 且显式删盘上文件（persistHistory 对 size()<=1 早退不写盘，
    // 不删则重启恢复把清掉的消息读回，「清空」名存实亡）；页面侧有确认框接线
    check(loopCode.contains(QStringLiteral("SlashCommands::clear()")),
          "slashcommands: the host intercepts /clear through the single source");
    check(loopCode.contains(QStringLiteral("emit sessionClearRequested")),
          "slashcommands: /clear only emits a request signal (confirmation lives in the UI layer)");
    const QString histCode = stripComments(hist);
    check(histCode.contains(QStringLiteral("void AgentLoop::clearSession")),
          "slashcommands: clearSession lives in the history TU");
    check(histCode.contains(QStringLiteral("remove(historyPath)")),
          "slashcommands: clearSession removes the on-disk history file");
    check(histCode.contains(QStringLiteral("isSafeTranscriptPath")),
          "slashcommands: transcript cleanup reuses the replay path guard (no traversal)");
    check(stripComments(page).contains(QStringLiteral("confirmClearSession")),
          "slashcommands: the page wires sessionClearRequested to a confirmation dialog");
    check(loopCode.indexOf(QStringLiteral("SlashCommands::renderHelp"))
              < loopCode.indexOf(QStringLiteral("m_goal.parseInput")),
          "slashcommands: the /help branch precedes goal routing (goal kinds stay untouched)");

    // /version 接线：宿主必须取运行时 applicationVersion()（版本号单源），不得写死版本字面量。
    check(loopCode.contains(QStringLiteral("SlashCommands::renderVersion")),
          "slashcommands: the host renders /version through SlashCommands");
    check(loopCode.contains(QStringLiteral("QCoreApplication::applicationVersion()")),
          "slashcommands: /version reads the runtime version, not a hardcoded literal");
    check(loopCode.indexOf(QStringLiteral("SlashCommands::renderVersion"))
              < loopCode.indexOf(QStringLiteral("m_goal.parseInput")),
          "slashcommands: the /version branch also precedes goal routing");

    // /about 接线（本批新增）：宿主必须走纯头渲染 + 运行时版本串，且同样早退于 goal 分流之前。
    check(loopCode.contains(QStringLiteral("SlashCommands::renderAbout")),
          "slashcommands: the host renders /about through SlashCommands");
    check(loopCode.indexOf(QStringLiteral("SlashCommands::renderAbout"))
              < loopCode.indexOf(QStringLiteral("m_goal.parseInput")),
          "slashcommands: the /about branch precedes goal routing");
    // 宿主不得自己拼简介文本（品牌/版本/指路串只在纯头一处），也不得写死版本字面量：
    // 抄一份就等于把 /about 从「可直测」降级成「只有源码里那份渲染函数在测」。
    const qsizetype aboutAt = loopCode.indexOf(QStringLiteral("SlashCommands::renderAbout"));
    check(aboutAt >= 0
              && !loopCode.mid(aboutAt, 200).contains(QStringLiteral("QStringLiteral(\"lite-harness")),
          "slashcommands: the host never re-assembles the about text next to renderAbout");

    // 架构红线（本批 renderVersion 收参而非取宏的根因）：纯头绝不引用 LITE_VERSION——
    // 该宏只注入主目标（CMakeLists.txt:106），lite-harness-tests 没有（L190/L196），
    // 头里一旦引用，测试目标直接编译不过。剥注释后断言，免得注释里的说明文字自证失败。
    check(!headerCode.contains(QStringLiteral("LITE_VERSION")),
          "slashcommands: the pure header never touches the LITE_VERSION macro");

    // 两个信号共用同一个槽：那份 isRunning() 两形态处理只允许出现一份实现
    const QString pageCode = stripComments(page);
    check(pageCode.contains(QStringLiteral("&AgentLoop::goalNotice, this, &ChatSessionPage::showLocalNotice")),
          "slashcommands: goalNotice shares the named slot");
    check(pageCode.contains(QStringLiteral("&AgentLoop::commandNotice, this, &ChatSessionPage::showLocalNotice")),
          "slashcommands: commandNotice shares the same slot");
    const QString slotSignature = QStringLiteral("void ChatSessionPage::showLocalNotice(");
    int occurrences = 0;
    for (int at = pageCode.indexOf(slotSignature); at >= 0;
         at = pageCode.indexOf(slotSignature, at + 1))
        ++occurrences;
    check(occurrences == 1,
          "slashcommands: exactly one showLocalNotice definition (no duplicated running/idle logic)");

    // ---- /compact 接线（本批新增，两条否定式是重点） ----
    // 手动压缩与批尾那条 compact 工具路径共用同一个引擎口 compactHistoryAsync（复用而非
    // 再造第二套压缩机器），但**绝不能**带上批尾路径的续跑副作用：批尾压缩完必须
    // startChatRequest 把本轮跑完（那是模型自己调的工具、回合还没结束），而用户敲 /compact
    // 时回合早已结束，续跑等于凭空多烧一整轮 token——正好背离本命令「省 token」的目的。
    const QString reqCode = stripComments(req);
    const qsizetype compactAt = reqCode.indexOf(QStringLiteral("void AgentLoop::compactNow("));
    check(compactAt >= 0,
          "slashcommands: compactNow is defined in AgentLoopRequest.cpp (next to the other compact paths)");
    const QString compactBody = reqCode.mid(
        compactAt, reqCode.indexOf(QStringLiteral("void AgentLoop::setRunning("), compactAt) - compactAt);

    check(compactBody.contains(QStringLiteral("compactHistoryAsync")),
          "slashcommands: /compact reuses the compact engine's single entry, no second pipeline");
    check(!compactBody.contains(QStringLiteral("startChatRequest")),
          "slashcommands: manual compaction must NOT continue the turn (that would burn a whole extra round)");

    // 空会话卫兵：compactHistoryAsync 没有 reactiveCompactAsync 那样的空 conversation 短路，
    // 缺这道卫兵则空历史白烧一次摘要、还把会话替换成一条无信息量的摘要（越压越亏）。
    check(compactBody.contains(QStringLiteral("m_messages.size() <= 1")),
          "slashcommands: /compact short-circuits on an empty conversation (no wasted summary call)");

    // 顺序红线：回显必须**先于** setRunning(true)。showLocalNotice 摘「处理中…」占位泡的判据
    // 是 `!isRunning() && m_currentBubble`（s17 Gate2 MAJOR-A），反过来写占位泡不会被摘、
    // 且本路径无人 finishStreaming → 界面永久悬在转圈。
    const qsizetype noticeAt = compactBody.indexOf(QStringLiteral("emit commandNotice"));
    const qsizetype runAt = compactBody.indexOf(QStringLiteral("setRunning(true)"));
    check(noticeAt >= 0 && runAt >= 0 && noticeAt < runAt,
          "slashcommands: /compact echoes before taking the running flag (placeholder bubble must be removed)");

    // 在途句柄必须挂 m_sideRequest：否则用户按停止无法取消这次摘要请求。
    check(compactBody.contains(QStringLiteral("m_sideRequest = req")),
          "slashcommands: /compact parks its in-flight request so stop() can cancel it");

    // 焦点三级回落的第三级必须在：m_activeRequest 赋值点晚于本命令的早退分支，重启/切会话后
    // 敲裸 /compact 时它是空串，摘要的 "Current user request" 会整个空掉（真机实测踩过）。
    // 缺这级回落时前两级看起来"也还行"，只有换会话重启才暴露，故必须钉住。
    check(compactBody.contains(QStringLiteral("displayTextOf")),
          "slashcommands: bare /compact recovers the anchor request from the last user message");
    check(compactBody.contains(QStringLiteral("applyCompressedConversation"))
              && compactBody.contains(QStringLiteral("persistHistory")),
          "slashcommands: /compact writes the compressed history back and persists it");

    // 宿主确实早退（不把 /compact 发给模型），且位置在 goal 分流之前（与 /help /version 同型）
    check(loopCode.contains(QStringLiteral("SlashCommands::compact()"))
              && loopCode.contains(QStringLiteral("compactNow(")),
          "slashcommands: the host routes /compact to compactNow instead of the model");
    check(loopCode.indexOf(QStringLiteral("SlashCommands::compact()"))
              < loopCode.indexOf(QStringLiteral("m_goal.parseInput")),
          "slashcommands: the /compact branch precedes goal routing");
}

// ---- ④ 本地回显按纯文本渲染（读源码，tst_bubbleledger 同型） ----
// 为什么必须钉在渲染层：②已经保证纯头产出的是 7 行 '\n' 文本，但 `setContent` 对
// Assistant 角色无条件走 setMarkdown，而 CommonMark 把单个换行判为**软换行**、渲染时折叠成
// 空格——用户实测 /help 七行清单在界面上挤成一行「肉眼无法区分」。纯头那边没得改（'\n'
// 本来就是对的），能改的只有渲染通道，所以 ② 全绿也拦不住这个 bug，必须另设断言。
// 顺带一条同源危害：/goal 回显原样带上用户写的目标条件，走 markdown 会把其中的 * _ `
// 当强调语法静默改写，用户看到的不是自己写的那句话。
void testNoticeRendersAsPlainText()
{
    bool okBubble = false;
    bool okBubbleHdr = false;
    bool okPage = false;
    const QString bubble = readRepoFile(QStringLiteral("src/MessageBubbleWidget.cpp"), &okBubble);
    const QString bubbleHdr = readRepoFile(QStringLiteral("src/MessageBubbleWidget.h"), &okBubbleHdr);
    const QString page = readRepoFile(QStringLiteral("src/ChatSessionPage.cpp"), &okPage);
    if (!okBubble || !okBubbleHdr || !okPage)
    {
        TestHarness::skip("slashcommands: SKIP (repo sources unreadable at this path)\n");
        return;
    }

    const QString bubbleCode = stripComments(bubble);
    const QString hdrCode = stripComments(bubbleHdr);
    const QString pageCode = stripComments(page);

    // 开关存在且默认 true：既有十余个 addMessage 调用点（模型回复、通知气泡）行为不变
    check(hdrCode.contains(QStringLiteral("bool asMarkdown = true")),
          "slashcommands: setContent gains an asMarkdown switch defaulting to markdown");

    // 纯文本支路真的按开关分流，不是无条件 setMarkdown
    check(bubbleCode.contains(QStringLiteral("m_role == User || !asMarkdown")),
          "slashcommands: the plain-text branch honors the switch");
    check(bubbleCode.contains(QStringLiteral("setPlainText(content)")),
          "slashcommands: notices reach setPlainText so newlines survive rendering");

    // 反向：Assistant 的 markdown 支路必须还在，否则等于把模型回复一起降级了
    check(bubbleCode.contains(QStringLiteral("setMarkdown(content)")),
          "slashcommands: the assistant markdown path is still wired (model replies unchanged)");

    // ---- 回显后必须真的滚到底（读源码，本批修的是「文本出来了但滚动条没动」） ----
    // 纯头那边已经保证输出是分行文本、渲染层也保证按纯文本画，但这两条全绿仍拦不住
    // 「视野停在插卡前的旧底部」：一次性插卡的高度要等 show → updateSize → setFixedSize →
    // LayoutRequest → updateScrollBars 才写进 range，而 doScrollToBottom 的同栈 setValue 与
    // m_settleTimer 的 singleShot(0) 补一拍都跑在这之前。流式回复靠后续每帧补滚掩盖了它，
    // /help /version /about /goal 这类一次性回显没有下一帧——只有真机看得见。
    // 故把「听 range 自己落地」这条接线钉在源码层：删掉 connect 即红，不必等人再报一次。
    check(pageCode.contains(QStringLiteral("QScrollBar::rangeChanged")),
          "slashcommands: the page re-settles when the scrollbar range finally lands");
    check(pageCode.contains(QStringLiteral("ScrollSettle::shouldSettleToBottom")),
          "slashcommands: that re-settle goes through the pure-header gate (not an ad-hoc condition)");
    // 程序化写值必须被 m_programmaticScroll 包住：range 变大造成的相对离底不是用户上翻，
    // 误判即永久停止跟随 + 凭空冒出回底钮（与本 bug 同形，且比它更难查）。
    const int rangeAt = pageCode.indexOf(QStringLiteral("QScrollBar::rangeChanged"));
    const QString rangeBody = rangeAt >= 0 ? pageCode.mid(rangeAt, 700) : QString();
    const int guardAt = rangeBody.indexOf(QStringLiteral("m_programmaticScroll = true"));
    const int writeAt = rangeBody.indexOf(QStringLiteral("bar->setValue(maximum)"));
    check(guardAt >= 0 && writeAt >= 0 && guardAt < writeAt,
          "slashcommands: the deferred settle wraps its setValue in the programmatic-scroll guard");
    // 否定式：本回调只写一次值，绝不再跑一遍全列 activate——那会把「每次 range 变化」
    // 变成一次完整布局 pass，与 30ms 合并窗口的节流意图正面冲突。
    check(!rangeBody.contains(QStringLiteral("activate()")),
          "slashcommands: the range-settle path must not re-run a full layout pass");

    // 回显这条通道显式关掉 markdown，且页面侧必须把开关透传到气泡而非只挂在签名上
    check(pageCode.contains(
              QStringLiteral("addMessage(MessageBubbleWidget::Role::Assistant, text, false)")),
          "slashcommands: showLocalNotice asks for plain-text rendering");
    check(pageCode.contains(QStringLiteral("setContent(content, asMarkdown)")),
          "slashcommands: addMessage forwards the switch down to the bubble");

    // 否定式（本批最容易改错的一处）：`*Error:*` 那条通知要的就是 markdown 加粗，
    // 一刀切把 Assistant 全降纯文本会让它变成字面星号。按行相邻判，容忍换行折行。
    const QString errAnchor = QStringLiteral("tr(\"*Error:* %1\")");
    const int at = pageCode.indexOf(errAnchor);
    check(at >= 0 && !pageCode.mid(at, errAnchor.size() + 40).contains(QStringLiteral(", false")),
          "slashcommands: the markdown-styled error bubble is not downgraded to plain text");
}

} // namespace

int tst_slashcommands()
{
    const int before = TestHarness::failCount();

    testCommandNames();
    testVersionRendering();
    testAboutRendering();
    testBareAndArgument();
    testArgumentOfMatchesLegacyMid();
    testRenderHelpCoversCommands();
    testWiringAndIsolation();
    testNoticeRendersAsPlainText();

    return TestHarness::failCount() - before;
}
