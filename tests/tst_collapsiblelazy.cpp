// ============================================================================
// tst_collapsiblelazy —— 钉住折叠块「折叠态内容懒物化」的书写纪律（内存优化批，QSS 版）。
//
// 为什么测源码文本而不是测行为：CollapsibleBlock 继承 FluWidget、构造尾经 initTheme
// 走 ThemeAware::bind 取 FluentUI 主题，测试目标只链 Qt6::Core 且不跑 moc，折叠块类
// 进不了测试 TU（同 tst_bubbleledger 的取舍）。本批判据恰好全是**书写顺序与守卫位置**——
// 「真值源先落账再写显示副本」「展开前先物化再翻状态」「守卫在解引用之前」——
// 这些正是 bug 本体，源码文本断言测的就是它，不是退而求其次。
//
// QSS 形态的关键前提（本批重放时核实）：块级 QSS 经 ThemeAware::bind(qss, this) 挂在
// 折叠块自身，#toolOutput/#thinkingContent 等 objectName 选择器由 Qt 样式表级联匹配
// 子控件——懒建 QTextBrowser 只要 setObjectName 后挂进块内即被 polish 应用，
// 无需逐控件 bind，也无需 noqss 时代的 refreshTheme 补调。
//
// 因果链（每条各有一组断言守）：
//   ① 折叠块（思考块/工具块）占会话块绝大多数且用户几乎从不展开：每个 QTextBrowser
//      常驻 = 自身/viewport/两条滚动条四件 widget + QTextControl + 文档片段 + 布局对象，
//      长会话按块数线性累积（10 小时会话实测数百 MB Private，见台账）；
//   ② 因此 initContent 只登记 objectName、ensureContent 首次展开才建控件、releaseContent
//      折叠动画归零才销毁——三处缺一则要么展开空白、要么折叠态继续泄漏控件；
//   ③ 内容真值源是 m_contentText：所有写入经 setContentText/appendContentText 先落账再写
//      文档；子类直写 m_content->setPlainText 会绕过账本——折叠态下内容直接丢失；
//   ④ 折叠态/未物化时基类各处对 m_content/m_contentArea 的解引用必须守空，否则展开前
//      一次 resize 或 setContentHeight 就空指针崩；
//   ⑤ 折叠态 measureContent 直接返回：折叠高度只服务展开动画起点（startExpandAnimation
//      会重测），跳过即省掉每个折叠块的全文档布局 pass——QTextDocumentLayout 的
//      QTextLayout/QTextLine 只在 setTextWidth/size() 处被强制生成并常驻。
// ============================================================================

#include "TestHarness.h"

#include <QChar>
#include <QFile>
#include <QString>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

// 剥注释（同 tst_bubbleledger）：断言只看代码，注释里复述被禁字面串不得自证失败；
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

// a 必须先于 b 出现在 scope 内（两者都得在；缺一即假）
bool ordered(const QString &scope, const QString &a, const QString &b)
{
    const qsizetype ia = scope.indexOf(a);
    const qsizetype ib = scope.indexOf(b);
    return ia >= 0 && ib >= 0 && ia < ib;
}

bool readStripped(const QString &root, const QString &rel, QString *code)
{
    QFile f(root + QLatin1Char('/') + rel);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    *code = stripComments(QString::fromUtf8(f.readAll()));
    return true;
}

} // namespace

int tst_collapsiblelazy()
{
    const int before = TestHarness::failCount();

    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty())
    {
        TestHarness::skip("collapsiblelazy: SKIP (LITE_REPO_ROOT not injected at configure time)\n");
        return TestHarness::failCount() - before;
    }

    QString cb, kb, tb, th;
    check(readStripped(root, QStringLiteral("src/CollapsibleBlock.cpp"), &cb), "collapsiblelazy: 读到 CollapsibleBlock.cpp");
    check(readStripped(root, QStringLiteral("src/ToolBlock.cpp"), &kb), "collapsiblelazy: 读到 ToolBlock.cpp");
    check(readStripped(root, QStringLiteral("src/ThinkingBlock.cpp"), &tb), "collapsiblelazy: 读到 ThinkingBlock.cpp");
    check(readStripped(root, QStringLiteral("src/ThinkingBlock.h"), &th), "collapsiblelazy: 读到 ThinkingBlock.h");
    if (TestHarness::failCount() != before)
        return TestHarness::failCount() - before;

    QString body;

    // ---- ② 懒创建三件套：登记不建、展开才建、归零才销毁 ----
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::initContent("), &body), "collapsiblelazy: initContent 唯一命中");
    check(body.contains(QStringLiteral("m_contentObjectName = objectName;")), "collapsiblelazy: initContent 登记 objectName");
    check(!body.contains(QStringLiteral("new QTextBrowser")), "collapsiblelazy: initContent 不建内容区控件（懒创建）");
    check(body.contains(QStringLiteral("installEventFilter(this)")), "collapsiblelazy: initContent 立即装头部点击过滤（折叠态点头部是展开入口）");

    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::ensureContent()"), &body), "collapsiblelazy: ensureContent 唯一命中");
    check(ordered(body, QStringLiteral("if (m_contentArea)"), QStringLiteral("new QTextBrowser(")), "collapsiblelazy: ensureContent 幂等守卫先于建控件");
    // 守卫必须是通用指针 m_contentArea：m_content 是文本形态专属（头文件注释"列表形态
    // 子类不持有"），拿它做守卫对 TodoCard 恒假——展开误建空 QTextBrowser 顶掉
    // QScrollArea，表现为"任务清单展开后无内容"（s19.1 实测回归，用户截图）
    check(!body.contains(QStringLiteral("if (m_content)")), "collapsiblelazy: ensureContent 守卫用 m_contentArea 而非文本形态专属 m_content（TodoCard 空白回归钉）");
    check(body.contains(QStringLiteral("setPlainText(m_contentText)")), "collapsiblelazy: ensureContent 回填真值源");
    check(body.contains(QStringLiteral("setUndoRedoEnabled(false)")), "collapsiblelazy: ensureContent 保留 undo 栈归零（内存 P1 不回退）");

    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::releaseContent()"), &body), "collapsiblelazy: releaseContent 唯一命中");
    // 释放侧守卫必须守文本形态专属 m_content（与 ensureContent 的 m_contentArea 刻意不对称）：
    // TodoCard 列表形态 m_content 恒空，守 m_contentArea 会在折叠归零时误毁构造期自建的
    // QScrollArea，再展开 ensureContent 守空误建 QTextBrowser 顶掉列表、m_scroll 悬空即崩
    //（s19.3 发布后用户实测「展开→折叠→再展开」崩溃回归，见台账）
    check(ordered(body, QStringLiteral("if (!m_content)"), QStringLiteral("deleteLater()")), "collapsiblelazy: releaseContent 守卫用 m_content（列表形态误毁回归钉）");
    check(!body.contains(QStringLiteral("if (!m_contentArea)")), "collapsiblelazy: releaseContent 不守 m_contentArea（误毁列表内容形态反钉）");
    check(body.contains(QStringLiteral("deleteLater()")), "collapsiblelazy: releaseContent 经 deleteLater 销毁（动画回调栈内不直接 delete）");
    check(body.contains(QStringLiteral("m_content = nullptr;")) && body.contains(QStringLiteral("m_contentArea = nullptr;")), "collapsiblelazy: releaseContent 两指针同清");

    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::setExpanded(bool expanded)"), &body), "collapsiblelazy: setExpanded 唯一命中");
    check(ordered(body, QStringLiteral("ensureContent();"), QStringLiteral("m_expanded = expanded;")), "collapsiblelazy: 展开先物化内容区再翻状态");

    check(funcBody(cb, QStringLiteral("QPropertyAnimation *CollapsibleBlock::ensureHeightAnimation()"), &body), "collapsiblelazy: ensureHeightAnimation 唯一命中");
    check(ordered(body, QStringLiteral("m_animating = false;"), QStringLiteral("releaseContent();")), "collapsiblelazy: 动画 finished 先复位再释放");
    check(body.contains(QStringLiteral("!m_expanded && m_contentHeight == 0")), "collapsiblelazy: 只在折叠归零时释放（展开态 finished 不动）");

    // ---- ③ 真值源先落账再写显示副本 ----
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::setContentText(const QString &text)"), &body), "collapsiblelazy: setContentText 唯一命中");
    check(ordered(body, QStringLiteral("m_contentText = text;"), QStringLiteral("m_content->setPlainText(text)")), "collapsiblelazy: setContentText 先落账再写文档");
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::appendContentText(const QString &delta)"), &body), "collapsiblelazy: appendContentText 唯一命中");
    check(ordered(body, QStringLiteral("m_contentText += delta;"), QStringLiteral("insertText(delta)")), "collapsiblelazy: appendContentText 先落账再插文档");
    check(ordered(body, QStringLiteral("if (m_content)"), QStringLiteral("textCursor()")), "collapsiblelazy: appendContentText 折叠态不碰文档");

    // ---- ④ 折叠态/未物化的解引用守空 + ⑤ 折叠态免测量 ----
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::measureContent()"), &body), "collapsiblelazy: measureContent 唯一命中");
    check(ordered(body, QStringLiteral("if (!m_expanded || !m_content)"), QStringLiteral("setTextWidth(")), "collapsiblelazy: 折叠态/未物化免测量先于 setTextWidth");
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::setContentHeight(int h)"), &body), "collapsiblelazy: setContentHeight 唯一命中");
    check(ordered(body, QStringLiteral("if (m_contentArea)"), QStringLiteral("m_contentArea->setVisible(")), "collapsiblelazy: setContentHeight 可见性守空");
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::resizeEvent(QResizeEvent *event)"), &body), "collapsiblelazy: resizeEvent 唯一命中");
    check(ordered(body, QStringLiteral("if (m_contentArea)"), QStringLiteral("m_contentArea->resize(")), "collapsiblelazy: resizeEvent 定位守空");
    check(funcBody(cb, QStringLiteral("void CollapsibleBlock::initCollapsed()"), &body), "collapsiblelazy: initCollapsed 唯一命中");
    check(ordered(body, QStringLiteral("if (m_contentArea)"), QStringLiteral("m_contentArea->hide()")), "collapsiblelazy: initCollapsed 守空");

    // ---- 子类：写入一律经基类入口、直写文档为零 ----
    check(!tb.contains(QStringLiteral("m_content->setPlainText")) && !tb.contains(QStringLiteral("m_content->textCursor")),
          "collapsiblelazy: ThinkingBlock.cpp 不直写文档");
    check(!kb.contains(QStringLiteral("m_content->setPlainText")), "collapsiblelazy: ToolBlock.cpp 不直写文档");
    check(!th.contains(QStringLiteral("measureContent() override")), "collapsiblelazy: ThinkingBlock 不再覆写 measureContent（已上提基类）");
    check(funcBody(tb, QStringLiteral("void ThinkingBlock::setThinkingContent("), &body) && body.contains(QStringLiteral("setContentText(")),
          "collapsiblelazy: setThinkingContent 经 setContentText");
    check(funcBody(tb, QStringLiteral("void ThinkingBlock::appendLiveText("), &body) && body.contains(QStringLiteral("appendContentText(")),
          "collapsiblelazy: appendLiveText 经 appendContentText");
    check(funcBody(kb, QStringLiteral("void ToolBlock::setToolExecution("), &body) && body.contains(QStringLiteral("setContentText(body)")),
          "collapsiblelazy: setToolExecution 经 setContentText");
    check(funcBody(kb, QStringLiteral("void ToolBlock::renderSubagentLog()"), &body) && body.contains(QStringLiteral("setContentText(")),
          "collapsiblelazy: renderSubagentLog 经 setContentText");
    check(funcBody(kb, QStringLiteral("void ToolBlock::appendSubagentProgress("), &body) && ordered(body, QStringLiteral("!m_expanded || !m_content"), QStringLiteral("verticalScrollBar()")),
          "collapsiblelazy: 子代理进度钉底 lambda 执行时再判");
    check(funcBody(kb, QStringLiteral("void ToolBlock::appendTeammateProgress("), &body) && ordered(body, QStringLiteral("!m_expanded || !m_content"), QStringLiteral("verticalScrollBar()")),
          "collapsiblelazy: 队友活动钉底 lambda 执行时再判");

    // ---- 徽标裁切回归钉（s19.1 用户截图：edit_file 胶囊文字被裁、展开后自愈）----
    // outcomeExt 判占位必须用 isHidden 系：isVisible() 含祖先传导态，块未 show 期
    // 恒 false 致算式少扣 24px（同坑裁决见 ChatStatusStrip::isEmpty 注释）。
    // QSS 版徽标是普通 QLabel + QSS padding（无自绘 TagLabel），sizeHint 天然含
    // contentsMargins，noqss 时代的 minimumSizeHint 覆写坑不存在，无需钉。
    check(funcBody(kb, QStringLiteral("void ToolBlock::refreshSummaryLabel()"), &body), "collapsiblelazy: refreshSummaryLabel 唯一命中");
    check(body.contains(QStringLiteral("m_outcomeLabel->isHidden()")), "collapsiblelazy: refreshSummaryLabel outcomeExt 用 isHidden 判占位");
    check(!body.contains(QStringLiteral("m_outcomeLabel->isVisible()")), "collapsiblelazy: refreshSummaryLabel 不残留 isVisible() 判占位");

    return TestHarness::failCount() - before;
}
