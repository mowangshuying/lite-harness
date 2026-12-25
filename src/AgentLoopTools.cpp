// 工具分发：executeTool 前置钩子链 → bash/task 异步特判 → handler 表同步路由 → onToolFinished 统一收口。
// handler 表（主循环 / 基础文件工具）与供 SubAgent、ChatSessionPage 友元复用的静态转发同处本文件。

#include "AgentLoop.h"

#include "AgentLoopInternal.h"
#include "SubAgent.h"
#include "ToolNames.h"
#include "BashRunner.h"
#include "AgentRecovery.h" // 工具成败判据单源（纯 QtCore；isToolFailure 转调）

#include <QJsonDocument>

// --- 跨编译单元共享的内部工具（声明见 AgentLoopInternal.h，定义归属见该头注释）---
namespace AgentLoopDetail
{
// 工具调用的关键参数摘要（lcc s02 tool_use info：bash→command、glob→pattern、文件工具→path；
// s05 起 todo_write 为固定文案；s06 起 task→prompt；s07 起 load_skill→name，对齐 lcc 日志语义）
QString toolSummary(const QString &toolName, const QJsonObject &args)
{
    if (toolName == ToolNames::BASH)
        return args.value(QStringLiteral("command")).toString();
    if (toolName == ToolNames::GLOB)
        return args.value(QStringLiteral("pattern")).toString();
    if (toolName == ToolNames::GREP)
        return args.value(QStringLiteral("pattern")).toString(); // 摘要取正则，同 glob 取模式
    if (toolName == ToolNames::READ_FILE || toolName == ToolNames::WRITE_FILE
        || toolName == ToolNames::EDIT_FILE)
        return args.value(QStringLiteral("path")).toString();
    if (toolName == ToolNames::RESTORE_FILE)
        return args.value(QStringLiteral("path")).toString(); // 摘要取路径，同文件三件套
    if (toolName == ToolNames::TODO_WRITE)
        return QStringLiteral("update task list"); // lcc s06 原文（hooks.py）已去掉末尾冒号
    if (toolName == ToolNames::TASK)
        return args.value(QStringLiteral("prompt")).toString();
    if (toolName == ToolNames::LOAD_SKILL)
        return args.value(QStringLiteral("name")).toString(); // lcc s07：摘要取技能名
    // lcc s10 任务图：create_task→subject；list_tasks→自拟固定短文本（仿 todo_write 风格，登记偏差）；
    // update/get/claim/complete_task→task_id（toolUseInfo 不加对应分支——lcc s10 hooks.py 字节不变）
    if (toolName == ToolNames::CREATE_TASK)
        return args.value(QStringLiteral("subject")).toString();
    if (toolName == ToolNames::LIST_TASKS)
        return QStringLiteral("task list");
    if (toolName == ToolNames::UPDATE_TASK || toolName == ToolNames::GET_TASK
        || toolName == ToolNames::CLAIM_TASK || toolName == ToolNames::COMPLETE_TASK)
        return args.value(QStringLiteral("task_id")).toString();
    // lcc s12 定时任务：摘要取 cron 表达式/固定短文本/job_id（仿 s10 风格，lcc 无对应钩子文案）
    if (toolName == ToolNames::SCHEDULE_CRON)
        return QStringLiteral("schedule cron ") + args.value(QStringLiteral("cron")).toString();
    if (toolName == ToolNames::LIST_CRONS)
        return QStringLiteral("cron list");
    if (toolName == ToolNames::CANCEL_CRON)
        return QStringLiteral("cancel cron ") + args.value(QStringLiteral("job_id")).toString();
    // lcc s13 Agent Teams：摘要取队友名/收件人/固定短文本（仿 s10/s12 风格，lcc 无对应钩子文案）
    if (toolName == ToolNames::SPAWN_TEAMMATE)
        return args.value(QStringLiteral("name")).toString();
    if (toolName == ToolNames::LIST_TEAMMATES)
        return QStringLiteral("teammate list");
    if (toolName == ToolNames::SEND_MESSAGE)
        return QStringLiteral("to ") + args.value(QStringLiteral("to")).toString();
    if (toolName == ToolNames::REQUEST_SHUTDOWN)
        return args.value(QStringLiteral("teammate")).toString();
    if (toolName == ToolNames::REQUEST_PLAN)
        return args.value(QStringLiteral("teammate")).toString();
    if (toolName == ToolNames::REVIEW_PLAN)
        return args.value(QStringLiteral("request_id")).toString();
    if (toolName == ToolNames::CREATE_WORKTREE)
        return args.value(QStringLiteral("name")).toString();
    if (toolName == ToolNames::CONNECT_MCP)
        return args.value(QStringLiteral("name")).toString(); // s14: 仿 load_skill 取 name（lcc 无对应，lite 自拟先例）
    if (toolName == ToolNames::WORKFLOW)
        return args.value(QStringLiteral("name")).toString(); // s16: 仿 connect_mcp 取工作流名作摘要（lcc s16 42a555d 工具名即参数）
    // the URL is what identifies a fetch, the way a path identifies a file read.
    if (toolName == ToolNames::WEB_FETCH)
        return args.value(QStringLiteral("url")).toString();
    // the query is what identifies a search, the way a URL identifies a fetch.
    if (toolName == ToolNames::WEB_SEARCH)
        return args.value(QStringLiteral("query")).toString();
    return QString();
}

// 工具调用的读取口径（声明见 AgentLoopInternal.h）：arguments 为流式拼装出的 JSON 字符串
QString callToolName(const QJsonObject &toolCall)
{
    return toolCall.value(QStringLiteral("function")).toObject()
               .value(QStringLiteral("name")).toString();
}

QString callToolArgsText(const QJsonObject &toolCall)
{
    return toolCall.value(QStringLiteral("function")).toObject()
               .value(QStringLiteral("arguments")).toString();
}

// 严格解析：空/纯空白 arguments 视作空对象（无参工具的合法路径，COMPACT/list_tasks 不受影响）；
// 非法 JSON 不再静默变空对象（此前空跑会带着缺字段的 args 误入 handler），改为在 errorText 里
// 给出回填文案并携带原始参数前 100 字符，便于模型自纠。
ToolCallView parseToolCall(const QJsonObject &toolCall)
{
    ToolCallView view;
    view.name = callToolName(toolCall);
    view.argsText = callToolArgsText(toolCall);
    if (view.argsText.trimmed().isEmpty())
        return view;

    QJsonParseError parseErr{};
    const QJsonDocument argsDoc = QJsonDocument::fromJson(view.argsText.toUtf8(), &parseErr);
    if (argsDoc.isObject())
    {
        view.args = argsDoc.object();
        return view;
    }
    view.errorText = QStringLiteral("Error: invalid tool arguments JSON (%1): %2")
                         .arg(parseErr.errorString(), view.argsText.left(100));
    return view;
}

// 宽容解析：非法/空一律得空对象，供钩子链与历史回放这类只读预览路径使用
QJsonObject parseToolArgsText(const QString &argsText)
{
    if (argsText.trimmed().isEmpty())
        return QJsonObject();
    return QJsonDocument::fromJson(argsText.toUtf8()).object();
}

QJsonObject callToolArgs(const QJsonObject &toolCall)
{
    return parseToolCall(toolCall).args;
}

QJsonObject makeToolResult(const QString &callId, const QString &content)
{
    QJsonObject toolResult;
    toolResult[QStringLiteral("role")] = QStringLiteral("tool");
    toolResult[QStringLiteral("tool_call_id")] = callId;
    toolResult[QStringLiteral("content")] = content;
    return toolResult;
}

QJsonArray snapshotMessages(const QVector<QJsonObject> &messages)
{
    QJsonArray snapshot;
    for (const QJsonObject &msg : messages)
        snapshot.append(msg);
    return snapshot;
}
} // namespace AgentLoopDetail

void AgentLoop::onToolFinished(const QJsonObject &toolCall, const QString &toolName,
                               const QString &summary, const QString &output)
{
    // 已被 stop()/析构中断则终止工具链
    if (!m_running)
        return;

    emit toolOutputReady(toolName, summary, output, !isToolFailure(output));

    // 构建 tool 结果消息回填上下文
    m_toolResultsReady.append(AgentLoopDetail::makeToolResult(
        toolCall.value(QStringLiteral("id")).toString(), output));

    runNextTool();
}

void AgentLoop::executeTool(const QJsonObject &toolCall,
                            const QHash<QString, ToolHandler> &handlers,
                            bool permissionGranted)
{
    // 解析工具名与参数（口径单源见 parseToolCall）：非法 arguments 直接以错误文本回填并结束本调用。
    const AgentLoopDetail::ToolCallView call = AgentLoopDetail::parseToolCall(toolCall);
    const QString toolName = call.name;
    const QJsonObject args = call.args;
    if (!call.ok())
    {
        // 摘要占位（第六轮审计 C8）：args 为空对象时 toolSummary 会渲染出空白卡片头，
        // 改取原始参数文本前 40 字符，让用户至少看得见模型提交了什么
        onToolFinished(toolCall, toolName,
                       QStringLiteral("%1: %2").arg(toolName, call.argsText.left(40)),
                       call.errorText);
        return;
    }
    const QString summary = AgentLoopDetail::toolSummary(toolName, args);

    // compact 工具（lcc s08）：loop.py 在 execute_tool 之前拦截（PreToolUse/PostToolUse 钩子
    // 均不运行、不追加 tool_result、不发卡片、不计入 used_todo）——此处同样在钩子链之前
    // 特判：仅置位并手动推进队列，压缩替换在批尾执行（见 runNextTool 的 flush 分支）
    if (toolName == ToolNames::COMPACT)
    {
        // 配对兜底：先回填一条 tool 结果进本批结果队列。成功路径整段历史被摘要替换、它随之消失
        // （与 lcc「不追加 tool_result」殊途同归）；摘要失败/超时走 done(原样) 时历史仍含本
        // tool_call——没有这条结果，下一请求即上游 400，且批尾已 persistHistory 落盘、之后每轮
        // 同样 400 直到重启回填。不发卡片、不计 used_todo 的口径不变。
        m_toolResultsReady.append(AgentLoopDetail::makeToolResult(
            toolCall.value(QStringLiteral("id")).toString(),
            QStringLiteral("(compact requested)")));
        m_compactRequested = true;
        runNextTool();
        return;
    }

    // PreToolUse 钩子链（lcc s04）：s03 的权限门移入内置 permission 钩子之后，此处只处理
    // 通用返回协议。triggerPreToolUseHooks 首个非空返回即短路（逐字对齐 lcc trigger_hooks）：
    // 1) 以 "ASK:" 开头 → 需询问：发 permissionRequired 并暂停队列，等 resolvePermission() 裁决
    //    （询问文案与 s03 逐字一致；ASK 前缀为 C++ 异步移植协议，lcc 为控制台同步 input）
    // 2) 非空且无 ASK 前缀 → 硬拒绝（deny 列表命中）：不询问直接拒绝，原因写进 tool_result
    // 3) 空 → 放行，进入执行路径
    // permissionGranted=true 为批准后的续跑路径：permission 钩子内部短路，其余钩子（日志）照常执行
    // 4) ASK 且 (toolName, reason) 已在会话级放行表 → 视同未命中询问规则，继续执行（本会话不再询问）。
    //    放行时被 ASK 短路掉的后置钩子不再补跑（至多少一行日志，登记为偏差）；deny 不带 ASK 前缀，不受影响。
    QString gate = triggerPreToolUseHooks(toolCall, permissionGranted);
    if (gate.startsWith(AgentLoopDetail::askPrefix()))
    {
        const QString reason = gate.mid(AgentLoopDetail::askPrefix().size());
        if (m_sessionAskAllowed.contains(AgentLoopDetail::askAllowedKey(toolName, reason)))
        {
            gate.clear();
        }
        else
        {
            m_awaitingPermission = true;
            m_pendingPermissionCall = toolCall;
            m_pendingPermissionReason = reason; // resolvePermission(allow, remember) 记表用
            emit permissionRequired(toolName, summary, reason);
            return; // 队列暂停：不回填、不请求，等用户裁决
        }
    }
    if (!gate.isEmpty())
    {
        onToolFinished(toolCall, toolName, summary, gate);
        return;
    }

    // 事前进行中信号（B3）：已通过权限门、即将真正执行——UI 据此先行落 live 工具卡。
    // compact 已在函数前部特判离开，硬拒绝/询问暂停路径不会到达此处；询问批准的
    // 续跑路径（permissionGranted=true）重走全链会再次到达，UI 端同名 live 卡幂等去重
    emit toolStarted(toolName, summary);

    // bash 走异步进程链（不进 handler 表：跨事件循环回填，表内只放同步工具）
    if (toolName == ToolNames::BASH)
    {
        // 后台任务分支（lcc s11 execute_tool 后台门）：run_in_background 严格 true 时转异步，
        // 占位文本立即闭合 tool_use↔tool_result 配对，真实结果由后续回合收割注入
        if (BackgroundTasksManager::shouldRunBackground(toolName, args))
        {
            const QString command = args.value(QStringLiteral("command")).toString();
            QString error;
            const QString taskId = m_backgroundTasks.start(
                command, toolCall.value(QStringLiteral("id")).toString(), &error);

            QString output;
            if (taskId.isEmpty())
            {
                // lcc s15 af26862 tools_manager.py 逐字失败文案族 "Error: Failed to start background
                // task: {Type}: {msg}"；lite 无 Python 异常类型概念，{Type} 省略（偏差登记）。
                // "Error:" 前缀天然被 isToolFailure 判失败（旧 "[Background task start error]" 判据随之删除）。
                // 本路径（起进程前校验失败）无进程可完成，不触发完成钩子——lcc 同样未达 worker 线程
                output = QStringLiteral("Error: Failed to start background task: %1").arg(error);
            }
            else
            {
                // lcc s15 af26862 tools_manager.py 逐字占位句（旧尾句 "The result will be collected
                // on a later turn." 删除）：向模型声明真实结果将以后续回合的 task_notification 到达
                output = QStringLiteral(
                    "[Background task %1 started] Result will arrive as a task_notification.")
                    .arg(taskId);
                executeBashAsync(toolCall, args, /*background=*/true, taskId);
            }

            // lcc s15 af26862 钩子时点搬移：bg 分支就地返回，不再以占位/失败输出在派发时刻触发
            // PostToolUse；成功起跑的任务改由 AgentLoopBash.cpp finished 收口以真实终态结果触发
            // （lcc §8-⑨ 在 worker 线程触发，lite 零线程在主线程完成回调触发——时点等价、钩子链不变）。
            // onToolFinished 仍以占位就地回填，闭合 tool_use↔tool_result 配对不破坏
            onToolFinished(toolCall, ToolNames::BASH, command, output);
            return;
        }

        executeBashAsync(toolCall, args);
        return;
    }

    // task 走子代理异步链（lcc s06）：独立上下文黑盒，完成后经回调走 onToolFinished 收口
    if (toolName == ToolNames::TASK)
    {
        startSubAgentTask(toolCall, args);
        return;
    }

    // s16 workflow 走编排引擎异步链（lcc s16 42a555d execute_tool 的 workflow 特判）：
    // lite 不采 lcc 同步阻塞编排——零线程原则下走 startWorkflowRun 延迟回填（偏差登记）。
    // 单飞槽/权限门/收口纪律见 AgentLoopWorkflow.cpp 头注释。
    if (toolName == ToolNames::WORKFLOW)
    {
        startWorkflowRun(toolCall, args);
        return;
    }

    // web_fetch goes through the network engine asynchronously for the same reason the
    // three above do: a synchronous QNetworkReply wait would block the GUI thread, and the
    // repo forbids both threads and nested event loops. It is deliberately NOT a handler-table
    // entry - that table is synchronous and is reused by the sub-agent file-tool base, so an
    // entry there would either freeze the window or be silently unreachable.
    // Single-flight slot / cancel collection discipline: see AgentLoopWeb.cpp head comment.
    if (toolName == ToolNames::WEB_FETCH)
    {
        startWebFetch(toolCall, args);
        return;
    }

    // web_search is the fifth async special-case, same family and same reasons as
    // web_fetch above (no threads, no nested event loops; handler table is synchronous
    // and shared with the SubAgent base). Its own fail-closed config gate lives in
    // startWebSearch - an unconfigured call folds into an Error line without a request.
    if (toolName == ToolNames::WEB_SEARCH)
    {
        startWebSearch(toolCall, args);
        return;
    }

    // s18.9：connect_mcp 与 mcp__* 走同一族异步特判。JSON-RPC 是请求-响应两拍，handler 表
    // 是同步的且与子代理文件工具基座共用，同步条目进去要么阻塞 GUI 线程要么恒空。
    // 形态逐字仿 web_fetch/workflow（单点收口、取消零 emit），理由见 AgentLoopMcp.cpp 头注释。
    if (toolName == ToolNames::CONNECT_MCP)
    {
        startMcpConnect(toolCall, args);
        return;
    }
    if (toolName.startsWith(ToolNames::MCP_PREFIX))
    {
        startMcpCall(toolCall, args);
        return;
    }

    // 其余工具经 handler 表同步路由；未注册名称不中断循环，错误内容作为结果回填
    // （对齐 lcc Unknown 分支；lite-harness 文案 "Unknown tool: %1" 保持不变）
    // s14: MCP 动态工具兜底路由（lcc s14 7b4ac1c execute_tool 每轮以整表 pool_handlers 查处的
    // 转译）。宿主 handlers 是惰性构建的缓存表、恒不含动态 handler，故表未命中且工具名带
    // mcp__ 前缀时现查 McpManager::handlerFor；仍查不到才回落 Unknown tool。此单点同时覆盖
    // 正常回合与权限挂起-恢复两条续跑路径（二者都经本 executeTool 落此路由），与 lcc
    // 「每轮重建 handler 表」等价。
    const auto it = handlers.constFind(toolName);
    QString output;
    if (it != handlers.constEnd())
    {
        output = it.value()(args);
    }
    else
    {
        // s18.9：原先这里有一条 mcp__ 兜底（现查 McpManager::handlerFor），已随异步特判收掉
        // ——stdio 工具恒无 handler（调用走上方特判），能走到本分支的 mcp__ 名就是**从未组装过**
        // 的名字，那正是 Unknown tool 的情形，保留旧分支等于留一条恒不可达的死码。
        output = QStringLiteral("Unknown tool: %1").arg(toolName);
    }

    // lcc s05 语义保留：只要 todo_write 的 handler 跑过即视为本轮已用 todo（校验错误输出
    // 同样算）；被权限门拦截的不会走到这里，不置位（lcc s06 中拦截也置位，此为 s05 行为红线，
    // 作为已知偏差记录）
    if (toolName == ToolNames::TODO_WRITE)
        m_usedTodoThisRound = true;

    // PostToolUse 钩子（lcc s04）：handler 产出结果后、回填前触发。
    // 表内工具与未知工具共用此出口（lcc 中 Unknown 分支同样触发 PostToolUse；
    // 被 PreToolUse 拦截的调用不会走到这里，与 lcc 拒绝即 continue 的语义一致）
    triggerPostToolUseHooks(toolCall, output);

    onToolFinished(toolCall, toolName, summary, output);
}

bool AgentLoop::isToolFailure(const QString &output)
{
    // 判据单源在 RecoveryRules::isToolFailureText（纯头、可直测；四前缀约定与 lcc s15
    // af26862 两处改动的理由都记在该头定义处）。本函数只是类内薄转发，调用点写法不变。
    // 队友侧 teamToolOutputLooksFailed 转发同一口——历史上两处各写一份逐字判据且零直测，
    // 漏改一侧即「主循环判失败、队友判成功」静默分叉，现该分叉面归零。
    return RecoveryRules::isToolFailureText(output);
}

QHash<QString, AgentLoop::ToolHandler> AgentLoop::baseFileToolHandlers(const QString &workDir)
{
    // 宿主与子代理共用的同步文件工具集（lcc s06 toolsHandlers/subToolsHandlers 的交集部分）：
    // 各自以传入的 workDir 为沙箱根构建，互不串扰。
    // 本表是**单根**形态且刻意保持：子代理没有会话数据根（`.temp` 归宿主会话），
    // 传 QStringList{workDir} 即与其改造前的单根语义逐字等价。主循环与队友适配器不走这里，
    // 它们经 sandboxRoots() 现取双根（会话数据根统一锚到 config/ 后不再是 workDir 子树）。
    const QStringList roots{workDir};
    QHash<QString, ToolHandler> handlers;
    handlers.insert(ToolNames::READ_FILE, [roots](const QJsonObject &args) {
        return runReadFileIn(roots, args);
    });
    handlers.insert(ToolNames::WRITE_FILE, [roots](const QJsonObject &args) {
        return runWriteFileIn(roots, args);
    });
    handlers.insert(ToolNames::EDIT_FILE, [roots](const QJsonObject &args) {
        return runEditFileIn(roots, args);
    });
    handlers.insert(ToolNames::GLOB, [roots](const QJsonObject &args) {
        return runGlobIn(roots, args);
    });
    handlers.insert(ToolNames::GREP, [roots](const QJsonObject &args) {
        return runGrepIn(roots, args);
    });
    return handlers;
}

QHash<QString, AgentLoop::ToolHandler> AgentLoop::mainToolHandlers()
{
    // 效率 P4：本函数只负责「构建一份新表」，结果交 ensureToolHandlers() 缓存复用；
    // 捕获方式逐 lambda 核实——首行 baseFileToolHandlers 将 workDir **按值**固化进四个
    // 文件工具 lambda（表构建时刻定死沙箱根，切目录后旧表即陈旧，须失效重建）；
    // 其余 todo_write/load_skill/任务图六件套/cron 三件套共十个 lambda 均 [this] 捕获、
    // 执行时才读成员，表内不固化任何可变状态，可全局复用
    // 主循环同步工具集：文件四件套 + todo_write + load_skill + 任务图六件套（bash/task 为 executeTool 异步特判）；
    // lcc s07：load_skill 仅主循环注册，子代理工具白名单不含它（见 SubAgent filterSubTools）；
    // lcc s10：任务图六件套同为仅主循环注册（lcc subTools/subToolsHandlers 仍为五工具，天然不进 sub）
    // lcc s12：cron 三件套同为仅主循环注册（子代理白名单不含，天然不进 sub）
    QHash<QString, ToolHandler> handlers = baseFileToolHandlers(m_workDir);
    // s13 租约感知围栏根（挂载十三）：主循环的文件四件套改为本表覆盖项——执行时现取
    // leadToolCwd()（Lead 持租约且绑定 worktree → worktree 路径；无租约 → assignmentCwd
    // ①号分支经 workDirSink 回落 m_workDir，与 s13 前逐字节一致）。
    // baseFileToolHandlers 保持构造期按值固化语义不动——SubAgent 仍复用它（P4 既定：
    // 子代理不做租约切换）。
    handlers.insert(ToolNames::READ_FILE, [this](const QJsonObject &args) {
        return runReadFileIn(sandboxRoots(leadToolCwd()), args);
    });
    handlers.insert(ToolNames::WRITE_FILE, [this](const QJsonObject &args) {
        return runWriteFileIn(sandboxRoots(leadToolCwd()), args,
                              LitePaths::checkpointDirFor(sessionDataRoot()));
    });
    handlers.insert(ToolNames::EDIT_FILE, [this](const QJsonObject &args) {
        return runEditFileIn(sandboxRoots(leadToolCwd()), args,
                             LitePaths::checkpointDirFor(sessionDataRoot()));
    });
    handlers.insert(ToolNames::GLOB, [this](const QJsonObject &args) {
        return runGlobIn(sandboxRoots(leadToolCwd()), args);
    });
    handlers.insert(ToolNames::GREP, [this](const QJsonObject &args) {
        return runGrepIn(sandboxRoots(leadToolCwd()), args);
    });
    handlers.insert(ToolNames::TODO_WRITE, [this](const QJsonObject &args) {
        return runTodoWrite(args);
    });
    handlers.insert(ToolNames::LOAD_SKILL, [this](const QJsonObject &args) {
        return runLoadSkill(args);
    });
    // lcc s10 任务图六件套：重构第三轮拆出 TaskStore 后本表直通 m_taskStore（薄委托，零转发函数）
    handlers.insert(ToolNames::CREATE_TASK, [this](const QJsonObject &args) {
        return m_taskStore.runCreateTask(args);
    });
    handlers.insert(ToolNames::UPDATE_TASK, [this](const QJsonObject &args) {
        return m_taskStore.runUpdateTask(args);
    });
    handlers.insert(ToolNames::LIST_TASKS, [this](const QJsonObject &) {
        return m_taskStore.runListTasks();
    });
    handlers.insert(ToolNames::GET_TASK, [this](const QJsonObject &args) {
        return m_taskStore.runGetTask(args);
    });
    // s13 补充事实①：Lead 的 claim/complete 改走租约通道（owner="agent"=kLeadOwnerKey），
    // 领取落内存租约 + 版本递增，回合尾由 releaseCompletedAssignment 退租（lcc loop.py 同型）；
    // 遗留非租约版 runClaimTask/runCompleteTask 不再挂进主循环表。
    handlers.insert(ToolNames::CLAIM_TASK, [this](const QJsonObject &args) {
        return m_taskStore.runClaimTaskLeased(args,
                                              QString::fromLatin1(AgentTeamsManager::kLeadOwnerKey));
    });
    handlers.insert(ToolNames::COMPLETE_TASK, [this](const QJsonObject &args) {
        return m_taskStore.runCompleteTaskLeased(args,
                                                 QString::fromLatin1(AgentTeamsManager::kLeadOwnerKey));
    });
    handlers.insert(ToolNames::SCHEDULE_CRON, [this](const QJsonObject &args) {
        return runScheduleCron(args);
    });
    handlers.insert(ToolNames::CANCEL_CRON, [this](const QJsonObject &args) {
        return runCancelCron(args);
    });
    handlers.insert(ToolNames::LIST_CRONS, [this](const QJsonObject &) {
        return runListCrons();
    });
    // lcc s13 Agent Teams（Lead 侧 7 工具，lcc TEAM_TOOLS agent_teams_manager.py :217-295）：
    // 直通引擎同步壳（失败一律折叠为工具输出字符串交还模型，仓规约同任务图/定时族）。
    handlers.insert(ToolNames::SPAWN_TEAMMATE, [this](const QJsonObject &args) {
        return m_teams.runSpawnTeammate(
            args.value(QStringLiteral("name")).toString(),
            args.value(QStringLiteral("role")).toString(),
            args.value(QStringLiteral("prompt")).toString(),
            args.value(QStringLiteral("task_id")).toString(),
            args.value(QStringLiteral("require_plan")).toBool());
    });
    handlers.insert(ToolNames::LIST_TEAMMATES, [this](const QJsonObject &) {
        return m_teams.runListTeammates();
    });
    handlers.insert(ToolNames::SEND_MESSAGE, [this](const QJsonObject &args) {
        return m_teams.runSendMessage(
            args.value(QStringLiteral("to")).toString(),
            args.value(QStringLiteral("content")).toString());
    });
    handlers.insert(ToolNames::REQUEST_SHUTDOWN, [this](const QJsonObject &args) {
        return m_teams.runRequestShutdown(args.value(QStringLiteral("teammate")).toString());
    });
    handlers.insert(ToolNames::REQUEST_PLAN, [this](const QJsonObject &args) {
        return m_teams.runRequestPlan(
            args.value(QStringLiteral("teammate")).toString(),
            args.value(QStringLiteral("task")).toString());
    });
    handlers.insert(ToolNames::REVIEW_PLAN, [this](const QJsonObject &args) {
        return m_teams.runReviewPlan(
            args.value(QStringLiteral("request_id")).toString(),
            args.value(QStringLiteral("approve")).toBool(),
            args.value(QStringLiteral("feedback")).toString());
    });
    handlers.insert(ToolNames::CREATE_WORKTREE, [this](const QJsonObject &args) {
        return m_teams.runCreateWorktree(
            args.value(QStringLiteral("name")).toString(),
            args.value(QStringLiteral("task_id")).toString());
    });
    // s14: MCP 连接入口（Lead 独占——SubAgent 白名单不含此名，天然排除；lcc s14 7b4ac1c）。
    // s18.9 stdio 批起**不进本表**：connect 是两拍握手，走 executeTool 的异步特判
    // （startMcpConnect）。表内留同步条目会阻塞 GUI 线程。引擎的同步 runConnectMcp 保留
    // 供单测直测（tst_mcpmanager 钉文案），不再是生产路径入口。
    // restore_file（Lead 独占，理由见 AgentLoop.h 声明处注释：快照落在会话数据根下，
    // 子代理/队友无会话数据根，restore 对它们永远解析不出快照）
    handlers.insert(ToolNames::RESTORE_FILE, [this](const QJsonObject &args) {
        return runRestoreFile(args);
    });
    return handlers;
}

const QHash<QString, AgentLoop::ToolHandler> &AgentLoop::ensureToolHandlers()
{
    // 惰性首用构建（P4）：表构建仅依赖 m_workDir（构造 init-list 或 setWorkDir 定值）与 this，
    // 无构造时序约束，但取惰性可免从不跑工具的会话（如仅恢复历史浏览）空转建表；
    // 失效策略：setWorkDir 写目录后 clear（文件四件套按值捕获 workDir 的保险失效路径，
    // 见 mainToolHandlers 头注释的逐 lambda 核实结论），其余路径表一经构建即恒定
    if (m_toolHandlers.isEmpty())
        m_toolHandlers = mainToolHandlers();
    return m_toolHandlers;
}

