#pragma once

// 运行时路径锚点单源头（header-only，仅 QtCore，零 IO）。
//
// 收口理由：改造前同一个逻辑存储区被三套锚点切开——settings.ini 钉 applicationDirPath()、
// 会话索引 index.json 钉进程 CWD（SessionStore::rootDirFor(QDir::currentPath())）、会话数据
// 与 skills 钉 m_workDir，FluentUI 配置还另走 CWD 相对的 ../config。启动目录一变，
// 「索引看得见、数据看不见」或反之，一个区域散在三个根上。本头把锚点收敛为一个：
//
//   <exe 目录>/../config            ← 唯一存储根（configRoot）
//   ├── config.json                 唯一配置文件（自定义 json 格式，单源 FluConfigStore::jsonFormat）
//   │                                 · app/*        宿主键（AppSettings 统一加组前缀，见该头）
//   │                                 · app/sessions 会话索引（原 index.json，见 SessionStore.h）
//   │                                 · config/*     FluentUI 自有键（主题/导航/语言镜像）
//   │                                 · translation/* FluentUI 翻译语言
//   └── .lite-harness/              会话存储区
//
// 配置文件从「settings.ini + config.ini 两份 Ini」合流为「config.json 一份 Json」的判据：
// 同一个存储区被两份配置、两套键名口径切开，改一处要记得改另一处；且 QConfFile 缓存键**只有
// absPath**（qsettings.cpp:153-171），同一路径被两种格式打开时先解析者的 readFunc 会独占那张
// 共享表——合流成一份文件后，这条约束只能靠「全仓同一个 Format 枚举值」满足，故格式单源必须是
// FluConfigStore::jsonFormat()，宿主侧不得自己 registerFormat 一个同名格式。
//       ├── skills/<name>/SKILL.md  技能库（全局共享，不再按 workDir 隔离）
//       └── sessions/<dataId>/      history.json + AgentConstants.h 登记的叶子目录
//
// 锚点选 exe 目录而非 CWD/workDir 的判据：发布包布局本就是 <pkg>/bin + <pkg>/config，
// 开发态是 build/bin + build/config——两处都已在盘上存在，零新增形态；且 exe 目录与
// settings.ini 既有锚点同根，引导期（QApplication 构造前）也能用 argv[0] 反推同一个根。
//
// 纪律：本头只做字符串派生，不 mkpath、不判存在、不读配置——落盘时机归各消费点
// （SessionStore 写索引前 mkpath、FluConfigStore::ensureDirFor 写文件前 mkpath）。
// `*For` 后缀是纯口（入参为上一级的返回值，零全局依赖，可进 ctest 直测）；
// 无参口是生产便捷口，内部现取 applicationDirPath()，无 QCoreApplication 实例当场炸——
// 与 AppSettings::reader() 同口径：静默拿到空串会把错路径永久钉进 static，比炸更糟。
#include <QCoreApplication>
#include <QDir>
#include <QString>

class LitePaths
{
public:
    LitePaths() = delete; // 纯静态锚点，禁止实例化

    // ---- 存储根 ----
    // 纯口：由 exe 目录反推存储根。入参空/全空白 → 返回空串（调用方自行决定回退，本头不猜）。
    // cleanPath 负责折叠 ".." 与统一分隔符，产出绝对形态（D:/pkg/config 而非 D:/pkg/bin/../config）。
    static QString configRootFor(const QString &exeDir)
    {
        if (exeDir.trimmed().isEmpty())
            return QString();
        return QDir::cleanPath(exeDir + QStringLiteral("/../config"));
    }

    // 生产口：存储根单源。无实例时 applicationDirPath() 返回空串 + qWarning
    // （qcoreapplication.cpp:2380-2386），configRootFor 随即给出空串——与其让空根
    // 顺着 static 缓存钉死，不如当场炸，与 AppSettings::reader() 的断言同一条理由。
    static QString configRoot()
    {
        Q_ASSERT_X(QCoreApplication::instance() != nullptr,
                   "LitePaths::configRoot",
                   "the storage root is derived from applicationDirPath(); call this only "
                   "after a QCoreApplication instance exists");
        const QString root = configRootFor(QCoreApplication::applicationDirPath());
        Q_ASSERT_X(!root.isEmpty(), "LitePaths::configRoot",
                   "applicationDirPath() yielded an empty string; the storage root is underivable");
        return root;
    }

    // ---- 存储根下的固定文件 ----
    // 配置文件名（不含扩展名）单源。App.cpp 把它交给 FluentUI 的 configure()，vendor 侧按注入
    // 的格式补扩展名（Json → .json）。两侧必须拼出**同一个绝对路径**：QConfFile 缓存键只有
    // absPath，拼出两个名字就是两个文件、两套内存表，合流当场失效（对表断言见 tst_configmerge）。
    static QString configFileName()
    {
        return QStringLiteral("config");
    }

    static QString configFilePathFor(const QString &root)
    {
        return joined(root, configFileName() + QStringLiteral(".json"));
    }
    // 旧会话索引落点：**只作一次性迁移的源**，不再有任何读写走这里（索引已并入 config.json
    // 的 app/sessions，见 SessionStore.h）。保留这一个派生函数的唯一理由是迁移必须知道旧文件名，
    // 而文件名散在调用点就等于开出第二个存储根锚点。名字里的 legacy 是刻意的：它让「新代码
    // 误当现行落点用」在评审时一眼可见——现行落点是 configFilePath() + 键 app/sessions。
    static QString legacyIndexFilePathFor(const QString &root)
    {
        return joined(root, QStringLiteral("index.json"));
    }

    // ---- 会话存储区（.lite-harness 中间层）----
    static QString storeRootFor(const QString &root)
    {
        return joined(root, QStringLiteral(".lite-harness"));
    }
    static QString sessionsRootFor(const QString &root)
    {
        return joined(storeRootFor(root), QStringLiteral("sessions"));
    }
    // 技能库：全局共享一套，不随 workDir 隔离（用户裁决）。
    static QString skillsDirFor(const QString &root)
    {
        return joined(storeRootFor(root), QStringLiteral("skills"));
    }
    // 用户自定义斜杠命令库（`/name` 展开为模板）：同样全局共享一套，不随会话/工作目录隔离
    // （用户裁决：config/.lite-harness/commands 下的 *.md 对所有会话可见）。
    static QString commandsDirFor(const QString &root)
    {
        return joined(storeRootFor(root), QStringLiteral("commands"));
    }
    // ---- 项目指令文件（AGENTS.md，注入块第 0 段的数据源）----
    // 文件名单源：两级候选（工程根 / 存储根）都走这一个名字，写死两处会漂移。
    static QString agentsFileName()
    {
        return QStringLiteral("AGENTS.md");
    }
    // 纯口：任意目录下的 AGENTS.md。入参是上一级的返回值（workDir 或 configRoot），
    // 零全局依赖、零 IO，可进 ctest 直测；本头只派生字符串，判存在归消费点。
    static QString agentsFileFor(const QString &dir)
    {
        return joined(dir, agentsFileName());
    }
    // 生产便捷口：全局兜底候选 `<configRoot>/AGENTS.md`。工程根候选由调用方以
    // agentsFileFor(workDir) 现推——workDir 是会话属性而非本头的存储锚点，收进来
    // 就等于给「唯一存储根」掺进第二种根。
    static QString globalAgentsFile()
    {
        return agentsFileFor(configRoot());
    }
    // 单会话数据根。空 dataId → 回退会话存储区本身，与改造前
    // AgentLoop::sessionDataRoot() 的「无 ID = 未隔离」语义逐字对齐（删除护栏依赖这条回退
    // 形态判「未隔离」，见 LiteHarness::destroySessionPage）。
    static QString sessionDataRootFor(const QString &root, const QString &dataId)
    {
        if (dataId.isEmpty())
            return storeRootFor(root);
        return joined(sessionsRootFor(root), dataId);
    }

    // ---- 项目指令拆分产物（会话级 `.agents/`，s18.9）----
    // 落点 `<会话根>/.agents/`：与 .task/.memory/.activity 同族分片惯例（删会话即连带清，
    // 无跨会话共享缓存）。目录名字面量与 AgentConstants::kAgentsDirName 逐字同源——
    // 本头**不得** include AgentConstants.h（AgentConstants → AppSettings → LitePaths 成环），
    // 两处相等由 tst_litepaths / tst_agentconst 交叉断言钉死，漂移即红。
    // 索引文件名复用 agentsFileName()：与源文件同名是刻意的（注入段标题与用户认知都叫
    // 「AGENTS.md」），模块另立 agents-<模块>.md，故索引不会被孤儿清理的 `agents-*.md` 命中。
    static QString sessionAgentsDirFor(const QString &sessionRoot)
    {
        return joined(sessionRoot, QStringLiteral(".agents"));
    }
    static QString sessionAgentsIndexFor(const QString &sessionRoot)
    {
        return joined(sessionAgentsDirFor(sessionRoot), agentsFileName());
    }

    // ---- 自更新暂存区与待切换标记（s17.12，判据单源 UpdateRules.h）----
    // 落点刻意选在数据根内 `<configRoot>/.lite-harness/.update`，两条理由都是硬的：
    // ① 与安装根同卷——换体的改名步骤必须是同卷重命名，跨卷会退化成「复制再删」，
    //    既慢又失去原子性（失败时留下半新半死的安装树）；
    // ② 数据根不在发布 zip 里（实测 zip 只含 bin/plugins/translations），换体永不触碰本
    //    目录，marker 因此能活过换体、被下一个实例读到。
    // 本头仍只做字符串派生：mkpath 与读写时机一律归 UpdateManager 消费点。
    static QString updateDirFor(const QString &root)
    {
        return joined(storeRootFor(root), QStringLiteral(".update"));
    }
    static QString updateStagingDirFor(const QString &root)
    {
        return joined(updateDirFor(root), QStringLiteral("staging"));
    }
    static QString updateArchivePathFor(const QString &root)
    {
        return joined(updateDirFor(root), QStringLiteral("incoming.zip"));
    }
    static QString updateMarkerPathFor(const QString &root)
    {
        return joined(updateDirFor(root), QStringLiteral("pending-swap.json"));
    }

    // ---- 会话每日 token 消耗账本（新会话页热力图数据源，见 ActivityLedger.h）----
    // 落点 `<会话根>/.activity/daily.json`，对齐 sessions/<id>/ 下 .task/.memory/.transcripts
    // 的既有分片惯例——删会话即连带清账本，无跨会话聚合文件、无清理策略。
    static QString activityDirFor(const QString &sessionRoot)
    {
        return joined(sessionRoot, QStringLiteral(".activity"));
    }
    static QString activityDailyPathFor(const QString &sessionRoot)
    {
        return joined(activityDirFor(sessionRoot), QStringLiteral("daily.json"));
    }

    // ---- 会话图片附件目录（s18.6 图片输入，判据单源 ImageAttach.h / MessageContent.h）----
    // 落点 `<会话根>/.attachments/`，与 .activity/.task/.transcripts 同族分片惯例：
    // 删会话即连带清图，无跨会话共享缓存（同图靠内容哈希命名在同目录内天然去重，
    // 不做跨会话去重——那会让「删一个会话」牵连另一个会话的历史附件）。
    // 二进制刻意**不内联进 history.json**：那张文件是每工具批全量重写，内联等于把
    // MB 级载荷按工具轮数倍乘落盘，且 token 计量与压缩闸门会把它估成天文数字。
    static QString attachmentsDirFor(const QString &sessionRoot)
    {
        return joined(sessionRoot, QStringLiteral(".attachments"));
    }

    // ---- 编辑快照目录（write_file/edit_file 写前的原文副本 + 台账）----
    // 落点 `<会话根>/.checkpoint/`，与 .activity/.task/.transcripts/.attachments 同族分片惯例：
    // 删会话即连带清快照，无跨会话共享缓存（同 .attachments 那条裁决理由）。
    // 目录名字面量与 AgentConstants::kCheckpointDirName 逐字同源——本头**不得** include
    // AgentConstants.h（AgentConstants → AppSettings → LitePaths 成环），两处相等由
    // tst_litepaths / tst_agentconst 交叉断言钉死，漂移即红。
    static QString checkpointDirFor(const QString &sessionRoot)
    {
        return joined(sessionRoot, QStringLiteral(".checkpoint"));
    }
    static QString checkpointLedgerFor(const QString &sessionRoot)
    {
        return joined(checkpointDirFor(sessionRoot), QStringLiteral("ledger.jsonl"));
    }

    // ---- 无参便捷口（生产调用点用这一组）----
    static QString configFilePath() { return configFilePathFor(configRoot()); }
    static QString legacyIndexFilePath() { return legacyIndexFilePathFor(configRoot()); }
    static QString storeRoot() { return storeRootFor(configRoot()); }
    static QString sessionsRoot() { return sessionsRootFor(configRoot()); }
    static QString skillsDir() { return skillsDirFor(configRoot()); }
    static QString commandsDir() { return commandsDirFor(configRoot()); }
    static QString sessionDataRoot(const QString &dataId)
    {
        return sessionDataRootFor(configRoot(), dataId);
    }

private:
    // 拼接并归一：root 为空时炸——空根拼出来的 "/config.json" 在 Windows 下解析成
    // 「当前驱动器根」，是改造前那条已知错路径，本头不再提供抵达它的路径。
    static QString joined(const QString &root, const QString &leaf)
    {
        Q_ASSERT_X(!root.isEmpty(), "LitePaths::joined",
                   "the storage root must not be empty; derive it via configRoot()/configRootFor()");
        return QDir::cleanPath(root + QLatin1Char('/') + leaf);
    }
};
