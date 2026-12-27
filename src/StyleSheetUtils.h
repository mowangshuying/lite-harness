#pragma once

// 三主题 QSS 加载工具（header-only 内联）。
//
// 来历：本仓旧依赖 fork 的 FluStyleSheetUtils（getStyleSheetDir/getQssByFileName/
// doForQrcQssText/scheduleBatchUpdate/setQssByFileName），FluentUI noqss 迁移
//（58902dd1→e8dfbdd0）将其随 gallery stylesheet 目录一并删除，本头为这 5 个
// 函数的语义等价内联复刻，供 ThemeAware/BasePage/LiteHarness(NavAlign) 消费。
//
// 与旧版的差异（登记）：
// ① 构造期自推导 dir 改为显式 styleSheetDir()，#ifdef USE_QRC 分支逐字保留
//   （主仓 CMakeLists 全局 add_definitions(-DUSE_QRC)，QSS 经 qt_add_resources
//   打进 :/stylesheet/，调试不定义时回退 ../stylesheet/）；
// ② scheduleBatchUpdate 退化为直接 widget->setStyleSheet——旧版批处理依赖
//   FluThemeUtils::setTheme 里的 setBatching(true)→emit→applyBatchedUpdates()
//   钩子，新版 setTheme 已整段移除（无「开批」时序来源），批处理语义随之消亡；
//   themeChanged 直连每组件一次 setStyleSheet，相同串被 Qt 短路，代价可忽略。

#include "LiteLog.h"

#include "FluThemeUtils.h"

#include <QFile>
#include <QString>
#include <QWidget>

namespace StyleSheetUtils {

// 构造期自推导（旧版 FluStyleSheetUtils 构造逐字语义）：USE_QRC → qrc，否则调试期磁盘回退
inline QString styleSheetDir()
{
#ifdef USE_QRC
    return QStringLiteral(":/stylesheet/");
#else
    return QStringLiteral("../stylesheet/");
#endif
}

inline QString getStyleSheetDir()
{
    return styleSheetDir();
}

inline QString getQssByFileName(const QString &fileName)
{
    QFile file(fileName);
    if (file.open(QIODevice::ReadOnly))
    {
        const QString qssStr = QString::fromUtf8(file.readAll());
        file.close();
        return qssStr;
    }
    LOG_ERR << "open qss file failed: " << fileName;
    return QString();
}

inline void doForQrcQssText(QString &data)
{
    data.replace(QStringLiteral("../res/"), QStringLiteral(":/res/"));
}

inline void scheduleBatchUpdate(QWidget *widget, const QString &qss)
{
    if (widget)
        widget->setStyleSheet(qss);
}

// 旧版三参 theme 重载（BasePage 消费）：dir + 主题名 + 文件名 → 读 → qrc 改写 → 应用。
// theme 形参沿旧版语义：实际取名走 getThemeName()（当前主题），形参仅保留签名兼容。
inline void setQssByFileName(const QString &fileName, QWidget *widget, FluTheme theme)
{
    Q_UNUSED(theme);
    QString qss = getQssByFileName(styleSheetDir() + FluThemeUtils::getThemeName()
                                   + QLatin1Char('/') + fileName);
    doForQrcQssText(qss);
    scheduleBatchUpdate(widget, qss);
}

} // namespace StyleSheetUtils
