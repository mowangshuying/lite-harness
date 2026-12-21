// tst_themelink.cpp —— 主题链接色单源纯头判据（ThemeLinkColor.h，链接颜色与主题对齐批）。
// 气泡 markdown 链接的前景色只能代码侧后处理（QSS 与 setDefaultStyleSheet 都够不着
// 文档内字符格式，成因见 ThemeLinkColor.h 头注释），三主题色值因此成为纯数据判据：
// 逐字钉死三档 + 未知主题回落 + #RRGGBB 字面格式。零夹具恒跑。
#include "ThemeLinkColor.h"
#include "TestHarness.h"

int tst_themelink()
{
    const int before = TestHarness::failCount();

    TestHarness::check(ThemeLinkColor::hexFor(ThemeLinkColor::kLight)
                           == QStringLiteral("#0066CC"),
                       "themelink: light theme link color is #0066CC");
    TestHarness::check(ThemeLinkColor::hexFor(ThemeLinkColor::kDark)
                           == QStringLiteral("#4CA3FF"),
                       "themelink: dark theme link color is #4CA3FF");
    TestHarness::check(ThemeLinkColor::hexFor(ThemeLinkColor::kAtomOneDark)
                           == QStringLiteral("#61AFEF"),
                       "themelink: atomOneDark theme link color is #61AFEF");
    TestHarness::check(ThemeLinkColor::hexFor(99) == ThemeLinkColor::hexFor(ThemeLinkColor::kDark)
                           && ThemeLinkColor::hexFor(-1)
                                  == ThemeLinkColor::hexFor(ThemeLinkColor::kDark),
                       "themelink: unknown theme values fall back to the dark entry");
    const QString hex = ThemeLinkColor::hexFor(ThemeLinkColor::kAtomOneDark);
    TestHarness::check(hex.size() == 7 && hex.startsWith(QLatin1Char('#')),
                       "themelink: entries are #RRGGBB literals");

    return TestHarness::failCount() - before;
}
