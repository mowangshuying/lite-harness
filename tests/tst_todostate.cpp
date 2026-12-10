// tst_todostate.cpp —— todo 三态归一判据（TodoState.h 渲染收口批）。
// SessionSidebar::setTodos 与 TodoCard::rebuildRows 两处逐字一致的三态映射抽头：
// in_progress→active（●）/ completed→done（✓）/ 其余→pending（○，前向兼容）。
// 记号字形码点与行状态字符串逐字钉死——QSS 行状态选择器与 makeRow 的承重词表。
#include "TodoState.h"
#include "TestHarness.h"

int tst_todostate()
{
    const int before = TestHarness::failCount();

    const TodoState::Normalized active = TodoState::normalize(QStringLiteral("in_progress"));
    TestHarness::check(active.state == QStringLiteral("active"),
                       "todo: in_progress -> active");
    TestHarness::check(active.mark == QStringLiteral("\u25CF"),
                       "todo: active mark is U+25CF");
    TestHarness::check(active.active && !active.done,
                       "todo: in_progress tallies active only");

    const TodoState::Normalized done = TodoState::normalize(QStringLiteral("completed"));
    TestHarness::check(done.state == QStringLiteral("done"),
                       "todo: completed -> done");
    TestHarness::check(done.mark == QStringLiteral("\u2713"),
                       "todo: done mark is U+2713");
    TestHarness::check(done.done && !done.active,
                       "todo: completed tallies done only");

    // 其余/未知一律 pending（对后端扩展状态前向兼容）：未知串与空串同形
    const TodoState::Normalized pending = TodoState::normalize(QStringLiteral("cancelled"));
    const TodoState::Normalized empty = TodoState::normalize(QString());
    TestHarness::check(pending.state == QStringLiteral("pending")
                           && empty.state == QStringLiteral("pending")
                           && pending.mark == QStringLiteral("\u25CB")
                           && empty.mark == QStringLiteral("\u25CB")
                           && !pending.done && !pending.active
                           && !empty.done && !empty.active,
                       "todo: unknown/empty status normalizes to pending (forward compat)");

    return TestHarness::failCount() - before;
}
