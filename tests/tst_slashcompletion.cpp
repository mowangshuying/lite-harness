// tst_slashcompletion.cpp —— 输入框 `/` 命令补全纯判据（SlashCompletion.h）+ 目录扫描口
// （CommandCatalog.cpp）+ 接线隔离（读源码）。
//
// 本套件钉五件事：
//   ① 上下文判定 context()：前导空白之后必须是 '/'、光标必须落在命令词内（含词尾）——
//      光标一过空白就进了参数区不再补全（否则会教用户补出一个发出去也不生效的命令）；
//   ② 前缀过滤 filter()：大小写不敏感前缀匹配、保持入参顺序、空前缀全量；
//   ③ 应用补全 apply()：token 换成 "/name "、光标落在空格之后、词后已跟空白时不插双空格；
//      上下键挪动 moveSelection() 环绕；
//   ④ 候选表 candidates()：内置五条（SlashCommands::entries() 单源）+ 自定义命令（追加在后）；
//   ⑤ 接线与隔离（读源码）：ChatMsgEdit 走 SlashCompletion 判据 + SlashCommandPopup 弹窗 +
//      Tab/Enter/Esc/上下键；弹窗不抢焦点（ToolTip + ShowWithoutActivating）；三主题 QSS 在位；
//      纯头不 include AgentLoop.h / QWidget。
//
// 零夹具恒跑：判据组不碰 IO（源码读仅走 LITE_REPO_ROOT，与 tst_slashcommands 同口径）；
// 另有一组目录扫描夹具判据（LITE_TEST_TMPROOT 门控，缺变量整组 SKIP 不计失败）。

#include "TestHarness.h"

#include "CommandCatalog.h"
#include "CustomCommands.h"
#include "ScopedTempRoot.h"
#include "SlashCommands.h"
#include "SlashCompletion.h"

#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QVector>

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

// 剥注释：断言「字面量已不在代码里」时必须只看代码，否则头注释里「绝不 include AgentLoop.h」
// 这类说明文字会自证失败（与 tst_slashcommands / tst_customcommands 同一份实现）。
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

QVector<SlashCompletion::Candidate> sampleCandidates()
{
    QVector<SlashCompletion::Candidate> all;
    all.append({QStringLiteral("help"), QStringLiteral("显示本命令清单")});
    all.append({QStringLiteral("review"), QStringLiteral("审查当前改动")});
    return all;
}

// ---- ① 上下文判定 ----
void testContext()
{
    using SlashCompletion::Context;

    // 空串 / 非斜杠开头：不活跃
    check(!SlashCompletion::context(QString(), 0).active,
          "slashcompletion: empty input is not a completion context");
    check(!SlashCompletion::context(QStringLiteral("hello"), 5).active,
          "slashcompletion: plain text is not a completion context");

    // 只敲一个 '/'：活跃，前缀为空（候选表全量）
    const Context bare = SlashCompletion::context(QStringLiteral("/"), 1);
    check(bare.active && bare.prefix.isEmpty() && bare.tokenStart == 0 && bare.tokenEnd == 1,
          "slashcompletion: a lone slash is active with an empty prefix");

    // 正常前缀
    const Context typed = SlashCompletion::context(QStringLiteral("/he"), 3);
    check(typed.active && typed.prefix == QStringLiteral("he") && typed.tokenEnd == 3,
          "slashcompletion: the typed prefix is taken up to the cursor");

    // 光标在 '/' 之前：不活跃
    check(!SlashCompletion::context(QStringLiteral("/he"), 0).active,
          "slashcompletion: a cursor before the slash is not active");

    // 前导空白之后仍是命令词（宿主按 trimmed 判 startsWith，故这里与宿主同口径）
    const Context indented = SlashCompletion::context(QStringLiteral("  /he"), 5);
    check(indented.active && indented.tokenStart == 2 && indented.prefix == QStringLiteral("he"),
          "slashcompletion: leading whitespace before the slash is still a command token");
    const Context newline = SlashCompletion::context(QStringLiteral("\n/he"), 4);
    check(newline.active && newline.tokenStart == 1,
          "slashcompletion: a leading newline is treated as leading whitespace");

    // 光标进了参数区（越过命令词尾的空白）：不活跃
    check(!SlashCompletion::context(QStringLiteral("/he arg"), 7).active,
          "slashcompletion: a cursor inside the arguments is not active");
    check(!SlashCompletion::context(QStringLiteral("/help "), 6).active,
          "slashcompletion: a trailing space ends the completion context");

    // 光标在词中间（词后还有参数）：仍活跃，token 覆盖整个命令词
    const Context mid = SlashCompletion::context(QStringLiteral("/he arg"), 3);
    check(mid.active && mid.prefix == QStringLiteral("he") && mid.tokenEnd == 3,
          "slashcompletion: a cursor inside the command word is active (token covers the word)");

    // 斜杠不在首个 token（前面已有正文）：不活跃——宿主只认整条消息开头的命令
    check(!SlashCompletion::context(QStringLiteral("hello /he"), 9).active,
          "slashcompletion: a slash in a later token is not a command");
    check(!SlashCompletion::context(QStringLiteral("多行\n/he"), 6).active,
          "slashcompletion: a slash on a later line is not a command");

    // 越界光标钳到文本末尾（不崩、按末尾判）
    const Context clamped = SlashCompletion::context(QStringLiteral("/he"), 99);
    check(clamped.active && clamped.prefix == QStringLiteral("he"),
          "slashcompletion: an out-of-range cursor is clamped to the end of the text");
}

// ---- ② 前缀过滤 ----
void testFilter()
{
    const QVector<SlashCompletion::Candidate> all = sampleCandidates();

    const QVector<SlashCompletion::Candidate> everything = SlashCompletion::filter(all, QString());
    check(everything.size() == 2 && everything.at(0).name == QStringLiteral("help")
              && everything.at(1).name == QStringLiteral("review"),
          "slashcompletion: an empty prefix keeps every candidate in order");

    const QVector<SlashCompletion::Candidate> he = SlashCompletion::filter(all, QStringLiteral("he"));
    check(he.size() == 1 && he.at(0).name == QStringLiteral("help"),
          "slashcompletion: the prefix filters by command name");

    // 大小写不敏感：敲 /HE 也看得到 /help（插入时仍用规范名）
    const QVector<SlashCompletion::Candidate> upper =
        SlashCompletion::filter(all, QStringLiteral("HE"));
    check(upper.size() == 1 && upper.at(0).name == QStringLiteral("help"),
          "slashcompletion: prefix matching is case-insensitive");

    check(SlashCompletion::filter(all, QStringLiteral("zzz")).isEmpty(),
          "slashcompletion: no match yields an empty candidate list");
    check(SlashCompletion::filter(all, QStringLiteral("elp")).isEmpty(),
          "slashcompletion: matching is by prefix, not by substring");
    const QVector<SlashCompletion::Candidate> re = SlashCompletion::filter(all, QStringLiteral("re"));
    check(re.size() == 1 && re.at(0).name == QStringLiteral("review"),
          "slashcompletion: custom command names filter like builtins");
}

// ---- ②' 前缀无匹配回落（中文 IME 场景）----
void testFilterOrAll()
{
    const QVector<SlashCompletion::Candidate> all = sampleCandidates();

    // 前缀有匹配：行为与 filter 一致
    const QVector<SlashCompletion::Candidate> he =
        SlashCompletion::filterOrAll(all, QStringLiteral("he"));
    check(he.size() == 1 && he.at(0).name == QStringLiteral("help"),
          "slashcompletion: a matching prefix filters like filter()");

    // 前缀无匹配：回落全部候选而非空表——中文 IME 会把字母转成汉字前缀（真机实测
    // 敲 /h 上屏成 /好），若此时菜单消失，用户的感知就是「敲 / 没有菜单」
    const QVector<SlashCompletion::Candidate> fallback =
        SlashCompletion::filterOrAll(all, QStringLiteral("好"));
    check(fallback.size() == 2,
          "slashcompletion: an unmatched (e.g. IME-converted) prefix falls back to all candidates");

    // 空前缀：全部
    check(SlashCompletion::filterOrAll(all, QString()).size() == 2,
          "slashcompletion: an empty prefix keeps every candidate");
}

// ---- ③ 应用补全 + 选中项移动 ----
void testApplyAndSelection()
{
    // 词尾即文本尾：补出 "/help " 并带一个尾空格（好接着敲参数）
    const SlashCompletion::Context atEnd = SlashCompletion::context(QStringLiteral("/he"), 3);
    const SlashCompletion::Applied applied =
        SlashCompletion::apply(QStringLiteral("/he"), atEnd, QStringLiteral("help"));
    check(applied.text == QStringLiteral("/help "),
          "slashcompletion: apply replaces the token with the slash name plus a trailing space");
    check(applied.cursorPos == 6,
          "slashcompletion: the caret lands right after the inserted space");
    check(applied.replacement == QStringLiteral("/help "),
          "slashcompletion: the replacement segment is the slash name plus a space");

    // 光标在词中间、词后已有参数：复用原有空白，不插双空格
    const SlashCompletion::Context mid = SlashCompletion::context(QStringLiteral("/he arg"), 3);
    const SlashCompletion::Applied withArgs =
        SlashCompletion::apply(QStringLiteral("/he arg"), mid, QStringLiteral("help"));
    check(withArgs.text == QStringLiteral("/help arg"),
          "slashcompletion: an existing separator is reused (no double space)");
    check(withArgs.cursorPos == 6,
          "slashcompletion: the caret lands after the separator before the arguments");

    // 只敲 '/' 也能补全
    const SlashCompletion::Context bare = SlashCompletion::context(QStringLiteral("/"), 1);
    check(SlashCompletion::apply(QStringLiteral("/"), bare, QStringLiteral("review")).text
              == QStringLiteral("/review "),
          "slashcompletion: a lone slash completes to the chosen command");

    // 非活跃上下文：原样返回（不臆造补全）
    const SlashCompletion::Context inactive = SlashCompletion::context(QStringLiteral("hello"), 5);
    const SlashCompletion::Applied untouched =
        SlashCompletion::apply(QStringLiteral("hello"), inactive, QStringLiteral("help"));
    check(untouched.text == QStringLiteral("hello"),
          "slashcompletion: an inactive context is left untouched");

    // 选中项环绕
    check(SlashCompletion::moveSelection(0, 3, 1) == 1,
          "slashcompletion: down moves the selection forward");
    check(SlashCompletion::moveSelection(2, 3, 1) == 0,
          "slashcompletion: down wraps from the last item to the first");
    check(SlashCompletion::moveSelection(0, 3, -1) == 2,
          "slashcompletion: up wraps from the first item to the last");
    check(SlashCompletion::moveSelection(0, 1, 1) == 0,
          "slashcompletion: a single candidate stays selected");
    check(SlashCompletion::moveSelection(0, 0, 1) == -1,
          "slashcompletion: an empty candidate list yields no selection");
}

// ---- ④ 候选表（内置 + 自定义）----
void testCandidates()
{
    QVector<CustomCommands::Command> custom;
    CustomCommands::Command review;
    review.name = QStringLiteral("review");
    review.description = QStringLiteral("审查当前改动");
    review.body = QStringLiteral("看看 diff");
    custom.append(review);

    const QVector<SlashCompletion::Candidate> merged = SlashCompletion::candidates(custom);
    check(merged.size() == SlashCommands::entries().size() + custom.size(),
          "slashcompletion: candidates = builtin entries + custom commands");

    const QStringList expectedBuiltins = {
        QStringLiteral("help"), QStringLiteral("version"), QStringLiteral("about"),
        QStringLiteral("compact"), QStringLiteral("goal") };
    bool builtinsInOrder = true;
    for (int i = 0; i < expectedBuiltins.size(); ++i)
    {
        if (i >= merged.size() || merged.at(i).name != expectedBuiltins.at(i))
            builtinsInOrder = false;
    }
    check(builtinsInOrder,
          "slashcompletion: builtin candidates come first, in /help listing order");
    check(merged.last().name == QStringLiteral("review")
              && merged.last().description == QStringLiteral("审查当前改动"),
          "slashcompletion: custom commands are appended with their description");

    bool descriptionsPresent = true;
    for (const SlashCompletion::Candidate &candidate : merged)
    {
        if (candidate.description.isEmpty())
            descriptionsPresent = false;
    }
    check(descriptionsPresent, "slashcompletion: every candidate carries a description");

    // 候选表里不能带前导 '/'（与 CustomCommands::Command::name 同口径，插入时统一补）
    bool noSlashPrefix = true;
    for (const SlashCompletion::Candidate &candidate : merged)
    {
        if (candidate.name.startsWith(QLatin1Char('/')))
            noSlashPrefix = false;
    }
    check(noSlashPrefix, "slashcompletion: candidate names carry no leading slash");

    // 空 description 的自定义命令照样进候选（至少能补出命令名）
    QVector<CustomCommands::Command> bareCustom;
    CustomCommands::Command nameless;
    nameless.name = QStringLiteral("bare");
    nameless.body = QStringLiteral("正文");
    bareCustom.append(nameless);
    check(SlashCompletion::candidates(bareCustom).last().name == QStringLiteral("bare"),
          "slashcompletion: a custom command without a description is still a candidate");
}

// ---- ⑤ 描述单源：/help 清单与补全弹窗读同一张表 ----
void testEntriesSingleSource()
{
    const QVector<SlashCommands::Entry> entries = SlashCommands::entries();
    check(entries.size() == 6,
          "slashcompletion: the builtin metadata table lists six commands");

    const QString help = SlashCommands::renderHelp();
    for (const SlashCommands::Entry &entry : entries)
    {
        check(help.contains(QStringLiteral("%1 - %2").arg(entry.name, entry.description)),
              "slashcompletion: every completion entry is rendered by /help from the same table");
    }
    check(help.split(QLatin1Char('\n')).size() == 10,
          "slashcompletion: refactoring /help onto entries() keeps the pinned line count");

    const QStringList commandNames = { SlashCommands::help(), SlashCommands::version(),
                                       SlashCommands::about(), SlashCommands::compact(),
                                       SlashCommands::goal(), SlashCommands::clear() };
    bool namesMatch = true;
    for (int i = 0; i < commandNames.size() && i < entries.size(); ++i)
    {
        if (entries.at(i).name != commandNames.at(i))
            namesMatch = false;
    }
    check(namesMatch, "slashcompletion: entry names are the single-sourced command names");
}

// ---- ⑥ 接线与隔离（读源码）----
void testWiringAndIsolation()
{
    bool okCompletion = false;
    bool okPopupH = false;
    bool okPopupCpp = false;
    bool okChat = false;
    bool okChatH = false;
    bool okCatalog = false;
    const QString completion = readRepoFile(QStringLiteral("src/SlashCompletion.h"), &okCompletion);
    const QString popupH = readRepoFile(QStringLiteral("src/SlashCommandPopup.h"), &okPopupH);
    const QString popupCpp = readRepoFile(QStringLiteral("src/SlashCommandPopup.cpp"), &okPopupCpp);
    const QString chat = readRepoFile(QStringLiteral("src/ChatMsgEdit.cpp"), &okChat);
    const QString chatH = readRepoFile(QStringLiteral("src/ChatMsgEdit.h"), &okChatH);
    const QString catalog = readRepoFile(QStringLiteral("src/CommandCatalog.cpp"), &okCatalog);
    if (!okCompletion || !okPopupH || !okPopupCpp || !okChat || !okChatH || !okCatalog)
    {
        TestHarness::skip("slashcompletion: SKIP (repo sources unreadable at this path)\n");
        return;
    }

    // 纯头隔离：不拖 AgentLoop.h（Qt6::Network）也不拖 QWidget（Qt6::Widgets）进 QtCore-only 测试目标
    const QString completionCode = stripComments(completion);
    check(!completionCode.contains(QStringLiteral("AgentLoop.h")),
          "slashcompletion: the pure header does not reach into AgentLoop.h");
    check(!completionCode.contains(QStringLiteral("QWidget")),
          "slashcompletion: the pure header stays free of QtWidgets");
    check(!stripComments(popupH).contains(QStringLiteral("AgentLoop.h")),
          "slashcompletion: the popup header does not reach into AgentLoop.h");

    // 弹窗侧：不抢焦点（普通子覆盖层 + NoFocus，绝不用会 grab 键盘的 Qt::Popup/ToolTip
    // 窗口形态）+ 配色走 ThemeAware::followTheme（noqss 对齐批：原 SlashCommandPopup.qss
    // 链路退役，色板 popupLook 在弹窗 cpp 匿名区单源，不再加载任何 QSS 文件）
    const QString popupCode = stripComments(popupCpp);
    check(popupCode.contains(QStringLiteral("ThemeAware::followTheme")),
          "slashcompletion: the popup follows theme changes without QSS");
    check(!popupCode.contains(QStringLiteral("Qt::Popup"))
              && !popupCode.contains(QStringLiteral("Qt::ToolTip")),
          "slashcompletion: the popup never becomes a keyboard-grabbing top-level window");
    check(popupCode.contains(QStringLiteral("Qt::NoFocus")),
          "slashcompletion: the popup never takes focus (keyboard stays in the editor)");
    // 高度塌陷守卫（真机日志实锤：候选 5→1 重建后 adjustSize 给出 h=10 = 上下 padding + 边框，
    // 面板塌成一条缝，用户感知就是「只剩 1 条候选时菜单不弹出」；补 activate() 也压不住）：
    // showAbove 必须**显式算高**（行数×行高 + 上下 padding + 边框）后 setFixedSize，
    // 且行高/padding 与 rebuildRows 走同一对单源函数，别两处各写一遍算式
    check(popupCode.contains(QStringLiteral("m_rowsLayout->activate()")),
          "slashcompletion: setCandidates activates the layout after rebuilding rows");
    check(popupCode.contains(QStringLiteral("setFixedSize(width, height)")),
          "slashcompletion: showAbove pins an explicitly computed height");
    check(!popupCode.contains(QStringLiteral("adjustSize()")),
          "slashcompletion: showAbove never trusts adjustSize for the popup height");
    check(popupCode.contains(QStringLiteral("popupRowHeight()"))
              && popupCode.contains(QStringLiteral("popupPadding()")),
          "slashcompletion: the row height and padding have a single source for rows and panel math");

    // ChatMsgEdit 接线：判据走纯头、弹窗可见时吃掉导航键、补全走 QTextCursor 保撤销栈
    const QString chatCode = stripComments(chat);
    check(chatCode.contains(QStringLiteral("SlashCompletion::context")),
          "slashcompletion: the input editor decides the context through the pure header");
    check(chatCode.contains(QStringLiteral("SlashCompletion::filter")),
          "slashcompletion: the input editor filters candidates through the pure header");
    check(chatCode.contains(QStringLiteral("SlashCompletion::filterOrAll")),
          "slashcompletion: an unmatched prefix falls back to the full list (IME-converted letters)");
    check(chatCode.contains(QStringLiteral("SlashCompletion::apply")),
          "slashcompletion: the input editor applies completion through the pure header");
    check(chatCode.contains(QStringLiteral("SlashCommandPopup")),
          "slashcompletion: the input editor owns the completion popup");
    check(chatCode.contains(QStringLiteral("Qt::Key_Tab")),
          "slashcompletion: Tab accepts the selected candidate");
    check(chatCode.contains(QStringLiteral("Qt::Key_Escape")),
          "slashcompletion: Escape dismisses the popup");
    check(chatCode.contains(QStringLiteral("Qt::Key_Down"))
              && chatCode.contains(QStringLiteral("Qt::Key_Up")),
          "slashcompletion: Up/Down move the popup selection");
    // 中文 IME 把 `/` 键转成全角顿号「、」上屏（真机日志实锤 text=「、」cursor=1）——
    // 空输入框收到「、」/「／」提交时必须改写为半角 '/' 并触发补全刷新，
    // 否则中文输入法用户敲 `/` 永远看不到弹窗（opencode 是终端应用，没有这一层）
    check(chatCode.contains(QStringLiteral("commitString"))
              && chatCode.contains(QStringLiteral("、"))
              && chatCode.contains(QStringLiteral("／")),
          "slashcompletion: an IME fullwidth slash/comma commit is rewritten to '/' on an empty input");
    check(chatCode.contains(QStringLiteral("hideSlashCompletion")),
          "slashcompletion: the popup is hidden on send / focus loss / busy / hide");
    // 失焦收起必须豁免 ActiveWindow（真机日志实锤：外部窗口抢激活派发 FocusOut(ActiveWindow)
    // → 菜单被误收，用户感知「菜单闪一下就没了」；此刻输入框仍是本窗口焦点控件）
    check(chatCode.contains(QStringLiteral("Qt::ActiveWindowFocusReason")),
          "slashcompletion: app-deactivation focus-out does not dismiss the popup");
    check(chatCode.contains(QStringLiteral("CommandCatalog::scanDir")),
          "slashcompletion: candidates read the shared command catalog scanner");
    check(stripComments(chatH).contains(QStringLiteral("refreshSlashCompletion")),
          "slashcompletion: the editor declares its completion refresh entry");

    // 扫描口：判据走纯头、越界防护保留（与 AgentLoop 共用同一份实现）
    const QString catalogCode = stripComments(catalog);
    check(catalogCode.contains(QStringLiteral("CustomCommands::parseDocument")),
          "slashcompletion: the catalog scanner parses through the pure header");
    check(catalogCode.contains(QStringLiteral("canonicalFilePath")),
          "slashcompletion: the catalog scanner keeps the escape guard");

    // noqss 对齐批：三主题选中行色板在位（原读三主题 QSS 文件的守护断言随样式表退役，
    // 改钉代码单源——SlashCommandPopup.cpp 匿名区 popupLook 的三主题 selectedRow 色值：
    // light rgb(241,242,244) / dark rgb(74,74,74) / aod rgb(76,84,98)）
    check(popupCode.contains(QStringLiteral("l.selectedRow = QColor(241, 242, 244)")),
          "slashcompletion: light selected-row color present in code palette");
    check(popupCode.contains(QStringLiteral("l.selectedRow = QColor(74, 74, 74)")),
          "slashcompletion: dark selected-row color present in code palette");
    check(popupCode.contains(QStringLiteral("l.selectedRow = QColor(76, 84, 98)")),
          "slashcompletion: atomOneDark selected-row color present in code palette");
}

// ---- ⑦ 目录扫描口（夹具门控：缺 LITE_TEST_TMPROOT 整组 SKIP）----
void testCatalogScanFixture()
{
    ScopedTempRoot temp(QStringLiteral("slashcompletion"));
    if (!temp.isValid())
    {
        TestHarness::skip("slashcompletion: SKIP fixture group (LITE_TEST_TMPROOT unavailable)\n");
        return;
    }
    const QString commandsDir = temp.path() + QStringLiteral("/commands");
    QDir().mkpath(commandsDir);

    auto writeFile = [&commandsDir](const QString &name, const QString &content) {
        QFile file(commandsDir + QLatin1Char('/') + name);
        if (file.open(QIODevice::WriteOnly))
        {
            file.write(content.toUtf8());
            file.close();
        }
    };

    writeFile(QStringLiteral("review.md"),
              QStringLiteral("---\ndescription: 审查当前改动\n---\n请审查 $ARGUMENTS\n"));
    writeFile(QStringLiteral("b.md"), QStringLiteral("正文首行\n第二行\n"));
    writeFile(QStringLiteral("help.md"), QStringLiteral("与内置命令重名，应被拒收\n"));
    writeFile(QStringLiteral("bad name.md"), QStringLiteral("非法文件名，应被拒收\n"));
    writeFile(QStringLiteral("empty.md"), QStringLiteral("   \n"));
    writeFile(QStringLiteral("note.txt"), QStringLiteral("非 .md，应被忽略\n"));

    const QVector<CustomCommands::Command> scanned = CommandCatalog::scanDir(commandsDir);
    check(scanned.size() == 2,
          "slashcompletion: the catalog scanner keeps only valid .md commands");
    check(scanned.size() == 2 && scanned.at(0).name == QStringLiteral("b"),
          "slashcompletion: scanned commands are ordered by file name");
    check(scanned.size() == 2 && scanned.at(1).name == QStringLiteral("review")
              && scanned.at(1).description == QStringLiteral("审查当前改动"),
          "slashcompletion: the scanned command carries its frontmatter description");
    bool reservedDropped = true;
    for (const CustomCommands::Command &cmd : scanned)
    {
        if (cmd.name == QStringLiteral("help"))
            reservedDropped = false;
    }
    check(reservedDropped, "slashcompletion: a command shadowing a builtin is rejected");

    // 目录不存在：空表（不崩、不建目录）
    check(CommandCatalog::scanDir(commandsDir + QStringLiteral("/missing")).isEmpty(),
          "slashcompletion: a missing commands dir yields an empty catalog");
}

} // namespace

int tst_slashcompletion()
{
    const int before = TestHarness::failCount();

    testContext();
    testFilter();
    testFilterOrAll();
    testApplyAndSelection();
    testCandidates();
    testEntriesSingleSource();
    testWiringAndIsolation();
    testCatalogScanFixture();

    return TestHarness::failCount() - before;
}
