// tst_replaychunk.cpp —— 长会话分帧回放纪律（读 src/ChatSessionPage.cpp 剥注释后断言，
// 同 tst_bubbleledger / tst_agentsize 先例：ChatSessionPage 链 Qt6::Widgets + moc 进不了测试目标）
// 被测：两档阈值常量 / 分帧让出走 singleShot(0) 且 context=this / m_replaying 只在末帧与中止
//       两处落地 / 贴底单次结算只在末帧 / 输入守卫成对（分帧启动禁、末帧恢复）/ 中止守卫
//       真正生效（成员与入参不等即早退）/ 模型·侧栏·上下文三步自 restoreFromDisk 挪入末帧。
//
// 为什么必须测：改造前 530 条同步回放 = 1.6s UI 冻结（台账 12-15 实测 ~3ms/条）；分帧后
// 买的是「事件循环不被独占」。但时间切片引入的面恰恰是读源码才能钉死的跨函数纪律——
// 末帧之外任何地方落 m_replaying=false 都会让贴底抑制提前失效（评审 C1 的 O(n²) 回归）、
// 续帧函数里多一次 scrollToBottom 同样、中止守卫缺位则 /clear 类未来路径会把回放链
// 续进已清空的流。这些都不是纯函数能表达的，只能钉源码形态。
// 零夹具恒跑（LITE_REPO_ROOT 编译期注入）。

#include "TestHarness.h"

#include <QByteArray>
#include <QChar>
#include <QFile>
#include <QString>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

// 剥注释（逐字复刻 tst_bubbleledger）：断言只看代码，注释里复述的被禁字面串不自证失败。
// 字符串/字符字面量里的 // 与 /* 不当注释；换行保留。
QString stripComments(const QString &src)
{
    QString out;
    out.reserve(src.size());
    bool inLine = false;
    bool inBlock = false;
    bool inStr = false;
    bool inChr = false;
    for (qsizetype i = 0; i < src.size(); ++i)
    {
        const QChar c = src.at(i);
        const QChar n = (i + 1 < src.size()) ? src.at(i + 1) : QChar();
        if (inLine)
        {
            if (c == QLatin1Char('\n')) { inLine = false; out += c; }
            continue;
        }
        if (inBlock)
        {
            if (c == QLatin1Char('*') && n == QLatin1Char('/')) { inBlock = false; ++i; }
            else if (c == QLatin1Char('\n')) { out += c; }
            continue;
        }
        if (inStr || inChr)
        {
            const QChar quote = inStr ? QLatin1Char('"') : QLatin1Char('\'');
            out += c;
            if (c == QLatin1Char('\\'))
            {
                if (i + 1 < src.size()) { out += n; ++i; }
            }
            else if (c == quote)
            {
                inStr = false;
                inChr = false;
            }
            continue;
        }
        if (c == QLatin1Char('/') && n == QLatin1Char('/')) { inLine = true; ++i; continue; }
        if (c == QLatin1Char('/') && n == QLatin1Char('*')) { inBlock = true; ++i; continue; }
        if (c == QLatin1Char('"')) { inStr = true; out += c; continue; }
        if (c == QLatin1Char('\'')) { inChr = true; out += c; continue; }
        out += c;
    }
    return out;
}

// 取函数体（含首尾花括号）。签名必须唯一命中，否则「体内有没有某行」会挂在不确定的那份上。
bool funcBody(const QString &code, const QString &signature, QString *body)
{
    const qsizetype at = code.indexOf(signature);
    if (at < 0)
        return false;
    if (code.indexOf(signature, at + 1) >= 0)
        return false;
    const qsizetype open = code.indexOf(QLatin1Char('{'), at);
    if (open < 0)
        return false;
    int depth = 0;
    for (qsizetype i = open; i < code.size(); ++i)
    {
        if (code.at(i) == QLatin1Char('{'))
            ++depth;
        else if (code.at(i) == QLatin1Char('}'))
        {
            --depth;
            if (depth == 0)
            {
                *body = code.mid(open, i - open + 1);
                return true;
            }
        }
    }
    return false;
}

int countOf(const QString &hay, const QString &needle)
{
    int n = 0;
    qsizetype at = hay.indexOf(needle);
    while (at >= 0)
    {
        ++n;
        at = hay.indexOf(needle, at + needle.size());
    }
    return n;
}

} // namespace

int tst_replaychunk()
{
    const int before = TestHarness::failCount();

    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty())
    {
        TestHarness::skip("replaychunk: SKIP (LITE_REPO_ROOT not injected at configure time)\n");
        return TestHarness::failCount() - before;
    }
    QFile f(root + QLatin1Char('/') + QStringLiteral("src/ChatSessionPage.cpp"));
    if (!f.open(QIODevice::ReadOnly))
    {
        TestHarness::skip("replaychunk: SKIP (src/ChatSessionPage.cpp unreadable)\n");
        return TestHarness::failCount() - before;
    }
    const QByteArray bytes = f.readAll();
    f.close();
    const QString code = stripComments(QString::fromUtf8(bytes));
    check(!code.isEmpty(), "replaychunk: ChatSessionPage source is non-empty");

    QString replay, one, next, finish, restore, clear;
    const bool located = funcBody(code, QStringLiteral("void ChatSessionPage::replayHistory("), &replay)
        && funcBody(code, QStringLiteral("void ChatSessionPage::replayOneMessage("), &one)
        && funcBody(code, QStringLiteral("void ChatSessionPage::replayNextChunk("), &next)
        && funcBody(code, QStringLiteral("void ChatSessionPage::finishReplay("), &finish)
        && funcBody(code, QStringLiteral("void ChatSessionPage::restoreFromDisk("), &restore)
        && funcBody(code, QStringLiteral("void ChatSessionPage::clearMessageStream("), &clear);
    check(located, "replaychunk: all six replay-related function bodies are uniquely locatable");

    // ---- ① 两档阈值（改值须复核首帧可见与总时长）----
    check(code.contains(QStringLiteral("kReplaySyncMax = 40")),
          "replaychunk: sync threshold pinned at 40 messages (short sessions stay byte-equivalent)");
    check(code.contains(QStringLiteral("kReplayChunkSize = 5")),
          "replaychunk: chunk size pinned at 5 (~15ms/frame at the measured ~3ms per bubble)");

    // ---- ② 入口分档：同步路径直接末帧；分帧路径登记游标 + 禁输入 + 开首帧 ----
    check(replay.contains(QStringLiteral("messages.size() <= kReplaySyncMax")),
          "replaychunk: replayHistory branches on the sync threshold");
    check(replay.contains(QStringLiteral("m_replayCursor = cursor")),
          "replaychunk: the chunked path registers the cursor (in-progress marker for abort)");
    check(replay.contains(QStringLiteral("m_inputEdit->setEnabled(false)")),
          "replaychunk: the chunked path disables the input (the audit's named race surface)");
    check(replay.contains(QStringLiteral("replayNextChunk(cursor)")),
          "replaychunk: the chunked path hands control to the frame driver");

    // ---- ③ 续帧：让出走 singleShot(0) 且 context=this；不碰贴底抑制、不贴底；中止守卫 ----
    check(next.contains(QStringLiteral("QTimer::singleShot(0, this")),
          "replaychunk: frames yield via singleShot(0) bound to this (destroyed page breaks the chain)");
    check(next.contains(QStringLiteral("kReplayChunkSize")),
          "replaychunk: each frame is bounded by the chunk size");
    check(next.contains(QStringLiteral("m_replayCursor != cursor")),
          "replaychunk: a frame whose cursor is no longer the member returns early (abort really lands)");
    check(!next.contains(QStringLiteral("m_replaying = false")),
          "replaychunk: the frame driver never clears the replay flag (only finishReplay may)");
    check(!next.contains(QStringLiteral("scrollToBottom")),
          "replaychunk: the frame driver never scrolls (single settle in finishReplay, review C1)");

    // ---- ④ 末帧结算：收束 → 清游标 → 落抑制 → 恢复重绘 → 唯一贴底 → 恢复输入 → 三步同步 ----
    check(finish.contains(QStringLiteral("m_replayCursor.reset()")),
          "replaychunk: finishReplay clears the cursor");
    check(finish.contains(QStringLiteral("m_replaying = false")),
          "replaychunk: finishReplay clears the replay flag");
    check(finish.indexOf(QStringLiteral("m_replayCursor.reset()"))
              < finish.indexOf(QStringLiteral("m_replaying = false")),
          "replaychunk: cursor cleared before the replay flag drops");
    check(finish.contains(QStringLiteral("setUpdatesEnabled(true)")),
          "replaychunk: finishReplay re-enables painting");
    check(countOf(finish, QStringLiteral("scrollToBottom()")) == 1,
          "replaychunk: finishReplay scrolls to bottom exactly once (the single settle)");
    check(finish.contains(QStringLiteral("m_inputEdit->setEnabled(true)")),
          "replaychunk: finishReplay re-enables the input");
    check(finish.contains(QStringLiteral("setCurrentModel"))
              && finish.contains(QStringLiteral("syncSidebarModel()"))
              && finish.contains(QStringLiteral("refreshContextUsage()")),
          "replaychunk: model/sidebar/context sync lives in finishReplay");
    check(!restore.contains(QStringLiteral("setCurrentModel"))
              && !restore.contains(QStringLiteral("syncSidebarModel()"))
              && !restore.contains(QStringLiteral("refreshContextUsage()")),
          "replaychunk: restoreFromDisk no longer carries the three sync steps (moved to the last frame)");

    // ---- ⑤ 单条处理：配对表挂在游标上、不声明局部副本；不碰回放旗 ----
    check(one.contains(QStringLiteral("cursor->pendingToolCalls")),
          "replaychunk: per-message processing uses the cursor's tool_call pairing table");
    check(!one.contains(QStringLiteral("QHash<QString, QPair")),
          "replaychunk: no local pairing table survives (it must persist across frames)");
    check(!one.contains(QStringLiteral("m_replaying")),
          "replaychunk: per-message processing never touches the replay flag");

    // ---- ⑥ 中止防御 + 全文件旗标落地点恰两处 ----
    check(clear.contains(QStringLiteral("m_replayCursor.reset()"))
              && clear.contains(QStringLiteral("m_replaying = false"))
              && clear.contains(QStringLiteral("setEnabled(true)")),
          "replaychunk: clearMessageStream aborts an in-flight replay and restores input/painting");
    check(countOf(code, QStringLiteral("m_replaying = false")) == 2,
          "replaychunk: the replay flag is cleared in exactly two places (last frame + abort)");

    return TestHarness::failCount() - before;
}
