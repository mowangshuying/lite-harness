#pragma once

#include "BasePage.h"
#include "ImageAttach.h" // s18.6 图片输入批：待发图片清单进本页 API 面
#include "MessageBubbleWidget.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QPointer>
#include <QVector>
#include <memory>

class FluVScrollView;
class ChatMsgEdit;
class AgentLoop;
class PermissionCard;
class WorkDirPathBar;
class SessionSidebar;
class ChatStatusStrip;
class QToolButton;
class QHBoxLayout;
class QTimer;
class QPixmap;

// P1-9 非阻塞通知条的三档语义（本页自有枚举，刻意不暴露 FluentUI 的 FluInfoBarSeverity
// 到头文件——页面 API 面只说「这是什么级别」，取色/图标由 .cpp 单点映射到 FluentUI 控件）。
// Info＝状态变更告知（换模型等）；Warning＝进行中且会自愈（退避重试）；
// Error＝终局失败（需用户看见但不打断，气泡仍留痕）。
enum class NoticeLevel { Info, Warning, Error };

class ChatSessionPage : public BasePage
{
    Q_OBJECT
public:
    // sessionDataId：会话数据目录短 ID，透传给内部 AgentLoop 实现持久化数据按会话隔离
    // （空则回退全局 .lite-harness）；须经构造注入，先于 AgentLoop 体内首次 durable 装载定值。
    // workDir：会话工作目录，透传给 AgentLoop（空则回落 QDir::currentPath()）；同样须经构造注入，
    // 令会话数据根/技能/进程 cwd 随所选目录解析，先于体内首次 durable 装载定值。
    explicit ChatSessionPage(const QString &sessionDataId = QString(), const QString &workDir = QString(),
                             QWidget *parent = nullptr);

    // 返回新建的气泡：s18.6 带图消息要在建泡之后追加图片段，而「取列表末位」这种找法
    // 会被布局里的 stretch/非气泡件打断。改返回值对既有十余个忽略返回的调用点零影响。
    // asMarkdown=false：气泡按纯文本渲染，保留串里的每一个 \n。只给本地回显用
    // （/help 清单、/goal 状态、/version）——那些是程序生成的分行文本，不是模型写的
    // markdown，过解析器会把软换行折叠成空格、还会把用户目标条件里的 * _ ` 当语法吃掉。
    // 默认 true，模型回复与 `*Error:*` 那类刻意加粗的通知行为不变。
    MessageBubbleWidget *addMessage(MessageBubbleWidget::Role role, const QString &content,
                                    bool asMarkdown = true);
    // s18.6 图片输入批：带图用户消息的呈现口。传**已解好的缩略图**而不是字节/附件名——
    // 活发路径手里只有内存里的字节（文件要等 AgentLoop 落盘），回放路径手里只有盘上的文件，
    // 两条路在「画什么」这一层汇合，气泡就不必知道字节从哪来、也不必替 UI 持有 4MB 原图。
    void addMessageWithImages(MessageBubbleWidget::Role role, const QString &content,
                              const QList<QPixmap> &thumbnails, int intendedCount);
    void startConversation(const QString &text,
                           const QList<ImageAttach::Pending> &images = {});
    // 宿主注入初始模型（同步输入区下拉与 AgentLoop；需在 startConversation 前调用使首轮即用该模型）
    void setModel(const QString &model);
    // 宿主回传会话标题（右键重命名 / 启动恢复读 index 条目）：更新本页标题单源并推给右侧信息面板，
    // 使导航子项、会话索引（config.json 键 app/sessions）、会话页面板三处同源一致；空串由面板回退占位「新会话」。
    void setSessionTitle(const QString &title);
    // 立即滚到底（不节流）：一次性路径专用——用户发送/新气泡、历史回放收尾、回底钮点击，
    // 以及外部宿主调用。同时清除「用户上翻离开」旗并恢复跟随。
    // 流式高频路径请改走 requestScrollToBottom()（合并窗口 + 跟随抑制）
    void scrollToBottom();
    // 键盘可达：宿主 Ctrl+L / 回合终局把焦点交还本页输入框
    void focusInput();    // 惰性恢复（评审 C1）：启动路径只建占位页，此处置挂起旗，
    // 首次 showEvent 消费后才 restoreFromDisk——数百气泡不再随主窗口同栈重建
    void scheduleRestoreFromDisk();
    // 从磁盘恢复后重放历史到会话流：按 wire 消息重建气泡，assistant 段用流式气泡
    // （正文 + 工具折叠块）镜像实时链路；messages 应为已剔除 system 的会话主体。
    // 长会话分帧（两档）：≤kReplaySyncMax 条同步一次、与改造前逐字节等价；超过则每帧
    // kReplayChunkSize 条、帧间 singleShot(0) 让出事件循环（零线程）——改造前 530 条同步
    // 回放 = 1.6s UI 冻结（台账 12-15 实测 ~3ms/条），分帧后首帧 ~15ms 即可见、全程可
    // 滚动/切页/关窗，总时长略增换不冻结。回放期禁用输入（审计点名的竞态面：中途发消息
    // 会把新泡插到未回放消息之前、/clear 等命令同走输入框），末帧恢复
    void replayHistory(const QVector<QJsonObject> &messages);
    // 分帧回放状态机三件：单条处理（原同步循环体逐字搬入）/ 续帧（帧末恢复重绘 + 让出）
    // / 末帧结算（收束尾泡 + m_replaying 落地 + 唯一一次贴底 + 恢复输入 + 模型/侧栏/上下文三步）
    struct ReplayCursor; // 嵌套类型先声明后用（完整定义在下方方法声明之后）
    void replayOneMessage(const std::shared_ptr<ReplayCursor> &cursor);
    void replayNextChunk(std::shared_ptr<ReplayCursor> cursor);
    void finishReplay();
    // 分帧回放的跨帧状态（原同步循环的局部量提升：队列与游标 + tool_call 配对表跨帧累积）
    struct ReplayCursor
    {
        QVector<QJsonObject> messages;
        int index = 0;
        QHash<QString, QPair<QString, QString>> pendingToolCalls; // tool_call_id -> {工具名, 参数 JSON 串}
    };
    // 从会话数据根/history.json 恢复：交 AgentLoop 载入内存历史后重放 UI；模型下拉/侧栏/
    // 上下文占用三步的同步在末帧结算（finishReplay）——分帧期间同步旧值无意义
    void restoreFromDisk();

    // 会话标识/运行态/数据根转发（宿主 LiteHarness 据此定位 index 条目、删除前收尾运行中的循环、
    // 删除时连同会话磁盘数据目录一并清理）
    QString sessionDataId() const;
    QString sessionDataRoot() const;
    bool isRunning() const;
    void stop();

signals:
    // 导航徽章联动（评审 B3）：回合运行态广播给宿主，用于会话子项标题前缀 ●/✓
    void navRunningChanged(bool running);
    // 会话每日 token 消耗账本变更（新会话页热力图数据源，见 ActivityLedger.h）：
    // 转发 AgentLoop::activitySessionChanged 给宿主 LiteHarness，宿主据此重读本会话
    // daily.json 更新缓存并推给 NewChatPage 的 ContributionHeatmap。
    void activitySessionChanged(const QString &dataId);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    // 滚轮上翻=用户主动离开底部（抑制流式跟随）；滚回近底=恢复跟随
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // 构造拆分（纯搬移不改行为）：主布局/滚动区/底部输入组（工作目录条 + ChatMsgEdit +
    // 其下的 ChatStatusStrip 状态条）的创建摆位
    void buildLayout();
    // noqss 对齐批：空态引导卡配色收口（两段文字 palette 字色 + 代码字号——经 UiScale
    // 启动快照缩放；面板底/边框由 HintPanel::paintEvent 按主题现取）。
    // followTheme 首刷与 themeChanged 重放各调一次
    void applyHintTheme();
    // P1-9 通知条：FluInfoBarMgr 挂在 window() 上的非阻塞浮层，到时自动淡出并自毁
    // （淡出末尾 closeRequested → removeInfoBar + deleteLater），本页不持句柄、也就没有
    // 收口函数。autoDismissMs 直传 Mgr 的 disappearDuration（ms）；<=0 时
    // FluInfoBar::disappear() 早退、条常驻到用户点 X——四类提示均已给定时长，不用该形态，
    // 故不留默认值，强制每个调用点显式表态。
    void showNotice(NoticeLevel level, const QString &title, const QString &message,
                    int autoDismissMs);
    // 本地回显气泡（goalNotice 与 commandNotice **共用**同一个槽）：与上面的 showNotice 是两回事
    // ——那条是 FluInfoBarMgr 浮动横幅、本页不持句柄；本条落会话时间线的临时助手气泡。
    // 抽成方法而非在两个 connect 里各写一份，守的是 isRunning() 两形态那段：
    // false=零模型回显形（先 deleteLater 移除「处理中…」占位、禁 finishStreaming），
    // true=终局回显形（不碰真回复气泡，否则 finished 兜底把回复发双份）。
    void showLocalNotice(const QString &text);
    // P1-9 空态引导：消息列里除引导件本身外没有任何内容时显示，任何内容入列即永久收起
    // （气泡一旦产生就不会再全部消失——goalNotice 路径删的是占位泡，同批必有用户气泡），
    // 故用「首次入列即 hide」的 O(1) 口径，不在每次 addMessage 上扫全列（那是 O(n2)）
    void dismissEmptyHint();
    // /clear 确认流：sessionClearRequested（AgentLoop 只发请求不弹窗）→ 本槽弹 FluMessageBox
    // （删除会话同款骨架），确认才调 m_agentLoop->clearSession() 并清 UI 消息流与快照基线
    void confirmClearSession();
    // 清空消息流全部气泡与流式引用（confirmClearSession 专用）：takeAt 循环逐个删控件
    // （SessionSidebar::setTodos 清行同款手法），空态引导保留并重新显示、todo 快照基线重置
    void clearMessageStream();
    // 构造拆分（纯搬移不改行为）：AgentLoop 全部输出信号到 UI 的接线（finished/error/delta/工具/权限/任务/定时）
    void wireAgent();
    // 收口残留待决权限：后端 resolvePermission(false) 放行队列 + 旧卡落"已拒绝"留痕。
    // error 链与运行中 sendMessage 拒绝分支共用同一 staleCard 约定（见定义处注释）
    void dismissPendingPermission();
    void startAssistantStream(const QString &userText,
                              const QList<ImageAttach::Pending> &images = {});
    // s18.6 缩略图两入口：活发用内存字节现解、回放用附件名从会话附件目录读。
    // 解不出（如发布包缺 qwebp）→ 该张不进清单，气泡只画文本——**少画一张图不能让整条消息消失**。
    QList<QPixmap> thumbnailsFromPending(const QList<ImageAttach::Pending> &images) const;
    QList<QPixmap> thumbnailsFromNames(const QStringList &attachmentNames) const;
    // 重放辅助：收尾并清空当前流式气泡（无气泡则 no-op）
    void closeReplayBubble();
    // 侧栏显隐切换：写 config.json 键 sidebarVisible + 收起钮摆位 + 重钳消息列宽
    void setSidebarVisible(bool visible);
    // 重算并钳制消息列/输入组宽（min(800, 可用宽 − 侧栏可见时的占位)），resizeEvent 与侧栏切换共用
    void applyColumnWidth();
    // 上下文占用快照 → 底部状态条（AgentLoop::estimatedContextTokens 的 ≈token 锚定估算，
    // 分母 = AgentConst::contextTokenBudget()，即设置页声明的上下文上限本身
    // ——s17.9 起不再 ÷4，见规格修4 与 AgentConstants.h）
    void refreshContextUsage();
    // 侧栏模型名单点同步：一律喂下拉的 currentModel()（兜底后 ref），禁喂
    // m_agentLoop->model() 原始值——原始值可能是清单外 legacy 裸名，直喂会让侧栏
    // 显裸名、下拉显兜底项，两处显示口径分叉（判据内核在 SidebarModelSource.h，细节见台账）
    void syncSidebarModel();
    // s13 观测面：队友活卡按名收口（置终态 + 从活卡表除名，幂等——重复 settle no-op）
    void settleTeammateCard(const QString &teammateName, const QString &outcome);
    // 首条用户消息派生会话标题（抄宿主 LiteHarness 规则）并同步侧栏；已有标题则 no-op
    void maybeCaptureSessionTitle(const QString &userText);
    // 滚动合并入口（效率 P5）：流式高频/在途内容事件（每个 SSE delta 的思考与正文增量、
    // 工具起止与子代理进度行、权限卡、清单快照卡、记忆进度卡）改走此口——30ms singleShot
    // 窗口内多次请求只执行一次真实滚动，避免每条 delta 都对整个消息列做完整布局 pass
    // （scrollToBottom 内 vlayout->activate()）+ 滚动条写值。语义＝滚动始终最终贴底，流式中最多晚 30ms
    void requestScrollToBottom();
    // 终态强制结算：取消在途合并窗口并按跟随态结算（finished/error/记忆链收口/用户 stop 处调用），
    // 防止最后一个合并窗口迟到或残留导致停在半截
    void flushPendingScroll();
    // 流式跟随入口（评审 B1）：用户上翻离开底部时不拽回视野、只保持回底钮；
    // 合并窗口到期与终态 flush 均走此口（区别于强制贴底的公开 scrollToBottom）
    void followScrollToBottom();
    // 真实贴底动作（布局结算 + 滚动条写值），公开与跟随两条入口共用
    void doScrollToBottom();
    // 补一拍结算（本轮实测坑登记）：新件的 min/sizeHint 与滚动条 range 都在**下一轮事件
    // 循环**才落地——新件 addWidget 时是 hidden，QWidgetItem::minimumSize() 首行
    // isEmpty() 直接返回 (0,0)（实测 addWidget 后 item1min=0、totalMin=100，
    // processEvents 后 item1min=200、totalMin=315），range 也靠 activate() 末尾
    // updateGeometry() post 给 viewport 那一发才写。同栈贴底只能落到「插卡前的底部」。
    // doScrollToBottom 在同栈结算后挂一拍，由本槽把视野推到真底。
    void settleScrollDeferred();
    // 依当前滚动位置重算跟随态（近底=恢复跟随；离底=抑制自动滚动）
    void evaluateFollowState();
    // 回底钮显隐与摆位（滚动区视口底部居中，随 resize/侧栏切换重算）
    void updateJumpBottomBtn();

private:
    FluVScrollView *m_scrollView = nullptr;
    // 滚动合并定时器（效率 P5，singleShot 30ms；构造期创建，风格对齐 MessageBubbleWidget
    // 的 50ms 流式测量节流）：requestScrollToBottom 在窗口内首次请求时启动，到期执行一次
    // scrollToBottom；flushPendingScroll 在终态 stop 后立即执行。超时直连 followScrollToBottom，
    // 所有权随本页（QTimer parent=this），零所有权语义同其余子件
    QTimer *m_scrollCoalesceTimer = nullptr;
    // 补一拍结算定时器（singleShot 0 = 下一轮事件循环）：见 settleScrollDeferred 声明处
    QTimer *m_settleTimer = nullptr;
    QTimer *m_bubbleRemeasureTimer = nullptr; // 气泡重排防抖：拖动抑制，列宽稳定 150ms 后一次性终态重排
    // 消息列/输入组各自的居中行容器布局：列宽靠 maximumWidth 钳制，两侧留白由
    // 延帧重钳合并旗标：拖窗口时 resizeEvent 可达 30-60 次/秒，每发都排一次全列气泡重排；
    // 本旗标把同一轮事件循环内的多次请求并成一次（终态等价，applyColumnWidth 幂等）。
    // 注意它**不能**被改成「列宽未变就整个跳过」——同步调用跑在布局结算前、延帧那次才是终态，
    // 二者是「先猜后校」的配对，不是冗余。
    bool m_columnClampPending = false;
    // 气泡重测循环专用判据：本函数整体**不能**按列宽早退（上面那条"先猜后校"禁令管的是
    // 整个函数），但末尾那个 O(列内气泡数) 的重测循环可以——气泡可用宽只由
    // m_scrollView 的 maximumWidth（= columnWidth）决定，avail 变而 columnWidth 不变时
    // （窗口宽于 800 上限后继续变宽，只挪居中留白）重测结论必未变。-1 = 首帧必测。
    int m_lastClampWidth = -1;
    // applyColumnWidth 手动写入边距（水平 Ignored 行容器，断开窗口收缩棘轮）
    QHBoxLayout *m_scrollRowLayout = nullptr;
    QHBoxLayout *m_inputRowLayout = nullptr;
    QWidget *m_inputSection = nullptr;      // 底部同栏容器：只读工作目录条(上) + 输入框(下)，宽上限与 ChatMsgEdit 同为 800
    WorkDirPathBar *m_workDirBar = nullptr; // 只读工作目录条（省略/ToolTip 兜底细节见组件；配色见 ChatSessionPage.qss）
    ChatMsgEdit *m_inputEdit = nullptr;
    AgentLoop *m_agentLoop = nullptr;
    // QPointer：气泡若被异常销毁自动置空，
    // 与 m_permissionCard 同一初值纪律；流式槽位的显式清空语义保留（finishStreaming 不销毁气泡）
    QPointer<MessageBubbleWidget> m_currentBubble;
    // 记忆相位保留的气泡引用（异步化 P2，设计文档 §3.5a）：memoryPhaseStarted 时记下
    // 当前气泡、finished 处理中不清空槽位，供记忆结果卡（toolOutputReady "memory"）
    // 与 live 进度卡挂原时间线；memoryChainFinished 收尾定稿后释放。QPointer 纪律同
    // m_currentBubble（异常销毁自动置空）
    QPointer<MessageBubbleWidget> m_memoryBubble;
    QPointer<PermissionCard> m_permissionCard;        // 最近一张权限卡（裁决后化为留痕仍在流中；销毁自动置空）
    QJsonArray m_lastTodoSnapshot;                    // 最近一次已嵌快照的清单内容（全同更新去重防刷屏；空=尚未嵌过任何卡）
    // s13 观测面：队友名 → 活卡（活卡跨 Lead 回合存续，所有权随所挂气泡；QPointer
    // 自动跟销毁。三路终态（completed/exited/settled）+ 回合末名册兜底统一经
    // settleTeammateCard 除表收口，幂等）
    QHash<QString, QPointer<ToolBlock>> m_liveTeammateCards;

    SessionSidebar *m_sidebar = nullptr;   // 右侧信息面板（纯视图，本页单源接线；显隐偏好落 config.json sidebarVisible）
    ChatStatusStrip *m_statusStrip = nullptr; // 输入框下方状态条（轮步/消耗/速度三段文字；占用条+数字与状态灯在侧栏，见 SessionSidebar.h）
    // P1-9 通知条不再持有成员：改由 FluInfoBarMgr 建在 window() 上的自毁浮层，页面只发
    // 不追——无条句柄、无淡出定时器、无居中行容器、无「当前是不是重试条」状态位。
    // 条的淡出与摘除由 Mgr 经 closeRequested 一条链办完（removeInfoBar + deleteLater）。
    // 用户主动停止旗标：AgentLoop::stop() 的终局也走 error("已停止。")，若照原样点亮
    // 红色通知条，会把「我按了停止」报成「本轮失败」。置位/消费单点见 stop() 与 error 接线
    bool m_stopRequested = false;
    // P1-9 空态引导卡（消息列首个件）：空会话时给出输入/停止/侧栏三条用法锚点，
    // 任何内容入列即整块隐藏
    QWidget *m_emptyHint = nullptr;
    QToolButton *m_restoreBtn = nullptr;   // 侧栏收起后的浮动展开钮（页面右上角，手动摆位随 resize 跟随）
    QToolButton *m_jumpBottomBtn = nullptr; // 「回到底部」浮动钮（挂滚动区，上翻抑制跟随时出现）
    bool m_userScrolledAway = false;        // 用户主动上翻离开底部（流式跟随抑制位，回近底清除）
    bool m_restorePending = false;          // 惰性恢复挂起旗：scheduleRestoreFromDisk 置位、首次 showEvent 消费
    bool m_programmaticScroll = false;      // 程序化贴底在途：valueChanged 回调据此跳过跟随态重算
    bool m_replaying = false;               // 回放进行中：逐泡贴底 no-op，末帧结算单次贴底
    // 分帧回放游标（非空 = 长会话分帧进行中；短会话同步档不置位）。shared_ptr 而非散成员：
    // 续帧 lambda 按值捕获游标、singleShot 经 context=this 在页面析构后自动断链、无悬空
    // 回调。中止 = clearMessageStream 的 reset() 摘除成员 + replayNextChunk 入口的身份
    // 校验早退（lambda 持旧游标、链不会自行断，缺任一半都不成立）
    std::shared_ptr<ReplayCursor> m_replayCursor;
    QString m_sessionTitle;                // 会话标题单源：首条用户消息派生，宿主重命名/恢复经 setSessionTitle 回传覆盖
};
