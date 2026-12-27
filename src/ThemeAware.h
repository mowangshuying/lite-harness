#pragma once

#include <QString>

#include <functional>

#include <FluIconUtils.h> // FluAwesomeType/FluTheme 枚举与位图工厂（dprIcon 转发调用）

class QWidget;
class QIcon;
class QPixmap;

/// 全仓「主题联动」样板的收口点。
///
/// noqss 对齐批：原 bind()（首载 QSS + themeChanged 重载 + polish）随全仓 QSS 链退役
/// 删除——组件改走 followTheme，在 refresh 里自刷色板成员/palette + update()，色值
/// 单源 ThemeColors.h（1:1 翻译自原 stylesheet/<theme> 现值）。
class ThemeAware
{
public:
    ThemeAware() = delete;

    /// 主题联动最小样板：首刷 refresh + themeChanged 重放 refresh（widget 为 context，
    /// 销毁即自动断开，闭包不悬挂）。须在 widget 构造尾部调用——此时派生成员已全部
    /// 就绪，refresh 里的虚派发/成员访问安全（规避基类构造期调虚函数的时序债）。
    static void followTheme(QWidget *widget, const std::function<void()> &refresh);
};
