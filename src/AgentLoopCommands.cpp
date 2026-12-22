// 用户自定义斜杠命令（opencode 风格 custom command）：扫描 <configRoot>/.lite-harness/commands/*.md
// 重建 m_commands、在 run() 入口把 `/name 参数` 展开成模板文本。
// 判据（frontmatter 解析 / 命令名校验 / 模板展开）全在纯头 CustomCommands.h（零 IO，可直测）；
// 目录扫描在 CommandCatalog.cpp（仅 QtCore，输入框 `/` 补全弹窗与这里共用同一个扫描口，
// 否则两处各写一遍遍历必然分叉）；本 TU 只做宿主接线。

#include "AgentLoop.h"

#include "CommandCatalog.h" // 扫描口单源（QtCore-only，UI 侧也读它）
#include "CustomCommands.h"
#include "LitePaths.h" // commands 目录单源：<configRoot>/.lite-harness/commands（全局共享）

void AgentLoop::scanCommands()
{
    // 全局共享一套（用户裁决：config/.lite-harness/commands 对所有会话可见，不随 workDir 隔离）
    m_commands = CommandCatalog::scanDir(LitePaths::commandsDir());
}

bool AgentLoop::tryExpandUserCommand(const QString &trimmed, QString *userMessage) const
{
    if (!trimmed.startsWith(QLatin1Char('/')))
        return false;
    for (const CustomCommands::Command &cmd : m_commands)
    {
        const QString slash = CustomCommands::slashName(cmd.name);
        if (SlashCommands::isBare(trimmed, slash) || SlashCommands::hasArgument(trimmed, slash))
        {
            if (userMessage)
                *userMessage = CustomCommands::expand(cmd.body, SlashCommands::argumentOf(trimmed, slash));
            return true;
        }
    }
    return false;
}
