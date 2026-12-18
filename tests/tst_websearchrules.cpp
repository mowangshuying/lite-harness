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
              && WebSearchRules::providerName(Provider::Unknown) == QStringLiteral("unknown"),
          "websearch: providerName 往返一致（回执 Provider: 行单源）");
}

// ---- 组 2：配置门（fail-closed 承重面）----

void testConfigurationGate()
{
    // provider 键缺失/未知
    check(!WebSearchRules::configurationProblem(QString(), QString(), QString()).isEmpty(),
          "websearch: provider 空 → 配置门拦截");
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
    check(WebSearchRules::searxngSearchUrl(QStringLiteral("http://h:8888"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 裸基址补 /search");
    check(WebSearchRules::searxngSearchUrl(QStringLiteral("http://h:8888/"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 尾斜线归一后补 /search（不双补）");
    check(WebSearchRules::searxngSearchUrl(QStringLiteral("http://h:8888//"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 多个尾斜线全剥");
    check(WebSearchRules::searxngSearchUrl(QStringLiteral("http://h:8888/search"))
              == QStringLiteral("http://h:8888/search"),
          "websearch: 已带 /search 不再追加");
    check(WebSearchRules::searxngSearchUrl(QStringLiteral("http://h:8888/SEARCH/"))
              == QStringLiteral("http://h:8888/SEARCH"),
          "websearch: /search 大小写不敏感识别（只剥尾斜线不改写路径）");
    check(WebSearchRules::searxngSearchUrl(QStringLiteral("http://h:8888/searxng"))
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

    // 非 2xx
    const QString http = WebSearchRules::terminalFailure(false, false, 403, QString(), false);
    check(http.contains(QStringLiteral("403")), "websearch: 非 2xx 文案携带状态码");
    check(http.contains(QStringLiteral("redirects are not followed")),
          "websearch: 状态文案声明不跟随重定向（与 web_fetch 的登记偏差可见）");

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

} // namespace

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
    testResponseGate();
    testParseResponseBrave();
    testParseResponseFlat();
    testParseResponseFailures();
    testFormatReceipt();
    testFormatReceiptBudget();
    testTerminalFailure();
    testConstantsAndKeys();

    return TestHarness::failCount() - before;
}
