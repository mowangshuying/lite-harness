#include "CollapsibleBlock.h"
#include "LiteLog.h" // 懒物化观测点：物化/释放各一行 DEBUG（低频用户动作，日志体量可忽略）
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
#include <QTextCursor>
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
    // 懒创建（内存优化）：折叠块占会话块的绝大多数且用户几乎从不展开，而每个
    // QTextBrowser 常驻 = 自身/viewport/两条滚动条四件 widget + QTextControl + 文档片段
    // + 布局对象，长会话里按块数线性累积（10 小时会话实测数百 MB）。此处只登记
    // objectName 并装头部点击过滤；控件本体推迟到 ensureContent（首次展开）、
    // 折叠动画归零 releaseContent 销毁，折叠态只持 m_contentText 一份纯文本。
    m_contentObjectName = objectName;
    // 头部点击过滤与最小高不依赖内容区，立即装：折叠态点头部是展开入口
    m_header->installEventFilter(this);
    setMinimumHeight(m_header->height());
}

void CollapsibleBlock::ensureContent()
{
    // 守卫必须用通用指针 m_contentArea，不是文本形态专属的 m_content：列表形态
    //（TodoCard）构造期经 initScrollContent 已建 QScrollArea 挂上 m_contentArea，
    // 而 m_content 恒空（头文件注释"列表形态子类不持有"）——用 m_content 做守卫
    // 会让列表形态也走进建控件分支，空 InsetBrowser 顶掉 QScrollArea，展开后只见
    // 一块与行数等高的空白布（s19.1 实测回归，用户截图）。文本形态两指针同建同清
    //（ensureContent 里 attach、releaseContent 同置空），用 m_contentArea 守卫等价。
    if (m_contentArea)
        return;
    // 与 FluExpander 同源：无外层布局、纯手动几何；内容 stackUnder 到头部之下，
    // 展开时从头部背后滑出，收起时藏回头部下方（头部不透明底色负责遮挡）。
    // 必须是 InsetBrowser 而非基类 QTextBrowser：子类 refreshTheme 经 m_content 写
    // setInsetLook 的两个 QColor 成员，基类实例上写这两个偏移即越界堆写（noqss 迁移批
    // 的漏改：自绘件类已加、工厂行未跟上，编译器不报、只在含工具块/思考块的会话回放时崩）
    m_content = new InsetBrowser(this);
    m_content->setObjectName(m_contentObjectName);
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

    // 回填真值源。阻塞 contentsChanged：展开路径 startExpandAnimation 会显式测量，
    // 此处若再排一个 singleShot 测量属重复
    if (!m_contentText.isEmpty())
    {
        QSignalBlocker blocker(m_content->document());
        m_content->setPlainText(m_contentText);
    }
    m_content->setVisible(m_expanded || m_contentHeight > 0);
    // 子类 refreshTheme 对 inset 配色/边距的写入在懒创建期被守空跳过，这里补一次
    //（对象早已完整构造，虚派发安全；各 refreshTheme 幂等）
    refreshTheme();
    // 按当前块宽/展开态定位一次（resizeEvent 只在下次尺寸变化时才跑）
    m_content->resize(width(), m_fullContentHeight);
    m_content->move(0, headerHeight() + m_contentHeight - m_fullContentHeight);
    LOG_DEBUG << "[collapse] materialize name=" << m_contentObjectName
              << " chars=" << m_contentText.size();
}

void CollapsibleBlock::releaseContent()
{
    if (!m_content)
        return;
    // 真值源是 m_contentText，文档只是副本：直接销毁无需回读。动画 finished 回调栈内
    // 不直接 delete，交事件循环；FluScrollBar 代理是 m_content 子件随之销毁
    m_contentArea->hide();
    m_contentArea->deleteLater();
    m_contentArea = nullptr;
    m_content = nullptr;
    LOG_DEBUG << "[collapse] release name=" << m_contentObjectName;
}

void CollapsibleBlock::setContentText(const QString &text)
{
    // 真值源先落账，再同步显示副本（折叠态 m_content 为空，只累账）
    m_contentText = text;
    if (m_content)
        m_content->setPlainText(text);   // contentsChanged → scheduleMeasure（既有链）
}

void CollapsibleBlock::appendContentText(const QString &delta)
{
    m_contentText += delta;
    if (m_content)
    {
        QTextCursor cur = m_content->textCursor();
        cur.movePosition(QTextCursor::End);
        cur.insertText(delta);
    }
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
    // 列表形态（TodoCard）构造期即建内容区；文本形态懒物化下此处尚无控件可藏
    if (m_contentArea)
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
            // 折叠动画归零即释放内容区（懒物化）；展开态 finished 不动。中途被反向
            // 重定向时 stop() 不发 finished（finished 只在自然到终点时发），不会误删
            if (!m_expanded && m_contentHeight == 0)
                releaseContent();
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
    // 文本形态懒物化：展开前先把内容区建出来并回填（列表形态 TodoCard 构造期已建，no-op）
    if (expanded)
        ensureContent();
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
    //（懒物化：折叠归零后 m_contentArea 已释放，下次展开 ensureContent 重建）
    if (m_contentArea)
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
    // 文本形态懒物化：折叠态内容区可能尚未建/已释放，有则定位、无则等 ensureContent 自定位
    if (m_contentArea)
    {
        m_contentArea->resize(event->size().width(), m_fullContentHeight);
        m_contentArea->move(0, headerHeight() + m_contentHeight - m_fullContentHeight);
    }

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
    // 折叠态/未物化直接返回（自 ThinkingBlock 覆写上提为基类行为）：流式期间文档每次
    // 变更都触发 contentsChanged→scheduleMeasure，而折叠态内容不可见，测出的高度只服务
    // 展开动画起点，startExpandAnimation 会重测补上。跳过即省掉每个折叠块的全文档布局
    // pass——QTextDocumentLayout 的 QTextLayout/QTextLine 对象只在 setTextWidth/size()
    // 处被强制生成并常驻，而折叠块占会话块的绝大多数且用户几乎从不展开。
    // 列表形态 TodoCard 覆写本函数、不经此处；懒物化后折叠态 m_content 恒为空
    if (!m_expanded || !m_content)
        return;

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
