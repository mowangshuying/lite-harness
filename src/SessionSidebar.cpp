#include "SessionSidebar.h"
#include "ThemeAware.h"
#include "LayoutConstants.h"
#include "AgentConstants.h" // B 方案：侧栏模型名 ref → 友好显示（modelDisplayFor）
#include "UiScale.h" // P0 字号缩放：节头/状态行/TODO 行高与字形位按启动倍率放大
#include "UsageTokens.h"   // 占用比例算术（usageRatio）——本节数字与占用条共用同一实现（一次计算喂两处）
#include "TodoState.h" // s18.9 渲染收口批：todo 三态归一抽头（tst_todostate 直测）

#include <QApplication>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QKeyEvent> // 侧栏节头键盘可达（P1-6）：Space/Enter 等价点击
#include <QLocale>
#include <QPainter>
#include <QPalette>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <FluThemeUtils.h>
#include <FluUtils.h>

// ============================================================================
// noqss 对齐批：侧栏全部配色（stylesheet/<theme>/SessionSidebar.qss 的 1:1 翻译）
// 与自绘件——面板底+顶线走主类 paintEvent；节头 hover/focus、占用条、状态行、
// TODO 行的圆角淡染由各自 paintEvent 承担；QLabel 文字走 palette。
// 滚动条为 SlimScrollBar（原 #sbScroll QScrollBar 组 QSS 规则的自绘等价）。
// ============================================================================

struct SidebarPalette
{
    QColor panelBg, panelTopLine;
    QColor panelTitle;
    QColor btnHoverBg, btnPressedBg;
    QColor sessTitle, sessModel;
    QColor separator;
    QColor scrollHandle;
    QColor headHoverBg, headFocusBg, headFocusBorder;
    QColor sectionTitle, sectionCount;
    QColor trackBg, fill, fillWarn;
    QColor numbers;
    QColor statusRunningBg, statusWaitingBg;
    QColor statusDot, statusText, statusRunningText, statusWaitingText;
    QColor rowMark, rowText;
    QColor rowActiveBg, rowActiveMark, rowActiveText;
    QColor rowDoneMark, rowDoneText;
    QColor rowFailedMark;
    QColor emptyHint;
    QColor footerDir, footerVersion;
};

SidebarPalette sidebarPalette(FluTheme theme)
{
    SidebarPalette c;
    switch (theme)
    {
    case FluTheme::Dark:
        c.panelBg = QColor(32, 32, 32);      c.panelTopLine = QColor(69, 69, 69);
        c.panelTitle = QColor(153, 153, 153);
        c.btnHoverBg = QColor(255, 255, 255, 16);  c.btnPressedBg = QColor(255, 255, 255, 28);
        c.sessTitle = QColor(220, 220, 220); c.sessModel = QColor(163, 163, 163);
        c.separator = QColor(255, 255, 255, 35);
        c.scrollHandle = QColor(255, 255, 255, 50);
        c.headHoverBg = QColor(255, 255, 255, 8);
        c.headFocusBg = QColor(118, 185, 237, 24); c.headFocusBorder = QColor(118, 185, 237);
        c.sectionTitle = QColor(153, 153, 153); c.sectionCount = QColor(163, 163, 163);
        c.trackBg = QColor(255, 255, 255, 18);
        c.fill = QColor(118, 185, 237);      c.fillWarn = QColor(255, 196, 10);
        c.numbers = QColor(153, 153, 153);
        c.statusRunningBg = QColor(118, 185, 237, 16); c.statusWaitingBg = QColor(255, 196, 10, 16);
        c.statusDot = QColor(163, 163, 163);
        c.statusText = QColor(153, 153, 153);
        c.statusRunningText = QColor(118, 185, 237); c.statusWaitingText = QColor(255, 214, 122);
        c.rowMark = QColor(163, 163, 163);   c.rowText = QColor(153, 153, 153);
        c.rowActiveBg = QColor(255, 196, 10, 14);
        c.rowActiveMark = QColor(255, 214, 122); c.rowActiveText = QColor(220, 220, 220);
        c.rowDoneMark = QColor(108, 203, 91); c.rowDoneText = QColor(163, 163, 163);
        c.rowFailedMark = QColor(255, 117, 117);
        c.emptyHint = QColor(153, 153, 153);
        c.footerDir = QColor(169, 169, 169); c.footerVersion = QColor(153, 153, 153);
        break;
    case FluTheme::AtomOneDark:
        c.panelBg = QColor(33, 37, 43);      c.panelTopLine = QColor(71, 74, 79);
        c.panelTitle = QColor(171, 178, 191);
        c.btnHoverBg = QColor(255, 255, 255, 14);  c.btnPressedBg = QColor(255, 255, 255, 24);
        c.sessTitle = QColor(210, 214, 222); c.sessModel = QColor(147, 157, 167);
        c.separator = QColor(71, 74, 79);
        c.scrollHandle = QColor(255, 255, 255, 40);
        c.headHoverBg = QColor(255, 255, 255, 8);
        c.headFocusBg = QColor(82, 139, 255, 24);  c.headFocusBorder = QColor(82, 139, 255);
        c.sectionTitle = QColor(171, 178, 191); c.sectionCount = QColor(147, 157, 167);
        c.trackBg = QColor(255, 255, 255, 16);
        c.fill = QColor(82, 139, 255);       c.fillWarn = QColor(229, 192, 123);
        c.numbers = QColor(171, 178, 191);
        c.statusRunningBg = QColor(82, 139, 255, 18); c.statusWaitingBg = QColor(229, 192, 123, 16);
        c.statusDot = QColor(147, 157, 167);
        c.statusText = QColor(171, 178, 191);
        c.statusRunningText = QColor(92, 156, 255); c.statusWaitingText = QColor(229, 192, 123);
        c.rowMark = QColor(147, 157, 167);   c.rowText = QColor(171, 178, 191);
        c.rowActiveBg = QColor(229, 192, 123, 14);
        c.rowActiveMark = QColor(229, 192, 123); c.rowActiveText = QColor(212, 216, 224);
        c.rowDoneMark = QColor(152, 195, 121); c.rowDoneText = QColor(147, 157, 167);
        c.rowFailedMark = QColor(242, 117, 126);
        c.emptyHint = QColor(147, 157, 167);
        c.footerDir = QColor(147, 157, 167); c.footerVersion = QColor(147, 157, 167);
        break;
    case FluTheme::Light:
    default:
        c.panelBg = QColor(243, 243, 243);   c.panelTopLine = QColor(229, 229, 229);
        c.panelTitle = QColor(96, 96, 96);
        c.btnHoverBg = QColor(0, 0, 0, 18);  c.btnPressedBg = QColor(0, 0, 0, 32);
        c.sessTitle = QColor(60, 60, 60);    c.sessModel = QColor(92, 92, 92);
        c.separator = QColor(0, 0, 0, 40);
        c.scrollHandle = QColor(0, 0, 0, 42);
        c.headHoverBg = QColor(0, 0, 0, 8);
        c.headFocusBg = QColor(0, 90, 158, 18);  c.headFocusBorder = QColor(0, 90, 158);
        c.sectionTitle = QColor(96, 96, 96);  c.sectionCount = QColor(92, 92, 92);
        c.trackBg = QColor(0, 0, 0, 20);
        c.fill = QColor(0, 90, 158);         c.fillWarn = QColor(194, 127, 0);
        c.numbers = QColor(96, 96, 96);
        c.statusRunningBg = QColor(0, 90, 158, 14); c.statusWaitingBg = QColor(194, 127, 0, 16);
        c.statusDot = QColor(92, 92, 92);
        c.statusText = QColor(96, 96, 96);
        c.statusRunningText = QColor(0, 90, 158); c.statusWaitingText = QColor(157, 93, 0);
        c.rowMark = QColor(92, 92, 92);      c.rowText = QColor(96, 96, 96);
        c.rowActiveBg = QColor(194, 127, 0, 14);
        c.rowActiveMark = QColor(157, 93, 0); c.rowActiveText = QColor(60, 60, 60);
        c.rowDoneMark = QColor(16, 124, 16); c.rowDoneText = QColor(92, 92, 92);
        c.rowFailedMark = QColor(196, 43, 44);
        c.emptyHint = QColor(104, 104, 104);
        c.footerDir = QColor(110, 110, 110); c.footerVersion = QColor(104, 104, 104);
        break;
    }
    return c;
}

// 面板收起钮（文件内辅助类，**刻意不带 Q_OBJECT**：无信号槽省 moc）。原
// #sidebarHideBtn 的 transparent 底/border:none/border-radius:4px/padding:2px +
// :hover/:pressed 淡染随 QSS 退役——QToolButton 裸奔走原生 QStyle 会画出与面板底
// 不一致的圆角浅底（真机实证），常态透明 + hover/pressed 淡染（色板
// btnHoverBg/btnPressedBg——批 1 备了三态但消费点漏接）由本类 paintEvent 现取。
class HideButton : public QToolButton
{
public:
    explicit HideButton(QWidget* parent = nullptr) : QToolButton(parent) {}

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (isDown() || underMouse())
        {
            p.setPen(Qt::NoPen);
            p.setBrush(isDown() ? pal.btnPressedBg : pal.btnHoverBg);
            p.drawRoundedRect(rect(), 4, 4);
        }
        const QPixmap pm = icon().pixmap(iconSize());
        if (!pm.isNull())
            p.drawPixmap(QRect((width() - pm.width()) / 2, (height() - pm.height()) / 2,
                               pm.width(), pm.height()),
                         pm);
    }
};

// 滚动条（#sbScroll QScrollBar:vertical 组的自绘等价）：track 透明、handle 6px
// 圆角 3、min-height 28、上下 margin 2。交互（拖动/翻页）沿用 QScrollBar 原生
// 状态机，本类只接管绘制。
class SlimScrollBar : public QScrollBar
{
public:
    explicit SlimScrollBar(QWidget* parent = nullptr)
        : QScrollBar(Qt::Vertical, parent)
    {
        setFixedWidth(8); // 原 QSS width 6 + 左右 margin 各 1
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (maximum() <= minimum())
            return;
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        const int margin = 2;
        const int avail = height() - margin * 2;
        if (avail <= 0)
            return;
        const double range = double(maximum() - minimum());
        const double page = double(pageStep());
        const double handleLen = qMax(28.0, avail * page / (range + page));
        const double y = margin + (range > 0 ? double(value() - minimum()) / range * (avail - handleLen) : 0.0);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.scrollHandle);
        p.drawRoundedRect(QRectF(width() - 7.0, y, 6.0, handleLen), 3, 3);
    }
};

// 可折叠节头面板（#sbSectionHead）：hover 淡染、focus 强调描边+淡染（圆角 5）——
// 仅 clickable 时绘制（恒展开节的基础规则只有透明+无边框，默认形态即等价）。
// click/Space/Enter 的折叠交互仍由 SidebarSection 的 eventFilter 承担。
class SectionHeaderPanel : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        if (!property("clickable").toBool())
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        if (hasFocus())
        {
            p.setPen(QPen(pal.headFocusBorder, 1));
            p.setBrush(pal.headFocusBg);
            p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 5, 5);
            return;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(hovered ? pal.headHoverBg : QColor(Qt::transparent));
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 5, 5);
    }

    void enterEvent(QEnterEvent* event) override
    {
        QWidget::enterEvent(event);
        hovered = true;
        update();
    }

    void leaveEvent(QEvent* event) override
    {
        QWidget::leaveEvent(event);
        hovered = false;
        update();
    }

    void focusInEvent(QFocusEvent* event) override
    {
        QWidget::focusInEvent(event);
        update();
    }

    void focusOutEvent(QFocusEvent* event) override
    {
        QWidget::focusOutEvent(event);
        update();
    }

private:
    bool hovered = false;
};

/// 侧栏轻量折叠节壳：28px 头部行（标题 + 等宽计数 + 箭头）+ 内容 maximumHeight 动画。
/// 折叠策略（≤2 恒展开、>2 才可折叠）由属主判定后经 setCollapsible 下发。
class SidebarSection : public QWidget {
public:
    explicit SidebarSection(const QString& title, QWidget* parent = nullptr)
        : QWidget(parent), m_title(title) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);

        m_header = new SectionHeaderPanel(this);
        m_header->setObjectName(QStringLiteral("sbSectionHead"));
        // P0 字号缩放：节头 28px 是承载标题字号的从属量——QSS 的 #sbSectionTitle 字号会随
        // uiFontScale 放大，写死行高会在 200% 时把中文上下削掉
        m_header->setFixedHeight(UiScale::scaled(28));
        m_header->setProperty("clickable", false);
        auto* hv = new QHBoxLayout(m_header);
        hv->setContentsMargins(8, 0, 8, 0);
        hv->setSpacing(6);
        m_titleLabel = new QLabel(title, m_header);
        m_titleLabel->setObjectName(QStringLiteral("sbSectionTitle"));
        m_countLabel = new QLabel(m_header);
        m_countLabel->setObjectName(QStringLiteral("sbSectionCount"));
        m_arrow = new QLabel(m_header);
        m_arrow->setObjectName(QStringLiteral("sbSectionArrow"));
        m_arrow->setAlignment(Qt::AlignCenter);
        hv->addWidget(m_titleLabel);
        hv->addStretch();
        hv->addWidget(m_countLabel);
        hv->addWidget(m_arrow);
        m_header->installEventFilter(this);

        m_body = new QWidget(this);
        m_body->setObjectName(QStringLiteral("sbSectionBody"));
        m_bodyLayout = new QVBoxLayout(m_body);
        m_bodyLayout->setContentsMargins(0, 2, 0, 4);
        m_bodyLayout->setSpacing(2);

        v->addWidget(m_header);
        v->addWidget(m_body);

        m_anim = new QPropertyAnimation(m_body, "maximumHeight", this);
        m_anim->setDuration(300);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_anim, &QPropertyAnimation::finished, this, [this] {
            // 展开到位后解除高度枷锁：其后内容增删可自然撑高节体
            if (m_expanded) m_body->setMaximumHeight(QWIDGETSIZE_MAX);
        });

        refreshArrow();
    }

    QVBoxLayout* body() const { return m_bodyLayout; }

    void setCollapsible(bool on) {
        m_collapsible = on;
        m_header->setProperty("clickable", on);
        // 手型光标在这里设而非 QSS：Qt 样式表没有 cursor 属性，此前三套主题
        // #sbSectionHead[clickable="true"] 里的 cursor: pointinghand 是解析期静默丢弃的
        // 死声明；同面板 m_hideBtn 一直走 C++ 设置，两处可点控件因此光标行为不一致。
        // 按 on 双向设置：恒展开的节不可点，不该给手型。
        m_header->setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor);
        // 键盘可达（P1-6）：只有真能折叠的节才该进 Tab 链——恒展开的节没有可执行动作，
        // 给焦点等于凭空多一个停靠点。本方法会被反复调用（节数增减时重算折叠资格），
        // 所以这里必须按 on 双向设置，不能只在构造期设一次。
        m_header->setFocusPolicy(on ? Qt::StrongFocus : Qt::NoFocus);
        refreshArrow();
        if (!on && !m_expanded) setExpanded(true, false); // 失去折叠资格 → 恒展开
    }
    void setCount(const QString& text) { m_countLabel->setText(text); }

    /// noqss 对齐批：节头标题/计数的 palette + 字体（色出自 sidebarPalette；
    /// 原 QSS #sbSectionTitle bold 12px Segoe UI 与 #sbSectionCount 12px Consolas）
    void applyThemeColors(FluTheme theme) {
        const auto pal = sidebarPalette(theme);
        auto setLabel = [](QLabel* label, const QColor& text) {
            QPalette p = label->palette();
            p.setColor(QPalette::WindowText, text);
            label->setPalette(p);
        };
        setLabel(m_titleLabel, pal.sectionTitle);
        setLabel(m_countLabel, pal.sectionCount);
        QFont titleF;
        titleF.setPixelSize(UiScale::scaled(12));
        titleF.setBold(true);
        titleF.setFamily(QStringLiteral("Segoe UI"));
        m_titleLabel->setFont(titleF);
        QFont countF;
        countF.setPixelSize(UiScale::scaled(12));
        countF.setFamily(QStringLiteral("Consolas"));
        m_countLabel->setFont(countF);
        m_header->update();
    }
    void setSummary(const QString& text) { m_summary = text; applyTitle(); }
    bool isExpanded() const { return m_expanded; }

    void setExpanded(bool expanded, bool animate) {
        if (m_expanded == expanded) {
            const int mh = m_body->maximumHeight();
            if (expanded && mh == QWIDGETSIZE_MAX) return;   // 已完全展开
            if (!expanded && mh == 0) { m_anim->stop(); return; } // 已完全折叠
        }
        m_expanded = expanded;
        applyTitle();
        refreshArrow();

        const int content = m_body->sizeHint().height();
        if (!animate) {
            m_anim->stop();
            m_body->setMaximumHeight(expanded ? QWIDGETSIZE_MAX : 0);
            return;
        }
        m_anim->stop();
        const int from = (m_body->maximumHeight() == QWIDGETSIZE_MAX) ? content
                                                                      : m_body->maximumHeight();
        m_anim->setStartValue(from);
        m_anim->setEndValue(expanded ? content : 0);
        m_anim->start();
    }

    /// 主题切换时重取箭头（chevron 位图按当前主题着色）
    void refreshArrow() {
        if (!m_collapsible) {
            m_arrow->clear();
            m_arrow->setFixedWidth(0);
            return;
        }
        // P0 字号缩放：18px 是节头箭头字形位，随倍率放大（0 = 收起态，scaled 对 0 原样返回）
        m_arrow->setFixedWidth(UiScale::scaled(18));
        const FluAwesomeType type = m_expanded ? FluAwesomeType::ChevronUp
                                              : FluAwesomeType::ChevronDown;
        m_arrow->setPixmap(FluIconUtils::getFluentIconPixmap(
            type, FluThemeUtils::getUtils()->getTheme(), 12, 12));
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == m_header && event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (m_collapsible && me->button() == Qt::LeftButton)
                setExpanded(!m_expanded, true);
            return true;
        }
        // 键盘等价点击（P1-6）：与 CollapsibleBlock 同一套口径（Space 为主、Enter 贴合习惯）。
        // 只接 KeyPress 不接 KeyRelease，避免长按 Space 连发把节体反复开合。
        if (watched == m_header && event->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (m_collapsible
                && (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)) {
                setExpanded(!m_expanded, true);
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void applyTitle() {
        if (!m_expanded && !m_summary.isEmpty())
            m_titleLabel->setText(m_title + QStringLiteral("（") + m_summary + QStringLiteral("）"));
        else
            m_titleLabel->setText(m_title);
    }

    QString m_title;
    QString m_summary;
    bool m_collapsible = false;
    bool m_expanded = true;
    QWidget* m_header = nullptr;
    QWidget* m_body = nullptr;
    QVBoxLayout* m_bodyLayout = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_countLabel = nullptr;
    QLabel* m_arrow = nullptr;
    QPropertyAnimation* m_anim = nullptr;
};

// ============================================================================
// ContextMeter —— 「上下文」节的占用条（纯图形，无文字）。
//
// 数字不在条上：精确读数（≈used / limit token · %）是条正下方的独立标签
// （m_contextNumbers，自 ChatStatusStrip 迁入），条与数字同节并置。同一时刻两处
// 必须给同一个数，所以比例算术只在 UsageTokens::usageRatio 实现一次，一次计算
// 同时喂条宽与数字，不各自除一遍。
// 取色走三主题 SessionSidebar.qss 的 #ctxTrack / #ctxFill（含 level="warn" 变体）。
// ============================================================================
class ContextMeter : public QWidget {
public:
    explicit ContextMeter(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("ctxTrack"));
        setFixedHeight(kBarHeight);
    }

    void setRatio(double ratio) {
        if (qFuzzyCompare(m_ratio, ratio))
            return;
        m_ratio = ratio;
        // noqss 对齐批：原 level 属性 + unpolish/polish 喂 QSS 的链路退役——
        // 警示色（ratio≥0.8 换警示金）在 paintEvent 现判
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        p.setPen(Qt::NoPen);
        p.setBrush(pal.trackBg);
        p.drawRoundedRect(rect(), 3, 3);
        if (m_ratio <= 0)
            return;
        p.setBrush(m_ratio >= kWarnRatio ? pal.fillWarn : pal.fill);
        p.drawRoundedRect(QRectF(0, 0, m_ratio * double(width()), double(height())), 3, 3);
    }

private:
    static constexpr int kBarHeight = 6;
    static constexpr double kWarnRatio = 0.8;

    double m_ratio = 0.0;
};

// ============================================================================
// StatusRow —— 「状态」节的运行状态灯：圆点 + 文案，state 属性（idle|running|
// waiting）驱动整行 QSS 着色。
//
// 只画灯不画数：占用条与数字在上方「上下文」节，消耗/速度在输入框下方的 ChatStatusStrip
// 单行（见 ChatStatusStrip.h）。灯行与两类读数各行其位——把灯与数塞进同一行会让面板
// 身份信息（灯）与计量读数抢焦点。
//
// 描边已撤：QSS 单侧 border 画在控件矩形内侧，会让该行圆点与文字比相邻行右移
// 3px（行 setContentsMargins 8,0,8,0），强调改由淡染底 + 加粗 + 琥珀色承载；
// waiting 与消息流审批卡、#sbRow[status="active"] 同语言。
// ============================================================================
class StatusRow : public QWidget {
public:
    explicit StatusRow(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("statusRow"));
        setProperty("state", QStringLiteral("idle"));
        // P0 字号缩放：状态行 26px 承载 #statusText 的字号，随倍率放大
        setFixedHeight(UiScale::scaled(26));
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(8, 0, 8, 0);
        h->setSpacing(7);
        m_dot = new QLabel(QStringLiteral("\u25CF"), this);
        m_dot->setObjectName(QStringLiteral("statusDot"));
        // P0 字号缩放：14px 是状态灯字形位，随倍率放大
        m_dot->setFixedWidth(UiScale::scaled(14));
        m_dot->setAlignment(Qt::AlignCenter);
        m_text = new QLabel(this);
        m_text->setObjectName(QStringLiteral("statusText"));
        h->addWidget(m_dot);
        h->addWidget(m_text);
        h->addStretch();
    }

    /// 三态切换：state 变了才重配色（noqss 对齐批：原属性 + unpolish/polish 喂 QSS
    /// 的链路退役，行底淡染与 dot/text 色在 applyColors/paintEvent 现算），文案每次直写
    void setState(const QString& state, const QString& text) {
        if (property("state").toString() != state) {
            setProperty("state", state);
            applyColors();
        }
        m_text->setText(text);
    }

    /// noqss 对齐批：dot/text palette 与字体（色按 state 分支；idle 用基础灰、不加粗）
    void applyColors() {
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        const QString state = property("state").toString();
        const bool running = state == QLatin1String("running");
        const bool waiting = state == QLatin1String("waiting");
        const QColor tone = running ? pal.statusRunningText
                            : waiting ? pal.statusWaitingText
                            : pal.statusDot;
        for (QLabel* label : {m_dot, m_text}) {
            QPalette p = label->palette();
            p.setColor(QPalette::WindowText, tone);
            label->setPalette(p);
        }
        QFont dotF;
        dotF.setPixelSize(UiScale::scaled(11));
        dotF.setFamily(QStringLiteral("Segoe UI"));
        m_dot->setFont(dotF);
        QFont textF;
        textF.setPixelSize(UiScale::scaled(12));
        textF.setFamily(QStringLiteral("Segoe UI"));
        textF.setBold(running || waiting);
        m_text->setFont(textF);
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);
        const QString state = property("state").toString();
        if (state != QLatin1String("running") && state != QLatin1String("waiting"))
            return; // idle 行底透明（原 QSS 基础规则）
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        p.setPen(Qt::NoPen);
        p.setBrush(state == QLatin1String("running") ? pal.statusRunningBg : pal.statusWaitingBg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 5, 5);
    }

private:
    QLabel* m_dot = nullptr;
    QLabel* m_text = nullptr;
};

// ============================================================================
// SessionSidebar
// ============================================================================

namespace {
constexpr int kPanelHMargin = 14;    // 面板左右内边距
int rowHeight() { return UiScale::scaled(24); } // TODO 行高基值 24（比消息流 TodoCard 稍密），按倍率放大
constexpr int kMarkWidth = 16;       // 行首状态点宽基值（实际取 markWidth()）
/// P0 字号缩放：状态点宽是承载字形（○●✓）的从属量，随倍率放大。
/// 必须是函数而非 namespace 级变量：UiScale 的倍率是 main() 里的启动快照，
/// 静态初始化期读到的还是默认 100，会把缩放静默吃掉（构造期才读才是对的）。
int markWidth() { return UiScale::scaled(kMarkWidth); }
// 行左右留白(8+8) + 点距(6) = 20 的取整常量曾在此定义却零引用（UI 优化 P2-D5 删除）：
// 可用文本宽的同一口径已由 bodyTextAvail 现算（- 2 * 8 - kMarkWidth - 6），留两份
// 只会让改边距时其中一份静默失效。
constexpr int kBodyHPadding = 4;     // 节体左右缘修正

// 任务/队友/goal/后台/cron 行面板（#sbRow）：仅 active 态有淡染底（圆角 5，paintEvent
// 承担）；mark/text 色按 status（active/done/failed/其余=基础）经 applyColors 重设。
// 行内字体（12px Segoe UI，active 的 text 加粗）与文字色随主题经 applyColors。
class RowPanel : public QWidget {
public:
    RowPanel(const char* propName, const QString& propValue) : QWidget(nullptr) {
        setObjectName(QStringLiteral("sbRow"));
        setProperty(propName, propValue);
        setFixedHeight(rowHeight());
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(8, 0, 8, 0);
        h->setSpacing(6);
        // noqss 对齐批：主题联动自治（首刷在 m_mark/m_text 就位前安全——applyColors
        // 有空指针卫兵；makeRow 落完子件后会再显式调一次 applyColors 收敛）
        ThemeAware::followTheme(this, [this] { applyColors(); });
    }

    QLabel* addMark(const QString& markText) {
        auto* mark = new QLabel(markText, this);
        mark->setObjectName(QStringLiteral("sbMark"));
        mark->setFixedWidth(markWidth());
        mark->setAlignment(Qt::AlignCenter);
        m_mark = mark;
        return mark;
    }

    QLabel* addText(const QString& text) {
        auto* textLabel = new QLabel(this);
        textLabel->setObjectName(QStringLiteral("sbText"));
        textLabel->setTextFormat(Qt::PlainText);
        textLabel->setText(text);
        m_text = textLabel;
        return textLabel;
    }

    /// noqss 对齐批：mark/text palette + active 加粗（原 #sbRow[status=...] 选择器组）
    void applyColors() {
        const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
        const QString status = property("status").toString();
        const bool active = status == QLatin1String("active");
        const bool done = status == QLatin1String("done");
        const bool failed = status == QLatin1String("failed");
        const QColor mark = failed ? pal.rowFailedMark
                            : done  ? pal.rowDoneMark
                            : active ? pal.rowActiveMark
                            : pal.rowMark;
        const QColor text = active ? pal.rowActiveText
                            : (done || failed) ? pal.rowDoneText
                            : pal.rowText;
        auto setLabel = [](QLabel* label, const QColor& color, bool bold) {
            QPalette p = label->palette();
            p.setColor(QPalette::WindowText, color);
            label->setPalette(p);
            QFont f = label->font();
            f.setBold(bold);
            f.setPixelSize(UiScale::scaled(12));
            f.setFamily(QStringLiteral("Segoe UI"));
            label->setFont(f);
        };
        if (m_mark) setLabel(m_mark, mark, false);
        if (m_text) setLabel(m_text, text, active);
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);
        if (property("status").toString() != QLatin1String("active"))
            return; // 基础/done/failed 行无底色（原 QSS 基础规则 transparent）
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(sidebarPalette(FluThemeUtils::getUtils()->getTheme()).rowActiveBg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 5, 5);
    }

private:
    QLabel* m_mark = nullptr;
    QLabel* m_text = nullptr;
};

/// 生成一行「状态点 + 文本」：propName/propValue 决定 QSS 属性着色（如 status=…），
/// 文本按 avail 宽度截断省略，tooltip 保留全文
QWidget* makeRow(const char* propName, const QString& propValue,
                 const QString& markText, const QString& fullText,
                 int availWidth, Qt::TextElideMode mode) {
    auto* row = new RowPanel(propName, propValue);
    auto* mark = row->addMark(markText);
    auto* text = row->addText(QFontMetrics(mark->font()).elidedText(fullText, mode, qMax(availWidth, 60)));
    text->setToolTip(fullText);
    auto* h = static_cast<QBoxLayout*>(row->layout());
    h->addWidget(mark);
    h->addWidget(text, 1);
    row->applyColors();
    return row;
}

/// 节体可用文本宽（行内边距/状态点之外的余量）；未布局时 width() 不可信，回退面板宽推算
int bodyTextAvail(int bodyWidth, int sidebarWidth) {
    const int raw = (bodyWidth > 60 ? bodyWidth : sidebarWidth - 2 * kPanelHMargin - 2 * kBodyHPadding)
                    - 2 * 8 - markWidth() - 6;
    return qMax(raw, 60);
}

/// s17 P1 观测面清行通用段（setTeammates 逐条复制的循环收敛；无占位行容器专用——
/// 任务清单节的 m_todoEmpty 保留语义不走此口）
void clearRows(QVBoxLayout* list) {
    while (QLayoutItem* item = list->takeAt(0)) {
        if (QWidget* w = item->widget()) { w->hide(); w->deleteLater(); }
        delete item;
    }
}
} // namespace

SessionSidebar::SessionSidebar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("SessionSidebar"));
    // noqss 对齐批：面板底 rgb 与顶边 1px 描边由 paintEvent 承担（原 WA_StyledBackground
    // + QSS 盒模型链路退役）
    setFixedWidth(LayoutConst::kSidebarWidth);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(kPanelHMargin, 12, kPanelHMargin, 12);
    root->setSpacing(6);

    // ---- 面板头部：标题 + 收起钮 ----
    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    auto* panelTitle = new QLabel(tr("会话面板"), this);
    panelTitle->setObjectName(QStringLiteral("sbPanelTitle"));
    m_hideBtn = new HideButton(this);
    m_hideBtn->setObjectName(QStringLiteral("sidebarHideBtn"));
    m_hideBtn->setIconSize(QSize(14, 14));
    m_hideBtn->setCursor(Qt::PointingHandCursor);
    m_hideBtn->setToolTip(tr("收起侧边栏"));
    // 无障碍（P1-B）：纯图标钮，读屏器只能靠名称/描述，tooltip 不参与可访问名
    m_hideBtn->setAccessibleName(tr("收起侧边栏"));
    connect(m_hideBtn, &QToolButton::clicked, this, &SessionSidebar::hideRequested);
    head->addWidget(panelTitle);
    head->addStretch();
    head->addWidget(m_hideBtn);
    root->addLayout(head);

    // ---- 会话标题 / 模型名 ----
    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("sbSessTitle"));
    m_titleLabel->setTextFormat(Qt::PlainText);
    m_modelLabel = new QLabel(this);
    m_modelLabel->setObjectName(QStringLiteral("sbSessModel"));
    m_modelLabel->setTextFormat(Qt::PlainText);
    root->addWidget(m_titleLabel);
    root->addWidget(m_modelLabel);

    auto* separator = new QWidget(this);
    separator->setObjectName(QStringLiteral("sbSeparator"));
    separator->setFixedHeight(1);
    root->addWidget(separator);

    // ---- 滚动体：信息节（内容可超屏：长 TODO 清单） ----
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("sbScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // noqss 对齐批：原 #sbScroll{background: transparent; border: none} 与
    // #sbScroll > QWidget > QWidget 的透明链随 QSS 退役——QAbstractScrollArea 的
    // viewport 默认 setBackgroundRole(Base) + autofill（白底），不显式关闭会在
    // 面板底色上压出一块白区（真机回归实证：右侧会话面板滚动区发白）。inner/
    // 节体等普通 QWidget 默认不 autofill，透出面板底即可。
    scroll->viewport()->setAutoFillBackground(false);
    // noqss 对齐批：垂直滚动条换 SlimScrollBar（原 #sbScroll QScrollBar 组 QSS 规则的
    // 自绘等价：track 透明、handle 6px 圆角 3）
    scroll->setVerticalScrollBar(new SlimScrollBar(scroll));
    // noqss 对齐批：垂直滚动条换 SlimScrollBar（原 #sbScroll QScrollBar 组 QSS 规则的
    // 自绘等价：track 透明、handle 6px 圆角 3）
    scroll->setVerticalScrollBar(new SlimScrollBar(scroll));
    auto* inner = new QWidget;
    inner->setObjectName(QStringLiteral("sbScrollInner"));
    auto* iv = new QVBoxLayout(inner);
    iv->setContentsMargins(0, 4, 0, 4);
    iv->setSpacing(10);

    // ① 上下文占用（条 + 精确数字行）。不可折叠——一节两行都是常驻读数，没有可折叠的
    //    内容；count 留空（节头再写一遍数会给出两处读数），口径写进 tooltip。
    m_contextSection = new SidebarSection(tr("上下文"), inner);
    m_contextMeter = new ContextMeter(m_contextSection);
    m_contextSection->body()->addWidget(m_contextMeter);
    m_contextNumbers = new QLabel(m_contextSection);
    m_contextNumbers->setObjectName(QStringLiteral("ctxNumbers"));
    // 空账纪律（随数字自状态条迁入）：首个读数到达前整段隐藏，不显示「0」骗人
    m_contextNumbers->setVisible(false);
    m_contextSection->body()->addWidget(m_contextNumbers);
    iv->addWidget(m_contextSection);

    // ② 运行状态灯（恒展开；三态合一 空闲/运行中/等待审批）。灯在本节、不在状态条：
    //    状态条只承载消耗/速度那类「收起侧栏也必须常驻」的计量数据，而灯是面板的
    //    身份信息——两处同时亮会在同一时刻给出两个读数（与上面条/字「同一读数」同纪律）。
    m_statusSection = new SidebarSection(tr("状态"), inner);
    m_statusRow = new StatusRow(m_statusSection);
    m_statusSection->body()->addWidget(m_statusRow);
    iv->addWidget(m_statusSection);

    // ②a s17 P1 观测面：当前目标（goal 是「会话被引擎接管」的常驻事实，紧贴状态灯；
    //     无 active goal 整节隐藏=单轮问答会话零扰动）
    m_goalSection = new SidebarSection(tr("当前目标"), inner);
    m_goalSection->hide();
    m_goalList = m_goalSection->body();
    iv->addWidget(m_goalSection);

    // ②b s13 队友名册（空名册整节隐藏；≤2 恒展开，>2 可折叠，同任务清单策略）
    m_teammateSection = new SidebarSection(tr("队友清单"), inner);
    m_teammateSection->hide();
    m_teammateList = m_teammateSection->body();
    iv->addWidget(m_teammateSection);

    // ③ 任务清单（≤2 恒展开，>2 可折叠）
    m_todoSection = new SidebarSection(tr("任务清单"), inner);
    m_todoList = m_todoSection->body();
    m_todoEmpty = new QLabel(tr("暂无任务"), inner);
    m_todoEmpty->setObjectName(QStringLiteral("sbEmptyHint"));
    m_todoList->addWidget(m_todoEmpty);
    iv->addWidget(m_todoSection);

    // ④ s17 P1 观测面：后台 bash 任务台账（在跑 + 待收割；收割即离账，空台账整节隐藏）
    m_bgSection = new SidebarSection(tr("后台任务"), inner);
    m_bgSection->hide();
    m_bgList = m_bgSection->body();
    iv->addWidget(m_bgSection);

    // ⑤ s17 P1 观测面：定时任务台账（schedule_cron 排下去后 UI 不再是零痕迹；空台账整节隐藏）
    m_cronSection = new SidebarSection(tr("定时任务"), inner);
    m_cronSection->hide();
    m_cronList = m_cronSection->body();
    iv->addWidget(m_cronSection);

    iv->addStretch();
    scroll->setWidget(inner);
    // QScrollArea::setWidget 会强制 content widget setAutoFillBackground(true)（Qt 行为，
    // 背景色 = palette Window 色 dark≈40,40,40）——不显式关掉，滚动区整块叠在面板底色
    // 上形成色差（真机红框实证）；必须在 setWidget 之后关（setWidget 每次都会点亮）
    inner->setAutoFillBackground(false);
    root->addWidget(scroll, 1);

    // ---- 页脚：工作目录 + 版本（版本号取运行时，禁硬编码） ----
    m_footerDir = new QLabel(this);
    m_footerDir->setObjectName(QStringLiteral("sbFooterDir"));
    m_footerDir->setTextFormat(Qt::PlainText);
    m_footerVersion = new QLabel(tr("lite-harness %1").arg(QCoreApplication::applicationVersion()), this);
    m_footerVersion->setObjectName(QStringLiteral("sbFooterVersion"));
    root->addWidget(m_footerDir);
    root->addWidget(m_footerVersion);

    // 状态灯初值：构造期就落到「空闲」态并写好文案，否则面板首帧是一行没有文字的空灯行
    applyRunState();

    // noqss 对齐批：主题联动经 followTheme——全卡配色 applyAllColors + 按主题着色的
    // chevron 图标重取
    ThemeAware::followTheme(this, [this] {
        applyAllColors();
        refreshIcons();
    });
}

void SessionSidebar::setSessionMeta(const QString& title, const QString& model) {
    m_sessionTitle = title.isEmpty() ? tr("新会话") : title;
    m_sessionModel = model;
    // 标题可能超宽：按面板内容宽 elide（tooltip 保留全文）
    const int avail = width() - 2 * kPanelHMargin;
    m_titleLabel->setText(fontMetrics().elidedText(m_sessionTitle, Qt::ElideRight, qMax(avail, 80)));
    m_titleLabel->setToolTip(m_sessionTitle);
    m_modelLabel->setText(AgentConst::modelDisplayFor(model)); // B 方案：model 是 ref，转友好名显示
}

void SessionSidebar::setWorkDir(const QString& dir) {
    const int avail = width() - 2 * kPanelHMargin;
    m_footerDir->setText(QFontMetrics(font()).elidedText(dir, Qt::ElideMiddle, qMax(avail, 80)));
    m_footerDir->setToolTip(dir);
}

void SessionSidebar::setTodos(const QJsonArray& todos) {
    // 清旧行（hide + deleteLater：立即让出视觉与布局，事件循环内安全销毁）；占位行摘出不销毁
    while (QLayoutItem* item = m_todoList->takeAt(0)) {
        QWidget* w = item->widget();
        if (w == m_todoEmpty) { delete item; continue; }
        if (w) { w->hide(); w->deleteLater(); }
        delete item;
    }

    qsizetype done = 0, active = 0;
    const int avail = bodyTextAvail(m_todoSection->width(), width());
    for (const QJsonValue& v : todos) {
        const QJsonObject o = v.toObject();
        const QString content = o.value(QStringLiteral("content")).toString();
        const TodoState::Normalized n = TodoState::normalize(o.value(QStringLiteral("status")).toString());
        if (n.done) ++done;
        if (n.active) ++active;
        m_todoList->addWidget(makeRow("status", n.state, n.mark, content, avail, Qt::ElideRight));
    }
    if (todos.isEmpty()) m_todoList->addWidget(m_todoEmpty);
    m_todoEmpty->setVisible(todos.isEmpty());

    m_todoCount = int(todos.size());
    refreshTodoSummary(todos.size(), done, active);
    // 折叠策略：≤2 恒展开；>2 获得折叠资格并保留用户当前选择
    const bool collapsible = m_todoCount > 2;
    if (!collapsible && !m_todoSection->isExpanded())
        m_todoSection->setExpanded(true, false);
    m_todoSection->setCollapsible(collapsible);
}

void SessionSidebar::refreshTodoSummary(qsizetype total, qsizetype done, qsizetype active) {
    m_todoSection->setCount(QString("%1/%2").arg(done).arg(total));
    QStringList parts;
    if (active > 0) parts << tr("%1 进行中").arg(active);
    if (total - done - active > 0) parts << tr("%1 待办").arg(total - done - active);
    if (done > 0) parts << tr("%1 完成").arg(done);
    m_todoSection->setSummary(parts.isEmpty() ? QString::number(total)
                                              : parts.join(QStringLiteral(" · ")));
}

void SessionSidebar::setTeammates(const QList<QPair<QString, QString>>& roster) {
    // 清旧行（与 setTodos 同款 hide + deleteLater；无占位行——空名册直接隐藏整节）
    while (QLayoutItem* item = m_teammateList->takeAt(0)) {
        QWidget* w = item->widget();
        if (w) { w->hide(); w->deleteLater(); }
        delete item;
    }
    if (roster.isEmpty()) {
        m_teammateSection->setSummary(QString());
        m_teammateSection->hide();
        return;
    }
    m_teammateSection->show();

    // statusName token（引擎单源英文数据域）→ 行态/圆点/中文文案；未知 token 走兜底行
    int working = 0, waiting = 0, idle = 0, stopping = 0;
    const int avail = bodyTextAvail(m_teammateSection->width(), width());
    for (const auto& entry : roster) {
        const QString& name = entry.first;
        const QString& token = entry.second;
        QString state, mark, label;
        if (token == QLatin1String("working")) {
            state = QStringLiteral("active"); mark = QStringLiteral("\u25CF");
            label = tr("%1 · 执行中").arg(name); ++working;
        } else if (token == QLatin1String("waiting_approval")) {
            state = QStringLiteral("active"); mark = QStringLiteral("\u25D0");
            label = tr("%1 · 等待审批").arg(name); ++waiting;
        } else if (token == QLatin1String("stopping")) {
            state = QStringLiteral("pending"); mark = QStringLiteral("\u25A0");
            label = tr("%1 · 停止中").arg(name); ++stopping;
        } else {
            state = QStringLiteral("pending"); mark = QStringLiteral("\u25CB");
            label = tr("%1 · 空闲").arg(name); ++idle;
        }
        m_teammateList->addWidget(
            makeRow("status", state, mark, label, avail, Qt::ElideRight));
    }

    m_teammateSection->setCount(QString("%1/%2").arg(working).arg(roster.size()));
    QStringList parts;
    if (working > 0) parts << tr("%1 执行中").arg(working);
    if (waiting > 0) parts << tr("%1 待审批").arg(waiting);
    if (stopping > 0) parts << tr("%1 停止中").arg(stopping);
    if (idle > 0) parts << tr("%1 空闲").arg(idle);
    m_teammateSection->setSummary(parts.join(QStringLiteral(" · ")));

    // 折叠策略与任务清单同规则：≤2 恒展开；>2 获得折叠资格并保留用户当前选择
    const bool collapsible = roster.size() > 2;
    if (!collapsible && !m_teammateSection->isExpanded())
        m_teammateSection->setExpanded(true, false);
    m_teammateSection->setCollapsible(collapsible);
}

void SessionSidebar::setGoalState(const QJsonObject& state) {
    // 空对象 = 无 active goal（AgentLoop::goalStateChanged 契约）：整节隐藏
    clearRows(m_goalList);
    const QString condition = state.value(QStringLiteral("condition")).toString();
    if (condition.isEmpty()) {
        m_goalSection->setSummary(QString());
        m_goalSection->setCount(QString());
        m_goalSection->hide();
        return;
    }
    m_goalSection->show();

    const int iterations = state.value(QStringLiteral("iterations")).toInt();
    const int blocks = state.value(QStringLiteral("consecutiveBlocks")).toInt();
    const int cap = state.value(QStringLiteral("blockCap")).toInt();
    const qint64 tokensUsed = qint64(state.value(QStringLiteral("tokensUsed")).toDouble());
    const QString lastReason = state.value(QStringLiteral("lastReason")).toString();

    const int avail = bodyTextAvail(m_goalSection->width(), width());
    // 条件全文进 tooltip（goal 条件可达 4000 字符，行内必然省略——判据读不到就白显）；
    // lastReason 是评估器终局/拦阻理由英文契约串，同 tooltip 分行呈现不另造 UI 译文
    QString tip = condition;
    if (!lastReason.isEmpty())
        tip += QStringLiteral("\n") + tr("最近判定：") + lastReason;
    auto* row = makeRow("status", QStringLiteral("active"), QStringLiteral("\u25C9"),
                        condition, avail, Qt::ElideRight);
    if (QLabel* text = row->findChild<QLabel*>(QStringLiteral("sbText")))
        text->setToolTip(tip);
    m_goalList->addWidget(row);

    m_goalSection->setCount(QStringLiteral("%1/%2").arg(blocks).arg(cap));
    QStringList parts;
    parts << tr("轮次 %1").arg(iterations);
    parts << tr("拦阻 %1/%2").arg(blocks).arg(cap);
    // 消耗同样走紧凑口径（与状态条消耗段、上面「上下文」数字行同一单源）：goal 可以
    // 连跑几十回合，全量数字在这里必然把摘要行挤掉。本行没有 tooltip 承载精确值——
    // 摘要是三段拼一行，精确账在评估器侧的 GoalManager::status() 全文回显里仍可查。
    if (tokensUsed > 0)
        parts << tr("消耗≈%1 tok").arg(UsageTokens::formatCompact(tokensUsed));
    m_goalSection->setSummary(parts.join(QStringLiteral(" · ")));
    // 单行常驻：不授折叠资格（条件再长也是一行）
    m_goalSection->setCollapsible(false);
}

void SessionSidebar::setBackgroundTasks(const QJsonArray& tasks) {
    clearRows(m_bgList);
    if (tasks.isEmpty()) {
        m_bgSection->setSummary(QString());
        m_bgSection->setCount(QString());
        m_bgSection->hide();
        return;
    }
    m_bgSection->show();

    const int avail = bodyTextAvail(m_bgSection->width(), width());
    int running = 0;
    for (const QJsonValue& v : tasks) {
        const QJsonObject o = v.toObject();
        const QString id = o.value(QStringLiteral("id")).toString();
        const QString command = o.value(QStringLiteral("command")).toString();
        const QString status = o.value(QStringLiteral("status")).toString();
        QString state, mark, word;
        if (status == QLatin1String("running")) {
            state = QStringLiteral("active"); mark = QStringLiteral("\u25CF");
            word = tr("运行中"); ++running;
        } else if (status == QLatin1String("failed")) {
            state = QStringLiteral("failed"); mark = QStringLiteral("\u2717");
            word = tr("失败");
        } else {
            state = QStringLiteral("done"); mark = QStringLiteral("\u2713");
            word = tr("已完成");
        }
        // 命令行展示取首行前 60 字符（多行命令进 fixed 高行会破版）；tooltip 挂全文
        const QString cmdHead = command.section(QLatin1Char('\n'), 0, 0).left(60);
        auto* row = makeRow("status", state, mark,
                            QStringLiteral("%1 · %2 · %3").arg(id, word, cmdHead),
                            avail, Qt::ElideRight);
        if (QLabel* text = row->findChild<QLabel*>(QStringLiteral("sbText")))
            text->setToolTip(QStringLiteral("%1 · %2\n%3").arg(id, word, command));
        m_bgList->addWidget(row);
    }

    m_bgSection->setCount(QStringLiteral("%1/%2").arg(running).arg(tasks.size()));
    QStringList parts;
    if (running > 0) parts << tr("%1 运行中").arg(running);
    const int finished = tasks.size() - running;
    if (finished > 0) parts << tr("%1 待收割").arg(finished);
    m_bgSection->setSummary(parts.join(QStringLiteral(" · ")));

    const bool collapsible = tasks.size() > 2;
    if (!collapsible && !m_bgSection->isExpanded())
        m_bgSection->setExpanded(true, false);
    m_bgSection->setCollapsible(collapsible);
}

void SessionSidebar::setCronJobs(const QJsonArray& jobs) {
    clearRows(m_cronList);
    if (jobs.isEmpty()) {
        m_cronSection->setSummary(QString());
        m_cronSection->setCount(QString());
        m_cronSection->hide();
        return;
    }
    m_cronSection->show();

    const int avail = bodyTextAvail(m_cronSection->width(), width());
    int pending = 0;
    for (const QJsonValue& v : jobs) {
        const QJsonObject o = v.toObject();
        const QString id = o.value(QStringLiteral("id")).toString();
        const QString cron = o.value(QStringLiteral("cron")).toString();
        const QString prompt = o.value(QStringLiteral("prompt")).toString();
        const bool recurring = o.value(QStringLiteral("recurring")).toBool();
        const bool durable = o.value(QStringLiteral("durable")).toBool();
        const bool due = o.value(QStringLiteral("pendingDelivery")).toBool();
        const QString lastFired = o.value(QStringLiteral("lastFired")).toString();
        if (due) ++pending;
        // 到期待交付 = active（同 waiting 语言），静息待触发 = pending；行文本「表达式 → 提示词首行」
        const QString state = due ? QStringLiteral("active") : QStringLiteral("pending");
        const QString mark = due ? QStringLiteral("\u25B6") : QStringLiteral("\u25CB");
        const QString head = prompt.section(QLatin1Char('\n'), 0, 0).left(40);
        auto* row = makeRow("status", state, mark,
                            QStringLiteral("%1 → %2").arg(cron, head),
                            avail, Qt::ElideRight);
        QString tip = QStringLiteral("%1 · %2\n%3").arg(id, cron, prompt);
        tip += QStringLiteral("\n%1 · %2")
                   .arg(recurring ? tr("周期") : tr("一次性"),
                        durable ? tr("持久") : tr("仅本会话"));
        if (!lastFired.isEmpty())
            tip += QStringLiteral("\n") + tr("上次触发 %1").arg(lastFired);
        if (QLabel* text = row->findChild<QLabel*>(QStringLiteral("sbText")))
            text->setToolTip(tip);
        m_cronList->addWidget(row);
    }

    m_cronSection->setCount(QString::number(jobs.size()));
    QStringList parts;
    if (pending > 0) parts << tr("%1 待交付").arg(pending);
    if (jobs.size() - pending > 0) parts << tr("%1 待触发").arg(jobs.size() - pending);
    m_cronSection->setSummary(parts.join(QStringLiteral(" · ")));

    const bool collapsible = jobs.size() > 2;
    if (!collapsible && !m_cronSection->isExpanded())
        m_cronSection->setExpanded(true, false);
    m_cronSection->setCollapsible(collapsible);
}

void SessionSidebar::setContextUsage(qsizetype usedTokens, qsizetype limitTokens)
{
    if (!m_contextMeter)
        return;
    // 比例算术只在 UsageTokens::usageRatio 实现一次：本节的条与数字分属两个视图，
    // 各自除一遍会在同一时刻给出两个读数（一个显示 100%，另一个画 120% 宽）。
    const double ratio = UsageTokens::usageRatio(usedTokens, limitTokens);
    m_contextMeter->setRatio(ratio);

    const QLocale loc(QLocale::c());
    // 数字行（自 ChatStatusStrip 迁入本节节尾）：首个读数到达即显，空账期隐藏。
    // 行内走紧凑口径（K/M）——占用与消耗都是「位数会随会话变长」的读数，写死全量数字
    // 在 225px 侧栏里必然被省略号截断；**精确值不丢**，逐字落在下面的 tooltip 里。
    m_contextNumbers->setText(tr("≈%1 / %2 token · %3%")
                                  .arg(UsageTokens::formatCompact(usedTokens),
                                       UsageTokens::formatCompact(limitTokens),
                                       QString::number(ratio * 100.0, 'f', 1)));
    m_contextNumbers->setVisible(true);
    // tooltip 写口径边界：读数只说「多大」，不说分母就是设置页声明的上下文上限（token 域），
    // 也不说估算与压缩触发同源、会被后续回读覆盖——这两句决定读数能不能用来判断会不会被
    // 压缩改写。条与数字同节同口径共用一份 tooltip；数字已在条下，不再指向状态条。
    // 本行是**千分位精确值**（行内是紧凑口径），所以这里的数字位数比行内长是可接受的：
    // tooltip 不参与布局压缩，长就长。
    const QString tip = tr("上下文占用：≈%1 token 估算 ÷ %2 token 预算（预算即设置页声明的上下文上限，与压缩触发同源，会被后续回读覆盖）。")
                            .arg(loc.toString(usedTokens), loc.toString(limitTokens));
    m_contextNumbers->setToolTip(tip);
    m_contextMeter->setToolTip(tip);
}

// 状态灯的两个推入口（纯视图纪律不破：本页不订阅 AgentLoop，running/permission 由
// ChatSessionPage 接线转发）。setter 只写缓存态再交 applyRunState 归并——两个信号各自
// 到达时都不能独立决定显示什么（waiting 优先于 running 是跨信号的关系，不是单信号的事实）。

void SessionSidebar::setRunning(bool running) {
    m_running = running;
    applyRunState();
}

void SessionSidebar::setPermissionPending(bool pending) {
    m_permPending = pending;
    applyRunState();
}

void SessionSidebar::applyRunState() {
    if (!m_statusRow)
        return;
    // waiting 优先：审批挂起时无论 running 与否都亮警示态（「在等你」比「在跑」更该被看见）
    if (m_permPending) {
        m_statusRow->setState(QStringLiteral("waiting"), tr("等待审批"));
    } else if (m_running) {
        m_statusRow->setState(QStringLiteral("running"), tr("运行中"));
    } else {
        m_statusRow->setState(QStringLiteral("idle"), tr("空闲"));
    }
}

// noqss 对齐批：面板底 rgb + 顶边 1px 描边（原 QSS #SessionSidebar 的 background/border-top；
// 分层设计依据——「左导航带 / 中内容列 / 右侧栏 243」三道分层靠色差而非线——逐字保留）
void SessionSidebar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
    p.fillRect(rect(), pal.panelBg);
    p.setPen(pal.panelTopLine);
    p.drawLine(rect().topLeft(), rect().topRight());
}

// noqss 对齐批：全侧栏配色（原 SessionSidebar.qss 的 color/font 全部代码化）。
// 结构分四层：① 静态 QLabel palette + 字体（Segoe UI 12/15、Consolas 11/12、italic 空态）；
// ② separator/palTitle 两构造局部件经 findChild 补；③ 各内部类 applyThemeColors；
// ④ 五个动态行列表逐行 RowPanel::applyColors。
void SessionSidebar::applyAllColors()
{
    const auto pal = sidebarPalette(FluThemeUtils::getUtils()->getTheme());
    auto setLabel = [](QLabel* label, const QColor& color, QFont font) {
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, color);
        label->setPalette(p);
        label->setFont(font);
    };
    auto segoe = [this](int px, bool bold = false, bool italic = false) {
        QFont f;
        f.setPixelSize(UiScale::scaled(px));
        f.setBold(bold);
        f.setItalic(italic);
        f.setFamily(QStringLiteral("Segoe UI"));
        return f;
    };
    auto consolas = [this](int px) {
        QFont f;
        f.setPixelSize(UiScale::scaled(px));
        f.setFamily(QStringLiteral("Consolas"));
        return f;
    };

    if (auto* panelTitle = findChild<QLabel*>(QStringLiteral("sbPanelTitle")))
        setLabel(panelTitle, pal.panelTitle, segoe(12, true));
    setLabel(m_titleLabel, pal.sessTitle, segoe(15, true));        // sbSessTitle
    setLabel(m_modelLabel, pal.sessModel, consolas(12));           // sbSessModel
    if (auto* separator = findChild<QWidget*>(QStringLiteral("sbSeparator"))) {
        QPalette p = separator->palette();
        p.setColor(QPalette::Window, pal.separator);
        separator->setPalette(p);
        separator->setAutoFillBackground(true);
    }
    setLabel(m_contextNumbers, pal.numbers, consolas(11));         // ctxNumbers
    setLabel(m_todoEmpty, pal.emptyHint, segoe(12, false, true));  // sbEmptyHint
    // 空态提示的 padding-left: 8px（原 QSS）由 contentsMargins 承担
    m_todoEmpty->setContentsMargins(8, 0, 0, 0);
    setLabel(m_footerDir, pal.footerDir, consolas(11));            // sbFooterDir
    setLabel(m_footerVersion, pal.footerVersion, consolas(11));    // sbFooterVersion

    for (SidebarSection* section : {m_contextSection, m_statusSection, m_todoSection,
                                    m_teammateSection, m_goalSection, m_bgSection, m_cronSection})
        section->applyThemeColors(FluThemeUtils::getUtils()->getTheme());
    m_statusRow->applyColors();
    // 动态行（RowPanel）已各自挂 followTheme 自治重配色——此处无需遍历
    //（qobject_cast 要求目标带 Q_OBJECT，文件内辅助类刻意不带，勿改回遍历方案）。
}

void SessionSidebar::refreshIcons() {
    m_hideBtn->setIcon(FluIconUtils::getFluentIconPixmap(
        FluAwesomeType::ChevronRight, FluThemeUtils::getUtils()->getTheme(), 14, 14));
    m_contextSection->refreshArrow();
    m_statusSection->refreshArrow();
    m_teammateSection->refreshArrow();
    m_todoSection->refreshArrow();
    m_goalSection->refreshArrow();
    m_bgSection->refreshArrow();
    m_cronSection->refreshArrow();
}
