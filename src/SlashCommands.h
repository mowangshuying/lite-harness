#pragma once

// 用户斜杠命令单源（header-only 纯函数，纪律同 ToolSchema.h / WebRules.h）：
// 命令名、命令判定、以及 /help 清单渲染。
//
// 为什么单独成头：本批之前全仓没有命令注册表——`/goal` 是散在 GoalManager.cpp 里的字面量
// （`== "/goal"`、`startsWith("/goal ")`、以及与之耦合的 `mid(6)`）。加 `/help` 就是第三处、
// 第四处字面量，改命令名必然静默错位（`mid(6)` 与 "/goal " 长度耦合是同一类坑）。本头把
// 名字与取参口径收在一处，GoalManager 与 /help 渲染都引它。
//
// 硬约束：本头**绝不 include `AgentLoop.h`**——那会把 moc + QOpenAi（Qt6::Network）依赖拖进
// 只链 Qt6::Core 的 lite-harness-tests，整套命令判据就从「可直测」退化成「零直测」
// （ToolSchema.h 当初从 AgentLoopPrompt.cpp 抽出来正是同一个理由）。
//
// i18n 形态：清单里的**说明文字**是给用户看的 UI 文本（B 类），走
// `QCoreApplication::translate("SlashCommands", "中文源文")`；**命令名本身**是用户要照着敲的
// 输入字面量，属禁翻区，一律 QStringLiteral 原样输出——翻译了反而教用户敲一个不存在的命令。
// 用 translate 而非成员 tr() 是因为本头是 namespace 下的自由函数、没有 QObject 上下文；
// 且 `QCoreApplication::translate` 在无 QCoreApplication 实例时直接返回源文，
// 而测试 exe 恰恰不建 app 实例（见 tst_worktree.cpp 的条件创建先例），
// 于是同一份渲染代码在 ctest 里恒出中文源文、可被逐条断言。

#include <QChar>
#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QVector>

namespace SlashCommands {

// ---- 命令名单源 ----
// 名字含前导 '/'，与用户输入逐字符对齐；改这里即改行为，勿在别处再写字面量。
inline const QString &goal()
{
    static const QString name = QStringLiteral("/goal");
    return name;
}

inline const QString &help()
{
    static const QString name = QStringLiteral("/help");
    return name;
}

inline const QString &version()
{
    static const QString name = QStringLiteral("/version");
    return name;
}

inline const QString &compact()
{
    static const QString name = QStringLiteral("/compact");
    return name;
}

inline const QString &about()
{
    static const QString name = QStringLiteral("/about");
    return name;
}

inline const QString &clear()
{
    static const QString name = QStringLiteral("/clear");
    return name;
}

// ---- 判定与取参 ----
// 入参一律是宿主已 trimmed 的串（GoalManager 原有 `text.trimmed()` 口径不变）。
inline bool isBare(const QString &trimmed, const QString &command)
{
    return trimmed == command;
}

// 带参形态：命令后必须紧跟空白，`/goalx` 不算 `/goal` 带参。
inline bool hasArgument(const QString &trimmed, const QString &command)
{
    return trimmed.startsWith(command + QLatin1Char(' '));
}

// 取参：跳过命令本身与那一个分隔空白，再 trim。
// 长度由 command.size() + 1 现算，不再写死 mid(6)——后者与 "/goal " 字面量长度耦合，
// 命令名一改即静默错位（截掉真实参数首字符或多带一个空格）。
inline QString argumentOf(const QString &trimmed, const QString &command)
{
    return trimmed.mid(command.size() + 1).trimmed();
}

// ---- 命令元数据（/help 清单与输入框 `/` 补全弹窗共用的描述单源）----
// 名字含前导 '/'（禁翻区），description 是给用户看的一行说明（translate）。
// 只收「一条命令一行」的五条内置命令；/goal 的两条用法行是参数提示、不是可补全的命令名，
// 留在 renderHelp 里单列。
struct Entry
{
    QString name;
    QString description;
};

inline QVector<Entry> entries()
{
    QVector<Entry> list;
    list.append({help(), QCoreApplication::translate("SlashCommands", "显示本命令清单")});
    list.append({version(), QCoreApplication::translate("SlashCommands", "显示当前版本")});
    // /about 与 /help /version 同族（都是零模型调用的本地回显），故排在 /compact 之前；
    // 插入位置会挪动 /compact 那行的下标，测试里按 value(N) 取行的断言须同步（刻意的耦合，
    // 让「加了命令但清单没跟着改」与「清单改了但没人复核」都当场红）。
    list.append({about(), QCoreApplication::translate("SlashCommands", "显示软件简介")});
    // /compact 与上面两条不同：它确实要调一次模型做摘要，不是零 token 回显。说明里把这件事
    // 说出来——用户若以为它和 /help 一样免费，就会在长会话里反复敲，反而多烧 token。
    list.append({compact(), QCoreApplication::translate(
                                "SlashCommands", "立即压缩当前上下文（会调用一次模型做摘要）")});
    list.append({goal(), QCoreApplication::translate("SlashCommands", "查看当前目标状态")});
    // /clear 收尾：破坏性最强的一条放清单末位（前五条无损或可逆）；说明把「清什么、
    // 不可恢复、会话本体保留」三件事一次说全——用户误触前至少在清单里见过代价。
    // 加在末位不动 /compact 的 value(4) 下标（tst_slashcommands 的位置钉不破）
    list.append({clear(), QCoreApplication::translate(
                            "SlashCommands", "清空当前会话消息（模型上下文与历史不可恢复；会话本体保留）")});
    return list;
}

// ---- /help 清单渲染 ----
// 说明文字走 translate（context = "SlashCommands"，lupdate 手刷进两支 .ts）；
// 命令名走 QStringLiteral 原样。顺序即展示顺序，新增命令在此追加一行即可。
// 前五行由 entries() 渲染（与补全弹窗同一份文案单源）；/goal 的两条用法行单列。
// extraSection：可选的附加段（用户自定义命令清单，见 CustomCommands::renderHelpSection），
// 插在尾注之前；空串时输出与无参形态逐字节一致（tst_slashcommands 的行数断言不受影响）。
inline QString renderHelp(const QString &extraSection = QString())
{
    const QString title = QCoreApplication::translate(
        "SlashCommands", "可用命令：");
    const QString footer = QCoreApplication::translate(
        "SlashCommands",
        "其余能力（读写文件、执行命令、压缩历史、定时任务、组队等）是模型调用的工具，"
        "不是斜杠命令——用自然语言提出即可。");

    QStringList lines;
    lines << title;
    for (const Entry &entry : entries())
        lines << QStringLiteral("%1 - %2").arg(entry.name, entry.description);
    lines << QStringLiteral("%1 <%2> - %3").arg(
        goal(),
        QCoreApplication::translate("SlashCommands", "完成条件"),
        QCoreApplication::translate("SlashCommands", "设定目标（不超过 4000 字符）"));
    lines << QStringLiteral("%1 clear|stop|off|reset|none|cancel - %2").arg(
        goal(),
        QCoreApplication::translate("SlashCommands", "清除目标"));
    if (!extraSection.isEmpty())
        lines << extraSection;
    lines << footer;

    return lines.join(QLatin1Char('\n'));
}

// ---- /version 渲染 ----
// 版本串**由宿主传入**（= `QCoreApplication::applicationVersion()`，与设置页版本行
// SettingsPage.cpp:750、侧栏页脚 SessionSidebar.cpp:468 同源），本头刻意不直接取
// `LITE_VERSION` 宏：该宏只注入主目标（CMakeLists.txt:106），lite-harness-tests 没有
// （L190/L196 只给 LITE_NO_FLU_LOG 与 LITE_REPO_ROOT），纯头一旦引用即让测试目标编译不过。
// 传参形态两头都赢：宿主仍走版本号单源（宏 → setApplicationVersion → 本函数，零硬编码），
// 渲染逻辑又能在 ctest 里用构造串逐条断言。
// 空串兜底不是防御性冗余：App.cpp 的 setApplicationVersion 若被漏调/挪到窗口构造之后，
// applicationVersion() 返回空，用户敲 /version 就看到「lite-harness 」带个尾空格——
// 而这正是他唯一想看版本的入口，静默显示空值比报错更糟。
inline QString renderVersion(const QString &appVersion)
{
    const QString shown = appVersion.isEmpty()
        ? QCoreApplication::translate("SlashCommands", "未知")
        : appVersion;
    // 品牌名 + 版本号整串包 translate，与 SessionSidebar.cpp:468 的 tr("lite-harness %1")
    // 同形（AGENTS.md「版本号单源」条：品牌专名保留 tr 包裹、在 .ts 内以译文=源文恒等登记）。
    return QCoreApplication::translate("SlashCommands", "lite-harness %1").arg(shown);
}

// ---- /about 渲染 ----
// 与 renderVersion 同一条纪律：版本串由宿主传入，本头不碰 `LITE_VERSION` 宏。
// **首行直接复用 renderVersion(appVersion)**，不另拼一遍「品牌名 + 版本号」——那等于在本头
// 里放第二个版本串拼装点，改天 renderVersion 换了形态（加平台、加构建号）这里就静默分叉。
// 复用要求定义顺序：inline 自由函数无两阶段查找，renderAbout 必须排在 renderVersion 之后。
//
// 文案刻意与设置页「关于」卡（SettingsPage.cpp 的 m_infoLabel，讲「轻量级 C++ harness 应用 /
// 动手学习项目」）分工不同：那张卡是产品自述，本串是**命令行为用户回答「这是什么软件」**，
// 只给一句话定位 + 形态 + 技术栈，并把完整介绍指回设置页。两处若写成同一句，就成了
// 一段文案的两个副本（改一处忘另一处即分叉），故各说各的。
// 不写 Qt 的具体版本号（如「Qt 6.9」）：那是第三个版本字面量，CMake/工具链一改即过期，
// 与「版本号单源」同族；只写组件名。
inline QString renderAbout(const QString &appVersion)
{
    QStringList lines;
    lines << renderVersion(appVersion);
    lines << QCoreApplication::translate(
        "SlashCommands",
        "Qt6 桌面 AI 编码代理 harness：内置 LLM 工具主循环、会话、记忆与定时任务，单个可执行文件。");
    lines << QCoreApplication::translate(
        "SlashCommands",
        "形态：C++17 + Qt6 + FluentUI，仅 Windows；界面支持中英文与三主题。");
    lines << QCoreApplication::translate(
        "SlashCommands", "输入 %1 查看可用命令。").arg(help());
    lines << QCoreApplication::translate(
        "SlashCommands", "完整介绍见设置页「关于」。");
    return lines.join(QLatin1Char('\n'));
}

} // namespace SlashCommands
