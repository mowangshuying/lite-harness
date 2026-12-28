#include "CollapsibleBlock.h"
#include "ThemeAware.h"
#include <FluScrollBar.h> // FluentUI 浮动滚动条代理：工具输出/思考内容/待办列表的原生条替换（构造即隐藏原生条并接管）

#include <QEvent>
#include <QFocusEvent>
#include <QEnterEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QKeyEvent> // 折叠头键盘可达（P1-6）：Space/Enter 等价点击
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QEasingCurve>
#include <QResizeEvent>
#include <QScrollBar>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStringList>
#include <QTextDocument>
#include <QStyle>
#include <QTimer>
#include <QtMath>

// ---- noqss 对齐批：折叠卡共用自绘件实现 ----

// 头部三态底/描边：状态判定 hasFocus 优先于 underMouse（焦点态是更强的视觉承诺，
// 与原 QSS :focus 规则覆盖 :hover 的级联次序一致）。描边 1px 画在控件内侧
//（adjust 补偿，与 SendMsgButton/HintPanel 同款），TodoCard 无描边口径取 inset 0。
void BlockHeader::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    if (!m_fn)
        return;
    const State state = hasFocus() ? State::Focus : (underMouse() ? State::Hover : State::Base);
    const BlockHeaderLook look = m_fn(state);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const bool hasBorder = look.border.isValid();
    painter.setPen(hasBorder ? QPen(look.border, 1) : Qt::NoPen);
    painter.setBrush(look.bg);
    const int inset = hasBorder ? 1 : 0;
    painter.drawRoundedRect(rect().adjusted(inset, inset, -inset, -inset), m_radius, m_radius);
}

void BlockHeader::enterEvent(QEnterEvent *event)
{
    QWidget::enterEvent(event);
    update(); // hover 底切换
}

void BlockHeader::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    update();
}

void BlockHeader::focusInEvent(QFocusEvent *event)
{
    QWidget::focusInEvent(event);
    update(); // 键盘可达（P1-6）焦点环：描边换色 + 一档底色加深（色板 Focus 态）
}

void BlockHeader::focusOutEvent(QFocusEvent *event)
{
    QWidget::focusOutEvent(event);
    update();
}

// 淡染底 + 2px 左侧竖条（原 QSS background/border-left 退役）；文字由基类 paintEvent
// 画（viewport 刻意不 autofill，构造期已关）。
void InsetBrowser::paintEvent(QPaintEvent *event)
{
    if (m_bg.isValid())
    {
        QPainter painter(viewport());
        painter.fillRect(viewport()->rect(), m_bg);
        painter.fillRect(0, 0, 2, viewport()->height(), m_border);
    }
    QTextBrowser::paintEvent(event);
}

// label 配色 + 代码字号收口（子类 refreshTheme 共用；字号走启动快照——代码 setFont
// 不经 ThemeAware::bind 的 QSS 字号改写，登记范式 WorkDirPathBar::secondaryPixelSize）。
// families 非空时按序设字体族（原 QSS font-family: Consolas, "Courier New", monospace），
// styleHint 保底落在 monospace 族——逐族指定失败时仍不落衬线。
void CollapsibleBlock::styleLabel(QLabel *label, const QColor &color, int basePx, bool bold,
                                  const QStringList &families)
{
    QPalette pal = label->palette();
    pal.setColor(QPalette::WindowText, color);
    label->setPalette(pal);
    QFont font = label->font();
    if (!families.isEmpty())
    {
        font.setFamilies(families);
        font.setStyleHint(QFont::Monospace);
    }
    font.setPixelSize(UiScale::scaledSize(basePx, UiScale::runtimeFontScalePercent()));
    font.setBold(bold);
    label->setFont(font);
}

CollapsibleBlock::CollapsibleBlock(QWidget *parent) : FluWidget(parent)
{
    // 构造期不做任何虚调用：装配全部经 initXxx 管线由子类构造函数驱动
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

CollapsibleBlock::~CollapsibleBlock() = default;

QHBoxLayout *CollapsibleBlock::initHeader(const QString &objectName,
                                          int left, int top, int right, int bottom)
{
    m_header = new BlockHeader(this);
    m_header->setObjectName(objectName);
    m_header->setFixedHeight(headerHeight());
    m_header->setCursor(Qt::PointingHandCursor);
    // 键盘可达（P1-6）：折叠头此前只吃鼠标左键，键盘用户完全无法展开工具块/思考块/清单卡。
    // StrongFocus 让头部进 Tab 链，配合 eventFilter 的 Space/Enter 分支等价于点击；
    // 焦点可见性由子类色板的 Focus 态承担（noqss 对齐批：原三主题 QSS :focus 规则退役，
    // 描边换色 + 一档加深/提亮的口径在各子类色板里原值保留）。
    m_header->setFocusPolicy(Qt::StrongFocus);

    auto *headerLayout = new QHBoxLayout(m_header);
    headerLayout->setContentsMargins(left, top, right, bottom);
    headerLayout->setSpacing(kHeaderSpacing);
    return headerLayout;
}

QLabel *CollapsibleBlock::createGlyphLabel(const QString &objectName)
{
    auto *label = new QLabel(m_header);
    label->setObjectName(objectName);
    label->setFixedSize(glyphSize(), glyphSize());
    label->setAlignment(Qt::AlignCenter);
    return label;
}

QLabel *CollapsibleBlock::createTitleLabel(const QString &objectName)
{
    auto *label = new QLabel(m_header);
    label->setObjectName(objectName);
    return label;
}

void CollapsibleBlock::initContent(const QString &objectName)
{
    // 与 FluExpander 同源：无外层布局、纯手动几何；内容 stackUnder 到头部之下，
    // 展开时从头部背后滑出，收起时藏回头部下方（头部不透明底色负责遮挡）。
    // 必须是 InsetBrowser 而非基类 QTextBrowser：子类 refreshTheme 经 m_content 写
    // setInsetLook 的两个 QColor 成员，基类实例上写这两个偏移即越界堆写（noqss 迁移批
    // 的漏改：自绘件类已加、工厂行未跟上，编译器不报、只在含工具块/思考块的会话回放时崩）
    m_content = new InsetBrowser(this);
    m_content->setObjectName(objectName);
    m_content->setFrameShape(QFrame::NoFrame);
    m_content->setOpenExternalLinks(true);
    m_content->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_content->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // FluentUI 浮动滚动条代理：QSS 时代本区从未有过滚动条规则（ToolBlock.qss/ThinkingBlock.qss
    // 均无 QScrollBar 组），原生白滑块在 dark 下突兀；代理构造即把纵向政策改 AlwaysOff 隐藏原生条，
    // 右缘 12px 浮层接管显示/拖拽/滚轮并自随主题。值模型仍是原生 QScrollBar——ToolBlock 流式贴底
    // 与 measureContent 的 verticalScrollBar() 读数不受影响；scrollbarExtentWidth() 恒走
    // PM_ScrollBarExtent 兜底，正好为浮层手柄保留右侧空槽。
    new FluScrollBar(Qt::Vertical, m_content);
    m_content->setLineWrapMode(QTextEdit::WidgetWidth);
    // 只读展示，撤销栈纯属浪费（内存 P1）：思考块/工具块的内容是流式追加的，
    // 每次 appendLiveText 都是一次文档编辑，undo 栈会为每一步保存中间状态。
    m_content->setUndoRedoEnabled(false);
    attachContentArea(m_content);

    // 内容写入后延迟测量完整高度（等文档内部布局完成）
    connect(m_content->document(), &QTextDocument::contentsChanged,
            this, &CollapsibleBlock::scheduleMeasure);
}

QScrollArea *CollapsibleBlock::initScrollContent(const QString &objectName)
{
    // 列表形态内容区（TodoCard）：QScrollArea 承载子类自建的行容器，
    // 自身不做文档测量——自然高度由子类覆写 measureContent 按行几何公式计算；
    // 与文本形态共用同一套滑动几何/动画骨架（定位统一操作 m_contentArea）。
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(objectName);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    // 与 initContent 同口径：FluentUI 浮动滚动条代理接管纵向条（代理构造即隐藏原生条）
    new FluScrollBar(Qt::Vertical, scroll);
    attachContentArea(scroll);
    return scroll;
}

void CollapsibleBlock::attachContentArea(QWidget *area)
{
    area->stackUnder(m_header);   // 对齐 FluExpander.cpp:22：头部绘制在内容之上
    m_contentArea = area;
    setMinimumHeight(m_header->height());
    m_header->installEventFilter(this);
}

void CollapsibleBlock::initTheme()
{
    // 由子类构造尾显式调用：此刻派生成员已就绪，refreshTheme/refreshIcons 虚派发可安全
    // 执行；基类构造期做同样的事会在成员未构造时访问空指针（BasePage 同类债务已整改，
    // 勿复制）。noqss 对齐批：原 bind（QSS 首刷/重载 + polish 样板）退役——主题首刷与
    // themeChanged 重放经 followTheme 收口，配色由子类 refreshTheme 虚钩子现取主题。
    ThemeAware::followTheme(this, [this] { refreshTheme(); refreshIcons(); });
}

void CollapsibleBlock::initCollapsed()
{
    m_expanded = false;
    m_contentHeight = 0;
    m_contentArea->hide();
}

QString CollapsibleBlock::liveText() const
{
    // 无进行态的子类（TodoCard）不覆写：轮播定时器只在 startLiveTimer 之后取此文案，
    // 默认空串不会被任何路径写入标题
    return QString();
}

int CollapsibleBlock::expandedHeightCap() const
{
    return m_maxExpandedHeight;
}

void CollapsibleBlock::toggleExpanded()
{
    setExpanded(!m_expanded);
}

void CollapsibleBlock::startLiveTimer()
{
    if (m_liveTimer == nullptr)
    {
        // 克制的进行时态指示：标题尾部圆点轮播（0→3），不动用 QSS 新状态
        m_liveTimer = new QTimer(this);
        m_liveTimer->setInterval(400);
        connect(m_liveTimer, &QTimer::timeout, this, [this]() {
            m_liveDots = (m_liveDots + 1) % 4;
            m_titleLabel->setText(liveText());
            onLiveTick();
        });
    }
    // 时长与轮播同表起算：本轮 live 的秒数从此刻累计（同一块复用则重起）
    m_liveElapsed.start();
    m_liveTimer->start();
}

int CollapsibleBlock::liveElapsedSeconds() const
{
    // 未起表（startLiveTimer 之前子类先刷一次标题的路径）返回 0，由子类决定不显示时长
    if (!m_liveElapsed.isValid())
        return 0;
    return int(m_liveElapsed.elapsed() / 1000);
}

void CollapsibleBlock::stopLiveTimer()
{
    m_live = false;
    if (m_liveTimer)
        m_liveTimer->stop();
}

QPropertyAnimation *CollapsibleBlock::ensureHeightAnimation()
{
    if (m_anim == nullptr)
    {
        // 与 FluExpander 一致：驱动 contentHeight 属性，300ms OutCubic
        m_anim = new QPropertyAnimation(this, "contentHeight", this);
        m_anim->setDuration(300);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_anim, &QPropertyAnimation::finished, this, [this]() {
            m_animating = false;
        });
    }
    return m_anim;
}

void CollapsibleBlock::startHeightAnimation(int target)
{
    m_animating = true;
    QPropertyAnimation *anim = ensureHeightAnimation();
    anim->stop();   // 动画中途重定向：从当前中途高度续起，不跳变
    anim->setStartValue(m_contentHeight);
    anim->setEndValue(target);
    anim->start();
}

void CollapsibleBlock::setExpanded(bool expanded)
{
    if (m_expanded == expanded)
        return;
    m_expanded = expanded;

    // 展开期禁止 resizeEvent 触发重测，避免动画终点随测量结果跳变
    m_animating = true;

    // 先停旧动画并按旧测量值预置区间：快速连点时从半程高度即停，
    // 下一帧 startExpandAnimation 重测后再以准确终点重启
    ensureHeightAnimation();
    m_anim->stop();
    m_anim->setStartValue(m_contentHeight);
    m_anim->setEndValue(m_expanded ? m_fullContentHeight : 0);

    // 延迟到下一帧再测量并启动动画：此刻布局已稳定，宽度确定，测量高度准确
    QTimer::singleShot(0, this, &CollapsibleBlock::startExpandAnimation);

    refreshIcons();   // 刷新箭头方向
    emit expandedChanged(m_expanded);
}

// 动画属性写入点：逐条对齐 FluExpander::setContentHeight（FluExpander.cpp:138-159）
void CollapsibleBlock::setContentHeight(int h)
{
    if (m_contentHeight == h)
        return;
    const int dy = h - m_contentHeight;
    m_contentHeight = h;

    // 完全收起时隐藏内容：头部 border 为半透明 rgba，
    // 内容末行底边恰与头部底缘重合，透过去会漏出一线文字
    m_contentArea->setVisible(m_expanded || h > 0);

    // 自身：布局管理的控件，靠 minimumHeight 驱动布局，同时同步 resize 立即生效
    resize(width(), m_header->height() + h);
    setMinimumHeight(m_header->height() + h);

    // 同步向上遍历父链逐帧 resize（复制 FluExpander 循环）：
    //  ancestors 在同一帧内跟随高度变化，避免布局延迟生效造成的逐帧抖动；
    // 到窗口或滚动区 viewport 为止（viewport 之上由滚动条机制接管）
    QWidget *p = parentWidget();
    while (p && p != window())
    {
        p->resize(p->width(), p->height() + dy);
        if (p->objectName() == QStringLiteral("qt_scrollarea_viewport"))
            break;
        p = p->parentWidget();
    }
    emit sizeChanged();
}

bool CollapsibleBlock::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_header && event->type() == QEvent::MouseButtonRelease)
    {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && m_header->rect().contains(me->position().toPoint()))
        {
            toggleExpanded();
            return true;
        }
    }
    // 键盘等价点击（P1-6）：Space 是「按钮」的标准激活键，Enter 一并支持以贴合
    // 折叠面板的常见习惯。只接 Press 不接 Release——避免长按 Space 连发多次切换。
    if (watched == m_header && event->type() == QEvent::KeyPress)
    {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)
        {
            toggleExpanded();
            return true;
        }
    }
    return FluWidget::eventFilter(watched, event);
}

void CollapsibleBlock::resizeEvent(QResizeEvent *event)
{
    FluWidget::resizeEvent(event);

    // 手动几何定位（照抄 FluExpander.cpp:79-89 的公式）：
    // 头部铺满宽度固定在顶部；内容满尺寸，顶部锚定在 32 + contentHeight - full，
    // 即 contentHeight 增大时内容从头部背后向下滑出，缩小时无可见区变化导致的重排
    m_header->resize(event->size().width(), headerHeight());
    m_header->move(0, 0);
    m_contentArea->resize(event->size().width(), m_fullContentHeight);
    m_contentArea->move(0, headerHeight() + m_contentHeight - m_fullContentHeight);

    // 块宽变化后子类副效应（ToolBlock：关键参数省略宽度随块宽重算）
    onGeometryApplied();

    // 动画进行中不重测，避免"测量→动画→重排→再测量"循环
    if (m_animating)
        return;
    // 仅宽度变化才需要重测（高度变化来自自身动画/布局，重测会引发递归）
    if (event->size().width() == event->oldSize().width())
        return;
    scheduleMeasure();
}

void CollapsibleBlock::scheduleMeasure()
{
    // 动画期间不安排测量：singleShot(0) 会延迟到动画结束后执行，
    // 此时 m_animating 已复位，测量结果会覆盖动画终点高度导致回弹
    if (m_animating)
        return;
    QTimer::singleShot(0, this, &CollapsibleBlock::measureContent);
}

void CollapsibleBlock::measureContent()
{
    // 宽度未确定时延后重试
    const int w = width();
    if (w <= 0)
    {
        scheduleMeasure();
        return;
    }

    // 展开高度上限：超过后内容区内部滚动（配置滚动条出现与否在动画前确定）；
    // 具体限高由子类 expandedHeightCap 决定（默认 m_maxExpandedHeight）
    const int maxExpandedHeight = expandedHeightCap();

    QTextDocument *doc = m_content->document();
    QSignalBlocker blocker(doc);

    // 内容区尺寸固定（min(自然高度, 上限)，滚动条宽度已计入），动画期间不变化
    doc->setTextWidth(w);
    const int naturalHeight = qCeil(doc->size().height()) + kVerticalChrome;

    int contentHeight = qMin(naturalHeight, maxExpandedHeight);
    if (naturalHeight > maxExpandedHeight)
    {
        // 超出上限：滚动条会占用水平宽度，按扣除后的宽度重新测量，
        // 避免文档比 viewport 宽导致右侧内容被裁剪
        const int scrollbarWidth = scrollbarExtentWidth();
        if (scrollbarWidth > 0)
            doc->setTextWidth(qMax(1, w - scrollbarWidth));
    }

    m_fullContentHeight = contentHeight;
    // 固定内容区尺寸：动画期间内容不被 resize，仅移动（底部藏于头部背后）
    m_content->setFixedSize(w, contentHeight);

    // 按当前展开状态刷新目标：已展开（非动画期，宽度变化触发重测）跳到新满高；
    // 折叠态保持 0，等展开动画按最新 m_fullContentHeight 启动
    // 折叠态无需定位：内容完全藏于不透明头部背后（其底边恒在头部底缘）
    if (!m_animating && m_contentHeight > 0)
        setContentHeight(m_fullContentHeight);
    updateGeometry();
}

int CollapsibleBlock::scrollbarExtentWidth() const
{
    const QScrollBar *bar = m_content->verticalScrollBar();
    if (bar->isVisible())
        return bar->width();
    return m_content->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_content);
}

void CollapsibleBlock::startExpandAnimation()
{
    // 此时布局已稳定，先按最终宽度测量，再按当前状态决定终点无缝启动
    measureContent();
    // 第六轮审计 S2：原卫兵要求 state()==Stopped 才重启——快速连点时本帧单-shot
    // 触发处动画仍在跑（上一帧的启动未被取消），跳过重启会让 m_animating 等旧动画
    // finished 才复位、且终点停留在旧测量高度（展开动作被吞）。改为与
    // startHeightAnimation 同款重定向：stop 后从当前中途高度续起到最新终点
    if (m_anim)
    {
        m_anim->stop();
        m_anim->setStartValue(m_contentHeight);
        m_anim->setEndValue(m_expanded ? m_fullContentHeight : 0);
        m_anim->start();
    }
}
