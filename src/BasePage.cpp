#include "BasePage.h"
#include "ThemeColors.h"
#include <FluUtils.h>
#include <FluThemeUtils.h>
#include <QPainter>
#include <QPainterPath>

BasePage::BasePage(QWidget *parent) : FluWidget(parent)
{
    // 构造期不调 onThemeChanged()：基类构造期虚派发只到本类 vtable（时序债，勿在基类
    // 构造期调虚函数）。首刷：页面自绘由本类 paintEvent 首帧承担；派生页构造尾的
    // ThemeAware::followTheme 承担其自件配色首刷。后续主题切换由 FluWidget 基类
    // 自动联动虚派发兜底（契约见头文件）
}

BasePage::~BasePage()
{
}

void BasePage::onThemeChanged()
{
    // noqss 对齐批：原 setQssByFileName("BasePage.qss") 退役——底色/1px 边框/左上圆角 8
    // 由 paintEvent 按主题现取（色值单源 ThemeColors::pageBg/pageBorder）
    update();
}

// 原 BasePage.qss（1:1 翻译）：底色（light 249 / dark 40 / aod 40,44,52）+ 全边框 1px
//（229 / 69 / 71,74,79）+ 左上圆角 8。页面底 = 内容页基准，多组件观感推导同源。
void BasePage::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ThemeColors::pageBorder(theme), 1));
    p.setBrush(ThemeColors::pageBg(theme));
    QPainterPath path;
    const qreal r = 8;
    path.moveTo(0, height());
    path.lineTo(0, r);
    path.quadTo(0, 0, r, 0);
    path.lineTo(width(), 0);
    path.lineTo(width(), height());
    path.closeSubpath();
    p.drawPath(path);
}
