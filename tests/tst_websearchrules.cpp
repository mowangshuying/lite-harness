// tst_websearchrules.cpp - direct tests for src/WebSearchRules.h (web_search network batch).
//
// Why this suite exists: WebSearcher.cpp links Qt6::Network and therefore cannot enter the
// QtCore-only test target, so the entire "does this call leave the process / what does the
// model get to read" decision surface was pulled into a pure header precisely so it could
// be tested here. The two load-bearing directions:
//   - fail-closed configuration: an unconfigured or half-configured search must NEVER send
//     a request (a success-shaped zero-result answer for a missing API key is the lie this
//     gate exists to prevent);
//   - honest receipts: truncation markers, shape-guarded parsing (an error payload such as
//     {"detail":...} must not read as "searched, found nothing").
//
// Zero fixture: WebSearchRules performs no IO and no config reads, so nothing here depends
// on LITE_TEST_TMPROOT and the whole group runs in every environment.

#include "TestHarness.h"

#include "AgentConstants.h"
#include "WebSearchRules.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonValue>
#include <QString>
#include <QUrl>
#include <QUrlQuery>

namespace {

using WebSearchRules::Provider;
using TestHarness::check;

bool startsWithError(const QString &text)
{
    return text.startsWith(QStringLiteral("Error: "));
}

// Qt 6 移除了 QUrl 上的 queryItemValue/hasQueryItem/queryItems 成员：取回查询参数一律
// 经 QUrlQuery(spec.url) 重析——这同时钉住「请求装配产物的 URL 真的能解回参数」这一面。
QUrlQuery sentQuery(const QUrl &url)
{
    return QUrlQuery(url);
}

// ---- 组 1：provider 名单解析（大小写不敏感 + trim + 未知拒绝）----

void testProviderNames()
{
    check(WebSearchRules::providerForName(QStringLiteral("brave")) == Provider::Brave,
          "websearch: brave 正名命中");
    check(WebSearchRules::providerForName(QStringLiteral("tavily")) == Provider::Tavily,
          "websearch: tavily 正名命中");
    check(WebSearchRules::providerForName(QStringLiteral("searxng")) == Provider::SearXng,
          "websearch: searxng 正名命中");
    check(WebSearchRules::providerForName(QStringLiteral("openwebsearch")) == Provider::OpenWebSearch,
          "websearch: openwebsearch 正名命中");
    check(WebSearchRules::providerForName(QStringLiteral("  Brave ")) == Provider::Brave,
          "websearch: provider 名 trim+大小写不敏感");
    check(WebSearchRules::providerForName(QStringLiteral("SEARXNG")) == Provider::SearXng,
          "websearch: provider 名全大写命中");
    check(WebSearchRules::providerForName(QStringLiteral("duckduckgo")) == Provider::Unknown,
          "websearch: 未知 provider 拒认（fail-closed 面）");
    check(WebSearchRules::providerForName(QString()) == Provider::Unknown,
          "websearch: 空 provider 名拒认");
    check(WebSearchRules::providerName(Provider::Brave) == QStringLiteral("brave")
              && WebSearchRules::providerName(Provider::Tavily) == QStringLiteral("tavily")
              && WebSearchRules::providerName(Provider::SearXng) == QStringLiteral("searxng")
              && WebSearchRules::providerName(Provider::OpenWebSearch)
                     == QStringLiteral("openwebsearch")
              && WebSearchRules::providerName(Provider::Unknown) == QStringLiteral("unknown"),
          "websearch: providerName 往返一致（回执 Provider: 行单源）");

    // resolveProvider 与 providerForName 的分工承重：默认值只住在这里。
    // 空串是「用户没填」，落到默认后端；非空认不出是「用户填错了」，必须留在 Unknown
    // 让配置门拦下——把拼错的 brave2 悄悄洗成默认后端，用户会以为自己在用 brave。
    check(WebSearchRules::resolveProvider(QString()) == Provider::OpenWebSearch,
          "websearch: resolveProvider 空串 → 默认 open-websearch");
    check(WebSearchRules::resolveProvider(QStringLiteral("   ")) == Provider::OpenWebSearch,
          "websearch: resolveProvider 全空白 → 默认 open-websearch");
    check(WebSearchRules::resolveProvider(QStringLiteral("bing")) == Provider::Unknown,
          "websearch: resolveProvider 非空未知名不回落默认（拼错要看得见）");
    check(WebSearchRules::resolveProvider(QStringLiteral("Tavily")) == Provider::Tavily,
          "websearch: resolveProvider 认得出的名原样透传");
    check(WebSearchRules::providerForName(QString()) == Provider::Unknown
              && WebSearchRules::resolveProvider(QString()) != Provider::Unknown,
          "websearch: 纯名查找与默认解析两条口径分开（设置页要能问「这串是不是真名」）");
}

// ---- 组 2：配置门（fail-closed 承重面）----

void testConfigurationGate()
{
    // provider 键缺失/未知
    // provider 空不再是拦截：它解析到默认 open-websearch（本机 daemon、无需凭据），
    // 新装机因此有一条能用的搜索路径而不是一句必然的 Error。
    // 认不出的非空名仍拦——这条是本批刻意翻转的旧语义，翻转本身由下面两条钉住。
    check(WebSearchRules::configurationProblem(QString(), QString(), QString()).isEmpty(),
          "websearch: provider 空 → 默认 open-websearch 放行（本批语义变更）");
    check(WebSearchRules::configurationProblem(QStringLiteral("  "), QString(), QString())
              .isEmpty(),
          "websearch: provider 全空白 → 同空串走默认");
    check(!WebSearchRules::configurationProblem(QStringLiteral("bing"), QString(), QString())
               .isEmpty(),
          "websearch: provider 不认识 → 配置门拦截");
    check(WebSearchRules::configurationProblem(QStringLiteral("bing"), QString(), QString())
              .contains(QStringLiteral("brave/tavily/searxng")),
          "websearch: 未知 provider 的报错列出合法值");

    // brave/tavily 要 key，endpoint 可省（官方默认端点顶上）
    check(WebSearchRules::configurationProblem(QStringLiteral("brave"), QString(),
                                               QStringLiteral("BSA000")).isEmpty(),
          "websearch: brave 有 key 无 endpoint → 放行");
    check(WebSearchRules::configurationProblem(QStringLiteral("tavily"), QString(),
                                               QStringLiteral("tvly-1")).isEmpty(),
          "websearch: tavily 有 key 无 endpoint → 放行");
    check(!WebSearchRules::configurationProblem(QStringLiteral("brave"), QString(), QString())
               .isEmpty(),
          "websearch: brave 缺 key → 拦截");
    check(!WebSearchRules::configurationProblem(QStringLiteral("tavily"), QStringLiteral("  "),
                                                QString())
               .isEmpty(),
          "websearch: tavily key 全空白 → 拦截");
    check(WebSearchRules::configurationProblem(QStringLiteral("brave"), QString(), QString())
              .contains(QStringLiteral("webSearchApiKey")),
          "websearch: 缺 key 的报错点名 webSearchApiKey");

    // searxng 要 endpoint（无默认），key 不要求
    check(WebSearchRules::configurationProblem(QStringLiteral("searxng"),
                                               QStringLiteral("http://192.168.1.10:8888"),
                                               QString())
              .isEmpty(),
          "websearch: searxng 有 endpoint 无 key → 放行");
    check(!WebSearchRules::configurationProblem(QStringLiteral("searxng"), QString(), QString())
               .isEmpty(),
          "websearch: searxng 缺 endpoint → 拦截");
    check(WebSearchRules::configurationProblem(QStringLiteral("searxng"), QString(), QString())
              .contains(QStringLiteral("webSearchEndpoint")),
          "websearch: 缺 endpoint 的报错点名 webSearchEndpoint");
    check(!WebSearchRules::configurationProblem(QStringLiteral("searxng"),
                                                QStringLiteral("192.168.1.10:8888"), QString())
               .isEmpty(),
          "websearch: searxng endpoint 无 scheme → 拦截（不代猜 http/https）");
    check(WebSearchRules::configurationProblem(QStringLiteral("searxng"),
                                               QStringLiteral("HTTPS://searx.example.org"),
                                               QString())
              .isEmpty(),
          "websearch: searxng endpoint scheme 大小写不敏感放行");

    // openwebsearch（默认后端）：endpoint 可空（回落本机 daemon 默认基址），key 从不要求；
    // 但用户手填了一个没 scheme 的地址仍然拦——不代猜 http/https，同 searxng 那把尺。
    check(WebSearchRules::configurationProblem(QStringLiteral("openwebsearch"), QString(),
                                               QString())
              .isEmpty(),
          "websearch: openwebsearch 无 endpoint 无 key → 放行（默认基址顶上）");
    check(WebSearchRules::configurationProblem(QStringLiteral("openwebsearch"),
                                               QStringLiteral("http://127.0.0.1:3211"),
                                               QString())
              .isEmpty(),
          "websearch: openwebsearch 有 endpoint → 放行");
    check(!WebSearchRules::configurationProblem(QStringLiteral("openwebsearch"),
                                                QStringLiteral("127.0.0.1:3210"), QString())
               .isEmpty(),
          "websearch: openwebsearch endpoint 无 scheme → 拦截（不代猜）");
    check(WebSearchRules::configurationProblem(QStringLiteral("openwebsearch"),
                                               QStringLiteral("http://h:1"), QString())
              .isEmpty(),
          "websearch: openwebsearch 从不要求 webSearchApiKey");
}

// ---- 组 2b：notConfiguredText 的 Error: 前缀与措辞组装 ----

void testNotConfiguredText()
{
    const QString clause = WebSearchRules::configurationProblem(
        QStringLiteral("brave"), QString(), QString());
    const QString text = WebSearchRules::notConfiguredText(clause);
    check(startsWithError(text),
          "websearch: 未配置文案带 Error: 前缀（isToolFailure 承重判据）");
    check(text.contains(clause), "websearch: 未配置文案内嵌具体缺键从句");
    check(text.contains(QStringLiteral("webSearchProvider")),
          "websearch: 未配置文案给出要配的键名（模型能转告用户）");
}

// ---- 组 3：max_results 参数钳制（镜像 WebRules::maxCharsFromArg 形态）----

void testMaxResultsFromArg()
{
    const int def = AgentConst::kWebSearchMaxResultsDefault;
    check(def == 5, "websearch: 默认条数 = 5");
    check(AgentConst::kWebSearchMaxResultsMax == 10, "websearch: 条数上限 = 10");
    check(WebSearchRules::maxResultsFromArg(QJsonValue()) == def,
          "websearch: 参数缺席 → 默认值");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(0)) == def,
          "websearch: 0 视为未指定 → 默认值（不是「只给 0 条」）");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(-3)) == def,
          "websearch: 负数 → 默认值");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(3)) == 3, "websearch: 合法值透传");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(99))
              == AgentConst::kWebSearchMaxResultsMax,
          "websearch: 越界值钳到上限（拒绝改为钳制，请求合法数字不合法）");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(QStringLiteral("4"))) == 4,
          "websearch: 字符串数字可读");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(QStringLiteral("abc"))) == def,
          "websearch: 非数字串 → 默认值");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(QStringLiteral("0"))) == def,
          "websearch: 字符串 0 → 默认值");
}

// ---- 组 4：query 卫兵与文案前缀 ----

void testQueryGate()
{
    check(startsWithError(WebSearchRules::queryProblemText()),
          "websearch: 空 query 文案带 Error: 前缀");
    check(WebSearchRules::queryProblemText().contains(QStringLiteral("non-empty query")),
          "websearch: 空 query 文案说明要求");
    check(startsWithError(WebSearchRules::networkFailureText(QStringLiteral("x"))),
          "websearch: 网络失败文案带 Error: 前缀");
    // 默认后端是本机进程，连不上最常见的原因就是「没起」——文案必须给出那条命令，
    // 否则模型只能回用户一句「连不上」，用户不知道该干什么。
    const QString daemonDown = WebSearchRules::networkFailureText(
        QStringLiteral("Connection refused"), Provider::OpenWebSearch);
    check(startsWithError(daemonDown), "websearch: daemon 未起文案带 Error: 前缀");
    check(daemonDown.contains(QStringLiteral("open-websearch serve")),
          "websearch: daemon 连不上给出启动命令");
    check(daemonDown.contains(QStringLiteral("webSearchEndpoint")),
          "websearch: daemon 连不上同时给出改配置这条路");
    check(!WebSearchRules::networkFailureText(QStringLiteral("x"), Provider::Brave)
               .contains(QStringLiteral("open-websearch serve")),
          "websearch: 托管 API 的失败文案不混入 daemon 启动命令（按家分叉）");
    check(startsWithError(WebSearchRules::timeoutText()),
          "websearch: 超时文案带 Error: 前缀");
    check(startsWithError(WebSearchRules::httpStatusText(403)),
          "websearch: HTTP 状态文案带 Error: 前缀");
    check(startsWithError(WebSearchRules::badResponseText(QStringLiteral("x"))),
          "websearch: 解析失败文案带 Error: 前缀");
    check(WebSearchRules::timeoutText().contains(QString::number(AgentConst::kWebTimeoutMs)),
          "websearch: 超时文案引用常量毫秒值（非字面量）");
}

// ---- 组 5：SearXNG 端点拼装 ----

void testSearxngUrl()
{
    check(WebSearchRules::searchUrlFor(QStringLiteral("http://h:8888"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 裸基址补 /search");
    check(WebSearchRules::searchUrlFor(QStringLiteral("http://h:8888/"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 尾斜线归一后补 /search（不双补）");
    check(WebSearchRules::searchUrlFor(QStringLiteral("http://h:8888//"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 多个尾斜线全剥");
    check(WebSearchRules::searchUrlFor(QStringLiteral("http://h:8888/search"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 已带 /search 不再追加");
    check(WebSearchRules::searchUrlFor(QStringLiteral("http://h:8888/SEARCH/"))
              == QStringLiteral("http://h:8888/SEARCH"),
          "websearch: /search 大小写不敏感识别（只剥尾斜线不改写路径）");
    check(WebSearchRules::searchUrlFor(QStringLiteral("http://h:8888/searxng"))
              == QStringLiteral("http://h:8888/searxng/search"),
          "websearch: 反代前缀路径保留再补 /search");
}

// ---- 组 6：三 provider 请求装配 ----

void testBuildRequestBrave()
{
    const WebSearchRules::RequestSpec spec = WebSearchRules::buildRequest(
        Provider::Brave, QString(), QStringLiteral("BSA000"),
        QStringLiteral("qt6 widgets"), 5);
    check(!spec.isPost, "websearch: brave 是 GET");
    check(spec.url.toString().startsWith(AgentConst::kWebSearchBraveEndpoint),
          "websearch: brave endpoint 缺省走官方默认端点");
    const QUrlQuery sent = sentQuery(spec.url);
    check(sent.hasQueryItem(QStringLiteral("q"))
              && sent.queryItemValue(QStringLiteral("q")) == QStringLiteral("qt6 widgets"),
          "websearch: brave q 参数按值取回（QUrlQuery 已解码口径）");
    check(sent.queryItemValue(QStringLiteral("count")) == QStringLiteral("5"),
          "websearch: brave count 参数携带条数");
    bool tokenSeen = false;
    bool acceptSeen = false;
    for (const auto &header : spec.headers) {
        if (header.first == QStringLiteral("X-Subscription-Token")
            && header.second == QStringLiteral("BSA000"))
            tokenSeen = true;
        if (header.first == QStringLiteral("Accept")
            && header.second == QStringLiteral("application/json"))
            acceptSeen = true;
    }
    check(tokenSeen, "websearch: brave 携带 X-Subscription-Token 头");
    check(acceptSeen, "websearch: brave 携带 Accept: application/json");
    check(spec.body.isEmpty(), "websearch: brave GET 无 body");
    check(WebSearchRules::buildRequest(Provider::Brave, QStringLiteral("https://proxy.corp/brave"),
                                       QStringLiteral("k"), QStringLiteral("x"), 1)
              .url.toString()
              .startsWith(QStringLiteral("https://proxy.corp/brave")),
          "websearch: brave 显式 endpoint 覆盖默认（代理/自建网关用例）");
}

void testBuildRequestTavily()
{
    const WebSearchRules::RequestSpec spec = WebSearchRules::buildRequest(
        Provider::Tavily, QString(), QStringLiteral("tvly-9"), QStringLiteral("a b&c=d"), 7);
    check(spec.isPost, "websearch: tavily 是 POST");
    check(spec.url.toString() == AgentConst::kWebSearchTavilyEndpoint,
          "websearch: tavily endpoint 缺省走官方默认端点");
    bool bearerSeen = false;
    bool contentTypeSeen = false;
    for (const auto &header : spec.headers) {
        if (header.first == QStringLiteral("Authorization")
            && header.second == QStringLiteral("Bearer tvly-9"))
            bearerSeen = true;
        if (header.first == QStringLiteral("Content-Type")
            && header.second == QStringLiteral("application/json"))
            contentTypeSeen = true;
    }
    check(bearerSeen, "websearch: tavily 携带 Bearer 头");
    check(contentTypeSeen, "websearch: tavily 携带 Content-Type: application/json");
    const QByteArray raw = spec.body;
    check(raw.contains("\"query\"") && raw.contains("\"max_results\""),
          "websearch: tavily body 含 query 与 max_results 键");
    check(raw.contains(QByteArray::number(7)), "websearch: tavily body 携带条数");
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    check(doc.object().value(QStringLiteral("query")).toString() == QStringLiteral("a b&c=d"),
          "websearch: tavily query 走 JSON 字段（& 等特殊字符天然安全）");
}

void testBuildRequestSearxng()
{
    const WebSearchRules::RequestSpec spec = WebSearchRules::buildRequest(
        Provider::SearXng, QStringLiteral("http://192.168.1.10:8888"), QString(),
        QStringLiteral("qt 6"), 5);
    check(!spec.isPost, "websearch: searxng 是 GET");
    check(spec.url.toString().startsWith(QStringLiteral("http://192.168.1.10:8888/search")),
          "websearch: searxng 请求指向用户实例的 /search");
    const QUrlQuery sent = sentQuery(spec.url);
    check(sent.queryItemValue(QStringLiteral("format")) == QStringLiteral("json"),
          "websearch: searxng format=json");
    check(sent.queryItemValue(QStringLiteral("q")) == QStringLiteral("qt 6"),
          "websearch: searxng q 参数按值取回");
    // 编码承重：查询串里的 & 与空格必须留在 q 参数位内，不能拆出第二个参数
    const WebSearchRules::RequestSpec hostile = WebSearchRules::buildRequest(
        Provider::SearXng, QStringLiteral("http://h:8888"), QString(),
        QStringLiteral("a&format=rss"), 5);
    check(sentQuery(hostile.url).queryItems().size() == 2,
          "websearch: 恶意 query 不拆出第三个参数（URL 编码承重面）");
    check(sentQuery(hostile.url).queryItemValue(QStringLiteral("q"))
              == QStringLiteral("a&format=rss"),
          "websearch: 恶意 query 原值落在 q 参数位内");
}

// ---- 组 6b：open-websearch 请求装配（默认后端，POST + 信封）----

void testBuildRequestOpenWebSearch()
{
    // endpoint 留空 → 上游 daemon 的默认基址（实测取自 localDaemon.js 的 DEFAULT_PORT=3210；
    // README 表里的 PORT=3000 是 MCP HTTP 监听端口，不同轴，照抄即连到一个没监听的口）
    const WebSearchRules::RequestSpec spec = WebSearchRules::buildRequest(
        Provider::OpenWebSearch, QString(), QString(), QStringLiteral("qt6 widgets"), 5);
    check(spec.isPost, "websearch: openwebsearch 是 POST");
    check(spec.provider == Provider::OpenWebSearch,
          "websearch: RequestSpec 带上后端身份（终局文案要按家分叉）");
    check(spec.url.toString() == QStringLiteral("http://127.0.0.1:3210/search"),
          "websearch: openwebsearch 空 endpoint 回落 daemon 默认基址 + /search");
    const QJsonDocument doc = QJsonDocument::fromJson(spec.body);
    check(doc.object().value(QStringLiteral("query")).toString()
              == QStringLiteral("qt6 widgets"),
          "websearch: openwebsearch body 带 query");
    check(doc.object().value(QStringLiteral("limit")).toInt() == 5,
          "websearch: openwebsearch body 条数键名是 limit（不是 max_results）");
    bool contentTypeSeen = false;
    bool authSeen = false;
    for (const auto &header : spec.headers) {
        if (header.first == QStringLiteral("Content-Type")
            && header.second == QStringLiteral("application/json"))
            contentTypeSeen = true;
        if (header.first == QStringLiteral("Authorization")
            || header.first == QStringLiteral("X-Subscription-Token"))
            authSeen = true;
    }
    check(contentTypeSeen, "websearch: openwebsearch 携带 Content-Type: application/json");
    check(!authSeen, "websearch: openwebsearch 不带任何凭据头（免 key 是这家的卖点）");

    // 显式 endpoint 覆盖默认；尾斜线归一后仍只补一个 /search
    const WebSearchRules::RequestSpec custom = WebSearchRules::buildRequest(
        Provider::OpenWebSearch, QStringLiteral("http://127.0.0.1:3211/"), QString(),
        QStringLiteral("a b&c=d"), 3);
    check(custom.url.toString() == QStringLiteral("http://127.0.0.1:3211/search"),
          "websearch: openwebsearch 显式 endpoint 覆盖默认（尾斜线不双补 /search）");
    // 编码承重：query 里的 & 走 JSON 字段，天然不可能拆成第二个参数
    check(QJsonDocument::fromJson(custom.body).object().value(QStringLiteral("query")).toString()
              == QStringLiteral("a b&c=d"),
          "websearch: openwebsearch 特殊字符 query 原样落 JSON 字段");
}

// ---- 组 7：响应内容类型闸（验证码/登录页不得进解析器）----

void testResponseGate()
{
    check(WebSearchRules::responseProblem(QStringLiteral("application/json"), "{}").isEmpty(),
          "websearch: application/json 放行");
    check(WebSearchRules::responseProblem(QStringLiteral("application/json; charset=utf-8"),
                                          "{}")
              .isEmpty(),
          "websearch: json 带 charset 参数放行");
    check(WebSearchRules::responseProblem(QStringLiteral("text/plain"), "{}").isEmpty(),
          "websearch: text/plain 放行（服务器错标仍可读）");
    check(!WebSearchRules::responseProblem(QStringLiteral("text/html"),
                                           QByteArray("<html>captcha</html>"))
               .isEmpty(),
          "websearch: text/html 拒收（验证码/登录页是真实高频形态）");
    check(WebSearchRules::responseProblem(QStringLiteral("text/html"), QByteArray())
              .contains(QStringLiteral("captcha")),
          "websearch: html 拒收文案点名验证码成因");
    check(!WebSearchRules::responseProblem(QStringLiteral("text/xml"), QByteArray())
               .isEmpty(),
          "websearch: text/* 其余成员不放行（宽松前缀会把 html 放进来）");
    check(!WebSearchRules::responseProblem(QStringLiteral("image/png"), QByteArray())
               .isEmpty(),
          "websearch: image/* 拒收");
    check(WebSearchRules::responseProblem(QString(), QByteArray("{\"a\":1}")).isEmpty(),
          "websearch: 无 Content-Type 但 body 形似 JSON → 放行");
    check(WebSearchRules::responseProblem(QString(), QByteArray("  [\n1]")).isEmpty(),
          "websearch: 无类型 body 前导空白后为数组 → 放行");
    check(!WebSearchRules::responseProblem(QString(), QByteArray("<html/>")).isEmpty(),
          "websearch: 无类型且 body 不形似 JSON → 拦截");
    check(startsWithError(WebSearchRules::badResponseText(
        WebSearchRules::responseProblem(QStringLiteral("text/html"), QByteArray()))),
        "websearch: 内容闸拒绝经 badResponseText 组装后带 Error: 前缀");
}

// ---- 组 8：解析器（形状卫兵承重面）----

void testParseResponseBrave()
{
    const QByteArray body = QByteArrayLiteral(
        "{\"web\":{\"results\":["
        "{\"title\":\"Qt\",\"url\":\"https://qt.io\",\"description\":\"Framework\"},"
        "{\"title\":\"No url entry\",\"url\":\"\",\"description\":\"skipped\"},"
        "{\"title\":\"T\",\"url\":\"https://example.org\"}]}}");
    QVector<WebSearchRules::SearchResult> results;
    QString clause;
    check(WebSearchRules::parseResponse(Provider::Brave, body, &results, &clause),
          "websearch: brave 形状解析成功");
    check(results.size() == 2, "websearch: brave 无 url 条目被跳过");
    check(results.at(0).snippet == QStringLiteral("Framework"),
          "websearch: brave description 落 snippet 位");
    check(results.at(1).snippet.isEmpty(), "websearch: brave 缺 description 得空 snippet");
    check(clause.isEmpty(), "websearch: brave 成功路径无错误从句");

    // page_age 原样透传：归一化日期形态等于替 provider 猜时区，错了模型看不出来。
    const QByteArray aged = QByteArrayLiteral(
        "{\"web\":{\"results\":[{\"title\":\"T\",\"url\":\"https://t\","
        "\"page_age\":\"2024-05-01T08:00:00\"}]}}");
    QVector<WebSearchRules::SearchResult> dated;
    QString agedClause;
    check(WebSearchRules::parseResponse(Provider::Brave, aged, &dated, &agedClause)
              && dated.size() == 1
              && dated.at(0).published == QStringLiteral("2024-05-01T08:00:00"),
          "websearch: brave page_age 落 published 且逐字不加工");
    check(WebSearchRules::parseResponse(Provider::Brave, body, &dated, &agedClause)
              && dated.at(0).published.isEmpty(),
          "websearch: brave 无 page_age → published 为空（不是缺省日期）");

    check(!WebSearchRules::parseResponse(Provider::Brave, QByteArrayLiteral("{\"detail\":\"x\"}"),
                                         &results, &clause),
          "websearch: brave 缺 web 容器 → 形状错（错误载荷不得读成零命中）");
    check(clause.contains(QStringLiteral("web.results")),
          "websearch: brave 形状错文案点名 web.results");
    check(WebSearchRules::parseResponse(Provider::Brave,
                                        QByteArrayLiteral("{\"web\":{\"results\":[]}}"),
                                        &results, &clause),
          "websearch: brave 合法零命中（容器在、数组空）→ 成功且空表");
    check(results.isEmpty(), "websearch: brave 零命中路径 results 为空");
}

void testParseResponseFlat()
{
    const QByteArray body = QByteArrayLiteral(
        "{\"results\":["
        "{\"title\":\"A\",\"url\":\"https://a\",\"content\":\"snippet a\"},"
        "{\"title\":\"B\",\"url\":\"https://b\"}]}");
    QVector<WebSearchRules::SearchResult> results;
    QString clause;
    check(WebSearchRules::parseResponse(Provider::Tavily, body, &results, &clause)
              && results.size() == 2,
          "websearch: 平铺形状（tavily 口径）解析两条");
    check(results.at(0).snippet == QStringLiteral("snippet a"),
          "websearch: content 落 snippet 位");
    check(results.at(1).snippet.isEmpty(), "websearch: 缺 content 得空 snippet");
    check(WebSearchRules::parseResponse(Provider::SearXng, body, &results, &clause)
              && results.size() == 2,
          "websearch: 同一平铺形状服务 searxng（共用解析器契约）");

    // Tavily 写 published_date、SearXNG 写 publishedDate：两种拼法都要认，否则一家的日期静默丢失。
    const QByteArray tavilyDates = QByteArrayLiteral(
        "{\"results\":[{\"title\":\"A\",\"url\":\"https://a\","
        "\"published_date\":\"2025-01-02T03:04:05\"}]}");
    QVector<WebSearchRules::SearchResult> withDate;
    QString dateClause;
    check(WebSearchRules::parseResponse(Provider::Tavily, tavilyDates, &withDate, &dateClause)
              && withDate.at(0).published == QStringLiteral("2025-01-02T03:04:05"),
          "websearch: tavily published_date 落 published");
    const QByteArray searxDates = QByteArrayLiteral(
        "{\"results\":[{\"title\":\"A\",\"url\":\"https://a\","
        "\"publishedDate\":\"yesterday\"}]}");
    check(WebSearchRules::parseResponse(Provider::SearXng, searxDates, &withDate, &dateClause)
              && withDate.at(0).published == QStringLiteral("yesterday"),
          "websearch: searxng publishedDate 同样认（相对措辞也不改写）");

    // 错误载荷形状卫兵：Tavily {"detail":"Invalid API key"} 不得读成「零命中」
    check(!WebSearchRules::parseResponse(Provider::Tavily,
                                         QByteArrayLiteral("{\"detail\":\"Invalid API key\"}"),
                                         &results, &clause),
          "websearch: 平铺形状缺 results 数组 → 形状错");
    check(clause.contains(QStringLiteral("error payload")),
          "websearch: 平铺形状错文案点名错误载荷可能");
    check(WebSearchRules::parseResponse(Provider::Tavily, QByteArrayLiteral("{\"results\":[]}"),
                                        &results, &clause),
          "websearch: 合法零命中 → 成功且空表");
}

void testParseResponseFailures()
{
    QVector<WebSearchRules::SearchResult> results;
    QString clause;
    check(!WebSearchRules::parseResponse(Provider::SearXng, QByteArrayLiteral("{"), &results,
                                         &clause),
          "websearch: 非法 JSON 拒解析");
    check(clause.contains(QStringLiteral("not valid JSON")),
          "websearch: 非法 JSON 文案点名类型");
    check(!WebSearchRules::parseResponse(Provider::SearXng, QByteArrayLiteral("[1,2]"), &results,
                                         &clause),
          "websearch: 顶层数组拒解析");
    check(clause.contains(QStringLiteral("not a JSON object")),
          "websearch: 顶层非对象文案点名");
    check(!WebSearchRules::parseResponse(Provider::SearXng, QByteArrayLiteral("\"str\""), &results,
                                         &clause),
          "websearch: 顶层标量拒解析");
    check(startsWithError(WebSearchRules::badResponseText(clause)),
          "websearch: 解析失败经 badResponseText 组装后带 Error: 前缀");
}

void testParseResponseOpenWebSearch()
{
    // 形状取自本机实测 daemon 响应（docs/agents-ledger.md 登记）：信封 + data.results[]
    // + 条目字段是 description（不是 tavily/searxng 的 content），且没有日期字段。
    const QByteArray body = QByteArrayLiteral(
        "{\"status\":\"ok\",\"data\":{\"query\":\"qt6 widgets\",\"totalResults\":3,"
        "\"results\":["
        "{\"title\":\"Qt 6\",\"url\":\"https://qt.io\",\"description\":\"Framework\",\"engine\":\"bing\"},"
        "{\"title\":\"No url\",\"url\":\"\",\"description\":\"skipped\"},"
        "{\"title\":\"Bare\",\"url\":\"https://b\"}],"
        "\"partialFailures\":[]},\"error\":null,\"hint\":null}");
    QVector<WebSearchRules::SearchResult> results;
    QString clause;
    check(WebSearchRules::parseResponse(Provider::OpenWebSearch, body, &results, &clause),
          "websearch: openwebsearch 信封形状解析成功");
    check(results.size() == 2, "websearch: openwebsearch 无 url 条目被跳过");
    check(results.at(0).snippet == QStringLiteral("Framework"),
          "websearch: openwebsearch description 落 snippet 位");
    check(results.at(0).published.isEmpty() && results.at(1).published.isEmpty(),
          "websearch: openwebsearch 无日期字段 → published 全空（回执不出 Published 行）");
    check(clause.isEmpty(), "websearch: openwebsearch 成功路径无错误从句");

    // 合法零命中（容器在、数组空）是成功，不是失败：Error: 前缀红线同其余各家
    check(WebSearchRules::parseResponse(
              Provider::OpenWebSearch,
              QByteArrayLiteral("{\"status\":\"ok\",\"data\":{\"results\":[]}}"), &results,
              &clause)
              && results.isEmpty(),
          "websearch: openwebsearch 合法零命中 → 成功且空表");

    // 错误信封：data 为 null 时 toObject() 得空对象，results 不是数组 → 走错误分支，
    // 且要把 daemon 自己的 message 带出来（模型据此决定下一步，裸「shape changed」没用）
    check(!WebSearchRules::parseResponse(
              Provider::OpenWebSearch,
              QByteArrayLiteral("{\"status\":\"error\",\"data\":null,"
                                "\"error\":{\"code\":\"validation_failed\","
                                "\"message\":\"Use a valid URL\"},\"hint\":\"Retry\"}"),
              &results, &clause),
          "websearch: openwebsearch 错误信封不得读成零命中");
    check(clause.contains(QStringLiteral("Use a valid URL")),
          "websearch: openwebsearch 错误从句带 daemon 原话（逐字不改写）");

    // 既无 data.results 又无 error.message 的第三种形态（上游改了形状）：点名缺的容器
    check(!WebSearchRules::parseResponse(
              Provider::OpenWebSearch, QByteArrayLiteral("{\"status\":\"ok\"}"), &results,
              &clause),
          "websearch: openwebsearch 缺 data 容器 → 形状错");
    check(clause.contains(QStringLiteral("data.results")),
          "websearch: openwebsearch 形状错文案点名 data.results");

    // 信封之外的串：顶层非对象/非法 JSON 由共用前置门拦下，这里钉一家即覆盖
    check(!WebSearchRules::parseResponse(Provider::OpenWebSearch, QByteArrayLiteral("[1,2]"),
                                         &results, &clause),
          "websearch: openwebsearch 顶层数组拒解析（共用前置门）");
}

// ---- 组 9：回执装配（诚实标注承重面）----

void testFormatReceipt()
{
    QVector<WebSearchRules::SearchResult> results;
    results.append({ QStringLiteral("Title A"), QStringLiteral("https://a"),
                     QStringLiteral("snippet a") });
    results.append({ QString(), QStringLiteral("https://b"), QString() });

    const QString full = WebSearchRules::formatReceipt(QStringLiteral("my query"),
                                                       Provider::Brave, results, 5, 20000);
    check(full.startsWith(QStringLiteral("Searched: my query\n")),
          "websearch: 回执首行 Searched");
    check(full.contains(QStringLiteral("Provider: brave")),
          "websearch: 回执 Provider 行（providerName 单源）");
    check(full.contains(QStringLiteral("Results: 2")),
          "websearch: 全量展示时 Results 行无截断标注");
    check(!full.contains(QStringLiteral("first")), "websearch: 未截断不出 first 标注");
    check(full.contains(QStringLiteral("1. Title A")), "websearch: 结果块带序号与标题");
    check(full.contains(QStringLiteral("   https://a")), "websearch: 结果块带缩进 url 行");
    check(full.contains(QStringLiteral("   snippet a")), "websearch: 结果块带缩进 snippet 行");
    check(full.contains(QStringLiteral("2. (untitled)")), "websearch: 空标题落 (untitled) 占位");
    check(full.count(QStringLiteral("   https://b")) == 1,
          "websearch: 空 snippet 不出 snippet 行");

    const QString zero = WebSearchRules::formatReceipt(QStringLiteral("q"), Provider::Tavily,
                                                       results, 0, 20000);
    check(zero.contains(QStringLiteral("Results: 0")), "websearch: requestedMax=0 → 0 条展示");

    // published 只在 provider 真给了的时候出现：空日期打一行 "Published: " 就是编造字段。
    QVector<WebSearchRules::SearchResult> dated;
    dated.append({ QStringLiteral("T"), QStringLiteral("https://t"),
                   QStringLiteral("s"), QStringLiteral("2024-05-01T08:00:00") });
    const QString datedReceipt = WebSearchRules::formatReceipt(QStringLiteral("q"),
                                                              Provider::Brave, dated, 5, 20000);
    check(datedReceipt.contains(QStringLiteral("Published: 2024-05-01T08:00:00")),
          "websearch: 有日期 → Published 行逐字透传");
    check(!full.contains(QStringLiteral("Published:")),
          "websearch: 无日期不编造 Published 行");

    // 真零命中（provider 给了空数组）是**成功**：提示下一步动作，但绝不带 Error: 前缀，
    // 否则 RecoveryRules::isToolFailureText 会把一次正常搜索洗成失败卡片。
    QVector<WebSearchRules::SearchResult> none;
    const QString emptyReceipt = WebSearchRules::formatReceipt(QStringLiteral("q"),
                                                              Provider::Brave, none, 5, 20000);
    check(emptyReceipt.contains(QStringLiteral("Results: 0")),
          "websearch: 零命中出 Results: 0");
    check(emptyReceipt.contains(QStringLiteral("rephrase")),
          "websearch: 零命中提示换查询（裸「no results」会被读成终局失败）");
    check(!startsWithError(emptyReceipt), "websearch: 零命中不是失败串（Error: 前缀红线）");

    QVector<WebSearchRules::SearchResult> five;
    for (int i = 0; i < 5; ++i)
        five.append({ QStringLiteral("T%1").arg(i), QStringLiteral("https://e/%1").arg(i),
                      QStringLiteral("s") });
    const QString clamped = WebSearchRules::formatReceipt(QStringLiteral("q"), Provider::Brave,
                                                          five, 3, 20000);
    check(clamped.contains(QStringLiteral("Results: 3 (first 3 of 5 results shown)")),
          "websearch: 截断出 first N of M 诚实标注（对齐 web_fetch 语系）");
    check(!clamped.contains(QStringLiteral("T4")), "websearch: 被截断条目不进回执");
}

void testFormatReceiptBudget()
{
    QVector<WebSearchRules::SearchResult> results;
    for (int i = 0; i < 4; ++i)
        results.append({ QStringLiteral("T"), QStringLiteral("https://e"),
                         QString(200, QLatin1Char('x')) });
    const QString tight = WebSearchRules::formatReceipt(QStringLiteral("q"), Provider::Brave,
                                                        results, 4, 600);
    check(tight.contains(QStringLiteral("omitted to fit the character budget")),
          "websearch: 预算裁剪出诚实省略标注");
    check(tight.size() <= 600 + 80, "websearch: 预算裁剪后总长受控（标注行计入）");
    check(tight.contains(QStringLiteral("Results: ")), "websearch: 预算裁剪保留头部行");
    const QString tiny = WebSearchRules::formatReceipt(QStringLiteral("q"), Provider::Brave,
                                                       results, 4, 30);
    check(tiny.size() <= 30, "websearch: 单块超预算兜底 clampToBudget 生效");
}

// ---- 组 10：终局失败折叠优先级序（镜像 WebFetchDecide 序）----

void testTerminalFailure()
{
    // 溢出 > 超时：两标志同置时读「体积问题」
    const QString overflow = WebSearchRules::terminalFailure(true, true, 0, QString(), false);
    check(overflow.contains(QStringLiteral("larger than")), "websearch: 溢出优先于超时");
    check(startsWithError(overflow), "websearch: 溢出文案带 Error: 前缀");

    // 超时 > 无 HTTP 响应
    check(WebSearchRules::terminalFailure(false, true, 0, QStringLiteral("dns"), false)
              .contains(QStringLiteral("timed out")),
          "websearch: 超时优先于无响应");

    // 无 HTTP 响应 > 非 2xx（总预算烧尽的 5xx 半包不读作服务器错误）
    check(WebSearchRules::terminalFailure(false, false, 0, QStringLiteral("conn reset"), false)
              .contains(QStringLiteral("conn reset")),
          "websearch: status=0 折叠为网络失败（引用传输层原因）");
    check(WebSearchRules::terminalFailure(false, false, 503, QStringLiteral("conn reset"), false)
              .contains(QStringLiteral("503")),
          "websearch: 有 HTTP 状态的 5xx 折叠为状态文案（非传输层原因）");

    // 非 2xx：403 已走分级文案（"refused…check the plan/permissions"），通用分支改由 500 钉
    const QString http = WebSearchRules::terminalFailure(false, false, 500, QString(), false);
    check(http.contains(QStringLiteral("500")), "websearch: 非 2xx 文案携带状态码");
    check(http.contains(QStringLiteral("redirects are not followed")),
          "websearch: 未分级状态仍声明不跟随重定向（与 web_fetch 的登记偏差可见）");
    // 分级文案：模型下一步动作随状态不同，裸状态码会诱导它做错的那一步
    check(WebSearchRules::terminalFailure(false, false, 401, QString(), false)
              .contains(QStringLiteral("webSearchApiKey")),
          "websearch: 401 指向要修的键（不是让它重试）");
    check(WebSearchRules::terminalFailure(false, false, 403, QString(), false)
              .contains(QStringLiteral("format=json")),
          "websearch: 403 提示 searxng 的 json 开关（自建实例的常见原因）");
    check(WebSearchRules::terminalFailure(false, false, 429, QString(), false, 30)
              .contains(QStringLiteral("30 seconds")),
          "websearch: 429 带 Retry-After 秒数");
    check(WebSearchRules::terminalFailure(false, false, 429, QString(), false)
              .contains(QStringLiteral("retry later")),
          "websearch: 429 无 Retry-After 时明确「稍后」而非立刻重试");
    check(WebSearchRules::terminalFailure(false, false, 402, QString(), false)
              .contains(QStringLiteral("quota")),
          "websearch: 402 读作配额/付费问题");
    // 优先级不被分级打断：溢出与超时仍先于状态码
    check(WebSearchRules::terminalFailure(true, false, 429, QString(), false, 10)
              .contains(QStringLiteral("larger than")),
          "websearch: 溢出仍优先于 429 分级");

    // 200 但 transport 报错
    check(WebSearchRules::terminalFailure(false, false, 200, QStringLiteral("eof"), true)
              .contains(QStringLiteral("eof")),
          "websearch: headers 成功但传输层反对 → 网络失败");

    // 干净 200 → 空串（走成功路径）
    check(WebSearchRules::terminalFailure(false, false, 200, QString(), false).isEmpty(),
          "websearch: 干净 200 不折叠");
    // 恰在上限不触发溢出（边界与 web_fetch 同源）
    check(AgentConst::kWebMaxBytes > 0, "websearch: 字节闸常量为正（引用同源）");
}

// ---- 组 10b：Retry-After 双形态解析（纯函数，时钟由入参给）----

void testRetryAfter()
{
    const qint64 now = 1700000000000LL;   // 整秒锚点：断言不读真实时钟
    check(WebSearchRules::retryAfterSeconds(QString(), now) == -1,
          "retryafter: 缺头 = 没有承诺（-1，不是 0）");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral("   "), now) == -1,
          "retryafter: 空白头同上");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral("120"), now) == 120,
          "retryafter: delta-seconds 直取");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral(" 45 "), now) == 45,
          "retryafter: 前后空白容忍");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral("0"), now) == 0,
          "retryafter: 0 是合法读数（立刻可重试），与 -1 的「不知道」区分开");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral("-5"), now) == -1,
          "retryafter: 负数不是承诺");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral("999999999"), now) == -1,
          "retryafter: 荒谬长（>24h）不采信，免得模型等一天");
    check(WebSearchRules::retryAfterSeconds(QStringLiteral("not a date"), now) == -1,
          "retryafter: 两种形态都解不出 → -1");

    const QString future = QDateTime::fromMSecsSinceEpoch(now + 60000).toString(Qt::RFC2822Date);
    check(WebSearchRules::retryAfterSeconds(future, now) == 60,
          "retryafter: HTTP-date 折算成秒");
    const QString past = QDateTime::fromMSecsSinceEpoch(now - 60000).toString(Qt::RFC2822Date);
    check(WebSearchRules::retryAfterSeconds(past, now) == -1,
          "retryafter: 已过期的时间点不是承诺（编造等待比说「稍后」更坏）");
}

// ---- 组 11：常量与键名契约 ----

void testConstantsAndKeys()
{
    check(AgentConst::kWebSearchProviderKey == QStringLiteral("webSearchProvider"),
          "websearch: provider 键名逐字");
    check(AgentConst::kWebSearchEndpointKey == QStringLiteral("webSearchEndpoint"),
          "websearch: endpoint 键名逐字");
    check(AgentConst::kWebSearchApiKeyKey == QStringLiteral("webSearchApiKey"),
          "websearch: apiKey 键名逐字");
    check(!AgentConst::kWebSearchProviderKey.contains(QLatin1Char('/')),
          "websearch: 键名是裸名（app/ 前缀由 scopedKey 统一拼）");
    check(AgentConst::kWebSearchBraveEndpoint.startsWith(QStringLiteral("https://")),
          "websearch: brave 默认端点 https");
    check(AgentConst::kWebSearchTavilyEndpoint.startsWith(QStringLiteral("https://")),
          "websearch: tavily 默认端点 https");
}

// ---- 组 12：备机判据（fallback 批）----
// 承重方向：① 只有 429/5xx 切换——401/403 是用户的 key 或实例设置、4xx 是请求本身、0 是本机网络，
// 切备机一样撞墙；② 切换后的终局文案必须同时说出「主机答了什么」与「备机为何失败」，且仍以
// Error: 开头（否则 isToolFailureText 会把一次失败搜索画成成功）；③ 备机配置门点名的是
// Fallback 三键，主机形态的字节输出不变（回归）。
void testFallbackRules()
{
    // fallbackUsable：Unknown 不入链（门已拦，这是第二把锁）；与主机同名不入链（同一份配额会再答一次 429）。
    check(!WebSearchRules::fallbackUsable(Provider::Brave, Provider::Unknown),
          "websearch: fallback Unknown 不可用");
    check(!WebSearchRules::fallbackUsable(Provider::Brave, Provider::Brave),
          "websearch: fallback 与主机同名不可用");
    check(WebSearchRules::fallbackUsable(Provider::Brave, Provider::Tavily),
          "websearch: 异名 fallback 可用");
    check(WebSearchRules::fallbackUsable(Provider::OpenWebSearch, Provider::Brave),
          "websearch: 默认后端作主机时 fallback 可用");

    // shouldFallback：429 与 5xx 族为真。
    check(WebSearchRules::shouldFallback(429), "websearch: 429 切备机");
    check(WebSearchRules::shouldFallback(500), "websearch: 500 切备机");
    check(WebSearchRules::shouldFallback(502), "websearch: 502 切备机");
    check(WebSearchRules::shouldFallback(503), "websearch: 503 切备机");
    check(WebSearchRules::shouldFallback(599), "websearch: 599 切备机（5xx 上界）");
    // 否定面：鉴权/权限/请求错/无响应/重定向/成功 都不切。
    check(!WebSearchRules::shouldFallback(401), "websearch: 401 不切（换后端修不了 key）");
    check(!WebSearchRules::shouldFallback(403), "websearch: 403 不切");
    check(!WebSearchRules::shouldFallback(404), "websearch: 404 不切");
    check(!WebSearchRules::shouldFallback(400), "websearch: 400 不切");
    check(!WebSearchRules::shouldFallback(600), "websearch: 600 不切（5xx 上界外）");
    check(!WebSearchRules::shouldFallback(0), "websearch: 无 HTTP 响应不切（本机网络，备机同一 socket）");
    check(!WebSearchRules::shouldFallback(302), "websearch: 3xx 不切");
    check(!WebSearchRules::shouldFallback(200), "websearch: 200 不切");

    // withFallbackNote：两件事一行说清，且 Error: 前缀恰一个（不得叠成 Error: Error:）。
    const QString note = WebSearchRules::withFallbackNote(
        WebSearchRules::httpStatusText(500, -1), Provider::Brave, 429, Provider::Tavily);
    check(startsWithError(note), "websearch: 备机终局文案以 Error: 开头");
    check(note.count(QStringLiteral("Error: ")) == 1,
          "websearch: 备机终局文案不叠 Error: 前缀");
    check(note.contains(QStringLiteral("brave answered HTTP 429")),
          "websearch: 备机终局文案点名主机与主机状态");
    check(note.contains(QStringLiteral("fallback tavily then failed")),
          "websearch: 备机终局文案点名备机");
    check(note.contains(QStringLiteral("500")), "websearch: 备机终局文案保留备机自己的状态");
    // 入参不带前缀的串也能组装（纯函数不假设调用方形态）。
    const QString bare = WebSearchRules::withFallbackNote(
        QStringLiteral("web_search request timed out"), Provider::OpenWebSearch, 503,
        Provider::Brave);
    check(bare.startsWith(QStringLiteral("Error: openwebsearch answered HTTP 503, fallback brave then failed: web_search request timed out")),
          "websearch: 无前缀入参的备机终局文案逐字");

    // fallbackNotConfiguredText：点名备机三键，并点名「清空即关闭」这条出路。
    const QString notConfigured =
        WebSearchRules::fallbackNotConfiguredText(QStringLiteral("X is empty"));
    check(startsWithError(notConfigured), "websearch: 备机配置门文案以 Error: 开头");
    check(notConfigured.startsWith(QStringLiteral("Error: web_search fallback is not configured: X")),
          "websearch: 备机配置门文案前缀 + 原从句");
    check(notConfigured.contains(QStringLiteral("webSearchFallbackProvider")),
          "websearch: 备机配置门文案点名 webSearchFallbackProvider");
    check(notConfigured.contains(QStringLiteral("clear webSearchFallbackProvider")),
          "websearch: 备机配置门文案点名清空即关闭");

    // configurationProblem(fallback=true)：从句点名 Fallback 键；默认形态字节不变（回归）。
    const QString keyClause =
        WebSearchRules::configurationProblem(QStringLiteral("brave"), QString(), QString(), true);
    check(keyClause.contains(QStringLiteral("webSearchFallbackApiKey")),
          "websearch: 备机缺 key 点名 webSearchFallbackApiKey");
    check(!keyClause.contains(QStringLiteral("webSearchApiKey")),
          "websearch: 备机缺 key 不点主机键");
    check(WebSearchRules::configurationProblem(QStringLiteral("searxng"), QString(), QString(), true)
              .contains(QStringLiteral("webSearchFallbackEndpoint")),
          "websearch: 备机 searxng 缺 endpoint 点名 webSearchFallbackEndpoint");
    const QString typoClause =
        WebSearchRules::configurationProblem(QStringLiteral("brave2"), QString(), QString(), true);
    check(typoClause.contains(QStringLiteral("webSearchFallbackProvider \"brave2\"")),
          "websearch: 备机拼错点名 webSearchFallbackProvider 与原值");
    check(typoClause.contains(QStringLiteral("not one of")),
          "websearch: 备机拼错从句保持 not one of 形态");
    check(WebSearchRules::configurationProblem(QStringLiteral("openwebsearch"), QString(), QString(), true).isEmpty(),
          "websearch: 备机 openwebsearch 免凭据放行");
    check(WebSearchRules::configurationProblem(QStringLiteral("brave"), QString(), QString())
              == QStringLiteral("webSearchApiKey is empty (required for brave)"),
          "websearch: 主机配置门默认形态逐字不变（回归）");

    // 备机三键名逐字（config.json 契约）。
    check(AgentConst::kWebSearchFallbackProviderKey == QStringLiteral("webSearchFallbackProvider"),
          "websearch: fallback provider 键名逐字");
    check(AgentConst::kWebSearchFallbackEndpointKey == QStringLiteral("webSearchFallbackEndpoint"),
          "websearch: fallback endpoint 键名逐字");
    check(AgentConst::kWebSearchFallbackApiKeyKey == QStringLiteral("webSearchFallbackApiKey"),
          "websearch: fallback apiKey 键名逐字");
}

} // namespace

// HTTP-date 形态（IMF-fixdate，RFC 9110 §5.7.1 服务器**必须**发的形态）以 GMT 收尾；Qt 的
// RFC2822Date 只认 ±hhmm，不归一则整条 HTTP-date 分支是死码（旧用例用 toString 自产 +0800 才绿）。
void testRetryAfterHttpDate()
{
    const qint64 now = QDateTime(QDate(2025, 1, 1), QTime(12, 0, 0), Qt::UTC).toMSecsSinceEpoch();
    TestHarness::check(WebSearchRules::retryAfterSeconds(
                           QStringLiteral("Wed, 01 Jan 2025 12:00:30 GMT"), now) == 30,
                       "retry-after: IMF-fixdate GMT parses (server-mandated form)");
    TestHarness::check(WebSearchRules::retryAfterSeconds(
                           QStringLiteral("Wed, 01 Jan 2025 12:00:30 UTC"), now) == 30,
                       "retry-after: UTC suffix parses");
    TestHarness::check(WebSearchRules::retryAfterSeconds(
                           QStringLiteral("Wed, 01 Jan 2025 12:00:30 gmt"), now) == 30,
                       "retry-after: suffix match is case-insensitive");
    TestHarness::check(WebSearchRules::retryAfterSeconds(
                           QStringLiteral("Wed, 01 Jan 2025 12:00:30 +0000"), now) == 30,
                       "retry-after: numeric zone form still parses");
    TestHarness::check(WebSearchRules::retryAfterSeconds(
                           QStringLiteral("Wed, 01 Jan 2025 11:00:00 GMT"), now) == -1,
                       "retry-after: past GMT date promises nothing");
    TestHarness::check(WebSearchRules::retryAfterSeconds(
                           QStringLiteral("Wed, 01 Jan 2025 12:00:30 GMT-ish"), now) == -1,
                       "retry-after: trailing garbage is not a date");
}

// max_results 的 double 域钳位 + openwebsearch 信封 error 为字符串时的原话保真
void testMaxResultsClampAndDaemonError()
{
    check(WebSearchRules::maxResultsFromArg(QJsonValue(2147483648.0)) == AgentConst::kWebSearchMaxResultsMax,
          "maxResultsFromArg: beyond-int clamps to max (no UB)");
    check(WebSearchRules::maxResultsFromArg(QJsonValue(3.0)) == 3, "maxResultsFromArg: in-range unchanged");
    QVector<WebSearchRules::SearchResult> results;
    QString clause;
    const QByteArray envelope = R"({"status":"error","error":"quota exceeded"})";
    check(!WebSearchRules::parseResponse(WebSearchRules::Provider::OpenWebSearch, envelope, &results, &clause)
              && clause.contains(QStringLiteral("quota exceeded")),
          "parseResponse: openwebsearch string-form error keeps the daemon's words");
}

int tst_websearchrules()
{
    const int before = TestHarness::failCount();

    testProviderNames();
    testConfigurationGate();
    testNotConfiguredText();
    testMaxResultsFromArg();
    testQueryGate();
    testSearxngUrl();
    testBuildRequestBrave();
    testBuildRequestTavily();
    testBuildRequestSearxng();
    testBuildRequestOpenWebSearch();
    testResponseGate();
    testParseResponseBrave();
    testParseResponseFlat();
    testParseResponseOpenWebSearch();
    testParseResponseFailures();
    testFormatReceipt();
    testFormatReceiptBudget();
    testTerminalFailure();
    testRetryAfter();
    testRetryAfterHttpDate();
    testMaxResultsClampAndDaemonError();
    testConstantsAndKeys();
    testFallbackRules();

    return TestHarness::failCount() - before;
}
