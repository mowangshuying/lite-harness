// tst_slashcommands.cpp - direct tests for src/SlashCommands.h（用户斜杠命令单源）。
//
// 为什么这个套件存在：本批之前全仓没有命令注册表，`/goal` 是散在 GoalManager.cpp 里的字面量
// （`== "/goal"`、`startsWith("/goal ")` 以及与之长度耦合的 `mid(6)`）。加 `/help` 若直接再写
// 一份字面量，就成了第四处独立副本——命令名一改即静默错位（mid(6) 截掉真实参数首字符）。
// 本头收为单源后，本套件钉三件事：
//   ① 判定语义与改造前**逐字节等价**（GoalManager 回归面必须为零，尤其 argumentOf ≡ mid(6)）；
//   ② /help 渲染出的清单真的覆盖每条命令（漏一行即「有命令但清单里没有」）；
//   ③ 接线与隔离（读源码断言，tst_bubbleledger / tst_weboffload 同型先例）：
//      GoalManager 不再持字面量、宿主确实早退回显、两个信号共用同一个槽、
//      且本头绝不 include AgentLoop.h——后者一旦破防，moc + Qt6::Network 会被拖进
//      只链 Qt6::Core 的测试目标，整套判据从「可直测」退化为「零直测」。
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
    check(SlashCommands::goal() != SlashCommands::help(),
          "slashcommands: the two commands are distinct");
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
    // 行数有界：标题 + 4 条命令 + 尾注 = 6。清单无限增长会撑爆气泡，也说明有人加了命令没测
    check(help.split(QLatin1Char('\n')).size() == 6,
          "slashcommands: help listing has the pinned line count (add a case when a command lands)");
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
    const QString header = readRepoFile(QStringLiteral("src/SlashCommands.h"), &okHeader);
    const QString goalMgr = readRepoFile(QStringLiteral("src/GoalManager.cpp"), &okGoal);
    const QString loop = readRepoFile(QStringLiteral("src/AgentLoop.cpp"), &okLoop);
    const QString page = readRepoFile(QStringLiteral("src/ChatSessionPage.cpp"), &okPage);
    if (!okHeader || !okGoal || !okLoop || !okPage)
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
    check(loopCode.indexOf(QStringLiteral("SlashCommands::renderHelp"))
              < loopCode.indexOf(QStringLiteral("m_goal.parseInput")),
          "slashcommands: the /help branch precedes goal routing (goal kinds stay untouched)");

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
}

} // namespace

int tst_slashcommands()
{
    const int before = TestHarness::failCount();

    testCommandNames();
    testBareAndArgument();
    testArgumentOfMatchesLegacyMid();
    testRenderHelpCoversCommands();
    testWiringAndIsolation();

    return TestHarness::failCount() - before;
}
