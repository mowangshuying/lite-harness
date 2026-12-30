// AgentLoop 核心：生命周期与会话身份（构造/析构、工作目录与会话数据根、模型、回合入口与终局）。
// 本类的其余职责见同名前缀的兄弟文件（AgentLoopRequest / Tools / Bash / SubAgent / Permission /
// FileTools / Skills / Todo / Cron / Hooks / History / Prompt）。
// AgentLoop —— 本类按职责拆分为多个编译单元（同一个类，方法分布在不同 .cpp），分工如下：
//   AgentLoop.cpp            生命周期与会话身份：构造/析构、workDir / 会话数据根 / 模型、回合入口 run() 与终局 stop()
//   AgentLoopRequest.cpp     一次 LLM 请求回合：压缩前导 → 流式请求 → 工具批推进 → 记忆沉淀链
//   AgentLoopTools.cpp       工具分发：executeTool / handler 表 / 统一收口 / 供友元复用的静态转发
//   AgentLoopBash.cpp        bash 异步执行链与后台任务结果收割
//   AgentLoopSubAgent.cpp    task 子代理的启动与统一收口
//   AgentLoopPermission.cpp  权限门：硬拒绝黑名单、询问规则、用户裁决续跑
//   AgentLoopFileTools.cpp   沙箱文件工具：read / write / edit / glob 与路径逃逸判定
//   AgentLoopSkills.cpp      技能扫描与 load_skill
//   AgentLoopTodo.cpp        todo_write 校验与渲染
//   AgentLoopCron.cpp        定时任务 handler 与空闲交付
//   AgentLoopHooks.cpp       生命周期钩子注册表（UserPromptSubmit / PreToolUse / PostToolUse / Stop）
//   AgentLoopHistory.cpp     history.json 落盘与恢复
//   AgentLoopPrompt.cpp      system prompt 组装与 26 工具 schema
//   AgentLoopTeam.cpp        s13 Agent Teams 宿主装配：引擎六注入、Lead 租约感知 cwd、
//                            团队事件收割注入、队友回合驱动（turnRequested→deliverTurnResult）
// 跨单元共享的内部工具集中在 AgentLoopInternal.h（非公开 API）。

#include "AgentLoop.h"

#include "AgentLoopInternal.h"
#include "SubAgent.h"
#include "ToolNames.h"
#include "SlashCommands.h" // 斜杠命令单源与 /help 清单渲染（纯头，零 UI 字面量外泄）
#include "AgentConstants.h"
#include "CompactTokens.h" // 会话体 token 估算单源（锚后增量必须走这里，见 estimatedContextTokens）
#include "LitePaths.h" // 存储根单源：会话数据根锚 <exeDir>/../config，不再随 m_workDir 漂移
#include "MessageContent.h" // s18.6 图片输入批：带图 user 消息的组装口
#include "QOpenAi.h"

#include <QProcess>
#include <QCoreApplication> // /version 取 applicationVersion()（版本号单源，见 SlashCommands.h）
#include <QDir>
#include <QTimer>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>

AgentLoop::AgentLoop(const QString &sessionDataId, const QString &workDir, QObject *parent)
    : QObject(parent)
    // m_workDir 声明序先于 m_sessionDataId，故此处 init 也前置；务必先于下方 body 内
    // scanSkills()/初始 system prompt/m_cron.start()（装载 durable 台账）定值，令各数据根随所选目录解析。
    // 空则回落进程当前目录，语义与既有 setWorkDir 一致（归一化为绝对路径）。
    , m_workDir(workDir.isEmpty() ? QDir::currentPath() : QDir(workDir).absolutePath())
    , m_compact([this] { return sessionDataRoot(); }, [this] { return m_model; })
    , m_memory([this] { return sessionDataRoot(); }, [this] { return m_model; })
    , m_cron([this] { return sessionDataRoot(); })
    // s13 P3：补第二参 workDirSink——TaskStore::assignmentCwd ①号分支（Lead 无租约回落）
    // 取此值，令无租约时行为与 s13 前逐字一致（回落 m_workDir 而非会话根）
    , m_taskStore([this] { return sessionDataRoot(); }, [this] { return m_workDir; })
    , m_sessionDataId(sessionDataId)
    // s13 Agent Teams 引擎三件套（声明序 bus→worktrees→teams；构造仅需 &m_taskStore/&m_bus
    // 稳定地址，sink 均 [this] 惰性读取，见 AgentLoop.h 成员注释）
    , m_bus([this] { return sessionDataRoot(); })
    , m_worktrees(&m_taskStore, [this] { return sessionDataRoot(); }, [this] { return m_workDir; })
    , m_teams(&m_bus, &m_taskStore)
    // s17 Goal 引擎（成员声明在 m_workflow 之后，本 init 项与声明序一致防 C5038；
    // m_backgroundTasks 为声明序先行的默认构造成员，lambda 惰性读取天然安全）
    , m_goal(AgentConst::stopHookBlockCapValue(),
             [this] { return m_backgroundTasks.has_running(); })
{
    // 模型 ID：优先环境变量 MODEL_ID，缺省回落 AgentConst::defaultModel()
    // （config.json 的 defaultModel 键，未配置则取生效清单首项；清单本身可由
    // modelOptions 键配置，单点取值见 AgentConstants.h）
    m_model = QString::fromUtf8(qgetenv("MODEL_ID"));
    if (m_model.isEmpty())
        m_model = AgentConst::defaultModel();

    // 内置生命周期钩子（对齐 lcc s04 模块尾部的 register_hook 清单）
    registerBuiltinHooks();

    // 压缩卡片出口（lcc s08 裁决 e：零新增公共信号）：复用四参 toolOutputReady。
    // s18.2 起 toolName 由引擎给出、宿主**原样透传**不再写死：全量压缩两路恒 "compact"，
    // 本地四段各用 CompactStageNames 的 UI 伪名 → 时间线上四张独立轻量卡（不合并成一张）
    m_compact.setCardSink([this](const QString &toolName, const QString &summary,
                                 const QString &output) {
        emit toolOutputReady(toolName, summary, output, !isToolFailure(output));
    });

    // 压缩进行态出口（s18 补）：摘要侧链挂起前复用既有 toolStarted 发事前 live 卡，
    // 零新增公共信号——UI 端走常规工具事前卡同一套（compact 标签 + 「执行中」轮播 +
    // 档位摘要），终态卡 toolOutputReady("compact") 到达时就地收口带 ✓/✕，
    // stop/error 终局由 finishStreaming 兜底切「已停止」（B3 既有纪律，无新路径）
    m_compact.setPhaseSink([this](const QString &stage) {
        emit toolStarted(ToolNames::COMPACT, stage);
    });

    // 记忆卡片出口（lcc s09 裁决：复用四参 toolOutputReady，toolName 固定 "memory"，
    // 零新增公共信号；卡片文本 [memory] stored / [memory] consolidated 系列，lcc 终态 tag 化）
    m_memory.setCardSink([this](const QString &summary, const QString &output) {
        emit toolOutputReady(QStringLiteral("memory"), summary, output, !isToolFailure(output));
    });

    // 技能扫描（lcc s07）：构造时扫描一次 <m_workDir>/.lite-harness/skills/*/SKILL.md；
    // 修1 后目录数据不再进 system（见 makeContextInjection 注入块），仅供 load_skill 消费
    scanSkills();

    // 用户自定义斜杠命令（<configRoot>/.lite-harness/commands/*.md，全局共享）：构造扫一次；
    // run() 入口按需重扫（见 run() 内注释），令新增/修改 .md 立即生效
    scanCommands();

    // 初始 system prompt（规格修1 静态化：仅工作目录 + 临时目录 + 编排规则 + 使用说明句/
    // 记忆声明静态段；记忆目录与召回改由 run() 续延构建的注入块随 payload 尾部下发）
    QJsonObject systemMessage;
    systemMessage[QStringLiteral("role")] = QStringLiteral("system");
    systemMessage[QStringLiteral("content")] = QString();
    m_messages.append(systemMessage);
    rebuildSystemPromptMessage();

    // 定时任务运行时（lcc s12 start_runtime_threads 转译）：QTimer 1s 节拍替代 python daemon 线程
    //（登记偏差）；tick 恒跑、以 isRuntimeStarted 短路（setWorkDir 的 stop→start 期间不误轮询）。
    // 装载 durable 台账（此刻 workDir 已由构造入参定值，sessionDataRoot 随所选目录解析；
    // 不再依赖构造后 setWorkDir 的 stop→start 重载）
    m_cronTick = new QTimer(this);
    m_cronTick->setInterval(1000);
    connect(m_cronTick, &QTimer::timeout, this, [this] {
        if (!m_cron.isRuntimeStarted())
            return;
        m_cron.pollDueJobs(QDateTime::currentDateTime());
        // s13 wake 交付（Gate③ MAJOR-1，lcc loop.py:401-408 wake 分支转译）：置于
        // tryDeliverCron 之前对齐 lcc wait_for_cli_event 的 inbox→cron 优先级
        //（:340-351）——同栈直连若已开团队回合，m_running 置位令 tryDeliverCron
        // 卫兵自动跳过，到期任务待下个空闲 tick，与 lcc 单事件语义一致
        tryDeliverTeamEvents();
        tryDeliverCron();
        // lcc s15 af26862：bg 唤醒为第 4 事件源——lcc wait_for_cli_event 优先序
        // inbox→cron→bg→stdin 映射为 team→cron→bg（同栈直连开回合后 m_running 置位，
        // 后位事件源自动被卫兵跳过，单事件语义与 lcc 一致）；lcc 轮询 0.25s，
        // lite 沿用既有 1s tick 不另立节拍（登记偏差）
        tryDeliverBackgroundWakeup();
        // s13 观测面 b：名册变更边沿广播（1s 节拍搭车，零新 QTimer；签名相同则不发）
        updateTeamRosterBroadcast();
        // s17 P1 观测面：bg 台账 / cron 台账 / goal 常驻态变更边沿广播（同款 1s 节拍搭车
        // 签名边沿，零新 QTimer；载荷即引擎快照，页面直传侧栏 setter）
        updateSidebarLedgerBroadcasts();
    });
    m_cronTick->start();
    m_cron.start();

    // s18.9：MCP server 定义装载（config.json 键 app/mcpServers）。只灌定义、不起进程——
    // 进程在 connect 时才起（同 WorkflowManager「构造不 mkdir」：装配期不产生副作用）。
    loadMcpServers();

    // s16 接线补漏（本次修复主体）：workflow 台账目录首推。
    // 【原登记已失效】s16 落地时在 setWorkDir 内注释写「构造体首调本函数即完成首推，
    // 故不在构造体另加行」——该前提在 s12 把 workDir/会话 ID 改走构造注入（init-list 直接
    // 定值）后就断了：本构造体从不调用 setWorkDir()/setSessionDataId()，两个推送点全仓
    // 零调用方（ChatSessionPage 只调 SessionSidebar::setWorkDir，同名不同物），于是
    // m_storeDir 恒空 → reserveRunId / WfJournal::open 两道 lite-only 守卫恒拒
    // "workflow store dir is not configured" → workflow 工具在生产 GUI 路径整体不可用，
    // 而单测因直接 mgr.setStoreDir(...) 绕过本注入面而全绿（见 docs/doc.md 冒烟清单）。
    // 此处只存路径不建目录（Lane A setStoreDir 为 push 形，目录自愈在引擎写/读入口的内联 mkpath
    // 写/读入口），m_workDir/m_sessionDataId/m_workflow 均先于构造体完成 init（声明序
    // AgentLoop.h:557/558/673），故此刻 sessionDataRoot() 已是最终会话根。
    m_workflow.setStoreDir(QDir(sessionDataRoot()).filePath(AgentConst::kWorkflowDirName));

    // s13 Agent Teams 引擎装配（P3）：六注入一次性完成，先于任何回合/心跳/工具执行
    initTeamEngine();
}

void AgentLoop::setWorkDir(const QString &dir)
{
    // 空串忽略；归一化为绝对路径
    if (dir.isEmpty())
        return;
    m_workDir = QDir(dir).absolutePath();
    // 效率 P4：handler 表的文件四件套 lambda 按值固化了旧 workDir（见 mainToolHandlers
    // 头注释），换目录后必须清缓存，下一工具调用经 ensureToolHandlers() 以新目录重建
    m_toolHandlers.clear();
    // 修4：换工作目录 → system/会话根全变，token 锚自然失效（回退本地全量估算，
    // 直至下一次 usage 回读重锚）
    m_tokenAnchor = -1;

    // lcc s12：换工作目录重载 durable 台账（stop→start 复位启动标志后重读新目录的
    // scheduled_tasks.json；load 幂等去重——同 id 已登记则跳过，见 CronSchedulerManager 偏差注释）
    m_cron.stop();
    m_cron.start();

    // lcc s07 仅在启动时扫描一次；lite 有意超集：换工作目录时重扫技能并同步重建
    // system prompt（技能目录随工作目录走，避免陈旧清单误导模型）
    scanSkills();
    // 自定义命令目录是全局的（不随 workDir），此处重扫只是保持与技能同节奏（幂等）
    scanCommands();

    // 记忆目录（会话根/.memory/，见 sessionDataRoot）随注入的会话工作目录与 ID 解析，索引随新目录重读
    // （s07 重扫超集语义延伸至 s09）
    rebuildSystemPromptMessage();

    // s16：会话数据根变更点推 workflow 台账目录（lcc s16 env _ensure_store 语义）。
    // Lane A setStoreDir 为 push 形且只存路径不建目录（`WorkflowManager::setStoreDir`
    // （WorkflowManager.cpp:241）实证，
    // 目录自愈在引擎写/读入口的内联 mkpath）——宿主无需 mkdir；换目录后 journal 指向新会话根。
    // 【注释纠正】原此处登记「构造体首调本函数即完成首推，故不在构造体另加行」——前提已失效：
    // s12 起 workDir/会话 ID 走构造注入（init-list 定值），本函数在生产路径零调用方
    // （ChatSessionPage.cpp:267 的 m_sidebar->setWorkDir 是 SessionSidebar 同名方法，非本函数）。
    // 首推改由构造体承担（见 AgentLoop.cpp 构造体内 s16 接线补漏注释），本行只负责「换目录重推」。
    m_workflow.setStoreDir(QDir(sessionDataRoot()).filePath(AgentConst::kWorkflowDirName));
}

QString AgentLoop::workDir() const
{
    return m_workDir;
}

void AgentLoop::setSessionDataId(const QString &id)
{
    // 仅供未走构造注入的扩展路径；须在首次落盘前调用（正常会话经 ChatSessionPage 构造注入）。
    // 不做 durable 重载：构造体内 m_cron.start() 已按当时会话根装载，中途改 ID 不重复装载（登记约束）。
    m_sessionDataId = id;
    // s16：与 setWorkDir 同纪律推 workflow 台账目录（cron 的「不重载」约束不适用于 workflow——
    // 本头 journal 为按需直读盘模型，改 ID 只影响后续读写路径，无启动期装载态）
    m_workflow.setStoreDir(QDir(sessionDataRoot()).filePath(AgentConst::kWorkflowDirName));
}

QString AgentLoop::sessionDataId() const
{
    return m_sessionDataId;
}

QString AgentLoop::sessionDataRoot() const
{
    // 会话数据根改由 LitePaths 单源派生：存储根统一到 exe 同级 config/ 后，本值不再随
    // m_workDir 漂移——「同一逻辑存储区被 CWD/workDir 两套锚切开」正是本次收口的对象。
    // 空 ID 回退语义逐字保留（LitePaths::sessionDataRootFor 内实现）：删除护栏与
    // ChatSessionPage 的「未隔离」判定都依赖这条回退形态。
    return LitePaths::sessionDataRoot(m_sessionDataId);
}

QStringList AgentLoop::sandboxRoots(const QString &toolCwd) const
{
    // 围栏根集合：工具 cwd（相对路径解析基准 + glob 遍历根）+ 本会话数据根。
    // 会话数据根里承载 prompt 引导模型写入的 `.temp`，以及队友 worktree（.worktrees 落在
    // 会话根下）——统一锚后这两者都不再是 workDir 的子树，不并入围栏就会每次写临时文件
    // 都判越界：主循环弹审批卡，队友侧直接折成硬拒文本（队友无交互批准通道）。
    // 无 ID 时 sessionDataRoot() 回退到会话存储区本身，此时围栏等于「整个 .lite-harness」——
    // 与改造前单根 workDir 覆盖 <workDir>/.lite-harness 的范围等价，不额外放宽。
    QStringList roots;
    roots << toolCwd;
    const QString dataRoot = sessionDataRoot();
    if (!dataRoot.isEmpty() && dataRoot != toolCwd)
        roots << dataRoot;
    return roots;
}

void AgentLoop::setModel(const QString &model)
{
    // 空串忽略；运行中改值不打断当前请求，下一轮请求自然生效
    if (model.isEmpty())
        return;
    m_model = model;
}

AgentLoop::~AgentLoop()
{
    // 与 stop() 相同但静默（不发信号）
    // lcc s06 R1 收口三路之一（析构）：先级联取消子代理——cancel 抑制其完成回调，
    // "(cancelled)" 回填进即将清空的历史属良性无害
    cancelSubAgent();

    // s16：workflow 收口（Lane B 头注释接线纪律：宿主析构前应先 requestCancel()）。
    // 与 stop() 同调用、同静默纪律——"(stopped)" 配对直写历史不 emit（析构红线一族）
    cancelActiveWorkflow();

    // web_fetch in flight gets the same treatment as the workflow above - the slot is
    // cleared first, the pending tool_use is paired with "(stopped)" straight into history,
    // and no signal fires (destructor window, same red-line family).
    cancelActiveWebFetch();

    // web_search in flight: verbatim same treatment, immediately after its sibling above.
    cancelActiveWebSearch();

    // s18.9：MCP 在途 connect/call 收口（同上方 web_fetch 的析构窗口红线：回调丢弃、
    // 不触发，待决 tool_use 直写历史配对）。
    cancelActiveMcp();

    // s17：goal 评估器在途则收口（挂起终局弃置、AsyncRequest cancel 后 done 永不触发）。
    // 与 stop() 同调用、同静默纪律——全路径零 emit（析构窗口红线一族）
    cancelActiveGoal();

    // s13 P3 退出清算（lcc finally 的 lite 转译，登记偏差：不做 courteous shutdown 广播——
    // 析构后无事件循环可收应答；引擎 settleLedgers 保证账本收口）：必须在成员析构前于本
    // 体内完成——此刻 m_teams/m_bus/m_taskStore 仍存活，满足 TeammateRuntime FIND-L 契约
    settleTeamOnExit();

    for (QProcess *p : m_activeProcesses)
    {
        if (p)
            p->kill();
    }
    m_activeProcesses.clear();

    // lcc s12：停表并复位运行时（QTimer 随本对象父子关系销毁，无需 delete）
    if (m_cronTick)
        m_cronTick->stop();
    m_cron.stop();

    if (m_currentStream)
    {
        m_currentStream->disconnect(this);
        m_currentStream->deleteLater();
        m_currentStream = nullptr;
    }
    m_messages.clear();
}

void AgentLoop::run(QString userMessage, const QList<ImageAttach::Pending> &images)
{
    // 已有一个循环周期在运行则拒绝新消息
    if (m_running)
    {
        emit error(tr("Agent 仍在运行中，请等待完成后再发送。"));
        return;
    }

    // s17 Goal（lcc _run_turn 的 parse_input 分流宿主转译）：/goal 指令在入口四类分流，
    // 状态/清除/两门拒绝走 goalNotice 本地回显——零模型调用、不入 m_messages/历史、
    // 不置 m_running（仿 error 气泡先例，port ② 裁决）；Set 形态引擎内部已 setGoal
    // （tokensAtStart=totalTokens 快照——任务书要求 estimatedContextTokens 现读，引擎
    // parseInput 无该注入口且引擎零改动红线，缺口已登记回报），宿主只把消息本体换成
    // 条件继续既有回合链（lcc：condition 即 prompt，UserPromptSubmit/历史入账照常）。
    // None（绝大多数输入）短路落原路径，逐字节等价红线不变
    // /help：本地回显命令清单，零模型调用、不进 m_messages/history.json（同 goalNotice 口径，
    // 这是它比「问模型你能干啥」省 token 的全部来源——后者那轮开销按后续每轮重发）。
    // 判定放在 goal 分流**之前**：两者互斥（/help 不是 goal 的别名），顺序无耦合，
    // 放前面让 GoalManager 的四类 Kind 完全不受本批影响（回归面为零）。
    // 带参形态（/help xxx）同样回显全清单：用户敲 /help 就是想看命令表，参数当噪音忽略，
    // 比「发给模型解释」省一整轮；`/helpfoo` 不命中（hasArgument 要求命令后紧跟空白）。
    const QString trimmed = userMessage.trimmed();
    // 用户自定义斜杠命令：以 '/' 开头的输入先重扫 commands 目录（轻量：目录不存在即返回），
    // 令用户新增/修改 .md 后无需重启即刻生效；非 '/' 输入零额外 IO。
    if (trimmed.startsWith(QLatin1Char('/')))
        scanCommands();
    if (SlashCommands::isBare(trimmed, SlashCommands::help())
        || SlashCommands::hasArgument(trimmed, SlashCommands::help()))
    {
        emit commandNotice(SlashCommands::renderHelp(
            CustomCommands::renderHelpSection(m_commands)));
        return;
    }
    // /version：同 goalNotice/help 的本地回显口径（零模型调用、不进 m_messages/history.json）。
    // 版本串取 QCoreApplication::applicationVersion()——与设置页版本行（SettingsPage.cpp:750）、
    // 侧栏页脚（SessionSidebar.cpp:468）同一个运行时值，即 CMake project VERSION 单源派生的
    // LITE_VERSION 宏（App.cpp setApplicationVersion 注入）。本处不得写死版本字面量。
    // 带参形态（/version xxx）同样只回显版本：用户敲它就是要看版本，参数无意义可比。
    if (SlashCommands::isBare(trimmed, SlashCommands::version())
        || SlashCommands::hasArgument(trimmed, SlashCommands::version()))
    {
        emit commandNotice(SlashCommands::renderVersion(
            QCoreApplication::applicationVersion()));
        return;
    }
    // /about：与 /help /version 同族的零模型本地回显（不进 m_messages/history.json）。
    // 版本串同样只经参数流入（版本号单源，见 SlashCommands.h 的 renderVersion 注释），
    // 本处不得写死版本字面量。带参形态（/about xxx）忽略参数只回显简介——与 /version 同理。
    if (SlashCommands::isBare(trimmed, SlashCommands::about())
        || SlashCommands::hasArgument(trimmed, SlashCommands::about()))
    {
        emit commandNotice(SlashCommands::renderAbout(
            QCoreApplication::applicationVersion()));
        return;
    }

    // /clear：清空当前会话消息的**请求**（与 /help /version /about 同族的零模型本地
    // 命令：不进 m_messages/history.json、不置 m_running）。确认交互在 UI 层——清空
    // 不可恢复，AgentLoop 只发 sessionClearRequested，ChatSessionPage 弹 FluMessageBox
    // （删除会话同款）确认后才调 clearSession()；拒绝则什么都不发生。带参形态
    // （/clear xxx）同 /help 口径：参数当噪音忽略。
    if (SlashCommands::isBare(trimmed, SlashCommands::clear())
        || SlashCommands::hasArgument(trimmed, SlashCommands::clear()))
    {
        emit sessionClearRequested();
        return;
    }

    // /compact：用户主动压缩整段上下文。与前两条**不是同一种命令**——/help /version 是零模型
    // 调用的纯本地回显，而压缩必须调一次模型做摘要（`compactHistoryAsync`），它花一次摘要换掉
    // 后续每轮重发的历史，净省但要花钱，故 /help 清单里把这件事写明了。
    // 位置有两条硬约束：① 必须在上面的 m_running 卫兵之后——回合进行中改写历史会让在途请求
    // 与批尾回填互相踩，卫兵已经把这种情况挡成「仍在运行中」，本分支不必重复设防；
    // ② 必须在 m_goal.parseInput 之前——/compact 不是 goal 的别名，两者互斥无耦合，
    // 放前面让 GoalManager 的四类 Kind 完全不受本批影响（与 /help /version 同型纪律）。
    // 带参形态 `/compact <焦点>`：参数交作摘要的 "Current user request"，让用户能指定
    // 「压缩时保住什么」（如「保留所有文件路径」）；裸形态回落上一轮的真实请求。
    if (SlashCommands::isBare(trimmed, SlashCommands::compact())) {
        compactNow(QString());
        return;
    }
    if (SlashCommands::hasArgument(trimmed, SlashCommands::compact())) {
        compactNow(SlashCommands::argumentOf(trimmed, SlashCommands::compact()));
        return;
    }

    // 用户自定义命令（<configRoot>/.lite-harness/commands/*.md）：命中则把模板展开成一条
    // 普通 user 消息继续既有回合链（不早退——命令的产物就是发给模型的一段话）。
    // 位置：内置命令之后、goal 分流之前——保留名已在扫描期挡掉，与 /goal 无耦合；
    // 展开结果不再二次判命令（防模板正文以 '/' 开头被当命令递归）。
    if (tryExpandUserCommand(trimmed, &userMessage))
    {
        // userMessage 已被替换为展开后的模板文本，落历史/送模型都是它
    }

    const GoalManager::GoalInput goalInput = m_goal.parseInput(userMessage);
    switch (goalInput.kind)
    {
    case GoalManager::GoalInput::Kind::Status:
    case GoalManager::GoalInput::Kind::Cleared:
        emit goalNotice(goalInput.text);
        return;
    case GoalManager::GoalInput::Kind::Error:
        emit goalNotice(goalInput.error);
        return;
    case GoalManager::GoalInput::Kind::Set:
        userMessage = goalInput.text;
        // /goal 把消息本体换成条件继续回合，附图无处安放（goal 条件段是文本判据）。
        // 必须**说出来**：静默丢图会让用户以为评估器看到了那张图。
        if (!images.isEmpty())
            emit goalNotice(tr("已忽略 %1 张附图（/goal 只取文本条件）").arg(images.size()));
        break;
    case GoalManager::GoalInput::Kind::None:
        break;
    }

    setRunning(true); // 【红线】同步置位，先于本函数一切异步发起（见下方 P1 契约注释）
    // 用户发言 = 恢复团队门铃消费（stop() 的抑制只覆盖「停止后到下一次发言」这段窗口）
    m_teamWakeSuppressed = false;
    m_toolIterations = 0;
    // 会话回合数入账（底部状态条「第 N 轮」）：本行位于 goal 四类分流之后，故 /goal 状态/
    // 清除/拒绝三种零模型回显**不**计数——它们没开回合（见 run() 头部 goal 注释）。
    // cron / 团队事件 / 后台唤醒同走 run()，一并计入：口径是「引擎开了几个回合」，
    // 不是「用户敲了几次回车」，UI tooltip 必须把这句写出来（见 ChatStatusStrip.cpp）
    ++m_userTurns;
    // 轮次上限入口快照（第十二轮）：每回合读一次设置值，本回合内所有判定与报错文案
    // 统一用 m_maxToolIterations——与压缩上限 prepareAsync 入口单取同型纪律，
    // 防回合进行中设置页改值造成同一回合前半/后半用不同上限的撕裂
    m_maxToolIterations = AgentConst::maxToolIterationsValue();
    // lcc s05：rounds_since_todo 为 loop() 的局部变量——每轮用户提问（run）从零起步
    m_roundsSinceTodo = 0;
    // lcc s08：compact_requested / reactive_retries 同为 loop() 局部——每轮用户提问归零；
    // active_request 记录本轮请求原文，供摘要消息 "Current user request" 字段使用
    m_compactRequested = false;
    m_reactiveRetries = 0;
    // lcc s15 af26862：RecoveryState 为 loop() 局部、per-用户回合生命周期——换模粘滞/
    // 升档旗标/续打计数都在回合入口从零起步（lcc 原版另有 maxRecoveryRetries=2 常量字段，
    // lite 不入成员、直接取 AgentConst::kMaxRecoveryRetries，登记形态差异）
    m_recoveryCurrentModel.clear();
    m_maxTokensEscalated = false;
    m_recoveryCount = 0;
    // lcc s17 goal：begin_query 按「一个查询」复位连续 block 计数（lcc _run_turn 入口同位）：
    // 覆盖用户/bg/cron/wake 全部唤醒开回合；须在 goal 分流之后（Set 路径本回合 block 计数
    // 从零起步，与 lcc 每查询语义一致）
    m_goal.beginQuery();
    // lcc s15 af26862：异步回合锁存——空闲交付（cron/team/bg 唤醒）在 emit 前放好的瞬态
    // 标志在此消费；用户输入回合恒为 false（交互式审批可用）
    m_asyncTurn = m_pendingAsyncTurn;
    m_pendingAsyncTurn = false;
    m_activeRequest = userMessage;

    // UserPromptSubmit 钩子（lcc s04）：用户消息入历史前触发
    // （内置 context_inject 打印当前工作目录；返回值在 lcc 中亦被忽略）
    triggerUserPromptSubmitHooks(userMessage);

    // 追加用户消息到会话历史（lcc s15 af26862：bg 唤醒回合传空文本——对照 lcc :409-411
    // bg 分支空 prompt 不注入 user 消息；空 user 消息会污染历史与记忆沉淀，判空跳过
    // append、其余流程照跑。圈顶 injectBackgroundResults 此刻末条非 user → 走新增
    // user 消息分支，收割通知天然承载本回合的用户侧内容）
    if (!userMessage.isEmpty() || !images.isEmpty())
    {
        // s18.6 附件先落盘再入历史：历史里只留 `lh-attach://<名>` 引用，base64 永不进
        // history.json（那张文件每工具批全量重写）也永不进 token 账。
        // 无附件时 stageAttachments 返回空表 → MessageContent 落回**纯串**，
        // 于是零图片会话的 history.json 与 payload 与改造前逐字节相同。
        const QStringList attachments = stageAttachments(images);
        QJsonObject userMessageObj;
        userMessageObj[QStringLiteral("role")] = QStringLiteral("user");
        userMessageObj[QStringLiteral("content")] =
            MessageContent::fromTextAndImages(userMessage, attachments);
        m_messages.append(userMessageObj);
    }

    // 后台任务收割注入（lcc s11 inject_background_results 挂载点一）：此刻末条即刚追加的
    // user 消息 → 通知并入其 content 尾部（lcc 末条 user 合并语义）；无通知不动作
    injectBackgroundResults();

    // s13 P3 团队事件收割注入（挂载点一，lcc inject_team_events 同型）：Lead 邮箱在
    // GUI 模型下的自然唤醒点即用户开新回合——事件并入刚追加的 user 消息尾部或新增
    // user 消息；空批不动作（lcc wait_for_cli_event stdin 唤醒轮的偏差登记见 AgentLoopTeam.cpp 头注释）
    injectTeamEvents();

    // 记忆召回（lcc s09 loop.py :71-72：每轮提问在 while 前 load_memories；规格修1 有意
    // 偏离：召回结果不再重建 system——快照进注入块 m_contextInjection，由 doStartChatRequest
    // 追加 payload 尾部，messages[0] 全会话字节恒定保前缀缓存；空存储时选择段短路，
    // 零 LLM 调用）。mid(1) 排除 system，与 lcc 会话主体语义对齐。异步化 P1（设计文档 §2.1）：
    // 召回链改走 AsyncRequest，下方续延是唯一发起路径；断网/超时/配置缺失在 MemoryManager
    // 内部统一降级为关键词兜底或空注入（§3.2 契约：done 恒收到可用文本），照常开聊、不抛不卡。
    // 【红线契约 §6-1】m_running=true 必须保持同步置于本函数任何异步发起之前（位置见
    // 函数头部，不得移动或延迟）：tryDeliverCron 同栈直连 scheduledUserMessage 后回读
    // m_running 判定接管成败，依赖 run() 返回前标志已置位——召回飞行中不算回合结束。
    // 召回飞行中 m_running 恒为 true，cron 的 !m_running 卫兵此窗口拒发交付（到期批次
    // 留队待下个空闲 tick 重投，at-least-once 语义不变——此为期望行为）。
    // 落槽纪律（第十一轮 F2，与本文件压缩挂接点同款条件落槽范式）：条件写入 `if (req)`——
    // 记忆为空/无查询文本时 loadMemoriesAsync 栈内同步调 done 并返回 nullptr，
    // 续延链可能在栈内经 startChatRequest→压缩触发把在途句柄写入 m_sideRequest，
    // 外层无条件落槽会用 nullptr 覆盖它，令 stop() 失去 cancel 手柄（F2 缺陷链）。
    // 挂起路径的 done 必在后续事件循环交付（AsyncRequest 永不回调同步触发），无竞态
    auto *req = m_memory.loadMemoriesAsync(
        m_messages.mid(1), this, [this](const QString &recalled) {
            // 卫兵（平移自同步时代"召回返回后复验 m_running"模式，§6-7）：stop() 已
            // cancel 本请求、done 正常永不触发，此处为防御复验，勿当作主防线删除
            if (!m_running)
                return;
            // 修1：召回结果快照进注入块（回合内字节恒定），不再重写 system [0]；
            // 目录读盘即时取（MEMORY.md 沉淀会全量重写索引，注入块每回合自然取新值）
            m_contextInjection = buildContextInjection(m_memory.readMemoryIndex(), recalled);
            // 快照历史并发起流式请求（事件驱动，不创建工作线程）
            const QJsonArray messagesJson = AgentLoopDetail::snapshotMessages(m_messages);
            startChatRequest(messagesJson);
        });
    if (req)
        m_sideRequest = req;
}

void AgentLoop::stop()
{
    if (!m_running)
        return;

    // lcc s12：停止按钮不杀 cron 运行时——调度器存续仅令交付暂停于 m_running 卫兵，
    // 空闲后队列自动续投（若在此停掉调度，stop 一次即永久停摆，durable 任务跨会话失效）

    // lcc s06 R1：task 子代理在跑则先级联取消并合成 "(cancelled)" 配对回填。
    // 串行队列下"宿主待裁决"与"子代理运行中"互斥，随后的待决权限分支自然空转
    cancelSubAgent();

    // s16：workflow 在跑则先收口（requestCancel + 在途 runner 请求 cancel + "(stopped)" 配对
    // 直写历史，仿 cancelSubAgent 纪律；lcc 无停止路径=lite 新增路，登记偏差）。
    // 串行队列下与子代理/待决权限互斥，置于其后同段空转安全
    cancelActiveWorkflow();

    // an in-flight web_fetch is settled here for the same reason as the workflow above
    // (pair the pending tool_use with "(stopped)", zero emit). Serial queue means it cannot
    // overlap the sub-agent or pending-permission branches below, so this order is safe.
    cancelActiveWebFetch();

    // an in-flight web_search settles the same way, immediately after its sibling.
    cancelActiveWebSearch();

    // s18.9：MCP 在途 connect/call 在此收口（丢回调 + 杀进程 + 待决 tool_use 配 "(stopped)"
    // 直写历史）。全路径零 emit，仿 cancelActiveWebFetch / cancelActiveWorkflow 纪律。
    cancelActiveMcp();

    // s17：goal 评估器在途则先收口（挂起终局弃置——门不产生 tool_use，无配对问题；
    // stop 自身终局序列照常收口本回合）。全路径零 emit，仿 cancelActiveWorkflow 纪律
    cancelActiveGoal();

    // 待决权限询问：视为 deny，直接回填历史保持 tool_use/tool_result 配对完整
    //（OpenAI 协议要求每个 tool_call 必有对应 tool 消息；不经 onToolFinished 以免续跑队列或发展示信号）
    if (m_awaitingPermission)
    {
        m_messages.append(AgentLoopDetail::makeToolResult(
            m_pendingPermissionCall.value(QStringLiteral("id")).toString(),
            QStringLiteral("Permission denied")));
        m_pendingPermissionCall = QJsonObject();
        m_awaitingPermission = false;
    }

    // 半途工具批收口（第六轮审计 C2）：批执行中停止时，已完成的工具结果还压在
    // m_toolResultsReady、未执行的调用还在 m_pendingToolCalls，而带 tool_calls 的
    // assistant 消息已入历史——不补齐则 tool 配对断裂，closeEvent 后的 persistHistory
    // 会把坏历史落盘、下一回合收到上游 400。三步：flush 已完成结果 → 为剩余每条调用
    // 合成 "(stopped)" 结果（与 cancelSubAgent 的 "(cancelled)" 同纪律，直写历史、不经
    // onToolFinished——不发展示信号不续跑队列）→ 清空两队列。
    // 置于上两步之后：子代理/待决权限各自负责在途调用的收口，本段只兜"已完成未回填 +
    // 未开始"两类队列态；若 cancelSubAgent 已清空队列，本段自然空转
    for (const auto &value : m_toolResultsReady)
        m_messages.append(value.toObject());
    m_toolResultsReady = QJsonArray();
    for (const auto &value : m_pendingToolCalls)
    {
        m_messages.append(AgentLoopDetail::makeToolResult(
            value.toObject().value(QStringLiteral("id")).toString(),
            QStringLiteral("(stopped)")));
    }
    m_pendingToolCalls = QJsonArray();

    // 中断正在执行的 QProcess（其 finished 后 onToolFinished 因 m_running=false 不再继续）
    for (QProcess *p : m_activeProcesses)
    {
        if (p)
            p->kill();
    }
    m_activeProcesses.clear();

    // 主动取消当前流（cancel 内部设 done=true，后续信号不再处理）
    if (m_currentStream)
    {
        m_currentStream->cancel();
        m_currentStream->disconnect(this);
        m_currentStream->deleteLater();
        m_currentStream = nullptr;
    }

    // s13 队友收口（原 stop() 整段漏触队友侧，Gate 级缺陷）：此前只处置子代理/主流/侧链/
    // Lead 进程四类，队友的 LLM 流与 PowerShell 子进程在用户按停止后**继续跑**并写任务板、
    // 投邮箱——「停止」对用户不成立。三步：断队友在途回合流 → kill 队友在途 bash →
    // 清算 runtime。
    // runtime 走 blockSignals + cancel + deleteLater：blockSignals 断 finished→
    // onTeammateFinished 的自销重入（与 settleTeamOnExit 同口径），而**不可即时 delete**
    // （FIND-L 契约：本函数可从页面按钮/关窗守卫栈到达，未必独立于 runtime 回调栈）。
    // UI 终局无需在此 emit teammateSettled：本函数末尾 setRunning(false) 触发页面兜底扫
    // （ChatSessionPage.cpp:487-505），此刻名册已清空 → 所有活卡收口为 settled。
    for (auto it = m_teammateStreams.begin(); it != m_teammateStreams.end(); ++it)
    {
        if (QOpenAi::ChatStream *stream = it.value())
            stream->cancel();
    }
    m_teammateStreams.clear();
    for (QProcess *p : m_teammateProcesses)
    {
        if (p)
            p->kill();
    }
    m_teammateProcesses.clear();
    const QStringList liveTeammates = m_teammateRuntimes.keys();
    for (const QString &mateName : liveTeammates)
    {
        TeammateRuntime *runtime = m_teammateRuntimes.take(mateName);
        if (!runtime)
            continue;
        runtime->blockSignals(true);
        runtime->cancel();
        runtime->deleteLater();
    }
    // 门铃抑制：用户停止意图必须压过「Lead 空闲即收割邮箱自动开回合」，否则下一个 1s tick
    // 只要 lead 邮箱有信就同栈拉起新回合（tryDeliverTeamEvents），表现为「停了又自己跑起来」。
    // 下一次 run() 入口复位——用户发言即明确恢复意图
    m_teamWakeSuppressed = true;

    // 异步化 P1/P3（设计文档 §3.4/§6-7）：取消在途侧链请求（召回（P1）与三条压缩链——
    // prepare 全量段/批尾主动压缩/反应式压缩（P3）共用本槽，同槽异构故用 qobject_cast 而非
    // static_cast，转型空即无请求在途跳过）——cancel 后 done 永久静默：召回续延不再执行、
    // 压缩续延不回写历史/不落盘/不重发（P3 验证点：压缩中停止 → 历史不被替换）；
    // 请求已终态（回调已交付、deleteLater 未及处理）时 cancel 经 m_done 门闩天然无操作
    if (auto *side = qobject_cast<QOpenAi::AsyncRequest*>(m_sideRequest.data()))
        side->cancel();
    m_sideRequest = nullptr;

    // 记忆沉淀链不随 stop 取消（异步化 P2，设计文档 §6-7 语义分裂决策）：前链（召回）
    // 是"本回合还没开始"的门槛，停则回合作废；记忆链是 finished 之后的 fire-and-forget
    // 尾巴，与用户停止意图无关，且 consolidate 的快照-删-写段跨 LLM 等待之后仍需完整
    // 执行——cancel 落在写段之前只会白丢沉淀成果（尽力而为语义下无补偿路径）。故本函数
    // 对 m_memoryRequest 既不 cancel 也不清空（链在途则由 done/析构自行收口）

    // lcc 31a99d1：用户停止 = 回合失败终局——在途 cron 批回队待下个空闲 tick 重投
    m_cron.finalizeInFlightDelivery(false);

    // Gate③ MINOR-1：lcc loop.py:168-172 的 finally 覆盖 KeyboardInterrupt 分支——
    // 用户停止同样必须退租（Lead 已完成任务的租约清算不因中断残留），只释放不注入
    // （停止后无续跑回合，事件欠账留待下一自然回合/门铃唤醒收割）。幂等安全。
    settleLeadLease();

    setRunning(false);
    persistHistory(); // 用户停止终局落盘（已累积历史不丢）
    emit error(tr("已停止。"));
}

// ---- 上下文 token 计量（规格修4：usage 锚定 + 增量估算，UI 与压缩触发共用单源）----

// 采纳一次 usage.prompt_tokens 为锚（契约 C-2：ChatStream 成功路径、messageFinished 之前发）。
// prompt_tokens 缺失/非正（部分兼容端点不回 usage）一律忽略，保持旧锚或本地兜底路径。
// 锚口径 = 发送点 payload 全量（system + 历史 + tools schema + 注入块）的服务端真值；
// 故 anchorCount/anchorInjection 均取发送点快照，与当前 m_messages/m_contextInjection 对齐。
void AgentLoop::adoptUsageAnchor(const QJsonObject &usage)
{
    // 消耗累计先走：它与「锚能不能落」是两件事——锚还要求发送点快照自洽（见下方
    // estimatedContextTokens 的锚有效性判据），而消耗是既成事实，只要 usage 本身有效就该记账。
    // 判据单源 UsageTokens::fromUsage（prompt_tokens>0），与本函数第一道门同一条。
    const UsageTokens::Snapshot snapshot = UsageTokens::fromUsage(usage);
    m_usageTotals.add(snapshot);
    // 会话每日 token 消耗落账（新会话页热力图数据源）：与 Totals 同一份 snapshot，
    // 同判据（invalid 不落地）；卫兵与 persistHistory 对齐（无 dataId 不落账）。
    appendActivityLedger(snapshot);

    const qint64 promptTokens = qint64(usage.value(QStringLiteral("prompt_tokens")).toDouble());
    if (promptTokens <= 0)
        return;
    m_tokenAnchor = promptTokens;
    m_tokenAnchorCount = m_lastSendHistoryCount;
    m_anchorInjectionTokens = m_lastSendInjectionTokens;
    m_historyRewrittenSinceAnchor = false;
}

// 当前上下文 token 估算（锚定 + 增量外推）：
// - 锚有效（已采纳 usage、锚后未压缩/恢复改写历史、锚计数不超过当前条数）：
//   锚真值 + 其后新增消息逐条估算 + 注入块变化量（当前注入 - 锚时注入，契约 C-6）。
//   注意锚路径不再计 overhead——prompt_tokens 已含 system/tools/注入的发送点真值；
//   增量与锚值同为 token 口径（AgentConst::estimateTokens），混合口径误差有界，
//   下一次 usage 回读自然自校正（§9.7 已知项：todo reminder/后台注入尾拼接不计入；
//   锚后 tools schema 变化——如 connect_mcp 新接入——同样不做差量修正，只有注入块
//   有差量项；两者均轻微低估有界，方向压缩略滞后，reactive-400 兜底）。
// - 锚失效（首回合未回读/压缩/恢复/setWorkDir/换目录）：本地全量估算 =
//   CompactManager::estimateTokens(m_messages)（含 system[0]）+ tools schema + 注入块。
//   此为修 B4 的关键：旧字符口径触发漏计 system 与全量 tools schema（当时 18 工具，s13 起 25），本兜底一并计入。
//   schema 项经 toolsSchemaTokens() 单源（静态缓存 + 动态 mcp__ 现估，MCP 接入后不漏计）。
qsizetype AgentLoop::estimatedContextTokens() const
{
    const qsizetype injectionTokens = AgentConst::estimateTokens(m_contextInjection);
    if (m_tokenAnchor > 0 && !m_historyRewrittenSinceAnchor
        && m_tokenAnchorCount <= m_messages.size()) {
        qsizetype delta = 0;
        for (qsizetype i = m_tokenAnchorCount; i < m_messages.size(); ++i) {
            // s18.6：改调会话体计量单源 CompactTokens::messageTokens，不再就地重抄那条公式。
            // 无图时两式逐值相同（本行行为零变化），但图片定值成本项只活在单源里——
            // 抄一份就等于让锚后带图消息对占用条与压缩闸门同时隐身。
            delta += CompactTokens::messageTokens(m_messages.at(i));
        }
        return qMax<qsizetype>(0, static_cast<qsizetype>(m_tokenAnchor) + delta
                                    + injectionTokens - m_anchorInjectionTokens);
    }
    return CompactManager::estimateTokens(m_messages) + toolsSchemaTokens() + injectionTokens;
}

// 五分区明细（口径见 AgentLoop.h ContextBreakdown 注释）：全部现取既有单源，不做第二种估算。
// system[0] 单独按字符串内容估（历史首位是纯文本 system，无图片形态）；消息段做减法
// （全量 − system[0]）；其他段做减法（注入块 − 技能目录）——减法两侧同源，加总与总估算恒等。
AgentLoop::ContextBreakdown AgentLoop::contextBreakdown() const
{
    ContextBreakdown bd;
    if (!m_messages.isEmpty()) {
        const QJsonValue systemContent = m_messages.at(0).value(QStringLiteral("content"));
        bd.systemTokens = AgentConst::estimateTokens(
            systemContent.isString() ? systemContent.toString() : QString());
    }
    bd.toolsTokens = toolsSchemaTokens();
    bd.skillsTokens = AgentConst::estimateTokens(skillsCatalog());
    bd.skillCount = m_skills.size();
    const qsizetype historyTokens = CompactManager::estimateTokens(m_messages);
    bd.messagesTokens = qMax<qsizetype>(0, historyTokens - bd.systemTokens);
    bd.otherTokens = qMax<qsizetype>(0, AgentConst::estimateTokens(m_contextInjection) - bd.skillsTokens);
    bd.totalTokens = estimatedContextTokens();
    return bd;
}

// tools schema 总估算单源：静态 27 工具字节恒定 → 惰性缓存（mutable 承既有取舍）；
// 动态 mcp__ 工具随 assemble 快照变化 → 每次现估不入缓存（空注册表时为空数组，
// QJsonDocument 空数组序列化估算为 0 量级，兜底路径低频不构成成本）。此前兜底与
// overhead 只计静态项，MCP 接入后锚失效窗口会低估 overhead——本口补齐该缺口。
qsizetype AgentLoop::toolsSchemaTokens() const
{
    if (m_toolsSchemaTokens == 0) {
        m_toolsSchemaTokens = AgentConst::estimateTokens(QString::fromUtf8(
            QJsonDocument(createToolsDefinition()).toJson(QJsonDocument::Compact)));
    }
    qsizetype tokens = m_toolsSchemaTokens;
    const QJsonArray &dynamic = m_mcp.dynamicTools();
    if (!dynamic.isEmpty()) {
        tokens += AgentConst::estimateTokens(QString::fromUtf8(
            QJsonDocument(dynamic).toJson(QJsonDocument::Compact)));
    }
    return tokens;
}

// 非会话开销（prepareAsync 拆分 conversationTokens 用，契约 C-1/C-6）：system[0] + tools
// schema + 注入块。注意与 estimatedContextTokens 的锚路径混用时仅用于减法拆口径，
// 误差同上（有界、下次 usage 自校正）。
qsizetype AgentLoop::contextOverheadTokens() const
{
    qsizetype tokens = 0;
    if (!m_messages.isEmpty()) {
        tokens += AgentConst::estimateTokens(QString::fromUtf8(
            QJsonDocument(m_messages.at(0)).toJson(QJsonDocument::Compact)));
    }
    tokens += toolsSchemaTokens();
    tokens += AgentConst::estimateTokens(m_contextInjection);
    return tokens;
}


// s17 P1 观测面三台账变更边沿广播（updateTeamRosterBroadcast 先例的三本账扩展版）：
// 1s tick 搭车、Compact JSON 签名比对、无变不 emit——零新 QTimer、无变化不刷屏。
// 载荷直接带快照出信号（仿 todoUpdated「事件即数据」形态），页面只转推侧栏、不回拉引擎。
void AgentLoop::updateSidebarLedgerBroadcasts()
{
    const QJsonArray bg = m_backgroundTasks.ledgerSnapshot();
    const QString bgSig = QString::fromUtf8(
        QJsonDocument(bg).toJson(QJsonDocument::Compact));
    if (bgSig != m_bgLedgerSignature) {
        m_bgLedgerSignature = bgSig;
        emit backgroundTasksChanged(bg);
    }

    const QJsonArray crons = m_cron.ledgerSnapshot();
    const QString cronSig = QString::fromUtf8(
        QJsonDocument(crons).toJson(QJsonDocument::Compact));
    if (cronSig != m_cronLedgerSignature) {
        m_cronLedgerSignature = cronSig;
        emit cronJobsChanged(crons);
    }

    const QJsonObject goal = goalStateSnapshot();
    const QString goalSig = QString::fromUtf8(
        QJsonDocument(goal).toJson(QJsonDocument::Compact));
    if (goalSig != m_goalStateSignature) {
        m_goalStateSignature = goalSig;
        emit goalStateChanged(goal);
    }
}
