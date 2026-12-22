#pragma once

// 输入框 `/` 命令补全的**纯判据**头（header-only，仅 QtCore，零 IO；纪律同 SlashCommands.h）。
//
// 为什么单独成头：补全的每一步（何时该弹、按什么过滤、选中后文本变成什么、上下键怎么挪）
// 都是「输入字符串 → 结果」的纯算术，而 UI 侧（SlashCommandPopup / ChatMsgEdit）牵 QtWidgets，
// 进不了只链 Qt6::Core 的 lite-harness-tests。判据留在这里 → 整套补全逻辑可直测，
// 弹窗侧只剩摆位与画框（tst_slashcompletion 直接 include 本头）。
//
// 硬约束：绝不 include AgentLoop.h / QWidget 系（理由同 SlashCommands.h 头注）。
//
// 与宿主的对齐口径（AgentLoop::run）：斜杠命令只在**整条消息的第一个 token**成立
// （宿主按 `trimmed` 判 startsWith）。故补全上下文也只在「前导空白之后就是 '/'、且光标
// 还没越过命令词（未敲空格进参数区）」时成立——否则会教用户补出一个发出去也不生效的命令。

#include "CustomCommands.h"
#include "SlashCommands.h"

#include <QChar>
#include <QString>
#include <QVector>

namespace SlashCompletion {

// 补全候选：name **不含**前导 '/'（与 CustomCommands::Command::name 同口径），
// 显示与插入时经 slashName() 补 '/'。
struct Candidate
{
    QString name;
    QString description;
};

// 当前输入上下文：active=false 时其余字段无意义。
struct Context
{
    bool active = false;
    int tokenStart = 0; // '/' 的下标
    int tokenEnd = 0;   // 命令词结束（不含）：首个空白或文本长度
    QString prefix;     // '/' 之后到光标之间的已输入前缀（不含 '/'）
};

// 判定「光标是否处在可补全的斜杠命令词里」，并给出 token 范围与已输入前缀。
// 规则：① 前导空白之后的首个非空白字符必须是 '/'；
//       ② 光标落在 '/' 之后、命令词之内（含词尾）——光标一过空白就进了参数区，不再补全；
//       ③ prefix 取 '/' 之后到**光标**为止（在词中间也能接着补）。
inline Context context(const QString &text, int cursorPos)
{
    Context ctx;
    if (cursorPos < 0)
        cursorPos = 0;
    if (cursorPos > text.size())
        cursorPos = text.size();

    int start = 0;
    while (start < text.size() && text.at(start).isSpace())
        ++start;
    if (start >= text.size() || text.at(start) != QLatin1Char('/'))
        return ctx;

    int end = start;
    while (end < text.size() && !text.at(end).isSpace())
        ++end;

    // 光标必须严格在 '/' 之后（在 '/' 前不弹）且不越过词尾
    if (cursorPos <= start || cursorPos > end)
        return ctx;

    ctx.active = true;
    ctx.tokenStart = start;
    ctx.tokenEnd = end;
    ctx.prefix = text.mid(start + 1, cursorPos - start - 1);
    return ctx;
}

// 前缀过滤：按命令名（不含 '/'）做**大小写不敏感**的前缀匹配，保持入参顺序。
// 大小写不敏感是为了手感（敲 /HE 也能看到 /help），插入时用候选表里的规范名——
// 命令本身仍按大小写敏感执行，故不会「补出来一个敲得出、发不出去的命令」。
inline QVector<Candidate> filter(const QVector<Candidate> &all, const QString &prefix)
{
    QVector<Candidate> out;
    out.reserve(all.size());
    for (const Candidate &candidate : all)
    {
        if (candidate.name.startsWith(prefix, Qt::CaseInsensitive))
            out.append(candidate);
    }
    return out;
}

// 前缀无匹配时**回落显示全部候选**而非空表。
// 为什么：中文 IME 会把字母转成汉字前缀（真机实测：搜狗下敲 /h，上屏的是 /好）——
// 若此时菜单直接消失，用户的感知就是「敲 / 没有菜单」。既然输入以 '/' 开头且还没进
// 参数区，就是明确的命令意图：保持菜单（全部候选）让用户 ↑↓ 选择；敲空格进参数区、
// Esc、失焦才收起。想用字母实时过滤请切英文输入模式。
inline QVector<Candidate> filterOrAll(const QVector<Candidate> &all, const QString &prefix)
{
    const QVector<Candidate> matched = filter(all, prefix);
    return matched.isEmpty() ? all : matched;
}

// 补全结果：整段新文本 + 新光标位置（供纯判据直测），
// replacement 是「只替换 token 那一段」的串（宿主用 QTextCursor 原地替换，保住撤销栈）。
struct Applied
{
    QString text;
    int cursorPos = 0;
    QString replacement;
};

// 把 [ctx.tokenStart, ctx.tokenEnd) 换成 "/name "（末尾留一个空格好接着敲参数）。
// token 后面若已紧跟空白（光标在词中间、后面还有参数），复用它当分隔符、不再多插一个空格
// （否则 "/he arg" 补成 "/help  arg" 会留双空格）。ctx 非活跃时原样返回。
inline Applied apply(const QString &text, const Context &ctx, const QString &name)
{
    Applied applied;
    applied.text = text;
    applied.cursorPos = ctx.tokenStart;
    if (!ctx.active || name.isEmpty())
        return applied;

    QString rest = text.mid(ctx.tokenEnd);
    if (rest.startsWith(QLatin1Char(' ')) || rest.startsWith(QLatin1Char('\t')))
        rest.remove(0, 1);

    applied.replacement = CustomCommands::slashName(name) + QLatin1Char(' ');
    applied.text = text.left(ctx.tokenStart) + applied.replacement + rest;
    applied.cursorPos = ctx.tokenStart + applied.replacement.size();
    return applied;
}

// 上下键挪选中项：环绕（末项再按 ↓ 回到首项，反之亦然）；空清单返回 -1。
inline int moveSelection(int current, int count, int delta)
{
    if (count <= 0)
        return -1;
    if (current < 0)
        current = 0;
    int next = (current + delta) % count;
    if (next < 0)
        next += count;
    return next;
}

// 候选表 = 内置命令（SlashCommands::entries()，五条）+ 自定义命令（commands 目录扫描结果）。
// 内置在前、自定义在后（与 /help 清单同序）；自定义命令的保留名冲突已在 parseDocument 拒收，
// 此处无需去重。description 为空的自定义命令照样进候选（至少能补出命令名）。
inline QVector<Candidate> candidates(const QVector<CustomCommands::Command> &custom)
{
    QVector<Candidate> out;
    for (const SlashCommands::Entry &entry : SlashCommands::entries())
    {
        Candidate candidate;
        candidate.name = entry.name.mid(1); // 去前导 '/'，与自定义命令同口径
        candidate.description = entry.description;
        out.append(candidate);
    }
    for (const CustomCommands::Command &command : custom)
    {
        Candidate candidate;
        candidate.name = command.name;
        candidate.description = command.description;
        out.append(candidate);
    }
    return out;
}

} // namespace SlashCompletion
