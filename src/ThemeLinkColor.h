#pragma once

#include <QString>

// ============================================================================
// 主题链接色单源（三主题各一档）
//
// 【为什么在代码不在 QSS】气泡里的链接是 setMarkdown 生成的文档内字符格式，
// Qt 样式表只匹配 QWidget、不匹配文档内富文本（三主题 ChatSessionPage.qss 的
// msgBrowser 段同款注释）；setDefaultStyleSheet 对 setMarkdown 也无效
// （QTextMarkdownImporter 不读它，见 MessageBubbleWidget::makeTextView）。
// 故链接前景色只能代码侧后处理：消费点 MessageBubbleWidget 在每次 markdown
// 写入后遍历文档，给 anchor 字符格式显式 setForeground（显式色恒赢调色板）。
// 色值只能像 ContributionHeatmap 色板一样硬编码在本头——本仓 FluentUI fork
// 无取色 API（全库 grep 零命中）。
//
// 【纪律】改色必须三主题同批（agents-qss 语义色纪律）；三档均按所在主题底色
// 保证可读。theme 取值 = FluTheme 枚举值（见 3rdparty/FluentUI/utils/
// FluThemeUtils.h：Light / Dark / AtomOneDark / _END），未知值回落 dark 档
// ——深色链接色落浅底仍可读，浅色值落深底才不可救，故兜底取深不取浅。
// ============================================================================
namespace ThemeLinkColor {

// 与 enum class FluTheme 逐位对齐；消费点 static_cast<int> 传入。
constexpr int kLight = 0;
constexpr int kDark = 1;
constexpr int kAtomOneDark = 2;

inline QString hexFor(int theme)
{
    switch (theme)
    {
    case kLight:
        return QStringLiteral("#0066CC"); // light：白底标准链接蓝
    case kAtomOneDark:
        return QStringLiteral("#61AFEF"); // atomOneDark：主题自带的 one blue
    case kDark:
    default:
        return QStringLiteral("#4CA3FF"); // dark：深底亮蓝（未知主题同档兜底）
    }
}

} // namespace ThemeLinkColor
