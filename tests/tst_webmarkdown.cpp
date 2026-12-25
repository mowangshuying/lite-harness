// tst_webmarkdown.cpp - direct tests for src/WebMarkdown.h (web_fetch HTML->Markdown pipeline).
//
// Why this suite exists: the converter is the code path that decides what the model reads for
// every HTML page it fetches, and it is entirely pure - no sockets, no files, no clock. That
// makes "not tested" indefensible: a wrong output here is not a crash someone reports, it is a
// thousand confident answers built on mangled pages.
//
// Assertion style is deliberate. Structural claims use contains() on a distinctive fragment
// rather than whole-string equality, because the exact number of blank lines between blocks is
// a normalisation detail that finish() owns and may legitimately change; the claims that DO
// use equality are the ones where the exact bytes are the contract (an escaped character, a
// resolved URL, a fence length). Negative assertions carry most of the weight: the failure
// modes that matter are "emitted a marker with nothing between it", "kept a script body",
// "invented a link target", "let page content escape a table cell".
//
// Zero fixture: nothing here depends on LITE_TEST_TMPROOT and no network request is made.

#include "TestHarness.h"

#include "AgentConstants.h"
#include "WebMarkdown.h"

#include <QString>
#include <QUrl>

namespace {

using WebMarkdown::Tag;
using TestHarness::check;

QString md(const QString &html, const QString &base = QString())
{
    return WebMarkdown::convert(html, QUrl(base));
}

void testScanTag()
{
    Tag tag;
    check(WebMarkdown::scanTag(QStringLiteral("<a href=\"x\">rest"), 0, &tag)
              && tag.name == QLatin1String("a") && tag.attr(QStringLiteral("href")) == QLatin1String("x")
              && tag.end == 12,
          "webmarkdown: scanTag reads name, attribute and end offset");
    check(WebMarkdown::scanTag(QStringLiteral("<input disabled>"), 0, &tag)
              && tag.has(QStringLiteral("disabled")) && tag.attr(QStringLiteral("disabled")).isEmpty(),
          "webmarkdown: a valueless attribute is present with an empty value");
    check(WebMarkdown::scanTag(QStringLiteral("<p CLASS=\"Hi\">"), 0, &tag)
              && tag.name == QLatin1String("p")
              && tag.attr(QStringLiteral("class")) == QLatin1String("Hi"),
          "webmarkdown: tag and attribute names are case-folded, values are not");
    // '>' inside a quoted value is the classic mid-tag split: without quote tracking the
    // scanner ends the tag at "a=1>" and the rest of the attribute leaks in as page text.
    check(WebMarkdown::scanTag(QStringLiteral("<a href=\"x?a=1>2\">L</a>"), 0, &tag)
              && tag.attr(QStringLiteral("href")) == QLatin1String("x?a=1>2"),
          "webmarkdown: '>' inside a quoted attribute value does not end the tag");
    check(WebMarkdown::scanTag(QStringLiteral("<a href='q'>"), 0, &tag)
              && tag.attr(QStringLiteral("href")) == QLatin1String("q"),
          "webmarkdown: single-quoted values parse");
    check(WebMarkdown::scanTag(QStringLiteral("<a href=\"a&nbsp;b\">"), 0, &tag)
              && tag.attr(QStringLiteral("href")) == QStringLiteral("a\u00A0b"),
          "webmarkdown: attribute values are entity-decoded");
    check(!WebMarkdown::scanTag(QStringLiteral("<p"), 0, &tag),
          "webmarkdown: an unterminated tag is not a tag");
    check(WebMarkdown::scanTag(QStringLiteral("<br/>"), 0, &tag) && tag.selfClosing,
          "webmarkdown: self-closing form is recognised");
    check(WebMarkdown::scanTag(QStringLiteral("</p>"), 0, &tag) && tag.closing
              && tag.name == QLatin1String("p"),
          "webmarkdown: closing tags carry the flag");
}

void testEscapeText()
{
    check(WebMarkdown::escapeText(QStringLiteral("a*b_c[d]<e>|f`g"), false)
              == QStringLiteral("a\\*b\\_c\\[d\\]\\<e\\>\\|f\\`g"),
          "webmarkdown: markdown active characters are escaped");
    check(WebMarkdown::escapeText(QStringLiteral("a\\b"), false) == QStringLiteral("a\\\\b"),
          "webmarkdown: backslash escapes first, so escapes are not double-processed");
    check(WebMarkdown::escapeText(QStringLiteral("#h"), true) == QStringLiteral("\\#h"),
          "webmarkdown: a leading '#' becomes a literal, not a heading");
    check(WebMarkdown::escapeText(QStringLiteral("#h"), false) == QStringLiteral("#h"),
          "webmarkdown: '#' mid-line needs no escape");
    check(WebMarkdown::escapeText(QStringLiteral("12. item"), true)
              == QStringLiteral("12\\. item"),
          "webmarkdown: a leading \"N.\" is not turned into a list marker");
    check(WebMarkdown::escapeText(QStringLiteral("v1.2"), true) == QStringLiteral("v1.2"),
          "webmarkdown: a digit-dot that does not start the line stays intact");
    check(WebMarkdown::escapeText(QStringLiteral("a>b"), false) == QStringLiteral("a\\>b"),
          "webmarkdown: '>' escaped exactly once (the inline set owns it, not the line-lead set)");
}

void testHrefHelpers()
{
    const QUrl base(QStringLiteral("https://docs.example.com/guide/intro.html"));
    check(WebMarkdown::resolveHref(QStringLiteral("/api/x"), base)
              == QStringLiteral("https://docs.example.com/api/x"),
          "webmarkdown: a root-relative href resolves against the fetched page");
    check(WebMarkdown::resolveHref(QStringLiteral("next.html"), base)
              == QStringLiteral("https://docs.example.com/guide/next.html"),
          "webmarkdown: a sibling href resolves against the page's directory");
    check(WebMarkdown::resolveHref(QStringLiteral("https://other.org/a"), base)
              == QStringLiteral("https://other.org/a"),
          "webmarkdown: an absolute href is left alone");
    check(WebMarkdown::resolveHref(QStringLiteral("#section"), base) == QStringLiteral("#section"),
          "webmarkdown: a fragment stays a fragment (it names a place in the page already read)");
    check(WebMarkdown::resolveHref(QStringLiteral("javascript:alert(1)"), base).isEmpty(),
          "webmarkdown: javascript: has no target worth emitting");
    check(WebMarkdown::resolveHref(QStringLiteral("data:text/plain,x"), base).isEmpty(),
          "webmarkdown: data: likewise");
    check(WebMarkdown::resolveHref(QStringLiteral("rel.html"), QUrl()) == QStringLiteral("rel.html"),
          "webmarkdown: with no base the href is passed through, not dropped");
    check(WebMarkdown::resolveHref(QStringLiteral("  "), base).isEmpty(),
          "webmarkdown: a blank href is no href");

    check(WebMarkdown::escapeDestination(QStringLiteral("a b(c)d"))
              == QStringLiteral("a%20b\\(c\\)d"),
          "webmarkdown: destinations escape parens and encode spaces (a raw space ends the link)");

    check(WebMarkdown::languageFromClass(QStringLiteral("language-python"))
              == QStringLiteral("python"),
          "webmarkdown: language- class yields the fence language");
    check(WebMarkdown::languageFromClass(QStringLiteral("hljs lang-cpp"))
              == QStringLiteral("cpp"),
          "webmarkdown: lang- shorthand and extra classes both work");
    check(WebMarkdown::languageFromClass(QStringLiteral("note")).isEmpty(),
          "webmarkdown: an unrelated class is not a language");
    check(WebMarkdown::longestRun(QStringLiteral("a```b``c"), QLatin1Char('`')) == 3,
          "webmarkdown: longestRun measures the longest consecutive run");
    check(WebMarkdown::longestRun(QStringLiteral("abc"), QLatin1Char('`')) == 0,
          "webmarkdown: absent character runs to zero");
}

void testHeadingsAndParagraphs()
{
    const QString out = md(QStringLiteral("<h1>T</h1><p>Body</p>"));
    check(out.startsWith(QStringLiteral("# T")), "webmarkdown: h1 becomes an ATX heading");
    check(out.contains(QStringLiteral("# T\n\nBody")),
          "webmarkdown: a heading is separated from the following paragraph by a blank line");
    check(md(QStringLiteral("<h3>Deep</h3>")).startsWith(QStringLiteral("### Deep")),
          "webmarkdown: heading depth carries through");
    check(md(QStringLiteral("<h6>D</h6>")).startsWith(QStringLiteral("###### D")),
          "webmarkdown: h6 is still a heading");
    check(md(QStringLiteral("<p>a</p><p>b</p>")).contains(QStringLiteral("a\n\nb")),
          "webmarkdown: paragraphs split on blank lines");
    check(!md(QStringLiteral("<p>a</p><p>b</p>")).startsWith(QLatin1Char('\n')),
          "webmarkdown: output never opens with a blank line");
    check(md(QStringLiteral("<p>  many    spaces \n here </p>")) == QStringLiteral("many spaces here"),
          "webmarkdown: whitespace runs collapse to single spaces");
    check(md(QStringLiteral("<p>Text</p>   ")).endsWith(QStringLiteral("Text")),
          "webmarkdown: trailing markup whitespace is trimmed");
}

void testEmphasis()
{
    check(md(QStringLiteral("<p><b>bold</b></p>")).contains(QStringLiteral("**bold**")),
          "webmarkdown: strong/b becomes bold");
    check(md(QStringLiteral("<p><em>it</em></p>")).contains(QStringLiteral("*it*")),
          "webmarkdown: em/i becomes italics");
    check(md(QStringLiteral("<p><del>gone</del></p>")).contains(QStringLiteral("~~gone~~")),
          "webmarkdown: del/s/strike become strikethrough");
    // An empty emphasis is the case a naive writer gets wrong: "<b></b>x" would emit "**x"
    // and every asterisk after it would pair up wrong for the rest of the document.
    check(md(QStringLiteral("<p><b></b>x</p>")) == QStringLiteral("x"),
          "webmarkdown: an empty emphasis writes no markers at all");
    check(md(QStringLiteral("<p>a <b></b> b</p>")) == QStringLiteral("a b"),
          "webmarkdown: an empty emphasis does not leave a double space either");
    check(md(QStringLiteral("<p><b><span></span></b>tail</p>")) == QStringLiteral("tail"),
          "webmarkdown: emphasis holding only suppressed/empty children still erases");
}

void testLinksAndImages()
{
    const QUrl base(QStringLiteral("https://e.com/d/index.html"));
    const QString link = md(QStringLiteral("<a href=\"/d/x.html\">see here</a>"),
                            base.toString());
    check(link == QStringLiteral("[see here](https://e.com/d/x.html)"),
          "webmarkdown: a relative link becomes a followable absolute one");
    check(md(QStringLiteral("<a href=\"https://o.org/a\">t</a>")).contains(QStringLiteral("](https://o.org/a)")),
          "webmarkdown: absolute links keep their target");
    check(md(QStringLiteral("<a>textless</a>")) == QStringLiteral("textless"),
          "webmarkdown: an anchor with no href degrades to its text, no stray brackets");
    check(md(QStringLiteral("<a href=\"https://o.org\"></a>")).isEmpty(),
          "webmarkdown: a link with no text writes neither the bracket nor the target");
    check(md(QStringLiteral("<a href=\"javascript:void(0)\">click</a>")) == QStringLiteral("click"),
          "webmarkdown: a javascript: link keeps its label and drops the target");
    check(md(QStringLiteral("<p>See <a href=\"https://o.org/a\">the docs</a> now</p>"))
              .contains(QStringLiteral("See [the docs](https://o.org/a) now")),
          "webmarkdown: inline links sit in the sentence without spurious breaks");
    check(md(QStringLiteral("<a href=\"https://o.org/a\" title=\"T\">t</a>"))
              .contains(QStringLiteral("](https://o.org/a \"T\")")),
          "webmarkdown: a link title is carried through");

    const QString img = md(QStringLiteral("<img src=\"/i.png\" alt=\"A B\">"), base.toString());
    check(img == QStringLiteral("![A B](https://e.com/i.png)"),
          "webmarkdown: an image becomes an alt+absolute-src reference");
    check(md(QStringLiteral("<img src=\"i.png\">")).startsWith(QStringLiteral("![](")),
          "webmarkdown: a missing alt is an empty alt, not a dropped image");
    check(md(QStringLiteral("<p><img src=\"x.png\" alt=\"a]b\"></p>"))
              .contains(QStringLiteral("![a\\]b]")),
          "webmarkdown: a ']' inside alt cannot close the image early");
}

void testLists()
{
    const QString ul = md(QStringLiteral("<ul><li>a</li><li>b</li></ul>"));
    check(ul == QStringLiteral("- a\n- b"),
          "webmarkdown: a simple list stays tight (one newline between items)");
    const QString ol = md(QStringLiteral("<ol><li>a</li><li>b</li></ol>"));
    check(ol == QStringLiteral("1. a\n2. b"),
          "webmarkdown: ordered items are numbered in document order");
    check(md(QStringLiteral("<ol start=\"3\"><li>x</li></ol>")) == QStringLiteral("3. x"),
          "webmarkdown: the start attribute is honoured (a plan's step 3 must not read as step 1)");
    const QString nested = md(QStringLiteral("<ul><li>outer<ul><li>inner</li></ul></li></ul>"));
    check(nested.contains(QStringLiteral("- outer")), "webmarkdown: outer item present");
    check(nested.contains(QStringLiteral("  - inner")),
          "webmarkdown: a nested list is indented under its parent item");
    check(md(QStringLiteral("<ul><li>a<li>b</ul>")) == QStringLiteral("- a\n- b"),
          "webmarkdown: an omitted </li> still ends the item");
    check(md(QStringLiteral("<ul><li></li></ul>")).trimmed().isEmpty(),
          "webmarkdown: an empty item writes no bare bullet");
    const QString withCode = md(QStringLiteral("<ul><li><code>x</code></li></ul>"));
    check(withCode.contains(QStringLiteral("- `x`")), "webmarkdown: inline code inside a list item");
}

void testCode()
{
    const QString fenced = md(QStringLiteral("<pre><code class=\"language-cpp\">int x = 1;</code></pre>"));
    check(fenced == QStringLiteral("```cpp\nint x = 1;\n```"),
          "webmarkdown: a highlighted pre/code block becomes a fenced block with its language");
    check(md(QStringLiteral("<pre>a\n  b</pre>")) == QStringLiteral("```\na\n  b\n```"),
          "webmarkdown: pre keeps its line structure and leading indentation");
    // The HTML spec drops the first newline after <pre>; keeping it would open every code
    // block with a blank line.
    check(md(QStringLiteral("<pre>\ncode</pre>")) == QStringLiteral("```\ncode\n```"),
          "webmarkdown: the leading newline of <pre> is dropped");
    // The fence character is the rarer one inside the payload (opencode's rule too): content
    // holds ``` but no tildes, so a tilde fence of length 3 is already safe.
    check(md(QStringLiteral("<pre>a ``` b</pre>")).startsWith(QStringLiteral("~~~\n")),
          "webmarkdown: the fence picks the character that cannot appear inside the payload");
    check(md(QStringLiteral("<pre>a ``` b</pre>")).endsWith(QStringLiteral("\n~~~")),
          "webmarkdown: and the closing fence matches the opening one");
    check(md(QStringLiteral("<pre>a ~~~ b</pre>")).startsWith(QStringLiteral("```\n")),
          "webmarkdown: tilde-heavy content still gets a backtick fence (ticks are the rarer run)");
    check(md(QStringLiteral("<p>use <code>a b</code> now</p>")) == QStringLiteral("use `a b` now"),
          "webmarkdown: inline code gets a single-backtick span");
    check(md(QStringLiteral("<p><code>`tick`</code></p>")).contains("`` `tick` ``"),
          "webmarkdown: code containing backticks is padded, or the fences merge with it");
    // Syntax highlighting markup must not inject asterisks into a snippet.
    check(md(QStringLiteral("<pre><code><span class=\"k\">if</span> (a) {}</code></pre>"))
              == QStringLiteral("```\nif (a) {}\n```"),
          "webmarkdown: markup inside <pre> contributes text only, never formatting");
    check(md(QStringLiteral("<pre>a &lt; b &amp; c</pre>")).contains(QStringLiteral("a < b & c")),
          "webmarkdown: code content is entity-decoded and not markdown-escaped");
    check(md(QStringLiteral("<pre><pre>nested</pre></pre>")).contains(QStringLiteral("nested")),
          "webmarkdown: pathological nested pre still yields its text");
}

void testBlockquoteAndRules()
{
    const QString quote = md(QStringLiteral("<blockquote><p>a</p><p>b</p></blockquote>"));
    check(quote.startsWith(QStringLiteral("> a")), "webmarkdown: a quote line carries its marker");
    check(quote.contains(QStringLiteral("> a\n>\n> b")),
          "webmarkdown: a blank line inside a quote keeps its '>' (a bare blank splits the quote in two)");
    check(md(QStringLiteral("<blockquote><ul><li>i</li></ul></blockquote>"))
              .contains(QStringLiteral("> - i")),
          "webmarkdown: a list inside a quote is prefixed, not lifted out of it");
    check(md(QStringLiteral("<p>a</p><hr><p>b</p>")).contains(QStringLiteral("\n---\n")),
          "webmarkdown: hr becomes a thematic break");
    check(md(QStringLiteral("<p>a<br>b</p>")) == QStringLiteral("a  \nb"),
          "webmarkdown: br is a GFM hard break (two spaces), not a dropped space");
    check(md(QStringLiteral("<p>a<br><br>b</p>")).contains(QStringLiteral("b")),
          "webmarkdown: consecutive breaks do not lose the following text");
}

void testTables()
{
    const QString grid = md(QStringLiteral(
        "<table><tr><td>a</td><td>b</td></tr><tr><td>c</td><td>d</td></tr></table>"));
    check(grid == QStringLiteral("| a | b |\n| --- | --- |\n| c | d |"),
          "webmarkdown: a rectangular table becomes GFM with a separator row");
    check(md(QStringLiteral("<table><tr><th>H1</th><th>H2</th></tr>"
                           "<tr><td>v</td><td>w</td></tr></table>"))
              .contains(QStringLiteral("| H1 | H2 |")),
          "webmarkdown: header cells are the first row");
    // A ragged table has no honest grid form; inventing empty cells would put a value under
    // the wrong header, which is exactly the failure a pricing table causes.
    const QString ragged = md(QStringLiteral(
        "<table><tr><td>a</td></tr><tr><td>b</td><td>c</td></tr></table>"));
    check(!ragged.contains(QStringLiteral("---")),
          "webmarkdown: a ragged table gets no separator row (it is not a grid)");
    check(ragged.contains(QStringLiteral("b | c")), "webmarkdown: ragged rows still keep their cells");
    check(md(QStringLiteral("<table><tr><td colspan=\"2\">a</td></tr></table>"))
              .contains(QStringLiteral("colspan")) == false,
          "webmarkdown: the colspan attribute itself never reaches the output");
    check(md(QStringLiteral("<table><tr><td colspan=\"2\">wide</td></tr><tr><td>x</td><td>y</td></tr></table>"))
              .contains(QStringLiteral("wide")),
          "webmarkdown: a spanned table degrades to one line per row, losing no text");
    check(md(QStringLiteral("<table><tr><td>a|b</td></tr></table>")).contains(QStringLiteral("a\\|b")),
          "webmarkdown: a pipe inside a cell is escaped, or page content restructures the table");
    check(md(QStringLiteral("<table><tr><td><a href=\"https://o.org\">L</a></td></tr></table>"))
              .contains(QStringLiteral("[L](https://o.org)")),
          "webmarkdown: markdown built inside a cell survives the fold, it is not flattened to text");
    check(md(QStringLiteral("<table><caption>Cap</caption><tr><td>a</td></tr></table>"))
              .contains(QStringLiteral("Cap")),
          "webmarkdown: a caption is emitted as its own line");
}

void testDefinitionsAndDetails()
{
    check(md(QStringLiteral("<dl><dt>K</dt><dd>V</dd></dl>")).contains(QStringLiteral("**K**")),
          "webmarkdown: a term is emphasised");
    check(md(QStringLiteral("<dl><dt>K</dt><dd>V</dd></dl>")).contains(QStringLiteral(": V")),
          "webmarkdown: a definition gets the definition marker");
    check(md(QStringLiteral("<details><summary>More</summary><p>hidden</p></details>"))
              .contains(QStringLiteral("More")),
          "webmarkdown: a collapsed details still shows its summary (that is the only label)");
    check(!md(QStringLiteral("<details><summary>More</summary><p>hidden</p></details>"))
               .contains(QStringLiteral("hidden")),
          "webmarkdown: the body of a closed details is dropped (it is not on screen)");
    check(md(QStringLiteral("<details open><summary>More</summary><p>shown</p></details>"))
              .contains(QStringLiteral("shown")),
          "webmarkdown: an open details keeps its body");
}

void testSuppression()
{
    // script/style are the two ways a page floods an answer with content nobody wrote as prose.
    check(!md(QStringLiteral("<script>var x = 1;</script><p>Real</p>")).contains(QStringLiteral("var")),
          "webmarkdown: script bodies are dropped");
    check(md(QStringLiteral("<script>var x = 1;</script><p>Real</p>")).contains(QStringLiteral("Real")),
          "webmarkdown: dropping script does not drop the page");
    check(!md(QStringLiteral("<style>a > b { color: red }</style>Hi")).contains(QStringLiteral("color")),
          "webmarkdown: style bodies are dropped, including one containing '>'");
    check(!md(QStringLiteral("<head><title>T</title></head><p>B</p>")).contains(QStringLiteral("T")),
          "webmarkdown: head/title plumbing is not page text");
    check(!md(QStringLiteral("<noscript>Enable JS</noscript>Ok")).contains(QStringLiteral("Enable")),
          "webmarkdown: noscript is dropped (it is not what the page says)");
    check(!md(QStringLiteral("<iframe src=\"x\"></iframe>Body")).contains(QStringLiteral("x")),
          "webmarkdown: an iframe contributes neither its markup nor its attributes");
    check(!md(QStringLiteral("<div hidden>secret</div><p>shown</p>")).contains(QStringLiteral("secret")),
          "webmarkdown: the hidden attribute suppresses the subtree");
    check(!md(QStringLiteral("<div aria-hidden=\"true\">deco</div><p>shown</p>"))
               .contains(QStringLiteral("deco")),
          "webmarkdown: aria-hidden likewise");
    check(md(QStringLiteral("<div hidden>secret</div><p>shown</p>")).contains(QStringLiteral("shown")),
          "webmarkdown: suppression ends at the element that carried it");
    // A hidden element must not leak its marker into siblings either way.
    check(md(QStringLiteral("<p>a <b hidden>bold</b> b</p>")) == QStringLiteral("a b"),
          "webmarkdown: a hidden inline element leaves no dangling emphasis marker");
}

void testRobustness()
{
    check(md(QString()).isEmpty(), "webmarkdown: an empty document yields empty text");
    check(md(QStringLiteral("   \n  ")).isEmpty(),
          "webmarkdown: whitespace-only input is not content");
    check(md(QStringLiteral("Hello")) == QStringLiteral("Hello"),
          "webmarkdown: bare text with no markup passes through");
    check(md(QStringLiteral("<>")) == QStringLiteral("\\<\\>"),
          "webmarkdown: '<' followed by '>' is text, escaped (it is not a tag)");
    check(md(QStringLiteral("<p>if (a < b) then</p>")).contains(QStringLiteral("a \\< b")),
          "webmarkdown: a literal '<' in prose survives, escaped");
    check(md(QStringLiteral("<!-- secret -->Visible")).contains(QStringLiteral("Visible"))
              && !md(QStringLiteral("<!-- secret -->Visible")).contains(QStringLiteral("secret")),
          "webmarkdown: comments are dropped, following content kept");
    check(md(QStringLiteral("<p>a<!-- unterminated")).contains(QStringLiteral("a")),
          "webmarkdown: an unterminated comment consumes the tail, as a parser does");
    check(md(QStringLiteral("<p>a<b>c")) == QStringLiteral("a**c**"),
          "webmarkdown: unclosed openers are flushed at EOF, innermost first");
    check(md(QStringLiteral("<p>a</div>")) == QStringLiteral("a"),
          "webmarkdown: a stray close tag is ignored, not turned into a paragraph break");
    check(md(QStringLiteral("<p>&amp;&nbsp;&lt;")).contains(QStringLiteral("&")),
          "webmarkdown: entities are decoded");
    check(md(QStringLiteral("<p>中文内容 mixed 更多</p>")) == QStringLiteral("中文内容 mixed 更多"),
          "webmarkdown: non-ASCII text passes through untouched");
    check(md(QStringLiteral("<a href=\"x\">a</a><a href=\"y\">b</a>")).contains("](y)"),
          "webmarkdown: adjacent links each close their own");
    check(md(QStringLiteral("<a href=\"https://o.org\">outer <a href=\"https://i.org\">inner</a></a>"))
              .contains(QStringLiteral("https://i.org")),
          "webmarkdown: a nested link keeps the inner target");
    // Deep nesting must not blow the stack or lose the text at the bottom.
    QString deep;
    for (int i = 0; i < 400; ++i)
        deep += QStringLiteral("<div>");
    deep += QStringLiteral("bottom");
    for (int i = 0; i < 400; ++i)
        deep += QStringLiteral("</div>");
    check(md(deep) == QStringLiteral("bottom"),
          "webmarkdown: 400 nested containers neither crash nor drop the payload");
}

void testSoftCap()
{
    // The cap exists so a pathological body cannot make the converter allocate without bound.
    // It must stop *appending*, not stop producing: what was written stays readable.
    QString big = QStringLiteral("<h1>Lead</h1>");
    const QString paragraph = QStringLiteral("<p>")
        + QString(2000, QLatin1Char('w')) + QStringLiteral(" tail</p>");
    for (int i = 0; i < 800; ++i)
        big += paragraph;
    const QString out = md(big);
    check(out.size() <= int(AgentConst::kWebMarkdownSoftChars) + 4096,
          "webmarkdown: output is bounded by the soft cap");
    check(out.startsWith(QStringLiteral("# Lead")),
          "webmarkdown: bounding the output keeps the head of the document");
    check(!out.isEmpty(), "webmarkdown: a bounded conversion is never an empty one");
}

} // namespace

// ---- 组：正文选择 selectContent（转换前预处理；转换器本身零改动）----
// 承重方向只有一个：**配不上闭合就不丢**。噪音可恢复，正文丢了不可恢复——所以每个「丢」
// 与「选」的用例都配一个未闭合的否定用例；再钉 header 刻意保留、main 优先于 article、
// 多 article 拼接、嵌套不重复、空壳 main 回落整页、无命中时逐字节恒等。
namespace {

QString sel(const QString &html)
{
    return WebMarkdown::selectContent(html);
}

void testSelectContent()
{
    const QString navDoc = QStringLiteral(
        "<html><body><nav><a href=\"/\">Home</a> Menu Item</nav><main><p>Body</p></main></body></html>");
    check(sel(navDoc) == QStringLiteral("<p>Body</p>"),
          "webmarkdown: nav dropped and main narrowed to its content");
    check(!md(sel(navDoc)).contains(QStringLiteral("Menu Item")),
          "webmarkdown: convert() of the selected content no longer carries the menu");
    check(md(sel(navDoc)).contains(QStringLiteral("Body")), "webmarkdown: the body survives selection");
    // The converter itself is unchanged: selection is a pre-step, so a caller that skips it
    // gets the menu back. (WebFetcher always calls both; this pins where the line is.)
    check(md(navDoc).contains(QStringLiteral("Menu Item")),
          "webmarkdown: convert() alone does not strip chrome - selectContent does");

    // header is deliberately kept: an article's h1 usually lives in it.
    const QString headerDoc = QStringLiteral("<header><h1>Title</h1></header><p>B</p>");
    check(sel(headerDoc) == headerDoc, "webmarkdown: header is not chrome");
    // aside and footer dropped wherever they are, including inside main.
    check(sel(QStringLiteral("<aside>side</aside><p>B</p>")) == QStringLiteral("<p>B</p>"),
          "webmarkdown: aside dropped");
    check(sel(QStringLiteral("<main><p>A</p><footer>copy</footer></main>")) == QStringLiteral("<p>A</p>"),
          "webmarkdown: footer inside main dropped");
    check(sel(QStringLiteral("<footer>a</footer><p>B</p><footer>c</footer>")) == QStringLiteral("<p>B</p>"),
          "webmarkdown: several chrome subtrees all dropped");
    // Nested same-name subtrees: outer range swallows inner, nothing leaks, nothing double-cut.
    check(sel(QStringLiteral("<footer><footer>x</footer>y</footer><p>B</p>")) == QStringLiteral("<p>B</p>"),
          "webmarkdown: nested chrome merges into one drop range");
    // article when there is no main; several articles concatenate.
    check(sel(QStringLiteral("<div class=\"wrap\"><article><p>A</p></article></div>")) == QStringLiteral("<p>A</p>"),
          "webmarkdown: article selected when no main exists");
    check(sel(QStringLiteral("<article>a</article><article>b</article>")) == QStringLiteral("a\nb"),
          "webmarkdown: multiple articles concatenate with a newline");
    check(sel(QStringLiteral("<main><article>x</article></main>")) == QStringLiteral("<article>x</article>"),
          "webmarkdown: main wins and an article inside it is not re-cut");
    check(sel(QStringLiteral("<main><p>a</p></main><p>b</p>")) == QStringLiteral("<p>a</p>"),
          "webmarkdown: text outside main is not selected when main exists");
    // Name matching is on the whole tag name.
    const QString navLike = QStringLiteral("<navigation>x</navigation><p>B</p>");
    check(sel(navLike) == navLike, "webmarkdown: <navigation> is not <nav>");

    // ---- the rule that outranks the rest: no closer, nothing dropped ----
    const QString unclosedNav = QStringLiteral("<nav><a>Menu</a><p>Body</p>");
    check(sel(unclosedNav) == unclosedNav, "webmarkdown: an unclosed nav is kept, body after it intact");
    const QString unclosedMain = QStringLiteral("<main><p>A</p>");
    check(sel(unclosedMain) == unclosedMain, "webmarkdown: an unclosed main is not selected");
    const QString unclosedAside = QStringLiteral("<aside>x<p>B</p>");
    check(sel(unclosedAside) == unclosedAside, "webmarkdown: an unclosed aside is kept");
    const QString unclosedNested = QStringLiteral("<footer><footer>x</footer><p>B</p>");
    check(sel(unclosedNested) == QStringLiteral("<footer><p>B</p>"),
          "webmarkdown: an inner closer does not close the outer chrome - the outer stays, "
          "the balanced inner one is dropped, the body after is intact");
    // A closed nav before an unclosed one: the first is dropped, the second kept.
    check(sel(QStringLiteral("<nav>a</nav><nav>b<p>B</p>")) == QStringLiteral("<nav>b<p>B</p>"),
          "webmarkdown: one balanced chrome drops while a later unbalanced one is kept");

    // A blank selection falls back to the stripped document (an empty <main> shell).
    check(sel(QStringLiteral("<main></main><p>B</p>")) == QStringLiteral("<main></main><p>B</p>"),
          "webmarkdown: an empty main falls back to the whole document");
    check(sel(QStringLiteral("<main> </main><p>B</p>")) == QStringLiteral("<main> </main><p>B</p>"),
          "webmarkdown: a whitespace-only main falls back too");
    // Identity when there is nothing to do.
    const QString plain = QStringLiteral("<div><p>Hi</p></div>");
    check(sel(plain) == plain, "webmarkdown: no chrome and no main is byte-identical");
    check(sel(QString()).isEmpty(), "webmarkdown: empty input stays empty");

    // End to end: a realistic document with a long menu - the markdown carries the body and
    // the body's link, not the menu's.
    const QString page = QStringLiteral(
        "<html><head><title>T</title></head><body><header><h1>Guide</h1>"
        "<nav><a href=\"/a\">A</a><a href=\"/b\">B</a><a href=\"/c\">C</a></nav></header>"
        "<main><h2>Install</h2><p>Run <a href=\"/docs/install\">this</a>.</p>"
        "<aside>Related: other pages</aside></main><footer>© nobody</footer></body></html>");
    const QString out = md(sel(page));
    check(!out.contains(QStringLiteral("# Guide")),
          "webmarkdown: with a <main> present, the header outside it is not selected (the page title still comes from <title>)");
    check(out.contains(QStringLiteral("Install")), "webmarkdown: the body heading survives selection");
    check(out.contains(QStringLiteral("/docs/install")), "webmarkdown: the body link target survives");
    check(out.contains(QStringLiteral("Install")) && !out.contains(QStringLiteral("Related")),
          "webmarkdown: aside prose is gone");
    check(!out.contains(QStringLiteral("©")), "webmarkdown: footer prose is gone");
}

} // namespace

static QString convAt(const QString &html)
{
    return WebMarkdown::convert(html, QUrl(QStringLiteral("https://x.invalid/")));
}

// 收尾归一的围栏判定按 CommonMark（≥3 同字符、其后不得再含该字符、闭合须 ≥ 开围栏长度）：
// 行首内联代码 "``` ``x`` ```" 不是围栏；围栏内行尾空白不得被改、围栏外空行照常折叠。
void testFinishFenceGuard()
{
    const QString inlineCode = convAt(
        QString::fromUtf8("<p><code>``x``</code> then text</p><p>a</p>\n\n\n\n<p>b</p>"));
    check(inlineCode.contains(QStringLiteral("``x``")), "finish: inline code line kept verbatim");
    check(inlineCode.contains(QStringLiteral("a\n\nb")) && !inlineCode.contains(QStringLiteral("a\n\n\n\nb")),
          "finish: inline code line is not a fence, blank lines after it still collapse");
    const QString fenced = convAt(
        QString::fromUtf8("<pre><code>~~~\n```python\nprint(1)   \n~~~</code></pre><p>a</p>\n\n\n\n<p>b</p>"));
    check(fenced.contains(QStringLiteral("print(1)   \n")), "finish: trailing blanks inside a fence are untouched");
    check(fenced.contains(QStringLiteral("a\n\nb")) && !fenced.contains(QStringLiteral("a\n\n\n\nb")),
          "finish: blank lines after the fence still collapse (fence closed correctly)");
}

// 未闭合 <main> 配不上平衡子树时不得再去选别处平衡的 <article>（侧栏卡片）——正文丢了不可恢复
void testSelectContentUnclosedMain()
{
    const QString page = QString::fromUtf8(
        "<body><aside>menu</aside><article><h2>Related</h2>x</article>"
        "<main><p>REAL BODY A</p><p>REAL BODY B</p></body>");
    const QString selected = WebMarkdown::selectContent(page);
    check(selected.contains(QStringLiteral("REAL BODY A")) && selected.contains(QStringLiteral("REAL BODY B")),
          "selectContent: unclosed <main> falls back to the whole page (body not dropped)");
    check(!selected.contains(QStringLiteral("menu")), "selectContent: nav/aside still dropped on fallback");
    check(WebMarkdown::selectContent(QString::fromUtf8("<body><nav>n</nav><main><p>REAL</p></main><aside>x</aside></body>"))
              == QStringLiteral("<p>REAL</p>"),
          "selectContent: balanced <main> still selected");
    check(WebMarkdown::selectContent(QString::fromUtf8("<body><article><p>ART</p></article></body>"))
              == QStringLiteral("<p>ART</p>"),
          "selectContent: <article> still selected when no <main> opener exists");
}

int tst_webmarkdown()
{
    const int before = TestHarness::failCount();


    testScanTag();
    testFinishFenceGuard();
    testSelectContentUnclosedMain();
    testEscapeText();
    testHrefHelpers();
    testHeadingsAndParagraphs();
    testEmphasis();
    testLinksAndImages();
    testLists();
    testCode();
    testBlockquoteAndRules();
    testTables();
    testDefinitionsAndDetails();
    testSuppression();
    testRobustness();
    testSoftCap();
    testSelectContent();

    return TestHarness::failCount() - before;
}
