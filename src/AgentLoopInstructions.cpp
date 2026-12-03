// 项目指令文件（AGENTS.md）读盘侧：两级候选（工程根 → 存储根）命中即止、按 mtime+size
// 惰性缓存；命中后切成「会话级 `.agents/` 索引 + agents-<模块>.md」，只把索引交给注入块第 0 段。
// 判据（顺序/命中即止/判空/截断/签名/切分/slug/索引渲染）全在纯头（可 ctest 直测），
// 本 TU 只做 IO 与接线：
//   · ProjectInstructions.h —— 两级候选、命中即止、签名、整份/索引两种段拼装；
//   · AgentsSplit.h —— 围栏状态机切分、slug、索引/模块渲染、单模块截断。
//
// fail-open 是硬红线：拆分/写盘任一失败 → 回退整份注入（受 kProjectInstructionsCharBudget
// 截断）+ LOG_WARN。宁可多花 token，不可让模型以为「项目没有规则」。

#include "AgentLoop.h"

#include "AgentsSplit.h"          // 切分判据单源（纯头，QtCore-only）
#include "LitePaths.h"            // 候选路径与 .agents 落点派生单源
#include "ProjectInstructions.h"  // 两级候选/签名/段拼装判据单源（纯头，QtCore-only）
#include "AgentConstants.h"       // 预算与目录名单点取值
#include "LiteLog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace {

// 原子写（QSaveFile：同目录临时文件 + 改名，半截文件不会顶替好文件）。
bool writeFileAtomic(const QString &path, const QString &content, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = QStringLiteral("cannot open ") + path;
        return false;
    }
    const QByteArray bytes = content.toUtf8();
    if (file.write(bytes) != bytes.size()) {
        *error = QStringLiteral("short write to ") + path;
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        *error = QStringLiteral("cannot commit ") + path;
        return false;
    }
    return true;
}

// 幂等写：内容相同则不动文件。重建每回合都可能被触发（源签名变化时），无脑重写会让
// `.agents` 里每个文件的 mtime 每回合都跳，用户侧编辑器/备份/索引工具跟着抖。
bool writeIfChanged(const QString &path, const QString &content, QString *error)
{
    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly)) {
        const QString current = QString::fromUtf8(existing.readAll());
        existing.close();
        if (current == content)
            return true;
    }
    return writeFileAtomic(path, content, error);
}

// 落盘：模块先写、索引最后写。索引代表「本次重建完成」，故模块失败时旧索引仍指向旧文件，
// 不留「新索引 + 缺模块」的半成品。indexOut 回传本次索引正文（调用方注入用，免二次拼装）。
bool writeAgentsModules(const QString &agentsDir, const QString &sourcePath,
                        const AgentsSplit::Result &split, QString *indexOut, QString *error)
{
    if (!QDir().mkpath(agentsDir)) {
        *error = QStringLiteral("cannot create ") + agentsDir;
        return false;
    }
    QStringList expected;
    for (const AgentsSplit::Module &module : split.modules) {
        const QString body =
            AgentsSplit::truncateBody(module.body, AgentConst::kAgentsModuleCharBudget);
        const QString content = AgentsSplit::renderModule(module.title, body);
        if (!writeIfChanged(QDir(agentsDir).filePath(module.fileName), content, error))
            return false;
        expected.append(module.fileName);
    }

    const QString index = AgentsSplit::renderIndex(split, sourcePath, agentsDir);
    const QString indexPath = QDir(agentsDir).filePath(LitePaths::agentsFileName());
    if (!writeIfChanged(indexPath, index, error))
        return false;

    // 孤儿清理：只删本次清单之外的 `agents-*.md`；索引 AGENTS.md 与用户手放的其他文件
    // 一律不碰。刻意不用 manifest 记账——`.agents` 是程序私有派生目录（模块首行有
    // generated 标记），少一个账本文件就少一种坏形态，护栏就是这条通配。
    const QStringList stale =
        QDir(agentsDir).entryList({QStringLiteral("agents-*.md")}, QDir::Files);
    for (const QString &name : stale) {
        if (expected.contains(name))
            continue;
        if (!QFile::remove(QDir(agentsDir).filePath(name)))
            LOG_WARN << "[instructions] cannot remove stale module " << name;
    }

    if (indexOut)
        *indexOut = index;
    return true;
}

} // namespace

QString AgentLoop::projectInstructions() const
{
    // 候选顺序单源在纯头：工程根在前、存储根在后，互斥回退（不是叠加）。
    // configRoot 走 LitePaths 生产口——本函数只在会话回合里被调（run() 召回续延），
    // 此刻 QCoreApplication 实例必在，不会踩该口「无实例即炸」的引导期约束。
    const QStringList candidates =
        ProjectInstructions::candidatesFor(m_workDir, LitePaths::configRoot());

    const QString path = ProjectInstructions::selectExisting(
        candidates, [](const QString &candidate) {
            const QFileInfo info(candidate);
            return info.isFile() && info.isReadable();
        });
    if (path.isEmpty()) {
        // 两级都不存在：清缓存并返回空串 → 注入块不产生第 0 段，产物与改造前逐字节一致
        // （「零 AGENTS.md 会话零 overhead」纪律，同「零技能+零记忆不产生注入块」）。
        m_instructionsSignature.clear();
        m_instructionsSection.clear();
        return QString();
    }

    // 签名 = 路径 + mtime(ms) + 字节数（单源纯头拼接）。会话中途编辑 AGENTS.md 不需要
    // 显式失效钩子：下一回合签名不符即重读并重建 `.agents`。路径也在签名里，换工作目录/
    // 换命中层级同样自动失效——刻意的超集，只靠 mtime 会漏掉「同秒改完且改回原大小」这一类。
    const QFileInfo info(path);
    const QString signature = ProjectInstructions::signatureFor(
        path, info.lastModified().toMSecsSinceEpoch(), info.size());
    if (signature == m_instructionsSignature)
        return m_instructionsSection;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        // 读失败（占用/权限）：返回空串但**不落签名缓存**，下一回合重试。
        // 落缓存就等于把一次瞬时失败钉到文件被改动为止——静默失效比多读一次贵得多。
        // 偏差登记：skills 侧单文件读失败是静默跳过，本处留 LOG_WARN 痕迹——AGENTS.md
        // 是用户显式放在项目根的指令文件，读不到属可观测降级，不该无声。
        LOG_WARN << "[instructions] cannot open " << path;
        return QString();
    }
    const QString text = QString::fromUtf8(file.readAll());

    // 命中来源留痕：两级回退是「静默择一」，用户不看日志就无从知道到底加载了哪一份
    // （项目根那份存在时全局那份被完全忽略，这条不对称必须有观测面）。
    LOG_INFO << "[instructions] loaded " << path << " (" << text.size() << " chars)";

    const AgentsSplit::Result split = AgentsSplit::split(text);
    if (!split.splittable) {
        // 无 `##` 或只有一个模块：拆分的额外往返不抵收益，保持改造前整份注入（字节等价）。
        m_instructionsSection = ProjectInstructions::formatSection(
            path, text, AgentConst::kProjectInstructionsCharBudget);
        m_instructionsSignature = signature;
        LOG_INFO << "[instructions] not splittable (" << split.modules.size()
                 << " modules), full injection";
        return m_instructionsSection;
    }

    const QString agentsDir = LitePaths::sessionAgentsDirFor(sessionDataRoot());
    QString index;
    QString failure;
    if (!writeAgentsModules(agentsDir, path, split, &index, &failure)) {
        // fail-open：拆分/写盘失败绝不静默丢指令，回退整份注入并留痕。
        // 签名照落（稳定失败状态不每回合重试写盘）；源文件一改即重试。
        LOG_WARN << "[instructions] module split failed (" << failure
                 << "), falling back to full injection";
        m_instructionsSection = ProjectInstructions::formatSection(
            path, text, AgentConst::kProjectInstructionsCharBudget);
        m_instructionsSignature = signature;
        return m_instructionsSection;
    }

    m_instructionsSection = ProjectInstructions::formatIndexSection(
        path, agentsDir, index, AgentConst::kAgentsIndexCharBudget);
    m_instructionsSignature = signature;
    LOG_INFO << "[instructions] injected index " << index.size() << " chars, "
             << split.modules.size() << " modules under " << agentsDir;
    return m_instructionsSection;
}