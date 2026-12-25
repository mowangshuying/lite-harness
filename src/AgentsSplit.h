#pragma once

// 项目指令拆分判据单源（header-only、仅 QtCore、零 IO）：
// 把一份 AGENTS.md 切成「索引（大纲 + 模块清单）+ 若干 agents-<模块>.md」。
//
// 为什么单独成头：拆分的四条判据都是「跑得通但喂错料」的高危面，且零 IO 才进得了 ctest：
//   · 围栏代码块里的 `## 某命令` 被当标题切开——模块正文被拦腰斩断，模型读到半条命令；
//   · 无 `##` 的短文档也被硬拆——索引 + 一个模块的额外往返比整份注入更贵，字节等价性丢失；
//   · 模块文件名撞名/非法字符——后写覆盖前写，一条规则凭空消失且无任何报错；
//   · 索引里不给加载纪律与模块目录——模型不知道去哪读，退回「凭索引臆测规则」。
// 本头零 IO、零 QCoreApplication 依赖，任何环境全量可测；落盘在 AgentLoopInstructions.cpp。
//
// 切分口径（有意简单、可断言）：
//   · 围栏（``` / ~~~，缩进 ≤3，未闭合即吞到文件尾）内的 `#` 一律不是标题；
//   · 首个 H1 = 索引标题；其后 H1 降级为模块边界（多 H1 的文档不丢内容）；
//   · `##` = 模块边界，`###` 及以下留在模块内（模块粒度 = 用户心智里的「一块规则」）；
//   · H1 与首个模块之间的导语进索引正文（不丢规则）；
//   · 模块数 <2 → splittable=false，调用方回退整份注入（与拆分前逐字节一致）。
//
// 文件名单源 `agents-<slug>.md`：slug 优先中文关键词映射（表序 = 长词优先），否则 ASCII
// 词（≤3 词、≤40 字符），再否则 `module-<两位序号>`。纯 ASCII 是刻意的：中文文件名在
// bash/PowerShell 参数、日志与 zip 工具链里各有编码差异，而索引行同时给出模块标题，
// 可读性由标题承担。命名不承诺跨源版本稳定（派生缓存语义，见 LitePaths::sessionAgentsDirFor）。

#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

namespace AgentsSplit {

struct Module
{
    QString title;    // 模块标题（源 `## ` 行去掉井号后的文本）
    QString fileName; // 会话 `.agents/` 下的相对文件名（agents-<slug>.md）
    QString body;     // 模块正文（含 `## ` 行，LF 归一，首尾空白行已剪）
};

struct Result
{
    bool splittable = false; // 模块数 >= 2 才拆；否则调用方保持整份注入
    QString title;           // 源 H1（缺失时为空，索引不写标题行）
    QString preamble;        // H1 与首个模块之间的导语（进索引正文）
    QVector<Module> modules;
};

// 行内标题识别（ATX）：缩进 ≤3 + 1~6 个 '#' + 空格/制表/行尾。
// 闭合序列（`## foo ##`）按 CommonMark 剥掉；`## C#` 的 '#' 前无空格，不剥。
struct Heading
{
    bool is = false;
    int level = 0;
    QString title;
};

inline Heading headingOf(const QString &line)
{
    Heading h;
    int i = 0;
    while (i < line.size() && i < 3 && line.at(i) == QLatin1Char(' '))
        ++i;
    int hashes = 0;
    while (i + hashes < line.size() && line.at(i + hashes) == QLatin1Char('#'))
        ++hashes;
    if (hashes < 1 || hashes > 6)
        return h;
    const int after = i + hashes;
    if (after < line.size() && line.at(after) != QLatin1Char(' ')
        && line.at(after) != QLatin1Char('\t'))
        return h;
    h.is = true;
    h.level = hashes;
    QString t = line.mid(after).trimmed();
    int end = t.size();
    while (end > 0 && t.at(end - 1) == QLatin1Char('#'))
        --end;
    if (end < t.size() && (end == 0 || t.at(end - 1) == QLatin1Char(' ')))
        t = t.left(end).trimmed();
    h.title = t;
    return h;
}

// 中文关键词 → 英文 slug。表序即优先级（长词在前：「关键约定」先于「约定」）。
// 只在标题命中时取第一个映射，不再拼接 ASCII 词——确定性优先于「拼得更好看」。
inline const QVector<QPair<QString, QString>> &keywordTable()
{
    static const QVector<QPair<QString, QString>> table = {
        {QStringLiteral("关键约定"), QStringLiteral("key-conventions")},
        {QStringLiteral("架构"), QStringLiteral("architecture")},
        {QStringLiteral("构建"), QStringLiteral("build")},
        {QStringLiteral("编译"), QStringLiteral("build")},
        {QStringLiteral("测试"), QStringLiteral("tests")},
        {QStringLiteral("发布"), QStringLiteral("release")},
        {QStringLiteral("提交"), QStringLiteral("commit")},
        {QStringLiteral("记忆"), QStringLiteral("memory")},
        {QStringLiteral("技能"), QStringLiteral("skills")},
        {QStringLiteral("工具"), QStringLiteral("tools")},
        {QStringLiteral("会话"), QStringLiteral("session")},
        {QStringLiteral("权限"), QStringLiteral("permission")},
        {QStringLiteral("日志"), QStringLiteral("logging")},
        {QStringLiteral("注入"), QStringLiteral("injection")},
        {QStringLiteral("提示词"), QStringLiteral("prompt")},
        {QStringLiteral("团队"), QStringLiteral("teams")},
        {QStringLiteral("工作流"), QStringLiteral("workflow")},
        {QStringLiteral("定时"), QStringLiteral("cron")},
        {QStringLiteral("配置"), QStringLiteral("config")},
        {QStringLiteral("界面"), QStringLiteral("ui")},
        {QStringLiteral("布局"), QStringLiteral("layout")},
        {QStringLiteral("更新"), QStringLiteral("update")},
        {QStringLiteral("打包"), QStringLiteral("package")},
        {QStringLiteral("部署"), QStringLiteral("deploy")},
        {QStringLiteral("路径"), QStringLiteral("paths")},
        {QStringLiteral("沙箱"), QStringLiteral("sandbox")},
        {QStringLiteral("压缩"), QStringLiteral("compact")},
        {QStringLiteral("目标"), QStringLiteral("goal")},
        {QStringLiteral("模型"), QStringLiteral("model")},
        {QStringLiteral("网络"), QStringLiteral("web")},
        {QStringLiteral("安全"), QStringLiteral("security")},
        {QStringLiteral("数据"), QStringLiteral("data")},
        {QStringLiteral("异常"), QStringLiteral("errors")},
        {QStringLiteral("规范"), QStringLiteral("rules")},
        {QStringLiteral("流程"), QStringLiteral("flow")},
        {QStringLiteral("示例"), QStringLiteral("examples")},
        {QStringLiteral("用法"), QStringLiteral("usage")},
        {QStringLiteral("依赖"), QStringLiteral("deps")},
        {QStringLiteral("版本"), QStringLiteral("version")},
        {QStringLiteral("分支"), QStringLiteral("branch")},
        {QStringLiteral("审查"), QStringLiteral("review")},
        {QStringLiteral("计划"), QStringLiteral("plan")},
        {QStringLiteral("进度"), QStringLiteral("progress")},
        {QStringLiteral("输入"), QStringLiteral("input")},
        {QStringLiteral("输出"), QStringLiteral("output")},
        {QStringLiteral("历史"), QStringLiteral("history")},
        {QStringLiteral("上下文"), QStringLiteral("context")},
        {QStringLiteral("约定"), QStringLiteral("conventions")},
    };
    return table;
}

// ASCII 词提取：按非 ASCII 字母数字切分、小写、去 1 字符词与常见虚词。
// 中文标题切不出词是常态，故调用方另有 module-<序号> 兜底。
inline QStringList asciiWords(const QString &title)
{
    static const QStringList stop = {
        QStringLiteral("the"), QStringLiteral("and"), QStringLiteral("of"), QStringLiteral("to"),
        QStringLiteral("in"),  QStringLiteral("for"), QStringLiteral("with"), QStringLiteral("on"),
        QStringLiteral("at"),  QStringLiteral("by"),  QStringLiteral("an"),   QStringLiteral("a"),
    };
    QStringList words;
    QString cur;
    auto flush = [&words, &cur] { // 静态存储期的 stop 不捕获（捕获即 C3495），直接引用
        if (cur.size() >= 2 && !stop.contains(cur))
            words.append(cur);
        cur.clear();
    };
    for (const QChar ch : title) {
        const ushort u = ch.unicode();
        const bool alnum = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')
            || (u >= '0' && u <= '9');
        if (alnum)
            cur.append(ch.toLower());
        else
            flush();
    }
    flush();
    return words;
}

// slug 单源：关键词映射 → ASCII 词（≤3 词 / ≤40 字符）→ module-<两位序号>。
inline QString slugFor(const QString &title, int index)
{
    for (const auto &pair : keywordTable()) {
        if (title.contains(pair.first))
            return pair.second;
    }
    const QStringList words = asciiWords(title);
    if (!words.isEmpty()) {
        QString slug = words.mid(0, 3).join(QLatin1Char('-'));
        if (slug.size() > 40) {
            slug = slug.left(40);
            const int dash = slug.lastIndexOf(QLatin1Char('-'));
            if (dash > 0)
                slug = slug.left(dash);
        }
        return slug;
    }
    return QStringLiteral("module-")
        + QString::number(index + 1).rightJustified(2, QLatin1Char('0'));
}

inline QString fileNameFor(const QString &slug)
{
    return QStringLiteral("agents-") + slug + QStringLiteral(".md");
}

// 只剪首尾**空行**，不碰行内缩进：`QString::trimmed()` 会把 4 空格缩进的代码行
// 连前导空格一起削掉，模块正文里的缩进代码块因此失去「代码」形态。
inline QString trimBlankLines(const QString &text)
{
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
    int first = 0;
    int last = lines.size() - 1;
    while (first <= last && lines.at(first).trimmed().isEmpty())
        ++first;
    while (last >= first && lines.at(last).trimmed().isEmpty())
        --last;
    QStringList kept;
    for (int i = first; i <= last; ++i)
        kept.append(lines.at(i));
    return kept.join(QLatin1Char('\n'));
}

// 切分主入口。CRLF 输入统一归一为 LF（模块正文与索引都按 LF 落盘）。
inline Result split(const QString &text)
{
    Result out;
    if (text.trimmed().isEmpty())
        return out;

    const QStringList rawLines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
    QStringList lines;
    lines.reserve(rawLines.size());
    for (const QString &raw : rawLines) {
        QString line = raw;
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        lines.append(line);
    }

    // 围栏状态机：先标出每行是否处于 fenced code block（含围栏行本身）。
    // 闭合行要求同字符、run >= 开启 run、其后只剩空白；未闭合则吞到文件尾。
    QVector<bool> inFence(lines.size(), false);
    bool fenceOpen = false;
    QChar fenceChar;
    int fenceLen = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);
        int indent = 0;
        while (indent < line.size() && indent < 4 && line.at(indent) == QLatin1Char(' '))
            ++indent;
        if (indent > 3) {
            inFence[i] = fenceOpen; // 4+ 空格缩进不是围栏，但仍在既有围栏内
            continue;
        }
        const QChar c = indent < line.size() ? line.at(indent) : QChar();
        if (!fenceOpen) {
            if (c == QLatin1Char('`') || c == QLatin1Char('~')) {
                int run = 0;
                while (indent + run < line.size() && line.at(indent + run) == c)
                    ++run;
                if (run >= 3) {
                    fenceOpen = true;
                    fenceChar = c;
                    fenceLen = run;
                    inFence[i] = true;
                }
            }
            continue;
        }
        if (c == fenceChar) {
            int run = 0;
            while (indent + run < line.size() && line.at(indent + run) == c)
                ++run;
            if (run >= fenceLen) {
                int k = indent + run;
                while (k < line.size()
                       && (line.at(k) == QLatin1Char(' ') || line.at(k) == QLatin1Char('\t')))
                    ++k;
                if (k == line.size()) {
                    fenceOpen = false;
                    inFence[i] = true;
                    continue;
                }
            }
        }
        inFence[i] = true;
    }

    struct RawModule
    {
        QString title;
        QStringList body;
    };
    QVector<RawModule> rawModules;
    QStringList preamble;
    int titleLine = -1;
    int current = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const Heading h = inFence.at(i) ? Heading() : headingOf(lines.at(i));
        // 首个 H1 是文档标题；其后 H1 与所有 H2 都是模块边界（多 H1 不丢内容）。
        if (h.is && (h.level == 2 || (h.level == 1 && titleLine >= 0))) {
            RawModule r;
            r.title = h.title;
            r.body.append(lines.at(i)); // 标题行本身进 body：模块文件自描述（首行即其所属节）
            rawModules.append(r);
            current = rawModules.size() - 1;
            continue;
        }
        if (h.is && h.level == 1 && titleLine < 0) {
            out.title = h.title;
            titleLine = i;
            continue;
        }
        if (current >= 0)
            rawModules[current].body.append(lines.at(i));
        else
            preamble.append(lines.at(i));
    }

    out.preamble = preamble.join(QLatin1Char('\n')).trimmed();
    out.splittable = rawModules.size() >= 2;

    QStringList taken;
    for (int i = 0; i < rawModules.size(); ++i) {
        Module m;
        m.title = rawModules.at(i).title;
        const QString base = slugFor(m.title, i);
        QString slug = base;
        int dup = 2;
        while (taken.contains(slug))
            slug = base + QLatin1Char('-') + QString::number(dup++);
        taken.append(slug);
        m.fileName = fileNameFor(slug);
        // 只剪首尾空行（trimBlankLines），不用 trimmed()：后者会把缩进代码行的前导空格一并削掉，
        // 末尾缩进代码块失去「代码」形态——trimBlankLines 正为此而写，此前零调用点。
        m.body = trimBlankLines(rawModules.at(i).body.join(QLatin1Char('\n')));
        out.modules.append(m);
    }
    return out;
}

// 索引正文：generated 标记 + 标题 + 导语 + 加载纪律 + 模块清单。
// 加载纪律必须写在这里（静态 system 是禁翻区且字节恒定，不能挂提示语）。
inline QString renderIndex(const Result &result, const QString &sourcePath,
                           const QString &modulesDir)
{
    if (!result.splittable)
        return QString();
    QString out = QStringLiteral("<!-- generated from ") + sourcePath
        + QStringLiteral(" — do not edit; edit the source file and this index rebuilds -->\n");
    if (!result.title.isEmpty())
        out += QStringLiteral("# ") + result.title + QLatin1Char('\n');
    if (!result.preamble.isEmpty())
        out += QLatin1Char('\n') + result.preamble + QLatin1Char('\n');
    out += QStringLiteral(
               "\n## Modules\n\n"
               "Read a module with read_file before acting in that area; do not read them all "
               "by default. Modules live in ")
        + modulesDir + QStringLiteral(".\n\n");
    for (const Module &m : result.modules) {
        out += QStringLiteral("- `") + m.fileName + QStringLiteral("` — ") + m.title
            + QStringLiteral(" (") + QString::number(m.body.size()) + QStringLiteral(" chars)\n");
    }
    return out;
}

// 模块文件正文：首行来源注释（HTML 注释里的 '--' 非法，先换形）+ 模块原文。
inline QString renderModule(const QString &title, const QString &body)
{
    QString safe = title;
    safe.replace(QStringLiteral("--"), QStringLiteral("- -"));
    QString out = QStringLiteral("<!-- from AGENTS.md § ") + safe
        + QStringLiteral(" — generated, edit the source file instead -->\n");
    if (!body.trimmed().isEmpty())
        out += body + QLatin1Char('\n');
    return out;
}

// 单模块预算：超限截断并留可见残篇标记（与 ProjectInstructions::formatSection 同纪律：
// 静默吞尾会让模型自信宣称「已遵循全部约定」）。budget <= 0 表示不设预算。
inline QString truncateBody(const QString &body, qsizetype budget)
{
    if (budget <= 0 || body.size() <= budget)
        return body;
    return body.left(budget) + QStringLiteral("\n\n<!-- module truncated: first ")
        + QString::number(budget) + QStringLiteral(" of ") + QString::number(body.size())
        + QStringLiteral(" characters; read the source AGENTS.md for the rest -->");
}

} // namespace AgentsSplit