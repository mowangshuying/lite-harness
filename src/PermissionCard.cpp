#include "PermissionCard.h"

#include "UiScale.h" // P0 字号缩放：徽章位/按钮高/最小宽按启动倍率放大
#include "ThemeAware.h"
#include "ToolTagKind.h"
#include <QFontMetrics>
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
    m_body = new QWidget(this);
    m_body->setObjectName(QStringLiteral("pcBody"));
    auto bodyLayout = new QVBoxLayout(m_body);
    bodyLayout->setContentsMargins(12, 10, 12, 10);
    bodyLayout->setSpacing(6);

    // 行 1：警示徽章 + 标题
    auto row1 = new QHBoxLayout();
    row1->setContentsMargins(0, 0, 0, 0);
    row1->setSpacing(8);
    m_badgeLabel = new QLabel(QStringLiteral("!"), m_body);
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
    m_tagLabel = new QLabel(m_body);
    m_tagLabel->setObjectName(QStringLiteral("pcTag"));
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
    m_denyButton = new QPushButton(tr("拒绝"), m_body);
    m_denyButton->setObjectName(QStringLiteral("pcDenyButton"));
    m_allowButton = new QPushButton(tr("允许"), m_body);
    m_allowButton->setObjectName(QStringLiteral("pcAllowButton"));
    // 「本会话允许」= 允许本次 + 把 (toolName, reason) 记入会话级放行表（AgentLoop::resolvePermission(true, true)）。
    // 刻意不挂快捷键：Y 只放行本次；盲按成整会话放行是比多点一次贵得多的错误。
    m_rememberButton = new QPushButton(tr("本会话允许"), m_body);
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

    // QSS 主题加载与联动（与 ToolBlock / ThinkingBlock 同一套约定）：收敛到 ThemeAware::bind
    ThemeAware::bind("PermissionCard.qss", this);
}

void PermissionCard::setPermissionRequest(const QString &toolName, const QString &summary,
                                          const QString &reason)
{
    m_toolName = toolName;
    m_summary = summary;

    m_tagLabel->setText(toolName);
    // 工具名标签与 ToolBlock 共用同一套语义类别着色，保持两处视图的视觉语言一致。
    ToolTagKind::applyTo(m_tagLabel, toolName);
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
    m_traceIcon->style()->unpolish(m_traceIcon);
    m_traceIcon->style()->polish(m_traceIcon);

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
