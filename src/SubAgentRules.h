#pragma once

// SubAgent 判据纯头（零 IO、纯 QtCore；命名沿 QOpenAiRules.h 先例）：自 SubAgent.cpp
// 逐字抽出——SubAgent.cpp include AgentLoop.h（friend ToolHandler）与 QOpenAi.h（链
// Qt6::Network），进不了只链 Qt6::Core 的测试目标（agents-tests「零覆盖名单」原四项之一），
// 判据本体抽到本头由 tst_subagentrules 直测，SubAgent.cpp 只留薄壳接线。
//
// 禁翻区口径：本头所有串均为发往 LLM 的 C 类串或工具面契约字面量，QStringLiteral 原样
// 不 tr()；systemPrompt 与 lcc s06 的有意偏差（句间空格规整）登记见 SubAgent.h 类注释，
// 勿「修回」lcc 口径。

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>

#include "ToolNames.h"

namespace SubAgentRules {

// 子代理工具白名单（lcc s06 subTools）：主循环工具定义中的 6 个，定义逐字共享
//（todo_write/task 不进子表，模型幻觉调用也只落 Unknown 回填）。
// 全量定义由调用方传入（createToolsDefinition 为 AgentLoop 私有静态，friend 权限仅
// 覆盖 SubAgent 成员——SubAgent::subToolsDefinition 薄壳取全量后传入本函数）。
inline QJsonArray filterSubTools(const QJsonArray &all)
{
    static const QSet<QString> allowed = {
        ToolNames::BASH, ToolNames::READ_FILE, ToolNames::WRITE_FILE,
        ToolNames::EDIT_FILE, ToolNames::GLOB, ToolNames::GREP,
    };

    QJsonArray sub;
    for (const QJsonValue &value : all)
    {
        const QJsonObject function = value.toObject().value(QStringLiteral("function")).toObject();
        const QString name = function.value(QStringLiteral("name")).toString();
        if (!allowed.contains(name))
            continue;

        if (name == ToolNames::BASH)
        {
            // 子代理 bash 专用（lcc s11 95242de sub_bash_info 等价）：从 schema  properties
            // 剔除 run_in_background——schema 层禁止后台（执行层双保险见 SubAgent::executeTool）。
            // QJsonObject 隐式共享，逐层拷贝修改即深拷贝语义（lcc deepcopy 的 lite 等价）
            QJsonObject tool = value.toObject();
            QJsonObject fn = tool.value(QStringLiteral("function")).toObject();
            QJsonObject params = fn.value(QStringLiteral("parameters")).toObject();
            QJsonObject props = params.value(QStringLiteral("properties")).toObject();
            props.remove(QStringLiteral("run_in_background"));
            params[QStringLiteral("properties")] = props;
            fn[QStringLiteral("parameters")] = params;
            tool[QStringLiteral("function")] = fn;
            sub.append(tool);
            continue;
        }

        sub.append(value);
    }
    return sub;
}

// 子代理 system prompt（lcc s06 单行拼接；句间空格规整为有意偏差，见类头注释）
inline QString systemPrompt(const QString &workDir)
{
    return QStringLiteral("You are a coding agent at %1. Complete the given task, then return a concise final answer.")
        .arg(workDir);
}

// 轮次预算耗尽停跑文案（lcc 9165f8f 后子代理不再触发 Stop，预算上限收尾保留）
inline QString turnBudgetStopText(int maxTurns)
{
    return QStringLiteral("Subagent stopped after %1 turns without a final answer.")
        .arg(maxTurns);
}

// 最终汇总空内容兜底（extract_text 等价：content 即纯文本，空按 lcc 兜底文案）
inline QString noSummaryFallback()
{
    return QStringLiteral("(no summary)");
}

// API 失败折叠文案（lcc except → return "Error: ..."；不触发主循环 error 信号）
inline QString apiFailedText(const QString &message)
{
    return QStringLiteral("Error: subagent API call failed: %1").arg(message);
}

} // namespace SubAgentRules
