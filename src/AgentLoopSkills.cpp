// 技能（lcc s07 SkillManager 语义内联）：scanSkills 重建技能表、skillsCatalog 供 system prompt、
// load_skill 返回全文。技能目录始终跨会话共享 <workDir>/.lite-harness/skills。

#include "AgentLoop.h"

#include "LitePaths.h" // 技能库根单源：<configRoot>/.lite-harness/skills（全局共享，不随 workDir）
#include "SkillRules.h" // frontmatter/清洗/catalog 判据单源（tst_skillrules 直测）


#include <QDir>
#include <QFile>
#include <QFileInfo>

void AgentLoop::scanSkills()
{
    // 对应 lcc scan_skills()：整表重建；skills 目录缺失静默为空（对应 python return）
    m_skills.clear();

    // lcc env.py: workDir/"skills"；lite 有意偏差：收进 .lite-harness 中间目录，不在用户项目根撒目录。
    // 存储根统一后技能库改落 <configRoot>/.lite-harness/skills——**全局共享一套**（用户裁决），
    // 不再随 workDir 隔离：换工作目录不再换技能，与 skills 本就跨会话共享的既有语义一致。
    const QString skillsDir = LitePaths::skillsDir();
    if (!QFileInfo(skillsDir).isDir())
        return;

    // 越界防护根：解析后的清单必须仍位于 skills 目录内（lcc resolve().is_relative_to(root) 等价；
    // canonicalFilePath 已归一化，root 为空表示目录不可解析）
    const QString root = QFileInfo(skillsDir).canonicalFilePath();
    if (root.isEmpty())
        return;

    // 对应 sorted(glob("*/SKILL.md"))：按目录名升序遍历。微小偏差：python glob 跳过 "." 开头的
    // 隐藏目录，QDir::entryList 会包含——lite 有意超集，不作特判
    QStringList dirs = QDir(skillsDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    dirs.sort(); // 码点升序 ≈ python sorted()（Windows 下 nt 文件系统 python 以 casefold 为键，差异极微）

    for (const QString &dirName : dirs)
    {
        const QString manifestPath = QDir(skillsDir).filePath(dirName + QStringLiteral("/SKILL.md"));
        const QFileInfo manifestInfo(manifestPath);
        if (!manifestInfo.isFile()) // 对应 not is_file() → continue（QFileInfo::isFile 跟随符号链接，语义一致）
            continue;
        const QString resolved = manifestInfo.canonicalFilePath(); // 对应 resolve()
        if (resolved.isEmpty() || (resolved != root && !resolved.startsWith(root + QLatin1Char('/'))))
            continue; // 逃逸出 skills 根（符号链接指向外部等）→ 跳过

        QFile file(resolved);
        if (!file.open(QIODevice::ReadOnly))
            continue; // 偏差：lcc 单文件读失败会抛异常中止整次扫描；lite 跳过该条继续（更稳健的有意超集）
        const QString content = QString::fromUtf8(file.readAll()); // 对应 read_text(encoding="utf-8")

        // frontmatter 定位 + 极简 YAML 解析 + name/description 缺省推导与清洗：
        // 判据单源 SkillRules.h（tst_skillrules 直测），本 TU 只留目录遍历与文件读 IO。
        QString metaName;
        QString metaDesc;
        QString body;
        SkillRules::parseSkillDocument(content, &metaName, &metaDesc, &body);
        const QString name = SkillRules::resolveSkillName(metaName, dirName);
        const QString description = SkillRules::resolveSkillDescription(metaDesc, body);

        // content 保存整份文件原文（含 frontmatter，对应 "content": text）
        // 对应 python dict 赋值语义：同名后扫覆盖值但保留原插入位置（catalog 依首次出现顺序）
        bool replaced = false;
        for (Skill &existing : m_skills)
        {
            if (existing.name == name)
            {
                existing = Skill{name, description, content};
                replaced = true;
                break;
            }
        }
        if (!replaced)
            m_skills.append(Skill{name, description, content});
    }
}

QString AgentLoop::skillsCatalog() const
{
    // 判据单源 SkillRules::skillsCatalogText（tst_skillrules 直测）：空 → "(no skills found)"、
    // 逐行 "- {name}: {description}" 以 \n 连接。模板同时接受 Skill（带 content）与 SkillEntry。
    return SkillRules::skillsCatalogText(m_skills);
}

QString AgentLoop::runLoadSkill(const QJsonObject &args) const
{
    // 对应 lcc run_load_skill → skill_manager.load(name)：命中返回整份原文，未命中返回错误文本
    // 偏差：lcc 缺 name 参数直接 TypeError 崩溃；此处回落空串返回 Unknown 错误
    // （与 todo_write 缺参的 Graceful 处理同风格）
    const QString name = args.value(QStringLiteral("name")).toString();
    for (const Skill &skill : m_skills)
    {
        if (skill.name == name)
            return skill.content;
    }
    return QStringLiteral("Error: Unknown skill '%1'").arg(name);
}
