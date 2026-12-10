#pragma once

// s13 Agent Teams 宿主装配（P3b）单源 TU 的公开面。
// AgentLoop 自身的团队成员函数（initTeamEngine / leadToolCwd / injectTeamEvents /
// leadTurnEndSettlement / settleLeadLease / onTeammateTurnRequested /
// onTeammateFinished / settleTeamOnExit）声明在 AgentLoop.h、实现在 AgentLoopTeam.cpp。
// 非成员工具 schema 工厂 teammateToolsDefinition 自测试切口批起抽到纯头
// AgentTeamTools.h（QtCore-only、tst_agentteamtools 直测），本头转 include 之。

#include "AgentTeamTools.h"
