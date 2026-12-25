// tst_skillrules.cpp —— 技能判据纯头直测（src/SkillRules.h，header-only 零 CMake 改动）
// 被测：SKILL.md frontmatter 定位与极简 YAML 平面标量解析 / name·description 缺省推导
//       与清洗 / skillsCatalog 拼装
//
// 本套件的存在意义：AgentLoopSkills.cpp 带 moc 且经 AgentLoop.h 链 QOpenAi.h
//（Qt6::Network），进不了只链 Qt6::Core 的测试目标——SKILL.md 解析错了会让 load_skill
// 返回残篇（正文误剥/保留 frontmatter）、catalog 文案漂移，改造前零直测。判据抽到纯头后
// 由本套件钉死；AgentLoopSkills.cpp 只留目录遍历与文件读 IO。
//
// 覆盖面边界（勿高估）：测的是**字符串判据本体**，不是 scanSkills 的目录 IO 与越界防护
//（canonicalFilePath 沙箱）——那些依赖文件系统，仍在生产 TU，验证手段是冒烟。与
// CustomCommands.h 的同族差异（四点，见 SkillRules.h 头注释）由那边 tst_customcommands
// 各自钉住，本套件只钉本头口径。
//
// 零夹具依赖（不读 LITE_TEST_TMPROOT），任何环境全量执行。

#include "TestHarness.h"

#include "SkillRules.h"

#include <QList>
#include <QString>

namespace {

struct Ctx
{
    QString name;
    QString desc;
    QString body;
};

// 解析便捷入口
Ctx parse(const QString &content)
{
    Ctx c;
    SkillRules::parseSkillDocument(content, &c.name, &c.desc, &c.body);
    return c;
}

} // namespace

int tst_skillrules()
{
    using namespace SkillRules;
    const int before = TestHarness::failCount();
    auto check = [](bool ok, const char *what) { TestHarness::check(ok, what); };

    // ── ① 无 frontmatter：meta 为空、正文取原文**不 strip**（lcc return {}, text 逐字保留）──
    {
        const Ctx c = parse(QString());
        check(c.name.isEmpty() && c.desc.isEmpty() && c.body.isEmpty(),
              "parseSkillDocument：空 content → 全空（无 frontmatter 路径）");
        const QString raw = QStringLiteral("plain text\n  indented line  \n");
        const Ctx c2 = parse(raw);
        check(c2.name.isEmpty() && c2.desc.isEmpty(), "parseSkillDocument：首行非 --- → meta 空");
        check(c2.body == raw, "parseSkillDocument：无 frontmatter 正文逐字保留（含空白不 strip）");
    }

    // ── ② 首行 --- 但无闭合行 → 整体视为正文 ─────────────────────────────
    {
        const Ctx c = parse(QStringLiteral("---\nno closing fence\n"));
        check(c.name.isEmpty() && c.desc.isEmpty(), "parseSkillDocument：无闭合行 → meta 空");
        check(c.body == QStringLiteral("---\nno closing fence\n"),
              "parseSkillDocument：无闭合行 → 整体正文逐字（含首行 ---）");
    }

    // ── ③ 有 frontmatter：name/description 提取、正文剥离与 trim ──────────
    {
        const Ctx c = parse(QStringLiteral("---\nname: alpha\ndescription: does things\n---\nbody line\n"));
        check(c.name == QStringLiteral("alpha"), "parseSkillDocument：name 平面标量提取");
        check(c.desc == QStringLiteral("does things"), "parseSkillDocument：description 提取");
        check(c.body == QStringLiteral("body line"), "parseSkillDocument：正文剥 frontmatter 且 trim");
    }

    // ── ④ 行终止符：\r\n 视作一个（meta 行剥 \r、闭合行识别不失效）────────
    {
        const Ctx c = parse(QStringLiteral("---\r\nname: win\r\ndescription: crlf\r\n---\r\nbody\r\n"));
        check(c.name == QStringLiteral("win"), "parseSkillDocument：CRLF 下 name 提取");
        check(c.desc == QStringLiteral("crlf"), "parseSkillDocument：CRLF 下 description 提取");
        check(c.body == QStringLiteral("body"), "parseSkillDocument：CRLF 正文剥离");
        const Ctx c2 = parse(QStringLiteral("---\nname: lf\r---\rbody"));
        check(c2.name == QStringLiteral("lf"), "parseSkillDocument：单 \\r 也作行终止符");
    }

    // ── ⑤ 平面标量形态：冒号后须空白/行尾；"name:x" 整行忽略 ──────────────
    {
        check(parse(QStringLiteral("---\nname:x\n---\nb\n")).name.isEmpty(),
              "parseSkillDocument：name:x（冒号后无空白）→ 整行忽略");
        check(parse(QStringLiteral("---\ndescription:x\n---\nb\n")).desc.isEmpty(),
              "parseSkillDocument：description:x → 整行忽略");
        check(parse(QStringLiteral("---\nname:\n---\nb\n")).name.isEmpty(),
              "parseSkillDocument：name 行尾（空值）→ 空串非忽略");
        check(parse(QStringLiteral("---\nname:\tvalue\n---\nb\n")).name == QStringLiteral("value"),
              "parseSkillDocument：冒号后制表符同样放行");
        check(parse(QStringLiteral("---\nname:   spaced   \n---\nb\n")).name == QStringLiteral("spaced"),
              "parseSkillDocument：值 trim");
    }

    // ── ⑥ 引号剥离：仅去**外层成对**引号，不成对/嵌套不处理（YAML 转义不做）──
    {
        check(parse(QStringLiteral("---\nname: \"q\"\n---\nb\n")).name == QStringLiteral("q"),
              "parseSkillDocument：成对双引号剥离");
        check(parse(QStringLiteral("---\nname: 'q'\n---\nb\n")).name == QStringLiteral("q"),
              "parseSkillDocument：成对单引号剥离");
        check(parse(QStringLiteral("---\nname: \"q\n---\nb\n")).name == QStringLiteral("\"q"),
              "parseSkillDocument：不成对引号原样保留");
        check(parse(QStringLiteral("---\nname: \"\"\n---\nb\n")).name.isEmpty(),
              "parseSkillDocument：空串引号剥成空值");
        check(parse(QStringLiteral("---\nname: \"a b\" tail\n---\nb\n")).name == QStringLiteral("\"a b\" tail"),
              "parseSkillDocument：仅外层成对才剥（引号不在两端→原样保留）");
    }

    // ── ⑦ 重复键 last-wins、未知键/缩进行忽略 ─────────────────────────────
    {
        const Ctx c = parse(QStringLiteral("---\nname: first\nname: second\n---\nb\n"));
        check(c.name == QStringLiteral("second"), "parseSkillDocument：重复键后者覆盖（PyYAML last-wins）");
        const Ctx c2 = parse(QStringLiteral("---\ntitle: nope\n  name: indented\nname: ok\n---\nb\n"));
        check(c2.name == QStringLiteral("ok"), "parseSkillDocument：未知键与缩进行忽略、顶格行命中");
    }

    // ── ⑧ resolveSkillName：meta 优先、缺省回目录名 ───────────────────────
    {
        check(resolveSkillName(QStringLiteral("meta"), QStringLiteral("dir")) == QStringLiteral("meta"),
              "resolveSkillName：metaName 非空优先");
        check(resolveSkillName(QString(), QStringLiteral("dir")) == QStringLiteral("dir"),
              "resolveSkillName：缺省 = 技能目录名（manifest.parent.name）");
        check(resolveSkillName(QString(), QString()).isEmpty(), "resolveSkillName：双空 → 空串");
    }

    // ── ⑨ resolveSkillDescription：缺省推导 = 正文首行 + 清洗 ─────────────
    {
        check(resolveSkillDescription(QString(), QStringLiteral("first line\nsecond"))
                  == QStringLiteral("first line"),
              "resolveSkillDescription：缺省取正文首行");
        check(resolveSkillDescription(QString(), QString()).isEmpty(),
              "resolveSkillDescription：空正文 → 空串（空串行语义）");
        check(resolveSkillDescription(QStringLiteral("from meta"), QStringLiteral("body"))
                  == QStringLiteral("from meta"),
              "resolveSkillDescription：metaDesc 优先于正文首行");
    }

    // ── ⑩ 清洗：开头 '#'/' ' 剥离 + 连续空白归一（meta/正文两路都过）───────
    {
        check(resolveSkillDescription(QStringLiteral("##  Head line"), QString()) == QStringLiteral("Head line"),
              "resolveSkillDescription：# 剥离 + 空白归一（meta 路径）");
        check(resolveSkillDescription(QString(), QStringLiteral(" # spaced\t\twords\nnext"))
                  == QStringLiteral("spaced words"),
              "resolveSkillDescription：首行推导路径同清洗（' '前缀+tab归一）");
        check(resolveSkillDescription(QStringLiteral("###"), QString()).isEmpty(),
              "resolveSkillDescription：纯 # 剥成空串");
        check(resolveSkillDescription(QStringLiteral("a#b"), QString()) == QStringLiteral("a#b"),
              "resolveSkillDescription：非开头的 # 保留");
    }

    // ── ⑪ skillsCatalogText：空表固定文案 / 逐行 "- name: desc" ───────────
    {
        check(skillsCatalogText(QList<SkillEntry>()) == QStringLiteral("(no skills found)"),
              "skillsCatalogText：空表 → (no skills found) 逐字");
        QList<SkillEntry> two = {
            {QStringLiteral("alpha"), QStringLiteral("first")},
            {QStringLiteral("beta"), QStringLiteral("second")},
        };
        check(skillsCatalogText(two)
                  == QStringLiteral("- alpha: first\n- beta: second"),
              "skillsCatalogText：逐行拼装保序、\\n 连接");
    }

    // ── ⑫ 模板第二形态：非 SkillEntry 的 {name,description} 结构同样可用 ──
    {
        struct Skill
        {
            QString name;
            QString description;
        };
        QList<Skill> one = {{QStringLiteral("s"), QStringLiteral("d")}};
        check(skillsCatalogText(one) == QStringLiteral("- s: d"),
              "skillsCatalogText：模板兼容 AgentLoop::Skill 形态（免转换零拷贝）");
    }

    return TestHarness::failCount() - before;
}
