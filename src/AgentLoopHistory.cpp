// 会话历史持久化：history.json 落盘与磁盘恢复（保留 [0] system、回填孤儿 tool_call 占位、恢复模型）。
// 本函数**不再**碰会话索引——索引已并入 config.json，续活链随 lastActiveMs 一并删除（理由见末尾注释）。

#include "AgentLoop.h"
#include "LiteLog.h"

#include "AgentLoopInternal.h"
#include "CompactTranscript.h"
#include "LitePaths.h" // activityDailyPathFor 锚点单源（会话每日消耗账本落点）

#include <QJsonDocument>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QPair>
#include <QSaveFile>
#include <QJsonArray>

// 会话历史落盘（按会话隔离，路径派生自 sessionDataRoot）：仅写纯 wire 消息（除 [0] 系统消息），
// 展示层元数据不入库。落盘后**不再**触碰会话索引——原先这里刷一次 lastActiveMs 续活，
// 索引并入 config.json 后该字段连同续活链一并删除（判据见本函数末尾注释）。
void AgentLoop::persistHistory()
{
    // 回退路径（无 ID）与空历史：不落盘，避免污染全局 .lite-harness 目录
    if (m_sessionDataId.isEmpty() || m_messages.size() <= 1)
        return;

    QJsonArray conversation;
    for (int i = 1; i < m_messages.size(); ++i)
        conversation.append(m_messages.at(i));

    QJsonObject root;
    root[QStringLiteral("version")] = 1;
    root[QStringLiteral("model")] = m_model;
    root[QStringLiteral("messages")] = conversation;

    const QString path = QDir(sessionDataRoot()).filePath(QStringLiteral("history.json"));
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    // 失败不再静默 return：会话历史丢失属数据完整性事故，必须留痕（路径 + 原因）便于排查
    if (!file.open(QIODevice::WriteOnly))
    {
        LOG_WARN << QStringLiteral("[history] persistHistory 打开失败 %1: %2")
                                   .arg(path, file.errorString());
        return;
    }
    // Compact 而非 Indented：本文件只由 loadSavedHistory/CompactTranscript 用
    // QJsonDocument::fromJson 机器读取，无任何人类阅读或 diff 用途（人看历史走 UI）。
    // Indented 让体积与序列化开销涨 2-3 倍，而 persistHistory 是**每工具批**都全量重写
    // 一次（调用点见 AgentLoopRequest.cpp 批尾），长会话下这是落盘字节的大头。
    // 读侧 fromJson 对两种形态等价，无兼容性代价。
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!file.commit())
    {
        LOG_WARN << QStringLiteral("[history] persistHistory 提交失败 %1: %2")
                                   .arg(path, file.errorString());
        return;
    }

    // 此处**不再**续活会话索引（原 SessionStore::touchEntry 已随索引并入 config.json 一并删除）。
    // 理由：索引现在住在 config.json 的 app/sessions 里，「每批落盘刷一次 lastActiveMs」等于
    // **每回合重写整份配置**（含 apiToken 与 FluentUI 全部键），且文件身份一变就把宿主侧
    // SettingsCache 与 FluentUI 两侧的读缓存互相打穿——正是 §9.10 问题② 花力气修掉的那格。
    // 而全仓检索实证：lastActiveMs **没有任何读取方**（启动恢复排序用 createdMs，
    // 见 LiteHarness::restoreSessions），所以删的是字段本身而非降频——留着它只会被下一个人
    // 重新接上续活链。将来若真要做「按最近使用排序」，正确信号是这里刚写的 history.json 的
    // mtime（它本来就是每回合被写的文件，读它不需要额外写配置）。
}

// /clear 执行体（ChatSessionPage 弹 FluMessageBox 确认后才调用；run() 拦截 /clear 只发
// sessionClearRequested 请求信号，确认交互归 UI 层）。「清消息 ≠ 删会话」：只动下面三处，
// 会话本体（索引/标题/数据目录/.memory/.task/定时任务/goal/模型选择）全部保留。
// ① 内存历史只留 [0] system 占位：与 loadSavedHistory 的 [0] 语义同源（system 从不入盘、
//    也不该被清）；全抹成空会让「从未发消息」与「清空过」两种形态无法区分，保留 [0] 即可。
// ② 显式删 history.json：persistHistory 对 size()<=1 早退**不写盘**，只清内存会让旧文件
//    残留——重启恢复（loadSavedHistory）会把清掉的消息原样读回，「清空」名存实亡。删文件
//    后「文件不存在」正是 loadSavedHistory 的全新会话静默分支，恢复即空页。
// ③ .transcripts/transcript_*.jsonl 一并清：消息清空后转写链成孤儿残留。删除复用
//    CompactTranscript::isSafeTranscriptPath 同判据（目录直下 + 文件名形态），与压缩回放
//    的路径红线同源，防越界删除。
void AgentLoop::clearSession()
{
    if (m_messages.size() > 1)
        m_messages.remove(1, m_messages.size() - 1);
    m_userTurns = 0; // 底部状态条「第 N 轮」回零：历史已清，下一句用户发言经 run() 自增

    const QString root = sessionDataRoot();
    const QString historyPath = QDir(root).filePath(QStringLiteral("history.json"));
    if (QFile::exists(historyPath) && !QFile::remove(historyPath))
        LOG_WARN << QStringLiteral("[clear] history.json 删除失败 %1").arg(historyPath);

    const QDir transcriptsDir(QDir(root).filePath(QStringLiteral(".transcripts")));
    if (transcriptsDir.exists())
    {
        const QFileInfoList transcripts = transcriptsDir.entryInfoList(
            QStringList() << QStringLiteral("transcript_*.jsonl"), QDir::Files);
        for (const QFileInfo &entry : transcripts)
        {
            if (!CompactTranscript::isSafeTranscriptPath(root, entry.absoluteFilePath()))
                continue; // 形态不符不删（与回放同判据，防越界）
            if (!QFile::remove(entry.absoluteFilePath()))
                LOG_WARN << QStringLiteral("[clear] transcript 删除失败 %1")
                                              .arg(entry.absoluteFilePath());
        }
    }
}

// s18.6 图片输入批：把待发附件落进 <会话根>/.attachments/，返回可入历史的裸名清单。
//
// 为什么在这里落盘而不是输入框：只有本类知道会话根（sessionDataRoot 的单源），而输入框
// 是跨会话复用的控件；也是在这里而不是请求装配段：装配段每工具批都跑，附件只该写一次。
//
// 两条刻意的取舍：
// ① **按内容哈希命名 ⇒ 同图重复粘贴天然落一份**，第二次只复用不重写（exists 早退）。
// ② 写失败的图**不入清单**——宁缺勿错：一条引用着一个不存在的文件的 history，会让之后
//    每一轮请求都撞上展开降级，比这一张图没发出去更糟。失败留 LOG_WARN 而非弹窗，
//    与全仓「工具侧失败折叠成文本/日志」同口径。
// ③ 无 sessionDataId 的会话（未隔离）回退全局存储根，附件会落进共享目录且删会话不清理。
//    现状下每条会话都由 LiteHarness::createSession 赋 uuid8，本分支只为不把路径写死而保留。
QStringList AgentLoop::stageAttachments(const QList<ImageAttach::Pending> &images)
{
    QStringList staged;
    if (images.isEmpty())
        return staged;

    const QString dir = LitePaths::attachmentsDirFor(sessionDataRoot());
    if (!QDir().mkpath(dir))
    {
        LOG_WARN << QStringLiteral("[attach] 附件目录创建失败 %1，本轮图片全部丢弃").arg(dir);
        return staged;
    }

    for (const ImageAttach::Pending &image : images)
    {
        const QString name = image.name();
        if (name.isEmpty() || staged.contains(name))
            continue; // 类型认不出（不该发生）或本批内重复
        const QString path = QDir(dir).filePath(name);
        if (QFileInfo::exists(path))
        {
            staged.append(name); // 同名即同内容，历史里已有这张图
            continue;
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
        {
            LOG_WARN << QStringLiteral("[attach] 打开失败 %1: %2")
                                       .arg(path, file.errorString());
            continue;
        }
        if (file.write(image.bytes) != image.bytes.size() || !file.commit())
        {
            LOG_WARN << QStringLiteral("[attach] 落盘失败 %1: %2")
                                       .arg(path, file.errorString());
            continue;
        }
        staged.append(name);
    }
    return staged;
}

// 从磁盘恢复历史到 m_messages：保留 [0] 系统消息，追加落盘消息，恢复模型。
// 关键正确性约束：assistant.tool_calls 声明的每个调用都必须紧跟其 tool 结果消息，否则
// 下一轮请求会被上游 400（tool_call_id 无匹配）。故采用"逐段 flush"策略——遍历落盘数组
// 时记录每个 assistant 声明的 tool_call_id 与已出现的 tool 结果，遇到"下一段非 tool 消息或
// 数组结束"即为该 assistant 的边界，为缺失结果的 id 就地补占位 tool 消息。
bool AgentLoop::loadSavedHistory(QString *error)
{
    if (m_sessionDataId.isEmpty())
    {
        if (error)
            *error = tr("会话未分配数据目录 ID，无法定位历史文件");
        return false;
    }

    const QString path = QDir(sessionDataRoot()).filePath(QStringLiteral("history.json"));
    // 文件不存在 = 全新会话（非错误），静默返回
    if (!QFile::exists(path))
        return false;

    QFile rf(path);
    if (!rf.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        if (error)
            *error = tr("无法打开历史文件：%1").arg(path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(rf.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (error)
            *error = tr("历史文件解析失败：%1").arg(parseError.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    const QString model = root.value(QStringLiteral("model")).toString();
    if (!model.isEmpty())
        m_model = model;

    const QJsonArray conversation = root.value(QStringLiteral("messages")).toArray();
    QVector<QJsonObject> rebuilt;
    if (!m_messages.isEmpty())
        rebuilt.append(m_messages.first()); // [0] 系统消息占位，稍后按恢复内容重建

    QSet<QString> presentToolIds;                       // 历史里已存在的 tool 结果 id
    QHash<QString, QPair<QString, QString>> nameArgs;   // tool_call_id -> {工具名, 参数串}
    QStringList pendingAssistantCallIds;                // 当前 assistant 声明、等待其 tool 结果 flush 的 id

    // 补占位：把 pendingAssistantCallIds 中尚未落结果的 id 生成占位 tool 消息并清空
    auto flushOrphans = [&]() {
        for (const QString &id : std::as_const(pendingAssistantCallIds))
        {
            if (presentToolIds.contains(id))
                continue;
            // C 类禁翻区（第十一轮 F3a）：本串落盘 history.json 并回灌 LLM 上下文，
            // 若走 tr() 英文界面下会把译文污染进模型输入——一律恒中文源，不进翻译
            rebuilt.append(AgentLoopDetail::makeToolResult(
                id, QStringLiteral("(恢复：工具结果不可用)")));
            presentToolIds.insert(id);
        }
        pendingAssistantCallIds.clear();
    };

    for (const QJsonValue &value : conversation)
    {
        const QJsonObject obj = value.toObject();
        const QString role = obj.value(QStringLiteral("role")).toString();
        if (role == QLatin1String("assistant"))
        {
            flushOrphans(); // 新 assistant 边界：先补齐上一段 assistant 的缺失结果
            const QJsonArray toolCalls = obj.value(QStringLiteral("tool_calls")).toArray();
            for (const QJsonValue &c : toolCalls)
            {
                const QJsonObject co = c.toObject();
                const QString id = co.value(QStringLiteral("id")).toString();
                const QJsonObject fn = co.value(QStringLiteral("function")).toObject();
                nameArgs.insert(id, qMakePair(fn.value(QStringLiteral("name")).toString(),
                                              fn.value(QStringLiteral("arguments")).toString()));
                pendingAssistantCallIds.append(id);
            }
            rebuilt.append(obj);
        }
        else if (role == QLatin1String("tool"))
        {
            presentToolIds.insert(obj.value(QStringLiteral("tool_call_id")).toString());
            rebuilt.append(obj);
        }
        else
        {
            flushOrphans(); // user/其它角色边界：同样先补齐前段 assistant 的缺失结果
            rebuilt.append(obj);
        }
    }
    flushOrphans(); // 数组结束：处理最后一段 assistant

    m_messages = rebuilt;
    // 会话回合数播种（底部状态条「第 N 轮」）：重启恢复若不播种，恢复出来的会话会一律
    // 显示「第 1 轮」——那是撒谎（明明已经聊了十轮）。以重建后的历史里 role=user 条数为准，
    // 下一句用户发言经 run() ++ 即接上实时计数。
    // 已知偏差（刻意接受，不为本读数改 history.json schema 加计数字段）：压缩改写历史后
    // 存量 user 条数少于真实开过的回合数，此时读数偏小——口径边界已写进 getter 头注释与
    // UI tooltip；孤儿占位只补 tool 消息、不产 user，故不影响本计数
    m_userTurns = 0;
    for (const QJsonObject &m : std::as_const(rebuilt))
        if (m.value(QStringLiteral("role")).toString() == QLatin1String("user"))
            ++m_userTurns;
    rebuildSystemPromptMessage(); // 按恢复后的 workDir/会话根/技能目录重建 [0]（修1 静态化）
    // 修4：恢复会话 = 历史整体改写，prompt_tokens 锚作废（回退本地全量估算，下次 usage 重锚）
    m_tokenAnchor = -1;
    m_historyRewrittenSinceAnchor = true;
    return true;
}

// 会话重启的只读回放序列：把压缩摘要消息沿 <会话根>/.transcripts 的转写链
// 展开成被它替换掉的前序消息（判据与降级语义单源 CompactTranscript.h）。
// 红线：本函数只读——不写回 m_messages，故展开内容不进请求上下文、不进 token 计量、
// 不随 persistHistory 落盘；压缩后的历史仍是唯一发送源。失败一律保留原摘要消息。
QVector<QJsonObject> AgentLoop::replayHistoryMessages() const
{
    if (m_messages.isEmpty())
        return QVector<QJsonObject>();
    return CompactTranscript::expand(m_messages.mid(1), sessionDataRoot());
}

// 会话每日 token 消耗落账（新会话页热力图数据源，见 ActivityLedger.h）：
// 承 adoptUsageAnchor 的 usage 快照，读改写 <会话根>/.activity/daily.json，成功即 emit
// activitySessionChanged(m_sessionDataId)。卫兵与 persistHistory 同——无 dataId 不落账
// （未隔离会话不污染全局 .lite-harness 目录）。invalid 快照**在本函数入口即早退**：
// 判据仍单源在 UsageTokens::fromUsage（prompt>0），与 accumulateSnapshot / Totals::add 同一条，
// 本函数不另立判据、只是把它前移到 IO 之前——账本内容逐字节不变（无效快照本就被
// accumulateSnapshot 忽略、零值日又被回滚删除），省掉的纯粹是一次「读出原样、写回原样」
// 的空转原子重写 + 一次全量合并广播 + 一次热力图重绘。对不吐 usage 的兼容端点，
// 这是每个请求一次的主线程 IO，不是可忽略的常数。
//
// 落盘失败仅 LOG_WARN、不打断回合、不 emit——消耗账本是观测面而非承重数据，一次失败
// 至多让热力图少一格读数，不影响 history.json 与会话恢复。半写文件下次读会走
// ActivityLedger::readDaily 的「坏 JSON → 空表」降级路径，不污染聚合。
void AgentLoop::appendActivityLedger(const UsageTokens::Snapshot &snapshot)
{
    if (m_sessionDataId.isEmpty())
        return;
    // invalid 快照早退（判据单源 UsageTokens::fromUsage，与 accumulateSnapshot 同一条）：
    // 省下「读出原样、写回原样」的一次原子重写 + 全量合并广播 + 热力图重绘。
    if (!snapshot.valid)
        return;

    const QString path = LitePaths::activityDailyPathFor(sessionDataRoot());
    QDir().mkpath(QFileInfo(path).absolutePath()); // 目录首用自愈（仿 AgentConstants 惯例）

    auto data = ActivityLedger::readDaily(path);
    const QDate today = QDate::currentDate();
    ActivityLedger::DayTotal &day = data[today];
    ActivityLedger::accumulateSnapshot(day, snapshot);
    // 无效快照：accumulateSnapshot 不动 day，但 data[today] 已插入默认值 DayTotal{}。
    // 若不回滚，daily.json 会多出「零值日」条目、下次读回聚合出「有账但全 0」的假形态。
    // 判据：calls==0 即从未累加过，直接删除该键。
    if (day.calls == 0 && day.prompt == 0 && day.completion == 0)
        data.remove(today);

    if (!ActivityLedger::writeDaily(path, data)) {
        LOG_WARN << QStringLiteral("[activity] daily.json 落账失败 %1").arg(path);
        return;
    }
    emit activitySessionChanged(m_sessionDataId);
}
