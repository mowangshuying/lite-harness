#include "McpManager.h"

#include "LiteLog.h"
#include "McpProtocol.h"
#include "ToolNames.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QProcess>
#include <QTimer>

// MCP 机制引擎实现（lcc s14 7b4ac1c + 1ea152e 移植；逐字文案与校验语义对照
// 3rdparty/lcc mcp_manager.py，偏差登记见 McpManager.h 头注释）。

namespace {

// 净化用正则（lcc normalize_mcp_name :63-71 的 re.sub(r"[^a-zA-Z0-9_-]", "_", name)）：
// 静态构造一次，MSVC /W4 下 const 且进程级只读，无线程问题（全仓零线程原则）。
const QRegularExpression &sanitizeRe()
{
    static const QRegularExpression re(QStringLiteral("[^a-zA-Z0-9_-]"));
    return re;
}

// 策略字面量单源（fail-closed 的两个终值；宿主权限钩子比较 "allow" 同源字面量）。
const QLatin1String kPolicyAllow("allow");
const QLatin1String kPolicyConfirm("confirm");

// 拼名总长上限（lcc assemble :143-146：> 64 raise）。
constexpr int kMcpNameMaxLen = 64;

} // namespace

QString McpManager::normalizeName(const QString &name, QString *error)
{
    // lcc :63-71：非白名单字符一律换 '_'；结果空串视为非法（名字全由非法字符组成时）。
    QString safe = name;
    safe.replace(sanitizeRe(), QStringLiteral("_"));
    if (safe.isEmpty())
    {
        if (error)
            *error = QStringLiteral("MCP names cannot normalize to an empty string");
        return QString();
    }
    return safe;
}

QString McpManager::hostPolicy(const QString &serverName, const QString &rawToolName)
{
    // lcc MCP_HOST_POLICY :38-52 的转译：键为 (server 原始名, tool 原始名) → "allow"|"confirm"。
    // 授权只认本表，绝不认 server 自述 annotations（readOnlyHint/destructiveHint 等——组装期
    // 即丢弃，见偏差7）。当前表刻意为空（偏差3：lcc 的 4 条 mock 条目随 mock server 一并弃），
    // 任何未登记键缺省 confirm（fail-closed），与 lcc 对未登记表键的行为逐字一致。
    // 真实 MCP server 接入时在此登记白名单条目。
    //
    // open-websearch 只放 `search` 一件，刻意**不放它那 5 个 fetch 工具**：
    // `fetchWebContent`/`fetchGithubReadme`/… 的 url 完全由模型给，走的是 server 自己的抓取栈，
    // 绕开了本仓 `WebRules` 的字面 IP SSRF 门与重定向逐跳门（`web_fetch` 正因只读 GET 才
    // 「权限门刻意不接」，这条豁免不能顺着 MCP 旁路漏出去）。缺省 confirm 即那道门。
    //
    // 键的 server 名取 config `app/mcpServers[].name`，改名即回落 confirm（fail-closed 的
    // 自然结果，不是 bug——白名单认的是「你登记的那个名字」）。
    static const QHash<QPair<QString, QString>, QString> policyTable = [] {
        QHash<QPair<QString, QString>, QString> t;
        t.insert(qMakePair(QStringLiteral("open-websearch"), QStringLiteral("search")),
                 QString(kPolicyAllow));
        return t;
    }();

    const auto it = policyTable.constFind(qMakePair(serverName, rawToolName));
    return it == policyTable.constEnd() ? QString(kPolicyConfirm) : it.value();
}

QString McpManager::registerServer(const McpServerDef &server)
{
    // 注册接缝校验：调用点是 `setServerDefinitions`（config `app/mcpServers` 灌入），
    // 非 stdio 的测试夹具也直连此口——「当前全仓零调用点」已随 s18.9 传输层落地失效，勿据此删校验。
    if (server.name.trimmed().isEmpty())
        return QStringLiteral("MCP server needs a non-empty name");

    QHash<QString, int> seen; // server 内原始名查重（lcc：Duplicate MCP tool name）
    for (const McpToolDef &tool : server.tools)
    {
        if (tool.rawName.isEmpty())
            return QStringLiteral("Every MCP tool needs a non-empty name");
        if (seen.contains(tool.rawName))
            return QStringLiteral("Duplicate MCP tool name on server '%1': '%2'")
                .arg(server.name, tool.rawName);
        seen.insert(tool.rawName, 1);
        // stdio 工具恒无 handler（调用走 executeTool 的异步特判，见 McpToolDef 注释）：
        // 「handler 缺失即拒」只对同步工具生效。放宽是有意偏差，登记在 McpToolDef。
        if (!tool.handler && !tool.async)
            return QStringLiteral("Missing MCP handler for tool '%1' on server '%2'")
                .arg(tool.rawName, server.name);
    }

    m_registry.insert(server.name, server); // 同名整体替换（lcc clients dict 赋值语义）
    return QString();
}

QString McpManager::connect(const QString &name)
{
    // lcc connect :97-124 逐字文案。
    if (m_connected.contains(name))
        return QStringLiteral("MCP server '%1' already connected").arg(name);

    // 一次 constFind 同时承担「存在性判定 + 取值」：原写法 contains() 再 value()，
    // 既查两遍哈希，value() 又按值返回整份 McpServerDef（tools + handlers 深拷一遍）。
    // 也避免引入「守卫在 append 之后」的中间态——早退路径与登记动作不再互相依赖。
    const auto defIt = m_registry.constFind(name);
    if (defIt == m_registry.constEnd())
    {
        // 未知名：报可用清单。空注册表回落 "(none)"（偏差6；lcc 拼 MOCK_SERVERS 键列）。
        QStringList available = m_registry.keys();
        available.sort();
        const QString availText =
            available.isEmpty() ? QStringLiteral("(none)") : available.join(QStringLiteral(", "));
        return QStringLiteral("Unknown server '%1'. Available: %2").arg(name, availText);
    }

    m_connected.append(name);
    const McpServerDef &def = *defIt;
    QStringList toolNames;
    for (const McpToolDef &tool : def.tools)
        toolNames.append(tool.rawName);
    const QString names = toolNames.join(QStringLiteral(", "));
    LOG_INFO << QStringLiteral("[mcp] connected: %1 -> %2").arg(name, names);
    return QStringLiteral("Connected to MCP server '%1'. Discovered %2 tools: %3")
        .arg(name)
        .arg(def.tools.size())
        .arg(names);
}

bool McpManager::assemble(const QStringList &baseToolNames, QString *error)
{
    // lcc assemble :126-198 的转译：发现期校验全保留，任何一项不过即置 error 返回 false，
    // 且**三个产物快照保持上一次成功组装的状态不变**（lcc 的 raise 发生在末尾替换之前）。
    // 名字碰撞检测 origins 溯源表：种子 = 内置工具名（lcc {tool["function"]["name"]:
    // "built-in tool '...'"}——我们的 base 是 OpenAI 信封，取 name 由宿主传入扁平清单，见参数注释）。
    QHash<QString, QString> origins;
    for (const QString &baseName : baseToolNames)
        origins.insert(baseName, QStringLiteral("built-in tool '%1'").arg(baseName));

    QJsonArray newTools;
    QHash<QString, McpToolHandler> newHandlers;
    QHash<QString, QString> newPolicies;

    for (const QString &serverName : m_connected)
    {
        // 一律按名现查 m_registry（不存指针/副本，防 rehash 悬垂）。已连名字查不到定义
        // = 注册表热替换/清空后的边缘态：防御性跳过并留日志（lcc clients 持对象引用无此态）。
        // 单次 constFind 同时承担「存在性判定 + 取值」：原写法 contains() 再 value() 是
        // 双查哈希，且 value() 按值返回整份 McpServerDef（tools + handlers 深拷一遍）。
        // 已连名字查不到定义 = 注册表热替换/清空后的边缘态：防御性跳过并留日志
        // （lcc clients 持对象引用无此态）。
        const auto defIt = m_registry.constFind(serverName);
        if (defIt == m_registry.constEnd())
        {
            LOG_WARN << QStringLiteral("[mcp] assembled server vanished from registry: %1").arg(serverName);
            continue;
        }
        const McpServerDef &def = *defIt;

        QString serverErr;
        const QString safeServer = normalizeName(def.name, &serverErr);
        if (safeServer.isEmpty())
        {
            if (error)
                *error = serverErr;
            return false;
        }

        for (const McpToolDef &tool : def.tools)
        {
            QString toolErr;
            const QString safeTool = normalizeName(tool.rawName, &toolErr);
            if (safeTool.isEmpty())
            {
                if (error)
                    *error = toolErr;
                return false;
            }

            // 拼名规则承重（lcc :141）：MCP_PREFIX + safe(server) + "__" + safe(tool)。
            const QString prefixed =
                ToolNames::MCP_PREFIX + safeServer + QStringLiteral("__") + safeTool;
            if (prefixed.size() > kMcpNameMaxLen)
            {
                if (error)
                    *error = QStringLiteral("MCP tool name is longer than 64 characters: %1").arg(prefixed);
                return false;
            }

            const QString origin =
                QStringLiteral("MCP tool '%1'/'%2'").arg(def.name, tool.rawName);
            if (origins.contains(prefixed))
            {
                // 归一后碰撞：两个不同原始名洗成同一拼名，或撞上内置工具名。静默覆盖
                // 会让调用打到错误出处，必须失败（lcc :152-161）。
                if (error)
                    *error = QStringLiteral("MCP tool name collision after normalization: '%1' maps both %2 and %3")
                                 .arg(prefixed, origins.value(prefixed), origin);
                return false;
            }
            origins.insert(prefixed, origin);

            // parameters 校验（lcc :163-173 inputSchema 校验的 OpenAI 域转译，偏差4）：
            // 必须是 object 形态 JSON Schema；缺 "type" 键视为 object（lcc schema.get("type",
            // "object") 缺省语义），显式非 "object" 拒绝。
            const QString schemaType = tool.parameters.value(QStringLiteral("type")).toString();
            if (!tool.parameters.isEmpty() && !schemaType.isEmpty()
                && schemaType != QLatin1String("object"))
            {
                if (error)
                    *error = QStringLiteral("Invalid input schema for %1").arg(origin);
                return false;
            }
            // 空 parameters 视为无参 object：补标准空 schema，避免下游 properties 缺键。
            QJsonObject parameters = tool.parameters;
            if (parameters.isEmpty())
            {
                parameters[QStringLiteral("type")] = QStringLiteral("object");
                parameters[QStringLiteral("properties")] = QJsonObject();
            }

            // OpenAI function 信封（lcc 产物是 Anthropic {name, description, input_schema}，
            // 此处外壳翻译为 lite 主循环口径，校验逻辑逐字保留——偏差4）。
            QJsonObject fn;
            fn[QStringLiteral("name")] = prefixed;
            fn[QStringLiteral("description")] = tool.description;
            fn[QStringLiteral("parameters")] = parameters;
            QJsonObject entry;
            entry[QStringLiteral("type")] = QStringLiteral("function");
            entry[QStringLiteral("function")] = fn;
            newTools.append(entry);

            // handler 绑定：按值捕获 tool.handler（lcc lambda 默认参数捕获防闭包晚绑定的
            // 同语义——迭代中不引用循环变量别名，快照替换前每条都已定格）。
            newHandlers.insert(prefixed, tool.handler);

            // 策略快照：键用**原始名**对查宿主表（非净化拼名，防 foo-bar/foo__bar 洗同名
            // 共用条目——lcc :38-52 注释的承重语义），值域 allow|confirm，未登记缺省 confirm。
            newPolicies.insert(prefixed, hostPolicy(def.name, tool.rawName));
        }
    }

    // 全部校验通过才整体替换三快照（lcc 末尾原子成对替换；失败路径已在上方 return，快照不动）。
    m_dynamicTools = newTools;
    m_dynamicHandlers = newHandlers;
    m_toolPolicies = newPolicies;
    return true;
}

McpToolHandler McpManager::handlerFor(const QString &prefixedName) const
{
    // 组装产物快照查询：未命中返回空 std::function，调用侧判 ! 后回 Unknown tool。
    return m_dynamicHandlers.value(prefixedName);
}

QString McpManager::toolPolicy(const QString &prefixedName) const
{
    // lcc policy_for :200-206：查快照，查不到一律 confirm（fail-closed——含从未组装过
    // 的幻觉名，也含组装失败回退到空快照后的任意 mcp__ 调用）。
    const auto it = m_toolPolicies.constFind(prefixedName);
    return it == m_toolPolicies.constEnd() ? QString(kPolicyConfirm) : it.value();
}

QString McpManager::systemPromptNote() const
{
    // lcc system_prompt_note :252-262：无已连 server 返回空串（lcc 返回 None，消费侧
    // join 前判空，语义等价）；有则只报 server 名单、保连接序，不报工具清单。
    if (m_connected.isEmpty())
        return QString();
    return QStringLiteral("Connected MCP servers: %1").arg(m_connected.join(QStringLiteral(", ")));
}

QString McpManager::runConnectMcp(const QString &serverName)
{
    // lcc run_connect_mcp :238-250 的转译（偏差5）：lcc 在此边界 try/except 把意外异常
    // 折叠为 "Error: ..." 字符串；lite 的 connect() 全路径失败均已折叠为返回字符串、无抛出
    // 面，边界保留只为 handler 入口兜住「参数缺失」这一类调用期输入错误。
    if (serverName.trimmed().isEmpty())
        return QStringLiteral("Error: connect_mcp requires a non-empty 'name'");
    return connect(serverName);
}

// ============================================================================
// s18.9 stdio 传输层（零线程：QProcess 信号 + QTimer 超时，无阻塞、无线程、无嵌套事件循环）
//
// 为什么 connect 必须异步：stdio 握手是「发 initialize → 等回包 → 发 initialized →
// 发 tools/list → 等回包」两拍，同步等回包只能阻塞 GUI 线程或起线程，两条都被仓规禁止。
// 所以 connect_mcp 走 executeTool 的异步特判（同 web_fetch/workflow/task 四个先例），
// 完成时经回调交还交模型的文本。
//
// 为什么 tools/call 也必须异步：McpToolHandler 是同步签名 QString(...)，MCP 的 tools/call
// 是请求-响应两拍，套不进同步 handler。所以 mcp__ 调用同样走异步特判、不进 handler 表，
// McpToolDef.handler 对 stdio 工具恒为空（注册接缝的放宽见 registerServer 处注释）。
//
// 收口红线：onComplete **恒被调用恰好一次**（启动失败/超时/进程退出/正常完成都收口）。
// 悬挂的 connect 会让 tool_use 永无配对 tool_result，下一请求 400——这条不是可选项。
// cancelAll 丢弃回调、不触发（析构窗口内不得有任何 emit，同 cancelSubAgent）。
// ============================================================================

namespace {

// 连接/调用超时（毫秒）。取值口径：30s 覆盖「server 冷启动 + 一次调用」的最常见慢情形
// （npm 包首次拉起常 10~20s）。无超时则悬挂请求永不收口，正是上面那条红线。
constexpr int kMcpTimeoutMs = 30000;

// 客户端自述（initialize 的 clientInfo）。版本串由宿主经 setClientVersion 注入，
// 本头不碰 LITE_VERSION 宏（纯头零 IO、零宏依赖的纪律）。
const QString kClientName = QStringLiteral("lite-harness");

} // namespace

struct McpManager::Conn
{
    QProcess *proc = nullptr;
    QString server;
    QString command;
    QStringList arguments;
    QByteArray buffer;                                   // 未完成的尾段（按 '\n' 分帧后剩余）
    QHash<int, std::function<void(QString)>> pending;    // 请求 id → tools/call 完成回调
    QHash<int, int> stage;                               // 请求 id → 握手阶段（0 initialize / 1 tools/list）
    QHash<QString, QString> prefixedRaw;                 // 拼名 → 原始工具名（调用期反查，认原始名）
    std::function<void(QString)> connectDone;
    QTimer *timer = nullptr;
    // 三个 latch 各管一件事，**勿合并**（s18.9 曾把前两者混进 `settled` 一个字段，于是握手
    // 成功即销毁进程、tools/call 恒被拒——stdio 异步路径当时零覆盖故未暴露，本轮独立探针实测坐实）：
    bool connectFired = false;                           // connect 回调是否已恒一次触发（成功/失败都算）
    bool alive = false;                                  // 握手成功且进程在跑 → 可接 tools/call
    bool settled = false;                                // 终局销毁是否已发生
};

void McpManager::setServerDefinitions(const QList<McpServerDef> &defs)
{
    // 装配期只灌定义、不起进程（同 WorkflowManager「构造不 mkdir」：装配期不产生副作用）。
    // 无 command 的条目被拒：stdio 无进程可起，收下它等于让 connect 永远报「未知名」，
    // 而真实原因是配置写错——必须在这里就说清楚，不能把配置错误洗成命名问题。
    for (const McpServerDef &def : defs)
    {
        if (def.command.trimmed().isEmpty())
        {
            LOG_WARN << QStringLiteral("[mcp] rejected definition '%1': no stdio command").arg(def.name);
            continue;
        }
        const QString err = registerServer(def);
        if (!err.isEmpty())
            LOG_WARN << QStringLiteral("[mcp] rejected definition: %1").arg(err);
    }
}

bool McpManager::hasPendingRequests() const
{
    for (const auto &conn : m_conns)
        if (conn && (!conn->pending.isEmpty() || conn->connectDone))
            return true;
    return false;
}

McpManager::~McpManager()
{
    cancelAll(); // 见头注释：析构期零 emit（回调丢弃），只杀进程、断引用环
}

void McpManager::cancelAll()
{
    // 收口 = 丢回调 + 杀进程。**回调被丢弃、不触发**（同 cancelSubAgent /
    // cancelActiveWebFetch 的析构窗口纪律）。
    for (auto &conn : m_conns)
    {
        if (!conn)
            continue;
        conn->connectDone = nullptr;
        conn->pending.clear();
        conn->stage.clear();
        if (conn->timer)
        {
            conn->timer->stop();
            conn->timer->deleteLater();
            conn->timer = nullptr;
        }
        if (conn->proc)
        {
            conn->proc->disconnect();  // 先断信号：kill 触发的 finished 不得再跑处理链
            conn->proc->kill();
            conn->proc->deleteLater();
            conn->proc = nullptr;
        }
        conn->settled = true;
    }
    m_conns.clear();
}

void McpManager::connectAsync(const QString &name, std::function<void(QString)> onComplete)
{
    // 前置判定与同步 connect() 逐字同源（文案一致，保证两条路径的模型可见输出不分叉）。
    if (m_connected.contains(name))
    {
        onComplete(QStringLiteral("MCP server '%1' already connected").arg(name));
        return;
    }
    const auto defIt = m_registry.constFind(name);
    if (defIt == m_registry.constEnd())
    {
        QStringList available = m_registry.keys();
        available.sort();
        const QString availText =
            available.isEmpty() ? QStringLiteral("(none)") : available.join(QStringLiteral(", "));
        onComplete(QStringLiteral("Unknown server '%1'. Available: %2").arg(name, availText));
        return;
    }
    const McpServerDef def = *defIt;
    if (def.command.trimmed().isEmpty())
    {
        onComplete(QStringLiteral("Error: MCP server '%1' has no stdio command configured").arg(name));
        return;
    }

    auto conn = std::make_shared<Conn>();
    conn->server = name;
    conn->command = def.command;
    conn->arguments = def.arguments;
    conn->connectDone = onComplete;
    m_conns.insert(name, conn);

    conn->proc = new QProcess();
    conn->proc->setProgram(conn->command);
    conn->proc->setArguments(conn->arguments);
    // 分帧纪律：stdout 是消息通道，stderr 是日志通道，**必须分离**。MergedChannels 会把
    // server 的日志混进 stdout，一条日志就把 JSON 流劈成两条解析，表现为「工具清单少几个」。
    conn->proc->setProcessChannelMode(QProcess::SeparateChannels);

    conn->timer = new QTimer();
    conn->timer->setSingleShot(true);

    // 发送口：进程不在跑就静默丢弃（收口路径已把 proc 置空/杀掉，此时不该再写）。
    const QProcess *procConst = conn->proc;
    auto send = [conn](const QByteArray &frame) {
        if (conn->proc && conn->proc->state() == QProcess::Running)
            conn->proc->write(frame);
    };

    // 终局销毁：恒一次。flushPending=true 时把该 conn 所有在途 tools/call 以同一文本收口
    // （连接死了，挂在它上面的调用也必须有个说法，不能留悬挂回调）。
    // **只用于失败/退出/超时**——握手成功走 finishConnect，不走这里（见其注释）。
    auto settle = [this, conn](const QString &text, bool flushPending) {
        if (conn->settled)
            return;
        conn->settled = true;
        conn->alive = false;
        conn->connectFired = true;          // 此后 finishConnect 必须成为 no-op（回调恒一次）
        // 死连接的动态工具下一轮就从池里消失，否则模型持续看到调不动的工具。
        m_connected.removeAll(conn->server);
        if (conn->timer)
        {
            conn->timer->stop();
            conn->timer->deleteLater();
            conn->timer = nullptr;
        }
        if (flushPending)
        {
            const QHash<int, std::function<void(QString)>> inFlight = conn->pending;
            conn->pending.clear();
            for (const auto &cb : inFlight)
                if (cb)
                    cb(text);
        }
        const std::function<void(QString)> done = std::exchange(conn->connectDone, nullptr);
        if (done)
            done(text);
        if (conn->proc)
        {
            conn->proc->disconnect();
            conn->proc->close();
            conn->proc->deleteLater();
            conn->proc = nullptr;
        }
    };

    // 握手成功的收口：**只结 connect 这一拍，绝不销毁进程**——stdio server 是长驻会话，
    // 后续 tools/call 还要复用同一条 stdin/stdout。s18.9 误用 settle() 收这条路径，等于
    // 一连上就把进程关掉，之后每次 tools/call 都被守卫拒成「is not connected」
    // （本轮用独立探针编译本仓生产代码连真 server 实测坐实；当时 stdio 异步路径零覆盖）。
    auto finishConnect = [conn](const QString &text) {
        if (conn->connectFired)
            return;
        conn->connectFired = true;
        conn->alive = true;
        if (conn->timer)
            conn->timer->stop();            // 只停不删：tools/call 复用同一张定时器续期
        const std::function<void(QString)> done = std::exchange(conn->connectDone, nullptr);
        if (done)
            done(text);
    };

    // 单帧处理：先按握手阶段配对，再按 tools/call 配对；两者都不中即忽略（通知/进度/日志）。
    auto handleFrame = [this, conn, send, settle, finishConnect](const QString &frame) {
        bool ok = false;
        const QJsonObject obj = McpProtocol::parseFrame(frame, &ok);
        if (!ok)
            return; // 非 JSON 行（server 打了裸日志到 stdout）整行丢弃，不毁流
        const int id = McpProtocol::frameId(obj);
        const QString err = McpProtocol::errorText(obj);

        const int st = conn->stage.value(id, -1);
        if (st >= 0)
        {
            conn->stage.remove(id);
            if (!err.isEmpty())
            {
                settle(QStringLiteral("Error: connect failed: %1").arg(err), true);
                return;
            }
            if (st == 0)
            {
                // 握手第二拍：先按规范发 initialized 通知，再要工具清单
                send(McpProtocol::notificationFrame(QStringLiteral("notifications/initialized"),
                                                    QJsonObject()));
                const int listId = m_nextRequestId++;
                conn->stage.insert(listId, 1);
                send(McpProtocol::requestFrame(listId, QStringLiteral("tools/list"), QJsonObject()));
                return;
            }
            // tools/list 回包：填注册表（工具标 async，handler 恒空）+ 登记已连 + 建反查表
            const QList<McpProtocol::DiscoveredTool> found =
                McpProtocol::toolsFromListResult(obj.value(QStringLiteral("result")).toObject());
            McpServerDef newDef;
            newDef.name = conn->server;
            newDef.command = conn->command;
            newDef.arguments = conn->arguments;
            newDef.stdio = true;
            for (const McpProtocol::DiscoveredTool &t : found)
            {
                McpToolDef d;
                d.rawName = t.rawName;
                d.description = t.description;
                d.parameters = t.parameters;
                d.async = true;
                newDef.tools.append(d);
            }
            const QString regErr = registerServer(newDef);
            if (!regErr.isEmpty())
            {
                settle(QStringLiteral("Error: %1").arg(regErr), true);
                return;
            }
            QStringList toolNames;
            QHash<QString, QString> prefixedRaw;
            for (const McpToolDef &tool : newDef.tools)
            {
                toolNames.append(tool.rawName);
                const QString safeServer = normalizeName(newDef.name, nullptr);
                const QString safeTool = normalizeName(tool.rawName, nullptr);
                prefixedRaw.insert(ToolNames::MCP_PREFIX + safeServer + QStringLiteral("__") + safeTool,
                                   tool.rawName);
            }
            conn->prefixedRaw = prefixedRaw;
            for (auto it = prefixedRaw.constBegin(); it != prefixedRaw.constEnd(); ++it)
                m_prefixedServer.insert(it.key(), conn->server);
            m_connected.append(conn->server);
            LOG_INFO << QStringLiteral("[mcp] connected: %1 -> %2").arg(conn->server, toolNames.join(QStringLiteral(", ")));
            finishConnect(QStringLiteral("Connected to MCP server '%1'. Discovered %2 tools: %3")
                              .arg(conn->server)
                              .arg(newDef.tools.size())
                              .arg(toolNames.join(QStringLiteral(", "))));
            return;
        }

        const auto pit = conn->pending.constFind(id);
        if (pit != conn->pending.constEnd())
        {
            const std::function<void(QString)> cb = conn->pending.value(id);
            conn->pending.remove(id);
            if (cb)
                cb(!err.isEmpty() ? err
                                  : McpProtocol::toolCallText(obj.value(QStringLiteral("result")).toObject()));
            // 超时表随在途请求走：仍有在途则**重启计时**续期（原 `!isActive()` 守卫下表仍在跑、
            // start 成 no-op，等于从未续期）；在途清空则停表——否则空闲连接在首调 30s 后被
            // timeout 分支无条件 settle 杀掉（健康连接被当超时，下一轮 assemble 工具消失）。
            if (conn->timer)
            {
                if (!conn->pending.isEmpty())
                    conn->timer->start(kMcpTimeoutMs);
                else
                    conn->timer->stop();
            }
        }
    };

    // **必须写 `QObject::connect`**：本 TU 在 McpManager 成员函数内，裸 `connect` 会解析成
    // 成员函数 `McpManager::connect(const QString&)`（lcc 移植留下的同步连接口）；Qt6 的
    // connect 是 QObject 静态成员、全局命名空间里没有它，写 `::connect` 同样编译不过。
    QObject::connect(conn->proc, &QProcess::readyReadStandardOutput, conn->proc, [conn, handleFrame]() {
        conn->buffer += conn->proc->readAllStandardOutput();
        // 分帧：只消费完整帧，尾段留在 buffer 等下一批字节（按字节数猜边界会劈消息）
        const QStringList frames = McpProtocol::completeFrames(conn->buffer, nullptr);
        const int lastNewline = conn->buffer.lastIndexOf('\n');
        conn->buffer = lastNewline < 0 ? conn->buffer : conn->buffer.mid(lastNewline + 1);
        for (const QString &f : frames)
            handleFrame(f);
    });

    QObject::connect(conn->proc, &QProcess::errorOccurred, conn->proc, [conn, settle](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            settle(QStringLiteral("Error: MCP server '%1' failed to start: %2")
                       .arg(conn->server, conn->proc ? conn->proc->errorString() : QString()),
                   true);
    });

    QObject::connect(conn->proc, &QProcess::finished, conn->proc, [conn, settle](int exitCode, QProcess::ExitStatus) {
        settle(QStringLiteral("Error: MCP server '%1' exited (code %2)").arg(conn->server).arg(exitCode),
               true);
    });

    QObject::connect(conn->timer, &QTimer::timeout, conn->timer, [conn, settle]() {
        settle(QStringLiteral("Error: MCP server '%1' timed out after %2s")
                   .arg(conn->server)
                   .arg(kMcpTimeoutMs / 1000),
               true);
    });

    const int initId = m_nextRequestId++;
    conn->stage.insert(initId, 0);
    conn->timer->start(kMcpTimeoutMs);
    conn->proc->start();
    send(McpProtocol::requestFrame(initId, QStringLiteral("initialize"),
                                   McpProtocol::initializeParams(kClientName, QString())));
}

void McpManager::callToolAsync(const QString &prefixedName, const QJsonObject &args,
                               std::function<void(QString)> onComplete)
{
    const QString server = m_prefixedServer.value(prefixedName);
    if (server.isEmpty())
    {
        onComplete(QStringLiteral("Unknown tool: %1").arg(prefixedName));
        return;
    }
    // 守卫认的是「握手成过且进程还活着」，不是 `settled`（后者现已只表示终局销毁发生过）。
    const auto conn = m_conns.value(server);
    if (!conn || !conn->proc || !conn->alive)
    {
        onComplete(QStringLiteral("Error: MCP server '%1' is not connected").arg(server));
        return;
    }
    const QString rawName = conn->prefixedRaw.value(prefixedName);
    if (rawName.isEmpty())
    {
        onComplete(QStringLiteral("Unknown tool: %1").arg(prefixedName));
        return;
    }

    const int id = m_nextRequestId++;
    conn->pending.insert(id, onComplete);
    QJsonObject params;
    params[QStringLiteral("name")] = rawName;
    params[QStringLiteral("arguments")] = args;
    if (conn->proc->state() == QProcess::Running)
        conn->proc->write(McpProtocol::requestFrame(id, QStringLiteral("tools/call"), params));
    if (!conn->timer->isActive())
        conn->timer->start(kMcpTimeoutMs);
}
