// s14 MCP 工具机制层单测（lcc s14 7b4ac1c 移植对照）：直接 include 生产头，测真实编译产物。
//
// 覆盖：normalizeName 净化与空名错误（含 error nullptr 容错）、hostPolicy 缺省
// fail-closed 与 open-websearch 登记条目（search=allow / fetch 类仍 confirm）、
// stdio 生命周期三 latch 结构守卫（connectFired/alive/settled 分开，读源码）、
// registerServer 四道校验、connect 三态文案（含 Available 排序与
// "(none)" 回落）、assemble 拼名/OpenAI 信封/schema 补型/三类错误与快照原子性、
// toolPolicy 快照语义、handlerFor 命中与未命中、systemPromptNote、runConnectMcp 边界。
// 纯引擎零夹具：不依赖 LITE_TEST_TMPROOT；结构守卫组依赖 LITE_REPO_ROOT（取不到即诚实 skip）。

#include "TestHarness.h"

#include "McpManager.h"
#include "ToolNames.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

// 造一个带 handler 的合法工具定义（测试夹具，减少样板）
McpToolDef makeTool(const QString &rawName, const QString &ret = QStringLiteral("ok"),
                    const QJsonObject &parameters = QJsonObject())
{
    McpToolDef t;
    t.rawName = rawName;
    t.parameters = parameters;
    t.handler = [ret](const QJsonObject &) { return ret; };
    return t;
}

// 造一个 object 型 parameters（assemble schema 校验的合法输入）
QJsonObject objectSchema()
{
    QJsonObject p;
    p[QStringLiteral("type")] = QStringLiteral("object");
    p[QStringLiteral("properties")] = QJsonObject{};
    return p;
}

void testNormalizeName()
{
    QString err;
    const QString n = McpManager::normalizeName(QStringLiteral("docs-server.v2 beta"), &err);
    TestHarness::check(n == QStringLiteral("docs-server_v2_beta"),
                       "normalizeName: 非法字符→下划线，合法字符保留");
    TestHarness::check(err.isEmpty(), "normalizeName: 合法名不置 error");

    // 净化后是 "____" 而非空——lcc 只对「净化结果为空串」报错，全下划线合法
    const QString cn = McpManager::normalizeName(QStringLiteral("中文名字"), &err);
    TestHarness::check(cn == QStringLiteral("____") && err.isEmpty(),
                       "normalizeName: 非 ASCII 逐字符替换为下划线");

    const QString e = McpManager::normalizeName(QStringLiteral(""), &err);
    TestHarness::check(e.isEmpty()
                           && err == QStringLiteral("MCP names cannot normalize to an empty string"),
                       "normalizeName: 空名报错文案与 lcc 逐字一致");

    // error 出参传 nullptr 不得崩溃（容错约定）
    TestHarness::check(McpManager::normalizeName(QStringLiteral(""), nullptr).isEmpty(),
                       "normalizeName: error 出参可为 nullptr");
}

void testHostPolicy()
{
    // 未登记一律 confirm（fail-closed）：授权只认宿主策略表，绝不认 server 自述 annotations
    TestHarness::check(McpManager::hostPolicy(QStringLiteral("any"), QStringLiteral("tool"))
                           == QStringLiteral("confirm"),
                       "hostPolicy: 未登记一律 confirm，缺省拒绝直放");
    // open-websearch 已登记：只放 search 一件（本机 daemon、只读检索、免凭据）
    TestHarness::check(McpManager::hostPolicy(QStringLiteral("open-websearch"),
                                              QStringLiteral("search"))
                           == QStringLiteral("allow"),
                       "hostPolicy: open-websearch 的 search 已登记 allow");
    // 它那 5 个 fetch 工具刻意留在 confirm：url 全由模型给、走 server 自己的抓取栈，
    // 绕开 WebRules 的字面 IP SSRF 门与重定向逐跳门——web_fetch 的「只读 GET 故不接权限门」
    // 豁免不能顺着 MCP 旁路漏出去。
    TestHarness::check(McpManager::hostPolicy(QStringLiteral("open-websearch"),
                                              QStringLiteral("fetchWebContent"))
                           == QStringLiteral("confirm"),
                       "hostPolicy: open-websearch 的 fetch 类仍 confirm（SSRF 旁路防线）");
    // 换名即回落 confirm：白名单认的是登记时那个 server 名，改名不得继承授权
    TestHarness::check(McpManager::hostPolicy(QStringLiteral("open-websearch2"),
                                              QStringLiteral("search"))
                           == QStringLiteral("confirm"),
                       "hostPolicy: server 改名不继承 allow（缺省 fail-closed）");
}

// ---- stdio 生命周期 latch 结构守卫（读源码，同 tst_bubbleledger 先例）----
//
// 为什么必须是结构断言而不是行为断言：connectAsync/callToolAsync 是 QProcess 信号 + QTimer
// 两拍，需要事件循环，而 tests/main.cpp 是裸 int main() 无 QCoreApplication——行为测不了。
// s18.9 正是因此零覆盖：握手成功路径误调 settle()（终局销毁：关进程 + proc=nullptr），
// 于是 callToolAsync 的守卫恒真，**每次 tools/call 都回「is not connected」**——MCP 工具
// 看得见、永远调不动。本轮用独立探针编译本仓生产代码连真 server 才暴露。
// 修法是把三个语义拆成三个 latch，此处钉住拆开的形态不被「顺手合并回去」。
void testStdioLifecycleLatches()
{
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty())
    {
        TestHarness::skip("mcpmanager: SKIP (LITE_REPO_ROOT not injected at configure time)\n");
        return;
    }
    QFile f(root + QLatin1Char('/') + QStringLiteral("src/McpManager.cpp"));
    if (!f.open(QIODevice::ReadOnly))
    {
        TestHarness::skip("mcpmanager: SKIP (src/McpManager.cpp unreadable)\n");
        return;
    }
    const QString src = QString::fromUtf8(f.readAll());
    f.close();
    TestHarness::check(!src.isEmpty(), "mcpmanager: McpManager source is non-empty");

    // ① 三个 latch 各自独立存在（合并即回归）
    TestHarness::check(src.contains(QStringLiteral("bool connectFired = false;")),
                       "mcpmanager: connectFired latch 在（connect 回调恒一次）");
    TestHarness::check(src.contains(QStringLiteral("bool alive = false;")),
                       "mcpmanager: alive latch 在（握手成过且进程活着）");
    TestHarness::check(src.contains(QStringLiteral("bool settled = false;")),
                       "mcpmanager: settled latch 在（终局销毁发生过）");

    // ② 成功收口必须是 finishConnect，不是 settle——本批 bug 的承重一行。
    //    **必须按完整 token 匹配**：`Connected to MCP server` 这句在同步 connect() 里也出现，
    //    按 indexOf 首命中会锚到同步路径 → 断言假红（本轮实测踩过，故改整串锚定）。
    TestHarness::check(
        src.contains(QStringLiteral("finishConnect(QStringLiteral(\"Connected to MCP server")),
        "mcpmanager: 握手成功走 finishConnect（不销毁进程）");
    TestHarness::check(
        !src.contains(QStringLiteral("settle(QStringLiteral(\"Connected to MCP server")),
        "mcpmanager: 握手成功不得走 settle（回归即 tools/call 恒被拒）");

    // ③ callToolAsync 的守卫认 alive，不再认 settled。同理不按 `is not connected` 定位——
    //    该串也出现在本组上方注释里，首命中锚到注释。
    TestHarness::check(
        src.contains(QStringLiteral("!conn || !conn->proc || !conn->alive")),
        "mcpmanager: callToolAsync 守卫用 !conn->alive");
    TestHarness::check(
        !src.contains(QStringLiteral("!conn || !conn->proc || conn->settled")),
        "mcpmanager: callToolAsync 守卫不得回退到 settled");

    // ④ finishConnect 绝不关进程（长驻复用是这条路径的存在理由）
    const int fcAt = src.indexOf(QStringLiteral("auto finishConnect"));
    TestHarness::check(fcAt > 0, "mcpmanager: finishConnect 定义在");
    if (fcAt > 0)
    {
        const QString body = src.mid(fcAt, src.indexOf(QStringLiteral("};"), fcAt) - fcAt);
        TestHarness::check(!body.contains(QStringLiteral("proc->close()"))
                               && !body.contains(QStringLiteral("proc->kill()")),
                           "mcpmanager: finishConnect 不关不杀进程（连接须活到 tools/call）");
        TestHarness::check(body.contains(QStringLiteral("conn->alive = true")),
                           "mcpmanager: finishConnect 置 alive");
        TestHarness::check(body.contains(QStringLiteral("std::exchange(conn->connectDone")),
                           "mcpmanager: finishConnect 用 exchange 收口（回调恒一次）");
    }

    // ⑤ settle 必须同时掐掉 alive 并认领 connectFired（否则成功收口能被失败收口二次触发）
    const int stAt = src.indexOf(QStringLiteral("auto settle"));
    if (stAt > 0)
    {
        const QString body = src.mid(stAt, src.indexOf(QStringLiteral("};"), stAt) - stAt);
        TestHarness::check(body.contains(QStringLiteral("conn->alive = false")),
                           "mcpmanager: settle 置 alive=false（死连接不再接单）");
        TestHarness::check(body.contains(QStringLiteral("conn->connectFired = true")),
                           "mcpmanager: settle 认领 connectFired（恒一次跨两条收口路径）");
    }

    // ⑥ cancelAll 仍是「丢回调」族（析构窗口零 emit 红线未破）
    const int caAt = src.indexOf(QStringLiteral("void McpManager::cancelAll"));
    if (caAt > 0)
    {
        const QString body = src.mid(caAt, src.indexOf(QStringLiteral("m_conns.clear()"), caAt) - caAt);
        TestHarness::check(body.contains(QStringLiteral("conn->connectDone = nullptr")),
                           "mcpmanager: cancelAll 丢 connect 回调（零 emit 族）");
        TestHarness::check(body.contains(QStringLiteral("conn->pending.clear()")),
                           "mcpmanager: cancelAll 丢在途 tools/call 回调（零 emit 族）");
    }
}

void testRegisterServer()
{
    McpManager m;

    McpServerDef bad;
    bad.name = QStringLiteral("  ");
    TestHarness::check(!m.registerServer(bad).isEmpty(), "registerServer: server 名空白报错");

    bad.name = QStringLiteral("docs");
    McpToolDef emptyName;
    emptyName.handler = [](const QJsonObject &) { return QString(); };
    bad.tools.append(emptyName);
    TestHarness::check(m.registerServer(bad).contains(QStringLiteral("non-empty name")),
                       "registerServer: 工具空名报错");

    bad.tools.clear();
    bad.tools.append(makeTool(QStringLiteral("search")));
    bad.tools.append(makeTool(QStringLiteral("search")));
    TestHarness::check(m.registerServer(bad).contains(QStringLiteral("Duplicate")),
                       "registerServer: server 内重名报错");

    bad.tools.clear();
    McpToolDef noHandler;
    noHandler.rawName = QStringLiteral("search");
    bad.tools.append(noHandler); // handler 为空 std::function
    TestHarness::check(m.registerServer(bad).contains(QStringLiteral("Missing MCP handler")),
                       "registerServer: handler 缺失报错");

    bad.tools.clear();
    bad.tools.append(makeTool(QStringLiteral("search")));
    TestHarness::check(m.registerServer(bad).isEmpty(), "registerServer: 合法注册返回空串");
    TestHarness::check(m.connect(QStringLiteral("docs")).startsWith(QStringLiteral("Connected to MCP server")),
                       "registerServer: 注册成功后 connect 可达");
}

void testConnectStates()
{
    McpManager m;
    // 空注册表：Unknown + Available (none)（偏差 6）
    TestHarness::check(m.connect(QStringLiteral("docs"))
                           == QStringLiteral("Unknown server 'docs'. Available: (none)"),
                       "connect: 空注册表回落 Available: (none)");

    McpServerDef beta;
    beta.name = QStringLiteral("beta");
    beta.tools.append(makeTool(QStringLiteral("t1"), QStringLiteral("x")));
    m.registerServer(beta);
    McpServerDef alpha;
    alpha.name = QStringLiteral("alpha");
    m.registerServer(alpha);

    // Available 列表按字典序（注册序 beta→alpha，展示序 alpha, beta）
    TestHarness::check(m.connect(QStringLiteral("zzz"))
                           == QStringLiteral("Unknown server 'zzz'. Available: alpha, beta"),
                       "connect: Unknown 文案按名排序列出可选项");

    TestHarness::check(m.connect(QStringLiteral("alpha"))
                           .startsWith(QStringLiteral("Connected to MCP server 'alpha'")),
                       "connect: 成功文案 Connected + Discovered");
    TestHarness::check(m.connect(QStringLiteral("alpha"))
                           == QStringLiteral("MCP server 'alpha' already connected"),
                       "connect: 重复连接短路 already connected");
}

void testAssembleHappyPath()
{
    McpManager m;
    QStringList base;
    base << QStringLiteral("bash") << QStringLiteral("read_file");

    // 未连接：assemble 成功且增量为空（空注册表逐字节等价现状）
    QString err;
    TestHarness::check(m.assemble(base, &err) && m.dynamicTools().isEmpty(),
                       "assemble: 无连接时增量为空且成功");

    McpServerDef def;
    def.name = QStringLiteral("docs");
    McpToolDef t = makeTool(QStringLiteral("search docs"), QStringLiteral("hit"), objectSchema());
    t.description = QStringLiteral("Search");
    def.tools.append(t);
    def.tools.append(makeTool(QStringLiteral("get_version"), QStringLiteral("v1"))); // 缺 type 视为 object
    m.registerServer(def);
    m.connect(QStringLiteral("docs"));

    TestHarness::check(m.assemble(base, &err) && err.isEmpty(), "assemble: 正常组装成功");
    TestHarness::check(m.dynamicTools().size() == 2, "assemble: 两工具进增量表");

    const QJsonObject tool0 = m.dynamicTools().at(0).toObject();
    TestHarness::check(tool0.value(QStringLiteral("type")).toString() == QStringLiteral("function"),
                       "assemble: OpenAI type=function 信封");
    const QJsonObject fn0 = tool0.value(QStringLiteral("function")).toObject();
    TestHarness::check(fn0.value(QStringLiteral("name")).toString()
                           == QStringLiteral("mcp__docs__search_docs"),
                       "assemble: 拼名 mcp__{server}__{tool}（净化后）");
    TestHarness::check(fn0.value(QStringLiteral("description")).toString() == QStringLiteral("Search"),
                       "assemble: description 透传");
    TestHarness::check(fn0.contains(QStringLiteral("parameters")),
                       "assemble: 字段名为 parameters（Anthropic→OpenAI 转译）");

    const QJsonObject fn1 = m.dynamicTools().at(1).toObject().value(QStringLiteral("function")).toObject();
    TestHarness::check(fn1.value(QStringLiteral("name")).toString()
                           == QStringLiteral("mcp__docs__get_version"),
                       "assemble: 第二工具拼名正确");
    TestHarness::check(fn1.value(QStringLiteral("parameters")).toObject()
                           .value(QStringLiteral("type")).toString()
                           == QStringLiteral("object"),
                       "assemble: 缺 type 视为 object");

    // 策略快照：未登记 → confirm
    TestHarness::check(m.toolPolicy(QStringLiteral("mcp__docs__search_docs")) == QStringLiteral("confirm"),
                       "toolPolicy: 快照缺省 confirm");
    // handler 绑定可调用
    const McpToolHandler h = m.handlerFor(QStringLiteral("mcp__docs__search_docs"));
    TestHarness::check(static_cast<bool>(h) && h(QJsonObject{}) == QStringLiteral("hit"),
                       "handlerFor: 命中并执行返回");
    TestHarness::check(!static_cast<bool>(m.handlerFor(QStringLiteral("mcp__docs__ghost"))),
                       "handlerFor: 未命中返回空 std::function");
    TestHarness::check(!static_cast<bool>(m.handlerFor(QStringLiteral("bash"))),
                       "handlerFor: 内置名不在动态表（不拦截 base 路由）");

    TestHarness::check(m.systemPromptNote() == QStringLiteral("Connected MCP servers: docs"),
                       "systemPromptNote: 已连清单只报 server 名");
}

void testAssembleFailureAtomicity()
{
    McpManager m;
    QStringList base;
    base << QStringLiteral("bash");

    McpServerDef good;
    good.name = QStringLiteral("ok");
    good.tools.append(makeTool(QStringLiteral("t")));
    m.registerServer(good);
    QString err;
    TestHarness::check(m.connect(QStringLiteral("ok")).startsWith(QStringLiteral("Connected")),
                       "assemble 前置: connect 成功");
    TestHarness::check(m.assemble(base, &err), "assemble 前置: 首个 server 组装成功");
    TestHarness::check(m.dynamicTools().size() == 1, "assemble 前置: 增量表 1 项");

    // 超长名触发 >64 错误（server 32 字符 + tool 53 字符 + 前缀与分隔 → 必然 >64）
    McpServerDef long1;
    long1.name = QStringLiteral("very_long_server_name_that_goes_on_past_thirty_chars");
    long1.tools.append(makeTool(QStringLiteral("tool_name_also_really_long_to_break_the_sixty_four_limit")));
    m.registerServer(long1);
    TestHarness::check(m.connect(long1.name).startsWith(QStringLiteral("Connected")),
                       "assemble 前置: 超长名 server 注册并连接");
    err.clear();
    TestHarness::check(!m.assemble(base, &err), "assemble: 超 64 字符名失败");
    TestHarness::check(err.startsWith(QStringLiteral("MCP tool name is longer than 64 characters")),
                       "assemble: 超长错误文案与 lcc 逐字一致");
    TestHarness::check(m.dynamicTools().size() == 1,
                       "assemble 原子性: 失败不触快照（仍为上次成功 1 项）");
    TestHarness::check(m.systemPromptNote().contains(QStringLiteral("ok")),
                       "assemble 原子性: connect 状态不受组装失败影响");

    // 净化后碰撞：两个 server 名净化后同名（"a.b" 与 "a_b" → "a_b"；
    // 注意 '-' 在 lcc 白名单 [a-zA-Z0-9_-] 内、「a-b」净化后不变、判不了撞名）
    McpManager m2;
    McpServerDef s1;
    s1.name = QStringLiteral("a.b");
    s1.tools.append(makeTool(QStringLiteral("x")));
    McpServerDef s2;
    s2.name = QStringLiteral("a_b");
    s2.tools.append(makeTool(QStringLiteral("x")));
    m2.registerServer(s1);
    m2.registerServer(s2);
    m2.connect(QStringLiteral("a.b"));
    m2.connect(QStringLiteral("a_b"));
    err.clear();
    TestHarness::check(!m2.assemble(base, &err)
                           && err.startsWith(QStringLiteral("MCP tool name collision after normalization"))
                           && err.contains(QStringLiteral("maps both")),
                       "assemble: 净化后碰撞报错（lcc 逐字文案）");

    // schema 校验：type 非 object
    McpManager m3;
    McpServerDef s3;
    s3.name = QStringLiteral("s");
    QJsonObject arrType;
    arrType[QStringLiteral("type")] = QStringLiteral("array");
    s3.tools.append(makeTool(QStringLiteral("c"), QStringLiteral("ok"), arrType));
    m3.registerServer(s3);
    m3.connect(QStringLiteral("s"));
    err.clear();
    TestHarness::check(!m3.assemble(base, &err)
                           && err.startsWith(QStringLiteral("Invalid input schema for")),
                       "assemble: parameters.type≠object 报错");

    // 与 base 毒名碰撞：base 里恰好已有同拼名 → origins 种子必须判撞
    McpManager m4;
    McpServerDef s4;
    s4.name = QStringLiteral("p");
    s4.tools.append(makeTool(QStringLiteral("q")));
    m4.registerServer(s4);
    m4.connect(QStringLiteral("p"));
    QStringList poisoned;
    poisoned << QStringLiteral("mcp__p__q");
    err.clear();
    TestHarness::check(!m4.assemble(poisoned, &err) && err.contains(QStringLiteral("built-in tool")),
                       "assemble: 与 base 工具拼名碰撞报错（origins 种子含 built-in 来源）");
}

void testToolPolicyDefaults()
{
    McpManager m;
    // 从未组装过：任何 mcp__ 名都缺省 confirm（fail-closed 的最后一道）
    TestHarness::check(m.toolPolicy(QStringLiteral("mcp__ghost__tool")) == QStringLiteral("confirm"),
                       "toolPolicy: 无快照时任何名缺省 confirm");
    // 空串名同样不为 allow
    TestHarness::check(m.toolPolicy(QString()) == QStringLiteral("confirm"),
                       "toolPolicy: 空名缺省 confirm");
}

void testRunConnectMcp()
{
    McpManager m;
    TestHarness::check(m.runConnectMcp(QStringLiteral("  "))
                           == QStringLiteral("Error: connect_mcp requires a non-empty 'name'"),
                       "runConnectMcp: 空名返回 Error: 前缀（判定为失败交还模型）");
    // 未注册名返回 Unknown server 文案——注意：不带 Error: 前缀，与 lcc run_connect_mcp
    // 逐字一致（lcc 只对异常加 Error:，connect 的 Unknown 是正常返回值回流不终止回合）。
    // isToolFailure 不判失败，属有意保真，勿顺手加前缀。
    TestHarness::check(m.runConnectMcp(QStringLiteral("nope")).startsWith(QStringLiteral("Unknown server")),
                       "runConnectMcp: 未注册名返回 Unknown server 文案（非 Error: 族）");
}

} // namespace

int tst_mcpmanager()
{
    const int before = TestHarness::failCount();
    testNormalizeName();
    testHostPolicy();
    testStdioLifecycleLatches();
    testRegisterServer();
    testConnectStates();
    testAssembleHappyPath();
    testAssembleFailureAtomicity();
    testToolPolicyDefaults();
    testRunConnectMcp();
    return TestHarness::failCount() - before;
}
