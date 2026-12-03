// tst_layoutconst.cpp —— 布局常量自洽（src/LayoutConstants.h，纯 QtCore）
// 被测：窗口最小宽与列宽关系、消息列宽比例。
//
// 为什么必须测：布局常量改错没有编译错误，只在特定窗口尺寸下露馅（窄窗白屏、
// 三列叠加把消息列钳到 0、按钮被截字）。而这些常量分散在十余处被引用，改错一个
// 不会立刻崩，只会「看起来有点怪」—— 冒烟运行最容易漏掉的正是这类。
//
// 零夹具依赖，任何环境全量执行。

#include "TestHarness.h"

#include "LayoutConstants.h"

namespace {

using TestHarness::check;

} // namespace

int tst_layoutconst()
{
    const int before = TestHarness::failCount();



    // ---- ③ 窗口最小宽必须容得下「导航 + 侧栏 + 隙 + 两倍边距」----
    // 否则三列固定宽叠加会把消息列钳到 0（窄窗白屏）
    check(LayoutConst::kWindowMinWidth > LayoutConst::kNavWidth + LayoutConst::kSidebarWidth,
          "layout: min window width > nav + sidebar");
    check(LayoutConst::kWindowMinWidth > 2 * LayoutConst::kSideMargin,
          "layout: min window width > 2 * side margin");

    // ---- ④ 消息列宽必须大于左右留白（否则列宽为负）----
    check(LayoutConst::kColumnMaxWidth > 2 * LayoutConst::kSideMargin,
          "layout: column max width > 2 * side margin");

    // ---- ⑤ 列宽比例在 (0, 1] 内（>1 会让消息列溢出容器）----
    check(LayoutConst::kMsgColWidthFactor > 0.0 && LayoutConst::kMsgColWidthFactor <= 1.0,
          "layout: msg column width factor in (0, 1]");

    return TestHarness::failCount() - before;
}
