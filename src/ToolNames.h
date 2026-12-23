#pragma once

// 工具名集中常量（lcc a6d29b9 tool_names.py 移植）：全仓工具名唯一事实源。
// 18 个常量值逐字对齐 lcc tool_names.py（BASH/READ_FILE/WRITE_FILE/EDIT_FILE/GLOB/
// TODO_WRITE/TASK/LOAD_SKILL/COMPACT/CREATE_TASK/UPDATE_TASK/LIST_TASKS/GET_TASK/
// CLAIM_TASK/COMPLETE_TASK/SCHEDULE_CRON/LIST_CRONS/CANCEL_CRON）。
// s13 追加 7 个团队工具名（共 25）：逐字对齐 lcc agent_teams_manager.py 的 TEAM_TOOLS
// 注册名（SPAWN_TEAMMATE/LIST_TEAMMATES/SEND_MESSAGE/REQUEST_SHUTDOWN/REQUEST_PLAN/
// REVIEW_PLAN/CREATE_WORKTREE）——lcc tool_names.py 无这些常量，属移植并表。
// s14 追加 2 个 MCP 名字（共 27）：对齐 lcc s14 tool_names.py（CONNECT_MCP/MCP_PREFIX）。
// s16 追加 1 个 workflow 工具名（共 28，主工具池 27 名）：lcc s16 workflow.py 工具入口，
// Lead 独占（仅主循环注册；SubAgent 白名单不含此名，动态派发走 executeTool 特判）。
// web_fetch adds one network tool name (29 total, main pool 28): lite-only capability, no lcc
// stage counterpart. Lead-only on the same terms as connect_mcp/workflow - deliberately
// absent from the SubAgent whitelist and from the teammate schema.
// MCP_PREFIX 放本表而非 McpManager：权限钩子需在不依赖 McpManager 的前提下识别 mcp__
// 前缀工具名，单一事实源惯例与 lcc tool_names.py 注释一致。
// AgentLoop（schema 注册 / mainToolHandlers / executeTool 特判 / toolSummary / 钩子比较）、
// SubAgent（白名单 / bash 分支）、ToolBlock（标题表）一律引用本文件，不再散写字面量。
//
// 与 lcc 的有意偏差（移植转译，登记在案）：
// - lcc 无 MEMORY 常量：ToolBlock 标题表中的 "memory" 为 UI 伪键（记忆卡片），非模型
//   工具名，保持字面量不入本表；
// - Python 模块属性 → C++ inline const QString（头文件唯一定义，无需 .cpp）。

#include <QString>

namespace ToolNames {

inline const QString BASH = QStringLiteral("bash");
inline const QString READ_FILE = QStringLiteral("read_file");
inline const QString WRITE_FILE = QStringLiteral("write_file");
inline const QString EDIT_FILE = QStringLiteral("edit_file");
inline const QString GLOB = QStringLiteral("glob");
// grep: content search over the sandbox tree (lite-owned capability, no lcc stage counterpart).
// Unlike connect_mcp/workflow/web_fetch it IS given to the SubAgent whitelist and to the
// teammate schema: exploration is the whole point of this tool, and the sub-agent whitelist is
// exactly the exploration surface (bash/read/write/edit/glob). Lead-only would make the
// sub-agent keep calling bash Select-String, which is the gap this tool exists to close.
inline const QString GREP = QStringLiteral("grep");
// restore_file: rolls a file back to its most recent pre-write snapshot. Lead-only on the
// same terms as connect_mcp/workflow/web_fetch - the snapshots live under the session data
// root, which the SubAgent does not have, so a teammate/sub-agent restore call could never
// resolve a checkpoint. Deliberately absent from the SubAgent whitelist and teammate schema.
inline const QString RESTORE_FILE = QStringLiteral("restore_file");
inline const QString TODO_WRITE = QStringLiteral("todo_write");
inline const QString TASK = QStringLiteral("task");
inline const QString LOAD_SKILL = QStringLiteral("load_skill");
inline const QString COMPACT = QStringLiteral("compact");
inline const QString CREATE_TASK = QStringLiteral("create_task");
inline const QString UPDATE_TASK = QStringLiteral("update_task");
inline const QString LIST_TASKS = QStringLiteral("list_tasks");
inline const QString GET_TASK = QStringLiteral("get_task");
inline const QString CLAIM_TASK = QStringLiteral("claim_task");
inline const QString COMPLETE_TASK = QStringLiteral("complete_task");
inline const QString SCHEDULE_CRON = QStringLiteral("schedule_cron");
inline const QString LIST_CRONS = QStringLiteral("list_crons");
inline const QString CANCEL_CRON = QStringLiteral("cancel_cron");

// s13 Agent Teams（P3 挂载，Lead 侧 7 工具；队友侧 send_message/list_tasks/
// claim_task/complete_task 复用上方同名常量。submit_plan 不在本表——它永不进主循环
// 工具面，单源在引擎匿名 ns kToolSubmitPlan 与宿主队友 schema 的字面量，同 lcc 惯例）
inline const QString SPAWN_TEAMMATE = QStringLiteral("spawn_teammate");
inline const QString LIST_TEAMMATES = QStringLiteral("list_teammates");
inline const QString SEND_MESSAGE = QStringLiteral("send_message");
inline const QString REQUEST_SHUTDOWN = QStringLiteral("request_shutdown");
inline const QString REQUEST_PLAN = QStringLiteral("request_plan");
inline const QString REVIEW_PLAN = QStringLiteral("review_plan");
inline const QString CREATE_WORKTREE = QStringLiteral("create_worktree");

// s14 MCP（connect_mcp 入口 + 动态工具名前缀 mcp__{server}__{tool}）
inline const QString CONNECT_MCP = QStringLiteral("connect_mcp");
inline const QString MCP_PREFIX = QStringLiteral("mcp__");

// s16 Workflow（编排工具入口，Lead 独占，仅主循环注册，不入 SubAgent 白名单）
inline const QString WORKFLOW = QStringLiteral("workflow");
// network batch: Lead-only, no lcc stage counterpart (lite self-owned capability).
inline const QString WEB_FETCH = QStringLiteral("web_fetch");
// web_search adds one provider-backed search tool name (31 tool names total, main pool
// 31): Lead-only on the same terms as connect_mcp/workflow/web_fetch - deliberately absent
// from the SubAgent whitelist and from the teammate schema. Empty webSearchProvider is the
// default path (open-websearch local daemon, no credential); an explicit brave/tavily/searxng
// still fails closed on its missing key/endpoint. resolveProvider owns that default -
// providerForName is the pure name lookup and must not grow it. Judgment single
// source WebSearchRules.h, engine WebSearcher, host wiring still AgentLoopWeb.cpp.
inline const QString WEB_SEARCH = QStringLiteral("web_search");

} // namespace ToolNames
