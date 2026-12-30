#pragma once

#include <QObject>
#include <QPointer>
#include <QVector>
#include <QList>
#include <QJsonObject>
#include <QJsonArray>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QElapsedTimer>

#include <functional>

#include "AgentConstants.h" // m_maxToolIterations 成员初值取轮次上限默认常量（第十二轮）
#include "CustomCommands.h" // 用户自定义斜杠命令（<configRoot>/.lite-harness/commands/*.md）纯判据头
#include "ImageAttach.h"    // s18.6 图片输入批：run() 的待发图片形参类型
#include "BackgroundTasksManager.h"
#include "CompactManager.h"
#include "CronSchedulerManager.h"
#include "MemoryManager.h"
#include "QOpenAi.h" // m_currentStream 类型化弱引用需 ChatStream 完整类型（审计 C8）
#include "TaskStore.h"
// s13 Agent Teams（P3 宿主装配）：引擎三件套按值成员需要完整类型
#include "MessageBus.h"
#include "WorktreeManager.h"
#include "AgentTeamsManager.h"
#include "TeammateRuntime.h" // m_teammateRuntimes 值类型 + 宿主回合驱动
#include "UsageTokens.h"     // 会话用量累计器值成员需完整类型（纯头，QtCore-only）
#include "ActivityLedger.h"  // 会话每日 token 消耗账本（新会话页热力图数据侧，纯头 QtCore-only；
                             // activitySessionChanged 信号触发 LiteHarness 侧重读本会话 daily.json）
#include "StreamRate.h"      // 输出速度账值成员需完整类型（纯头，QtCore-only；窗口判据单源）
// s14 MCP（机制层 + 空注册表，Lead 独占）：按值成员需完整类型
#include "McpManager.h"
// s16 Workflow（Lane C 宿主接线）：引擎按值成员需完整类型；
// WorkflowRuntime 非 QObject（头注释明示），槽用 std::shared_ptr 而非 QPointer
#include "WorkflowManager.h"
#include "WorkflowRuntime.h"
// web_fetch (Lead-only network tool): the host slot is a QPointer over the request
// object, whose header pulls Qt6::Network only through its own TU, never through this one.
#include "WebFetcher.h"
// web_search (Lead-only provider-backed search, same wiring family): QPointer over the
// request object; judgment single source WebSearchRules.h travels with this include.
#include "WebSearcher.h"
// s17 Goal（lcc goal_manager 移植；引擎非 QObject、QtCore-only，值成员需完整类型；
// 宿主装配 TU 为 AgentLoopGoal.cpp，终局门分流见其头注释）
#include "GoalManager.h"

class QProcess;
class SubAgent;
class QTimer;

class AgentLoop : public QObject
{
    Q_OBJECT
public:
    // sessionDataId：会话数据目录短 ID（可空）。非空时持久化数据（任务图/记忆/压缩转写/
    // 工具输出/定时台账/prompt 临时目录）隔离到 <workDir>/.lite-harness/sessions/<id>/，
    // 空则回退全局 <workDir>/.lite-harness/（保证未注入 ID 的独立构造路径行为不变）。
    // skills 始终共享 <workDir>/.lite-harness/skills，不受本 ID 影响。
    // 须在构造时注入：构造体内 m_cron.start() 会装载 durable 台账，先于任何落盘解析定值可免中途切根重复装载。
    // workDir：会话工作目录（空则回落 QDir::currentPath()）。须经构造注入，令 m_workDir 先于构造体内
    // m_cron.start()/scanSkills/初始 system prompt 定值，使各数据根与技能目录随所选目录解析，避免默认目录装载后再切根重载。
    explicit AgentLoop(const QString &sessionDataId = QString(), const QString &workDir = QString(),
                       QObject *parent = nullptr);
    ~AgentLoop() override;

    // 启动代理循环（异步，不阻塞 UI 线程）。s17 起入参改传值：/goal <条件> 输入需在
    // 进入既有回合链前把消息本体换成条件（见 run() 头部 goal 分流注释）；调用方按值
    // 语义使用，签名改传值对调用点透明。
    // s18.6 图片输入批：images 是用户在输入框里附上、**尚未落盘**的字节。默认空 = 与改造前
    // 逐字节同形（历史里 content 仍是纯串）。附件在本函数内写进 <会话根>/.attachments/，
    // 落盘点只有这里知道会话根，故写入不外派。
    void run(QString userMessage, const QList<ImageAttach::Pending> &images = {});
    // 代理循环是否运行中（UI 预查：运行中勿动旧气泡现场，避免触发 run() 重入卫兵后
    // error 链收掉新气泡导致旧循环后续 delta 无处可落）
    bool isRunning() const { return m_running; }
    // 停止：取消当前流、kill 正在运行的 QProcess，并通知错误
    void stop();

    // 设置工作目录：作为 bash 执行的 cwd，并注入 system prompt（空串忽略，路径归一化为绝对路径）
    void setWorkDir(const QString &dir);
    QString workDir() const;

    // 会话数据目录短 ID（见构造函数注释）。setSessionDataId 仅供未走构造注入的扩展路径调用，
    // 须在首次落盘前设置；正常会话经 ChatSessionPage 构造注入。
    void setSessionDataId(const QString &id);
    // 会话数据目录短 ID（构造注入或 setSessionDataId 设置；空=未隔离）。供上层按 dataId
    // 定位/清理会话索引条目（config.json 键 app/sessions）与会话数据根。
    QString sessionDataId() const;
    // 会话数据根：有 ID → <m_workDir>/.lite-harness/sessions/<id>，无 ID → <m_workDir>/.lite-harness（回退）。
    // 供 CompactManager/MemoryManager/CronSchedulerManager/TaskStore 注入回调使用；
    // 三引擎内部各拼自己的叶子段（.memory/.transcripts/.../scheduled_tasks.json），故 .lite-harness 中间层统一在此拼。
    QString sessionDataRoot() const;
    // s18.6 图片输入批：附件落盘单点（见 AgentLoopHistory.cpp 的定义处注释）。
    // 返回**写成功的**裸名清单，调用方据此拼 content——写失败的那张不入清单，即不发也不引用。
    QStringList stageAttachments(const QList<ImageAttach::Pending> &images);

    // 只读会话消息（供 ChatSessionPage 在磁盘恢复后重放 UI；系统消息在下标 0，重放侧自行跳过）
    const QVector<QJsonObject> &messages() const { return m_messages; }
    // 会话重启的**只读回放序列**（展示层专用）：在 messages() 基础上把压缩摘要消息
    // 沿 <会话根>/.transcripts/transcript_*.jsonl 转写链展开成被它替换掉的前序消息
    // （规则单源 CompactTranscript.h）。刻意返回**副本**且不写回 m_messages：展开内容不进
    // 请求上下文、不进 token 计量、不随 persistHistory 落盘——压缩后的上下文仍是唯一发送源。
    QVector<QJsonObject> replayHistoryMessages() const;
    // 从会话数据根/history.json 恢复历史：保留 [0] 系统消息、追加落盘消息、为缺失结果的 tool_call
    // 回填占位，恢复模型。无 ID / 文件不存在（全新会话）返回 false 且不置 error
    bool loadSavedHistory(QString *error = nullptr);

    // /clear 的执行体（ChatSessionPage 弹确认框后才调用；run() 拦截 /clear 只发
    // sessionClearRequested 请求信号）。清空当前会话的消息历史——内存 m_messages 只留
    // [0] system 占位、删盘上 history.json（persistHistory 对 size()<=1 早退**不写盘**，
    // 不显式删则重启恢复会把清掉的消息原样读回）、清 .transcripts/transcript_*.jsonl
    // （isSafeTranscriptPath 同判据防越界）。会话本体不动：索引/标题/数据目录、
    // .memory/.task/定时任务/goal/模型选择全部保留——「清消息 ≠ 删会话」
    void clearSession();

    // 切换模型：下一轮请求生效（主请求即时读 m_model；压缩/记忆回调为取值 lambda，同样即时读到新值）
    void setModel(const QString &model);
    QString model() const { return m_model; }

    // 上下文 token 口径单源（规格修4）：UI 进度条与压缩触发共用。usage.prompt_tokens 锚有效时
    // = 锚 + 其后新增消息逐条估算 + 注入块变化量；锚失效时回退本地全量估算（含 system[0]、
    // tools schema、注入块——修 B4 触发漏计）。估算单源 AgentConst::estimateTokens /
    // CompactManager::estimateTokens（字符→token 折算）。
    qsizetype estimatedContextTokens() const;

    // 上下文占用五分区明细（用户裁决：侧栏「上下文」节增加各部分细节）。五段与
    // estimatedContextTokens **同源同口径**（AgentConst::estimateTokens /
    // CompactManager::estimateTokens / toolsSchemaTokens()），加总恒等于总估算——
    // 同一事实不做第二种读数。Skill 段是注入块内的技能目录单列（m_skills.size() 配
    // 条数）；消息段 = 全量历史 − system[0]；其他段 = 注入块 − 技能目录段。
    struct ContextBreakdown
    {
        qsizetype systemTokens = 0;   // system[0]（makeSystemPrompt 静态文本）
        qsizetype toolsTokens = 0;    // tools schema（静态缓存 + 动态 mcp__ 现估）
        qsizetype skillsTokens = 0;   // 技能目录段（skillsCatalog()，注入块内单列）
        int skillCount = 0;           // 技能条数（m_skills.size()）
        qsizetype messagesTokens = 0; // 历史消息（全量历史 − system[0]）
        qsizetype otherTokens = 0;    // 注入块 − 技能目录段
        qsizetype totalTokens = 0;    // 恒等于 estimatedContextTokens()
    };
    ContextBreakdown contextBreakdown() const;

    // 会话 token **消耗**累计（与上面的「占用」是两回事：占用是当前窗口填充量，本数是
    // 已花掉的输入/输出/缓存命中量，只增不减）。口径 = 主循环 + 队友回合两处 usage 回读；
    // **不含**压缩摘要/记忆链/workflow runner——它们走 AsyncRequest，该类型无 usage 通道。
    // 故这是部分消耗，不是会话真实总开销（边界详见 UsageTokens.h 头注释，UI tooltip 同步声明）。
    const UsageTokens::Totals &sessionUsageTotals() const { return m_usageTotals; }

    // 输出速度账（token/s）：窗口定义与判据单源在 StreamRate.h（纯头直测 tst_streamrate）。
    // 口径 = 生成窗口（首个增量 → usage 末帧），不含首字延迟与工具执行时间；TTFT 单独记录。
    // 边界比消耗账更窄：仅主循环请求——队友回合增量不经宿主信号面、压缩/记忆/workflow 走
    // AsyncRequest（无 usage 通道），都无从定窗。空账（无有效窗口）UI 整行隐藏，不显示「0」。
    const StreamRate::Meter &outputRate() const { return m_outputRate; }

    // 会话回合数与本轮步数（底部状态条「第 N 轮 · 第 M 步」的数据口，纯只读、不产文案）：
    // userTurnCount()=本会话开过多少个回合，run() 入口自增、磁盘恢复按历史 role=user 条数播种；
    // toolIterationCount()=**当前回合内**已完成的工具调用轮次，与撞上限判定同源
    // （m_toolIterations，run() 归零、AgentLoopRequest.cpp 两处 ++）。
    // 口径边界（UI tooltip 必须同步声明，否则「第 3 轮」会被读成「3 次人工输入」）：
    // ① 计数含自动开回合（cron / 团队事件 / 后台唤醒同走 run()），非纯人工回合数；
    // ② 恢复播种数以 history.json 现存 role=user 条数为准——压缩改写历史后该数只反映
    //    压缩窗口内的存量，与实时累计可能偏小（刻意不为本读数动 history.json schema）。
    int userTurnCount() const { return m_userTurns; }
    int toolIterationCount() const { return m_toolIterations; }

    // 权限门：收到 permissionRequired 后工具队列暂停，UI 取得用户裁决后调用本方法续跑
    // （allow=true 继续执行该工具调用；false 回填 "Permission denied"；无待决询问时忽略）
    void resolvePermission(bool allow);
    // 「本会话不再询问」：remember=true 且 allow=true 时把本次 (toolName, reason) 记入会话级放行表，
    // 此后同类 ASK 在 executeTool 门位直接放行、不再弹卡。只影响 ASK 询问门：硬拒表与宿主策略
    // deny 走无前缀拦截串、不经 ASK（deny 本身另受 permissionApproval 总开关控制——无需审批时
    // 连 deny 也放行，见 AgentLoopHooks/Team 注入注释）；表随本对象（会话）销毁，stop() 不清。
    void resolvePermission(bool allow, bool remember);

    // s13 队友名册（侧栏观测面 b 的数据口）：ledger 纯读——teammateNames() 升序名单配
    // statusName() 数据域 token（working/waiting_approval/idle/stopping），缺账默认 Working
    // （与引擎 cpp 侧 value_or 先例同口径）。本地化归 UI 层（侧栏），本方法不产文案
    QList<QPair<QString, QString>> teammateRoster() const;

    // 工具输出成败判定单源（B1）：工具侧一切失败一律折叠为输出文本，文案族固定——
    // "Error:" 前缀（handler 校验/超时/危险拦截/TaskStore 补前缀族/后台启动失败 s15 文案族）、
    // "Permission denied" 前缀（权限门拒绝；lcc s15 af26862 起由等值改前缀判定——异步回合
    // fail-closed 长拒串 "Permission denied: interactive…" 必须同样判败，等值会把绿标挂错）、
    // "Blocked:" 前缀（deny 列表硬拒）、"Unknown tool:"（未注册名）。
    // 发射点据此算 ok 随 toolOutputReady 带出；历史回放侧以 tool 消息 content 同判据复用
    static bool isToolFailure(const QString &output);

    // todo_write 入参的清单快照归一（s17 缺陷修复：实时与历史回放共用单源，见 AgentLoopTodo.cpp）：
    // 对 args["todos"] 执行与 runTodoWrite 逐字相同的字符串强制转换与逐项校验，校验通过以
    // [{content, status}, ...] 回填 *snapshot（空清单是合法形态=「计划清空」事件）；失败返回
    // false 且 error 非空时回填逐字 "Error:..." 串（与 runTodoWrite 返回值同源同文）。
    // 回放侧只对 isToolFailure 判成功的调用调用本函数——当时校验必过，false 分支仅作防御
    static bool normalizeTodoSnapshot(const QJsonObject &args, QJsonArray *snapshot,
                                      QString *error = nullptr);

signals:
    // 思考过程增量（forward 给 UI）
    void thinkingDelta(const QString &delta);
    // 回复文本增量（逐字/逐段）
    void textDelta(const QString &delta);
    // 工具执行开始（UI 用于事前 live 卡）：工具名 / 人类可读关键参数摘要（与
    // toolOutputReady 前两参同源生成）。经权限门放行、即将真正执行时发射；
    // 参数 JSON 解析失败（直接终态）不发。compact 不走 executeTool 这条路，但**自 s18 起
    // 由 CompactManager phaseSink 在摘要侧链挂起前发本信号**（toolName 恒为 "compact"、
    // summary 为档位描述），补上进行态 live 卡——同名终态卡到达时 UI 就地收口，
    // 与常规事前卡同一套纪律。权限询问续跑重发时
    // 同名信号可能到达两次，UI 端幂等去重；SubAgent 内部工具不经本信号（黑盒契约不变）
    void toolStarted(const QString &toolName, const QString &summary);
    // 工具执行结果（UI 展示）：工具名 / 人类可读关键参数摘要 / 完整输出 / 成败判定
    // 每次工具执行完成发射一次（含 Dangerous blocked / Unknown tool / 沙箱拒绝等错误结果）。
    // ok 由 isToolFailure(output) 取反单源判定（B1：失败折叠文本在 UI 显形，消费端不再嗅探）
    void toolOutputReady(const QString &toolName, const QString &summary, const QString &output,
                         bool ok);
    // task 子代理内部活动转发（SubAgent::progressEmitted 信号直连，见 startSubAgentTask）：
    // 子代理每完成一个内部工具调用发射一次，仅主循环运行且存在活动子代理时到达。
    // UI 用于 task 工具卡的 live 进度行（turnNo=子代理轮次自 1 起，toolName/summary=
    // 内部工具名与关键参数摘要）；task 终态仍由 toolOutputReady("task") 唯一收口
    void subagentProgress(int turnNo, const QString &toolName, const QString &summary);
    // s13 队友运行态中继（观测面 a 的引擎→页面链路；兑现 P3 装配时「UI 接线留待后续阶段」决策）：
    // teammateProgress = 活动行。type 为数据域 token（QStringLiteral，禁翻区）：turn=回合推进
    // （turnRequested 心跳源）/ result=交付成果 / error=出错 / idle_notification=空闲待命
    //（后三者经 teamEvent 转发，content 取事件原文，turn 时为空）。UI 组件按已知 token 译词条，
    // 未知 token 原样透传（宁可显协议名不编造误导词条）。
    void teammateProgress(const QString &teammateName, const QString &type, const QString &content);
    // teammateSettled = 队友卡终局。outcome 数据域 token：completed=自报完成（taskFinished，
    // 非生命周期终点——队友转 Idle 继续领活，后续活动另起新卡）/ exited=退出（finished）/
    // settled=清算收口（settleTeamOnExit 或页面 runningChanged(false) 兜底扫）。幂等：同名只终局一次
    void teammateSettled(const QString &teammateName, const QString &outcome);
    // teamRosterChanged = 队友名册变化边沿（随 cron tick 1s 节拍签名比对，变才发；零新 QTimer）。
    // 页面订阅后拉 teammateRoster() 推侧栏（setter-push 惯例，侧栏保持纯视图不读引擎）
    void teamRosterChanged();
    // s13 队友逐工具活动行中继（P8 需求2，形态对齐 subagentProgress）：引擎
    // TeammateRuntime::teammateToolActivity 真实收口点信号经宿主翻译——summary =
    // AgentLoopDetail::toolSummary(toolName, args)（与 Lead 工具卡摘要同源）。
    // 引擎 ok 标志不转发（子代理先例：进度行不着色，摘要自表达）。
    // turnNo = 队友引擎回合计数（随 turnRequested 递增，自 1 起）。
    void teammateToolProgress(const QString &teammateName, int turnNo,
                              const QString &toolName, const QString &summary);
    // 权限门：工具调用命中询问规则（不含硬拒绝列表项）时发射，队列暂停等待 resolvePermission() 裁决
    // toolName / summary 与 toolOutputReady 前两参同义；reason = 命中规则文案
    //（"Writing outside workspace" / "Potentially destructive command"）
    void permissionRequired(const QString &toolName, const QString &summary, const QString &reason);
    // 待办清单更新（lcc s05 引入，跨车道契约；s06 起为无状态语义）：todo_write 每次校验通过
    // （含清为空清单）后发射，携带本次输入清单的快照 [{content, status}, ...]（不再持久化，
    // 由模型按计划逐轮重发全量清单）；校验失败与权限询问中不发射
    void todoUpdated(const QJsonArray &todos);
    // s17 P1 观测面三广播（仿 teamRosterChanged 先例：1s tick 签名边沿检测搭车，
    // 无变不发、零新 QTimer）。页面订阅后直传侧栏 setter（setter-push 惯例，
    // 侧栏保持纯视图不读引擎）。载荷即引擎快照，页面无需回拉引擎
    // 后台 bash 任务台账快照 [{id, command, status}]（BackgroundTasksManager::ledgerSnapshot）
    void backgroundTasksChanged(const QJsonArray &tasks);
    // 定时任务台账快照 [{id, cron, prompt, recurring, durable, pendingDelivery, lastFired}]
    //（CronSchedulerManager::ledgerSnapshot）
    void cronJobsChanged(const QJsonArray &jobs);
    // goal 常驻态快照（GoalManager 读侧组装，见 AgentLoopGoal.cpp::goalStateSnapshot）；
    // 空对象 = 无 active goal（侧栏整节隐藏）。字段只随引擎活动变化，静息期签名恒定
    void goalStateChanged(const QJsonObject &state);
    // 会话每日 token 消耗账本变更（新会话页热力图数据源，见 ActivityLedger.h）：
    // 每次 usage 回读落账后 emit，载荷即本会话 dataId。LiteHarness 侧订阅、重读本会话
    // daily.json 更新缓存、emit activityCacheChanged 通知 NewChatPage 增量刷新。
    // 卫兵与 persistHistory 同：m_sessionDataId 空则不 emit（未隔离会话不落账）。
    void activitySessionChanged(const QString &dataId);
    // 记忆沉淀阶段开始（仅自然结束分支，异步化 P2）：finished 同栈随后发射，提取/合并链
    // 已改为 QOpenAi::AsyncRequest 异步执行（startMemoryChain，不再阻塞事件循环），
    // UI 据此定稿 markdown 并在时间线挂记忆进度 live 卡、保留气泡引用供结果卡就地切换
    void memoryPhaseStarted();
    // 记忆沉淀链终态（异步化 P2，设计文档 §3.4）：提取→（stored>=1 时）合并整链结束，
    // 无论成败降级均以 done(0) 收口。UI 据此收尾 live 进度卡并释放保留的气泡引用
    void memoryChainFinished();
    // 定时任务送达（lcc s12）：cron tick 到点且处于空闲边界，交付两条文本——
    // displayText 带 "[Scheduled] " 前缀供 UI 展示，activeRequestText 为无原文前缀拼接的活跃请求
    //（lcc deliver 双路：history 存前缀版、_run_turn 用原文 join）
    void scheduledUserMessage(const QString &displayText, const QString &activeRequestText);
    // s17 goal 回显两形（port ② 裁决）：① /goal 状态·清除·两门拒绝的零模型回显；
    // ② 评估器判定的终局回显（achieved/failed/limit/error，取引擎 status() 形）。
    // UI 走本地气泡展示——不入 m_messages、不入 history.json（goal 非模型工具、
    // 回显不进阶化历史；仿 error 气泡先例）。文本为引擎/GoalRules 英文契约串（禁翻区），
    // 宿主不另造 UI 串
    void goalNotice(const QString &text);
    // /help 等本地命令回显：与 goalNotice 同形态（临时气泡、不进 m_messages/history.json、
    // 不发请求）。单列信号而非把命令回显塞进 goal 专用通道；UI 侧两者共用同一个槽实现
    // （ChatSessionPage::showLocalNotice），不复制那份 isRunning() 两形态处理。
    void commandNotice(const QString &text);
    // /clear 清空会话消息的**请求**信号：与 commandNotice 同族的零模型本地命令，但动作
    // 破坏性强（整段历史不可恢复），确认交互归 UI 层——AgentLoop 只发请求不弹窗，
    // ChatSessionPage 弹 FluMessageBox（删除会话同款），确认才调 clearSession()
    void sessionClearRequested();
    // 循环结束，最终回复
    void finished(const QString &replyText);
    // 运行态变化（异步化 P2，设计文档 §3.4）：与 m_running 的每次实际翻转同点发射
    //（setRunning 单点收口，同值不发射）。true＝回合开始（含 P1 召回异步飞行期），
    // false＝四类终局（自然/轮次上限/流错误/stop）已收口。UI 订阅本信号驱动输入侧
    // 禁用，覆盖面大于 finished（记忆链尾巴期间仍为 false，输入不禁——链只写 .memory/）
    void runningChanged(bool running);
    // 错误
    void error(const QString &errorMessage);
    // P1-9 观测面：传输层退避重试已排期（QOpenAi::ChatStream::retryScheduled 直转，
    // 单源在传输层——idle 静默超时与 429/5xx 两条可重试路径都收口于 scheduleRetry）。
    // 此前重试对 UI 完全不可见：用户发出请求后界面静默 1s/2s/4s…，读起来像「卡死了」。
    // attempt 自 1 起、totalAttempts＝配置上限（config.json maxRetries）、delayMs＝本次退避。
    void streamRetryScheduled(int attempt, int totalAttempts, int delayMs);
    // P1-9 观测面：换模型重发（s15 529 过载 fallback 切换）。传输层此前只打 LOG_WARN，
    // 用户看不到「这轮回答为什么来自另一个模型」。发射点在 messageFinished/error 的
    // 粘滞锁存处，与 m_recoveryCurrentModel 同条件（真发生切换才发）。
    void streamFallbackModel(const QString &model);

private:
    // task 子代理需要复用本类的钩子注册表、权限门静态检查、工具定义与 handler 表构建器，
    // 以及 ToolHandler 嵌套类型（对外部接口零暴露，仅友元可见）
    friend class SubAgent;
    // ChatSessionPage 恢复历史时需按实时链路一致口径渲染工具折叠块，复用
    // AgentLoopInternal.h 的 AgentLoopDetail::toolSummary（不为此扩大公开 API 面）
    friend class ChatSessionPage;

    // 发起一次流式聊天请求（P3 起为「压缩前导 + 真实发起」两段式的入口：先跑
    // applyCompactPipelineAsync，压缩续延落地后再 doStartChatRequest）
    void startChatRequest(const QJsonArray &messages);
    // 真实发起段：组请求体、createStream、接三条信号（原 startChatRequest 主体逐字平移；
    // 顶部保留 !m_running 防御卫兵）
    void doStartChatRequest(const QJsonArray &requestMessages);
    // 有工具调用：追加带 tool_calls 的 assistant 消息并进入工具执行链
    void continueWithToolResults(const QJsonObject &assistantMessage);
    // 依次取出待执行工具，全部完成后回填结果并再次请求
    void runNextTool();

    // 工具同步 handler 签名（lcc s06 handlers 字典等价：名称 → args 进、结果文本出；
    // 一切失败都是字符串，无异常）。bash/task 为异步特判路径，不进表（见 executeTool）
    using ToolHandler = std::function<QString(const QJsonObject &args)>;

    // 统一工具执行入口（lcc s06 execute_tool，主循环专用）：先触发 PreToolUse 钩子链
    // （权限门为其中的内置钩子：硬拒绝直接回填 / "ASK:" 前缀暂停队列），然后
    // bash 走异步进程链、task 走子代理链（两个异步特判），其余经 handlers 表同步路由
    // （未注册名称回填 "Unknown tool: <name>"），最后 PostToolUse 钩子 + onToolFinished 统一收口
    // permissionGranted=true 为用户批准后的续跑路径，由 permission 钩子内部短路（仅 resolvePermission 内部使用）
    // compact 工具（lcc s08）在钩子链与表路由之前特判：仅置位 m_compactRequested 并手动推进队列，
    // 不回填结果、不发卡片、不触发 PostToolUse（批尾以 compact_history 整体替换历史）
    void executeTool(const QJsonObject &toolCall, const QHash<QString, ToolHandler> &handlers,
                     bool permissionGranted);
    // 主循环同步 handler 表：read/write/edit/glob（复用 baseFileToolHandlers）+ todo_write + load_skill；
    // bash/task 为异步特判，不在此表；compact 为 schema-only 特判（lcc s08），同样不入表
    // 效率 P4 起本函数仅作「构建一份新表」的实现，供 ensureToolHandlers() 缓存初始化调用；
    // 执行路径勿直接调本函数（旧每调用点整表重建已收敛为缓存复用）
    QHash<QString, ToolHandler> mainToolHandlers();
    // handler 表缓存取用入口（效率 P4）：首用或失效后构建 mainToolHandlers()，返回成员缓存的 const 引用。
    // 失效点仅 setWorkDir（文件四件套按值固化 workDir，见 m_toolHandlers 注释）；
    // runNextTool 与权限批准续跑两处共用本入口，替代原先每执行一个工具调用就整表重建
    const QHash<QString, ToolHandler> &ensureToolHandlers();
    // 基础文件工具 handler 表（lcc s06 主/子代理共享注册形态）：以传入 workDir 为沙箱根，
    // 宿主与子代理各自构建、互不串扰（子代理不经 todo_write/task，工具集为其白名单子集）
    // 存储根统一后本表是**单根**形态（子代理专用：子代理无会话数据根，围栏就是它自己的 workDir）；
    // 主循环与队友适配器改走 sandboxRoots() 双根，见 mainToolHandlers 的四个覆盖项。
    static QHash<QString, ToolHandler> baseFileToolHandlers(const QString &workDir);

    // 权限门·硬拒绝列表（仅 bash）：命中返回 "Blocked: {pattern} is on the deny list"，未命中返回空串
    // （s04 起由内置 permission 钩子调用，逻辑与文案未变；s06 提为静态供子代理共用。
    //  是否生效受 permissionApproval 总开关控制：无需审批时调用方跳过、禁止列表放行）
    static QString checkDenyList(const QString &command);
    // 权限门·询问规则：命中返回规则文案（钩子链据此携带 ASK 前缀触发 permissionRequired 暂停），未命中返回空串
    // （s06 起显式传入沙箱根：文件工具逃逸判定以该沙箱根为准，供子代理共用同一逻辑；
    //  存储根统一后参数形态为根集合 roots，与工具实现同源，见 sandboxRoots()）
    static QString checkPermissionRules(const QStringList &roots, const QString &toolName,
                                        const QJsonObject &args);
    // —— 内部工具（toolSummary / askPrefix / bashDenyList / parseToolCall）不再经此静态转发：
    //    SubAgent 与 ChatSessionPage 直接 #include "AgentLoopInternal.h" 取用（声明单源、零转发层）。
    // 单个工具执行完成的统一收口（安全/超时/未知/沙箱等快捷路径也走这里）
    void onToolFinished(const QJsonObject &toolCall, const QString &toolName,
                        const QString &summary, const QString &output);
    // 异步执行 bash 命令（带安全检查与超时，不阻塞 UI）。
    // background=true 为后台任务模式（lcc s11）：跳过危险黑名单短路（lcc 黑名单在前台
    // run_bash 内，后台分支绕过——配对已由占位闭合，不可再走 onToolFinished），结束时
    // 不调 onToolFinished/不触发钩子，仅 m_backgroundTasks.recordResult(taskId, ...) 落账
    void executeBashAsync(const QJsonObject &toolCall, const QJsonObject &args,
                          bool background = false, const QString &taskId = QString());
    // 收割后台任务通知并注入会话（lcc s11 loop.py inject_background_results）：
    // 无通知直接返回（一次性消费）；末条为 user 角色则并入其 content 尾部（lcc 末条 user
    // 合并语义），否则新增一条 user 消息。两个挂载点：run() 追加用户消息后、
    // runNextTool() 批尾 flush 之后（compact 之前）
    void injectBackgroundResults();
    // ---- s13 Agent Teams（P3 宿主挂载，实现单源 AgentLoopTeam.cpp）----
    // 引擎装配（构造体末尾调用一次）：setCwdResolver/setWorktreeCreator/
    // setTeammateLauncher/setPermissionCheck/setHooksTrigger/setToolAdapter×5 六注入
    void initTeamEngine();
    // Lead 工具面 cwd（lcc _run_base current_cwd 等价）：有租约→assignmentCwd 现读
    // （worktree 绑定经 resolver 折入）；无租约→m_workDir（assignmentCwd ① 号分支，
    // 与 s13 前行为逐字一致）
    QString leadToolCwd();
    // 收割 Lead 邮箱并注入会话（lcc inject_team_events 形态，复刻
    // injectBackgroundResults 的合并/追加两分支）；空批不产生消息（偏G：空串直接返回）
    void injectTeamEvents();
    // 回合终局清算（lcc agent_loop finally + check_team_offline_edge）：释放 Lead 已完成
    // 租约（幂等）→ 收割注入 → 队友全部下线沿记一次日志；挂 messageFinished 自然收尾前
    void leadTurnEndSettlement();
    // 非自然终局（轮次上限/流错误）只退租不收割（lcc finally 覆盖异常分支的 lite 转译）
    void settleLeadLease();
    // 队友回合驱动：turnRequested→建流（systemPrompt+messages+队友工具面）→
    // messageFinished/error→deliverTurnResult（lcc daemon 线程 consume 循环的事件驱动转译）
    void onTeammateTurnRequested(const QString &name);
    void onTeammateFinished(const QString &name);
    // 退出清算（析构体调用）：对在簿队友逐个 blockSignals→cancel→delete（引擎
    // settleLedgers 保证账本收口；manager/bus/store 此刻仍存活，FIND-L 契约成立）
    void settleTeamOnExit();
    // 空闲态团队事件唤醒交付（Gate③ MAJOR-1：lcc loop.py:340-343 peek("lead") 优先级
    // 首位 + :401-408 wake 分支转译）：cron tick 同拍调用，仅 !m_running 且 Lead 邮箱
    // 有件时收割并经 scheduledUserMessage 同栈直连开新回合（tryDeliverCron 同款先例）
    void tryDeliverTeamEvents();
    // 队友名册变更检测（观测面 b）：随 cron tick 1s 节拍调用（AgentLoop.cpp 挂点），拼
    // name|status 签名与上次比对、仅不同时 emit teamRosterChanged——零新 QTimer，
    // 空名单只在曾有名册时广播一次（初值空串与空名册同签不刷屏）
    void updateTeamRosterBroadcast();
    // s17 P1 观测面三台账变更检测（仿名册先例）：随 cron tick 1s 节拍调用，拼各快照的
    // Compact JSON 签名与上次比对、仅变化才 emit 对应信号——零新 QTimer、无变不刷屏
    void updateSidebarLedgerBroadcasts();
    // s17 goal 常驻态快照组装（读侧，AgentLoopGoal.cpp 定义）：condition/iterations/
    // consecutiveBlocks/blockCap/tokensUsed/lastReason；无 active goal 返回空对象。
    // 字段只随引擎活动变化，tokensUsed 用 totalTokens-tokensAtStart 差值（不取 elapsed，
    // 否则秒级签名恒变刷屏）
    QJsonObject goalStateSnapshot() const;
    // 定时任务空闲交付（lcc s12/31a99d1 run_delivery 转译）：仅 m_running=false 时经
    // m_cron.runDelivery 收割——回调内 emit scheduledUserMessage 同栈直连（宿主同步 run()
    // 置位）后回读 m_running 作为接管结果：未接管（无 UI 接线/防御拒绝）→ runDelivery
    // 内部 restoreCronJobs 待下个 tick 重试；已接管 → 本批转入在途，ack 推迟至回合终局
    // （正常收尾/停止/流错误/轮次上限）finalizeInFlightDelivery 收口（lcc 双形态文本见信号注释）
    void tryDeliverCron();
    // 后台任务唤醒空回合（lcc s15 af26862 background wake-up，第 4 事件源）：空闲且台账有
    // 已终态未收割结果时，置异步瞬态标志并经 scheduledUserMessage 同栈直连开空回合——
    // 收割本身由 run() 圈顶 injectBackgroundResults 完成，本函数不注入任何文本
    void tryDeliverBackgroundWakeup();
    // task 工具（lcc s06）：启动 SubAgent 异步链（独立上下文黑盒；权限询问经本类
    // permissionRequired 转发；完成回调以汇总文本走 onToolFinished 收口）
    void startSubAgentTask(const QJsonObject &toolCall, const QJsonObject &args);
    // 子代理统一收口（lcc s06 R1）：级联 cancel → kill 流与进程 → 为 task 合成
    // "(cancelled)" tool_result 直写历史 → 半途批一并收口（已完成结果 flush +
    // 剩余调用合成 "(cancelled)"）后清父队列，绝不裸清空致配对断裂；
    // stop()/错误链/析构三路复用
    void cancelSubAgent();
    // ---- s16 Workflow（Lead 独占编排工具，实现单源 AgentLoopWorkflow.cpp）----
    // workflow 工具派发（lcc s16 execute_tool 分支 lite 转译）：单飞卫兵（lite 增项，lcc
    // 无停止路径故无此约束）→ 新建 WorkflowRuntime → start(manager, toolCall, runner, out)。
    // runner 桥把 WfAgentRunner 落到 QOpenAi::AsyncRequest（一 agent 一请求，无 usage 时
    // tokens 本地估算=偏差登记）；out 回调经 QPointer 卫兵走 onToolFinished 收口（异步
    // 延迟回填=lite 偏差：lcc 同步阻塞编排，lite 零线程原则不采）
    void startWorkflowRun(const QJsonObject &toolCall, const QJsonObject &args);
    // workflow 统一收口（stop/错误链/析构三路复用，仿 cancelSubAgent）：
    // requestCancel()（B 契约：下一续跑点折叠 "workflow: run cancelled" 终态；已终局则
    // 无操作）→ 清在途 AsyncRequest（cancel 后 done 永久静默）→ 若 out 不会再来（槽尚
    // 在=回调未执行）为待决 toolCall 合成 "(stopped)" tool_result 直写历史配对，
    // 半批 tool_use 由调用方（stop 的 m_pendingToolCalls 循环 / cancelSubAgent 同款
    // 收口）一并处理——防孤儿 tool_use 致下一请求 400
    void cancelActiveWorkflow();
    // ---- web_fetch (Lead-only network tool, implementation single source AgentLoopWeb.cpp) ----
    // web_fetch dispatch, mirroring startWorkflowRun's shape: single-flight guard -> one
    // WebFetch::Request whose callback closes the tool through onToolFinished. The fetch
    // cannot run inline: the tool table is synchronous and the GUI thread may not block on
    // the network, and the repo forbids both extra threads and nested event loops, so the
    // answer arrives by delayed backfill like workflow/task.
    void startWebFetch(const QJsonObject &toolCall, const QJsonObject &args);
    // ---- s18.9 MCP stdio 传输层（Lead 独占，实现单源 AgentLoopMcp.cpp）----
    // connect_mcp 与 mcp__* 调用都走 executeTool 的异步特判：JSON-RPC 是请求-响应两拍，
    // handler 表是同步的（且与子代理文件工具基座共用），同步条目进去要么阻塞 GUI 线程
    // 要么恒返回空——仓规禁线程与嵌套事件循环。形态同 bash/task/workflow/web_fetch 四先例。
    void startMcpConnect(const QJsonObject &toolCall, const QJsonObject &args);
    void startMcpCall(const QJsonObject &toolCall, const QJsonObject &args);
    // stop() 与析构的同一收口点（同 cancelActiveWebFetch / cancelActiveWorkflow 零 emit 族）：
    // 丢回调、杀进程，把每个待决 tool_use 直写历史配成 "(stopped)"。
    void cancelActiveMcp();
    // 装配期灌入 config.json 的 `app/mcpServers`（只灌定义、不起进程）。构造体调一次。
    void loadMcpServers();
    // One collection point for stop() and the destructor (same call family as
    // cancelActiveWorkflow): cancel the in-flight request, whose callback is deliberately
    // dropped by cancel(), then pair the pending tool_use with "(stopped)" written straight
    // into history. No signal may fire here - the destructor path runs while the page that
    // owns this object is already tearing down.
    void cancelActiveWebFetch();
    // ---- web_search (Lead-only provider-backed search, implementation single source
    // AgentLoopWeb.cpp) ----
    // Same shape as startWebFetch: single-flight guard -> fail-closed config gate (the
    // three keys are checked before any request leaves the process; an unconfigured call
    // folds straight into an Error tool result) -> one WebSearch::Request whose callback
    // parses + formats via WebSearchRules and closes the tool through onToolFinished.
    void startWebSearch(const QJsonObject &toolCall, const QJsonObject &args);
    // stop() 与析构的同一收口点（cancelActiveWebFetch 同族零 emit 纪律），紧随其后调用。
    void cancelActiveWebSearch();
    // ---- s17 Goal 终局门（lcc goal_manager 宿主接线，实现单源 AgentLoopGoal.cpp）----
    // 终局 goal 门（lcc _run_turn 收尾 goal→summary 序的 lite 转译，置于 Stop 钩子之前）：
    // 无 goal 即时短路返 false（逐字节等价红线，最早返回）；Allow/Defer 落原终局路
    // （日志在引擎内）；NeedEval 挂起本轮终局并发评估器 AsyncRequest，返 true——调用点
    // 直接 return，终局由评估器回填后经 finishTurnWithoutTools 再入
    bool gateGoalTerminal(const QJsonObject &finalMsg);
    // 评估器单飞请求发起（三段 prompt 取 stopGate 快照；model 三级回退=显式评估器模型
    // →回合粘滞 fallback→会话模型；max_tokens=kGoalEvaluatorMaxTokens，禁翻区 prompt
    // 不经 tr()）。回调 once 契约，迟到回填由 m_goalEvalInFlight 卫兵拒绝
    void startGoalEvaluation(const QJsonObject &finalMsg, const GoalManager::StopGateResult &gate);
    // 引擎判定 → 终局再入分流（Block=续注入同一 messages[] 再跑一轮；Achieved/Failed/
    // Limit/Error=goalNotice 回显后终局；Allow=防御静默终局）
    void applyGoalDecision(const GoalRules::StopDecision &decision, quint64 generation);
    // goal 评估统一收口（stop()/析构两路复用，仿 cancelActiveWorkflow）：清旗标与挂起
    // 终局 → cancel 在途请求（cancel 后 done 永久静默）——全路径零 emit（析构窗口红线）；
    // 门不产生 tool_use，被弃挂起终局无配对问题
    void cancelActiveGoal();
    // Stop 钩子 force 续跑链（自 messageFinished lambda 逐字搬移，行为不变；s17 goal
    // Block 续注入共用本通道——lcc goal 与 summary 续跑同走 _run_turn 再入形态）
    void continueTurnAfterStopHook(const QString &forceText);
    // 无工具自然终局（自 messageFinished lambda 逐字搬移，行为不变；评估器回填后
    // finishTurnWithoutTools 再入本函数，fullMsg 已在 append 后入账、此处只回显收尾）
    void finishTurnWithoutTools(const QJsonObject &fullMsg);
    // 五级压缩异步挂接点（P3，设计文档 §2.3；lcc s08 prepare：发送请求前对会话——不含
    // system——跑五级压缩，有变化则回写 m_messages，裁决 g 保留 m_messages[0] system）：
    // 本地段同步跑，仅触发全量压缩时挂起；
    // 续延在回写压缩结果后以最终消息快照交付 next（未改写则原样透传 callerMessages）。
    // 在途句柄挂 m_sideRequest（与召回共用槽）：压缩中 stop → done 永久静默 →
    // next 不执行、历史不被替换（P3 验证点）
    void applyCompactPipelineAsync(const QJsonArray &callerMessages,
                                   std::function<void(const QJsonArray &requestMessages)> next);
    // 用压缩后的会话（不含 system）替换 m_messages：[system] + conversation 重新拼接
    void applyCompressedConversation(const QVector<QJsonObject> &conversation);
    // /compact 用户主动压缩：只压缩、不续跑回合。与批尾 compact 工具路径的唯一区别见定义处注释。
    void compactNow(const QString &focus);
    // 文件类工具（本地 IO，同步执行；经 handler 表路由，参数取自解析后的 arguments JSON）。
    // s06 起为静态并以 workDir 为沙箱根参数：宿主与子代理共用同一实现、各传各的目录。
    // 存储根统一到 exe 同级 config/ 后，沙箱参数从「单根 workDir」升为「根集合 roots」：
    // roots.first() 仍是工具 cwd（相对路径解析基准 + glob 遍历根），追加的会话数据根
    // 承载 `.temp`——它不再落在 workDir 之下，单根围栏会把模型自己的临时目录判成越狱。
    // 单根调用点（子代理）经 baseFileToolHandlers 的旧签名重载继续工作，语义不变。
    static QString runReadFileIn(const QStringList &roots, const QJsonObject &args);
    static QString runWriteFileIn(const QStringList &roots, const QJsonObject &args,
                                  const QString &checkpointDir = QString());
    static QString runEditFileIn(const QStringList &roots, const QJsonObject &args,
                                 const QString &checkpointDir = QString());
    static QString runGlobIn(const QStringList &roots, const QJsonObject &args);
    // grep：内容检索（沙箱内同步遍历，与 runGlobIn 同形——BFS 有界遍历 + 剪枝 + 命中上限）。
    // 匹配内核与 glob 模式翻译单源在 GrepSearch.h（纯头、可直测）；本函数只做遍历与围栏过滤。
    static QString runGrepIn(const QStringList &roots, const QJsonObject &args);
    // restore_file：把文件回滚到**最近一次写前快照**。Lead 独占——快照落在会话数据根下，
    // 子代理/队友没有会话数据根，restore 对它们永远解析不出快照（同 connect_mcp/workflow 的
    // Lead 独占理由），故不入 baseFileToolHandlers、不入 SubAgent 白名单、不入队友 schema。
    QString runRestoreFile(const QJsonObject &args);
    // 待办工具（lcc s06 update_todos 等价：无状态）：校验入参并返回本次输入的渲染文本
    // （不落盘不持久，成功时以输入快照发射 todoUpdated）；任一校验失败返回 "Error:..."
    QString runTodoWrite(const QJsonObject &args);
    // 沙箱路径解析（静态化供上述工具共用）：相对路径按 roots.first() 解析；逃逸时返回空串并置 *error。
    // roots 为空 fail-closed（判定内核 AgentPathGuard::isWithinSandboxRoots，纯头可直测）。
    static QString safePathIn(const QStringList &roots, const QString &p, QString *error);
    // 沙箱根集合单源：工具 cwd（相对路径基准）+ 本会话数据根（`.temp` 落点）。
    // 会话数据根统一到 exe 同级 config/ 后不再落在 workDir 之下，必须由本口显式并入围栏，
    // 否则 system prompt 引导模型写的临时目录会被自己的越界判定拒掉。
    QStringList sandboxRoots(const QString &toolCwd) const;
    // 工具定义（bash / read_file / write_file / edit_file / glob / todo_write / task / load_skill / compact
    // / create_task / update_task / list_tasks / get_task / claim_task / complete_task
    // / schedule_cron / list_crons / cancel_cron
    // / spawn_teammate / list_teammates / send_message / request_shutdown / request_plan
    // / review_plan / create_worktree / connect_mcp，共 26 个；
    // s10 六个任务图工具仅注册进主循环表，子代理白名单不含；lcc s12 cron 三件套同为仅主循环注册；
    // s13 团队七件套同为仅主循环注册（lcc TEAM_TOOLS，AGENT_LOOP tools 面）；
    // s14 connect_mcp 同为仅主循环注册（MCP 入口，SubAgent 白名单不含；动态 mcp__ 工具另经
    // McpManager::assemble 每轮追加，不在本静态表内）；
    // 队友侧 10 工具 schema 另立于 AgentLoopTeam.cpp（D5：不动本缓存）
    static QJsonArray createToolsDefinition();

    // ---- 技能（lcc s07 SkillManager 内联移植：不建独立类，数据结构与方法置于本类私有段）----
    // 一条技能记录：name/description 取自 SKILL.md 极简 frontmatter（缺省时回落目录名/正文首行），
    // content 保存整份文件的原始文本（含 frontmatter，load_skill 原样返回）
    struct Skill
    {
        QString name;
        QString description;
        QString content;
    };
    // 扫描 <m_workDir>/.lite-harness/skills/*/SKILL.md 重建 m_skills（lcc scan_skills 等价；
    // lite 有意偏差：技能目录收进 .lite-harness 中间目录）：目录缺失静默为空；
    // 目录名升序遍历；同名技能后扫到的覆盖先扫到的（保留先插入位置，对齐 python dict 语义）
    void scanSkills();
    // 技能目录文本（lcc catalog 等价）：空 → "(no skills found)"；否则逐行 "- {name}: {description}" 以 \n 连接
    QString skillsCatalog() const;
    // load_skill 工具 handler（同步表路由，不经权限规则）：命中返回全文；未命中返回
    // "Error: Unknown skill '{name}'"（lcc load 等价）
    QString runLoadSkill(const QJsonObject &args) const;

    // ---- 用户自定义斜杠命令（<configRoot>/.lite-harness/commands/*.md，全局共享）----
    // 扫描 commands 目录重建 m_commands（目录缺失静默为空；文件名升序遍历；
    // 同名后扫到的覆盖先扫到的）。扫描时机：构造 + setWorkDir + 每次 run() 入口（轻量，令
    // 用户新增/修改 .md 立即生效，无需重启）。
    void scanCommands();
    // 命中用户命令则把模板展开后写入 userMessage 并返回 true（早退于 goal 分流之前；
    // 内置命令优先，保留名在 CustomCommands::isReservedName 处已被挡在注册之外）
    bool tryExpandUserCommand(const QString &trimmed, QString *userMessage) const;

    // ---- 记忆（lcc s09 MemoryManager：独立类承接存储与三条 LLM 链，本类持有实例）----
    // 以当前工作目录/会话根/技能目录使用说明句重建 m_messages[0] 的 system prompt
    //（规格修1 静态化：调用点=构造/setWorkDir/loadSavedHistory，run() 召回不再逐轮重写 [0]，
    // 技能目录/记忆目录/召回改走注入块（D2 回填技能目录）；lcc build_system_prompt 六段结构的 lite 有意偏离）
    void rebuildSystemPromptMessage();
    // 请求尾部注入块构建的成员包装（模板单源在 AgentLoopPrompt.cpp 匿名 ns；run() 召回续延调用；
    // 经包装透传 skillsCatalog()，签名不含技能参数）
    QString buildContextInjection(const QString &memoryIndex, const QString &memoryText) const;
    // 项目指令文件（AGENTS.md）注入段（判据单源 ProjectInstructions.h，本 TU 侧读盘见
    // AgentLoopInstructions.cpp）：两级候选「<workDir>/AGENTS.md → <configRoot>/AGENTS.md」
    // 命中即止，按 路径+mtime+size 签名惰性缓存（const 方法配 mutable 成员，承
    // m_toolsSchemaTokens 先例）。空串 = 不产生注入段，注入块产物与改造前逐字节一致。
    // 仅主循环生效：子代理/队友刻意不带（承临时目录引导的同一处不对称，见 AGENTS.md）。
    QString projectInstructions() const;

    // ---- 上下文 token 计量（规格修4：usage 锚定 + 增量估算）----
    // 采纳 ChatStream::usageReceived 回传的 usage.prompt_tokens 为锚（<=0 忽略；同时以发送点
    // 快照 m_lastSendHistoryCount/m_lastSendInjectionTokens 落锚、清历史改写标记）
    void adoptUsageAnchor(const QJsonObject &usage);
    // 会话每日 token 消耗落账（承 adoptUsageAnchor 的 usage 快照）：读改写
    // <会话根>/.activity/daily.json（QSaveFile 原子）+ emit activitySessionChanged。
    // 定义落 AgentLoopHistory.cpp（同 TU 已持 LiteLog.h，落盘失败留痕与本 TU 惯例同源）。
    void appendActivityLedger(const UsageTokens::Snapshot &snapshot);
    // ---- 输出速度定窗（判据单源 StreamRate.h；本处只做时刻观测）----
    // 起表 = 流建立（doStartChatRequest）；标点 = 本轮首个增量（thinking/text delta）；
    // 收窗 = usage 末帧到达（契约 C-2，恒先于 messageFinished）。三个时刻都在请求回合内，
    // 故三个方法定义落 AgentLoopRequest.cpp（§10 决策树「一次请求回合」）。
    // 流内重试不改起点：退避发生在首个增量之前，计入 TTFT、不计入生成窗口。
    void startRateWindow();
    void markFirstOutputDelta();
    void closeRateWindow(const QJsonObject &usage);
    // 非会话口径的固定开销（system[0] + tools schema + 注入块），交 prepareAsync 拆分
    // conversationTokens = estimated − overhead（token 计量升级后压缩触发不再漏计 B4）
    qsizetype contextOverheadTokens() const;
    // tools schema 总估算 = 静态 27 工具惰性缓存 + 动态 mcp__ 工具现估（assemble 快照
    // 随连接变化不能进缓存；空注册表时动态项为空数组，估算为 0）。兜底占用与 overhead
    // 拆分共用本口，防两处各算一套再分叉。
    qsizetype toolsSchemaTokens() const;

    // 记忆沉淀链启动（异步化 P2，设计文档 §2.2/§3.4）：单槽队列——链空闲则立即发起
    // extractMemoriesAsync，在途则置 m_memoryChainPending（至多补一次，尽力而为语义）；
    // 链 = extract →（stored>=1 时）consolidate → finishMemoryChain，同会话严格串行
    void startMemoryChain();
    // 记忆沉淀链收口（P2）：清 active/句柄 → emit memoryChainFinished → 消费 pending
    //（!m_running 时 singleShot 续跑；m_running 置位则丢弃，新回合终局自然再启）
    void finishMemoryChain();

    // m_running 唯一写入口（异步化 P2，设计文档 §3.4）：状态机收口 + 同点 emit
    // runningChanged，防漏发。红线：run() 内的 setRunning(true) 必须保持同步置位、
    // 先于一切异步发起（tryDeliverCron 回读契约，lcc s12 R3），任何 await 点不得插在本
    // 函数与调用点之间；信号消费方（UI）不得在 runningChanged(false) 栈内启动新回合
    //（此刻 cron finalize/落盘尚未完成，见终局重排注释）
    void setRunning(bool running);

    // 将 m_messages（除 [0] 系统消息）落盘到会话数据根/history.json；无 ID 或历史为空则 no-op。
    // **不碰会话索引**（索引已并入 config.json 键 app/sessions；原先这里刷一次 lastActiveMs 续活，
    // 该字段与续活链已随合并一并删除，判据见 AgentLoopHistory.cpp 末尾注释）；条目登记归 LiteHarness
    void persistHistory();

    // ---- 定时任务（lcc s12 cron 三件套 handler，mainToolHandlers 表路由；改台账+落盘故非 const；
    // recurring/durable 缺省 true 对齐 lcc run_schedule_cron 默认参数；子代理白名单不含）----
    QString runScheduleCron(const QJsonObject &args);
    QString runCancelCron(const QJsonObject &args);
    QString runListCrons();

    // ---- 生命周期钩子（lcc s04 HOOKS 注册表的内聚移植，事件名 → 有序 handler 列表）----
    // 各事件回调签名；返回空串表示放行/无副作用，非空含义按事件约定：
    // - PreToolUse：硬拦截文本（回填为 tool_result）或 "ASK:<reason>" 前缀（触发异步询问）
    // - Stop：强制继续文本（仅注入历史，不续跑——对齐 lcc 语义，详见 .cpp 注释）
    // - UserPromptSubmit / PostToolUse：约定恒为空（纯日志副作用）
    using UserPromptSubmitHook = std::function<QString(const QString &prompt)>;
    using PreToolUseHook = std::function<QString(const QJsonObject &toolCall, bool permissionGranted)>;
    using PostToolUseHook = std::function<QString(const QJsonObject &toolCall, const QString &output)>;
    using StopHook = std::function<QString()>;

    // 注册内置钩子（构造函数调用；对应 lcc s04 模块尾部的 6 个 register_hook）
    void registerBuiltinHooks();
    // 触发对应事件钩子链：按注册顺序执行，第一个非空返回值短路返回（逐字对齐 lcc trigger_hooks），
    // 全空则返回空串
    QString triggerUserPromptSubmitHooks(const QString &prompt);
    QString triggerPreToolUseHooks(const QJsonObject &toolCall, bool permissionGranted);
    QString triggerPostToolUseHooks(const QJsonObject &toolCall, const QString &output);
    QString triggerStopHooks();

private:
    QString m_model;                 // 模型 ID，从环境变量 MODEL_ID 读取
    QString m_workDir;               // 工作目录，默认 QDir::currentPath()（构造时初始化）
    QString m_sessionDataId;         // 会话数据目录短 ID（构造注入）；空=回退全局 .lite-harness。置于 init-list 末位：子对象声明序无关（其注入 lambda 均为 [this] 惰性读取 sessionDataRoot），真正不变量=成员 init 早于构造体内 m_cron.start() 的 durable 装载
    QVector<Skill> m_skills;         // 技能表（lcc s07）：构造与 setWorkDir 时扫描重建，仅主线程访问
    QVector<CustomCommands::Command> m_commands; // 用户自定义斜杠命令（全局 commands 目录）：run() 入口重扫
    QVector<QJsonObject> m_messages; // 对话历史（仅主线程访问，无需 mutex）
    bool m_running = false;          // 防并发（尽量只主线程）；P2 起写入一律经 setRunning（runningChanged 同点发射）
    QPointer<QOpenAi::ChatStream> m_currentStream = nullptr; // 当前 ChatStream（弱引用，类型化后取消处免 static_cast 向下转型）
    // 侧链在途请求句柄（异步化 P1，设计文档 §3.4）：m_running 为 true 期间至多一条前链
    // （当前为记忆召回，P3 起压缩侧链共用本槽）。对象归属纪律同 m_currentStream：
    // parent 到 this 随析构自动作废（回调丢弃、在途 reply abort），QPointer 防终态后悬挂；
    // stop() 负责 cancel（AsyncRequest m_done 门闩保证终态后 cancel 为无操作）
    QPointer<QObject> m_sideRequest;
    // 记忆沉淀链在途请求句柄（异步化 P2，设计文档 §3.4）：与 m_sideRequest 分槽——召回属
    // 前链（m_running 为 true，stop() cancel），记忆链属后台尾巴（m_running 已 false，
    // stop() 不 cancel：fire-and-forget，理由见 stop() 内语义分裂注释）。对象归属纪律
    // 同 m_sideRequest：parent 到 this 随析构自动作废，QPointer 防链终态后悬挂
    QPointer<QObject> m_memoryRequest;
    // 记忆链单槽队列（P2，§3.4）：extract→(stored>=1?consolidate:结束) 同会话严格串行，
    // 消除 extract 追加写与 consolidate 重写跨 LLM 等待的交错窗口（跨会话各有独立
    // AgentLoop/存储根，天然隔离）。链在途时新一轮再请求沉淀只留一格 pending：链收口后
    // !m_running 立即续跑（补沉淀本轮增量）、m_running 则丢弃（尽力而为——新回合终局自然
    // 再启整链，旧 pending 数据已含于新回合对话）
    bool m_memoryChainActive = false;
    bool m_memoryChainPending = false;
    int m_toolIterations = 0;        // 工具调用轮次计数
    // 会话回合数（底部状态条「第 N 轮」的账）：run() 入口自增、loadSavedHistory 按历史
    // role=user 条数播种。与 m_toolIterations 刻意分两名两名——本仓「轮」在设置页/报错文案
    // 里指工具调用轮次（「工具调用轮次超过上限（%1 轮）」），侧栏 goal 节「轮次 %1」又是
    // goal 续跑计数；三处不同义，故本账取名 userTurns 不用 rounds
    int m_userTurns = 0;
    // 回合入口快照的轮次上限（第十二轮可设置项）：run() 每次读取一次，回合内判定与
    // 报错文案统一用本值——与压缩上限入口单取同型纪律，防回合进行中设置页改值导致
    // 前后判定分叉
    int m_maxToolIterations = AgentConst::kMaxToolIterationsDefault;
    QJsonArray m_pendingToolCalls;   // 待执行 tool 调用队列
    QJsonArray m_toolResultsReady;   // 已执行完的 tool 结果消息
    // 主循环 handler 表缓存（效率 P4：每工具调用整表重建 → 首用构建、setWorkDir 失效）：
    // s13 P3 起 read/write/edit/glob 四件套改由 mainToolHandlers 以 [this] 重建覆盖
    // baseFileToolHandlers 的按值固化版——执行时才现读 leadToolCwd()（Lead 租约感知，
    // 无租约回落 m_workDir），切目录与租约迁移都不再依赖表重建；其余（todo_write/
    // load_skill/任务图六件套/cron 三件套/团队七件套）本就 [this] 惰性读取。
    // setWorkDir 的 clear 保留：baseFileToolHandlers(m_workDir) 仍在表构建时参与拼表，
    // 且失效重建是无害防御（与逐次重建严格等价）；
    // 表在服务端路由期间不被任何路径改写（工具 handler 无一调用 setWorkDir，主线程无嵌套事件循环重入）
    QHash<QString, ToolHandler> m_toolHandlers;
    QList<QProcess *> m_activeProcesses; // 正在运行的 QProcess，stop()/析构时 kill
    QJsonObject m_pendingPermissionCall; // 等待权限裁决的工具调用（队列暂停上下文）
    QString m_pendingPermissionReason;   // 其询问 reason（不含 ASK: 前缀；resolvePermission(allow, remember) 记表用）
    bool m_awaitingPermission = false;   // 权限询问中（permissionRequired 已发、resolvePermission 未到）
    QSet<QString> m_sessionAskAllowed;   // 「本会话不再询问」放行表：askAllowedKey(toolName, reason)；纯内存、随会话销毁、stop() 不清
    // task 子代理（lcc s06）：串行队列保证同一时刻至多一个；随本对象父子销毁，QPointer 防回调竞态
    QPointer<SubAgent> m_activeSub;      // 正在运行的子代理（无则为 null）
    QJsonObject m_pendingTaskCall;       // 其对应的 tool call（cancelSubAgent 收口 "(cancelled)" 用）
    // s16 Workflow（lcc s16 单飞语义 lite 增项：lcc 无并发卫兵亦无停止路径）：
    // WorkflowRuntime 非 QObject（头注释明示），QPointer 不可用——改 shared_ptr 槽 +
    // 指针匹配卫兵（out 闭包捕获 rt 裸指针与本槽比较，防迟到回填）
    std::shared_ptr<class WorkflowRuntime> m_activeWorkflow;
    QJsonObject m_pendingWorkflowCall;   // 其对应的 tool call（cancelActiveWorkflow 收口 "(stopped)" 用）
    // runner 桥在途请求表（lcc 同步阻塞编排不采=异步延迟回填偏差）：AsyncRequest done 里自摘除，
    // stop/析构路统一 cancel()（cancel 后 done 永不触发，B 续跑链断在半截，配对由宿主合成）
    QVector<QPointer<QOpenAi::AsyncRequest>> m_workflowInFlight;
    // web_fetch (Lead-only network tool, host wiring in AgentLoopWeb.cpp): single-flight
    // slot plus the pending tool call, so the cancel path can pair a dropped fetch as
    // "(stopped)". WebFetch::Request IS a QObject (child of this object), so QPointer is both
    // the dangling guard and the late-callback check - unlike the workflow runtime above,
    // which is not a QObject and therefore needs shared_ptr + pointer matching.
    QPointer<WebFetch::Request> m_activeWeb;
    QJsonObject m_pendingWebCall;
    // web_search: same single-flight slot + pending-call pairing as web_fetch above
    // (separate slot on purpose - a search and a fetch may legitimately be in flight in
    // the same batch without racing each other, while a second call of the SAME tool
    // folds into "Error: another ... is already running").
    QPointer<WebSearch::Request> m_activeWebSearch;
    QJsonObject m_pendingWebSearchCall;
    // 上下文压缩（lcc s08）：引擎以回调取宿主 workDir/model/卡片出口，本对象构造时注入
    CompactManager m_compact;            // 压缩引擎（转写与落盘目录随 workDir 动态解析）
    bool m_compactRequested = false;     // compact 工具被调用（批尾以 compact_history 替换历史后消费）
    int m_reactiveRetries = 0;           // 反应式压缩重试计数（lcc s15 af26862 hasAttemptedReactiveCompact：per-用户回合一次性旗标，仅在 run() 入口归零，回合内成功不复活预算）
    QString m_activeRequest;             // 本轮用户请求原文（摘要消息 "Current user request" 字段）
    // 记忆系统（lcc s09）：引擎以回调取宿主 workDir/model，卡片复用四参 toolOutputReady（"memory"）
    MemoryManager m_memory;              // 记忆引擎（召回/提取/合并，异步回调式，构造时注入回调）
    // 本回合注入块快照（规格修1/D1）：run() 召回续延构建一次、回合内字节恒定；
    // doStartChatRequest 以独立 user 消息追加 payload 尾部，不落 m_messages/history.json
    QString m_contextInjection;
    // 项目指令文件（AGENTS.md）惰性缓存（projectInstructions() 专用）：签名 = 路径|mtime|size
    // （单源 ProjectInstructions::signatureFor）。mutable 因宿主方法是 const——同
    // m_toolsSchemaTokens 的取舍理由：构造后不变的东西不该为了缓存把签名改成非 const。
    mutable QString m_instructionsSignature;
    mutable QString m_instructionsSection;
    // ---- 上下文 token 计量锚（规格修4）：prompt_tokens 真值锚 + 发送点快照增量外推 ----
    qint64 m_tokenAnchor = -1;           // 最近一次有效 usage.prompt_tokens；-1=无锚（本地全量兜底）
    qsizetype m_tokenAnchorCount = 0;    // 锚对应的历史条数（发送点 m_messages.size()）
    qsizetype m_anchorInjectionTokens = 0; // 锚对应发送点的注入块估算（当前值-锚值=注入变化量）
    qsizetype m_lastSendHistoryCount = 0;  // 发送点快照：请求发出时 m_messages.size()
    qsizetype m_lastSendInjectionTokens = 0; // 发送点快照：请求发出时注入块估算
    bool m_historyRewrittenSinceAnchor = false; // 锚后历史被压缩/恢复改写 → 锚作废
    mutable qsizetype m_toolsSchemaTokens = 0;  // 静态 tools schema 估算惰性缓存（构造后字节恒定；动态 mcp__ 项不入缓存，见 toolsSchemaTokens()）
    // 会话消耗累计（区别于上面的锚：锚是「窗口现在多大」的瞬时真值，会被后续回读覆盖；
    // 本累计是「已经花了多少」的只增账）。采纳点两处：主循环 adoptUsageAnchor + 队友回合
    // （AgentLoopTeam 的 usageReceived 汇入本对象——队友 runtime 随清算消亡，账不能记在它身上）
    UsageTokens::Totals m_usageTotals;
    // 输出速度账（与 m_usageTotals 同纪律：只增不清零，无效窗口不进分母）。
    // 时钟与首增量标记是 per-请求态，每次 doStartChatRequest 重置；-1 = 本轮尚无增量
    //（纯 tool_calls 回合的 delta 只有 tool_calls 字段，不触发 delta 信号 → 窗口无从定义，跳过）
    StreamRate::Meter m_outputRate;
    QElapsedTimer m_rateClock;
    qsizetype m_rateFirstDeltaMs = -1;
    // 后台任务（lcc s11 BackgroundTasksManager 纯数据移植）：AgentLoop 每会话一个，即天然
    // 唯一实例——启动与注入共用本成员（lcc 踩过双实例静默丢结果的坑）；进程由
    // executeBashAsync 后台模式异步驱动，仅主线程访问，无锁
    BackgroundTasksManager m_backgroundTasks;
    // 定时任务（lcc s12 CronSchedulerManager 纯数据移植）：同 m_backgroundTasks 单实例纪律——
    // tick 轮询/交付/三 handler 共用本成员；1s QTimer 替代 lcc daemon 线程（登记偏差）
    CronSchedulerManager m_cron;
    QTimer *m_cronTick = nullptr; // 秒级节拍：pollDueJobs + tryDeliverCron（仅主线程）
    // 任务图存储（lcc s10 TaskManager 移植；重构第三轮自本类拆出为独立类文件）：
    // 六个 run_* 经 mainToolHandlers 表直通本成员；sessionRootSink 惰性取会话数据根，
    // setWorkDir 切根后自然生效（与拆分前每操作现取 sessionDataRoot() 逐点等价）
    TaskStore m_taskStore;
    // s13 Agent Teams 引擎三件套（P3 宿主装配，声明序=初始化序：bus 先于 worktrees/teams，
    // 后者构造需 &m_taskStore/&m_bus 地址——成员地址天然稳定）。析构反序（teams→bus→
    // worktrees→store）：TeammateRuntime 不受此保护（其 FIND-L 契约要求 manager/bus/store
    // 后死于 runtime），故队友在 ~AgentLoop 体内的 settleTeamOnExit() 先行显式清算，
    // 运行时从不挂 this 的 QObject 父子树（launcher 内 parent=nullptr）
    MessageBus m_bus;                          // 团队邮箱总线（会话根 .mailboxes，P1）
    WorktreeManager m_worktrees;               // git worktree 隔离（s13 P2a，需 &m_taskStore）
    AgentTeamsManager m_teams;                 // 团队编排引擎（s13 P2，需 &m_bus &m_taskStore）
    // s14 MCP 机制层引擎（lcc s14 7b4ac1c 移植；方案裁决：机制在、注册表恒空 = 仅留接缝）。
    // Lead 独占——SubAgent 白名单不含 connect_mcp，动态 mcp__ 名亦不经其工具池。
    // 声明序=初始化序：纯内存无 IO、无构造入参，置于团队三件套之后与 s13 装配段相邻。
    McpManager m_mcp;
    // 待决的 connect_mcp / mcp__* tool_use（stop 与析构据此配对 "(stopped)"）。
    // 用 QJsonObject 整体存（不是只存 id）：收口要写 tool_call_id，整体存免二次解包，
    // 且 removeAll(toolCall) 的相等比较即天然去重。
    QVector<QJsonObject> m_pendingMcpCalls;
    // s16 Workflow 编排引擎（lcc s16 workflow.py 移植，Lane A 纯引擎、值成员接线，仿 m_mcp）：
    // 注册表 / journal 台账 / 宿主策略表；storeDir 由宿主推入（push 形，目录创建自愈在 Lane A
    // 引擎写/读入口的内联 mkpath——宿主不 mkdir；引擎无 ensureStoreDirs 函数）。推入点有两类且**缺一不可**：① 构造体内首推（workDir/
    // 会话 ID 走 init-list 注入，构造体不调 setWorkDir，只靠 setter 会恒空——s16 曾踩此坑致
    // workflow 工具生产路径整体不可用，详见 AgentLoop.cpp 构造体注释）；② setWorkDir/
    // setSessionDataId 内重推（换根后 journal 跟随）。Lead 独占——SubAgent 不经此工具。
    WorkflowManager m_workflow;
    // s17 Goal 引擎（lcc goal_manager.py 移植，Lane P1 纯引擎、值成员接线，仿 m_workflow）：
    // 纯内存台账零盘 IO（v1 裁决：events 持久账不接线，restore 路径留观）。blockCap 构造期
    // 快照（config.json 键 stopHookBlockCap，中途改值对既有会话不生效=登记）；
    // backgroundRunning 注入 = m_backgroundTasks.has_running()（lcc background_tasks_active
    // 对应，port ④ defer 判据；lambda 惰性求值、声明序 m_backgroundTasks(:531 区) 先于本
    // 成员，init-list 位置同序防 C5038）
    GoalManager m_goal;
    // goal 评估器单飞态（宿主侧 latch，偏差 8 代际守卫的宿主配合面：在途至多一次；
    // 挂起终局存 fullMsg 副本——assistant 消息已入账 m_messages，回填经卫兵再入终局）。
    // AsyncRequest done 为 once 契约，正常回填后句柄仅作 cancel 簿记
    bool m_goalEvalInFlight = false;
    QJsonObject m_goalPendingFinalMsg;
    QPointer<QOpenAi::AsyncRequest> m_goalEvalRequest;
    // 队友运行时宿主所有权表（引擎 handles 为不拥有引用，偏A）：launcher 建、
    // onTeammateFinished/settleTeamOnExit 销
    QHash<QString, TeammateRuntime *> m_teammateRuntimes;
    // 队友在途回合流（每队友至多一条，单飞防御；parent 到 this 随析构作废）
    QHash<QString, QPointer<QOpenAi::ChatStream>> m_teammateStreams;
    // 队友在途 bash 进程登记表（与 Lead 的 m_activeProcesses 分表：队友进程 parent 恒为
    // this 而非某 runtime，挂起窗口内 runtime 被清算时进程仍存活，需独立登记才能被
    // stop()/析构定向 kill）。进程在 finished/errorOccurred 收口处自行 removeAll
    QList<QProcess *> m_teammateProcesses;
    // 用户显式 stop() 后抑制「Lead 空闲门铃自动开回合」（tryDeliverTeamEvents 卫兵）：
    // 否则停止后下一个 1s tick 只要 lead 邮箱有信就同栈拉起新回合，用户看到「停了又自己
    // 跑起来」。下一次 run() 入口复位（用户发言 = 明确恢复意图）
    bool m_teamWakeSuppressed = false;
    // ---- lcc s15 af26862 恢复态 per-回合字段（对应 recovery.py RecoveryState，复位点在 run() 入口）----
    // 瞬态旗标：空闲交付（cron/team/bg 唤醒）emit scheduledUserMessage 前置位，
    // 同栈直连的 run() 入口锁存进 m_asyncTurn 后立即清零
    bool m_pendingAsyncTurn = false;
    // 本回合锁存值：异步回合 = 非用户输入源开启的无人值守回合
    //（lcc s15 skip_approval=True 线程化语义的 lite 映射，权限钩子据此 fail-closed）
    bool m_asyncTurn = false;
    // 回合内换模粘滞（对应 RecoveryState.currentModel）：传输层 529 连续错切 fallback 后，
    // 本回合后续请求一律改用 fallback；空 = 用 m_model（会话值），回合结束复位、下回合重新起算
    QString m_recoveryCurrentModel;
    // max_tokens 两拍恢复的第一拍是否已消费（对应 recovery.py length 处理）：回合内 8000→16000 仅一次
    bool m_maxTokensEscalated = false;
    // length 截断续打已用次数（对应 recovery.py 续打预算）：上限 AgentConst::kMaxRecoveryRetries
    int m_recoveryCount = 0;
    // 上次广播的队友名册签名（name|status 以 ';' 连接）：updateTeamRosterBroadcast 边沿检测单源
    QString m_teamRosterSignature;
    // s17 P1 观测面三签名（Compact JSON）：updateSidebarLedgerBroadcasts 边沿检测单源
    QString m_bgLedgerSignature;
    QString m_cronLedgerSignature;
    QString m_goalStateSignature;
    // lcc _team_was_active：队友全部下线的边沿检测（每回合终局比对一次）
    bool m_teamWasActive = false;
    // 四事件钩子链（仅主线程访问；注册顺序即执行顺序，见 registerBuiltinHooks）
    QVector<UserPromptSubmitHook> m_userPromptSubmitHooks;
    QVector<PreToolUseHook> m_preToolUseHooks;
    QVector<PostToolUseHook> m_postToolUseHooks;
    QVector<StopHook> m_stopHooks;

    // 待办清单（lcc s06 起无状态：不再持有持久清单成员，todo_write 每次只校验+渲染入参；
    // TodoItem/renderTodos 保留为纯数据结构与纯函数）
    struct TodoItem
    {
        QString content;
        QString status; // pending | in_progress | completed（校验归一后的值）
    };
    // 渲染面板文本（lcc render 等价的纯函数）：空清单返回 "No todos"
    static QString renderTodos(const QVector<TodoItem> &items);
    int m_roundsSinceTodo = 0;          // lcc rounds_since_todo：每轮用户提问（run）归零起步
    bool m_usedTodoThisRound = false;   // lcc used_todo：每批 tool_calls 开始时归零
};
