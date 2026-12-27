#include "MessageBubbleWidget.h"
#include "LayoutConstants.h"
#include "UiScale.h" // s18.6 图片显示宽度按界面字号倍率同批放大（与全仓 px 口径一致）
#include "ThinkingBlock.h"
#include "ToolBlock.h"
#include "ThemeLinkColor.h" // 主题链接色单源：markdown 写入后文档后处理着色（见 applyThemeLinkColor）
#include "ThemeColors.h" // noqss 对齐批：气泡底强调色单源（accent）
#include <QFrame>
#include <QEvent>
#include <QFontMetrics>
#include <QPalette>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QUrl>
#include <QHBoxLayout>
#include <QLayout>
#include <QMargins>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QStringList>
#include <QColor>
#include <QTextObject> // QTextBlock::iterator / QTextFragment 完整定义（链接字符格式遍历）
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>
#include <functional>
#include <FluAction.h>
#include <FluPMenu.h>
#include <FluThemeUtils.h> // 当前主题谓词：链接前景色取 ThemeLinkColor 对应档


// 图片段与缺图标记各占**一个独立块**，且显式写 margin:0。
// 两处都是「图离气泡边框很远」的直接成因，缺一不可：
// ① `<br/>` + 内联把图挂在文字基线上，块高被撑到图高，正文浮在顶端、图下方空出一整行；
// ② Qt 的 HTML 子集里 `<p>` 的上下 margin 默认非零，不写 0 就在每个块之间再垫一条空隙；
// ③ **`font-size:1px` 这条才是大头**：Qt 的行高取「块字体上下伸部」与「行内图高度」的
//    较大者，图虽另起一块，那块仍带着正文的字号，于是 88px 高的图被包进 ~118px 的行里，
//    上下各空出十几像素——用户截图里看到的就是这一段。把块的字号压到 1px，行高只剩图本身。
// align 跟气泡同侧（User 靠右）：正文比图宽时，左对齐的图右边会留一大片空白。
static QString imageBlockHtml(const QString &imgTag, const QString &alignment)
{
    return QStringLiteral(
               "<p align=\"%1\" style=\"margin-top:0px; margin-bottom:0px; "
               "font-size:1px;\">%2</p>")
        .arg(alignment, imgTag);
}

// 缺图标记是**文字**，绝不能沿用上面那个 1px 的块（那会把提示语压成看不见）。
// 只消 margin，字号交回文档默认，与正文同一读感。
static QString markerBlockHtml(const QString &text, const QString &alignment)
{
    return QStringLiteral("<p align=\"%1\" style=\"margin-top:0px; margin-bottom:0px;\">%2</p>")
        .arg(alignment, text);
}

// Actual row width available to a bubble: parent widget (the scroll area's
// context widget, kept in sync with the viewport width by setWidgetResizable)
// minus its layout's left/right contents margins. Returns 0 when the bubble
// has no parent yet or the parent has no width.
static int availableContentWidth(const QWidget *bubble)
{
    const QWidget *pw = bubble->parentWidget();
    if (!pw)
        return 0;
    const QWidget *ppw = pw->parentWidget();
    if (!ppw)
        return 0;

    int w = ppw->width();
    if (w <= 0)
        return 0;

    if (ppw->layout())
    {
        w -= ppw->layout()->contentsMargins().left() + ppw->layout()->contentsMargins().right();
    }

    if (pw->layout())
    {
        w -= pw->layout()->contentsMargins().left() + pw->layout()->contentsMargins().right();
    }

    return w;
}

MessageBubbleWidget::MessageBubbleWidget(Role role, QWidget *parent) : FluWidget(parent)
{
    // Row fills the available width; height is driven by content.
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_content = makeTextView();

    auto hLayout = new QHBoxLayout(this);
    hLayout->setContentsMargins(0, 0, 0, 0);
    hLayout->setSpacing(0);

    if (role == User)
    {
        // Bubble wraps the text content and is right-aligned in the row.
        // Width is measured from the document and capped at a fraction of
        // the available row width so the bubble grows with the text but
        // reflows when the window narrows.
        m_content->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        hLayout->addWidget(m_content, 0, Qt::AlignRight);
    }
    else
    {
        // assistant content spans the full row, left aligned
        m_content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        hLayout->addWidget(m_content, 0, Qt::AlignLeft);
    }
    setLayout(hLayout);

    // 单视图（无工具块）阶段流式增量直接写入主视图
    m_liveView = m_content;

    // 流式期间测量节流：增量追加时最多每 50ms 触发一次 updateSize，保证滚动跟随
    m_streamResizeTimer = new QTimer(this);
    m_streamResizeTimer->setInterval(50);
    m_streamResizeTimer->setSingleShot(true);
    connect(m_streamResizeTimer, &QTimer::timeout, this, &MessageBubbleWidget::updateSize);

    setRole(role);
}

// ---- noqss 对齐批：气泡三主题字色（1:1 翻译 stylesheet/<theme>/ChatSessionPage.qss 的
// #msgBrowser[role] color；QSS 随页面迁移退役，出处在此留档）----
// User 气泡字色：dark 是**深字配浅蓝底**（118,185,237 上 30,30,30），三主题方向不同，勿统一
inline QColor bubbleUserText(FluTheme theme)
{
    switch (theme)
    {
    case FluTheme::Dark:        return QColor(30, 30, 30);
    case FluTheme::AtomOneDark: return QColor(255, 255, 255);
    case FluTheme::Light:
    default:                    return QColor(255, 255, 255);
    }
}

inline QColor bubbleAssistantText(FluTheme theme)
{
    switch (theme)
    {
    case FluTheme::Dark:        return QColor(200, 200, 200);
    case FluTheme::AtomOneDark: return QColor(171, 178, 191);
    case FluTheme::Light:
    default:                    return QColor(50, 50, 50);
    }
}

// 原 #msgBrowser[role="User"]{border-radius: 10px}（三主题同值）
constexpr int kBubbleRadius = 10;

// 角色字色 palette 收口。role 动态属性保留——语义从「QSS 属性选择器匹配」变为
// 「paintEvent 自绘分支 + 字色档位」的判定源；Assistant 底恒透明（透出页面底），
// User 底为圆角 10 强调色（ThemeColors::accent），由 BubbleBrowser::paintEvent 现取。
void applyRolePalette(QTextBrowser *view)
{
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    const bool isUser = view->property("role").toString() == QLatin1String("User");
    QPalette pal = view->palette();
    pal.setColor(QPalette::Text, isUser ? bubbleUserText(theme)
                                        : bubbleAssistantText(theme));
    pal.setColor(QPalette::Base, Qt::transparent); // viewport autofill 已在构造期关掉，此为双保险
    view->setPalette(pal);
    view->update();
}

// 文段视图（文件内辅助类，**刻意不带 Q_OBJECT**：无信号槽省 moc；成员声明仍是
// QTextBrowser*，虚派发走本类 paintEvent）。User 态画圆角 10 强调底，Assistant 态
// 不画（原 QSS 即 transparent 底）。
class BubbleBrowser : public QTextBrowser
{
public:
    explicit BubbleBrowser(QWidget *parent = nullptr) : QTextBrowser(parent)
    {
        // QTextEdit 默认按 palette Base 填 viewport（白底），会盖住页面底与自绘圆角
        viewport()->setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (property("role").toString() == QLatin1String("User"))
        {
            QPainter painter(viewport());
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(ThemeColors::accent(FluThemeUtils::getUtils()->getTheme()));
            painter.drawRoundedRect(viewport()->rect(), kBubbleRadius, kBubbleRadius);
        }
        QTextBrowser::paintEvent(event);
    }
};

// 主题链接色后处理（色值单源 ThemeLinkColor.h）：setMarkdown 生成的链接字符格式只带
// anchor 属性、无显式前景色，渲染落 Qt 调色板默认蓝、与三主题脱节（用户实测深色主题
// 亮蓝刺眼）。setDefaultStyleSheet 对 setMarkdown 无效（QTextMarkdownImporter 不读它），
// 故在每次 markdown 写入后遍历文档，给全部 anchor fragment 显式 setForeground——
// 显式色恒赢调色板。调用点：setContent 与 finalizeStreamedText 的三处 setMarkdown 之后；
// 主题切换由 ChatSessionPage 的 bind extraRefresh 调 refreshThemeLinks() 全量重刷。
static void applyThemeLinkColor(QTextBrowser *view)
{
    if (!view || !view->document())
        return;
    const QColor link(ThemeLinkColor::hexFor(
        static_cast<int>(FluThemeUtils::getUtils()->getTheme())));
    if (!link.isValid())
        return;
    QTextDocument *doc = view->document();
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next())
    {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
        {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat fmt = fragment.charFormat();
            // markdown [text](url) 只产 anchorHref；isAnchor 认 Anchor 布尔位——两口径并查
            if (!fmt.isAnchor() && fmt.anchorHref().isEmpty())
                continue;
            QTextCharFormat patched = fmt;
            patched.setForeground(link);
            cursor.setPosition(fragment.position());
            cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            cursor.setCharFormat(patched);
        }
    }
    cursor.endEditBlock();
}

QTextBrowser *MessageBubbleWidget::makeTextView()
{
    auto *view = new BubbleBrowser(this);
    // objectName 保持 "msgBrowser"：noqss 对齐批后仅为可读性保留命名（原主题 QSS 按
    // 该名称及 role 动态属性着色，现由文件内 BubbleBrowser/applyRolePalette 承担），
    // 时间线新段与主视图共用同一套自绘链路
    view->setObjectName("msgBrowser");
    view->setFrameShape(QFrame::NoFrame);
    view->setOpenExternalLinks(true);
    // 键盘可达（P1-6）：QTextBrowser 默认 flags 含 LinksAccessibleByKeyboard，
    // 会把 focusPolicy 顶成 StrongFocus——于是每个气泡的每个文段都是一个 Tab 停靠点，
    // 长会话里 Tab 链随消息数线性膨胀，键盘用户永远走不到下一个控件。
    // 这里显式去掉键盘位（只留鼠标选中 + 鼠标点开外链），Qt 随之把 focusPolicy 降为
    // ClickFocus：不进 Tab 链，但点击后仍可框选复制、Cmd/Ctrl+A 语义不受影响。
    view->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    // 只读展示，undo/redo 栈纯属浪费（内存 P1）：QTextDocument 默认开启撤销栈，
    // 流式输出每来一个 delta 就 insertText 一次，每步的中间状态都会入栈 —— 一条长回复
    // 几千个 delta，栈里存的是同一段文字的几千个历史版本。气泡只读、从不撤销，禁用后
    // 内存随输出量线性增长的那一项直接归零（不影响选中/复制/外链点击）。
    view->setUndoRedoEnabled(false);

    // 文档内样式不在这里设：setDefaultStyleSheet 对 setMarkdown 无效
    // （QTextMarkdownImporter 不读它）。按用户裁决，引用块/代码块不做任何样式 ——
    // 原先的逐块回填（半透明底 + 灰斜体）已整体删除。唯一例外是链接前景色：
    // 不着色会落 Qt 调色板默认蓝、与三主题脱节（用户实测），由 applyThemeLinkColor
    // 在每次 markdown 写入后显式补色（色值单源 ThemeLinkColor.h，主题切换走
    // refreshThemeLinks 重刷）。

    // Prevent cursor navigation from exposing a hidden horizontal range.
    view->setLineWrapMode(QTextEdit::WidgetWidth);

    if (QScrollBar *hbar = view->horizontalScrollBar())
    {
        connect(hbar, &QScrollBar::valueChanged, this, [hbar](int value) {
            if (value != 0)
                hbar->setValue(0);
        });
    }

    connect(view, &QTextBrowser::customContextMenuRequested, this, [this, view](const QPoint &pos) {
        auto menu = new FluPMenu(this);

        auto addAction = [menu, view](FluAwesomeType icon, const QString &text, const QKeySequence &shortcut,
                                      bool enabled, const std::function<void()> &handler) {
            auto action = new FluAction(icon, text, menu);
            action->setShortcut(shortcut);
            action->setEnabled(enabled);
            menu->addAction(action);
            QObject::connect(action, &QAction::triggered, menu, handler);
        };

        // i18n 第八轮：源文本统一为中文（每次弹出重建，无需 LanguageChange 处理）
        addAction(FluAwesomeType::Copy, tr("复制"), QKeySequence::Copy,
                  view->textCursor().hasSelection(), [view]() { view->copy(); });
        addAction(FluAwesomeType::SelectAll, tr("全选"), QKeySequence::SelectAll,
                  !view->toPlainText().isEmpty(), [view]() { view->selectAll(); });

        menu->exec(view->mapToGlobal(pos));
        menu->deleteLater();
    });

    // Only listen to contentsChanged; defer to let document layout settle.
    // documentLayoutChanged is NOT connected — it fires on every setTextWidth
    // and causes recursion with QTextBrowser's internal viewport resizing.
    connect(view->document(), &QTextDocument::contentsChanged,
            this, &MessageBubbleWidget::scheduleSizeUpdate);

    m_textViews.append(view);
    return view;
}

void MessageBubbleWidget::refreshThemeLinks()
{
    // 主题切换重刷：全部文段视图（主视图 + 时间线各段）重设角色字色 palette +
    // 重跑链接前景色后处理（消费点 ChatSessionPage 的 followTheme refresh；
    // noqss 对齐批起本函数是气泡主题刷新的唯一入口）。
    for (QTextBrowser *view : m_textViews)
    {
        applyRolePalette(view);
        applyThemeLinkColor(view);
    }
}

void MessageBubbleWidget::rebuildAsTimeline()
{
    if (m_timeline)
        return;

    QLayout *oldLayout = layout();
    if (oldLayout)
    {
        oldLayout->removeWidget(m_content);
        delete oldLayout;
    }

    m_timeline = new QVBoxLayout(this);
    m_timeline->setContentsMargins(0, 0, 0, 0);
    m_timeline->setSpacing(8);
    m_timeline->addWidget(m_content);
    setLayout(m_timeline);
}

QTextBrowser *MessageBubbleWidget::ensureLiveView()
{
    if (m_liveView)
        return m_liveView;

    // 冻结发生在时间线模式下；非流式防御路径下可能仍是横向布局，先重建
    if (!m_timeline)
        rebuildAsTimeline();

    auto *view = makeTextView();
    view->setProperty("role", "Assistant");
    view->setMaximumWidth(QWIDGETSIZE_MAX);
    view->document()->setDocumentMargin(4);
    view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    applyRolePalette(view); // noqss 对齐批：原 style()->polish(view) 随 QSS 退役
    m_timeline->addWidget(view);

    m_liveView = view;
    // 此处**绝不**清 m_liveText：账本清零的唯一责任在各冻结点（它们成对做
    // 「归档 + m_liveView = nullptr + m_liveText.clear()」），本函数只是视图分配器。
    // 曾经顺手 clear() 是「回复开头被吞几个字」的直接成因——appendText 先累加再取视图，
    // 段首那一帧增量刚写进账本就被新建分支抹掉，视图里却有；收流时
    // finalizeStreamedText 按账本 setMarkdown 重刷整段，段首那几个字凭空消失。
    // 且只在「上一段已冻结」的气泡上复现（带工具块/思考块/权限卡的真实回复几乎必有）。
    return m_liveView;
}

void MessageBubbleWidget::setRole(Role role)
{
    m_role = role;

    const char *roleName = (m_role == User) ? "User" : "Assistant";
    m_content->setProperty("role", roleName);
    // noqss 对齐批：原 unpolish/polish 喂 QSS 属性选择器的链路随页面 QSS 退役，
    // 改现取主题重设角色字色 palette + 重绘（底色由 BubbleBrowser::paintEvent 现取）
    applyRolePalette(m_content);

    if (m_role == User)
    {
        m_content->setMaximumWidth(QWIDGETSIZE_MAX);
        m_content->document()->setDocumentMargin(10);
    }
    else
    {
        m_content->setMaximumWidth(QWIDGETSIZE_MAX);
        m_content->document()->setDocumentMargin(4);
    }

    updateSize();
}

void MessageBubbleWidget::setContent(const QString &content, bool asMarkdown)
{
    // 正文写入即令测量缓存失效（updateSize 的「可用宽+字体」键只看宽度与字体，
    // 不看文本；文本是唯一另一维输入，必须在此显式作废）
    m_lastMeasuredW = -1;

    // User 支路本就纯文本；Assistant 只在 asMarkdown 时才过 markdown 解析器。
    // 本地回显走 !asMarkdown：见 .h 声明处（软换行折叠 + 强调语法误改写）。
    if (m_role == User || !asMarkdown)
        m_content->setPlainText(content);
    else
    {
        m_content->setMarkdown(content);
        applyThemeLinkColor(m_content); // 链接前景色随主题（Qt 默认调色板蓝与主题脱节，见函数注释）
    }

    // Defer measurement so the document finishes its internal layout pass
    // before we measure idealWidth / document size.
    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendImages(const QList<QPixmap> &images, int intendedCount)
{
    if (images.isEmpty() && intendedCount <= 0)
        return;

    QTextCursor cursor(m_content->document());
    cursor.movePosition(QTextCursor::End);

    // 图片必须各占**一个零边距块**，不能像此前那样 `<br/>` + 内联插进正文那个块里：
    // Qt 把内联图挂在**文字基线**上，块高随即被撑到图高，正文浮在顶端、图下方与
    // 文字下方各空出一整行——这就是「图片与气泡之间距离很大」的成因。`<br/>` 本身
    // 又额外贡献一个空行，两处叠起来更明显。
    // 对齐跟气泡同侧：User 气泡靠右、正文比图宽时左对齐的图右边会留一大片空白。
    const QString alignment = m_role == User ? QStringLiteral("right") : QStringLiteral("left");

    int blockWidth = 0;
    const int capWidth = UiScale::scaled(LayoutConst::kImageMaxDisplayWidth);
    for (int index = 0; index < images.size(); ++index) {
        const QPixmap &pixmap = images.at(index);
        if (pixmap.isNull())
            continue;
        // 资源挂在 document 自己的表上，不写临时文件：本气泡从不落盘，
        // 也不该为一张缩略图在会话目录里留一份与历史无关的副本。
        const QString name = QStringLiteral("lite-attach-%1").arg(index);
        m_content->document()->addResource(QTextDocument::ImageResource, QUrl(name), pixmap);
        // 只给 width、不给 height：Qt 按原比例缩。原图比上限窄时**不放大**（放大只会糊）。
        const int display = qMax(1, qMin(pixmap.width(), capWidth));
        blockWidth = qMax(blockWidth, display);
        cursor.insertHtml(imageBlockHtml(
            QStringLiteral("<img src=\"%1\" width=\"%2\"/>").arg(name).arg(display), alignment));
    }

    if (blockWidth > 0)
        m_imagesBlockWidth = qMax(m_imagesBlockWidth, blockWidth);

    // 解不出来的那些必须留一条可见痕（发布包缺 qwebp、附件文件被外部删掉两类）。
    // 什么都不写等于骗用户「这条消息没有图」，而图确实随请求发出去了。
    if (intendedCount > images.size()) {
        cursor.insertHtml(markerBlockHtml(tr("[图片未能显示]"), alignment));
    }

    // 文档变了必须作废测量键：User 支路那把「可用宽 + 字体」二元组缓存不看文档内容，
    // 不作废的话刚追加的图不会参与宽高计算（气泡停在原尺寸）。
    m_lastMeasuredW = -1;
    scheduleSizeUpdate();
}

QString MessageBubbleWidget::content() const
{
    // 时间线模式：正文按段顺序合并；单视图模式：直接取主视图 markdown
    if (m_timeline || !m_textRuns.isEmpty())
    {
        QStringList parts;
        for (const TextRun &run : m_textRuns)
        {
            if (!run.markdown.trimmed().isEmpty())
                parts << run.markdown;
        }
        if (!m_liveText.trimmed().isEmpty())
            parts << m_liveText;
        return parts.join(QStringLiteral("\n\n"));
    }
    return m_content->toMarkdown();
}

void MessageBubbleWidget::refreshSize()
{
    scheduleSizeUpdate();
}

void MessageBubbleWidget::startStreaming(const QString &placeholder)
{
    m_streaming = true;
    m_liveText.clear();
    m_thinkingRunning = false;
    m_liveThinking = nullptr;
    // 正文重写 + 新一轮定稿：渲染旗标与测量缓存一并作废（缓存键只看宽度+字体，
    // 不含文本，占位文案写进来必须手动失效，否则新段沿用上一轮的尺寸结论）
    m_plainRendered = false;
    m_lastMeasuredW = -1;
    m_content->setPlainText(placeholder);
    m_liveView = m_content;
    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendThinkingText(const QString &delta)
{
    if (!m_streaming || delta.isEmpty())
        return;

    // 新思考区间开始（首轮，或工具/正文打断后重新开始的下一轮）：本轮独立计时
    if (!m_thinkingRunning)
    {
        m_thinkingTimer.start();
        m_thinkingRunning = true;

        rebuildAsTimeline();

        // 冻结上一正文段（与 appendToolExecution 同一套约定）：
        // 后续正文经 ensureLiveView 在思考块之后另起新段，保证时间线因果顺序
        dropPlaceholder();   // B2：段若仅剩占位文案则清空→按空段收起，不把占位冻结进归档
        if (m_liveView)
        {
            if (m_liveView->document()->isEmpty())
                m_liveView->hide();
            else
                m_textRuns.append({m_liveText, m_liveView});
            m_liveView = nullptr;
            m_liveText.clear();
        }

        // 每轮思考独立建块并按到达顺序插入时间线：
        // 首轮置顶（此时尚无正文/工具，空主视图收起不占位）；
        // 后续轮次追加到当前位置（上一 ToolBlock/正文段之后）
        auto *block = new ThinkingBlock(this);
        if (!m_liveThinking)
            m_timeline->insertWidget(0, block);
        else
            m_timeline->addWidget(block);
        m_liveThinking = block;
        m_liveThinking->startLive();   // 头部切「思考中」，块保持折叠，增量走头部预览行
        m_liveThinkingCurrentRequest = true; // 本块归当前请求（重试复位时才撤）
    }

    m_liveThinking->appendLiveText(delta);

    scheduleStreamResize();
}

void MessageBubbleWidget::appendHistoryThinkingText(const QString &text)
{
    // Only assistant bubbles carry a thinking timeline; user bubbles ignore defensively
    if (m_role != Assistant || text.isEmpty())
        return;

    rebuildAsTimeline();

    // Unlike the live appendThinkingText path, do NOT freeze the current text
    // segment here. Replay renders this round's body into the still-live main
    // view (m_content) right after the thinking block, which is exactly the
    // proven pre-fix replay text path; freezing would hide m_content and push
    // the body into a freshly created segment view that replay's synchronous,
    // timer-stopped measurement never sized — the source of the vanished body.
    //
    // Arrival-order discipline still matches live: the first thinking round is
    // pinned at timeline index 0 (above the main body view), later rounds
    // append at the current timeline end (after the previous round's tool
    // blocks, since appendToolExecution already froze/hid m_content so the next
    // body opens a fresh segment appended after this block). m_liveThinking
    // tracks round identity only — m_thinkingRunning stays false so
    // stopThinkingInterval never fires here.
    auto *block = new ThinkingBlock(this);
    block->setThinkingContent(text);
    block->finishWithoutDuration();
    if (!m_liveThinking)
        m_timeline->insertWidget(0, block);
    else
        m_timeline->addWidget(block);
    m_liveThinking = block;

    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendText(const QString &delta)
{
    if (!m_streaming || delta.isEmpty())
        return;

    // 思考阶段结束（正文开始），暂停计时
    stopThinkingInterval();

    // B2：首个正文增量清除占位文案（此时 m_liveText 仍空，占位未入正文）
    dropPlaceholder();

    // 先取视图、后写账本，顺序不可颠倒。ensureLiveView 在「上一段已冻结」时会新建视图，
    // 若先 m_liveText += delta 再建视图，新建分支里任何一次账本重置都会吞掉段首那一帧
    // ——视图靠 insertText 仍显示着它，收流时 finalizeStreamedText 却按
    // setMarkdown(m_liveText) 整段重刷，那几个字就再也回不来了（用户所见「回复开头被吞」，
    // 只在带思考块/工具块的气泡上复现，真实回复几乎必有，故普遍）。
    QTextBrowser *view = ensureLiveView();

    m_liveText += delta;

    // 默认格式追加，继承主题文本色
    QTextCursor cur = view->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertText(delta);

    scheduleStreamResize();
}

void MessageBubbleWidget::resetLiveStream()
{
    // 传输层重试（QOpenAi::scheduleRetry：idle 静默超时 / 429·5xx）会清空自己的 content/thinking
    // 并从零重收，但新 attempt 的增量仍经 appendText/appendThinkingText 落到同一气泡——不复位则
    // 终局气泡 = 半截 + 完整。本函数只撤**当前请求**已到达的产物；之前请求的冻结段
    // （m_textRuns）与时间线里的 ToolBlock / 权限卡一律不动。
    if (!m_streaming)
        return;
    // 思考：先停计时（块若随后被移除，标题切换无意义，但计时器必须在此停），再按归属旗决定撤不撤
    stopThinkingInterval();
    if (m_liveThinking && m_liveThinkingCurrentRequest)
    {
        if (m_timeline)
            m_timeline->removeWidget(m_liveThinking);
        m_liveThinking->deleteLater();
        m_liveThinking = nullptr;
    }
    m_liveThinkingCurrentRequest = false;
    // 正文段：视图清空必配账本清零（三条 durable 之三），两者在同一处成对完成；
    // 视图本身保留不隐藏——ensureLiveView 复用非空指针，隐藏后新增量会写进看不见的视图。
    if (m_liveView)
    {
        m_liveView->clear();
        m_liveText.clear();
    }
    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendToolExecution(const QString &toolName, const QString &summary, const QString &output,
                                              bool ok)
{
    // 仅助手气泡承载工具时间线；用户气泡防御性忽略
    if (m_role != Assistant)
        return;

    // 记忆提取结果卡：live 进度卡还挂在时间线上则就地收终态（标题切「已记忆」、
    // 停轮播），不再另起新块；后续合并卡到达时 m_liveMemoryBlock 已空，照常追加
    m_liveThinkingCurrentRequest = false; // 工具块是请求边界：之后的思考块才归下一个请求
    if (m_liveMemoryBlock && toolName == QLatin1String("memory"))
    {
        stopThinkingInterval();
        m_liveMemoryBlock->setToolExecution(toolName, summary, output, ok);
        m_liveMemoryBlock = nullptr;
        scheduleSizeUpdate();
        return;
    }

    // task 终态：在途 live 进度卡就地收口（setToolExecution 重组「进度段+分隔+结果」），
    // 收口后按家族惯例折叠——展开回看执行轨迹的入口仍在头部；无进度卡（子代理未调用
    // 任何工具即产出）走下方常规新起块路径，行为与旧版逐字一致
    if (m_liveTaskBlock && toolName == QLatin1String("task"))
    {
        stopThinkingInterval();
        m_liveTaskBlock->setToolExecution(toolName, summary, output, ok);
        m_liveTaskBlock->setExpanded(false);
        m_liveTaskBlock = nullptr;
        scheduleSizeUpdate();
        return;
    }

    // 常规工具事前 live 卡（toolStarted 经 appendToolStart 挂入）就地收口：同名即
    // 匹配（串行执行契约 runNextTool takeAt(0) 逐个、上卡未收口不会发下一个
    // toolStarted；无 callId 为既有限制）。setToolExecution 内部 stopLiveTimer 停
    // 轮播、切完成/失败词条并亮 ✓/✕ 字形；保持折叠一行形态
    if (m_liveToolBlock && toolName == m_liveToolName)
    {
        stopThinkingInterval();
        m_liveToolBlock->setToolExecution(toolName, summary, output, ok);
        m_liveToolBlock = nullptr;
        m_liveToolName.clear();
        scheduleSizeUpdate();
        return;
    }

    // 等待工具结果的这段时间不计入思考耗时
    stopThinkingInterval();

    rebuildAsTimeline();

    // 冻结当前流式段：有可见内容（思考或正文）则归档，空段直接收起，
    // 后续增量经 ensureLiveView 在工具块之后另起新段，保证时间线顺序
    dropPlaceholder();   // B2：段若仅剩占位文案则清空，不把占位冻结进归档
    if (m_liveView)
    {
        if (m_liveView->document()->isEmpty())
            m_liveView->hide();
        else
            m_textRuns.append({m_liveText, m_liveView});
        m_liveView = nullptr;
        m_liveText.clear();
    }

    // 错配防御（理论不发生）：槽位被异名在途卡占用（toolStarted 与终态间断裂等
    // 极端序列），旧卡留待 finishStreaming 兜底收「已停止」，本卡照常新建
    auto *block = new ToolBlock(this);
    block->setToolExecution(toolName, summary, output, ok);
    block->setExpanded(false);
    m_timeline->addWidget(block);

    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendTimelineSection(QWidget *section)
{
    // 仅助手气泡承载时间线嵌入件；空指针/用户气泡防御性忽略（调用方兜底插位）
    if (m_role != Assistant || !section)
        return;

    // 嵌入件到达时思考输出已结束：结算本轮思考区间（幂等，无进行中区间为 no-op），
    // 保证思考块先于插入件收终态
    stopThinkingInterval();

    rebuildAsTimeline();

    // 冻结当前流式段（与 appendToolExecution 同一套约定）：后续正文经
    // ensureLiveView 在插入件之后另起新段，保证时间线因果顺序
    dropPlaceholder();   // B2：段若仅剩占位文案则清空，不把占位冻结进归档
    if (m_liveView)
    {
        if (m_liveView->document()->isEmpty())
            m_liveView->hide();
        else
            m_textRuns.append({m_liveText, m_liveView});
        m_liveView = nullptr;
        m_liveText.clear();
    }

    m_timeline->addWidget(section);

    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendPermissionCard(QWidget *card)
{
    // 权限卡与任务快照卡同款时间线嵌入件：机制单源收敛到 appendTimelineSection
    appendTimelineSection(card);
}

void MessageBubbleWidget::appendMemoryProgress()
{
    // 仅助手气泡承载记忆时间线；用户气泡防御性忽略
    if (m_role != Assistant)
        return;

    // 正文先定稿：记忆提取/合并是阻塞调用（秒级到分钟级），不能让长文本
    // 停留纯文本态等 finished
    finalizeStreamedText();

    rebuildAsTimeline();

    // 冻结当前流式段（防御：finalizeStreamedText 的时间线分支已归档则 no-op；
    // 无 timeline 分支定稿后 m_liveView 仍指向主视图，与 appendToolExecution
    // 同一套约定归档，保证 live 卡挂在已渲染正文之后）
    dropPlaceholder();   // B2：段若仅剩占位文案则清空，不把占位冻结进归档
    if (m_liveView)
    {
        if (m_liveView->document()->isEmpty())
            m_liveView->hide();
        else
            // rendered 取 m_plainRendered：上面 finalizeStreamedText 若走的是非时间线分支，
            // 本段（即主视图）已经 setMarkdown 过一次，归档时带上已渲染态，收流时
            // finishStreaming 的第二次 finalize 才不会把整篇 markdown 重渲染第二遍。
            // 其余 8 处冻结点都在 finalize 之前，m_plainRendered 恒 false，无需同改。
            m_textRuns.append({m_liveText, m_liveView, m_plainRendered});
        m_liveView = nullptr;
        m_liveText.clear();
    }

    auto *block = new ToolBlock(this);
    block->startLive(tr("记忆整理中"));
    m_timeline->addWidget(block);
    m_liveMemoryBlock = block;

    scheduleSizeUpdate();
}

void MessageBubbleWidget::appendSubagentProgress(int turnNo, const QString &toolName, const QString &summary)
{
    // 仅助手气泡承载子代理进度；用户气泡防御性忽略
    if (m_role != Assistant)
        return;

    // 首行：与 appendToolExecution 同套冻结-建卡链（工具执行在回合中途，正文段还需
    // 在其后续写，不做 finalizeStreamedText——定稿时机仍归 finished/记忆相位）
    if (!m_liveTaskBlock)
    {
        stopThinkingInterval();
        rebuildAsTimeline();

        dropPlaceholder();   // B2：段若仅剩占位文案则清空，不把占位冻结进归档
        if (m_liveView)
        {
            if (m_liveView->document()->isEmpty())
                m_liveView->hide();
            else
                m_textRuns.append({m_liveText, m_liveView});
            m_liveView = nullptr;
            m_liveText.clear();
        }

        auto *block = new ToolBlock(this);
        block->startTaskLive();
        m_timeline->addWidget(block);
        m_liveTaskBlock = block;
    }

    m_liveTaskBlock->appendSubagentProgress(turnNo, toolName, summary);
    scheduleSizeUpdate();
}

ToolBlock *MessageBubbleWidget::ensureTeammateCard(const QString &teammateName)
{
    // 仅助手气泡承载队友卡；用户气泡防御性忽略（调用方据 nullptr 不落账）
    if (m_role != Assistant)
        return nullptr;

    // 冻结-建卡链与 appendSubagentProgress 同套。差异（刻意）：不占 m_liveTaskBlock
    // 单槽——队友卡生命周期跨 Lead 回合（settle 三通道由页面按名表驱动），
    // 不归 finishStreaming/appendToolExecution 清算。
    stopThinkingInterval();
    rebuildAsTimeline();

    dropPlaceholder();   // B2：段若仅剩占位文案则清空，不把占位冻结进归档
    if (m_liveView)
    {
        if (m_liveView->document()->isEmpty())
            m_liveView->hide();
        else
            m_textRuns.append({m_liveText, m_liveView});
        m_liveView = nullptr;
        m_liveText.clear();
    }

    auto *block = new ToolBlock(this);
    block->startTeammateLive(teammateName);
    m_timeline->addWidget(block);

    scheduleSizeUpdate();
    return block;
}

void MessageBubbleWidget::appendToolStart(const QString &toolName, const QString &summary)
{
    // 仅助手气泡承载事前 live 卡；用户气泡防御性忽略
    if (m_role != Assistant)
        return;
    m_liveThinkingCurrentRequest = false; // 工具块是请求边界（同 appendToolExecution）

    // memory 无 toolStarted 语义（批尾 sink 直发终态，AgentLoop 已不发本信号）：防御跳过。
    // compact 自 s18 起**要发**事前卡（摘要侧链挂起前由 CompactManager phaseSink 经宿主
    // 发 toolStarted("compact", 档位)），故本闸只留 memory——压缩期间界面不再空转。
    if (toolName == QLatin1String("memory"))
        return;

    // task：挂/复用「子代理执行中」进度卡（与 appendSubagentProgress 共槽幂等，
    // 后续进度行由该信号自然附着；终态 appendToolExecution 就地收口）
    if (toolName == QLatin1String("task"))
    {
        if (!m_liveTaskBlock)
        {
            stopThinkingInterval();
            rebuildAsTimeline();
            dropPlaceholder();
            if (m_liveView)
            {
                if (m_liveView->document()->isEmpty())
                    m_liveView->hide();
                else
                    m_textRuns.append({m_liveText, m_liveView});
                m_liveView = nullptr;
                m_liveText.clear();
            }

            auto *block = new ToolBlock(this);
            block->startTaskLive();
            m_timeline->addWidget(block);
            m_liveTaskBlock = block;
        }
        scheduleSizeUpdate();
        return;
    }

    // 常规工具：同名防重（询问批准续跑时 toolStarted 可能二次到达）
    if (m_liveToolBlock && m_liveToolName == toolName)
        return;

    // 异名在途卡（理论不发生：串行契约下上卡必已被同名终态收口）：先收「已停止」
    // 再建新卡，防轮播永转
    if (m_liveToolBlock)
    {
        m_liveToolBlock->finishToolLiveAborted();
        m_liveToolBlock = nullptr;
        m_liveToolName.clear();
    }

    // 与 appendToolExecution 同套冻结-建卡链：事前卡定格在「当时」时间线位置，
    // 后续思考/正文另起新段出现在其下方
    stopThinkingInterval();
    rebuildAsTimeline();
    dropPlaceholder();
    if (m_liveView)
    {
        if (m_liveView->document()->isEmpty())
            m_liveView->hide();
        else
            m_textRuns.append({m_liveText, m_liveView});
        m_liveView = nullptr;
        m_liveText.clear();
    }

    auto *block = new ToolBlock(this);
    block->startToolLive(toolName, summary);
    m_timeline->addWidget(block);
    m_liveToolBlock = block;
    m_liveToolName = toolName;

    scheduleSizeUpdate();
}

void MessageBubbleWidget::dropPlaceholder()
{
    // B2：占位文案（startStreaming("处理中…")）仅是首事件到达前的观饰。当前段
    // 正文尚未开始（m_liveText 空）而视图却非空 → 内容必为占位，清空之，令
    // 各冻结点按「空段」收起、正文增量从干净视图续写
    if (m_liveView && m_liveText.isEmpty() && !m_liveView->document()->isEmpty())
        m_liveView->clear();
}

void MessageBubbleWidget::finalizeStreamedText()
{
    // 思考收尾：若仍处思考区间则结算本轮耗时，思考块切终态标题并折叠（幂等）
    stopThinkingInterval();

    if (!m_timeline)
    {
        // 无思考、无工具块：直接渲染正文 markdown（保持原横向布局）。
        // 本函数一回合内被调两次（记忆相位 appendMemoryProgress + 收流 finishStreaming），
        // 无旗标则整篇 setMarkdown 重建两遍——长回答末尾可见地「顿一下」。
        if (!m_plainRendered)
        {
            m_content->setMarkdown(m_liveText);
            applyThemeLinkColor(m_content);
            m_plainRendered = true;
            m_lastMeasuredW = -1;   // markdown 重建改变文档高度，宽度键必须作废
        }
        scheduleSizeUpdate();
        return;
    }

    // 收尾未冻结的流式段：归档后统一按 markdown 重建
    if (m_liveView)
    {
        m_textRuns.append({m_liveText, m_liveView});
        m_liveView = nullptr;
        m_liveText.clear();
    }

    bool anyRendered = false;
    for (TextRun &run : m_textRuns)
    {
        if (run.markdown.trimmed().isEmpty())
            run.view->hide();   // 空文本段（思考不再经过正文视图，此处只会是占位残留）：收起不占位
        else if (!run.rendered)
        {
            run.view->setMarkdown(run.markdown);
            applyThemeLinkColor(run.view);
            run.rendered = true;
            anyRendered = true;
        }
    }

    // 只要本帧真的重建过段落文档，宽度键必须作废：appendMemoryProgress 是在
    // m_streaming 仍为 true 时调本函数的，而 updateSize 的助手支路在「流式期 + 列宽未变」
    // 下只测 m_liveView——此刻 m_liveView 已被归档置空，若不作废就一段都不会重测，
    // 重渲染后的 markdown 高度永远留在流式期的旧值上。
    if (anyRendered)
        m_lastMeasuredW = -1;

    // 思考块已在流式期间就地创建并收终态，不再重建（避免重复渲染与闪烁）

    scheduleSizeUpdate();
}

void MessageBubbleWidget::finishStreaming()
{
    m_streaming = false;
    if (m_streamResizeTimer)
        m_streamResizeTimer->stop();

    // 记忆沉淀无新增（stored=0，无结果卡就地切换）：收口 live 进度卡，不留空壳
    if (m_liveMemoryBlock)
    {
        m_timeline->removeWidget(m_liveMemoryBlock);
        m_liveMemoryBlock->deleteLater();
        m_liveMemoryBlock = nullptr;
    }

    // task live 进度卡兜底收口（stop/error 终局：cancelSubAgent 不发 task 结果，
    // appendToolExecution 的就地收口路径永不到达）——与记忆空壳不同，本卡携带进度
    // 日志，切「已中断」终态折叠保留，不删卡
    if (m_liveTaskBlock)
    {
        m_liveTaskBlock->finishTaskLiveAborted();
        m_liveTaskBlock = nullptr;
    }

    // 常规工具事前 live 卡兜底收口（B5：stop/error 终局不发 toolOutputReady，
    // 在途卡不得永转）：切「已停止」+灰字形折叠留痕，与 task 卡同纪律
    if (m_liveToolBlock)
    {
        m_liveToolBlock->finishToolLiveAborted();
        m_liveToolBlock = nullptr;
        m_liveToolName.clear();
    }

    finalizeStreamedText();
}

void MessageBubbleWidget::stopThinkingInterval()
{
    if (!m_thinkingRunning)
        return;
    const int elapsedMs = int(m_thinkingTimer.elapsed());
    m_thinkingRunning = false;

    // 本轮思考区间结束（首个正文增量 / 工具到达 / 流收尾三种判定时机）：
    // 本轮思考块标题切「思考了 N 秒」（N 为本轮耗时），块保持折叠，全文待用户展开
    if (m_liveThinking)
        m_liveThinking->stopLive(elapsedMs / 1000);
}

void MessageBubbleWidget::scheduleSizeUpdate()
{
    // 去抖合并：同一事件循环轮次内已排队则跳过。
    // 原先 12 处 singleShot(0, updateSize) 在一帧内多事件（contentsChanged/
    // 新块插入/重试）各排一次全量测量，现在合并为一次；回调先清守卫再测量，
    // updateSize 内部的 availW<=0 重试路径因此仍能在下一轮正常排队
    if (m_sizeUpdatePending)
        return;
    m_sizeUpdatePending = true;
    QTimer::singleShot(0, this, [this]() {
        m_sizeUpdatePending = false;
        updateSize();
    });
}

void MessageBubbleWidget::scheduleStreamResize()
{
    // 节流：timer 未激活才启动，timeout 时执行 updateSize
    if (m_streamResizeTimer && !m_streamResizeTimer->isActive())
        m_streamResizeTimer->start();
}

bool MessageBubbleWidget::eventFilter(QObject *watched, QEvent *event)
{
    // 仅宽度变化才重测：流式期本气泡长高会带动父件（FluVScrollView 的 contextWidget，
    // setWidgetResizable 下与 viewport 同步）resize，若无判据，整列用户气泡每 50ms
    // 各跑一遍「全文 toPlainText + split + 逐行 horizontalAdvance」，是 O(气泡数×行数)
    // 的每拍固定开销。判据与 resizeEvent 同口径。
    if (watched == parentWidget() && event->type() == QEvent::Resize
        && !m_measureSuppressed)
    {
        auto *re = static_cast<QResizeEvent *>(event);
        if (re->size().width() != re->oldSize().width())
            refreshSize();
    }

    return FluWidget::eventFilter(watched, event);
}

void MessageBubbleWidget::resizeEvent(QResizeEvent *event)
{
    FluWidget::resizeEvent(event);
    // 宽度未变（ThinkingBlock/ToolBlock 动画期父链同步 resize 仅改高度）跳过正文重测，
    // 避免每帧 markdown 文档重排引入布局噪声
    if (m_content && m_content->document() && event->size().width() != event->oldSize().width()
        && !m_measureSuppressed)
        updateSize();
}

void MessageBubbleWidget::updateSize()
{
    if (m_updatingSize)
        return;
    m_updatingSize = true;

    // 流式期间每段增量都会触发 contentsChanged → updateSize，
    // 节流定时器已挂起时直接跳过，由 timer timeout 统一测量
    if (m_streaming && m_streamResizeTimer && m_streamResizeTimer->isActive())
    {
        m_updatingSize = false;
        return;
    }

    QTextDocument *doc = m_content->document();
    if (!doc)
    {
        m_updatingSize = false;
        return;
    }

    if (m_role == User)
    {
        // 过滤器只挂一次：本泡构造期 parent 是页面、addWidget 后被 reparent 到滚动区
        // contextWidget，旧父件上那份必须摘掉——否则同一 Resize 事件被投递多次，且
        // 页面级过滤器永不摘除（全仓无 removeEventFilter 调用点）
        if (QWidget *pw = parentWidget())
        {
            if (pw != m_filterParent)
            {
                if (m_filterParent)
                    m_filterParent->removeEventFilter(this);
                pw->installEventFilter(this);
                m_filterParent = pw;
            }
        }

        int availW = availableContentWidth(this);
        availW *= LayoutConst::kMsgColWidthFactor;
        if (availW <= 0)
        {
            m_updatingSize = false;
            scheduleSizeUpdate();
            return;
        }

        // 用户气泡正文一经 setContent 即不再变（唯一文本写入口，见该函数失效），
        // 故「可用宽 + 字体」二元组未变 ⇒ 测量结论必未变，整段跳过：
        // 省掉全文 toPlainText + split + 逐行 horizontalAdvance 的 O(行数) 重扫。
        // 字体入键：主题切换可能改 msgBrowser 字体，只比宽度会把尺寸钉死在旧字体上。
        const QFont curFont = m_content->font();
        if (availW == m_lastMeasuredW && curFont == m_lastMeasuredFont)
        {
            m_updatingSize = false;
            return;
        }
        m_lastMeasuredW = availW;
        m_lastMeasuredFont = curFont;

        qreal margin = doc->documentMargin();

        QFontMetrics fm(m_content->font());
        qreal allTextWidth = 0;
        const QStringList lines = doc->toPlainText().split('\n');
        for (const QString &line : lines)
            allTextWidth = qMax(allTextWidth, qreal(fm.horizontalAdvance(line)));
        // s18.6：文档里的 `<img>` 不贡献任何 toPlainText 宽度，纯图消息会被量成
        // 「只有两份边距那么宽」于是图被裁成一条缝。图片段的显示宽度由 appendImages
        // 记在 m_imagesBlockWidth，在这里并入同一把尺。
        allTextWidth = qMax(allTextWidth, qreal(m_imagesBlockWidth));
        qreal allBubbleWidth = allTextWidth + 2.0 * margin;
        if (allBubbleWidth > availW)
        {
            QSignalBlocker blocker(doc);
            doc->setTextWidth(availW);
            QSizeF docSize = doc->size();
            m_content->setFixedSize(availW, qCeil(docSize.height()));
        }
        else
        {
            // Text fits within available width — use QFontMetrics measurement
            // directly. doc->idealWidth() can return 0 before the document
            // layout has fully settled, so we avoid relying on it here.
            QSignalBlocker blocker(doc);
            qreal finalW = qCeil(allBubbleWidth);
            doc->setTextWidth(finalW);
            QSizeF docSize = doc->size();
            m_content->setFixedSize(finalW, qCeil(docSize.height()));
        }
    }
    else
    {
        int availW = availableContentWidth(this);
        if (availW <= 0)
        {
            // Viewport not yet realized — retry on next event loop tick
            m_updatingSize = false;
            scheduleSizeUpdate();
            return;
        }

        // 逐段测量所有可见的文段视图（工具块会把正文切成多段；
        // 思考块不在 m_textViews 中，其高度由自身测量/动画机制管理）
        // 流式期间只有「当前段」在长高：已冻结段的文档与尺寸均未变，跳过可把每拍
        // O(全部段数) 收敛为 O(1)（段数 = 工具轮数，随回合线性增长）。
        // 但列宽一变（拖窗口/侧栏切换）全部段都要按新宽重排，故宽度入判定键。
        const bool widthChanged = (availW != m_lastMeasuredW);
        m_lastMeasuredW = availW;
        for (QTextBrowser *view : m_textViews)
        {
            if (!view || view->isHidden())
                continue;
            if (m_streaming && !widthChanged && view != m_liveView)
                continue;

            QTextDocument *viewDoc = view->document();
            if (!viewDoc)
                continue;

            {
                QSignalBlocker blocker(viewDoc);
                viewDoc->setTextWidth(availW);
            }
            QSizeF docSize = viewDoc->size();
            // 尺寸未变不重设：setFixedSize 每次都触发布局失效，回流式期即自我放大源
            const int h = qCeil(docSize.height());
            if (view->width() != availW || view->height() != h)
                view->setFixedSize(availW, h);
        }
    }

    m_updatingSize = false;
}
