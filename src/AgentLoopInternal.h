#pragma once

// AgentLoop 拆分后的跨编译单元共享内部工具（声明单源）。
//
// 定位：不是对外 API。仅供 src/AgentLoop*.cpp 与友元所在 TU（SubAgent.cpp /
// ChatSessionPage.cpp）使用；其它模块请勿依赖本头的符号稳定性。
// 归属：AgentLoop.cpp 原匿名命名空间里被多个职责单元共用的那几个纯函数，
// 按「谁最贴近其语义谁定义」落到对应 .cpp 或纯头，本头只负责声明/引入。
//   - toolSummary / ToolCallView / parseToolCall 族  定义于纯头 ToolCallRules.h
//     （tst_toolcallrules 直测；下方 using 引入，AgentLoopDetail::* 调用点写法不变）
//   - askPrefix                                 定义于 AgentLoopPermission.cpp（权限门侧）
//   - bashDenyList                              定义于纯头 BashDenyList.h（供测试目标直测表内容）

#include "BashDenyList.h"
#include "ToolCallRules.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QVector>
#include <QString>
#include <QStringList>

namespace AgentLoopDetail
{

// 工具调用读侧判据（toolSummary / callToolName / callToolArgsText / ToolCallView /
// parseToolCall / parseToolArgsText / callToolArgs）定义于纯头 ToolCallRules.h
//（tst_toolcallrules 直测）。using 引入同一批名字，调用点写法不变、零转发层。
using ToolCallRules::callToolArgs;
using ToolCallRules::callToolArgsText;
using ToolCallRules::callToolName;
using ToolCallRules::parseToolArgsText;
using ToolCallRules::parseToolCall;
using ToolCallRules::ToolCallView;
using ToolCallRules::toolSummary;

// PreToolUse 钩子的「需询问」返回协议前缀（"ASK:"，C++ 移植约定，有意偏差）：
// 钩子返回 ASK:<reason> 时由 executeTool 识别并发 permissionRequired 异步挂起队列；
// 不带该前缀的非空返回值一律视为硬拦截文本（回填为 tool_result）。
const QString &askPrefix();

// 「本会话不再询问」放行表的键：toolName + '\n' + reason。主循环与子代理共用同一拼法，
// 否则 Lead 放行过的同类请求到子代理仍会弹卡。reason 是钩子层英文短句（不含 ASK: 前缀）。
inline QString askAllowedKey(const QString &toolName, const QString &reason)
{
    return toolName + QLatin1Char('\n') + reason;
}

// bash 危险命令硬禁止列表：见 BashDenyList.h（权限门 checkDenyList、主循环
// executeBashAsync 与子代理经 AgentLoopDetail::bashDenyList 四方共用）。

// tool_call 的读取口径（arguments 为流式拼装出的 JSON 字符串）。主循环、钩子链、子代理与
// 历史回放共用本组函数，避免各处手写 function.name / function.arguments 取值与 JSON 解析
//（判据本体：ToolCallRules.h，上方 using 已引入）。

// 上下文超限错误判定单源（规格修3 §5.4）：小写包含式匹配主流 OpenAI 兼容端点的溢出
// 文案族（含 4xx 响应体透传后的 message 文本）；命中即触发反应式压缩（预算 1 次不变）。
// 定义于 AgentLoopRequest.cpp（主循环反应式压缩消费侧）；s13 队友流错误侧共享本判定
//（AgentLoopTeam.cpp 经 guard->tryReactiveCompact 走队友自身压缩，预算独立）。
bool isContextOverflowError(const QString &msg);

// tool_result 消息合成单源（OpenAI 协议硬要求：每个 tool_call 必须有对应 tool 消息，
// 断配对即上游 400）。此前 {role, tool_call_id, content} 三字段在六处手写装配——stop() 的
// "Permission denied" 与 "(stopped)"、cancelSubAgent 的两处 "(cancelled)"、onToolFinished
// 的正常回填、历史恢复占位——配对完整性靠人肉同步维持。收敛后协议键拼写与字段装配只有一个
// 事实源；content 一律由调用方给出（含 C 类禁翻区中文源，本函数不做 tr()）。
QJsonObject makeToolResult(const QString &callId, const QString &content);

// 会话历史 → wire messages 数组的快照单源（首轮请求、压缩后重发、续跑重发、子代理请求
// 共用）。此前同款 for-append 循环散落七处，且「排除 system」的 mid(1) 口径另散五处——
// 本函数只负责快照，口径（全量 / mid(1)）仍由调用方显式表达，勿在此隐式裁剪。
QJsonArray snapshotMessages(const QVector<QJsonObject> &messages);

} // namespace AgentLoopDetail

