#include "ThemeAware.h"

#include <FluThemeUtils.h>

#include <QWidget>

void ThemeAware::followTheme(QWidget *widget, const std::function<void()> &refresh)
{
    if (!widget)
        return;
    auto apply = [widget, refresh](FluTheme) {
        if (refresh)
            refresh();
    };
    apply(FluThemeUtils::getUtils()->getTheme());
    QObject::connect(FluThemeUtils::getUtils(), &FluThemeUtils::themeChanged, widget, apply);
}
