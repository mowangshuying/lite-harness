#include "SendMsgButton.h"
#include "LayoutConstants.h"
#include "ThemeAware.h"
#include "ThemeColors.h"
#include <FluUtils.h>
#include <FluThemeUtils.h>
#include <QSvgRenderer>
#include <QPainter>
#include <QPixmap>

SendMsgButton::SendMsgButton(QWidget *parent) : QPushButton(parent)
{
    setFixedSize(LayoutConst::kSendBtnSize, LayoutConst::kSendBtnSize);
    setIconSize(QSize(24, 24));
    // 无障碍与可发现性（P1-B）：本钮是纯图标件（字形随 setStopMode 变），读屏器此前
    // 拿不到任何名称；tooltip 原先只在 ChatMsgEdit::applyBusyState 里设，而首次
    // setTurnBusy(false) 因「同值早退」不会走到那里 —— 回合开始前那段最需要发现入口
    // 的时间里，钮上连 tooltip 都没有。名称与提示从此由本类按形态单源维护。
    setToolTip(tr("发送"));
    setAccessibleName(tr("发送"));
    // noqss 对齐批：QSS 链退役，三态色板迁 ThemeColors::sendButtonLook，
    // paintEvent 自绘；主题切换只需重绘（图标恒白不随主题，updateIcon 保留供无障碍）
    ThemeAware::followTheme(this, [this] { update(); });
    // 图标首刷：setIcon 的唯一入口是 updateIcon，而它此前仅 setStopMode 形态变化才跑——
    // 初始 m_stopMode=false 下，唯一调用口 ChatMsgEdit::applyBusyState 的首次
    // setStopMode(false) 同值早退，图标自始至终不存在，钮上只剩一块纯色圆底（QSS 时代
    // 同样如此：旧 SendMsgButton.qss 仅底/边框/圆角，无 qproperty-icon，非 noqss 回归，
    // 是首刷缺失的长期缺陷，直到跑完第一回合形态往返才补上字形）。构造期按当前形态
    // 补一次首刷；updateIcon 非虚函数，无 BasePage 构造期虚调用陷阱。
    updateIcon();
}

SendMsgButton::~SendMsgButton()
{
}

void SendMsgButton::setStopMode(bool stop)
{
    if (m_stopMode == stop)
        return;
    m_stopMode = stop;
    // 形态名与提示随形态更新：无障碍名称与 tooltip 同一处维护，避免两处各改一半
    // （ChatMsgEdit::applyBusyState 曾单独设 tooltip，首次同值早退时漏设）
    setToolTip(stop ? tr("停止") : tr("发送"));
    setAccessibleName(stop ? tr("停止") : tr("发送"));
    // noqss 对齐批：形态直取色板分支（原动态属性 stopMode + unpolish/polish
    // 喂 QSS 属性选择器的链路随 QSS 退役删除）；停止态实心红底传达「可中止运行中回合」
    updateIcon();
    update();
}

void SendMsgButton::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto look = ThemeColors::sendButtonLook(FluThemeUtils::getUtils()->getTheme(), m_stopMode);
    // 三态判定：原 QSS 的 :hover/:pressed 由选择器承担，自绘后按鼠标/按下状态手动判
    const bool pressed = isDown();
    const bool hovered = underMouse();
    const QColor bg = pressed ? look.pressedBg : hovered ? look.hoverBg : look.bg;
    const QColor border = pressed ? look.pressedBorder : hovered ? look.hoverBorder : look.border;
    painter.setPen(QPen(border, 1));
    painter.setBrush(bg);
    painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), ThemeColors::sendButtonRadius(),
                            ThemeColors::sendButtonRadius());
    const QPixmap pm = icon().pixmap(iconSize());
    if (!pm.isNull())
        painter.drawPixmap(QRect((width() - pm.width()) / 2, (height() - pm.height()) / 2,
                                 pm.width(), pm.height()),
                           pm);
}

void SendMsgButton::updateIcon()
{
    // 两形态字形由 m_stopMode 单源切换；画笔恒白，不随主题前景色走——
    // FluTheme 重载在 light 下给 QColor(8,8,8) 深字，压停止态实心深红底 CR 仅 3.56（白字 5.63）
    setIcon(FluIconUtils::getFluentIcon(m_stopMode ? FluAwesomeType::Stop : FluAwesomeType::Send, Qt::white));
}
