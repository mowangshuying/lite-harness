#include "PermissionCard.h"

#include "UiScale.h" // P0 字号缩放：徽章位/按钮高/最小宽按启动倍率放大
#include "ThemeAware.h"
#include "ToolTagKind.h"
#include <FluThemeUtils.h>
#include <QFontMetrics>
#include <QPainter>
#include <QPalette>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QPair>
#include <QPushButton>
#include <QResizeEvent>
#include <QShortcut>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <utility> // std::as_const（遍历快捷键表）

// ============================================================================
// noqss 对齐批：本卡全部配色（stylesheet/<theme>/PermissionCard.qss 的 1:1 翻译）
// 与三个自绘小件（原 QSS 的圆角底/描边/圆徽章由 paintEvent 承担）。
// 六类工具语义色表（toolTag）与 ToolBlock #toolTag 同源——批 4 收口统一进
// ThemeColors.h，此前 PermissionCard/ToolBlock 两处各自持有（登记于台账）。
// ============================================================================
namespace {

struct PermColors
{
    QColor bodyBg, bodyBorder;
    QColor badgeBg, badgeText;
    QColor title, tag, tagBg, verb, summary, reason;
    QColor denyBg, denyBorder, denyText;
    QColor denyHoverBg, denyPressedBg, denyPressedText, denyFocusBorder;
    QColor allowBorder, allowText, allowHoverBg, allowPressedBg, allowFocusBorder;
    QColor traceIcon, traceIconAllowed, traceLabel;
};

PermColors permColors(FluTheme theme)
{
    PermColors c;
    switch (theme)
    {
    case FluTheme::Dark:
        c.bodyBg = QColor(255, 196, 10, 12);     c.bodyBorder = QColor(255, 196, 10, 45);
        c.badgeBg = QColor(255, 196, 10);        c.badgeText = QColor(32, 32, 32);
        c.title = QColor(220, 220, 220);
        c.tag = QColor(200, 200, 200);           c.tagBg = QColor(255, 255, 255, 14);
        c.verb = QColor(153, 153, 153);
        c.summary = QColor(200, 200, 200);
        c.reason = QColor(255, 214, 122);
        c.denyBg = QColor(51, 51, 51);           c.denyBorder = QColor(255, 255, 255, 22);
        c.denyText = QColor(220, 220, 220);
        c.denyHoverBg = QColor(57, 57, 57);
        c.denyPressedBg = QColor(48, 48, 48);    c.denyPressedText = QColor(170, 170, 170);
        c.denyFocusBorder = QColor(153, 153, 153);
        c.allowBorder = QColor(255, 196, 10, 120);
        c.allowText = QColor(255, 214, 122);
        c.allowHoverBg = QColor(255, 196, 10, 18);
        c.allowPressedBg = QColor(255, 196, 10, 28);
        c.allowFocusBorder = QColor(255, 214, 122);
        c.traceIcon = QColor(163, 163, 163);     c.traceIconAllowed = QColor(108, 203, 91);
        c.traceLabel = QColor(163, 163, 163);
        break;
    case FluTheme::AtomOneDark:
        c.bodyBg = QColor(229, 192, 123, 12);    c.bodyBorder = QColor(229, 192, 123, 45);
        c.badgeBg = QColor(229, 192, 123);       c.badgeText = QColor(40, 44, 52);
        c.title = QColor(210, 214, 222);
        c.tag = QColor(212, 216, 224);           c.tagBg = QColor(255, 255, 255, 16);
        c.verb = QColor(171, 178, 191);
        c.summary = QColor(212, 216, 224);
        c.reason = QColor(229, 192, 123);
        c.denyBg = QColor(60, 66, 76);           c.denyBorder = QColor(72, 78, 89);
        c.denyText = QColor(220, 223, 228);
        c.denyHoverBg = QColor(66, 72, 82);
        c.denyPressedBg = QColor(56, 61, 70);    c.denyPressedText = QColor(171, 178, 191);
        c.denyFocusBorder = QColor(140, 148, 160);
        c.allowBorder = QColor(229, 192, 123, 120);
        c.allowText = QColor(229, 192, 123);
        c.allowHoverBg = QColor(229, 192, 123, 18);
        c.allowPressedBg = QColor(229, 192, 123, 28);
        c.allowFocusBorder = QColor(229, 192, 123);
        c.traceIcon = QColor(147, 157, 167);     c.traceIconAllowed = QColor(152, 195, 121);
        c.traceLabel = QColor(147, 157, 167);
        break;
    case FluTheme::Light:
    default:
        c.bodyBg = QColor(194, 127, 0, 10);      c.bodyBorder = QColor(194, 127, 0, 55);
        c.badgeBg = QColor(194, 127, 0);         c.badgeText = QColor(255, 255, 255);
        c.title = QColor(60, 60, 60);
        c.tag = QColor(60, 60, 60);              c.tagBg = QColor(0, 0, 0, 10);
        c.verb = QColor(96, 96, 96);
        c.summary = QColor(60, 60, 60);
        c.reason = QColor(157, 93, 0);
        c.denyBg = QColor(255, 255, 255);        c.denyBorder = QColor(0, 0, 0, 40);
        c.denyText = QColor(60, 60, 60);
        c.denyHoverBg = QColor(246, 246, 246);
        c.denyPressedBg = QColor(238, 238, 238); c.denyPressedText = QColor(96, 96, 96);
        c.denyFocusBorder = QColor(96, 96, 96);
        c.allowBorder = QColor(194, 127, 0, 140);
        c.allowText = QColor(157, 93, 0);
        c.allowHoverBg = QColor(194, 127, 0, 18);
        c.allowPressedBg = QColor(194, 127, 0, 30);
        c.allowFocusBorder = QColor(157, 93, 0);
        c.traceIcon = QColor(92, 92, 92);        c.traceIconAllowed = QColor(16, 124, 16);
        c.traceLabel = QColor(92, 92, 92);
        break;
    }
    return c;
}

// 六类工具语义类别色（read/search/write/run/plan/delegate；出处各主题 PermissionCard.qss
// 的 #pcTag[toolTagKind=...] 组，与 ToolBlock #toolTag 同源）。未知 kind 返回无效
// QColor，调用方保持 #pcTag 基础色。
QColor toolTagColor(FluTheme theme, const QString &kind)
{
    if (theme == FluTheme::Dark)
    {
        if (kind == QLatin1String("read")) return QColor(126, 180, 230);
        if (kind == QLatin1String("search")) return QColor(115, 200, 214);
        if (kind == QLatin1String("write")) return QColor(198, 146, 226);
        if (kind == QLatin1String("run")) return QColor(235, 160, 90);
        if (kind == QLatin1String("plan")) return QColor(226, 190, 105);
        if (kind == QLatin1String("delegate")) return QColor(140, 205, 152);
    }
    else if (theme == FluTheme::AtomOneDark)
    {
        if (kind == QLatin1String("read")) return QColor(97, 175, 239);
        if (kind == QLatin1String("search")) return QColor(86, 182, 194);
        if (kind == QLatin1String("write")) return QColor(186, 141, 221);
        if (kind == QLatin1String("run")) return QColor(209, 154, 102);
        if (kind == QLatin1String("plan")) return QColor(229, 192, 123);
        if (kind == QLatin1String("delegate")) return QColor(152, 195, 121);
    }
    else
    {
        if (kind == QLatin1String("read")) return QColor(30, 96, 176);
        if (kind == QLatin1String("search")) return QColor(0, 120, 143);
        if (kind == QLatin1String("write")) return QColor(142, 76, 172);
        if (kind == QLatin1String("run")) return QColor(167, 88, 26);
        if (kind == QLatin1String("plan")) return QColor(141, 103, 19);
        if (kind == QLatin1String("delegate")) return QColor(39, 125, 69);
    }
    return QColor();
}

QColor toolTagBg(FluTheme theme, const QString &kind)
{
    if (theme == FluTheme::Dark)
    {
        if (kind == QLatin1String("read")) return QColor(126, 180, 230, 30);
        if (kind == QLatin1String("search")) return QColor(115, 200, 214, 30);
        if (kind == QLatin1String("write")) return QColor(198, 146, 226, 30);
        if (kind == QLatin1String("run")) return QColor(235, 160, 90, 30);
        if (kind == QLatin1String("plan")) return QColor(226, 190, 105, 30);
        if (kind == QLatin1String("delegate")) return QColor(140, 205, 152, 30);
    }
    else if (theme == FluTheme::AtomOneDark)
    {
        if (kind == QLatin1String("read")) return QColor(97, 175, 239, 28);
        if (kind == QLatin1String("search")) return QColor(86, 182, 194, 28);
        if (kind == QLatin1String("write")) return QColor(186, 141, 221, 28);
        if (kind == QLatin1String("run")) return QColor(209, 154, 102, 28);
        if (kind == QLatin1String("plan")) return QColor(229, 192, 123, 28);
        if (kind == QLatin1String("delegate")) return QColor(152, 195, 121, 28);
    }
    else
    {
        if (kind == QLatin1String("read")) return QColor(30, 96, 176, 18);
        if (kind == QLatin1String("search")) return QColor(0, 128, 152, 18);
        if (kind == QLatin1String("write")) return QColor(142, 76, 172, 18);
        if (kind == QLatin1String("run")) return QColor(190, 100, 30, 18);
        if (kind == QLatin1String("plan")) return QColor(150, 110, 20, 18);
        if (kind == QLatin1String("delegate")) return QColor(40, 128, 70, 18);
    }
    return QColor();
}

// —— 自绘小件（原 QSS 的圆角/描边/圆徽章由 paintEvent 承担；色值经 permColors 现取）——

// 待决主体卡：琥珀淡染底 + 1px 描边 + 圆角 6（#pcBody）
class PermBodyPanel : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const PermColors c = permColors(FluThemeUtils::getUtils()->getTheme());
        p.setPen(QPen(c.bodyBorder, 1));
        p.setBrush(c.bodyBg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);
    }
};

// 圆形警示徽章：琥珀圆底 + 居中字符（#pcBadge；文字色经 palette 由 applyColors 注入）
class PermBadge : public QLabel
{
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const PermColors c = permColors(FluThemeUtils::getUtils()->getTheme());
        p.setPen(Qt::NoPen);
        p.setBrush(c.badgeBg);
        p.drawEllipse(rect().adjusted(0, 0, -1, -1));
        QLabel::paintEvent(event); // 未 autofill 时基类只画文字（色来自 palette）
    }
};

// 等宽工具名小片：圆角 4 底片 + palette 文字（#pcTag；底/字色可被类别色覆盖）
class PermChip : public QLabel
{
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const PermColors c = permColors(FluThemeUtils::getUtils()->getTheme());
        const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
        const QString kind = property("toolTagKind").toString();
        const QColor catBg = toolTagBg(theme, kind);
        p.setPen(Qt::NoPen);
        p.setBrush(catBg.isValid() ? catBg : c.tagBg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);
        QLabel::paintEvent(event);
    }
};

// 审批三钮（#pcDenyButton/#pcAllowButton/#pcRememberButton）：圆角 4 底/描边/文字，
// hover/pressed/focus 手动判定（原 QSS :hover/:pressed/:focus 由选择器承担）
class PermButton : public QPushButton
{
public:
    using QPushButton::QPushButton;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const PermColors c = permColors(FluThemeUtils::getUtils()->getTheme());
        const bool deny = objectName() == QLatin1String("pcDenyButton");
        // 注意：局部色名避开 text——QPushButton::text() 成员会被同名局部变量遮蔽（C2064）
        QColor textColor = deny ? c.denyText : c.allowText;
        QColor bg = deny ? c.denyBg : QColor(Qt::transparent);
        QColor border = deny ? c.denyBorder : c.allowBorder;
        if (isDown())
        {
            if (deny) { bg = c.denyPressedBg; textColor = c.denyPressedText; }
            else bg = c.allowPressedBg;
        }
        else if (underMouse())
            bg = deny ? c.denyHoverBg : c.allowHoverBg;
        if (hasFocus())
            border = deny ? c.denyFocusBorder : c.allowFocusBorder;
        p.setPen(QPen(border, 1));
        p.setBrush(bg);
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);
        p.setPen(textColor);
        p.setFont(font());
        p.drawText(rect(), Qt::AlignCenter, text());
    }

    void enterEvent(QEnterEvent *event) override
    {
        QPushButton::enterEvent(event);
        update();
    }

    void leaveEvent(QEvent *event) override
    {
        QPushButton::leaveEvent(event);
        update();
    }
};

} // namespace

QString PermissionCard::translateReason(const QString &reason)
{
    // 后端契约为固定英文短句；未知 reason 原样展示，避免信息丢失。
    // 【同步纪律（第十一轮 F7）】AgentLoop::checkPermissionRules 的每个英文 reason
    // 返回点新增时必须在此登记对应中文词条，否则未知英文串原样泄漏上屏（EN UI 下
    // 恰好可读，zh UI 下即成翻译缺口）
    if (reason == QLatin1String("Writing outside workspace"))
        return tr("正在尝试访问工作区之外的路径");
    if (reason == QLatin1String("Potentially destructive command"))
        return tr("疑似破坏性命令");
    // s14/s16 补登记：此前 MCP 门 reason 未词条化（s14 遗留缺口），workflow 门同批补入。
    if (reason == QLatin1String("MCP tool policy requires confirmation"))
        return tr("MCP 工具策略要求确认");
    if (reason == QLatin1String("Workflow policy requires confirmation"))
        return tr("工作流策略要求确认");
    return reason;
}

QString PermissionCard::toolPendingText(const QString &toolName)
{
    // 与 ToolBlock::toolTitleText 的完成词条同一动词根：已执行 <-> 请求执行
    if (toolName == QLatin1String("bash"))
        return tr("请求执行");
    if (toolName == QLatin1String("read_file"))
        return tr("请求读取");
    if (toolName == QLatin1String("write_file"))
        return tr("请求写入");
    if (toolName == QLatin1String("edit_file"))
        return tr("请求编辑");
    if (toolName == QLatin1String("glob"))
        return tr("请求查找");
    return tr("请求执行");
}

PermissionCard::PermissionCard(QWidget *parent) : FluWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // —— 待决态主体 ——
    m_body = new PermBodyPanel(this);
    m_body->setObjectName(QStringLiteral("pcBody"));
    auto bodyLayout = new QVBoxLayout(m_body);
    bodyLayout->setContentsMargins(12, 10, 12, 10);
    bodyLayout->setSpacing(6);

    // 行 1：警示徽章 + 标题
    auto row1 = new QHBoxLayout();
    row1->setContentsMargins(0, 0, 0, 0);
    row1->setSpacing(8);
    m_badgeLabel = new PermBadge(QStringLiteral("!"), m_body);
    m_badgeLabel->setObjectName(QStringLiteral("pcBadge"));
    m_badgeLabel->setFixedSize(UiScale::scaled(18), UiScale::scaled(18));
    m_badgeLabel->setAlignment(Qt::AlignCenter);
    m_titleLabel = new QLabel(tr("需要权限确认"), m_body);
    m_titleLabel->setObjectName(QStringLiteral("pcTitle"));
    row1->addWidget(m_badgeLabel, 0, Qt::AlignVCenter);
    row1->addWidget(m_titleLabel, 0, Qt::AlignVCenter);
    row1->addStretch(1);

    // 行 2：工具名标签 + 待决词条 + 关键参数（缩进 26 = 徽章宽 18 + 间距 8，与标题对齐）
    auto row2 = new QHBoxLayout();
    row2->setContentsMargins(26, 0, 0, 0);
    row2->setSpacing(8);
    m_tagLabel = new PermChip(m_body);
    m_tagLabel->setObjectName(QStringLiteral("pcTag"));
    // noqss 对齐批：原 QSS padding: 1px 6px 由 contentsMargins 承担（圆角底片由 PermChip 自绘）
    m_tagLabel->setContentsMargins(6, 1, 6, 1);
    m_verbLabel = new QLabel(m_body);
    m_verbLabel->setObjectName(QStringLiteral("pcVerb"));
    m_summaryLabel = new QLabel(m_body);
    m_summaryLabel->setObjectName(QStringLiteral("pcSummary"));
    m_summaryLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    row2->addWidget(m_tagLabel, 0, Qt::AlignVCenter);
    row2->addWidget(m_verbLabel, 0, Qt::AlignVCenter);
    row2->addWidget(m_summaryLabel, 1, Qt::AlignVCenter);

    // 行 3：风险原因 + 操作按钮（拒绝在左、允许在右；拒绝为默认焦点）
    auto row3 = new QHBoxLayout();
    row3->setContentsMargins(26, 0, 0, 0);
    row3->setSpacing(8);
    m_reasonLabel = new QLabel(m_body);
    m_reasonLabel->setObjectName(QStringLiteral("pcReason"));
    m_denyButton = new PermButton(tr("拒绝"), m_body);
    m_denyButton->setObjectName(QStringLiteral("pcDenyButton"));
    m_allowButton = new PermButton(tr("允许"), m_body);
    m_allowButton->setObjectName(QStringLiteral("pcAllowButton"));
    // 「本会话允许」= 允许本次 + 把 (toolName, reason) 记入会话级放行表（AgentLoop::resolvePermission(true, true)）。
    // 刻意不挂快捷键：Y 只放行本次；盲按成整会话放行是比多点一次贵得多的错误。
    m_rememberButton = new PermButton(tr("本会话允许"), m_body);
    m_rememberButton->setObjectName(QStringLiteral("pcRememberButton"));
    // 快捷键提示（P1-7）：键位必须可见，否则「Esc/N 拒绝、Y 允许」只有读过代码的人知道。
    // 挂在 tooltip 而非按钮文案上——文案宽度参与省略号计算，加括号会挤掉参数摘要。
    m_denyButton->setToolTip(tr("快捷键：N 或 Esc"));
    m_allowButton->setToolTip(tr("快捷键：Y"));
    m_rememberButton->setToolTip(tr("允许本次，且本会话内同类请求（同一工具、同一原因）不再询问"));
    for (auto *button : {m_denyButton, m_allowButton, m_rememberButton})
    {
        button->setFixedHeight(UiScale::scaled(28));
        button->setMinimumWidth(UiScale::scaled(64));
        button->setCursor(Qt::PointingHandCursor);
    }
    row3->addWidget(m_reasonLabel, 0, Qt::AlignVCenter);
    row3->addStretch(1);
    row3->addWidget(m_denyButton, 0, Qt::AlignVCenter);
    row3->addWidget(m_allowButton, 0, Qt::AlignVCenter);
    row3->addWidget(m_rememberButton, 0, Qt::AlignVCenter);

    bodyLayout->addLayout(row1);
    bodyLayout->addLayout(row2);
    bodyLayout->addLayout(row3);

    // —— 裁决留痕（单行，弱化呈现，保留在时间线中）——
    m_traceWidget = new QWidget(this);
    m_traceWidget->setObjectName(QStringLiteral("pcTrace"));
    auto traceLayout = new QHBoxLayout(m_traceWidget);
    traceLayout->setContentsMargins(4, 2, 4, 2);
    traceLayout->setSpacing(6);
    m_traceIcon = new QLabel(m_traceWidget);
    m_traceIcon->setObjectName(QStringLiteral("pcTraceIcon"));
    m_traceIcon->setFixedWidth(16);
    m_traceIcon->setAlignment(Qt::AlignCenter);
    m_traceLabel = new QLabel(m_traceWidget);
    m_traceLabel->setObjectName(QStringLiteral("pcTraceLabel"));
    m_traceLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    traceLayout->addWidget(m_traceIcon, 0, Qt::AlignVCenter);
    traceLayout->addWidget(m_traceLabel, 1, Qt::AlignVCenter);
    m_traceWidget->setVisible(false);

    rootLayout->addWidget(m_body);
    rootLayout->addWidget(m_traceWidget);

    connect(m_denyButton, &QPushButton::clicked, this, [this]() { handleDecision(false); });
    connect(m_allowButton, &QPushButton::clicked, this, [this]() { handleDecision(true); });
    connect(m_rememberButton, &QPushButton::clicked, this, &PermissionCard::handleRemember);

    // 键盘裁决（P1-7）：Esc / N 拒绝、Y 允许，与「拒绝钮持默认焦点、回车即拒」的
    // 既有安全默认同向——键盘路径同样以拒绝为缺省，不允许出现「盲按回车=放行」。
    // context 必须是 WidgetWithChildrenContext：全局快捷键会把输入框里的字母 y、
    // 别处关弹窗的 Esc 统统误吞成一次权限裁决，那是比「没有快捷键」严重得多的回归。
    // 焦点由 setPermissionRequest 的 singleShot 落到拒绝钮，故正常审批流必然命中本卡。
    const QVector<QPair<int, bool>> keys = { { Qt::Key_Escape, false }, { Qt::Key_N, false }, { Qt::Key_Y, true } };
    for (const auto &entry : keys)
    {
        auto *shortcut = new QShortcut(QKeySequence(entry.first), this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        const bool allow = entry.second;
        connect(shortcut, &QShortcut::activated, this, [this, allow]() { handleDecision(allow); });
        m_decisionShortcuts.append(shortcut);
    }

    // noqss 对齐批：QSS 链退役，全卡配色经 applyColors（色组为本文件匿名 namespace
    // 的 permColors/toolTag 色——1:1 翻译自 stylesheet/<theme>/PermissionCard.qss）；
    // 主题切换经 followTheme 重放
    ThemeAware::followTheme(this, [this] { applyColors(); });
}

void PermissionCard::setPermissionRequest(const QString &toolName, const QString &summary,
                                          const QString &reason)
{
    m_toolName = toolName;
    m_summary = summary;

    m_tagLabel->setText(toolName);
    // 工具名标签与 ToolBlock 共用同一套语义类别着色，保持两处视图的视觉语言一致。
    // noqss 对齐批：原 ToolTagKind::applyTo（写动态属性喂 QSS 属性选择器）退役——
    // 类别经 ToolTagKindNames::nameForTool 在 applyColors 里查色表覆盖 palette
    applyColors();
    m_verbLabel->setText(toolPendingText(toolName));
    m_reasonLabel->setText(translateReason(reason));
    refreshTexts();

    // 新请求到达：快捷键重新武装（本方法可能被同一实例复用；上一轮的锁定要在此解除）
    setDecisionShortcutsEnabled(true);

    // 拒绝按钮持有默认焦点（安全优先）；延迟到事件循环，确保卡片已入布局可见后生效。
    // 这一步同时是键盘裁决的入口——Esc/N/Y 走 WidgetWithChildrenContext，
    // 焦点必须落在本卡内才会命中，默认焦点即快捷键的作用域锚点。
    QTimer::singleShot(0, m_denyButton, [this]() {
        if (!m_resolved)
            m_denyButton->setFocus();
    });
}

void PermissionCard::setDecisionShortcutsEnabled(bool enabled)
{
    // 留痕态的卡片仍挂在时间线里（用户可滚回去看），若快捷键继续活着，
    // 事后焦点一旦落回本卡（Tab 经过）就会按 Y 追发一次已定局的裁决。
    for (QShortcut *shortcut : std::as_const(m_decisionShortcuts))
        shortcut->setEnabled(enabled);
}

void PermissionCard::handleDecision(bool allow)
{
    if (m_resolved)
        return; // 防双击/竞态：首次点击即锁定裁决
    m_resolved = true;
    setDecisionShortcutsEnabled(false); // 键盘路径与点击路径同样一次性锁定
    m_denyButton->setEnabled(false);
    m_allowButton->setEnabled(false);
    m_rememberButton->setEnabled(false);
    applyTrace(allow);
    emit userResolved(allow);
}

void PermissionCard::handleRemember()
{
    // 「本会话允许」：与 handleDecision(true) 同一套一次性锁定，差别只在留痕后缀与信号——
    // 后端据此把 (toolName, reason) 记入会话级放行表。无快捷键路径会到达这里。
    if (m_resolved)
        return;
    m_resolved = true;
    setDecisionShortcutsEnabled(false);
    m_denyButton->setEnabled(false);
    m_allowButton->setEnabled(false);
    m_rememberButton->setEnabled(false);
    applyTrace(true, /*remembered = */ true);
    emit userRememberResolved();
}

void PermissionCard::resolveDenySilently()
{
    if (m_resolved)
        return;
    m_resolved = true;
    setDecisionShortcutsEnabled(false); // 外部收口同样锁死键盘路径，避免 stop 后残留可裁决卡
    applyTrace(false); // 外部收口（用户 stop 等）：与后端自动拒绝一致，不发信号
}

void PermissionCard::applyTrace(bool allow, bool remembered)
{
    m_body->setVisible(false);
    m_traceWidget->setVisible(true);

    m_traceIcon->setText(allow ? QStringLiteral("✓") : QStringLiteral("✕"));
    m_traceIcon->setProperty("outcome", allow ? QStringLiteral("allowed")
                                              : QStringLiteral("denied"));
    // noqss 对齐批：原 [outcome=...] 属性选择器切色退役——留痕图标色由
    // applyColors 按 outcome 属性分支重设（属性保留为状态记录，不再喂 QSS）
    applyColors();

    const QString prefix = allow ? tr("已允许") : tr("已拒绝");
    // 「本会话允许」的留痕必须说出它比单次允许多做了什么——用户滚回时间线时要能认出
    // 是哪一次点击让后面的同类请求不再弹卡
    const QString suffix = (allow && remembered) ? tr(" · 本会话不再询问") : QString();
    const QString line = prefix
                         + QStringLiteral(" · ") + toolPendingText(m_toolName)
                         + QStringLiteral(" · ") + singleLineText(m_summary) + suffix;
    m_traceLabel->setText(line);
    m_traceLabel->setToolTip(line);
    refreshTexts();
    updateGeometry();
}

// noqss 对齐批：全卡配色（原 PermissionCard.qss 的 color/font-size/font-weight 全部
// 代码化；字号走 UiScale::scaled 面③，家族 fallback 与原 font-family 列表一致）。
// 自绘件（PermBodyPanel/PermBadge/PermChip/PermButton）经 update() 重读匿名
// namespace 色组现取；QLabel 文字色走 palette（WindowText）。
void PermissionCard::applyColors()
{
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    const PermColors c = permColors(theme);

    auto setLabel = [](QLabel *label, const QColor &text) {
        QPalette pal = label->palette();
        pal.setColor(QPalette::WindowText, text);
        label->setPalette(pal);
    };
    auto fontOf = [](int px, bool bold = false) {
        QFont f;
        f.setPixelSize(UiScale::scaled(px));
        f.setBold(bold);
        return f;
    };
    auto monoFontOf = [fontOf](int px) {
        QFont f = fontOf(px);
        f.setFamilies({QStringLiteral("Consolas"), QStringLiteral("Courier New"),
                       QStringLiteral("monospace")});
        return f;
    };

    m_badgeLabel->setFont(fontOf(12, true));
    m_titleLabel->setFont(fontOf(14, true));
    m_tagLabel->setFont(monoFontOf(12));
    m_verbLabel->setFont(fontOf(13));
    m_summaryLabel->setFont(monoFontOf(12));
    m_reasonLabel->setFont(fontOf(12));
    m_traceIcon->setFont(fontOf(13, true));
    m_traceLabel->setFont(fontOf(13));
    for (auto *button : {m_denyButton, m_allowButton, m_rememberButton})
        button->setFont(fontOf(13));

    setLabel(m_titleLabel, c.title);
    setLabel(m_verbLabel, c.verb);
    setLabel(m_summaryLabel, c.summary);
    setLabel(m_reasonLabel, c.reason);
    setLabel(m_traceLabel, c.traceLabel);
    setLabel(m_badgeLabel, c.badgeText);
    // pcTag：基础色 + 类别色覆盖（原 #pcTag[toolTagKind=...] 属性选择器组；
    // 类别映射单源 ToolTagKindNames::nameForTool）
    QColor tagText = c.tag;
    const QColor catText = toolTagColor(theme, ToolTagKindNames::nameForTool(m_toolName));
    if (catText.isValid())
        tagText = catText;
    setLabel(m_tagLabel, tagText);
    // pcTraceIcon：outcome 分支（原 [outcome="allowed"] 属性选择器）
    const bool allowed = m_traceIcon->property("outcome").toString()
                         == QLatin1String("allowed");
    setLabel(m_traceIcon, allowed ? c.traceIconAllowed : c.traceIcon);

    // 自绘件重读色组
    m_body->update();
    m_badgeLabel->update();
    m_tagLabel->update();
    for (auto *button : {m_denyButton, m_allowButton, m_rememberButton})
        button->update();
}

QString PermissionCard::singleLineText(const QString &text)
{
    QString line = text;
    line.replace(QLatin1Char('\r'), QLatin1Char(' '));
    line.replace(QLatin1Char('\n'), QLatin1Char(' '));
    line.replace(QLatin1Char('\t'), QLatin1Char(' '));
    return line.simplified();
}

void PermissionCard::refreshTexts()
{
    if (m_summary.isEmpty())
    {
        m_summaryLabel->setText(QString());
        m_summaryLabel->setToolTip(QString());
        return;
    }

    const QString text = singleLineText(m_summary);

    // 行 2 可用宽度 = 卡片宽 - 左右边距(12+12) - 边框(1+1) - 缩进 26 - 标签/词条宽 - 间距(8*2)
    const int avail = qMax(40, width() - 12 - 12 - 2 - 26
                                  - m_tagLabel->sizeHint().width()
                                  - m_verbLabel->sizeHint().width() - 8 * 2);
    QFontMetrics fm(m_summaryLabel->font());
    m_summaryLabel->setText(fm.elidedText(text, Qt::ElideMiddle, avail));
    m_summaryLabel->setToolTip(text);

    // 留痕行同样按宽度省略
    QFontMetrics tfm(m_traceLabel->font());
    const int traceAvail = qMax(60, width() - 4 - 4 - 16 - 6 - 2);
    m_traceLabel->setText(tfm.elidedText(m_traceLabel->toolTip(), Qt::ElideMiddle, traceAvail));
}

void PermissionCard::resizeEvent(QResizeEvent *event)
{
    FluWidget::resizeEvent(event);
    refreshTexts();
}
