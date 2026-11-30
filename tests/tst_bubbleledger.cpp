// ============================================================================
// tst_bubbleledger —— 钉住 MessageBubbleWidget「流式段账本 m_liveText 与段视图
// 同步」这条纪律（s18.8 用户报「AI 回复开头被吞掉几个字」的回归守卫）。
//
// 为什么测源码文本而不是测行为：MessageBubbleWidget 继承 FluWidget、构造即建
// QTextBrowser，测试目标只链 Qt6::Core 且刻意不跑 moc（见 tests/TestHarness.h
// 顶部），气泡类根本进不了测试 TU。但这条判据恰好是**跨函数的书写顺序**——
// 「谁先谁后」正是 bug 本体，源码文本断言测的就是它，不是退而求其次。
// 先例：tst_agentsize 同样读仓库根文件做锚点断言，LITE_REPO_ROOT 编译期注入。
//
// 因果链（每条各有一组断言守）：
//   ① appendText 是「先 m_liveText += delta、后 ensureLiveView()」的顺序写的；
//   ② ensureLiveView 在「上一段已冻结」（m_liveView == nullptr）时会新建视图，
//      旧实现在那里顺手 m_liveText.clear() —— 段首那一帧刚进账本就被抹掉；
//   ③ 视图靠 insertText 仍显示着段首，所以流式期间看着是对的；
//   ④ 收流时 finalizeStreamedText 按账本 setMarkdown(m_liveText) 整段重刷，
//      段首那几个字就再也回不来了 —— 用户所见的「开头被吞」。
//   触发前提是「本段之前发生过冻结」，即带思考块/工具块/权限卡的回复，
//   真实 agent 回复几乎必有，故普遍；纯文本无工具的首段不受影响。
//
// 因此修复有两半，两半都得守住：ensureLiveView 不得写账本（②），
// 以及 appendText 取视图必须先于写账本（①③④ 的顺序前提）。
// 只改一半也能压住本轮症状，但另一半仍是埋着的雷——两组断言都必须是硬条件。
// ============================================================================

#include "TestHarness.h"

#include <QByteArray>
#include <QChar>
#include <QFile>
#include <QString>
#include <QStringList>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

// 剥注释：断言必须只看代码，否则「注释里复述了被禁的字面串」会自证失败——
// 而本批修复恰恰要在 ensureLiveView 里留一段长注释解释「为什么这里不能 clear」。
// 字符串/字符字面量里的 // 与 /* 不当注释（源码里有 URL 与 HTML 片段）。
// 换行保留：下面的成对纪律按行相邻判断，吃掉换行会把不相干的两行粘成一行。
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

// 取函数体（含首尾花括号）。签名必须唯一命中：命中多次说明源码重载或改名，
// 此时「体内有没有某行」的结论会挂在不确定的那一份上，宁可直接判失败。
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

// 账本写入形态：+= / = / .clear() 三种都算「碰了账本」
bool writesLedger(const QString &scope)
{
    return scope.contains(QStringLiteral("m_liveText +="))
        || scope.contains(QStringLiteral("m_liveText ="))
        || scope.contains(QStringLiteral("m_liveText.clear()"));
}

} // namespace

int tst_bubbleledger()
{
    const int before = TestHarness::failCount();

    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    QString raw;
    if (root.isEmpty())
    {
        TestHarness::skip("bubbleledger: SKIP (LITE_REPO_ROOT not injected at configure time)\n");
        return TestHarness::failCount() - before;
    }
    QFile f(root + QLatin1Char('/') + QStringLiteral("src/MessageBubbleWidget.cpp"));
    if (!f.open(QIODevice::ReadOnly))
    {
        TestHarness::skip("bubbleledger: SKIP (src/MessageBubbleWidget.cpp unreadable)\n");
        return TestHarness::failCount() - before;
    }
    const QByteArray bytes = f.readAll();
    f.close();
    raw = QString::fromUtf8(bytes);
    check(!raw.isEmpty(), "bubbleledger: MessageBubbleWidget source is non-empty");

    const QString code = stripComments(raw);

    // ---- ① 三个关键函数体都能唯一定位（定位不到则后面全是空断言，先各记一条）----
    QString ensureBody, appendBody, finalizeBody, startBody, dropBody;
    check(funcBody(code, QStringLiteral("QTextBrowser *MessageBubbleWidget::ensureLiveView()"),
                   &ensureBody),
          "bubbleledger: ensureLiveView body located uniquely");
    check(funcBody(code, QStringLiteral("void MessageBubbleWidget::appendText(const QString &delta)"),
                   &appendBody),
          "bubbleledger: appendText body located uniquely");
    check(funcBody(code, QStringLiteral("void MessageBubbleWidget::finalizeStreamedText()"),
                   &finalizeBody),
          "bubbleledger: finalizeStreamedText body located uniquely");
    check(funcBody(code, QStringLiteral("void MessageBubbleWidget::startStreaming(const QString &placeholder)"),
                   &startBody),
          "bubbleledger: startStreaming body located uniquely");
    check(funcBody(code, QStringLiteral("void MessageBubbleWidget::dropPlaceholder()"),
                   &dropBody),
          "bubbleledger: dropPlaceholder body located uniquely");

    // ---- ② 核心否定式：视图分配器绝不碰账本 ----
    // 这一条直接钉住本轮根因。ensureLiveView 只做「建视图 + 挂时间线 + 指过去」，
    // 账本归零的唯一责任在各冻结点（它们成对做 nullptr + clear）。
    check(!ensureBody.contains(QStringLiteral("m_liveText")),
          "bubbleledger: ensureLiveView must not touch m_liveText at all "
          "(clearing the ledger there swallows the first delta of a post-freeze segment)");
    check(!writesLedger(ensureBody),
          "bubbleledger: ensureLiveView body carries no ledger write form");

    // ---- ③ appendText：取视图必须先于写账本 ----
    // 顺序反了以后，只要 ensureLiveView 哪天再长出账本重置，段首就被吞；
    // 断在「先视图后账本」上，等于把这条因果从根上剪断（不依赖 ② 永远成立）。
    const qsizetype viewAt = appendBody.indexOf(QStringLiteral("ensureLiveView()"));
    const qsizetype ledgerAt = appendBody.indexOf(QStringLiteral("m_liveText +="));
    const qsizetype insertAt = appendBody.indexOf(QStringLiteral("insertText(delta)"));
    check(viewAt >= 0, "bubbleledger: appendText still acquires the live view");
    check(ledgerAt >= 0, "bubbleledger: appendText still accumulates the delta into the ledger");
    check(insertAt >= 0, "bubbleledger: appendText still writes the delta into the view");
    check(viewAt < ledgerAt,
          "bubbleledger: appendText must call ensureLiveView() BEFORE m_liveText += delta "
          "(otherwise a segment-opening reset inside the allocator eats the leading characters)");
    check(ledgerAt < insertAt,
          "bubbleledger: ledger write must precede the view write so both carry the same delta");

    // ---- ④ 账本与视图必须写同一个 delta（防只改一边造成图文错位）----
    check(appendBody.contains(QStringLiteral("m_liveText += delta")),
          "bubbleledger: appendText accumulates exactly the incoming delta");
    check(appendBody.contains(QStringLiteral("cur.insertText(delta)")),
          "bubbleledger: appendText inserts exactly the incoming delta into the view");

    // ---- ⑤ 定稿确实以账本为准：这是「账本错→显示错」成立的前提 ----
    // 若哪天定稿改成读视图 toPlainText，② ③ 就不再影响显示，但断言仍该守
    // （账本同时喂 content() 的复制/落盘路径）。
    check(finalizeBody.contains(QStringLiteral("setMarkdown(m_liveText)")),
          "bubbleledger: finalizeStreamedText renders the body from the ledger "
          "(this is what makes a swallowed ledger delta visible as missing text)");
    check(finalizeBody.contains(QStringLiteral("m_textRuns.append({m_liveText, m_liveView})")),
          "bubbleledger: finalizeStreamedText archives the live segment with its ledger text");

    // ---- ⑥ 冻结纪律：每个 m_liveView = nullptr 必配一次 m_liveText.clear() ----
    // 账本清零只能发生在「视图被归档/收起」的那一刻，且必须成对——
    // 漏 clear 会让下一段沿用上一段文字（重复显示），漏 nullptr 会让下一帧
    // 写进已归档的视图（正文消失）。两者都是本函数历史上真出现过的故障形态。
    const QStringList lines = code.split(QLatin1Char('\n'));
    int nulls = 0;
    int paired = 0;
    for (qsizetype i = 0; i < lines.size(); ++i)
    {
        if (!lines.at(i).contains(QStringLiteral("m_liveView = nullptr")))
            continue;
        ++nulls;
        // 允许中间夹注释外的空行：向下找到第一条非空代码行
        for (qsizetype j = i + 1; j < lines.size(); ++j)
        {
            const QString nxt = lines.at(j).trimmed();
            if (nxt.isEmpty())
                continue;
            if (nxt.contains(QStringLiteral("m_liveText.clear()")))
                ++paired;
            break;
        }
    }
    check(nulls >= 8,
          "bubbleledger: freeze sites still present (a rename here means the guard needs updating)");
    check(nulls == paired,
          "bubbleledger: every m_liveView = nullptr must be followed by m_liveText.clear() "
          "(ledger and view reset are one atomic move, not two independent ones)");

    // ---- ⑦ 开流与占位：账本清零与视图指向主视图成对；占位判据依赖账本空态 ----
    check(startBody.contains(QStringLiteral("m_liveText.clear()"))
              && startBody.contains(QStringLiteral("m_liveView = m_content")),
          "bubbleledger: startStreaming resets ledger and view together");
    check(dropBody.contains(QStringLiteral("m_liveText.isEmpty()")),
          "bubbleledger: dropPlaceholder still keys on the empty ledger "
          "(it must only fire before the first real delta, never after)");

    return TestHarness::failCount() - before;
}
