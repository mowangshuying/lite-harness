#include "InputDialog.h"

#include "UiScale.h" // P0 字号缩放：卡片尺寸与按钮行高按启动倍率放大

#include "ThemeAware.h"
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath> // BottomBar 圆角路径（QPainterPath 需显式 include，勿省）
#include <QResizeEvent>
#include <QShowEvent>
#include <QVBoxLayout>

#include <FluLineEdit.h>
#include <FluPushButton.h>
#include <FluStyleButton.h>
#include <FluThemeUtils.h> // noqss 对齐批：applyThemeColors 与 paintEvent 现取主题
#include <FluVSplitLine.h>

// ---- noqss 对齐批：InputDialog 三主题色板（1:1 翻译 stylesheet/<theme>/InputDialog.qss；
// QSS 文件随迁移退役，出处在此留档）。窗口本体 transparent 块未对应任何代码——
// WA_TranslucentBackground + FramelessWindowHint 已使窗口合成透明，QSS 块本就冗余。
namespace {

struct InputDialogLook
{
    QColor mask;      // QWidget#windowMask background-color（alpha 0.7 → 179）
    QColor cardBg;    // QFrame#centerWidget background-color
    QColor titleText; // QLabel#titleLabel color（light 原未写 → Qt 默认黑，取同值）
    QColor infoText;  // QLabel#infoLabel color
    QColor barBg;     // QWidget#btnWidget background-color
};

inline InputDialogLook inputDialogLook(FluTheme theme)
{
    InputDialogLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.mask = QColor(0, 0, 0, 179);
        l.cardBg = QColor(43, 43, 43);
        l.titleText = QColor(255, 255, 255);
        l.infoText = QColor(255, 255, 255);
        l.barBg = QColor(32, 32, 32);
        break;
    case FluTheme::AtomOneDark:
        l.mask = QColor(0, 0, 0, 179);
        l.cardBg = QColor(44, 48, 54);
        l.titleText = QColor(255, 255, 255);
        l.infoText = QColor(255, 255, 255);
        l.barBg = QColor(50, 54, 60);
        break;
    case FluTheme::Light:
    default:
        l.mask = QColor(74, 74, 74, 179);
        l.cardBg = QColor(255, 255, 255);
        l.titleText = QColor(0, 0, 0);
        l.infoText = QColor(91, 91, 91);
        l.barBg = QColor(243, 243, 243);
        break;
    }
    return l;
}

// 原 QSS 几何/字号常量（三主题同值）
constexpr int kCardRadius = 8;  // #centerWidget border-radius / #btnWidget 底部两角
constexpr int kTitleBasePx = 18; // #titleLabel font-size（bold）
constexpr int kInfoBasePx = 14;  // #infoLabel font-size

// 代码字号第三生效面：setFont 不经 ThemeAware::bind 的 QSS 字号改写，必须自接
// 启动快照（禁现取 fontScalePercent()，登记范式同 WorkDirPathBar::secondaryPixelSize）
inline int scaledLabelPx(int basePx)
{
    return UiScale::scaledSize(basePx, UiScale::runtimeFontScalePercent());
}

// 圆角卡片（文件内辅助类，**刻意不带 Q_OBJECT**：无信号槽省 moc；成员声明仍是
// QFrame*，虚派发走本类 paintEvent）。noqss 对齐批：原 QFrame#centerWidget 的
// QSS 圆角底退役，底色由 paintEvent 按主题现取，重绘由 InputDialog::applyThemeColors 触发。
class CenterCard : public QFrame
{
public:
    explicit CenterCard(QWidget *parent = nullptr) : QFrame(parent) {}

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(inputDialogLook(FluThemeUtils::getUtils()->getTheme()).cardBg);
        painter.drawRoundedRect(rect(), kCardRadius, kCardRadius);
    }
};

// 按钮行底（文件内辅助类，刻意不带 Q_OBJECT）：原 QSS 只圆底部两角
//（border-bottom-*-radius: 8px），上部保持直角，故手写路径而非整角 rounded rect。
class BottomBar : public QWidget
{
public:
    explicit BottomBar(QWidget *parent = nullptr) : QWidget(parent) {}

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(inputDialogLook(FluThemeUtils::getUtils()->getTheme()).barBg);
        QPainterPath path;
        const qreal r = kCardRadius;
        path.moveTo(0, 0);
        path.lineTo(width(), 0);
        path.lineTo(width(), height() - r);
        path.quadTo(width(), height(), width() - r, height());
        path.lineTo(r, height());
        path.quadTo(0, height(), 0, height() - r);
        path.closeSubpath();
        painter.drawPath(path);
    }
};

} // namespace

// 静态便捷入口：栈上构造 + exec，语义对齐 QInputDialog::getText
QPair<QString, bool> InputDialog::getInputText(QWidget *parent,
                                                     const QString &title,
                                                     const QString &label,
                                                     const QString &text,
                                                     QLineEdit::EchoMode echoMode)
{
    InputDialog dialog(parent);
    dialog.setTitle(title);
    dialog.setLabel(label);
    dialog.setText(text);
    dialog.setEchoMode(echoMode);
    const bool accepted = dialog.exec() == QDialog::Accepted;
    return {dialog.text(), accepted};
}

InputDialog::InputDialog(QWidget *parent) : QDialog(parent), m_parentWidget(parent)
{
    // —— 窗口骨架：与 FluMessageBox 同款（遮罩 + 居中卡片），卡片稍高以容纳输入行 ——
    auto boxLayout = new QHBoxLayout(this);

    // 遮罩刻意**不进布局**：它是纯子控件，几何由构造/resizeEvent/eventFilter 里那三处
    // m_windowMask->resize(m_parentWidget->size()) 手动铺满（同 FluMessageBox 原版——其
    // m_boxLayout 全文只 addWidget 卡片一处）。一旦 addWidget 进 QHBoxLayout，布局即接管
    // 它的几何：空 QWidget 无 sizeHint、minimumSize 为 0，卡片又 fixedSize + stretch 1 吃掉
    // 全部富余，遮罩实测被压成 **0x782** 且被 contentsMargins 内缩到起点 (9,9)，等于完全没有
    // 遮罩；同时那三处手动 resize 全部沦为无效代码（被下一次布局激活覆盖）。改 stretch 也救不
    // 了——横向布局里一个子件无法跨越另一个子件所占的那一格（实测 stretch 1 只得 597 宽）。
    // 勿「顺手」把这行加回来。
    m_windowMask = new QWidget(this);
    m_windowMask->setObjectName("windowMask"); // 配色见 stylesheet/<theme>/InputDialog.qss

    m_card = new CenterCard(this);
    m_card->setObjectName("centerWidget"); // 底色/圆角 8 见文件内 CenterCard::paintEvent（noqss）
    // P0 字号缩放：卡片此前写死 360×232，而标题/说明是 wordWrap —— uiFontScale 放大或
    // 英文长提示下文字变成 3~4 行，底部输入行与按钮行被压掉且卡片无滚动。宽度同时设
    // 上限 640：200% 时 720px 在最小窗口（900）里已逼近边界，640 仍能容纳两枚 130px 按钮。
    m_card->setFixedSize(qMin(UiScale::scaled(360), 640), UiScale::scaled(232));
    boxLayout->addWidget(m_card, 1, Qt::AlignCenter);

    auto cardLayout = new QVBoxLayout(m_card);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);
    cardLayout->setAlignment(Qt::AlignTop);

    // 内容区：标题 → 提示（可隐藏）→ 输入框，底部拉伸使其贴顶成组
    auto contentLayout = new QVBoxLayout();
    contentLayout->setContentsMargins(24, 32, 24, 0);
    contentLayout->setSpacing(0);

    m_titleLabel = new QLabel(m_card);
    m_titleLabel->setObjectName("titleLabel");
    m_titleLabel->setWordWrap(true);

    m_infoLabel = new QLabel(m_card);
    m_infoLabel->setObjectName("infoLabel");
    m_infoLabel->setWordWrap(true);

    m_lineEdit = new FluLineEdit(m_card);

    contentLayout->addWidget(m_titleLabel);
    contentLayout->addSpacing(6);
    contentLayout->addWidget(m_infoLabel);
    contentLayout->addSpacing(12);
    contentLayout->addWidget(m_lineEdit);
    contentLayout->addStretch(1);
    cardLayout->addLayout(contentLayout);

    cardLayout->addWidget(new FluVSplitLine(m_card));

    // 按钮行：确定（FluStyleButton 强调样式）在前、取消在后，同 FluMessageBox 排布与宽度
    m_btnWidget = new BottomBar(m_card);
    m_btnWidget->setObjectName("btnWidget"); // 灰底+底部两角圆角 8 见文件内 BottomBar::paintEvent（noqss）
    // P0 字号缩放：按钮行 80px 承载两枚按钮的文字，随倍率放大
    m_btnWidget->setFixedHeight(UiScale::scaled(80));

    auto btnLayout = new QHBoxLayout(m_btnWidget);
    btnLayout->setContentsMargins(24, 0, 24, 0);
    btnLayout->setSpacing(10);

    m_okButton = new FluStyleButton(m_btnWidget);
    m_okButton->setText(tr("确定"));
    m_okButton->setFixedWidth(UiScale::scaled(130));
    m_okButton->setDefault(true); // Enter 兜底（FluLineEdit 自身回车走下方 returnPressed 通路）

    m_cancelButton = new FluPushButton(m_btnWidget);
    m_cancelButton->setText(tr("取消"));
    m_cancelButton->setFixedWidth(UiScale::scaled(130));

    btnLayout->addWidget(m_okButton);
    btnLayout->addWidget(m_cancelButton);
    btnLayout->addStretch(1);
    cardLayout->addWidget(m_btnWidget);

    setWindowFlags(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);

    connect(m_lineEdit, &FluLineEdit::returnPressed, m_okButton, &FluStyleButton::click); // 回车=确定
    connect(m_okButton, &FluStyleButton::clicked, this, &QDialog::accept);
    connect(m_cancelButton, &FluPushButton::clicked, this, &QDialog::reject);
    // Esc=reject 为 QDialog 原生行为，无需接线

    if (m_parentWidget)
    {
        // 同 FluMessageBox：铺满父窗做遮罩，并跟随父窗尺寸变化
        setGeometry(0, 0, m_parentWidget->width(), m_parentWidget->height());
        m_windowMask->resize(m_parentWidget->size());
        m_parentWidget->installEventFilter(this);
    }
    else
    {
        m_windowMask->hide(); // 无父窗退化为无遮罩小窗，卡片由布局撑出窗口尺寸
    }

    // QDialog 无 FluWidget 的主题自动联动，本回调即本对话框唯一的主题首刷 + themeChanged 订阅。
    // noqss 对齐批：InputDialog.qss 退役——遮罩/卡片/按钮行/两段 label 配色在
    // applyThemeColors 收口（色单源 inputDialogLook；卡片与按钮行底色由辅助类
    // paintEvent 现取，此处触发重绘）
    ThemeAware::followTheme(this, [this] { applyThemeColors(); });
}

void InputDialog::applyThemeColors()
{
    const InputDialogLook look = inputDialogLook(FluThemeUtils::getUtils()->getTheme());
    // 遮罩：半透明底 autofill 承担（原 #windowMask QSS 退役；alpha 0.7 折 179）
    QPalette maskPal = m_windowMask->palette();
    maskPal.setColor(QPalette::Window, look.mask);
    m_windowMask->setPalette(maskPal);
    m_windowMask->setAutoFillBackground(true);
    // 两段 label：palette 字色 + 代码字号（第三生效面，经 UiScale 启动快照缩放；
    // light 标题原 QSS 未写色 = Qt 默认黑，取同值）。背景 transparent 块无对应——
    // QLabel 默认不 autofill，本就透明
    QPalette titlePal = m_titleLabel->palette();
    titlePal.setColor(QPalette::WindowText, look.titleText);
    m_titleLabel->setPalette(titlePal);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPixelSize(scaledLabelPx(kTitleBasePx));
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);

    QPalette infoPal = m_infoLabel->palette();
    infoPal.setColor(QPalette::WindowText, look.infoText);
    m_infoLabel->setPalette(infoPal);
    QFont infoFont = m_infoLabel->font();
    infoFont.setPixelSize(scaledLabelPx(kInfoBasePx));
    m_infoLabel->setFont(infoFont);
    // 卡片/按钮行底色由各自 paintEvent 现取主题，此处只需触发重绘
    m_card->update();
    m_btnWidget->update();
}

void InputDialog::setTitle(const QString &title)
{
    m_titleLabel->setText(title);
}

void InputDialog::setLabel(const QString &label)
{
    m_infoLabel->setVisible(!label.isEmpty());
    m_infoLabel->setText(label);
}

void InputDialog::setText(const QString &text)
{
    m_lineEdit->setText(text);
}

void InputDialog::setEchoMode(QLineEdit::EchoMode mode)
{
    m_lineEdit->setEchoMode(mode);
}

QString InputDialog::text() const
{
    return m_lineEdit->text();
}

void InputDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    m_lineEdit->setFocus();  // 打开即聚焦，无需点击
    m_lineEdit->selectAll(); // 预填内容全选，直接输入即整体替换
}

void InputDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_parentWidget)
    {
        m_windowMask->resize(m_parentWidget->size());
        resize(m_parentWidget->size());
    }
}

bool InputDialog::eventFilter(QObject *obj, QEvent *event)
{
    // 父窗尺寸变化时同步遮罩与窗口（同 FluMessageBox），并让卡片保持居中
    if (obj == m_parentWidget && event->type() == QEvent::Resize)
    {
        m_windowMask->resize(m_parentWidget->size());
        resize(m_parentWidget->size());
    }
    return QDialog::eventFilter(obj, event);
}
