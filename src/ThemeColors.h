#pragma once

// 三主题色板单源（noqss 对齐批新增）：**1:1 翻译 stylesheet/<theme>/*.qss 现值**——
// 方法论与 fork FluStylePainter 一致（其 FluControlColors 注释自述 "translated 1:1
// from stylesheet/{theme}/*.qss"），但翻译对象是本仓 QSS 而非 fork gallery 的，
// 观感与去 QSS 前同源。批 2/3 组件迁移按需在此追加色组；每处色值注释注明出处
// 文件，防 stylesheet 删除后来源失考。
//
// 取用纪律：组件在 ThemeAware::followTheme 的 refresh 回调里现取（形参或
// FluThemeUtils::getUtils()->getTheme()），色板函数零状态、零 IO。

#include <QColor>

#include "FluThemeUtils.h" // FluTheme 枚举

namespace ThemeColors {

// ---- SendMsgButton：send/stop 两形态 × base/hover/pressed，描边跟随填充。
// 色值出处 stylesheet/<theme>/SendMsgButton.qss；stop 态三档是本主题失败红的
// 合成阶梯（light 用失败红本值 rgb(196,43,44)，dark/aod 为失败红压暗 0.70/0.72，
// 推导理由见原 QSS 注释——字形恒白故取变暗方向保对比度）。
struct SendButtonLook
{
    QColor bg, border;
    QColor hoverBg, hoverBorder;
    QColor pressedBg, pressedBorder;
};

inline SendButtonLook sendButtonLook(FluTheme theme, bool stopMode)
{
    SendButtonLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.bg = QColor(118, 185, 237);        l.border = QColor(138, 198, 245);
        l.hoverBg = QColor(109, 169, 216);   l.hoverBorder = QColor(120, 176, 219);
        l.pressedBg = QColor(100, 154, 195); l.pressedBorder = QColor(100, 154, 195);
        if (stopMode)
        {
            l.bg = QColor(179, 82, 82);          l.border = l.bg;
            l.hoverBg = QColor(164, 67, 67);     l.hoverBorder = l.hoverBg;
            l.pressedBg = QColor(154, 57, 57);   l.pressedBorder = l.pressedBg;
        }
        break;
    case FluTheme::AtomOneDark:
        l.bg = QColor(82, 139, 255);         l.border = l.bg;
        l.hoverBg = QColor(78, 106, 189);    l.hoverBorder = l.hoverBg;
        l.pressedBg = QColor(90, 116, 194);  l.pressedBorder = l.pressedBg;
        if (stopMode)
        {
            l.bg = QColor(174, 84, 91);          l.border = l.bg;
            l.hoverBg = QColor(159, 69, 76);     l.hoverBorder = l.hoverBg;
            l.pressedBg = QColor(149, 59, 66);   l.pressedBorder = l.pressedBg;
        }
        break;
    case FluTheme::Light:
    default:
        l.bg = QColor(0, 90, 158);           l.border = QColor(20, 103, 166);
        l.hoverBg = QColor(25, 106, 167);    l.hoverBorder = QColor(20, 103, 166);
        l.pressedBg = QColor(49, 121, 175);  l.pressedBorder = l.pressedBg;
        if (stopMode)
        {
            l.bg = QColor(196, 43, 44);          l.border = l.bg;
            l.hoverBg = QColor(183, 30, 31);     l.hoverBorder = l.hoverBg;
            l.pressedBg = QColor(170, 17, 18);   l.pressedBorder = l.pressedBg;
        }
        break;
    }
    return l;
}

// 原 QSS border-radius: 15px（SendMsgButton.qss）
inline int sendButtonRadius() { return 15; }

// ---- ChatStatusStrip 计量文字（三段同层级同色阶；出处
// stylesheet/<theme>/ChatStatusStrip.qss 的 #ctxTurnStep/#ctxConsumption/#ctxRate color）----
inline QColor statusStripText(FluTheme theme)
{
    switch (theme)
    {
    case FluTheme::Dark:        return QColor(157, 157, 157);
    case FluTheme::AtomOneDark: return QColor(147, 157, 167);
    case FluTheme::Light:
    default:                    return QColor(98, 98, 98);
    }
}

// ---- 内容页基准底/描边（出处 stylesheet/<theme>/BasePage.qss；多组件注释引用的
// 「页底 249 / 40 / 33,37,43」与描边基准 229/69/71,74,79 均为此处同源 token）----
inline QColor pageBg(FluTheme theme)
{
    switch (theme)
    {
    case FluTheme::Dark:        return QColor(40, 40, 40);
    case FluTheme::AtomOneDark: return QColor(40, 44, 52);
    case FluTheme::Light:
    default:                    return QColor(249, 249, 249);
    }
}

inline QColor pageBorder(FluTheme theme)
{
    switch (theme)
    {
    case FluTheme::Dark:        return QColor(69, 69, 69);
    case FluTheme::AtomOneDark: return QColor(71, 74, 79);
    case FluTheme::Light:
    default:                    return QColor(229, 229, 229);
    }
}

// ---- 主题强调色（语义色单源：SendMsgButton.qss 的 base 底与 ChatSessionPage.qss
// 的 #msgBrowser[role="User"] 底为同值档——light rgb(0,90,158) / dark rgb(118,185,237) /
// aod rgb(82,139,255)。sendButtonLook().bg 与气泡 User 底、后续消费点均取此处同源，
// 注释互指防手抄漂移）----
inline QColor accent(FluTheme theme)
{
    switch (theme)
    {
    case FluTheme::Dark:        return QColor(118, 185, 237);
    case FluTheme::AtomOneDark: return QColor(82, 139, 255);
    case FluTheme::Light:
    default:                    return QColor(0, 90, 158);
    }
}

} // namespace ThemeColors
