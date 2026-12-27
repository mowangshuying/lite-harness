#pragma once

#include <FluWidget.h>
#include <QElapsedTimer>
#include <QFont>
#include <QList>
#include <QTextBrowser>
#include <QVector>

class QTimer;
class QVBoxLayout;
class QPixmap;
class ThinkingBlock;
class ToolBlock;

class MessageBubbleWidget : public FluWidget
{
    Q_OBJECT
public:
    enum Role { User, Assistant };
    Q_ENUM(Role)

    explicit MessageBubbleWidget(Role role, QWidget *parent = nullptr);

    void setRole(Role role);
    Role role() const { return m_role; }

    // asMarkdown=false → 按纯文本渲染，保留串里的每一个 \n。
    // 为什么需要这个开关：本地回显（/help 清单、/goal 状态、/version）是程序生成的
    // 分行文本，不是模型写的 markdown。喂给 setMarkdown 有两个后果：① CommonMark 把
    // 单个换行判为软换行、渲染时折叠成空格，/help 的七行清单会挤成一行（用户实测反馈
    // 「肉眼无法区分」）；② /goal 会把用户目标条件里的 * _ ` 当强调语法静默改写，
    // 用户看到的不是自己写的那句话。默认 true 保持模型回复与 `*Error:*` 气泡的既有行为。
    void setContent(const QString &content, bool asMarkdown = true);

    // 主题切换重刷：全部文段视图（主视图 + 时间线各段）重设角色字色 palette + 重跑
    // 链接前景色后处理。链接色不归 QSS（文档内字符格式，QSS 与 setDefaultStyleSheet
    // 都够不着），只能代码侧显式补色；消费点 ChatSessionPage 的 followTheme refresh
    // （noqss 对齐批：原「气泡重 polish」的 unpolish/polish 循环随页面 QSS 退役，
    // 改逐气泡调本函数——role 底/字色在视图 paintEvent/palette 现取）。
    void refreshThemeLinks();
    QString content() const;
    void refreshSize();
    /// 容器宽度变化引发的测量抑制（拖动防抖）：置 true 后本气泡的 eventFilter/
    /// resizeEvent 不再触发重测，由 ChatSessionPage 的防抖定时器统一解除并重排。
    /// 流式增量的 updateSize 直调不经这两个入口，不受抑制影响。
    void setMeasureSuppressed(bool s) { m_measureSuppressed = s; }

    // s18.6 图片输入批：把缩略图追加进**同一个文档**（而非另挂一个控件行）。
    // 理由是本气泡的宽高全靠这份 document 量出来（见 updateSize 的 User 支路），
    // 另加一个 QWidget 会绕开那套测量——长图撑出列宽、窗口收窄时不重排。
    // intendedCount 是「本来该有几张」：解不出来的那些必须留一条可见痕，
    // 否则用户看到的是一条没图的文本消息，而图确实随请求发出去了。
    void appendImages(const QList<QPixmap> &images, int intendedCount);

    // 流式渲染（打字机）：增量追加思考/正文，流结束一次性渲染 markdown
    void startStreaming(const QString &placeholder = QString());
    void appendThinkingText(const QString &delta);
    void appendText(const QString &delta);
    void finishStreaming();
    // 传输层重试（idle 静默 / 429·5xx）从零重收前，撤掉**当前请求**已到达的思考块与正文段；
    // 之前请求的冻结段 / 工具块一律不动。宿主在 streamRetryScheduled 时调用。
    void resetLiveStream();

    // 工具执行节点（AgentLoop::toolOutputReady）：按到达顺序内嵌到气泡时间线，
    // 将当前流式文本段冻结归档后插入可折叠的 ToolBlock，后续增量另起新段。
    // toolName 为工具名；summary 为关键参数（bash=命令行，文件类=path，glob=pattern）；
    // ok = AgentLoop::isToolFailure 取反的成败判定（B1 单源，透传给卡片驱动
    // 完成/失败词条与 ✓/✕ 字形位）。若此前 appendToolStart 挂过同名 live 卡，
    // 本次调用就地收口该卡而非新建
    void appendToolExecution(const QString &toolName, const QString &summary, const QString &output, bool ok);

    // 工具开始执行（AgentLoop::toolStarted）：B3 事前 live 卡——按到达顺序冻结正文段
    // 后挂「执行中」轮播 ToolBlock（保持折叠一行头部），同名 toolOutputReady 到达时
    // appendToolExecution 就地收口带成败字形；task 走 startTaskLive 进度卡（与
    // appendSubagentProgress 共槽幂等）；memory/compact 无此信号语义，防御跳过。
    // 串行执行契约下同名防重即匹配依据（无 callId 的既有限制，见 .cpp 注释）
    void appendToolStart(const QString &toolName, const QString &summary);

    // 权限确认卡（AgentLoop::permissionRequired）：会话页创建 PermissionCard 并接好
    // 信号后交此挂进气泡时间线（冻结当前正文段后追加），裁决留痕停在对应工具执行
    // 之前，后续工具块/正文另起新段出现在其后。气泡不依赖卡片具体类型，仅接管几何
    void appendPermissionCard(QWidget *card);

    // 外部 widget 嵌入时间线（任务清单快照卡等留痕件）：结算思考、冻结当前正文段后
    // 追加到时间线末尾，后续思考/工具/正文段另起新段出现在其下方——事件定格在
    // 「当时」位置。所有权归气泡（addWidget 自动 reparent，随气泡析构）；
    // 用户气泡/空指针防御性忽略，调用方需自行兜底插位
    void appendTimelineSection(QWidget *section);

    // Replay-only: insert a terminal (static) thinking block. history.json
    // carries no thinking duration, so this shows content only — no startLive,
    // no timer, neutral no-duration title. The round's body text is NOT
    // frozen into a new segment: it keeps rendering into the live main view
    // below this block (first round pins to timeline index 0, later rounds
    // append at the timeline end, matching live arrival order).
    void appendHistoryThinkingText(const QString &text);

    // 正文定稿：冻结当前流式段并一次性渲染 markdown，气泡保持打开（幂等）。
    // 记忆沉淀开始前调用（AgentLoop::memoryPhaseStarted），避免长文本在阻塞
    // 提取期间停留纯文本态；finishStreaming 复用同一套定稿逻辑
    void finalizeStreamedText();

    // 记忆沉淀进度 live 卡（AgentLoop::memoryPhaseStarted）：定稿正文后在时间线
    // 末尾挂「记忆整理中...」轮播卡；提取结果卡（toolName="memory"）到达时
    // 就地切换为终态留痕；无新增（stored=0 无卡）则 finishStreaming 时收口删除
    void appendMemoryProgress();

    // task 子代理实时进度行（AgentLoop::subagentProgress）：首行到达时按
    // appendToolExecution 同款冻结-建卡链挂 task live 卡（保证与前后块因果顺序），
    // 后续行同卡追加；task 终态 toolOutputReady 到达时 appendToolExecution 就地收口，
    // stop/error 终局由 finishStreaming 兜底切「已中断」保留日志
    void appendSubagentProgress(int turnNo, const QString &toolName, const QString &summary);

    // s13 观测面：按队友名建活卡（冻结-建卡链与 appendSubagentProgress 同款）。
    // 与子代理卡的区别：返回卡片指针交由页面按名登记（队友回合跨 Lead 回合存续，
    // 后续活动回挂原卡、终态由页面驱动收口），不占本页 m_liveTaskBlock 单槽，
    // finishStreaming/appendToolExecution 均不清扫它。仅助手气泡承载，用户气泡返回 nullptr
    ToolBlock *ensureTeammateCard(const QString &teammateName);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateSize();
    void scheduleStreamResize();
    void scheduleSizeUpdate();  // 去抖版尺寸测量排队（见 .cpp 注释）

    // 统一配置的文段视图（主视图 + 工具块之后的新段），登记到 m_textViews 供测量
    QTextBrowser *makeTextView();
    // 首个工具块/思考块到达时，将气泡重建为纵向时间线布局（幂等）
    void rebuildAsTimeline();
    // 冻结后按需新建当前流式段视图（懒加载，未冻结时即主视图）
    QTextBrowser *ensureLiveView();
    // 思考计时：每轮独立思考区间计时（工具执行/正文打断即停，下一轮重新起表）
    void stopThinkingInterval();
    // B2 占位清除：占位文案（"处理中…"）仅是首事件到达前的观饰，绝不能随正文追加
    // 或段冻结流入正文归档——各写入/冻结点前调用，命中则清空当前段视图
    void dropPlaceholder();

private:
    // 时间线中的一个文本段：正文 markdown 原文 + 渲染视图（工具块到达时冻结）
    struct TextRun
    {
        QString markdown;
        QTextBrowser *view = nullptr;
        // 该段 markdown 是否已渲染。finalizeStreamedText 在一回合内被调两次
        // （记忆相位 appendMemoryProgress + 收流 finishStreaming），无此标记则整篇
        // 文档被 setMarkdown 重建两遍；长回答末尾可见地「顿一下」即源于此。
        bool rendered = false;
    };

private:
    Role m_role = Assistant;
    QTextBrowser *m_content = nullptr;
    bool m_updatingSize = false;
    bool m_sizeUpdatePending = false;  // scheduleSizeUpdate 排队守卫
    bool m_streaming = false;
    ThinkingBlock *m_liveThinking = nullptr; // 当前轮思考块：每轮思考区间新建，按到达顺序插入时间线
    QVector<TextRun> m_textRuns;          // 已冻结的文本段（按到达顺序）
    QString m_liveText;                   // 当前段正文原文（不含思考）
    QTextBrowser *m_liveView = nullptr;   // 当前流式段视图（nullptr = 待新建下一段）
    QVector<QTextBrowser *> m_textViews;  // 全部文段视图（含 m_content，逐段测量尺寸）
    QVBoxLayout *m_timeline = nullptr;    // 时间线布局（出现工具块/思考块后非空）
    QElapsedTimer m_thinkingTimer;        // 当前轮思考计时器
    bool m_thinkingRunning = false;       // 当前思考区间计时进行中
    // 最新思考块是否属于**当前请求**：appendThinkingText 新建块时置位，工具块到达（请求边界）清零。
    // resetLiveStream 据此决定该不该撤掉它——当前请求无思考时，m_liveThinking 指向的是上一个
    // 请求的块，撤了就是把用户看过的思考抹掉。
    bool m_liveThinkingCurrentRequest = false;
    ToolBlock *m_liveMemoryBlock = nullptr; // 记忆沉淀进度卡（live 态），结果卡到达就地切换
    ToolBlock *m_liveTaskBlock = nullptr;   // task 子代理进度卡（live 态），首行进度创建、终态收口置空
    ToolBlock *m_liveToolBlock = nullptr;   // 常规工具事前 live 卡（toolStarted 创建），同名终态就地收口
    QString m_liveToolName;                 // 在途 live 卡工具名（串行契约下的匹配依据）
    QTimer *m_streamResizeTimer = nullptr;   // 流式期间测量节流

    // ---- 热路径收敛用状态（见 .cpp updateSize/finalizeStreamedText 注释）----
    // 这两个键**只服务于助手气泡的「流式期跳过已冻结段」**，不用于用户气泡（见 .cpp
    // User 支路注释为何不缓存）。键 = 「可用宽 + 字体」两维：字体必须入键，因为字号
    // 可运行时改，只比宽度会把已冻结段钉死在旧字号的高度上。
    // 曾考虑改用 QTextDocument::documentRevision() 以免手工失效，已否决：本控件在
    // makeTextView 里 setUndoRedoEnabled(false)，revision 在该模式下是否仍自增属 Qt
    // 内部行为、离线不可核实——一旦不自增就是把尺寸永久钉死在旧文本上，故取可证明的一侧。
    int m_lastMeasuredW = -1;
    // s18.6 图片段在 User 支路里的宽度贡献：那段测量原本只数 toPlainText 的字宽，
    // 而 `<img>` 不贡献任何文本宽度——不补这一项，纯图消息会被量成「只有边距那么宽」，
    // 图被裁成一条缝。取已追加图片的最大显示宽度，窗口收窄时由 setTextWidth 那支兜底。
    int m_imagesBlockWidth = 0;
    QFont m_lastMeasuredFont;
    bool m_plainRendered = false;   // 非时间线分支的 markdown 已渲染（防记忆相位 + 收流渲染两遍）
    QWidget *m_filterParent = nullptr; // 已挂 Resize 过滤器的父件：换父件时先摘旧再挂新，杜绝重复投递
    bool m_measureSuppressed = false;  // 拖动防抖：容器宽度变化引发的测量抑制标志（见 setMeasureSuppressed）
};
