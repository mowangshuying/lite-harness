// tst_webencoding.cpp - direct tests for src/WebEncoding.h (web_fetch body decoding batch).
//
// Why this suite exists: for its whole life web_fetch decoded every body as UTF-8, which
// turned each GBK / Big5 / Shift-JIS page into a wall of U+FFFD. This header is the fix,
// and the rule it implements has two halves that must BOTH hold or the fix is a regression:
//   - a DECLARED charset is honoured (BOM > Content-Type > <meta charset> > UTF-8), so the
//     legacy pages read;
//   - a declaration the bytes disagree with is NOT trusted (strict transcode first; lenient
//     only for a few stray bytes), so "the server lied" decodes exactly as badly as before
//     and never worse.
//
// The transcoder is called for real. MultiByteToWideChar is a deterministic kernel32 call
// with no side effects, so the vectors below are byte-level facts about this OS's tables:
// the assertion for "中文" in GBK is literally D6 D0 CE C4 -> U+4E2D U+6587.
//
// Zero fixture: nothing here depends on LITE_TEST_TMPROOT and no network request is made.

#include "TestHarness.h"

#include "WebEncoding.h"

#include <QByteArray>
#include <QChar>
#include <QString>

namespace {

using TestHarness::check;
using WebEncoding::Bom;
using WebEncoding::Kind;

// Bytes for "中文" (U+4E2D U+6587) in several encodings - the same two characters in every
// vector, so a wrong code page shows up as a wrong string rather than as a different word.
QByteArray gbk(const char *s)
{
    return QByteArray(s);
}

void testBom()
{
    check(WebEncoding::bomOf(QByteArray("\xEF\xBB\xBF", 3)) == Bom::Utf8,
          "webencoding: UTF-8 mark recognised");
    check(WebEncoding::bomOf(QByteArray("\xFF\xFE", 2)) == Bom::Utf16Le,
          "webencoding: UTF-16LE mark recognised");
    check(WebEncoding::bomOf(QByteArray("\xFE\xFF", 2)) == Bom::Utf16Be,
          "webencoding: UTF-16BE mark recognised");
    check(WebEncoding::bomOf(QByteArray("<html>")) == Bom::None,
          "webencoding: no mark on plain ASCII");
    check(WebEncoding::bomOf(QByteArray("\xEF\xBB", 2)) == Bom::None,
          "webencoding: a truncated UTF-8 mark is no mark");
    check(WebEncoding::bomOf(QByteArray()) == Bom::None, "webencoding: empty input has no mark");
}

void testDecodeUtf16()
{
    check(WebEncoding::decodeUtf16(QByteArray("\x41\x00\x42\x00", 4), false)
              == QStringLiteral("AB"),
          "webencoding: UTF-16LE bytes decode");
    check(WebEncoding::decodeUtf16(QByteArray("\x00\x41\x00\x42", 4), true)
              == QStringLiteral("AB"),
          "webencoding: UTF-16BE bytes decode with byte swap");
    check(WebEncoding::decodeUtf16(QByteArray("\x41\x00\x42\x00\x43", 5), false)
              == QStringLiteral("AB"),
          "webencoding: an odd trailing byte is not a code unit and is dropped");
    const QString pair = WebEncoding::decodeUtf16(QByteArray("\x3D\xD8\x00\xDE", 4), false);
    check(pair.size() == 2 && pair.at(0).unicode() == 0xD83D && pair.at(1).unicode() == 0xDE00,
          "webencoding: a surrogate pair survives as its two halves");
}

void testCharsetFromContentType()
{
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/html; charset=GBK"))
              == QStringLiteral("gbk"),
          "webencoding: unquoted charset extracted and lower-cased");
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/html; charset=\"Big5\""))
              == QStringLiteral("big5"),
          "webencoding: double-quoted charset unquoted");
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/html;charset='shift_jis'"))
              == QStringLiteral("shift_jis"),
          "webencoding: single-quoted, no space after the semicolon");
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/html; CHARSET = gbk"))
              == QStringLiteral("gbk"),
          "webencoding: spaces around '=' tolerated, keyword case-insensitive");
    check(WebEncoding::charsetFromContentType(QStringLiteral("application/json; charset=UTF-8; x=1"))
              == QStringLiteral("utf-8"),
          "webencoding: value ends at the next parameter");
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/plain")).isEmpty(),
          "webencoding: no charset means no declaration");
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/html; charsetiso")).isEmpty(),
          "webencoding: a keyword with no '=' is not a declaration");
    check(WebEncoding::charsetFromContentType(QStringLiteral("text/html; charset=utf-8; charset=gbk"))
              == QStringLiteral("utf-8"),
          "webencoding: the first declaration wins");
    check(WebEncoding::charsetFromContentType(QString()).isEmpty(),
          "webencoding: an empty content type declares nothing");
}

void testCharsetFromHtmlHead()
{
    check(WebEncoding::charsetFromHtmlHead(QByteArray("<html><head><meta charset=\"gbk\">"))
              == QStringLiteral("gbk"),
          "webencoding: HTML5 meta charset");
    check(WebEncoding::charsetFromHtmlHead(
              QByteArray("<meta http-equiv=\"Content-Type\" content=\"text/html; charset=gb2312\">"))
              == QStringLiteral("gb2312"),
          "webencoding: legacy http-equiv form");
    check(WebEncoding::charsetFromHtmlHead(QByteArray("<HEAD><META CHARSET='Big5'></HEAD>"))
              == QStringLiteral("big5"),
          "webencoding: tag and keyword case-insensitive, single quotes accepted");
    check(WebEncoding::charsetFromHtmlHead(QByteArray("<meta name=\"viewport\" content=\"w=1\">"))
              .isEmpty(),
          "webencoding: a meta without charset declares nothing");
    check(WebEncoding::charsetFromHtmlHead(QByteArray("charset=gbk")).isEmpty(),
          "webencoding: bare text is not a meta declaration");
    check(WebEncoding::charsetFromHtmlHead(QByteArray()).isEmpty(),
          "webencoding: empty head declares nothing");

    // The scan window equals the content sniffer's: a meta past it is page prose, not a
    // declaration (a tutorial whose body shows "<meta charset=gbk>" must not be decoded as GBK).
    QByteArray far = QByteArray(AgentConst::kWebSniffBytes, ' ');
    far += "<meta charset=gbk>";
    check(WebEncoding::charsetFromHtmlHead(far.left(AgentConst::kWebSniffBytes)).isEmpty(),
          "webencoding: a meta beyond the sniff window is not a declaration");
}

void testCodePages()
{
    check(WebEncoding::codePageFor(QStringLiteral("gbk")) == 936, "webencoding: gbk -> 936");
    check(WebEncoding::codePageFor(QStringLiteral("gb2312")) == 936, "webencoding: gb2312 -> 936");
    check(WebEncoding::codePageFor(QStringLiteral("gb18030")) == 54936, "webencoding: gb18030");
    check(WebEncoding::codePageFor(QStringLiteral("big5")) == 950, "webencoding: big5 -> 950");
    check(WebEncoding::codePageFor(QStringLiteral("shift_jis")) == 932, "webencoding: sjis -> 932");
    check(WebEncoding::codePageFor(QStringLiteral("windows-31j")) == 932, "webencoding: windows-31j");
    check(WebEncoding::codePageFor(QStringLiteral("euc-kr")) == 949, "webencoding: euc-kr -> 949");
    check(WebEncoding::codePageFor(QStringLiteral("euc-jp")) == 51932, "webencoding: euc-jp -> 51932");
    check(WebEncoding::codePageFor(QStringLiteral("iso-8859-1")) == 28591, "webencoding: latin1");
    check(WebEncoding::codePageFor(QStringLiteral("latin1")) == 28591, "webencoding: latin1 alias");
    check(WebEncoding::codePageFor(QStringLiteral("windows-1252")) == 1252, "webencoding: cp1252");
    check(WebEncoding::codePageFor(QStringLiteral("iso-8859-5")) == 28595,
          "webencoding: iso-8859-N family resolves generically");
    check(WebEncoding::codePageFor(QStringLiteral("iso-8859-99")) == 0,
          "webencoding: iso-8859-N beyond 16 is unknown");
    check(WebEncoding::codePageFor(QStringLiteral("cp1251")) == 1251, "webencoding: cp125N family");
    check(WebEncoding::codePageFor(QStringLiteral("klingon")) == 0, "webencoding: unknown -> 0");

    // resolve(): the kind, not just the number.
    check(WebEncoding::resolve(QString()).kind == Kind::Utf8, "webencoding: undeclared -> UTF-8");
    check(WebEncoding::resolve(QStringLiteral("utf-8")).kind == Kind::Utf8, "webencoding: utf-8");
    check(WebEncoding::resolve(QStringLiteral("ascii")).kind == Kind::Utf8, "webencoding: ascii is UTF-8");
    check(WebEncoding::resolve(QStringLiteral("klingon")).kind == Kind::Utf8,
          "webencoding: an unknown name falls to UTF-8, never an error");
    check(WebEncoding::resolve(QStringLiteral("utf-16be")).kind == Kind::Utf16Be, "webencoding: utf-16be");
    check(WebEncoding::resolve(QStringLiteral("utf-16")).kind == Kind::Utf16Le,
          "webencoding: bare utf-16 is little-endian without a mark");
    const WebEncoding::Resolved gbkPlan = WebEncoding::resolve(QStringLiteral("gbk"));
    check(gbkPlan.kind == Kind::CodePage && gbkPlan.codePage == 936,
          "webencoding: gbk resolves to code page 936 (names arrive lower-cased from extraction)");
    check(WebEncoding::resolve(QStringLiteral("GBK")).kind == Kind::Utf8,
          "webencoding: resolve() itself does not fold case - the extraction step owns that");
}

// The two halves of the contract, each against real bytes.
void testTranscode()
{
    QString out;
    check(WebEncoding::transcode(936, gbk("\xD6\xD0\xCE\xC4"), &out) && out == QStringLiteral("中文"),
          "webencoding: GBK D6D0 CEC4 -> 中文");
    check(WebEncoding::transcode(950, gbk("\xA4\xA4\xA4\xE5"), &out) && out == QStringLiteral("中文"),
          "webencoding: Big5 A4A4 A4E5 -> 中文");
    check(WebEncoding::transcode(932, gbk("\x93\xFA\x96\x7B\x8C\xEA"), &out)
              && out == QStringLiteral("日本語"),
          "webencoding: Shift-JIS 93FA 967B 8CEA -> 日本語");
    check(WebEncoding::transcode(949, gbk("\xC7\xD1\xB1\xB9\xBE\xEE"), &out)
              && out == QStringLiteral("한국어"),
          "webencoding: EUC-KR C7D1 B1B9 BEEE -> 한국어");
    check(WebEncoding::transcode(28591, gbk("\xE9"), &out) && out == QStringLiteral("é"),
          "webencoding: Latin-1 E9 -> é");
    check(WebEncoding::transcode(1252, gbk("\x80"), &out) && out == QStringLiteral("€"),
          "webencoding: cp1252 80 -> €");
    check(WebEncoding::transcode(936, QByteArray(), &out) && out.isEmpty(),
          "webencoding: empty input is an empty success, not a failure");

    // All invalid: strict refuses, lenient yields private-use filler, the ratio rule refuses,
    // the caller decodes as UTF-8 - the pre-fix outcome, not a page of U+F8F5.
    check(!WebEncoding::transcode(936, gbk("\xFF\xFF\xFF\xFF"), &out),
          "webencoding: a body that is entirely invalid under its charset is refused");
    check(!WebEncoding::transcode(932, gbk("\xFF\xFF\xFF\xFF"), &out),
          "webencoding: same on 932");
    // A stray lead byte at the END of an otherwise clean page: strict refuses, lenient yields
    // one damaged unit, the rest of the text survives around it. (A stray byte in the middle
    // is not a probe of this rule: GBK happily pairs 0xFF with the ASCII letter after it.)
    check(WebEncoding::transcode(936, gbk("\xD6\xD0" "abcdef" "\xFF"), &out)
              && out.contains(QStringLiteral("中")) && out.contains(QStringLiteral("abcdef")),
          "webencoding: one stray byte does not cost the page");
    // Boundary, measured: 中 abcdef ? is 8 units with 1 damaged - exactly one in eight is
    // accepted (the rule is damaged*8 > length).
    QByteArray eight = gbk("\xD6\xD0" "abcdef" "\xFF");
    check(WebEncoding::transcode(936, eight, &out), "webencoding: 1 of 8 damaged units accepted");
    // One in four is over the line: the same stray byte on a shorter page is refused.
    check(!WebEncoding::transcode(936, gbk("\xD6\xD0" "ab" "\xFF"), &out),
          "webencoding: 1 of 4 damaged units refused (over one in eight)");
}

// The priority chain end to end.
void testDecodePriority()
{
    // BOM outranks a declaration.
    check(WebEncoding::decode(QByteArray("\xEF\xBB\xBF" "abc", 6), QStringLiteral("text/html; charset=gbk"))
              == QStringLiteral("abc"),
          "webencoding: UTF-8 mark beats a GBK declaration");
    check(WebEncoding::decode(QByteArray("\xFF\xFE\x41\x00\x42\x00", 6), QStringLiteral("text/html; charset=utf-8"))
              == QStringLiteral("AB"),
          "webencoding: UTF-16LE mark beats a UTF-8 declaration");
    check(WebEncoding::decode(QByteArray("\xFE\xFF\x00\x41\x00\x42", 6), QString()) == QStringLiteral("AB"),
          "webencoding: UTF-16BE mark with no declaration at all");
    // An odd remainder after a UTF-16 mark is not UTF-16: fall through to the declaration
    // path and then to UTF-8. This is the byte sequence tst_webrules pins as "invalid UTF-8
    // still yields text"; it must keep meaning that.
    check(WebEncoding::decode(QByteArray("\xFF\xFE" "abc", 5), QString()).contains(QStringLiteral("abc")),
          "webencoding: mark followed by an odd number of bytes is not UTF-16");

    // Content-Type beats <meta>.
    const QByteArray gbkBytes = gbk("\xD6\xD0\xCE\xC4");
    const QByteArray gbkBody = QByteArray("<html><head><meta charset=\"big5\"></head><body>")
                               + gbkBytes + "</body></html>";
    const auto headBefore = [&gbkBytes](const QByteArray &body) {
        return QString::fromLatin1(body.left(body.indexOf(gbkBytes)));
    };
    check(WebEncoding::decode(gbkBody, QStringLiteral("text/html; charset=gbk"))
              == headBefore(gbkBody) + QStringLiteral("中文") + QStringLiteral("</body></html>"),
          "webencoding: the HTTP declaration wins over a contradicting meta");
    // <meta> is used when the HTTP header is silent.
    const QByteArray metaBody = QByteArray("<html><head><meta charset=\"gbk\"></head><body>")
                                + gbkBytes + "</body></html>";
    check(WebEncoding::decode(metaBody, QStringLiteral("text/html"))
              == headBefore(metaBody) + QStringLiteral("中文") + QStringLiteral("</body></html>"),
          "webencoding: a meta declaration is honoured when the header has no charset");
    // No declaration, unknown declaration: UTF-8, as before.
    check(WebEncoding::decode(QByteArray("中文", 6), QStringLiteral("text/html")) == QStringLiteral("中文"),
          "webencoding: undeclared body is UTF-8");
    check(WebEncoding::decode(QByteArray("中文", 6), QStringLiteral("text/html; charset=klingon"))
              == QStringLiteral("中文"),
          "webencoding: an unknown charset name means UTF-8, not an error");
    check(WebEncoding::decode(QByteArray(), QStringLiteral("text/html; charset=gbk")).isEmpty(),
          "webencoding: empty body decodes empty");
    // Declared UTF-16 without a mark.
    check(WebEncoding::decode(QByteArray("\x41\x00\x42\x00", 4), QStringLiteral("text/html; charset=utf-16le"))
              == QStringLiteral("AB"),
          "webencoding: declared utf-16le without a mark");
    // A declaration the bytes refute: eight unmappable bytes labelled GBK - and NOT starting
    // with FF FE / FE FF, which would be a mark and take the BOM path instead.
    const QByteArray refuted("\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 8);
    check(WebEncoding::decode(refuted, QStringLiteral("text/html; charset=gbk")).contains(QChar(0xFFFD)),
          "webencoding: a refuted declaration decodes as UTF-8 (replacement characters, no private-use filler)");
    check(!WebEncoding::decode(refuted, QStringLiteral("text/html; charset=gbk")).contains(QChar(0xF8F5)),
          "webencoding: private-use filler never reaches the model");
}

} // namespace

// meta charset 只认两种合法形态：`<meta charset=…>` 与 http-equiv=Content-Type；
// name/keywords/description 等属性值里的 `charset=` 是散文，不是声明（曾致整页静默乱码）
void testCharsetFromHtmlHeadProse()
{
    check(WebEncoding::charsetFromHtmlHead(QByteArray(
              "<head><meta name=\"description\" content=\"learn charset=iso-8859-1 basics\">"
              "<meta charset=\"utf-8\"></head>")) == QStringLiteral("utf-8"),
          "charsetFromHtmlHead: prose 'charset=' in another attribute is not a declaration");
    check(WebEncoding::charsetFromHtmlHead(QByteArray("<meta name=\"keywords\" content=\"charset=latin1\">")).isEmpty(),
          "charsetFromHtmlHead: keywords prose yields no declaration");
    check(WebEncoding::charsetFromHtmlHead(
              QByteArray("<meta http-equiv=\"Content-Type\" content=\"text/html; charset=gbk\">"))
              == QStringLiteral("gbk"),
          "charsetFromHtmlHead: http-equiv form still parsed");
    check(WebEncoding::charsetFromHtmlHead(QByteArray("<meta charset=\"Shift_JIS\">")) == QStringLiteral("shift_jis"),
          "charsetFromHtmlHead: bare charset form still parsed");
    check(WebEncoding::charsetFromHtmlHead(
              QByteArray("<META HTTP-EQUIV='content-type' content='text/html;charset=big5'>")) == QStringLiteral("big5"),
          "charsetFromHtmlHead: single-quoted http-equiv form parsed");
}

int tst_webencoding()
{
    const int before = TestHarness::failCount();

    testBom();
    testDecodeUtf16();
    testCharsetFromContentType();
    testCharsetFromHtmlHead();
    testCharsetFromHtmlHeadProse();
    testCodePages();
    testTranscode();
    testDecodePriority();

    return TestHarness::failCount() - before;
}
