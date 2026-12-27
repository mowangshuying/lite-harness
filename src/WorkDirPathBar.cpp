#include "WorkDirPathBar.h"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QToolButton>
#include <FluThemeUtils.h> // noqss 对齐批：applyThemeColors 与 BrowseButton 现取主题
#include "ThemeAware.h"
#include "UiScale.h" // 字号走代码设定，故须自行接 uiFontScale（见 secondaryPixelSize）

namespace {

// 次要文字基准字号（题注 / 路径 / 浏览钮三处共用，原各抄一份裸 12）。
// 本组件字号刻意在代码里设定而非写进 QSS——elide 的 QFontMetrics 量纲必须与实际字体
// 同源，写进 QSS 就得等 polish 完成才能量。代价是它绕开了 ThemeAware 的 QSS 字号缩放，
// 于是这里自己接上：读**启动快照**（非现取配置文件），与正文面（QApplication 字体）、
// 卡片面（QSS 重放）钉在同一个值上，避免「放大后路径条不跟着变」的半生效。
constexpr int kSecondaryBasePx = 12;
inline int secondaryPixelSize()
{
    return UiScale::scaledSize(kSecondaryBasePx, UiScale::runtimeFontScalePercent());
}

// ---- noqss 对齐批：三主题色板（1:1 翻译原 NewChatPage.qss / ChatSessionPage.qss 的
// #workDir* 后代选择器——两页同值同源，随两页 QSS 退役改由本组件自治承担）----
struct WorkDirLook
{
    QColor caption;   // QLabel#workDirCaption color
    QColor path;      // QLabel#workDirPath color（浏览钮常态字色同档）
    QColor accent;    // 浏览钮 hover/pressed 字色（原 QSS 注释：透明扁平文字钮仅 hover 提亮为强调色）
    QColor hoverBg;   // QToolButton#workDirBrowse:hover background-color（rgba 淡染）
    QColor pressedBg; // QToolButton#workDirBrowse:pressed background-color
};

inline WorkDirLook workDirLook(FluTheme theme)
{
    WorkDirLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.caption = QColor(169, 169, 169); l.path = QColor(175, 175, 175);
        l.accent = QColor(118, 185, 237);
        l.hoverBg = QColor(255, 255, 255, 15); l.pressedBg = QColor(255, 255, 255, 25);
        break;
    case FluTheme::AtomOneDark:
        l.caption = QColor(147, 157, 167); l.path = QColor(147, 157, 167);
        l.accent = QColor(92, 156, 255);
        l.hoverBg = QColor(255, 255, 255, 15); l.pressedBg = QColor(255, 255, 255, 25);
        break;
    case FluTheme::Light:
    default:
        l.caption = QColor(104, 104, 104); l.path = QColor(110, 110, 110);
        l.accent = QColor(0, 90, 158);
        l.hoverBg = QColor(0, 0, 0, 10); l.pressedBg = QColor(0, 0, 0, 20);
        break;
    }
    return l;
}

// 原 QSS 几何常量（三主题同值）
constexpr int kBrowseRadius = 4; // QToolButton#workDirBrowse border-radius
constexpr int kBrowsePadX = 8;   // padding: 3px 8px（左右）
constexpr int kBrowsePadY = 3;   // padding: 3px 8px（上下）

// 浏览钮（文件内辅助类，**刻意不带 Q_OBJECT**：无信号槽省 moc；成员声明仍是
// QToolButton*，clicked 信号与虚派发不受影响）。noqss 对齐批：原
// QToolButton#workDirBrowse 三态（常态透明底 + 次要灰字、hover 提亮强调色 + rgba
// 淡染、pressed 加深一档）随 QSS 退役，由 paintEvent 按主题现取；
// sizeHint 补回原 padding 量——去 QSS 后原生 sizeHint 不含 padding，按钮会紧贴文字变窄。
class BrowseButton : public QToolButton
{
public:
    explicit BrowseButton(QWidget *parent = nullptr) : QToolButton(parent)
    {
        setAutoRaise(true);
        setToolButtonStyle(Qt::ToolButtonTextOnly);
    }

    QSize sizeHint() const override
    {
        const QSize base = QToolButton::sizeHint();
        return QSize(base.width() + 2 * kBrowsePadX, base.height() + 2 * kBrowsePadY);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        const WorkDirLook look = workDirLook(FluThemeUtils::getUtils()->getTheme());
        QColor bg;
        QColor textColor = look.path; // 常态：透明底 + 与路径同档灰字
        if (isDown())
        {
            bg = look.pressedBg;
            textColor = look.accent;
        }
        else if (underMouse())
        {
            bg = look.hoverBg;
            textColor = look.accent;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (bg.isValid()) // 常态底透明，不画
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(bg);
            painter.drawRoundedRect(rect(), kBrowseRadius, kBrowseRadius);
        }
        painter.setPen(textColor);
        painter.setFont(font());
        painter.drawText(rect(), Qt::AlignCenter, QToolButton::text()); // 局部变量勿遮蔽 text()（坑台账 C2064）
    }
};

} // namespace

WorkDirPathBar::WorkDirPathBar(QWidget *parent) : QWidget(parent)
{
    auto row = new QHBoxLayout(this);
    row->setContentsMargins(4, 0, 0, 0); // 与下方输入框内文字起点同列（继承两页原布局的左缩进结论）
    row->setSpacing(8);

    m_caption = new QLabel(tr("工作目录"), this);
    m_caption->setObjectName("workDirCaption");

    m_pathLabel = new QLabel(this);
    m_pathLabel->setObjectName("workDirPath");
    m_pathLabel->setMinimumWidth(0);              // 允许被压缩，配合中间省略截断超长路径
    m_pathLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse); // 仅可选中复制，无修改交互
    m_pathLabel->installEventFilter(this);        // Resize 时按新宽度重新省略

    // 字号在代码里设定（与 elide 的 QFontMetrics 量纲一致），配色交给三主题 QSS 跟随变色。
    // 走代码设定就意味着绕开了 ThemeAware 的 QSS 字号缩放，故这里必须自己接 uiFontScale：
    // 读启动快照（非现取配置文件）保证与正文面/卡片面同一个值，否则放大后路径条不跟着变。
    // elide 量纲不受影响——refreshElidedText 读的是 m_pathLabel->font() 自身，字体与度量同源。
    QFont secondaryFont = m_caption->font();
    secondaryFont.setPixelSize(secondaryPixelSize());
    m_caption->setFont(secondaryFont);
    m_pathLabel->setFont(secondaryFont);

    row->addWidget(m_caption);
    row->addWidget(m_pathLabel);

    // noqss 对齐批：配色自治——原「宿主页面 QSS 的 QLabel#workDir* 后代选择器」
    //（NewChatPage.qss / ChatSessionPage.qss，两页同值）随两页迁移退役，改本组件
    // 自挂 followTheme 承担首刷与 themeChanged（色板单源 workDirLook）；
    // 浏览钮在 enableBrowse 时建立，建立后补调一次 applyThemeColors
    ThemeAware::followTheme(this, [this] { applyThemeColors(); });
}

void WorkDirPathBar::enableBrowse()
{
    // 幂等守卫（第六轮审计 C8）：本接口公开可重复调用，无守卫会向行布局增殖多个
    // 「浏览」按钮并重复透传 browseRequested
    if (m_browseButton)
        return;
    // 用自绘文字钮（BrowseButton，noqss 对齐批）而非 FluPushButton：后者自带样式会
    // 盖掉路径条的弱化观感（继承 NewChatPage 原结论）；原 QToolButton#workDirBrowse
    // 的三态 QSS 随页面样式表退役，改 paintEvent 现取主题
    auto browse = new BrowseButton(this);
    m_browseButton = browse;
    browse->setObjectName("workDirBrowse");
    browse->setText(tr("浏览"));
    QFont secondaryFont = browse->font();
    // 与题注/路径同一 helper：三处字号单源，且同步吃 uiFontScale
    // （本钮是文字钮，字号不一致会在同一行里读出两套尺度）
    secondaryFont.setPixelSize(secondaryPixelSize());
    browse->setFont(secondaryFont);
    connect(browse, &QToolButton::clicked, this, &WorkDirPathBar::browseRequested);

    // 构造时行布局已含 caption/path，此处追加即保持「工作目录 <路径> [浏览]」原行序
    static_cast<QHBoxLayout *>(layout())->addWidget(browse);

    // 构造尾的 followTheme 首刷早于本按钮建立（enableBrowse 由页面构造稍后调用），
    // 此处补一次配色/重绘，与主题切换路径共用同一收口
    applyThemeColors();
}

void WorkDirPathBar::setPath(const QString &path)
{
    m_path = path;
    refreshDisplay();
}

bool WorkDirPathBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_pathLabel && event->type() == QEvent::Resize)
        refreshDisplay();
    return QWidget::eventFilter(watched, event);
}

void WorkDirPathBar::changeEvent(QEvent *event)
{
    // i18n 第八轮：题注/浏览钮为常驻文案，LanguageChange 时重取 tr()；
    // 路径值是数据非文案、省略文本随 setPath/resize 重算，不在此处理
    if (event->type() == QEvent::LanguageChange) {
        m_caption->setText(tr("工作目录"));
        if (m_browseButton)
            m_browseButton->setText(tr("浏览"));
    }
    QWidget::changeEvent(event);
}

void WorkDirPathBar::refreshDisplay()
{
    m_pathLabel->setToolTip(m_path); // 全路径经 ToolTip 兜底
    const int w = m_pathLabel->width();
    m_pathLabel->setText(w > 0
                         ? QFontMetrics(m_pathLabel->font()).elidedText(m_path, Qt::ElideMiddle, w)
                         : m_path);
}

void WorkDirPathBar::applyThemeColors()
{
    const WorkDirLook look = workDirLook(FluThemeUtils::getUtils()->getTheme());
    QPalette capPal = m_caption->palette();
    capPal.setColor(QPalette::WindowText, look.caption);
    m_caption->setPalette(capPal);
    QPalette pathPal = m_pathLabel->palette();
    pathPal.setColor(QPalette::WindowText, look.path);
    m_pathLabel->setPalette(pathPal);
    // 浏览钮三态底/字色由 BrowseButton::paintEvent 按主题现取，触发重绘即可
    if (m_browseButton)
        m_browseButton->update();
}
