#ifndef WEBMARKDOWN_H
#define WEBMARKDOWN_H

// WebMarkdown.h - HTML -> Markdown conversion for web_fetch (pure judgment, zero IO).
//
// Why this exists next to WebRules::htmlToText: plain-text extraction throws away the two
// things a model actually needs from a documentation page - where a link points, and which
// lines are code. `<a href="/docs/x">see here</a>` becomes the word "see here", so the only
// way the model can follow it is to invent a URL. `<pre>` blocks lose their line structure
// the moment surrounding whitespace collapses. Markdown keeps both, costs a few percent more
// characters, and is the format the model is most fluent in. This follows opencode's webfetch
// tool, which defaults to exactly that (packages/core/src/tool/html-markdown.ts).
//
// Zero IO by construction, same discipline as WebRules.h / WebSearchRules.h: no QFile, no
// sockets, no QSettings. The only outside value is the base URL the caller already holds,
// used to resolve relative hrefs - string arithmetic on a value in hand, not a lookup.
// tst_webmarkdown pins the whole thing with no fixtures and no network.
//
// Deliberately NOT a line-for-line port of opencode's converter. Kept: the output shape
// (headings, links, fenced code, nested lists, blockquotes, GFM tables, inline emphasis) and
// the two load-bearing tricks -
//   - a chunk list instead of one growing string, so a block can be *reclaimed* after the
//     fact (an empty emphasis writes "**" then erases it; a table cell lifts the markdown
//     already produced inside it and re-emits it as one escaped line);
//   - pending markers (space / block break / indent / quote prefix) that only materialise
//     when the next visible glyph arrives, so trailing tags cannot leave a dangling "> " or
//     a paragraph break at EOF.
// Dropped: footnote collection, definition-list edge cases, byte-level caps. Those change
// nothing a model depends on and each would cost a test to hold.
//
// Designed failure mode: a converter that loses the tail of a page is worse than no
// converter. So output is bounded (AgentConst::kWebMarkdownSoftChars), every unbalanced
// construct degrades to "keep the text, drop the marker", and the caller (WebFetcher) falls
// back to WebRules::htmlToText when this hands back nothing for a non-empty document.

#include "AgentConstants.h"
#include "WebRules.h" // decodeEntities / collapseSpaces / clampToBudget: one entity table, one budget domain

#include <QChar>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <algorithm>

#include <initializer_list>

namespace WebMarkdown {

// ---------------------------------------------------------------------------
// Tag scanning with attributes
//
// WebRules::scanTag (used by htmlToText) reports the name only. Markdown needs
// href/src/alt/class/colspan, so this is the attribute-aware sibling. It is not folded into
// WebRules::scanTag on purpose: that one is pinned by tst_webrules for the text pipeline, and
// a second consumer changing its shape would take the working extractor with it.
// ---------------------------------------------------------------------------

struct Attribute
{
    QString name;
    QString value;   // entity-decoded at scan time: "&amp;" in an href is an ampersand
};

struct Tag
{
    QString name;              // lower-cased
    bool closing = false;
    bool selfClosing = false;
    QVector<Attribute> attrs;
    int end = 0;               // index just past '>'

    QString attr(const QString &key) const
    {
        for (const Attribute &a : attrs)
            if (a.name == key)
                return a.value;
        return QString();
    }
    bool has(const QString &key) const
    {
        for (const Attribute &a : attrs)
            if (a.name == key)
                return true;
        return false;
    }
};

inline bool isNameChar(QChar ch)
{
    const ushort u = ch.unicode();
    return (u >= u'a' && u <= u'z') || (u >= u'A' && u <= u'Z') || (u >= u'0' && u <= u'9')
        || ch == QLatin1Char('-') || ch == QLatin1Char('_') || ch == QLatin1Char(':');
}

// U+00A0 is deliberately NOT whitespace here: "&nbsp;" has already been decoded to it by
// WebRules::decodeEntities, and it is content ("1&nbsp;MB" must not become "1 MB").
inline bool isSpaceChar(QChar ch)
{
    const ushort u = ch.unicode();
    return u == 0x20 || u == 0x09 || u == 0x0A || u == 0x0D || u == 0x0C;
}

inline bool isAsciiLetter(QChar ch)
{
    return (ch.unicode() >= u'a' && ch.unicode() <= u'z')
        || (ch.unicode() >= u'A' && ch.unicode() <= u'Z');
}

// False when no '>' closes the tag before EOF; the caller then consumes the remainder, which
// is what a parser does with a truncated final tag.
inline bool scanTag(const QString &src, int start, Tag *out)
{
    const int n = src.size();
    int i = start + 1;
    Tag tag;
    if (i < n && src.at(i) == QLatin1Char('/')) {
        tag.closing = true;
        ++i;
    }
    const int nameStart = i;
    while (i < n && isNameChar(src.at(i)))
        ++i;
    if (i == nameStart)
        return false;
    tag.name = src.mid(nameStart, i - nameStart).toLower();

    while (i < n) {
        while (i < n && isSpaceChar(src.at(i)))
            ++i;
        if (i >= n)
            return false;
        const QChar ch = src.at(i);
        if (ch == QLatin1Char('>')) {
            tag.end = i + 1;
            *out = tag;
            return true;
        }
        if (ch == QLatin1Char('/')) {
            if (i + 1 < n && src.at(i + 1) == QLatin1Char('>')) {
                tag.selfClosing = true;
                tag.end = i + 2;
                *out = tag;
                return true;
            }
            ++i;                          // stray slash inside the tag
            continue;
        }
        Attribute attr;
        const int nameAt = i;
        while (i < n && !isSpaceChar(src.at(i)) && src.at(i) != QLatin1Char('=')
               && src.at(i) != QLatin1Char('>') && src.at(i) != QLatin1Char('/'))
            ++i;
        attr.name = src.mid(nameAt, i - nameAt).toLower();
        while (i < n && isSpaceChar(src.at(i)))
            ++i;
        if (i < n && src.at(i) == QLatin1Char('=')) {
            ++i;
            while (i < n && isSpaceChar(src.at(i)))
                ++i;
            if (i < n && (src.at(i) == QLatin1Char('"') || src.at(i) == QLatin1Char('\''))) {
                const QChar quote = src.at(i);
                ++i;
                const int valueAt = i;
                while (i < n && src.at(i) != quote)
                    ++i;
                attr.value = WebRules::decodeEntities(src.mid(valueAt, i - valueAt));
                if (i < n)
                    ++i;
            } else {
                const int valueAt = i;
                while (i < n && !isSpaceChar(src.at(i)) && src.at(i) != QLatin1Char('>'))
                    ++i;
                attr.value = WebRules::decodeEntities(src.mid(valueAt, i - valueAt));
            }
        }
        if (attr.name.isEmpty()) {
            ++i;                          // nothing consumed: step one char or spin forever
            continue;
        }
        tag.attrs.append(attr);
    }
    return false;
}

// ---------------------------------------------------------------------------
// Tag classification
// ---------------------------------------------------------------------------

inline bool nameIn(const QString &name, std::initializer_list<const char *> names)
{
    for (const char *one : names)
        if (name == QLatin1String(one))
            return true;
    return false;
}

// Children dropped whole. script/style are the two ways a page floods an answer with content
// nobody wrote as prose; head/title/meta/link are document plumbing; svg/math carry markup
// whose text nodes are diagram labels at best; textarea/select are form state, not reading.
inline bool isOmitted(const QString &name)
{
    return nameIn(name, { "script", "style", "noscript", "iframe", "object", "embed", "meta",
                          "link", "template", "svg", "head", "title", "textarea", "select",
                          "canvas", "video", "audio", "math" });
}

// ---------------------------------------------------------------------------
// Content selection (runs BEFORE the converter; the converter itself is unchanged)
// ---------------------------------------------------------------------------
//
// A documentation page spends its first few thousand characters on a sidebar and a menu,
// and the caller's character budget is cut after conversion - so the budget goes to the
// chrome and the body is what falls off. selectContent picks the part worth converting:
//   1. <nav>, <aside> and <footer> subtrees are dropped wherever they appear. These three
//      are never prose on any page that has them; <header> is deliberately KEPT because
//      an article's <h1> usually lives in it.
//   2. If <main> exists, only its subtrees are converted; else if <article> exists, only
//      theirs; else the whole (chrome-stripped) document.
//
// The one rule that outranks both: a subtree is only dropped or selected when its closing
// tag is actually found, nesting counted. An opener with no closer is left exactly as it
// is - "keep the noise" is recoverable, "lost the rest of the page" is not. That is also why
// nav/aside/footer do NOT simply join isOmitted(): that path suppresses by stack frame, and
// an unclosed frame there suppresses everything after it to EOF.
//
// A selection that comes back blank (an empty <main> shell on an SPA) falls back to the
// stripped document for the same reason: never hand the caller less than it had.

inline QString dropNames() { return QStringLiteral("nav aside footer"); }

// Subtree of the named element whose opener starts at `openAt`. contentStart = just past
// the open tag, closeAt = index of the "</name". False when no closer balances the opener.
inline bool subtreeRange(const QString &html, int openAt, const QString &name,
                         int *contentStart, int *closeAt)
{
    Tag tag;
    if (!scanTag(html, openAt, &tag))
        return false;
    if (tag.selfClosing) {
        *contentStart = tag.end;
        *closeAt = tag.end;
        return true;
    }
    int depth = 1;
    int pos = tag.end;
    while (true) {
        const int nextClose = WebRules::findCloseTag(html, pos, name);
        if (nextClose < 0)
            return false;
        const int nextOpen = WebRules::findOpenTag(html, pos, name);
        if (nextOpen >= 0 && nextOpen < nextClose) {
            ++depth;
            pos = WebRules::indexPastTagEnd(html, nextOpen);
            continue;
        }
        --depth;
        if (depth == 0) {
            *contentStart = tag.end;
            *closeAt = nextClose;
            return true;
        }
        pos = WebRules::indexPastTagEnd(html, nextClose);
    }
}

// Every balanced subtree of `names` removed; an unbalanced opener is kept as-is.
inline QString dropSubtrees(const QString &html, const QStringList &names)
{
    QVector<QPair<int, int>> drops;
    for (const QString &name : names) {
        int at = 0;
        while ((at = WebRules::findOpenTag(html, at, name)) >= 0) {
            int contentStart = 0;
            int closeAt = 0;
            if (subtreeRange(html, at, name, &contentStart, &closeAt)) {
                drops.append(qMakePair(at, WebRules::indexPastTagEnd(html, closeAt)));
                at = drops.last().second;
            } else {
                at = WebRules::indexPastTagEnd(html, at);   // no closer: keep it, move on
            }
        }
    }
    if (drops.isEmpty())
        return html;
    std::sort(drops.begin(), drops.end());
    QString out;
    out.reserve(html.size());
    int keepFrom = 0;
    for (const auto &range : drops) {
        if (range.first > keepFrom)
            out += html.mid(keepFrom, range.first - keepFrom);
        if (range.second > keepFrom)
            keepFrom = range.second;        // nested/overlapping ranges merge here
    }
    out += html.mid(keepFrom);
    return out;
}

// Inner content of every top-level balanced subtree of `name`, joined by a newline.
// `found` is false when there is none (the caller then tries the next candidate).
inline QString subtreesOf(const QString &html, const QString &name, bool *found)
{
    QString out;
    *found = false;
    int at = 0;
    while ((at = WebRules::findOpenTag(html, at, name)) >= 0) {
        int contentStart = 0;
        int closeAt = 0;
        if (!subtreeRange(html, at, name, &contentStart, &closeAt)) {
            at = WebRules::indexPastTagEnd(html, at);
            continue;
        }
        if (*found)
            out += QLatin1Char('\n');
        *found = true;
        out += html.mid(contentStart, closeAt - contentStart);
        at = WebRules::indexPastTagEnd(html, closeAt);
    }
    return out;
}

// The one entry point WebFetcher calls. Returns the HTML to hand to convert() /
// WebRules::htmlToText(). Identity when there is nothing to drop or select.
inline QString selectContent(const QString &html)
{
    const QString stripped = dropSubtrees(html, dropNames().split(QLatin1Char(' ')));
    bool found = false;
    QString selected = subtreesOf(stripped, QStringLiteral("main"), &found);
    if (!found) {
        // 未闭合的 <main> 配不上平衡子树：此时再去选别处平衡的 <article>（侧栏「相关文章」卡片）
        // 会把真正的正文整段丢掉——正文丢了不可恢复，与上方「配不上闭合就不丢不选」铁律同向。
        // 有 opener 却选不出即视为「不可安全选择」，整页回落，不尝试 article。
        static const QRegularExpression mainOpen(QStringLiteral("<main\\b"),
                                                 QRegularExpression::CaseInsensitiveOption);
        if (mainOpen.match(stripped).hasMatch())
            return stripped;
        selected = subtreesOf(stripped, QStringLiteral("article"), &found);
    }
    if (found && !selected.trimmed().isEmpty())
        return selected;
    return stripped;
}

// Never have children in HTML, so they must not occupy a stack frame: an unclosed <br> would
// otherwise swallow every close tag that follows it (closeTag pops down to the opener).
inline bool isVoid(const QString &name)
{
    return nameIn(name, { "area", "base", "br", "col", "command", "embed", "hr", "img",
                          "input", "keygen", "link", "meta", "param", "source", "track", "wbr" });
}

inline bool isParagraph(const QString &name)
{
    return nameIn(name, { "p", "div", "blockquote", "section", "article", "aside", "header",
                          "footer", "nav", "main", "figure", "figcaption", "form", "fieldset",
                          "address", "details", "dialog", "body", "html", "dl", "hgroup",
                          "center" });
}

inline int headingLevel(const QString &name)
{
    if (name.size() != 2 || name.at(0) != QLatin1Char('h'))
        return 0;
    const ushort u = name.at(1).unicode();
    return (u >= u'1' && u <= u'6') ? int(u - u'0') : 0;
}

inline QString emphasisMarker(const QString &name)
{
    if (name == QLatin1String("strong") || name == QLatin1String("b"))
        return QStringLiteral("**");
    if (name == QLatin1String("em") || name == QLatin1String("i"))
        return QStringLiteral("*");
    if (name == QLatin1String("del") || name == QLatin1String("s")
        || name == QLatin1String("strike"))
        return QStringLiteral("~~");
    return QString();
}

// Elements that add nothing of their own but must not glue words together.
inline bool isTransparent(const QString &name)
{
    return nameIn(name, { "span", "small", "big", "u", "ins", "mark", "kbd", "samp", "var",
                          "abbr", "cite", "dfn", "time", "label", "output", "data", "font",
                          "bdi", "bdo", "q", "ruby", "rt", "rp", "button" });
}

// ---------------------------------------------------------------------------
// Small pure helpers, each pinned by a test
// ---------------------------------------------------------------------------

// Markdown's active characters. Escaping is not decoration: a page that writes "see [1]"
// otherwise arrives as a link reference the model tries to resolve, and "10 * 3 = 30" opens
// emphasis that never closes. Backslash is escaped first so the escapes themselves survive a
// second pass. '>' is covered by the inline set, so the line-lead set must not repeat it.
inline QString escapeText(const QString &token, bool atLineStart)
{
    QString out;
    out.reserve(token.size() + 4);
    for (int i = 0; i < token.size(); ++i) {
        const QChar ch = token.at(i);
        const ushort u = ch.unicode();
        const bool special = u == u'\\' || u == u'`' || u == u'*' || u == u'_' || u == u'['
            || u == u']' || u == u'<' || u == u'>' || u == u'|' || u == u'~';
        const bool lineLead = atLineStart && i == 0
            && (u == u'#' || u == u'+' || u == u'-' || u == u'=');
        if (special || lineLead)
            out += QLatin1Char('\\');
        out += ch;
    }
    // "1. item" at the start of a line is an ordered list item, not the number one.
    if (atLineStart) {
        int digits = 0;
        while (digits < out.size() && out.at(digits).isDigit())
            ++digits;
        if (digits > 0 && digits < out.size() && out.at(digits) == QLatin1Char('.'))
            out.insert(digits, QLatin1Char('\\'));
    }
    return out;
}

// A link destination cannot contain raw spaces or unbalanced parentheses.
inline QString escapeDestination(const QString &href)
{
    QString out;
    out.reserve(href.size() + 8);
    for (const QChar ch : href) {
        if (ch == QLatin1Char('\\'))
            out += QLatin1String("\\\\");
        else if (ch == QLatin1Char('('))
            out += QLatin1String("\\(");
        else if (ch == QLatin1Char(')'))
            out += QLatin1String("\\)");
        else if (isSpaceChar(ch))
            out += QLatin1String("%20");
        else
            out += ch;
    }
    return out;
}

inline QString escapeTitle(const QString &title)
{
    QString out;
    for (const QChar ch : WebRules::collapseSpaces(title)) {
        if (ch == QLatin1Char('\\'))
            out += QLatin1String("\\\\");
        else if (ch == QLatin1Char('"'))
            out += QLatin1String("\\\"");
        else
            out += ch;
    }
    return out;
}

// A relative href is the one thing a text extractor cannot recover, and the whole reason the
// converter takes a base: "see here" plus a resolved URL is a followable web_fetch call,
// "see here" alone is a dead end. javascript:/data: degrade to their text - they are not
// fetchable and the scheme is noise. A bare "#frag" stays as written: it names a place in the
// page already being read, and rewriting it into an absolute URL would imply a second fetch.
inline QString resolveHref(const QString &href, const QUrl &base)
{
    const QString trimmed = href.trimmed();
    if (trimmed.isEmpty())
        return QString();
    const QString lower = trimmed.toLower();
    if (lower.startsWith(QLatin1String("javascript:")) || lower.startsWith(QLatin1String("data:")))
        return QString();
    if (trimmed.startsWith(QLatin1Char('#')))
        return trimmed;
    const QUrl parsed(trimmed, QUrl::TolerantMode);
    if (!parsed.scheme().isEmpty())
        return trimmed;
    if (!base.isValid() || base.isEmpty())
        return trimmed;
    const QUrl resolved = base.resolved(parsed);
    return resolved.isEmpty() ? trimmed : resolved.toString();
}

// "language-cpp" / "lang-cpp" / "hljs language-python" -> the bare token, or empty.
inline QString languageFromClass(const QString &classAttr)
{
    const QStringList tokens = classAttr.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        if (token.startsWith(QLatin1String("language-")))
            return token.mid(9);
        if (token.startsWith(QLatin1String("lang-")))
            return token.mid(5);
    }
    return QString();
}

// Longest run of `ch` in text: a fence must be one longer than anything inside it, or the
// code block closes early and the rest of the page leaks out as prose.
inline int longestRun(const QString &text, QChar ch)
{
    int best = 0;
    int run = 0;
    for (const QChar one : text) {
        run = (one == ch) ? run + 1 : 0;
        if (run > best)
            best = run;
    }
    return best;
}

// ---------------------------------------------------------------------------
// Frame: one open element's worth of state
// ---------------------------------------------------------------------------

struct Frame
{
    QString name;
    bool suppressed = false;      // omitted, hidden, or inside either

    QString href;                 // <a>
    QString linkTitle;
    int linkMark = -1;

    QString marker;               // emphasis / dt
    int markerMark = -1;
    int markerBlock = 0;

    QString codeText;             // <code> outside <pre>
    bool inlineCode = false;

    QString preText;              // <pre>
    QString preLang;
    bool pre = false;

    bool list = false;            // <ul>/<ol>
    bool ordered = false;
    int nextIndex = 1;
    bool item = false;            // <li>
    QString itemIndent;
    int itemMark = -1;            // chunk index of the bullet, so an empty item can erase it

    int quoteStart = 0;           // <blockquote>: depth to restore on close

    bool table = false;           // <table>
    QVector<QStringList> rows;
    QStringList row;
    bool tableFallback = false;
    QString caption;

    bool cell = false;            // <td>/<th>
    int cellMark = -1;
    bool captionFrame = false;
    int captionMark = -1;

    bool detailsOpen = false;
    bool summary = false;
};

// ---------------------------------------------------------------------------
// Writer
// ---------------------------------------------------------------------------

struct Writer
{
    QVector<QString> chunks;      // not one QString: blocks get reclaimed after the fact
    qsizetype chars = 0;
    bool bounded = false;         // soft cap hit: stop appending, keep what was written
    QChar last;                   // last written glyph (null before anything is written)
    int blockCount = 0;
    int quoteDepth = 0;
    bool pendingSpace = false;
    bool needsQuotePrefix = false;
    QString pendingIndent;
    QVector<Frame> stack;
    QUrl base;

    // ----- output primitives -------------------------------------------------

    // QChar overload: Qt6's QString(QChar) is explicit, so append(QLatin1Char('\n')) does not
    // compile without it. Written once here rather than turning every single-glyph call site
    // into QStringLiteral("\n").
    void append(QChar ch)
    {
        if (bounded)
            return;
        append(QString(1, ch));
    }

    void append(const QString &value)
    {
        if (value.isEmpty() || bounded)
            return;
        if (chars + value.size() > AgentConst::kWebMarkdownSoftChars) {
            const qsizetype room = AgentConst::kWebMarkdownSoftChars - chars;
            if (room > 0) {
                const QString tail = WebRules::clampToBudget(value, int(room));
                chunks.append(tail);
                chars += tail.size();
                last = tail.at(tail.size() - 1);
            }
            bounded = true;
            return;
        }
        chunks.append(value);
        chars += value.size();
        last = value.at(value.size() - 1);
    }

    int mark() const { return chunks.size(); }

    // Lift everything written since `from` out of the document. Table cells use it: the
    // markdown produced inside (links, emphasis, code) is kept, the block breaks are not.
    QString take(int from)
    {
        if (from < 0 || from >= chunks.size())
            return QString();
        QString value;
        for (int i = from; i < chunks.size(); ++i)
            value += chunks.at(i);
        chunks.resize(from);
        chars -= value.size();
        bounded = false;          // reclaiming frees room again
        last = QChar();
        for (int i = chunks.size() - 1; i >= 0; --i) {
            if (!chunks.at(i).isEmpty()) {
                last = chunks.at(i).at(chunks.at(i).size() - 1);
                break;
            }
        }
        return value;
    }

    void eraseFrom(int from)
    {
        if (from < 0 || from >= chunks.size())
            return;
        for (int i = from; i < chunks.size(); ++i)
            chars -= chunks.at(i).size();
        chunks.resize(from);
        last = QChar();
        for (int i = chunks.size() - 1; i >= 0; --i) {
            if (!chunks.at(i).isEmpty()) {
                last = chunks.at(i).at(chunks.at(i).size() - 1);
                break;
            }
        }
        bounded = false;
    }

    QString joined() const
    {
        QString out;
        out.reserve(int(chars));
        for (const QString &chunk : chunks)
            out += chunk;
        return out;
    }

    // A line marker was just emitted (or the document is at its start): the next glyph owns a
    // quote prefix and the enclosing list's indent.
    void resetLineMarkers()
    {
        needsQuotePrefix = quoteDepth > 0;
        pendingIndent = inCell() ? QString() : activeItemIndent();
    }

    // ----- stack queries -----------------------------------------------------

    bool suppressed() const
    {
        for (int i = stack.size() - 1; i >= 0; --i)
            if (stack.at(i).suppressed)
                return true;
        return false;
    }

    bool inPre() const
    {
        for (int i = stack.size() - 1; i >= 0; --i)
            if (stack.at(i).pre)
                return true;
        return false;
    }

    bool inInlineCode() const
    {
        for (int i = stack.size() - 1; i >= 0; --i)
            if (stack.at(i).inlineCode)
                return true;
        return false;
    }

    // Inside code, markup is bytes, not formatting: a syntax-highlight <span> must not inject
    // asterisks into a snippet.
    bool rawTextMode() const { return inPre() || inInlineCode(); }

    QString activeItemIndent() const
    {
        for (int i = stack.size() - 1; i >= 0; --i)
            if (stack.at(i).item)
                return stack.at(i).itemIndent;
        return QString();
    }

    Frame *activeTable()
    {
        for (int i = stack.size() - 1; i >= 0; --i)
            if (stack.at(i).table)
                return &stack[i];
        return nullptr;
    }

    bool inCell() const
    {
        for (int i = stack.size() - 1; i >= 0; --i)
            if (stack.at(i).cell || stack.at(i).captionFrame)
                return true;
        return false;
    }

    // A closed <details> hides its body but not its <summary> - the summary is the only part
    // of a collapsed section that carries information.
    bool hiddenByDetails(const QString &opening) const
    {
        for (int i = stack.size() - 1; i >= 0; --i) {
            const Frame &frame = stack.at(i);
            if (frame.summary)
                return false;
            if (frame.name == QLatin1String("details") && !frame.detailsOpen
                && opening != QLatin1String("summary"))
                return true;
        }
        return false;
    }

    // ----- pending markers ---------------------------------------------------

    void flushSpace()
    {
        if (!pendingSpace)
            return;
        pendingSpace = false;
        if (chunks.isEmpty())
            return;               // leading whitespace is never content
        if (last != QLatin1Char('\n') && last != QLatin1Char(' '))
            append(QStringLiteral(" "));
    }

    QString quotePrefix() const
    {
        const int depth = qMin(quoteDepth, 8);
        return QString(depth, QLatin1Char('>')) + QStringLiteral(" ");
    }

    void writePrefixes()
    {
        if (inCell())
            return;               // a cell is one line: prefixes would be folded away anyway
        if (needsQuotePrefix && quoteDepth > 0) {
            append(quotePrefix());
            needsQuotePrefix = false;
        }
        if (!pendingIndent.isEmpty()) {
            append(pendingIndent);
            pendingIndent.clear();
        }
    }

    void startBlock()
    {
        closeOpenLinks();
        pendingSpace = false;
        if (chunks.isEmpty())
            return;               // a document never opens with blank lines
        append(QStringLiteral("\n\n"));
        ++blockCount;
        resetLineMarkers();
    }

    // One newline, no blank line. List items use this instead of startBlock: a plain
    // <ul><li>a</li><li>b</li></ul> is a tight list in markdown, and writing a blank line
    // between every item turns it into a loose one (and costs budget on whitespace).
    // A block-level child inside the item still produces its own blank line, which is
    // exactly when a list *should* go loose.
    void softBreak()
    {
        closeOpenLinks();
        pendingSpace = false;
        if (chunks.isEmpty())
            return;
        if (last != QLatin1Char('\n'))
            append(QLatin1Char('\n'));
        resetLineMarkers();
    }

    // An <a> whose text ends at a block boundary must close there: writing "](" after the
    // blank line would attach the URL to the following paragraph.
    void closeOpenLinks()
    {
        for (int i = stack.size() - 1; i >= 0; --i) {
            if (stack[i].linkMark >= 0)
                finishLink(stack[i]);
        }
    }

    void finishLink(Frame &frame)
    {
        if (frame.linkMark < 0)
            return;
        // Snapshot the mark before clearing it: the emptiness test below compares against
        // it, and reading frame.linkMark after the reset made that test always false, so an
        // empty link shipped "[](url)" instead of nothing.
        const int mark = frame.linkMark;
        const QString destination = frame.href;
        frame.linkMark = -1;
        frame.href.clear();
        if (destination.isEmpty())
            return;
        // Empty link text: drop the bracket rather than ship a target with nothing to read.
        if (chunks.size() == mark + 1) {
            eraseFrom(mark);
            return;
        }
        QString tail = QStringLiteral("](") + escapeDestination(destination);
        if (!frame.linkTitle.isEmpty())
            tail += QStringLiteral(" \"%1\"").arg(escapeTitle(frame.linkTitle));
        tail += QLatin1Char(')');
        append(tail);
    }

    // ----- inline text -------------------------------------------------------

    void inlineGlyphs(const QString &decoded)
    {
        if (decoded.isEmpty())
            return;
        // A token is both the escaping unit and the thing that decides "am I at the start of
        // a line", so whitespace runs are split out rather than passed through.
        int i = 0;
        const int n = decoded.size();
        while (i < n) {
            int j = i;
            while (j < n && !isSpaceChar(decoded.at(j)))
                ++j;
            if (j > i) {
                const bool atLineStart = chunks.isEmpty() || last == QLatin1Char('\n');
                flushSpace();
                writePrefixes();
                append(escapeText(decoded.mid(i, j - i), atLineStart));
                i = j;
                continue;
            }
            while (j < n && isSpaceChar(decoded.at(j)))
                ++j;
            if (j > i && !chunks.isEmpty())
                pendingSpace = true;
            i = j;
        }
    }

    void inlineLiteral(const QString &value)   // already markdown: markers, fences, links
    {
        flushSpace();
        writePrefixes();
        append(value);
    }

    // ----- code --------------------------------------------------------------

    void writeFencedCode(const QString &text, const QString &lang)
    {
        QString body = text;
        while (body.endsWith(QLatin1Char('\n')))
            body.chop(1);
        // HTML drops the first newline immediately after <pre>, and every highlighter writes
        // one, so keeping it would open every code block with a blank line.
        if (body.startsWith(QLatin1Char('\n')))
            body.remove(0, 1);
        if (body.trimmed().isEmpty())
            return;
        const int tickRun = longestRun(body, QLatin1Char('`'));
        const int tildeRun = longestRun(body, QLatin1Char('~'));
        // Whichever fence character is rarer inside the payload wins, then one longer than
        // the longest run of it.
        const QChar fenceChar = (tickRun <= tildeRun) ? QLatin1Char('`') : QLatin1Char('~');
        const int fenceLen = qMax(3, ((fenceChar == QLatin1Char('`')) ? tickRun : tildeRun) + 1);
        const QString fence(fenceLen, fenceChar);
        startBlock();
        inlineLiteral(fence + cleanLangToken(lang) + QLatin1Char('\n'));
        const QStringList lines = body.split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size(); ++i) {
            writePrefixes();          // a fenced block inside a quote stays inside the quote
            append(lines.at(i));
            append(QLatin1Char('\n'));
        }
        resetLineMarkers();
        inlineLiteral(fence);
        startBlock();
    }

    // The language token comes from a class attribute, i.e. from page content: it must not be
    // able to break out of the fence line.
    static QString cleanLangToken(const QString &lang)
    {
        QString out;
        for (const QChar ch : lang) {
            const ushort u = ch.unicode();
            if (u == u'`' || u == u'~' || u == u'\n' || u == u'\r' || isSpaceChar(ch))
                break;
            out += ch;
            if (out.size() >= 32)
                break;
        }
        return out;
    }

    void writeInlineCode(const QString &text)
    {
        QString body = text;
        while (!body.isEmpty() && (body.endsWith(QLatin1Char('\n'))
                                   || body.endsWith(QLatin1Char(' '))))
            body.chop(1);
        while (!body.isEmpty() && (body.startsWith(QLatin1Char('\n'))
                                   || body.startsWith(QLatin1Char(' '))))
            body.remove(0, 1);
        if (body.isEmpty())
            return;
        const QString fence(longestRun(body, QLatin1Char('`')) + 1, QLatin1Char('`'));
        // Padding is required when the payload touches the fence with a backtick, or the two
        // merge into one longer fence and the code stops being code.
        const bool pad = body.startsWith(QLatin1Char('`')) || body.endsWith(QLatin1Char('`'));
        inlineLiteral(fence + (pad ? QStringLiteral(" ") : QString()) + body
                      + (pad ? QStringLiteral(" ") : QString()) + fence);
    }

    // ----- tables ------------------------------------------------------------

    void renderTable(Frame &frame)
    {
        const int width = frame.rows.isEmpty() ? 0 : frame.rows.first().size();
        bool rectangular = width > 0;
        for (const QStringList &row : frame.rows)
            if (row.size() != width)
                rectangular = false;
        startBlock();
        if (!frame.caption.isEmpty()) {
            inlineLiteral(frame.caption);
            startBlock();
        }
        if (frame.rows.isEmpty())
            return;
        if (!rectangular || frame.tableFallback) {
            // Ragged or spanned tables have no GFM equivalent. One line per row keeps a value
            // attached to its header instead of inventing empty cells to fill a grid.
            for (int i = 0; i < frame.rows.size(); ++i) {
                if (i > 0)
                    startBlock();
                inlineLiteral(frame.rows.at(i).join(QStringLiteral(" | ")));
            }
            startBlock();
            return;
        }
        inlineLiteral(QStringLiteral("| ") + frame.rows.first().join(QStringLiteral(" | "))
                      + QStringLiteral(" |\n"));
        resetLineMarkers();
        QStringList dashes;
        for (int i = 0; i < width; ++i)
            dashes << QStringLiteral("---");
        inlineLiteral(QStringLiteral("| ") + dashes.join(QStringLiteral(" | "))
                      + QStringLiteral(" |"));
        for (int i = 1; i < frame.rows.size(); ++i) {
            append(QLatin1Char('\n'));
            resetLineMarkers();
            inlineLiteral(QStringLiteral("| ") + frame.rows.at(i).join(QStringLiteral(" | "))
                          + QStringLiteral(" |"));
        }
        startBlock();
    }

    // A cell is one line: lift the markdown written inside it, flatten its breaks, and make
    // sure no bare pipe can end the cell early. escapeText already turned content pipes into
    // "\|"; unescaping first and re-escaping after makes the pass idempotent for anything
    // that came from a fence or a destination instead.
    QString foldCell(int from)
    {
        QString value = take(from);
        QString out;
        bool space = false;
        for (const QChar ch : value) {
            if (isSpaceChar(ch) || ch == QLatin1Char(0x00A0)) {
                if (!out.isEmpty())
                    space = true;
                continue;
            }
            if (space) {
                out += QLatin1Char(' ');
                space = false;
            }
            out += ch;
        }
        out.replace(QLatin1String("\\|"), QLatin1String("|"));
        out.replace(QLatin1Char('|'), QLatin1String("\\|"));
        pendingSpace = false;
        return out;
    }

    // ----- element open/close ------------------------------------------------

    // Elements a block-level opener is allowed to close implicitly. HTML lets </p>, </li>,
    // </td>, </tr>, </dt> and </dd> be omitted entirely, and real pages omit them constantly.
    // Skipping this is not cosmetic: "<ul><li>a<li>b" without an implied close makes the
    // second item a *child* of the first, so it comes out indented as a nested list.
    static bool isInlineFrame(const QString &name)
    {
        return !emphasisMarker(name).isEmpty()
            || nameIn(name, { "a", "code", "font", "span", "small", "b", "i", "em", "strong" });
    }

    // Nearest frame named in targets, stopping at a scope boundary (returns -1).
    int findNearest(const QString &name, std::initializer_list<const char *> targets,
                    std::initializer_list<const char *> stops) const
    {
        Q_UNUSED(name);
        for (int i = stack.size() - 1; i >= 0; --i) {
            const QString &n = stack.at(i).name;
            if (nameIn(n, targets))
                return i;
            if (nameIn(n, stops))
                return -1;
        }
        return -1;
    }

    // Same search, but only inline frames may be crossed: a block opener closes an open <p>
    // that wraps it, never one that contains it from further out.
    int findNearestInline(std::initializer_list<const char *> targets) const
    {
        for (int i = stack.size() - 1; i >= 0; --i) {
            const QString &n = stack.at(i).name;
            if (nameIn(n, targets))
                return i;
            if (!isInlineFrame(n))
                return -1;
        }
        return -1;
    }

    void closeDownTo(int index)
    {
        while (stack.size() > index) {
            closeElement(stack.last());
            stack.removeLast();
        }
    }

    void implyCloseBefore(const QString &name)
    {
        if (name == QLatin1String("li")) {
            const int at = findNearest(name, { "li" }, { "ul", "ol" });
            if (at >= 0)
                closeDownTo(at);
            return;
        }
        if (name == QLatin1String("td") || name == QLatin1String("th")) {
            const int at = findNearest(name, { "td", "th" }, { "tr", "table" });
            if (at >= 0)
                closeDownTo(at);
            return;
        }
        if (name == QLatin1String("tr")) {
            const int at = findNearest(name, { "tr" }, { "table" });
            if (at >= 0)
                closeDownTo(at);
            return;
        }
        if (nameIn(name, { "thead", "tbody", "tfoot" })) {
            const int at = findNearest(name, { "thead", "tbody", "tfoot", "tr", "td", "th" },
                                       { "table" });
            if (at >= 0)
                closeDownTo(at);
            return;
        }
        if (name == QLatin1String("dt") || name == QLatin1String("dd")) {
            const int at = findNearest(name, { "dt", "dd" }, { "dl" });
            if (at >= 0)
                closeDownTo(at);
            return;
        }
        // Any block-level opener ends an open <p> that only inline markup sits inside.
        const bool blockish = isParagraph(name) || headingLevel(name) > 0
            || nameIn(name, { "pre", "table", "blockquote", "ul", "ol", "li", "dl", "dt", "dd",
                              "hr", "br", "p", "caption" });
        if (!blockish)
            return;
        const int at = findNearestInline({ "p" });
        if (at >= 0)
            closeDownTo(at);
    }

    void openElement(const Tag &tag)
    {
        if (isVoid(tag.name)) {
            openVoid(tag);
            return;
        }
        implyCloseBefore(tag.name);
        Frame frame;
        frame.name = tag.name;
        frame.suppressed = isOmitted(tag.name) || tag.has(QLatin1String("hidden"))
            || tag.attr(QLatin1String("aria-hidden")).compare(QLatin1String("true"),
                                                             Qt::CaseInsensitive) == 0
            || hiddenByDetails(tag.name);
        const bool active = !frame.suppressed && !bounded;

        if (active) {
            const int level = headingLevel(tag.name);
            if (level > 0) {
                startBlock();
                inlineLiteral(QString(level, QLatin1Char('#')) + QLatin1Char(' '));
            } else if (frame.name == QLatin1String("details")) {
                // Must be tested before isParagraph: "details" is in that list, and letting the
                // paragraph branch win left detailsOpen permanently false, which suppressed the
                // body of every <details open> on the page.
                frame.detailsOpen = tag.has(QLatin1String("open"));
                startBlock();
            } else if (tag.name == QLatin1String("blockquote")) {
                // Must precede isParagraph: "blockquote" is in that list too, and letting the
                // paragraph branch win started every quote with no quoteDepth, so the whole
                // block came out as plain prose with its ">" markers missing.
                startBlock();
                frame.quoteStart = quoteDepth;
                ++quoteDepth;
                needsQuotePrefix = true;
            } else if (isParagraph(tag.name)) {
                startBlock();
            } else if (frame.name == QLatin1String("pre")) {
                frame.pre = true;
            } else if (frame.name == QLatin1String("code")) {
                // <pre><code class="language-x"> is the common shape: the language belongs to
                // the enclosing block, and a nested inline-code frame would emit a second
                // fence around the fenced block.
                const QString lang = languageFromClass(tag.attr(QLatin1String("class")));
                if (inPre()) {
                    if (!lang.isEmpty()) {
                        for (int i = stack.size() - 1; i >= 0; --i) {
                            if (stack[i].pre && stack[i].preLang.isEmpty()) {
                                stack[i].preLang = lang;
                                break;
                            }
                        }
                    }
                } else {
                    frame.inlineCode = true;
                }
            } else if (tag.name == QLatin1String("ul") || tag.name == QLatin1String("ol")) {
                startBlock();
                frame.list = true;
                frame.ordered = (tag.name == QLatin1String("ol"));
                bool ok = false;
                const int start = tag.attr(QLatin1String("start")).toInt(&ok);
                frame.nextIndex = ok ? start : 1;
            } else if (tag.name == QLatin1String("li")) {
                softBreak();
                frame.item = true;
                Frame *list = nullptr;
                for (int i = stack.size() - 1; i >= 0; --i) {
                    if (stack[i].list) { list = &stack[i]; break; }
                }
                QString parent = activeItemIndent();
                if (parent.size() > 24)
                    parent = parent.left(24);   // 8 levels of nesting is already unreadable
                const QString bullet = (list && list->ordered)
                    ? QString::number(list->nextIndex++) + QLatin1Char('.')
                    : QStringLiteral("-");
                const QString prefix = parent + bullet + QLatin1Char(' ');
                frame.itemIndent = QString(prefix.size(), QLatin1Char(' '));
                frame.itemMark = mark();
                inlineLiteral(prefix);
            } else if (tag.name == QLatin1String("a")) {
                closeOpenLinks();
                frame.href = resolveHref(tag.attr(QLatin1String("href")), base);
                frame.linkTitle = tag.attr(QLatin1String("title"));
                if (!frame.href.isEmpty()) {
                    flushSpace();
                    writePrefixes();
                    frame.linkMark = mark();
                    append(QLatin1Char('['));
                }
            } else if (tag.name == QLatin1String("table")) {
                startBlock();
                // A nested table has no markdown form: only the outermost one collects rows.
                frame.table = (activeTable() == nullptr);
            } else if (tag.name == QLatin1String("tr")) {
                Frame *table = activeTable();
                if (table && table->table)
                    table->row.clear();
            } else if (tag.name == QLatin1String("td") || tag.name == QLatin1String("th")) {
                frame.cell = true;
                frame.cellMark = mark();
                Frame *table = activeTable();
                if (table && table->table
                    && (tag.has(QLatin1String("colspan")) || tag.has(QLatin1String("rowspan"))))
                    table->tableFallback = true;
            } else if (tag.name == QLatin1String("caption")) {
                frame.captionFrame = true;
                frame.captionMark = mark();
            } else if (tag.name == QLatin1String("summary")) {
                frame.summary = true;
                startBlock();
            } else if (tag.name == QLatin1String("dt")) {
                startBlock();
                frame.marker = QStringLiteral("**");
                frame.markerMark = mark();
                frame.markerBlock = blockCount;
                inlineLiteral(frame.marker);
            } else if (tag.name == QLatin1String("dd")) {
                startBlock();
                inlineLiteral(QStringLiteral(": "));
            } else {
                const QString marker = emphasisMarker(tag.name);
                if (!marker.isEmpty()) {
                    flushSpace();
                    writePrefixes();
                    frame.marker = marker;
                    frame.markerMark = mark();
                    frame.markerBlock = blockCount;
                    append(marker);
                } else if (isTransparent(tag.name)) {
                    flushSpace();
                }
            }
        }
        stack.append(frame);
    }

    // Void elements carry state for exactly one tag and never get a close tag.
    void openVoid(const Tag &tag)
    {
        if (rawTextMode()) {
            if (tag.name == QLatin1String("br"))
                appendRawBreak();
            return;
        }
        if (suppressed() || bounded)
            return;
        if (tag.name == QLatin1String("br")) {
            pendingSpace = false;
            inlineLiteral(QStringLiteral("  \n"));   // GFM hard break
            resetLineMarkers();
            return;
        }
        if (tag.name == QLatin1String("hr")) {
            startBlock();
            inlineLiteral(QStringLiteral("---"));
            startBlock();
            return;
        }
        if (tag.name == QLatin1String("img")) {
            const QString src = resolveHref(tag.attr(QLatin1String("src")), base);
            if (src.isEmpty())
                return;
            QString alt;
            for (const QChar ch : tag.attr(QLatin1String("alt"))) {
                if (ch == QLatin1Char('[') || ch == QLatin1Char(']') || ch == QLatin1Char('\\'))
                    alt += QLatin1Char('\\');
                alt += ch;
            }
            inlineLiteral(QStringLiteral("![") + alt + QStringLiteral("](")
                          + escapeDestination(src) + QLatin1Char(')'));
        }
    }

    void appendRawBreak()
    {
        for (int i = stack.size() - 1; i >= 0; --i) {
            if (stack[i].pre) { stack[i].preText += QLatin1Char('\n'); return; }
            if (stack[i].inlineCode) { stack[i].codeText += QLatin1Char(' '); return; }
        }
    }

    // The language lives on the innermost open <pre>; an already-set one wins (the first
    // <code class> is the block's own, later ones are content of a nested sample).
    void capturePreLanguage(const Tag &tag)
    {
        const QString lang = languageFromClass(tag.attr(QLatin1String("class")));
        if (lang.isEmpty())
            return;
        for (int i = stack.size() - 1; i >= 0; --i) {
            if (stack[i].pre) {
                if (stack[i].preLang.isEmpty())
                    stack[i].preLang = lang;
                return;
            }
        }
    }

    void closeElement(Frame &frame)
    {
        if (frame.suppressed || bounded)
            return;
        if (frame.pre) {
            writeFencedCode(decodeRaw(frame.preText), frame.preLang);
            return;
        }
        if (frame.inlineCode) {
            writeInlineCode(decodeRaw(frame.codeText));
            return;
        }
        if (frame.cell || frame.captionFrame) {
            const QString value = foldCell(frame.cellMark >= 0 ? frame.cellMark
                                                               : frame.captionMark);
            Frame *table = activeTable();
            if (table && table->table) {
                if (frame.captionFrame)
                    table->caption = value;
                else
                    table->row.append(value);
            }
            return;
        }
        if (frame.name == QLatin1String("tr")) {
            Frame *table = activeTable();
            if (table && table->table && !table->row.isEmpty()) {
                table->rows.append(table->row);
                table->row.clear();
            }
            return;
        }
        if (frame.table) {
            renderTable(frame);
            return;
        }
        if (frame.linkMark >= 0) {
            finishLink(frame);
            return;
        }
        if (frame.item) {
            // An <li> that produced nothing (empty, or holding only suppressed children) loses
            // its bullet: "- " with no text is a list item that lies about having content.
            if (frame.itemMark >= 0 && chunks.size() == frame.itemMark + 1)
                eraseFrom(frame.itemMark);
            return;
        }
        if (!frame.marker.isEmpty()) {
            // Nothing visible between the markers (an empty <b></b>, or a heading whose only
            // child was a suppressed element) or a block break crossed them: markdown cannot
            // carry either, so the marker is dropped rather than left unbalanced.
            if (chunks.size() == frame.markerMark + 1)
                eraseFrom(frame.markerMark);
            else if (blockCount == frame.markerBlock)
                append(frame.marker);
            else
                chunks[frame.markerMark] = QString();
            return;
        }
        if (frame.name == QLatin1String("blockquote")) {
            quoteDepth = qMax(0, frame.quoteStart);
            startBlock();
            return;
        }
        const int level = headingLevel(frame.name);
        if (level > 0 || isParagraph(frame.name) || frame.list
            || frame.name == QLatin1String("summary")
            || frame.name == QLatin1String("dt") || frame.name == QLatin1String("dd"))
            startBlock();
        // An <li> closes with nothing: the next item's softBreak owns the separator, so the
        // last item of a list cannot leave a trailing blank line either.
    }

    // Raw text (code) is entity-decoded but never markdown-escaped: a snippet's asterisks are
    // the snippet's own.
    static QString decodeRaw(const QString &text)
    {
        QString out = WebRules::decodeEntities(text);
        out.remove(QLatin1Char('\r'));
        return out;
    }

    void closeTag(const QString &name)
    {
        // Close everything above the matching opener first: that is how an omitted </p>,
        // </li> or </td> still terminates the element it belongs to.
        for (int i = stack.size() - 1; i >= 0; --i) {
            if (stack.at(i).name != name)
                continue;
            for (int k = stack.size() - 1; k > i; --k) {
                closeElement(stack[k]);
                stack.removeAt(k);
            }
            closeElement(stack[i]);
            stack.removeAt(i);
            return;
        }
        // Stray close tag: ignored. Treating it as a block break would let a page insert
        // paragraph breaks by sending "</div>" on its own.
    }

    void run(const QString &html)
    {
        int i = 0;
        const int n = html.size();
        while (i < n) {
            const QChar ch = html.at(i);
            if (ch != QLatin1Char('<')) {
                int next = html.indexOf(QLatin1Char('<'), i);
                if (next < 0)
                    next = n;
                const QString text = WebRules::decodeEntities(html.mid(i, next - i));
                if (inPre()) {
                    for (int k = stack.size() - 1; k >= 0; --k)
                        if (stack[k].pre) { stack[k].preText += text; break; }
                } else if (inInlineCode()) {
                    for (int k = stack.size() - 1; k >= 0; --k)
                        if (stack[k].inlineCode) { stack[k].codeText += text; break; }
                } else if (!suppressed()) {
                    inlineGlyphs(text);
                }
                i = next;
                continue;
            }
            if (html.mid(i, 4) == QLatin1String("<!--")) {
                const int end = html.indexOf(QLatin1String("-->"), i + 4);
                i = (end < 0) ? n : end + 3;
                continue;
            }
            if (html.mid(i, 2) == QLatin1String("<!") || html.mid(i, 2) == QLatin1String("<?")) {
                const int gt = html.indexOf(QLatin1Char('>'), i);
                i = (gt < 0) ? n : gt + 1;
                continue;
            }
            const bool closing = (i + 1 < n) && (html.at(i + 1) == QLatin1Char('/'));
            const int nameAt = i + 1 + (closing ? 1 : 0);
            if (nameAt >= n || !isAsciiLetter(html.at(nameAt))) {
                // "a < b" is prose. Emit it escaped; dropping the glyph would edit the page.
                if (rawTextMode())
                    append(QLatin1Char('<'));
                else if (!suppressed())
                    inlineGlyphs(QStringLiteral("<"));
                ++i;
                continue;
            }
            Tag tag;
            if (!scanTag(html, i, &tag)) {
                i = n;               // truncated tag: nothing after it can be content
                continue;
            }
            if (rawTextMode()) {
                // Inside <pre>/<code> a tag is bytes of code, with three exceptions that are
                // real information: <br> is a line break, <code class="language-x"> names the
                // fence, and the closing tag of the code element itself must end the raw mode.
                // Swallowing that closer (which the first cut did) left inline <code> open for
                // the rest of the document and pulled whole paragraphs inside its backticks.
                if (tag.closing) {
                    if ((tag.name == QLatin1String("pre") && inPre())
                        || (tag.name == QLatin1String("code") && inInlineCode()))
                        closeTag(tag.name);
                } else if (tag.name == QLatin1String("br")) {
                    appendRawBreak();
                } else if (tag.name == QLatin1String("code")) {
                    capturePreLanguage(tag);
                }
                i = tag.end;
                continue;
            }
            if (tag.closing)
                closeTag(tag.name);
            else
                openElement(tag);
            i = tag.end;
        }
        // Unclosed openers at EOF close in innermost-first order, so a link or a table cell
        // that the page forgot to end still writes its tail.
        while (!stack.isEmpty()) {
            closeElement(stack.last());
            stack.removeLast();
        }
    }

    // ----- final normalisation ----------------------------------------------
    //
    // Two passes, and the split is the point. Pass one decides what each line IS (trailing
    // whitespace is noise, a two-space hard break from <br> is not, and inside a code fence
    // nothing at all may be touched - indentation and blank lines are the code). Pass two
    // collapses blank runs, which needs to look at the *next* non-empty line to know whether
    // the gap sits inside a blockquote.

    // Does this line belong to a blockquote? Tested by its leader only: "> b" is a quote line,
    // while a line made purely of ">" and spaces is the *blank* one inside it. Conflating the
    // two (the first cut required "only > and spaces") made every real quote line fail the
    // check, so the blank line between two quoted paragraphs lost its ">" and split the quote
    // into two separate ones.
    static bool isQuoteLine(const QString &line)
    {
        return !line.isEmpty() && line.at(0) == QLatin1Char('>');
    }

    QString finish()
    {
        const QStringList lines = joined().split(QLatin1Char('\n'));
        QVector<QString> cleaned(lines.size());
        QVector<bool> fenced(lines.size(), false);
        bool inFence = false;
        QChar fenceChar;
        int fenceLen = 0; // 开围栏长度：闭合须 ≥ 它（CommonMark）
        for (int i = 0; i < lines.size(); ++i) {
            const QString &raw = lines.at(i);
            // A fence inside a blockquote is written "> ```": skip the markers before
            // deciding what the line is.
            int stemAt = 0;
            while (stemAt < raw.size()
                   && (raw.at(stemAt) == QLatin1Char('>') || raw.at(stemAt) == QLatin1Char(' ')))
                ++stemAt;
            const QString stem = raw.mid(stemAt);
            // 围栏判定按 CommonMark：≥3 个同字符、其后**不得再含**该字符（行首内联代码
            // "``` ``x`` ```" 因此不算围栏）；闭合还须 ≥ 开围栏长度且其后仅空白（转换器把围栏
            // 加长到内容最长串+1，较短的同字符行在围栏内只是正文）。旧判定只看前三字符，
            // 围栏内外归一整体翻转（围栏内行尾空白被改、围栏外空行不再折叠）。
            int lead = 0;
            while (lead < stem.size() && stem.at(lead) == stem.at(0))
                ++lead;
            const bool fenceChars = !stem.isEmpty()
                                    && (stem.at(0) == QLatin1Char('`') || stem.at(0) == QLatin1Char('~'));
            const QString rest = stem.mid(lead);
            const bool fenceLine = fenceChars && lead >= 3 && !rest.contains(stem.at(0));
            if (inFence) {
                cleaned[i] = raw;
                fenced[i] = true;
                if (fenceLine && stem.at(0) == fenceChar && lead >= fenceLen && rest.trimmed().isEmpty())
                    inFence = false;
                continue;
            }
            if (fenceLine) {
                inFence = true;
                fenceChar = stem.at(0);
                fenceLen = lead;
                cleaned[i] = raw;
                fenced[i] = true;
                continue;
            }
            int end = raw.size();
            while (end > 0 && (raw.at(end - 1) == QLatin1Char(' ')
                               || raw.at(end - 1) == QLatin1Char('\t')))
                --end;
            // One trailing space is noise; two are the GFM hard break <br> asked for.
            cleaned[i] = (raw.size() - end >= 2) ? raw.left(end) + QStringLiteral("  ")
                                                 : raw.left(end);
        }

        QStringList out;
        int blanks = 0;
        for (int i = 0; i < cleaned.size(); ++i) {
            const QString &text = cleaned.at(i);
            if (fenced.at(i)) {
                blanks = 0;
                out.append(text);
                continue;
            }
            if (text.trimmed().isEmpty()) {
                ++blanks;
                // Runs of blank lines collapse to one, and a document never opens with one.
                if (blanks >= 2 || out.isEmpty())
                    continue;
                // A blank line inside a blockquote still needs its ">", or the quote splits
                // in two and the list or paragraph inside it restarts from scratch.
                out.append(quoteGap(out, cleaned, i) ? QStringLiteral(">") : QString());
                continue;
            }
            blanks = 0;
            out.append(text);
        }
        return out.join(QLatin1Char('\n')).trimmed();
    }

    static bool quoteGap(const QStringList &out, const QVector<QString> &cleaned, int at)
    {
        if (out.isEmpty() || !isQuoteLine(out.last()))
            return false;
        for (int i = at + 1; i < cleaned.size(); ++i) {
            if (cleaned.at(i).trimmed().isEmpty())
                continue;
            return isQuoteLine(cleaned.at(i));
        }
        return false;
    }
};

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

// `base` is the URL that was actually fetched (after every redirect), so a relative link
// resolves against the document that contains it rather than against what the caller typed.
// Empty result means "nothing readable was produced" - the caller decides whether that is an
// empty page or a converter miss, and WebFetcher falls back to WebRules::htmlToText.
inline QString convert(const QString &html, const QUrl &base)
{
    if (html.trimmed().isEmpty())
        return QString();
    Writer writer;
    writer.base = base;
    writer.run(html);
    return writer.finish();
}

} // namespace WebMarkdown

#endif // WEBMARKDOWN_H
