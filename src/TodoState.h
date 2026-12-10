#pragma once

// s18.9 渲染收口批：todo 三态归一单源。SessionSidebar::setTodos 与
// TodoCard::rebuildRows 两处的 status → state/mark 映射逐字一致
//（in_progress→active（●）、completed→done（✓）、其余→pending（○）——对后端扩展
// 状态前向兼容），抽头后两侧改调。状态记号字形（●✓○）与三态字符串（QSS 行状态
// 选择器 / makeRow state）单源于此。QtCore-only，tst_todostate 直测。

#include <QString>

namespace TodoState
{

struct Normalized
{
    QString state; // 行状态标识：SessionSidebar makeRow 的 state / TodoCard 的 QSS status 属性
    QString mark;  // 状态记号字形：● 进行中 / ✓ 完成 / ○ 待办
    bool done;
    bool active;
};

inline Normalized normalize(const QString &status)
{
    if (status == QLatin1String("in_progress"))
        return {QStringLiteral("active"), QStringLiteral("\u25CF"), false, true};
    if (status == QLatin1String("completed"))
        return {QStringLiteral("done"), QStringLiteral("\u2713"), true, false};
    // 其余/未知一律按 pending 渲染（对后端扩展状态前向兼容）
    return {QStringLiteral("pending"), QStringLiteral("\u25CB"), false, false};
}

} // namespace TodoState
