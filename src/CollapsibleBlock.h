#pragma once

#include "UiScale.h" // P0 字号缩放：头部高/字形位按启动倍率放大（headerHeight/glyphSize）

#include <FluWidget.h>
#include <QColor>
#include <QElapsedTimer>
#include <QTextBrowser>

#include <functional>

class QLabel;
class QHBoxLayout;
class QPropertyAnimation;
class QScrollArea;
class QTimer;
class QEvent;
class QFocusEvent;
class QEnterEvent;
class QPaintEvent;
class QResizeEvent;

// ---- noqss 对齐批：折叠卡三件套共用自绘件（色板由子类按主题现取，QSS 链退役）----

/// 头部三态色板（子类色板函数按 BlockHeader::State 现取返回；border invalid = 无描边，
/// 如 TodoCard 头部基础态无 border 的既有口径）
struct BlockHeaderLook
{
    QColor bg;
    QColor border;
};

/// 折叠卡头部（三件套共用）：基态/hover/focus 三态底与描边由 paintEvent 现取色板回调
/// （原各主题 QSS 的 #<objectName>[:hover|:focus] 规则退役）；圆角半径由子类设定
///（Thinking/Tool 6px、Todo 直角）。hover/focus 状态变化经事件钩子触发重绘。
class BlockHeader : public QWidget
{
public:
    enum class State { Base, Hover, Focus };
    using LookFn = std::function<BlockHeaderLook(State)>;

    explicit BlockHeader(QWidget *parent = nullptr) : QWidget(parent) {}

    /// 设置三态色板回调（子类 refreshTheme 里现取主题重设，幂等）
    void setLookFn(LookFn fn) { m_fn = std::move(fn); update(); }
    void setCornerRadius(int r) { m_radius = r; update(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    LookFn m_fn;
    int m_radius = 0;
};

/// 文本形态内容区（ThinkingBlock #thinkingContent / ToolBlock #toolOutput）：淡染底 +
/// 2px 左侧竖条（原 QSS background/border-left/padding 退役），文字色走 palette Text
///（子类 refreshTheme 设置）。viewport 刻意不 autofill——底由本类 paintEvent 自绘。
class InsetBrowser : public QTextBrowser
{
public:
    explicit InsetBrowser(QWidget *parent = nullptr) : QTextBrowser(parent)
    {
        viewport()->setAutoFillBackground(false);
    }

    /// 设置淡染底与左条色（子类 refreshTheme 现取主题调用；bg invalid = 不绘制）
    void setInsetLook(const QColor &bg, const QColor &border)
    {
        m_bg = bg;
        m_border = border;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QColor m_bg;
    QColor m_border;
};

// 可折叠块基类：ThinkingBlock / ToolBlock / TodoCard 同族折叠逻辑的下沉。
// 结构：不透明头部（手动几何、点击切换）+ 内容区，内容以 stackUnder 叠在
// 头部之下，展开时从头部背后滑出（头部底色负责遮挡）。内容区有两种形态：
// 文本类走 QTextBrowser（initContent，文档测量），列表类走 QScrollArea
// （initScrollContent，测量策略由子类覆写 measureContent 自备）；
// 滑动几何 / 可见性 / 动画只操作 m_contentArea 通用指针，两种形态等价共享。
// 动画机制与 FluExpander 同源：QPropertyAnimation 驱动 "contentHeight" 属性
// （300ms OutCubic），setContentHeight 内同步向上遍历父链逐帧 resize
// （直到 window 或滚动区 viewport 为止）；measureContent 将内容区尺寸固定为
// min(自然高度, 上限)，动画期间仅平移不重排。
// 子类差异经虚钩子保留：refreshIcons（主题图标）、liveText（进行态文案）、
// expandedHeightCap（限高策略）、toggleExpanded（是否拒绝切换）、
// onGeometryApplied（块宽变化后的副效应）、measureContent/scheduleMeasure
// （内容结构与更新节奏不同时覆写）。
// 主题装配为子类构造尾部的显式 initTheme() 调用（委托 ThemeAware::followTheme 完成首刷+订阅）：
// 基类构造期绝不调用虚函数——彼时派生成员尚未赋值，首次刷新会访问空指针。
class CollapsibleBlock : public FluWidget
{
    Q_OBJECT
    Q_PROPERTY(int contentHeight READ contentHeight WRITE setContentHeight)

public:
    ~CollapsibleBlock() override;

    void setExpanded(bool expanded);
    bool isExpanded() const { return m_expanded; }

    int contentHeight() const { return m_contentHeight; }
    void setContentHeight(int h);

    // ---- 折叠态内容懒物化（内存优化）----
    // 内容区控件（InsetBrowser + 浮动滚动条代理 + 文档 + 布局）只在展开期存在：折叠块只持
    // m_contentText 一份纯文本。真值源恒为 m_contentText，文档是展开期的显示副本——
    // 外部读取（复制/测试）一律走 contentText()，勿读文档。
    QString contentText() const { return m_contentText; }
    // 内容区是否已物化：展开态恒 true；折叠态仅折叠动画归零前为 true
    bool hasContentWidget() const { return m_content != nullptr; }

signals:
    void expandedChanged(bool expanded);
    // 内容区高度随动画进度变化，供外部（气泡/会话页）跟随刷新布局
    void sizeChanged();

protected:
    explicit CollapsibleBlock(QWidget *parent = nullptr);

    // ---- 构造装配管线（子类构造函数按序调用）----

    // 头部容器：固定高 kHeaderHeight、手型光标；三态底/描边由子类 refreshTheme 经
    // BlockHeader::setLookFn 提供（noqss 对齐批：原各主题 QSS 规则退役）；
    // 返回其 QHBoxLayout（spacing 8），子类自行 addWidget 各标签
    QHBoxLayout *initHeader(const QString &objectName,
                            int left, int top, int right, int bottom);
    // 16x16 居中字形标签（图标/箭头），父挂头部；具体内容与着色由子类决定
    QLabel *createGlyphLabel(const QString &objectName);
    // 标题标签（宽度自适应，文本由子类设置/轮播）
    QLabel *createTitleLabel(const QString &objectName);
    // label 配色 + 代码字号收口（noqss 对齐批）：palette 字色 + 经 UiScale 启动快照
    // 缩放的像素字号（第三生效面：代码 setFont 不经 bind 的 QSS 字号改写）；
    // families 非空时按序设字体族（等宽族 Consolas/Courier New），styleHint 兜底 monospace。
    // 子类 refreshTheme 共用，避免四份同构副本
    static void styleLabel(QLabel *label, const QColor &color, int basePx, bool bold,
                           const QStringList &families = {});
    // 内容区（文本形态）登记：记录 objectName 并装头部点击过滤（折叠态点头部是展开入口）；
    // InsetBrowser 本体懒创建到首次展开（ensureContent）、折叠动画归零即销毁
    //（releaseContent）——折叠块不常驻 QTextBrowser 四件 widget + QTextControl + 文档片段
    // + 布局对象，长会话内存不再按块数线性累积。控件装配细节见 ensureContent
    void initContent(const QString &objectName);
    // 内容写入统一入口（子类禁直写 m_content->setPlainText/insertText）：
    // setContentText 整篇替换、appendContentText 增量追加；折叠态只累账不碰文档
    //（无 contentsChanged、无测量、无布局），展开态同步写文档走既有测量链
    void setContentText(const QString &text);
    void appendContentText(const QString &delta);
    // 内容区（列表形态，TodoCard）：QScrollArea 承载子类自建的行容器，
    // NoFrame / 横条恒关 / 竖条按需，与 initContent 共享叠放与点击过滤装配；
    // 返回指针供子类 setWidget 组装列表，自然高度测量需子类覆写 measureContent
    QScrollArea *initScrollContent(const QString &objectName);
    // 主题装配（noqss 对齐批）：委托 ThemeAware::followTheme —— 首刷 refreshTheme +
    // refreshIcons，再订阅 themeChanged 重放（原 bind 的 QSS 首刷/重载 + polish 退役，
    // 配色由子类 refreshTheme 虚钩子按主题现取）。必须在子类构造函数尾部调用
    //（派生成员已全部就绪，虚派发才安全）
    void initTheme();
    // 默认折叠：内容直接隐藏，避免末行文字透过头部半透明 border 渗出
    void initCollapsed();

    // ---- 子类钩子 ----
    // noqss 对齐批：主题配色刷新（头部 lookFn、label palette/字号、内容区 inset 色），
    // followTheme 首刷与 themeChanged 重放各调一次（先于 refreshIcons）。默认空实现
    // ——尚未迁移的子类暂不配色
    virtual void refreshTheme() {}
    virtual void refreshIcons() = 0;             // 箭头方向 / 专属图标着色
    // live 轮播标题文案：仅参与圆点轮播的子类需要覆写；
    // 无进行态的子类（TodoCard）落到默认空串实现（轮播定时器仅在 startLiveTimer 后取文案）
    virtual QString liveText() const;
    // live 轮播每 tick（400ms）回调：子类可在此刷新自己的进行态显示（如思考块的预览行）。
    // 默认空实现 —— 预览刷新必须挂在既有轮播上，否则每 delta 刷一次标签会让头部
    // 每秒重排几十次（思考块曾经正是这么做的反面教材）
    virtual void onLiveTick() {}
    // 展开高度上限：默认 m_maxExpandedHeight（子类覆写可做差异化限高策略）
    virtual int expandedHeightCap() const;
    // 头部点击路径（程序化切换走 setExpanded 不经过此）：
    // ThinkingBlock 覆写以在进行态拒绝展开（终态才允许手动展开看全文）
    virtual void toggleExpanded();
    // resizeEvent 中头部/内容几何随块宽定位后的钩子（ToolBlock 重排省略号）
    virtual void onGeometryApplied() {}
    // 内容自然高度测量并应用到当前展开态。基类实现面向 QTextBrowser 文档布局，
    // 就地更新按"跳变"应用（流式每 token 触发 contentsChanged，动画会造成风暴）；
    // 折叠态/未物化直接返回——折叠态高度只服务展开动画起点，startExpandAnimation
    // 会重测补上，跳过即省掉每个折叠块的全文档布局 pass（layout 对象只在此处被强制生成）。
    // 内容形态或更新节奏不同的子类覆写（TodoCard：行数公式 + 平滑跟高动画）
    virtual void measureContent();
    // 延迟一帧测量（等布局稳定后宽度确定）。基类实现守卫"动画中测量覆盖终点回弹"；
    // 测量即重定向动画的子类（TodoCard）覆写去掉守卫——动画中途来新数据须即时重定向
    virtual void scheduleMeasure();

    // ---- 折叠动画公共骨架 ----
    // 懒建 contentHeight 属性动画（300ms OutCubic，finished 复位 m_animating）
    QPropertyAnimation *ensureHeightAnimation();
    // 从当前可见高度平滑跟到 target（置 m_animating 并重启懒建好的动画）
    void startHeightAnimation(int target);

    // ---- live 圆点轮播公共骨架（400ms 一个相位，0..3 循环）----
    void startLiveTimer();  // 懒建定时器并启动，同时重起进行时长计时
    void stopLiveTimer();   // 复位 m_live 并停止（标题文案由子类自行收尾）
    // live 已进行时长（整秒、向下取整；未起表返回 0）。轮播定时器每 400ms 重取一次
    // liveText，子类把此值拼进标题即可获得秒级跳动，无需另起 1s 定时器
    int liveElapsedSeconds() const;

    // ---- 共享部件与状态 ----
    BlockHeader *m_header = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_arrowLabel = nullptr;
    InsetBrowser *m_content = nullptr;  // 文本形态内容（Thinking/Tool），尺寸固定为
                                        // min(自然高度, 上限)，动画期间仅靠 move 滑出；
                                        // 列表形态子类不持有；懒物化——折叠态恒为空
                                        //（展开经 ensureContent 创建、折叠归零 releaseContent 销毁），
                                        // 子类访问前须确认展开态或守空
    QWidget *m_contentArea = nullptr;   // 内容区通用指针（指向 m_content 或 QScrollArea），
                                        // 滑动几何 / 可见性 / 遮挡动画只操作此指针

    int m_maxExpandedHeight = 0;    // 常规展开限高（子类构造期赋各自常量）
    bool m_expanded = false;
    bool m_animating = false;       // 动画进行中：禁止 resizeEvent 重新测量
    int m_contentHeight = 0;        // 当前内容可见高度（0=完全折叠），动画驱动属性
    int m_fullContentHeight = 0;    // 展开时完整高度（测量所得，随内容流式增长更新）
    QPropertyAnimation *m_anim = nullptr;

    bool m_live = false;            // 流式进行态
    int m_liveDots = 0;             // 圆点轮播相位 0..3
    QTimer *m_liveTimer = nullptr;  // 懒建 400ms 轮播定时器
    QElapsedTimer m_liveElapsed;    // live 进行时长（startLiveTimer 起表，复用实例时重起）

    static constexpr int kHeaderHeight = 32;   // 头部固定高基值（实际几何取 headerHeight()）
    /// 头部高 / 字形位边长（P0 字号缩放）：按启动倍率放大后再用于几何——这两个值是
    /// 「字号的从属量」，写死 32/16 时 200% 字号会把标题与 $/✓/✕ 裁在旧框里。
    /// 基值仍是下面两个常量，改值即改两处；倍率是启动快照，故可直接在此算。
    int headerHeight() const { return UiScale::scaled(kHeaderHeight); }
    int glyphSize() const { return UiScale::scaled(kGlyphSize); }
    static constexpr int kVerticalChrome = 8;  // 内容区 QSS 上下 padding 各 4px（三主题一致）

    // 头部几何单源（UI 优化 P2-D7）：这两个值此前只活在 initHeader/createGlyphLabel 的
    // 字面量里，而 ToolBlock::refreshSummaryLabel 的省略宽度又要按「块宽 − 固定装饰」反推，
    // 于是同一数值在两个 TU 各抄一遍——改 QSS 或改这里不会报错，只会让省略号算错、
    // 表现为「命令行了尾」。改为受保护常量后，子类算宽度时引用本处，不再有第二套口径。
    static constexpr int kGlyphSize = 16;      // 图标/箭头字形位边长（createGlyphLabel）
    static constexpr int kHeaderSpacing = 8;   // 头部各件之间的布局间距（initHeader）

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void startExpandAnimation();
    int scrollbarExtentWidth() const;
    // 内容区通用挂接：stackUnder 头部之下 + 块最小高度 + 头部点击过滤（两种形态共用）
    void attachContentArea(QWidget *area);
    // ---- 折叠态内容懒物化 ----
    void ensureContent();               // 首次展开：创建内容区控件并回填 m_contentText
    void releaseContent();              // 折叠动画归零：销毁内容区（deleteLater），真值源保留
    QString m_contentObjectName;        // 懒创建时的 objectName（initContent 登记）
    QString m_contentText;              // 内容真值源（折叠态唯一常驻的内容开销）
};
