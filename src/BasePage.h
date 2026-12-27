#pragma once

#include <FluWidget.h>

class QPaintEvent;

/// 所有导航页基类。
/// 主题契约：构造期不做首刷——基类构造期调虚函数只会停在基类 vtable（时序债，勿复犯）。
/// noqss 对齐批：页面底/1px 边框/左上圆角 8 由本类 paintEvent 按 ThemeColors::pageBg/
/// pageBorder 自绘（首帧即正确）；派生页自件配色在其构造尾 ThemeAware::followTheme
/// 完成首刷与 themeChanged 联动；本类 onThemeChanged 由 FluWidget 基类自动联动虚派发
/// 兜底触发 update()。
class BasePage : public FluWidget
{
    Q_OBJECT
public:
    BasePage(QWidget* parent = nullptr);

    virtual ~BasePage();

    void onThemeChanged() override;

protected:
    /// noqss 对齐批：页面底/1px 边框/左上圆角 8（原 BasePage.qss 退役，色单源 ThemeColors）
    void paintEvent(QPaintEvent* event) override;
};
