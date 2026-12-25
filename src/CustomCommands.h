#pragma once

// 用户自定义斜杠命令（opencode 风格 custom command）纯判据头：
// `<configRoot>/.lite-harness/commands/*.md` 里一份 markdown = 一条 `/name` 命令，
// 敲 `/name 参数` 时把正文模板展开成一条普通 user 消息送进主循环（零新工具、零新信号）。
//
// 为什么单独成头：与 SlashCommands.h 同一条纪律——判据必须能在只链 Qt6::Core 的
// lite-harness-tests 里直测，故本头**绝不 include AgentLoop.h**、零 IO、零全局状态。
// 目录扫描/落盘归 AgentLoopCommands.cpp（scanCommands），本头只管字符串。
//
// i18n 形态同 SlashCommands.h：给用户看的说明文字走
// `QCoreApplication::translate("CustomCommands", "中文源文")`；命令名本身是用户要照着敲的
// 输入字面量，一律原样输出（禁翻区）。

#include <QChar>
#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QVector>

#include "SlashCommands.h"

namespace CustomCommands {

// 一条用户命令：name 无前导 '/'（`/review` 的 name 是 "review"）。
struct Command
{
    QString name;
    QString description; // frontmatter description；缺省由正文首行推导
    QString body;        // 正文模板（已剥 frontmatter、已 trim）
};

// 命令名合法性：非空；首字符字母或数字；其余字母/数字/下划线/连字符。
// 大小写敏感（与 SlashCommands 判定同口径，不做 lower）。
inline bool isValidName(const QString &name)
{
    if (name.isEmpty())
        return false;
    const QChar first = name.at(0);
    if (!(first.isLetterOrNumber()))
        return false;
    for (qsizetype i = 1; i < name.size(); ++i)
    {
        const QChar c = name.at(i);
        if (!(c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-')))
            return false;
    }
    return true;
}

// 保留名：与内置斜杠命令同名者不注册——内置分支在 run() 里先判，注册了也永远打不到，
// 却会在 /help 里列出，变成「清单里教了、敲了没反应」。内置优先是刻意的。
inline bool isReservedName(const QString &name)
{
    const QString slash = QStringLiteral("/") + name;
    return slash == SlashCommands::help() || slash == SlashCommands::version()
        || slash == SlashCommands::about() || slash == SlashCommands::compact()
        || slash == SlashCommands::goal() || slash == SlashCommands::clear();
}

// 文件名 → 命令名：要求 `<name>.md`（后缀大小写不敏感），其余原样保留。
// 不合法的文件名返回空串（调用方据此跳过该文件）。
inline QString nameFromFileName(const QString &fileName)
{
    if (!fileName.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive))
        return QString();
    const QString stem = fileName.left(fileName.size() - 3);
    if (!isValidName(stem) || isReservedName(stem))
        return QString();
    return stem;
}

// 极简 frontmatter 解析（口径同 AgentLoopSkills.cpp 的 SKILL.md 解析）：
// 首行恰为 `---` 且存在闭合 `---` 行时，识别顶格单行 `description:` 平面标量
// （冒号后须有空白或行尾；值去外层成对引号后 trim）；其余键/缩进/多行结构一律忽略。
// 无 frontmatter 时整份内容都是正文。
inline Command parseDocument(const QString &fileName, const QString &content)
{
    Command cmd;
    cmd.name = nameFromFileName(fileName);
    if (cmd.name.isEmpty())
        return Command(); // 无效文件：name 为空即判据

    QString text = content;
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1); // 剥 UTF-8 BOM（Windows 记事本常见）

    auto lineEnd = [&text](qsizetype from) {
        qsizetype i = from;
        while (i < text.size() && text.at(i) != QLatin1Char('\n') && text.at(i) != QLatin1Char('\r'))
            ++i;
        return i;
    };
    auto skipEol = [&text](qsizetype end) {
        if (end < text.size() && text.at(end) == QLatin1Char('\r') && end + 1 < text.size()
            && text.at(end + 1) == QLatin1Char('\n'))
            return qsizetype(2);
        return end < text.size() ? qsizetype(1) : qsizetype(0);
    };

    const qsizetype firstEnd = lineEnd(0);
    const bool hasFrontmatter = text.left(firstEnd) == QLatin1String("---");
    qsizetype closingStart = -1;
    qsizetype closingEnd = -1;
    if (hasFrontmatter)
    {
        qsizetype pos = firstEnd + skipEol(firstEnd);
        while (pos < text.size())
        {
            const qsizetype end = lineEnd(pos);
            if (text.mid(pos, end - pos) == QLatin1String("---"))
            {
                closingStart = pos;
                closingEnd = end;
                break;
            }
            pos = end + skipEol(end);
        }
    }

    if (hasFrontmatter && closingStart >= 0)
    {
        const qsizetype metaStart = firstEnd + skipEol(firstEnd);
        const QString metaRegion = text.mid(metaStart, closingStart - metaStart);
        cmd.body = text.mid(closingEnd + skipEol(closingEnd)).trimmed();

        const QStringList metaLines = metaRegion.split(QLatin1Char('\n'));
        for (QString rawLine : metaLines)
        {
            while (rawLine.endsWith(QLatin1Char('\r')))
                rawLine.chop(1);
            if (!rawLine.startsWith(QLatin1String("description:")))
                continue;
            const QChar after = rawLine.size() > 12 ? rawLine.at(12) : QChar();
            if (rawLine.size() > 12 && !after.isSpace())
                continue; // `descriptionX:` 之类不算
            QString value = rawLine.mid(12).trimmed();
            if (value.size() >= 2
                && ((value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
                    || (value.startsWith(QLatin1Char('\'')) && value.endsWith(QLatin1Char('\'')))))
                value = value.mid(1, value.size() - 2).trimmed();
            cmd.description = value;
            break;
        }
    }
    else
    {
        cmd.body = text.trimmed();
    }

    if (cmd.body.isEmpty())
        return Command(); // 空正文的命令展开出来是空消息，不注册

    if (cmd.description.isEmpty())
    {
        // 缺 description 时取正文首个非空行作说明（/help 里不至于只剩一条裸命令名）。
        // 折成单行并截到 60 码元：说明是清单里的单行摘要，不是正文预览。
        const QStringList bodyLines = cmd.body.split(QLatin1Char('\n'));
        for (QString line : bodyLines)
        {
            line = line.trimmed();
            if (line.isEmpty())
                continue;
            if (line.size() > 60)
                line = line.left(60) + QStringLiteral("...");
            cmd.description = line;
            break;
        }
    }
    return cmd;
}

// 参数切分：按空白切出位置参数（`$1`..`$9` 用），不处理引号转义——命令模板不是 shell。
inline QStringList positionalArgs(const QString &arguments)
{
    QStringList out;
    QString cur;
    for (const QChar c : arguments)
    {
        if (c.isSpace())
        {
            if (!cur.isEmpty())
            {
                out.append(cur);
                cur.clear();
            }
        }
        else
        {
            cur += c;
        }
    }
    if (!cur.isEmpty())
        out.append(cur);
    return out;
}

// 模板展开：
//   `$ARGUMENTS` → 整段参数原文（trim 后）；`$1`..`$9` → 第 N 个位置参数（越界为空串）；
//   其余 `$` 原样保留（含 `$0`、`$x`、`$$`）。
//   模板里**一个占位符都没有**而参数非空时，把参数追加到正文末尾（空一行分隔）——
//   否则用户敲 `/review 看看 diff` 的参数会静默消失。
inline QString expand(const QString &templateText, const QString &arguments)
{
    const QString args = arguments.trimmed();
    const QStringList positional = positionalArgs(args);

    QString out;
    out.reserve(templateText.size() + args.size());
    bool sawPlaceholder = false;
    for (qsizetype i = 0; i < templateText.size(); ++i)
    {
        const QChar c = templateText.at(i);
        if (c != QLatin1Char('$'))
        {
            out += c;
            continue;
        }
        if (templateText.mid(i + 1, 9) == QLatin1String("ARGUMENTS"))
        {
            out += args;
            sawPlaceholder = true;
            i += 9; // 连同 '$' 共 10 个字符，循环尾 ++i 再补 1
            continue;
        }
        if (i + 1 < templateText.size() && templateText.at(i + 1) >= QLatin1Char('1')
            && templateText.at(i + 1) <= QLatin1Char('9'))
        {
            const int index = templateText.at(i + 1).unicode() - '1';
            out += positional.value(index);
            sawPlaceholder = true;
            ++i;
            continue;
        }
        out += c;
    }

    if (!sawPlaceholder && !args.isEmpty())
        out += QStringLiteral("\n\n") + args;
    return out;
}

// 与用户输入对齐的命令名（带前导 '/'）。
inline QString slashName(const QString &name)
{
    return QStringLiteral("/") + name;
}

// /help 清单的自定义命令段（插在内置清单尾注之前）。空表 → 空串（/help 逐字节不变）。
// 行形态：`/name - description`；description 为空时只出 `/name`。
inline QString renderHelpSection(const QVector<Command> &commands)
{
    if (commands.isEmpty())
        return QString();
    QStringList lines;
    lines << QCoreApplication::translate("CustomCommands", "自定义命令（来自 commands 目录）：");
    for (const Command &cmd : commands)
    {
        if (cmd.description.isEmpty())
            lines << slashName(cmd.name);
        else
            lines << QStringLiteral("%1 - %2").arg(slashName(cmd.name), cmd.description);
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace CustomCommands
