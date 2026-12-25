#pragma once

// 技能判据纯头（零 IO、纯 QtCore；命名沿 QOpenAiRules.h/SubAgentRules.h 先例）：
// SKILL.md frontmatter 定位与极简 YAML 平面标量解析、name/description 缺省推导与清洗、
// skillsCatalog 拼装——判据本体自 AgentLoopSkills.cpp::scanSkills/skillsCatalog 逐字抽出
//（该 TU 带 moc 且经 AgentLoop.h 链 QOpenAi.h（Qt6::Network），进不了只链 Qt6::Core 的
// 测试目标），由 tst_skillrules 直测；AgentLoopSkills.cpp 留目录遍历/越界防护/文件读 IO。
//
// 与 CustomCommands.h 的极简 frontmatter 是**同族不同判**（那边注释「口径同」指形态近似），
// 四点刻意差异勿「顺手统一」：① 本版认 name: 与 description: 两键、重复键**后者覆盖**
//（≈ PyYAML last-wins）；CustomCommands 版只认 description: 且首个命中即 break；
// ② 「name:x」（冒号后非空白）本版整行忽略，CustomCommands 版同口径（isSpace 判定）；
// ③ 无 frontmatter 时本版正文取**原文不 strip**（lcc return {}, text 逐字保留），
// CustomCommands 版 trim（命令模板本就要求干净正文）；④ CustomCommands 版剥 UTF-8 BOM，
// 本版不剥（SKILL.md 由本仓写侧产出，无 BOM 来源）。

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace SkillRules {

// 一条技能的展示面（scanSkills 侧另有 content 整份原文，不进判据）
struct SkillEntry
{
    QString name;
    QString description;
};

// 行终止定位（lcc parse_frontmatter 的 splitlines(keepends) 偏移量移植）：
// 行终止符为 \n 或 \r，\r\n 视作一个；「行内容」截到首个终止符，即等价 rstrip("\r\n") 后的比较
inline qsizetype lineEndAt(const QString &content, qsizetype from)
{
    qsizetype i = from;
    while (i < content.size() && content.at(i) != QLatin1Char('\n') && content.at(i) != QLatin1Char('\r'))
        ++i;
    return i;
}

// 行终止符宽度：\r\n 记 2；单个 \n / \r 记 1；文件尾记 0
inline qsizetype skipEolAt(const QString &content, qsizetype end)
{
    if (end < content.size() && content.at(end) == QLatin1Char('\r')
        && end + 1 < content.size() && content.at(end + 1) == QLatin1Char('\n'))
        return 2; // \r\n
    return end < content.size() ? 1 : 0; // 单个 \n / \r / 文件尾
}

// 值清洗：trim 后去除外层成对引号再 trim（偏差：不处理 YAML 转义，仅去外层成对引号）
inline QString stripPairedQuotes(QString v)
{
    v = v.trimmed(); // 对应 str(...).strip()
    if (v.size() >= 2
        && ((v.startsWith(QLatin1Char('"')) && v.endsWith(QLatin1Char('"')))
            || (v.startsWith(QLatin1Char('\'')) && v.endsWith(QLatin1Char('\'')))))
        v = v.mid(1, v.size() - 2).trimmed();
    return v;
}

// frontmatter 定位 + 极简 YAML 解析（登记偏差：lite 无 PyYAML 且禁止引入第三方库）：
// 首行恰为 `---` 且存在闭合 `---` 行时，识别顶格单行 `name:` / `description:` 平面标量
//（冒号后须有空格/制表或行尾，值可选去除外层成对引号后 trim）；其余键、缩进、多行结构
// 一律忽略，效果 ≈ lcc yaml.safe_load 失败/非 dict 时回落 {} 走默认值的分支。
// 无 frontmatter（首行/闭合行任一缺失）时 meta 为空、正文取原文不 strip
//（对应 lcc return {}, text——此路径 lcc 不 strip，逐字保留）。
inline void parseSkillDocument(const QString &content,
                               QString *metaName, QString *metaDesc, QString *body)
{
    const qsizetype firstEnd = lineEndAt(content, 0);
    const bool hasFrontmatter =
        !content.isEmpty() && content.left(firstEnd) == QLatin1String("---"); // 首行 rstrip 后恰为 "---"
    qsizetype closingStart = -1; // 第二条 "---" 行起点（-1 = 不存在闭合行 → 整体视为正文）
    qsizetype closingEnd = -1;   // 其行尾（不含行终止符）
    if (hasFrontmatter)
    {
        qsizetype pos = firstEnd + skipEolAt(content, firstEnd);
        while (pos < content.size())
        {
            const qsizetype end = lineEndAt(content, pos);
            if (content.mid(pos, end - pos) == QLatin1String("---"))
            {
                closingStart = pos;
                closingEnd = end;
                break;
            }
            pos = end + skipEolAt(content, end);
        }
    }

    if (hasFrontmatter && closingStart >= 0)
    {
        const qsizetype metaStart = firstEnd + skipEolAt(content, firstEnd);
        const QString metaRegion = content.mid(metaStart, closingStart - metaStart);
        *body = content.mid(closingEnd + skipEolAt(content, closingEnd)).trimmed(); // 对应 remainder.strip()

        const QStringList metaLines = metaRegion.split(QLatin1Char('\n'));
        for (QString rawLine : metaLines)
        {
            while (rawLine.endsWith(QLatin1Char('\r')))
                rawLine.chop(1); // splitlines 语义：剥去 \r\n 残留
            QString *target = nullptr;
            qsizetype valueStart = 0;
            if (rawLine.startsWith(QLatin1String("name:")))
            {
                target = metaName;
                valueStart = 5; // strlen("name:")
            }
            else if (rawLine.startsWith(QLatin1String("description:")))
            {
                target = metaDesc;
                valueStart = 12; // strlen("description:")
            }
            else
            {
                continue;
            }
            if (rawLine.size() > valueStart && rawLine.at(valueStart) != QLatin1Char(' ')
                && rawLine.at(valueStart) != QLatin1Char('\t'))
                continue; // "name:x" 非 YAML 平面标量映射键 → 整行忽略
            *target = stripPairedQuotes(rawLine.mid(valueStart)); // 重复键后者覆盖前者（≈ PyYAML last-wins）
        }
    }
    else
    {
        // 首行/闭合行任一缺失 → 无 frontmatter：meta 为空、正文取原文
        // （对应 lcc return {}, text —— 此路径 lcc 不 strip，逐字保留）
        *body = content;
    }
}

// name 缺省 = 技能目录名（对应 manifest.parent.name）
inline QString resolveSkillName(const QString &metaName, const QString &dirName)
{
    return metaName.isEmpty() ? dirName : metaName;
}

// description 缺省 = 正文首行（对应 body.split("\n", 1)[0]；空正文 → 空串行，语义一致）；
// 清洗（对应 " ".join(str(desc).lstrip("# ").split())）：剥离开头的 '#'/' ' 字符，
// 再按连续空白切分、以单个空格重连（metaDesc 有值时同样过这道清洗）。
inline QString resolveSkillDescription(const QString &metaDesc, const QString &body)
{
    // 空白切分正则（对应 python str.split() 的连续空白切分）
    static const QRegularExpression wsRe(QStringLiteral("\\s+"));
    const QString rawDesc =
        metaDesc.isEmpty() ? body.split(QLatin1Char('\n'), Qt::KeepEmptyParts).first() : metaDesc;
    qsizetype lead = 0;
    while (lead < rawDesc.size()
           && (rawDesc.at(lead) == QLatin1Char('#') || rawDesc.at(lead) == QLatin1Char(' ')))
        ++lead;
    return rawDesc.mid(lead).split(wsRe, Qt::SkipEmptyParts).join(QLatin1Char(' '));
}

// catalog（对应 lcc catalog()）：空 → "(no skills found)"；否则逐行 "- {name}: {description}"
// 以 \n 连接。模板同时接受 AgentLoop::Skill（带 content）与本头 SkillEntry，判据一份。
template <typename Skills>
inline QString skillsCatalogText(const Skills &skills)
{
    if (skills.isEmpty())
        return QStringLiteral("(no skills found)");
    QStringList lines;
    lines.reserve(skills.size());
    for (const auto &skill : skills)
        lines.append(QStringLiteral("- %1: %2").arg(skill.name, skill.description));
    return lines.join(QLatin1Char('\n'));
}

} // namespace SkillRules
