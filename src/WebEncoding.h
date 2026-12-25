#ifndef WEBENCODING_H
#define WEBENCODING_H

// WebEncoding.h - body bytes -> QString by DECLARED charset (web_fetch network batch).
//
// Why this exists: WebRules::decodeBody assumed UTF-8 because it dominates the web, and
// because Qt 6 moved the legacy-codec table into Qt5Compat, which no target here links. The
// cost was a whole class of pages arriving as replacement characters - GBK / Big5 /
// Shift-JIS are still what a large share of Chinese, Taiwanese and Japanese government,
// forum and documentation sites serve. Guessing a code page from the bytes stays refused
// (it fabricates plausible text a page never said). What this header does instead is obey
// a DECLARATION, in the order a browser does:
//
//     BOM  >  HTTP Content-Type charset  >  <meta charset> in the first kWebSniffBytes  >  UTF-8
//
// and trusts the declaration only as far as the bytes agree with it: the transcode runs
// strict first (MB_ERR_INVALID_CHARS), and when that fails it falls back to lenient ONLY
// if the damage is a few stray bytes - a page that is mostly garbage under its declared
// charset is decoded as UTF-8 instead, exactly as before. "The server lied" is then no
// worse than it was; "the server told the truth" is now readable.
//
// The transcoder is Win32 MultiByteToWideChar (kernel32, linked by default), not Qt5Compat:
// zero new dependencies, and the DBCS tables are the same ones the rest of Windows uses.
// <windows.h> must come first: <Stringapiset.h> alone drags in winnls.h -> winnt.h, whose
// "No Target Architecture" check needs the _AMD64_/_X86_ macros that only Windows.h derives
// from _M_AMD64/_M_IX86 (measured: the lean include chain fails to compile). WIN32_LEAN_AND_MEAN
// keeps the Win32 surface small and NOMINMAX keeps min/max from colliding with Qt and the
// STL - the same pair Qt's own qt_windows.h sets. Nothing here leaks interface/emit macros
// into the QtCore-only test target beyond what those two guards already prevent. It is a
// deterministic, side-effect-free system call (same nature as QChar::isHighSurrogate), which
// is why the tests call it for real rather than through an injected stub.
//
// Zero IO by construction: no QFile, no sockets, no QSettings. tst_webencoding pins it.

#include "AgentConstants.h" // kWebSniffBytes: the meta scan window equals the sniff window

#include <QByteArray>
#include <QChar>
#include <QRegularExpression>
#include <QString>
#include <QVector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // architecture macros for winnt.h; must precede Stringapiset.h
#include <Stringapiset.h>

// windef.h still defines `far` and `near` as empty macros, and they eat any identifier of
// that name (measured: a local `QByteArray far = ...` in the test failed to compile). No Qt
// or STL code needs them; undefining here protects every TU that includes this header.
#undef far
#undef near

namespace WebEncoding {

// ---------------------------------------------------------------------------
// Byte order mark
// ---------------------------------------------------------------------------

enum class Bom
{
    None,
    Utf8,
    Utf16Le,
    Utf16Be
};

// Compared byte by byte rather than with QByteArrayLiteral("\xEF\xBB\xBF"): a hex escape
// before a hex-looking character silently merges ("\xBB" "BF" would be one value).
inline Bom bomOf(const QByteArray &bytes)
{
    const int n = bytes.size();
    const auto at = [&bytes](int i) -> unsigned char {
        return static_cast<unsigned char>(bytes.at(i));
    };
    if (n >= 3 && at(0) == 0xEF && at(1) == 0xBB && at(2) == 0xBF)
        return Bom::Utf8;
    if (n >= 2 && at(0) == 0xFF && at(1) == 0xFE)
        return Bom::Utf16Le;
    if (n >= 2 && at(0) == 0xFE && at(1) == 0xFF)
        return Bom::Utf16Be;
    return Bom::None;
}

// UTF-16 code units -> QString, one QChar per unit, surrogate pairs left as the pair of
// halves they already are (that IS a QString's representation). An odd trailing byte is
// dropped: it is not a code unit. Byte-swapping by hand because QtCore has no
// big-endian UTF-16 entry point and Qt6::Core is all the test target links.
inline QString decodeUtf16(const QByteArray &bytes, bool bigEndian)
{
    const int units = bytes.size() / 2;
    QString out;
    out.resize(units);
    const unsigned char *p = reinterpret_cast<const unsigned char *>(bytes.constData());
    for (int i = 0; i < units; ++i) {
        const ushort unit = bigEndian ? static_cast<ushort>((p[2 * i] << 8) | p[2 * i + 1])
                                      : static_cast<ushort>((p[2 * i + 1] << 8) | p[2 * i]);
        out[i] = QChar(unit);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Declaration extraction
// ---------------------------------------------------------------------------

// "text/html; charset=GBK" / "text/html;charset=\"big5\"" / "text/plain" -> "gbk" / "big5" /
// empty. Lower-cased and unquoted; a value with no '=' is not a declaration.
inline QString charsetFromContentType(const QString &contentType)
{
    int at = contentType.indexOf(QStringLiteral("charset"), 0, Qt::CaseInsensitive);
    while (at >= 0) {
        int i = at + 7;
        while (i < contentType.size() && contentType.at(i).isSpace())
            ++i;
        if (i < contentType.size() && contentType.at(i) == QLatin1Char('=')) {
            ++i;
            while (i < contentType.size() && contentType.at(i).isSpace())
                ++i;
            if (i >= contentType.size())
                return QString();
            const QChar first = contentType.at(i);
            if (first == QLatin1Char('"') || first == QLatin1Char('\'')) {
                const int end = contentType.indexOf(first, i + 1);
                return contentType.mid(i + 1, (end < 0 ? contentType.size() : end) - i - 1)
                    .trimmed()
                    .toLower();
            }
            int end = i;
            while (end < contentType.size() && contentType.at(end) != QLatin1Char(';')
                   && !contentType.at(end).isSpace())
                ++end;
            return contentType.mid(i, end - i).trimmed().toLower();
        }
        at = contentType.indexOf(QStringLiteral("charset"), at + 7, Qt::CaseInsensitive);
    }
    return QString();
}

// <meta charset="gbk"> and <meta http-equiv="Content-Type" content="text/html;
// charset=gb2312"> both match; the first match in the window wins, as in a browser. The
// window is the same first kWebSniffBytes the content sniffer reads, so a tutorial page
// whose BODY discusses "<meta charset=" cannot make the decoder pick up its own prose.
inline QString charsetFromHtmlHead(const QByteArray &head)
{
    // 只认两种合法形态：`<meta charset=…>` 与 `<meta http-equiv=Content-Type … charset=…>`。
    // 旧式 `<meta\b[^>]*?\bcharset=` 会跨过 name="description" content="learn charset=…"
    // 把散文里的字样当声明——严格转码永不失败，整页静默乱码。两组捕获取先命中者。
    static const QRegularExpression pattern(
        QStringLiteral("<meta\\s+charset\\s*=\\s*[\"']?\\s*([A-Za-z0-9._\\-]+)"
                       "|<meta[^>]*?\\bhttp-equiv\\s*=\\s*[\"']?\\s*Content-Type\\b[^>]*?\\bcharset\\s*=\\s*[\"']?\\s*([A-Za-z0-9._\\-]+)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(QString::fromLatin1(head));
    if (!match.hasMatch())
        return QString();
    const QString name = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
    return name.trimmed().toLower();
}

// ---------------------------------------------------------------------------
// Charset name -> decoder
// ---------------------------------------------------------------------------

enum class Kind
{
    Utf8,        // also the destination for every unknown / undeclared name
    Utf16Le,
    Utf16Be,
    CodePage
};

struct Resolved
{
    Kind kind = Kind::Utf8;
    quint32 codePage = 0;   // only meaningful for Kind::CodePage
};

inline bool isUtf8Name(const QString &name)
{
    return name == QLatin1String("utf-8") || name == QLatin1String("utf8")
        || name == QLatin1String("us-ascii") || name == QLatin1String("ascii");
}

// Windows code page identifiers (the "cp" argument of MultiByteToWideChar). Names are the
// WHATWG / IANA spellings plus the aliases real servers actually send; anything unlisted
// resolves to UTF-8, which is the previous behaviour for that page, never an error.
inline quint32 codePageFor(const QString &name)
{
    struct Alias
    {
        const char *name;
        quint32 codePage;
    };
    static const Alias aliases[] = {
        { "gb2312", 936 },        { "gbk", 936 },            { "gb_2312-80", 936 },
        { "gb2312-80", 936 },     { "csgb2312", 936 },       { "x-gbk", 936 },
        { "gb18030", 54936 },
        { "big5", 950 },          { "big5-hkscs", 950 },     { "cn-big5", 950 },
        { "x-x-big5", 950 },
        { "shift_jis", 932 },     { "shift-jis", 932 },      { "sjis", 932 },
        { "csshiftjis", 932 },    { "ms932", 932 },          { "ms_kanji", 932 },
        { "windows-31j", 932 },   { "x-sjis", 932 },
        { "euc-jp", 51932 },      { "eucjp", 51932 },        { "cseucpkdfmtjapanese", 51932 },
        { "euc-kr", 949 },        { "euckr", 949 },          { "ksc5601", 949 },
        { "ksc5601-1987", 949 },  { "ks_c_5601-1987", 949 }, { "windows-949", 949 },
        { "cseuckr", 949 },       { "iso-ir-149", 949 },
        { "iso-8859-1", 28591 },  { "iso8859-1", 28591 },    { "latin1", 28591 },
        { "latin-1", 28591 },     { "l1", 28591 },           { "cp819", 28591 },
        { "ibm819", 28591 },      { "iso_8859-1", 28591 },   { "cp28591", 28591 },
        { "windows-1252", 1252 }, { "cp1252", 1252 },        { "x-ansi", 1252 },
        { "iso-8859-15", 28605 }, { "iso8859-15", 28605 },   { "latin-9", 28605 },
        { "latin9", 28605 },
        { "windows-1251", 1251 }, { "cp1251", 1251 },        { "x-cp1251", 1251 },
        { "cp866", 866 },         { "ibm866", 866 },         { "dos-866", 866 },
        { "koi8-r", 20866 },      { "cskoi8r", 20866 },
        { "koi8-u", 21866 },
        { "macintosh", 10000 },   { "x-mac-roman", 10000 },  { "mac-roman", 10000 },
    };
    for (const Alias &alias : aliases)
        if (name == QLatin1String(alias.name))
            return alias.codePage;

    // Generic families: iso-8859-N -> 28590+N (N = 1..16), windows-125N / cp125N -> 125N.
    // "iso-8859-" is NINE characters; the digit(s) start at index 9.
    if (name.startsWith(QLatin1String("iso-8859-")) && name.size() <= 11) {
        bool ok = false;
        const int n = name.mid(9).toInt(&ok);
        if (ok && n >= 1 && n <= 16)
            return 28590u + static_cast<quint32>(n);
    }
    if (name.startsWith(QLatin1String("windows-125")) || name.startsWith(QLatin1String("cp125"))) {
        bool ok = false;
        const int n = name.right(1).toInt(&ok);
        if (ok && n >= 0 && n <= 8)
            return 1250u + static_cast<quint32>(n);
    }
    return 0;
}

inline Resolved resolve(const QString &charset)
{
    Resolved out;
    if (charset.isEmpty() || isUtf8Name(charset))
        return out;                                   // Utf8
    if (charset == QLatin1String("utf-16") || charset == QLatin1String("utf16")
        || charset == QLatin1String("utf-16le") || charset == QLatin1String("utf16le")) {
        out.kind = Kind::Utf16Le;
        return out;
    }
    if (charset == QLatin1String("utf-16be") || charset == QLatin1String("utf16be")) {
        out.kind = Kind::Utf16Be;
        return out;
    }
    const quint32 codePage = codePageFor(charset);
    if (codePage == 0)
        return out;                                   // unknown name: UTF-8, as before
    out.kind = Kind::CodePage;
    out.codePage = codePage;
    return out;
}

// ---------------------------------------------------------------------------
// Transcoding
// ---------------------------------------------------------------------------

// What lenient MultiByteToWideChar emits for an invalid sequence, measured on this OS:
// a complete but unmapped double byte becomes a private-use character (U+F8F5 on 936,
// U+F8F3 on 932, U+F8F8 on 950), a lone lead byte becomes U+003F. U+FFFD is counted too so
// the rule stays right if a future table changes. A genuine '?' in the text is counted as
// damage - CJK pages spell questions with U+FF1F, so this costs almost nothing there, and
// it is the price of not trusting a lone-lead-byte page that is really something else.
inline bool looksDamaged(QChar ch)
{
    const ushort u = ch.unicode();
    return u == 0xFFFD || u == 0x003F || (u >= 0xE000 && u <= 0xF8FF);
}

// Strict first: a clean page never reaches the lenient path. Lenient output is accepted
// only when damaged units stay under one in eight - the same ratio the content sniffer
// uses to separate text from binary, so "mostly garbage" means the same thing in both.
// False = the caller should decode as UTF-8 instead (the declaration is not to be trusted).
inline bool transcode(quint32 codePage, const QByteArray &bytes, QString *out)
{
    if (bytes.isEmpty()) {
        *out = QString();
        return true;
    }
    const char *data = bytes.constData();
    const int size = bytes.size();
    int length = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, data, size, nullptr, 0);
    bool strict = length > 0;
    if (!strict) {
        length = MultiByteToWideChar(codePage, 0, data, size, nullptr, 0);
        if (length <= 0)
            return false;
    }
    QString result;
    result.resize(length);
    const int written = MultiByteToWideChar(codePage, strict ? MB_ERR_INVALID_CHARS : 0, data,
                                            size, reinterpret_cast<wchar_t *>(result.data()),
                                            length);
    if (written != length)
        return false;
    if (!strict) {
        int damaged = 0;
        for (const QChar ch : result)
            if (looksDamaged(ch))
                ++damaged;
        if (damaged * 8 > length)
            return false;
    }
    *out = result;
    return true;
}

// ---------------------------------------------------------------------------
// The one entry point
// ---------------------------------------------------------------------------

inline QString decode(const QByteArray &bytes, const QString &contentType)
{
    if (bytes.isEmpty())
        return QString();

    // BOM outranks every declaration: it is in the bytes themselves, and a server that
    // labels a UTF-16 file "charset=utf-8" is wrong, not the file.
    const Bom bom = bomOf(bytes);
    if (bom == Bom::Utf8)
        return QString::fromUtf8(bytes.mid(3));
    if ((bom == Bom::Utf16Le || bom == Bom::Utf16Be)) {
        const int rest = bytes.size() - 2;
        // An odd remainder is not UTF-16 code units. The pinned "\xFF\xFE" "abc" case is
        // exactly that: two leading bytes that happen to look like a mark, then UTF-8 text.
        if (rest >= 2 && rest % 2 == 0)
            return decodeUtf16(bytes.mid(2), bom == Bom::Utf16Be);
    }

    QString declared = charsetFromContentType(contentType);
    if (declared.isEmpty())
        declared = charsetFromHtmlHead(bytes.left(AgentConst::kWebSniffBytes));
    const Resolved plan = resolve(declared);

    switch (plan.kind) {
    case Kind::Utf16Le:
        return decodeUtf16(bytes, false);
    case Kind::Utf16Be:
        return decodeUtf16(bytes, true);
    case Kind::CodePage: {
        QString out;
        if (transcode(plan.codePage, bytes, &out))
            return out;
        break;                                      // declaration untrusted: UTF-8 below
    }
    case Kind::Utf8:
        break;
    }
    return QString::fromUtf8(bytes);
}

} // namespace WebEncoding

#endif // WEBENCODING_H
