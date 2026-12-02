// 回合请求链：压缩前导（五级管线异步挂接）→ 流式请求 → 工具批推进 → 终局与记忆沉淀链。
// 与 AgentLoop.cpp 的 run()/stop() 共同构成一次完整回合；工具执行本体见 AgentLoopTools.cpp。

#include "AgentLoop.h"

#include "AgentLoopInternal.h"
#include "SubAgent.h"
#include "AgentConstants.h"
#include "ModelPrefs.h" // s18.5 每模型思考偏好（thinkingParamsFor）
#include "AgentRecovery.h"
#include "MessageContent.h" // s18.6 图片输入批：拼接口 + 发送末段附件展开
#include "QOpenAi.h"
#include "LiteLog.h"
#include "LitePaths.h" // s18.6 附件目录锚点单源
#include <QDir>
#include <QFile>

#include <QTimer>
#include <QJsonArray>
#include <functional>

// 上下文超限错误判定单源（规格修3 §5.4）：小写包含式匹配主流 OpenAI 兼容端点的溢出
// 文案族（含 4xx 响应体透传后的 message 文本）；命中即触发反应式压缩（预算 1 次不变）。
// 归属本文件的原因：主循环反应式压缩是唯一消费方（s13 队友侧经 AgentLoopInternal.h
// 声明共享同一判定，预算在队友自身运行时独立持有）。
namespace AgentLoopDetail {

bool isContextOverflowError(const QString &msg)
{
    static const char *kPatterns[] = {
        "prompt_too_long", "too many tokens", "context_length_exceeded",
        "maximum context length", "context length", "input is too long",
        "range of input length",
    };
    const QString lowered = msg.toLower();
    for (const char *p : kPatterns) {
        if (lowered.contains(QLatin1String(p)))
            return true;
    }
    return false;
}

} // namespace AgentLoopDetail

void AgentLoop::startChatRequest(const QJsonArray &messages)
{
    // 发送前压缩挂接（lcc s08 prepare：位于 lcc 主循环 while 顶部，即每次发起请求之前）。
    // P3 异步化：前四段本地管线仍同步跑，仅触发全量压缩时挂侧链；续延以最终快照
    // 交付 doStartChatRequest（未改写则原样透传调用方快照）——本地早退路径下
    // next 在本函数栈内同步执行，与挂起路径统一为"回调续延"单一时序模型
    applyCompactPipelineAsync(messages,
                              [this](const QJsonArray &requestMessages) {
                                  doStartChatRequest(requestMessages);
                              });
}

// 真实发起段：原 startChatRequest 主体逐字平移（组请求体、createStream、三信号接线）。
// 顶部 !m_running 为防御卫兵：异步链的正常路径已由续延回调首行卫兵把关
// （原"嵌套事件循环豁免（裁决 f）——阻塞摘要返回后用户已停止则放弃发送"的
// 检查点随压缩挂起而失去语义，卫兵保留仅作纵深防御）
void AgentLoop::doStartChatRequest(const QJsonArray &requestMessages)
{
    if (!m_running)
        return;

    QJsonObject request;
    // lcc s15 af26862 RecoveryState.currentModel：529 连续命中触发 fallback 换模后，本回合后续
    // create 粘滞用新模型（m_recoveryCurrentModel），run() 入口复位、不跨回合。为空则不切换
    // （正常回合 payload 与旧版逐字节一致）
    request[QStringLiteral("model")] =
        m_recoveryCurrentModel.isEmpty() ? m_model : m_recoveryCurrentModel;
    // 修1（D1）：记忆注入块作为独立 user 消息追加在 payload 尾部——不落 m_messages/
    // history.json（历史与 UI 零污染、会话恢复无残留），跨回合的分歧点恒在序列末端，
    // messages[0..n-1] 前缀字节稳定 → OpenAI 兼容端点的前缀缓存全保
    QJsonArray payload = requestMessages;
    // s18.6 图片输入批：附件引用**只在真正组请求体的这一刻**展开成 data URL，且只改 payload 副本。
    // 两条都必须成立，缺一条就是静默事故：
    // ① m_messages / history.json 里恒是 `lh-attach://<名>` 引用——base64 一旦落回历史，
    //    每工具批都要全量重写那几 MB，且 token 计量与压缩闸门全被那份假账打穿；
    // ② 压缩管线（applyCompactPipelineAsync）跑在本函数之前、看到的也是引用形态，
    //    于是阈值按「引用字符 + 每张图定值成本」计价（CompactTokens），而非按 base64 字数。
    // 代价登记：附件随历史每请求重读重编码一次盘（长会话里同一张图会被读 N 遍）。
    // 缓存 base64 能省这笔，但那份缓存的生命周期要跟着历史改写（压缩/回滚）作废，
    // 复杂度换不回收益——真正的成本在上行字节，不在本地读盘。
    {
        const QString attachmentDir = LitePaths::attachmentsDirFor(sessionDataRoot());
        for (int i = 0; i < payload.size(); ++i)
        {
            QJsonObject message = payload.at(i).toObject();
            const QJsonValue content = message.value(QStringLiteral("content"));
            if (!MessageContent::hasImages(content))
                continue; // 绝大多数消息走这条：不拷贝、不读盘
            message[QStringLiteral("content")] = MessageContent::expandForWire(
                content, [&attachmentDir](const QString &name) -> QByteArray {
                    // name 已由 expandForWire 内的 nameFromUrl 过形态守卫（裸名、无分隔符、
                    // 无 .. 段），这里拼出的路径不可能越出附件目录
                    QFile file(QDir(attachmentDir).filePath(name));
                    if (!file.open(QIODevice::ReadOnly))
                        return QByteArray(); // 读不回来 → 展开处降级为可见标记
                    return file.read(AgentConst::kImageMaxBytes + 1);
                });
            payload[i] = message;
        }
    }
    if (!m_contextInjection.isEmpty()) {
        QJsonObject injection;
        injection[QStringLiteral("role")] = QStringLiteral("user");
        injection[QStringLiteral("content")] = m_contextInjection;
        payload.append(injection);
    }
    request[QStringLiteral("messages")] = payload;

    // s14: 每轮工具池重组装（lcc s14 7b4ac1c 主循环每轮 assemble）。基础工具名清单遍历
    // createToolsDefinition() 现取（进 origins 溯源表种子、供碰撞报错文案），**勿另立硬编码清单**
    // 以免与静态表漂移。空注册表下 assemble 恒成功、dynamicTools() 为空数组，本回合工具池与
    // 旧「createToolsDefinition() 直填」逐字节一致。
    QStringList baseNames;
    for (const QJsonValue &v : createToolsDefinition())
        baseNames.append(v.toObject().value(QStringLiteral("function")).toObject()
                            .value(QStringLiteral("name")).toString());

    QString mcpError;
    if (!m_mcp.assemble(baseNames, &mcpError))
    {
        // 发现期错误终止本轮（对齐 lcc：loop 每轮 assemble 处 raise ValueError 即终止本回合；
        // 区别于调用期错误「回流给模型、不终止」）。此刻流未起、无子代理在途，故不调
        // cancelSubAgent。错误文本作为一条 assistant 消息入历史（结构照抄本文件 Stop 钩子
        // 注入 user 消息的先例，仅角色改 assistant），收口序列严格照撞上限终局/流错误终局先例
        QJsonObject err;
        err[QStringLiteral("role")] = QStringLiteral("assistant");
        err[QStringLiteral("content")] = QStringLiteral("[Error] ") + mcpError;
        m_messages.append(err);

        settleLeadLease();
        m_cron.finalizeInFlightDelivery(false);
        setRunning(false);
        persistHistory();
        emit error(mcpError);
        return;
    }

    QJsonArray tools = createToolsDefinition();
    // Qt 6.9 QJsonArray 无数组级 append(const QJsonArray&) 重载（已核实头文件），逐条并入
    for (const QJsonValue &v : m_mcp.dynamicTools())
        tools.append(v);
    request[QStringLiteral("tools")] = tools;
    // s18.5 每模型思考偏好（模型管理弹窗）：开=enable_thinking+reasoning_effort，
    // 关=仅 enable_thinking:false。未设偏好的模型与改造前逐字节一致（默认 true/xhigh）。
    // 取生效模型（fallback 粘滞期内按换模后的名字查偏好）。
    const QJsonObject thinking = ModelPrefs::thinkingParamsFor(
        m_recoveryCurrentModel.isEmpty() ? m_model : m_recoveryCurrentModel);
    for (auto it = thinking.constBegin(); it != thinking.constEnd(); ++it)
        request[it.key()] = it.value();
    // 采样参数：对齐 opencode（低温决策更稳）；端点不认则回退服务端默认
    request[QStringLiteral("temperature")] = AgentConst::kTemperature;
    request[QStringLiteral("top_p")] = AgentConst::kTopP;
    // 输出上限（lcc s06 create 调用显式 max_tokens=8000，主/子两条链一致，取自单源常量）。
    // lcc s15 af26862 max_tokens 两拍：第一拍升档后本回合后续 create 用 16000（kEscalatedMaxTokens），
    // 粘滞读 m_maxTokensEscalated，run() 入口复位（per-回合，对照 RecoveryState.maxTokensEscalated）
    request[QStringLiteral("max_tokens")] =
        m_maxTokensEscalated ? AgentConst::kEscalatedMaxTokens : AgentConst::kMaxTokens;
    // 修3：流式回读 usage（OpenAI 兼容扩展，末帧携带 prompt_tokens 等）——仅主循环注入；
    // 侧链压缩与 SubAgent 请求不带此键，token 锚只认真值来源（端点不认则静默忽略，走本地兜底）
    request[QStringLiteral("stream_options")] =
        QJsonObject{{QStringLiteral("include_usage"), true}};
    // stream 由 QOpenAi 内部按流式发送，无需在此显式指定

    // 修4 发送点快照：usage 回读到达时以「当时发出的历史条数 + 注入块估算」落锚，
    // 与 prompt_tokens 口径严格对齐（requestMessages 即由 m_messages 快照而来，同口径）
    m_lastSendHistoryCount = m_messages.size();
    m_lastSendInjectionTokens = AgentConst::estimateTokens(m_contextInjection);

    QOpenAi::ChatStream *s = QOpenAi::chat().createStream(request, this);
    m_currentStream = s;
    // 输出速度起表（t0）：每次请求重开，per-请求态；流内重试不重开（退避计入 TTFT）
    startRateWindow();

    // 增量转发（this 上下文：AgentLoop 销毁自动断连，s 为 this 子对象自动释放）
    // 转发前打生成起点（t1）——只认本轮首个增量，后续帧不再改写；纯 tool_calls 回合
    // 没有 delta 信号，t1 无从观测，收窗时窗口判为无效（不拿 TTFT 冒充生成窗口）
    connect(s, &QOpenAi::ChatStream::thinkingDelta, this, [this](const QString &delta) {
        markFirstOutputDelta();
        emit thinkingDelta(delta);
    });
    connect(s, &QOpenAi::ChatStream::textDelta, this, [this](const QString &delta) {
        markFirstOutputDelta();
        emit textDelta(delta);
    });
    // P1-9 观测面：退避重试直转（不做任何再加工——attempt/total/delayMs 单源在传输层，
    // 上层重算即第二个口径）。只转发主循环流；SubAgent/队友回合各自建流，不在此列。
    connect(s, &QOpenAi::ChatStream::retryScheduled, this,
            [this](int attempt, int totalAttempts, int delayMs) {
        emit streamRetryScheduled(attempt, totalAttempts, delayMs);
    });
    // 修3/修4：usage 末帧回读 → token 锚（契约 C-2：成功路径、messageFinished 之前发）
    // 同一帧也是生成窗口的终点（t2）：先落锚再收窗，两者共用同一份 usage 判据
    connect(s, &QOpenAi::ChatStream::usageReceived, this,
            [this](const QJsonObject &usage) {
        // C1 纵深防御（对齐 messageFinished 卫兵）：回合已终局后迟到的残留 usage 帧必须弃收。
        // 本 lambda 无卫兵时，残留帧会把上一请求的 tokens 配到下一请求的 t0（startRateWindow
        // 每请求重开表），算出一个假窗口并计入聚合；落锚同理须弃收。
        if (!m_running)
            return;
        adoptUsageAnchor(usage);
        closeRateWindow(usage);
        // lcc s17 goal：observe_usage 记账位——主 usage 帧恒喂入（无 goal / defer 期也累计，
        // parseInput Set 路径的 tokensAtStart=totalTokens 基线即来自本累计；评估器往返走
        // AsyncRequest 无 usage 通道、不进本账 = 登记偏差）
        m_goal.observeUsage(usage);
    });

    connect(s, &QOpenAi::ChatStream::messageFinished, this,
            [this, s](const QJsonObject &fullMsg, const QString &finishReason) {
        // 卫兵（第六轮审计 C1 纵深防御）：坏 JSON 帧 error 后流已成终局，但 error 回调
        // 链可能已在栈内完成回合终局（setRunning(false)），此刻残留帧再触发本信号则
        // 必须弃收——否则向已终局的历史追加孤儿 tool_calls 消息，下一回合上游 400。
        // s 的清理由 error 回调/stop() 负责，本分支不重复处置
        if (!m_running)
            return;
        m_currentStream = nullptr;
        s->deleteLater();
        // C1 粘滞读取（lcc s15 af26862）：传输层已因 529 连续命中切换 fallback 模型时，
        // 宿主侧锁存粘滞值——本回合后续 create 立即生效（RecoveryState.currentModel 语义），
        // run() 入口复位不跨回合。fallback 未配置则不粘滞（lcc FALLBACK_MODEL_ID 唯一开关对照）
        if (s->switchedToFallback() && !QOpenAi::fallbackModelId().isEmpty()
            && m_recoveryCurrentModel != QOpenAi::fallbackModelId())
        {
            m_recoveryCurrentModel = QOpenAi::fallbackModelId();
            LOG_WARN << QStringLiteral("[recovery] ") << QStringLiteral("回合粘滞 fallback 模型: ")
                     << m_recoveryCurrentModel;
            // P1-9 观测面：换模与粘滞锁存同点发射（同一条件、同一处，不另起判据）——
            // 否则用户看到的答案来自另一个模型，界面却仍显示原模型名
            emit streamFallbackModel(m_recoveryCurrentModel);
        }
        // lcc s15 af26862：删除成功路径的预算复位——反应式压缩旗标为 per-用户回合一次性
        // （对照 hasAttemptedReactiveCompact：同一回合试过一次即不复活预算），单源复位在 run()
        // 入口（AgentLoop.cpp）；error 分支的 m_reactiveRetries < 1 预算门语义不变

        // lcc s15 af26862 max_tokens 两拍恢复（finish_reason == "length" 即输出被截断）。
        // 非 length 正常回合不做任何复位动作——复位只在 run() 入口（lcc RecoveryState per-用户回合）
        if (finishReason.compare(QStringLiteral("length"), Qt::CaseInsensitive) == 0)
        {
            if (!m_maxTokensEscalated)
            {
                // 第一拍：升档重打。半截响应不入账（对照 lcc recovery 第一拍丢弃截断响应再重发）——
                // m_messages 尾部即本轮既有历史，复用既有续打通道（仿反应式压缩续延形态）
                m_maxTokensEscalated = true;
                LOG_WARN << QStringLiteral("[recovery] ") << QStringLiteral("max_tokens 升档 8000→16000 重打");
                const QJsonArray escalatedMessages = AgentLoopDetail::snapshotMessages(m_messages);
                startChatRequest(escalatedMessages);
                return; // 防 fallthrough 入账
            }
            // 第二拍（已升档仍 length）：半截 assistant 由既有逻辑入账——tool_calls 非空时照常
            // fallthrough 走 continueWithToolResults 工具环（截断坏 JSON 参数由既有工具链解析失败
            // 回文本，对照 lcc 同路径不为截断拆特例；悬空 tool_use 配对风险 lcc 同未处理，登记）。
            // 无待执行工具且续打预算未用尽 → 半截入账后注入续打提示重发
            const QJsonArray partialCalls = fullMsg.value(QStringLiteral("tool_calls")).toArray();
            if (partialCalls.isEmpty() && m_recoveryCount < AgentConst::kMaxRecoveryRetries)
            {
                ++m_recoveryCount;
                m_messages.append(fullMsg); // 半截响应先入账，再跟续打 user 消息（OpenAI 角色顺序）
                QJsonObject contUser;
                contUser[QStringLiteral("role")] = QStringLiteral("user");
                contUser[QStringLiteral("content")] = RecoveryRules::continuationPrompt();
                m_messages.append(contUser);
                LOG_WARN << QStringLiteral("[recovery] ") << QStringLiteral("续打 ")
                         << m_recoveryCount << QStringLiteral(" / ") << AgentConst::kMaxRecoveryRetries;
                const QJsonArray resumeMessages = AgentLoopDetail::snapshotMessages(m_messages);
                startChatRequest(resumeMessages);
                return;
            }
            // 续打预算耗尽 → 落既有成功终局收尾（下方）：半截文本按最终回复定稿、回合正常结束。
            // 偏差登记：lcc 耗尽同样收尾不发 error，但 lite 成功终局会 emit finished（UI 正常气泡）
        }

        // 无工具调用 -> 最终回复，循环结束
        const QJsonArray toolCalls = fullMsg.value(QStringLiteral("tool_calls")).toArray();
        if (toolCalls.isEmpty())
        {
            m_messages.append(fullMsg);

            // s17 Goal 终局门（goal 先于 summary 钩子序，承 lcc loop 收尾 goal→summary 判定）：
            // 无 goal 短路返 false = 逐字节等价红线；Allow/Defer 引擎侧自日志后落原路径；
            // NeedEval 挂起本次终局（评估器往返回填经 continueTurnAfterStopHook /
            // finishTurnWithoutTools 再入）。max_turns 与流错误两条终局不经本门 =
            // lcc skip_goal 语义对齐（评估器永不见撞上限/错误终局，不动账）
            if (gateGoalTerminal(fullMsg))
                return;

            // Stop 钩子（lcc s04 引入，s06 起为"续跑"语义）：返回非空则作为一条 user
            // 消息注入历史并发起新一轮请求（消耗 m_toolIterations，m_maxToolIterations
            // 回合快照兜底，不加额外计数上限）。内置 summary 钩子恒返回空串，故默认行为与 s04 一致
            // 直接收尾。lcc 原文误拼 "conent"，此处按正确键名 "content" 写入
            const QString force = triggerStopHooks();
            if (!force.isEmpty())
            {
                continueTurnAfterStopHook(force);
                return;
            }

            // 终局收口（s17 逐字搬移至 finishTurnWithoutTools，行为不变：goal 评估器回填
            // achieved/failed/limit/error 后经同一函数再入本终局）
            finishTurnWithoutTools(fullMsg);
            return;
        }

        // 有工具调用 -> 防死循环计数（上限取回合快照，见 run() 入口注释）
        if (++m_toolIterations > m_maxToolIterations)
        {
            // s13：lcc finally 覆盖异常分支——撞上限终局同样退租
            settleLeadLease();
            // lcc 31a99d1：轮次上限失败终局——在途 cron 批回队
            m_cron.finalizeInFlightDelivery(false);
            setRunning(false);
            persistHistory(); // 轮次上限失败终局也落盘
            emit error(tr("工具调用轮次超过上限（%1 轮），终止循环。").arg(m_maxToolIterations));
            return;
        }

        continueWithToolResults(fullMsg);
    });

    connect(s, &QOpenAi::ChatStream::error, this, [this, s](const QString &msg) {
        m_currentStream = nullptr;
        s->deleteLater();
        // C1 粘滞读取（lcc s15 af26862，与 messageFinished lambda 同口径）：529 换模后即便本帧
        // 走向错误终局也先锁存——同栈若在回合窗口内重发（如反应式压缩续延 create）立即生效
        if (s->switchedToFallback() && !QOpenAi::fallbackModelId().isEmpty()
            && m_recoveryCurrentModel != QOpenAi::fallbackModelId())
        {
            m_recoveryCurrentModel = QOpenAi::fallbackModelId();
            LOG_WARN << QStringLiteral("[recovery] ") << QStringLiteral("回合粘滞 fallback 模型: ")
                     << m_recoveryCurrentModel;
            emit streamFallbackModel(m_recoveryCurrentModel); // P1-9 观测面，与上处同条件
        }
        // lcc s06 R1 收口三路之一：错误链同样级联取消子代理并合成 "(cancelled)" 回填
        // （串行队列下宿主流错误与子代理运行实际互斥，此处为防御性接线）
        cancelSubAgent();
        // 反应式压缩（lcc s08）：上下文超限且重试预算未用尽 → 压缩历史后重发请求，
        // 否则落入原错误路径终止。修3 后 4xx 响应体已并入 error 文本，关键词表扩至
        // isContextOverflowError 单源；MAX_REACTIVE_RETRIES=1 为每轮用户提问的局部预算（run 归零）
        if (AgentLoopDetail::isContextOverflowError(msg) && m_reactiveRetries < 1)
        {
            // 重试预算在发起前消费（原同步段 ++ 位置不动，防重试风暴）；空对话短路时
            // 预算同样被消费——与原同步链行为一致（reactiveCompact 空对话原样返回后重发）
            ++m_reactiveRetries;
            // P3 异步化：摘要侧链挂起，本函数立即返回（cancelSubAgent 保持在发起压缩
            // 之前——原相对顺序不动）；续延交付后回写并重发。挂起窗口 m_running 恒 true
            // （cron 拒投门槛持续成立，与召回在途契约一致，§6-9）；此间 stop → done
            // 被 m_sideRequest cancel 永久静默 → 不重发、历史不被压缩替换（收尾由
            // stop 自身完成），回调首行卫兵仅作防御复验
            auto *req = m_compact.reactiveCompactAsync(
                m_messages.mid(1), m_activeRequest, tr("反应式压缩（上下文超限）"), this,
                [this](const QVector<QJsonObject> &replaced) {
                    if (!m_running)
                        return;
                    applyCompressedConversation(replaced);
                    const QJsonArray retryMessages = AgentLoopDetail::snapshotMessages(m_messages);
                    startChatRequest(retryMessages);
                });
            if (req)
                m_sideRequest = req;
            return;
        }
        // C3（lcc s15 af26862 [Error] 降级入账）：失败终局落一条 assistant 错误摘要进历史——
        // 模型下回合可见本轮失败（对照 lcc recovery 降级返回形态；append 形态逐字仿本文件
        // MCP assemble 发现期失败先例）。反应式压缩重发分支非终局、上方已 return，不落 [Error]。
        // 偏差登记：lcc 仅静默降级 return 不发 error；lite 保留 emit error（用户裁决：UI 红气泡可见）
        QJsonObject err;
        err[QStringLiteral("role")] = QStringLiteral("assistant");
        err[QStringLiteral("content")] = QStringLiteral("[Error] ") + msg;
        m_messages.append(err);

        // s13：流错误失败终局同样退租（反应式压缩重发分支非终局，上方已 return 不处理）
        settleLeadLease();
        // lcc 31a99d1：流错误失败终局——在途 cron 批回队（反应式压缩重发分支非终局，不处理）
        m_cron.finalizeInFlightDelivery(false);
        setRunning(false);
        persistHistory(); // 流错误终局落盘
        emit error(msg);
    });
}

// s17 逐字搬移（行为不变）：原为 messageFinished 无工具分支的 Stop-force 续跑体内联段，
// 提取为成员函数供 goal 评估器 Block 决策的续跑通道复用（AgentLoopGoal.cpp）。
// 语义与 lcc loop 收尾 force 注入一致：注入 user 消息 → 撞上限即失败终局 → 否则同历史重发
void AgentLoop::continueTurnAfterStopHook(const QString &forceText)
{
    QJsonObject injected;
    injected[QStringLiteral("role")] = QStringLiteral("user");
    injected[QStringLiteral("content")] = forceText;
    m_messages.append(injected);

    if (++m_toolIterations > m_maxToolIterations)
    {
        // s13：lcc finally 覆盖异常分支——撞上限终局同样退租（只释放，
        // 不注入事件：注入窗口已过，欠账留待下一自然回合收割）
        settleLeadLease();
        // lcc 31a99d1：轮次上限失败终局——在途 cron 批回队
        m_cron.finalizeInFlightDelivery(false);
        setRunning(false);
        persistHistory(); // 轮次上限失败终局也落盘（已累积历史不丢）
        emit error(tr("工具调用轮次超过上限（%1 轮），终止循环。").arg(m_maxToolIterations));
        return;
    }
    const QJsonArray messagesJson = AgentLoopDetail::snapshotMessages(m_messages);
    startChatRequest(messagesJson);
}

// s17 逐字搬移（行为不变）：原为 messageFinished 无工具分支的成功终局段，提取为成员函数，
// 使 goal 评估器回填 achieved/failed/limit/error 后能复用同一终局序列（注释随体搬移，
// 「上方 force 分支」现指本文件 messageFinished 内调用点）
void AgentLoop::finishTurnWithoutTools(const QJsonObject &fullMsg)
{
    // 回合成功终局（异步化 P2 重排，设计文档 §2.2/§6-10）：旧序为
    // memoryPhaseStarted → [extract 阻塞≤120s → consolidate 阻塞≤120s] →（stop
    // 竞态则 return 吞掉 finished）→ finalize → m_running=false → persistHistory →
    // finished；新序把记忆沉淀从终局关键路径摘除——finalize → setRunning(false) →
    // persistHistory → finished → memoryPhaseStarted → 异步链尾巴。
    // persistHistory 先于记忆链是 §6-10 有意决策：history.json 与 .memory/ 为独立
    // 文件域，中途崩溃最坏丢本轮记忆沉淀、不丢历史（旧序同样存在该窗口的更差形态：
    // 阻塞期间崩溃则历史与 finished 一起丢）。finished 不再被 2×120s 阻塞窗口延迟，
    // 旧代码"阻塞后复验 m_running 不通过则 return"的吞 finished 竞态随之消亡。
    // Stop 钩子在上方 force 分支触发并已 return，位置与语义与旧版逐字不变。
    // s13 Agent Teams（P3 挂载三）：lcc agent_loop finally 的
    // release_completed_assignment("agent") 与 inject_team_events、
    // check_team_offline_edge 三合一，置于终局序列最前——注入的 [Team events]
    // user 消息随下方 persistHistory 一并落盘（lcc loop.py :168-172 finally +
    // :419 每轮圈尾核对）
    leadTurnEndSettlement();
    // lcc 31a99d1：回合成功终局——确认在途 cron 批（at-least-once 收口）
    m_cron.finalizeInFlightDelivery(true);
    setRunning(false);
    persistHistory(); // 回合终局落盘（emit 前，确保 UI 侧后续动作可见）
    emit finished(fullMsg.value(QStringLiteral("content")).toString());

    // 记忆沉淀（lcc s09 loop.py :113-117：仅自然结束分支触发——force 续跑分支与撞
    // m_maxToolIterations 上限分支均不提取，lcc 语义不修正；轮次上限/流错误/stop
    // 三类终局同样不触发，与旧版一致）。mid(1) 排除 system 与 lcc 会话主体对齐。
    // memoryPhaseStarted 与 finished 同栈紧随：UI 据 §3.5a 保留气泡占位、把正文
    // 就地定稿并挂记忆进度 live 卡；随后异步链启动（fire-and-forget，结果卡经
    // 既有 toolOutputReady("memory") 通道落位，链尾不阻塞本回调返回）
    emit memoryPhaseStarted();
    startMemoryChain();
}

// 五级压缩异步挂接点（P3，设计文档 §2.3；lcc s08 prepare：对不含 system 的会话主体做五级
// 压缩——lcc 的 system 随每次请求单独下发、不在 messages 估算窗口内，此处以 mid(1) 对齐）：
// 判定逻辑沿用迁移前同步实现——本地四段在
// CompactManager::prepareAsync 内同步跑，仅全量压缩（含摘要 LLM 调用）挂起。
// 压缩中 stop → stop 的 m_sideRequest cancel 使 done 永久静默 → next 不执行、
// 历史不被替换、不落盘（P3 验证点，对应原同步链的 stop 卫兵"阻塞摘要返回后不回了就不改写"）。
// 落槽纪律：条件写入 `if (req)`——本地早退路径 done 在 prepareAsync 返回前已同步交付、
// 回调链可能在栈内继续发起新侧链写槽，外层无条件清空会覆盖新句柄；挂起路径的 done
// 必在后续事件循环交付（AsyncRequest 永不回调同步触发），与栈尾落槽无竞态。
// §6-9 并发论证：本挂接点仅由 startChatRequest 驱动（单一前链），批尾与召回续延
// 各自串成一条链，同一时刻至多一条侧链在途——与召回共用 m_sideRequest 槽安全
void AgentLoop::applyCompactPipelineAsync(const QJsonArray &callerMessages,
                                          std::function<void(const QJsonArray &requestMessages)> next)
{
    if (m_messages.isEmpty())
    {
        if (next)
            next(callerMessages);
        return;
    }
    // 修4（契约 C-1/C-6）：token 口径拆分——conversationTokens 只含会话主体（mid(1)），
    // 判定总额 = 锚定/本地全量估算（estimatedContextTokens 含 system[0]+tools+注入，
    // 修 B4 漏计）；overhead = system+tools+注入，差值交 prepareAsync 与 token 预算比较
    const qsizetype overheadTokens = contextOverheadTokens();
    const qsizetype totalTokens = estimatedContextTokens();
    const qsizetype conversationTokens = totalTokens > overheadTokens ? totalTokens - overheadTokens : 0;
    auto *req = m_compact.prepareAsync(
        m_messages.mid(1), conversationTokens, overheadTokens, m_activeRequest,
        tr("自动压缩（上下文超限）"), this,
        [this, callerMessages, next](bool changed, const QVector<QJsonObject> &conversation) {
            // 续延卫兵（同 P1 召回范式）：stop 后不回写历史、不发请求
            if (!m_running)
                return;
            QJsonArray requestMessages = callerMessages;
            if (changed)
            {
                applyCompressedConversation(conversation);
                requestMessages = AgentLoopDetail::snapshotMessages(m_messages);
            }
            if (next)
                next(requestMessages);
        });
    if (req)
        m_sideRequest = req;
}

// 压缩结果回写（裁决 g）：保留 m_messages[0] system，会话主体整体替换
// （lcc compact_history/reactive 的替换含 system —— lite 保留 system 前缀，因我们的
// system 始终驻留历史首位且随每次请求快照下发）
void AgentLoop::applyCompressedConversation(const QVector<QJsonObject> &conversation)
{
    if (m_messages.isEmpty())
        return;
    const QJsonObject systemMessage = m_messages.first();
    m_messages.clear();
    m_messages.append(systemMessage);
    m_messages.append(conversation);
    // 修4：压缩整体改写历史 → prompt_tokens 锚作废（回退本地全量估算，直至下次 usage 重锚）
    m_tokenAnchor = -1;
    m_historyRewrittenSinceAnchor = true;
}

void AgentLoop::compactNow(const QString &focus)
{
    // 空会话短路（本路径独有的卫兵）：`compactHistoryAsync` 没有 `reactiveCompactAsync`
    // 那样的空 conversation 短路，空历史会白白发一次摘要请求、再把会话替换成一条无信息量
    // 的摘要——越压越亏。m_messages[0] 恒为 system，故 size()<=1 即"除 system 外没东西"。
    if (m_messages.size() <= 1) {
        emit commandNotice(tr("当前会话还没有可压缩的历史。"));
        return;
    }

    // 顺序红线：**必须**先发回显再 setRunning(true)。showLocalNotice 摘「处理中…」占位泡的
    // 判据是 `!isRunning() && m_currentBubble`（s17 Gate2 MAJOR-A），反过来写占位泡不会被摘，
    // 而它又没人 finishStreaming（finished 处理器只做 `if (!m_currentBubble) addMessage`，
    // 收口散在 :343/:525/:809/:827 四处，无一覆盖本路径）→ 界面永久悬在转圈。
    // 先发回显把 m_currentBubble 置空，后续压缩卡片即走 ChatSessionPage.cpp:407-412 的
    // 独立气泡兜底正常落地（卡片正文在 ``` 代码块内，markdown 不会折叠它的换行）。
    emit commandNotice(tr("正在压缩上下文…"));
    setRunning(true); // 红线：同步置位先于异步发起（同 run() 头部纪律）

    // 摘要里的 "Current user request" 是压缩完接着干活的锚点，取值三级回落：
    //   ① `/compact <焦点>` 的参数（用户显式指定，优先级最高）；
    //   ② m_activeRequest——但它赋值在 run() 里、位置**晚于**本命令的早退分支，故只有
    //      「刚跑完一轮就敲」才有值；重启/切进旧会话后敲，它是空串（真机实测踩过：
    //      摘要该字段整个空着，压缩等于把「我在忙什么」这个信息丢了）；
    //   ③ 历史里最后一条 user 消息（从尾往前找，跳过 [0] system）。
    // ③ 取 displayTextOf 而非 textOf：后者带 `[image]` 结构标记，那是喂 goal 评估器与
    // 记忆抽取器的，不该出现在给用户看的摘要里（两式分工见 MessageContent.h:186）。
    QString request = focus;
    if (request.isEmpty())
        request = m_activeRequest;
    if (request.isEmpty()) {
        for (qsizetype i = m_messages.size() - 1; i >= 1; --i) {
            if (m_messages.at(i).value(QStringLiteral("role")).toString()
                != QStringLiteral("user"))
                continue;
            request = MessageContent::displayTextOf(
                m_messages.at(i).value(QStringLiteral("content")));
            break;
        }
    }

    auto *req = m_compact.compactHistoryAsync(
        m_messages.mid(1), request,
        tr("主动压缩（/compact）"), this,
        [this](const QVector<QJsonObject> &replaced) {
            // 防御复验：stop() 已 cancel m_sideRequest 使 done 永久静默，正常到不了这里；
            // 真到了说明回合已被别的路径收口，不再回写历史（与批尾路径同款卫兵）
            if (!m_running)
                return;
            applyCompressedConversation(replaced);
            persistHistory();
            setRunning(false);
        });
    // 挂 m_sideRequest 槽：用户按停止 → stop() cancel 本请求 → done 静默 → 历史不被替换
    if (req)
        m_sideRequest = req;
}

void AgentLoop::setRunning(bool running)
{
    // m_running 单点收口（异步化 P2，设计文档 §3.4）：翻转与 runningChanged 发射同点，
    // 防六处终局漏发。同值不发射（run() 卫兵拒绝/重复 stop 等路径不打扰订阅者）。
    // 红线纪律在调用点：run() 的 setRunning(true) 必须同步先于一切异步发起
    //（tryDeliverCron 同栈回读 m_running 的 lcc s12 R3 契约）；信号经直连在调用栈内
    // 送达 UI，订阅者不得借 runningChanged(false) 栈内启动新回合（此刻 cron finalize/
    // persistHistory 可能尚未完成）。本函数不驱动 cron：tryDeliverCron 回读的是成员值，
    // 与信号发射时序无关
    if (m_running == running)
        return;
    m_running = running;
    emit runningChanged(running);
}

void AgentLoop::startMemoryChain()
{
    // 记忆沉淀链（异步化 P2，设计文档 §2.2）：extract →（stored>=1 时）consolidate →
    // finishMemoryChain，同会话严格串行——消除 extract 追加写与 consolidate 全库重写
    // 跨 LLM 等待的交错窗口（旧同步链天然串行，异步化后必须以链保序）；跨会话各有
    // 独立 AgentLoop 与 .memory/ 根，天然隔离。
    // 与新一轮召回（m_sideRequest）并发可接受（§2.2 末段论证）：召回对 .memory/ 只读，
    // extract 只追加新文件、consolidate 的重写段无 await 点，最坏窗口是召回读到整理前
    // 版本（陈旧容忍，无数据破坏），与旧阻塞时代"上一轮 consolidate 前开始的本轮召回"
    // 同面。
    if (m_memoryChainActive)
    {
        m_memoryChainPending = true; // 单槽补跑（丢弃/续跑条件见成员注释）
        return;
    }
    m_memoryChainActive = true;

    // ctx=this 生命周期锚（§6-3）：宿主析构则链随父子关系作废、done 永久静默，与
    // stop() 不 cancel 本链的 fire-and-forget 语义并存（§6-7，理由见 stop() 注释）。
    // m_memoryRequest 仅作句柄记账与析构期作废锚点
    m_memoryRequest = m_memory.extractMemoriesAsync(
        m_messages.mid(1), this, [this](int stored) {
            // 有新增才合并（lcc s09 语义；consolidate 自带阈值护栏，stored==0 时显式
            // 短路省一次全目录扫描）。复验纪律不适用本链：链属后台尾巴，跨新回合照常
            // 跑完——新回合的沉淀请求已按 active 折叠进 pending，串行保证不破
            if (stored >= 1)
            {
                m_memoryRequest = m_memory.consolidateMemoriesAsync(
                    this, [this](int /*consolidated*/) { finishMemoryChain(); });
                return;
            }
            finishMemoryChain();
        });
}

void AgentLoop::finishMemoryChain()
{
    m_memoryChainActive = false;
    m_memoryRequest = nullptr; // 在途对象由 AsyncRequest 终态自 deleteLater，此处仅收句柄
    emit memoryChainFinished();

    if (!m_memoryChainPending)
        return;
    m_memoryChainPending = false;
    if (m_running)
        return; // 新回合在飞：丢弃补跑（尽力而为）——该回合终局自然再启整链，对话主体
                // 已覆盖旧 pending 的沉淀来源；m_running 恒 false 的 stop()/错误终局
                // 不重启链，属 lcc"仅自然结束分支沉淀"语义的既定豁免
    // 排程续跑而非直调：防 memoryChainFinished 订阅者栈内重入，也防同步短路链
    //（done 同步交付）在本回调栈内递归
    QTimer::singleShot(0, this, [this]() { startMemoryChain(); });
}

void AgentLoop::continueWithToolResults(const QJsonObject &assistantMessage)
{
    // 追加带 tool_calls 的完整 assistant 消息
    m_messages.append(assistantMessage);
    m_pendingToolCalls = assistantMessage.value(QStringLiteral("tool_calls")).toArray();
    m_toolResultsReady = QJsonArray();
    // lcc s05：used_todo 为每批 tool_calls 的轮内标志，新批次开始归零
    m_usedTodoThisRound = false;

    runNextTool();
}

void AgentLoop::runNextTool()
{
    if (!m_running)
        return;

    if (m_pendingToolCalls.isEmpty())
    {
        // 全部工具执行完成：回填结果到历史并再次请求
        for (const auto &value : m_toolResultsReady)
            m_messages.append(value.toObject());
        m_toolResultsReady = QJsonArray();

        // 后台任务收割注入（lcc s11 inject_background_results 挂载点二，对应 lcc while 顶部、
        // compact 之前）：此刻末条为 tool 角色 → 新增独立 user 消息携带通知；无通知不动作。
        // 置于 todo 提醒之前不影响其向后查找末条 tool 消息（新增 user 消息会被跳过）
        injectBackgroundResults();

        // s13 Agent Teams（P3 挂载点二）：批尾收割投递 lead 邮箱团队事件（lcc 圈首
        // inject_team_events 的 GUI 转译：批尾=重发请求前最后一刻，队友 result/停机
        // 应答在此对 Lead 显影）
        injectTeamEvents();

        // 待办提醒（lcc s05 引入，s06 改并入形态）：本批 tool_calls 未"执行"todo_write 则
        // 计数 +1，执行过则归零。与 lcc 一致：权限门拦截/用户拒绝的 todo_write 不算执行
        // （handler 未跑）；走到 handler 的即使返回校验错误也算执行过。
        // lcc s06 把提醒文本并入最后一条 tool_result 的 content 尾部（OpenAI 协议 tool 消息
        // content 为扁平字符串，直接字符串拼接，不再发独立 user 消息。
        // s17 偏差登记：提醒内文原为 lcc loop.py:362 逐字 "Update your todos."——用户反馈模型
        // 收到后常常不动（弱措辞无指令性），改为带动作指令的同 envelope 长句；判据/挂载点/
        // 阈值 3 批均不动（tst 无锁此串，grep 零命中）
        if (m_usedTodoThisRound)
            m_roundsSinceTodo = 0;
        else
            ++m_roundsSinceTodo;
        if (m_roundsSinceTodo >= 3)
        {
            const QString reminder =
                QStringLiteral("\n\n<reminder>Update your todos now: resend the full list "
                               "with current statuses — items finished since your last call "
                               "set to completed, the one you are starting set to "
                               "in_progress.</reminder>");
            for (int i = m_messages.size() - 1; i >= 0; --i)
            {
                if (m_messages.at(i).value(QStringLiteral("role")).toString()
                    == QStringLiteral("tool"))
                {
                    QJsonObject &tail = m_messages[i];
                    tail[QStringLiteral("content")] = MessageContent::appendText(
                        tail.value(QStringLiteral("content")), reminder);
                    break;
                }
            }
            m_roundsSinceTodo = 0;
        }

        // 批尾 compact 替换（lcc s08 loop.py：结果批 append 进历史后，若 compact_requested 则
        // compact_history 替换整个历史——顺序红线 reminder→results 追加→压缩替换，不可交换；
        // 被替换的历史不再含 compact 的 tool_calls，OpenAI 配对因此保持完整）。
        // P3 异步化：摘要段挂起为侧链，压缩之后的落盘检查点/快照/重发全部搬进续延，
        // 相对顺序逐字不变；results 回填与 reminder 均已在同步段完成（红线起点不动）。
        // 挂起窗口 m_running 恒 true：run() 重入被 :555 卫兵拒绝、工具链由 runNextTool
        // 单一驱动 → 同一时刻至多一条前链在途，与召回/反应式压缩共用 m_sideRequest 槽
        // 安全（§6-9 并发论证）。此间 stop → done 被 cancel 永久静默 → persistHistory
        // 不执行、历史不被替换，停在上一检查点（原同步链卫兵"阻塞摘要返回后不回了
        // 就不改写"同款语义），回调首行卫兵仅作防御复验
        if (m_compactRequested)
        {
            m_compactRequested = false;
            auto *req = m_compact.compactHistoryAsync(
                m_messages.mid(1), m_activeRequest, tr("主动压缩（compact 工具）"), this,
                [this](const QVector<QJsonObject> &replaced) {
                    if (!m_running)
                        return;
                    applyCompressedConversation(replaced);
                    // 批尾落盘检查点（随续延平移）：注入与压缩后的最终状态被捕获
                    persistHistory();
                    const QJsonArray messagesJson = AgentLoopDetail::snapshotMessages(m_messages);
                    startChatRequest(messagesJson);
                });
            if (req)
                m_sideRequest = req;
            return;
        }

        // 批尾落盘检查点：结果注入 / 后台收割等本批变更均已生效，此刻历史是一个
        // 完整合法的配对状态，长工具轮中途崩溃也能恢复到此处（放在 startChatRequest 前而非
        // m_toolResultsReady 清空处；触发压缩时本检查点随续延在压缩替换后执行，见上）
        persistHistory();

        const QJsonArray messagesJson = AgentLoopDetail::snapshotMessages(m_messages);
        startChatRequest(messagesJson);
        return;
    }

    const QJsonObject toolCall = m_pendingToolCalls.takeAt(0).toObject();
    // 效率 P4：传缓存表（ensureToolHandlers 首用构建/setWorkDir 失效），替代旧每工具调用整表重建
    executeTool(toolCall, ensureToolHandlers(), /*permissionGranted=*/false);
}

// ---- 输出速度定窗（判据单源在 StreamRate.h；本 TU 只观测三个时刻）----
// 三个方法都在请求回合内，故落本文件（§10 决策树）。折算与有效性判据一个都不在这里——
// 这里只回答「t0/t1/t2 分别是什么时候」，算术归纯头、测试归 tst_streamrate。

// t0：每次请求重开表（per-请求态）。QElapsedTimer::start() 兼具 restart 语义。
void AgentLoop::startRateWindow()
{
    m_rateFirstDeltaMs = -1;
    m_rateClock.start();
    // 归属降级：本请求若最终无法定窗，UI 显示的 last 属于上一个可定窗，措辞不能再说「本轮」。
    m_outputRate.beginTurn();
}

// t1：本轮首个增量。纯 tool_calls 回合的 delta 只有 tool_calls 字段、不触发 delta 信号，
// 本值保持 -1 → 窗口无从定义 → 收窗时判无效（宁可不算，也不把 TTFT 冒充生成速度）。
void AgentLoop::markFirstOutputDelta()
{
    if (m_rateFirstDeltaMs >= 0)
        return; // 只认首个增量，后续帧不改写
    m_rateFirstDeltaMs = m_rateClock.elapsed();
}

// t2：usage 末帧到达（契约 C-2，恒先于 messageFinished）。判据全在 makeWindow：
// 无效读数 / 无起点 / 零长度一律作废，Meter::add 直接丢弃，不进会话分母。
void AgentLoop::closeRateWindow(const QJsonObject &usage)
{
    const UsageTokens::Snapshot snapshot = UsageTokens::fromUsage(usage);
    m_outputRate.add(StreamRate::makeWindow(snapshot, m_rateFirstDeltaMs, m_rateClock.elapsed()));
}
