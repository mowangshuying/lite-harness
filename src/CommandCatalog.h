#pragma once

// 自定义斜杠命令目录扫描的**单源口**（仅 QtCore：QDir/QFile/QFileInfo）。
//
// 抽出来的理由：扫描逻辑原先只长在 AgentLoop::scanCommands 里（链 AgentLoop.h →
// Qt6::Network，进不了 UI 侧引用），而输入框 `/` 补全弹窗也要读同一份命令清单——
// 两处各抄一遍目录遍历，就是「补全能补出来、发出去却不展开」这类分叉的温床。
// 本口只做目录 IO，判据（文件名/保留名/frontmatter）仍全在 CustomCommands.h（零 IO）。
//
// 越界防护保留：解析后的文件必须仍位于 commands 根内（符号链接指向外部 → 跳过）。

#include "CustomCommands.h"

#include <QString>
#include <QVector>

namespace CommandCatalog {

// 扫描 <commandsDir>/*.md → 命令清单。
// 语义（与 AgentLoopCommands.cpp 原实现逐字一致）：文件名升序、只认 .md（大小写不敏感）、
// canonical 路径越界跳过、单文件读失败静默跳过、同名覆盖保留先插入位。
QVector<CustomCommands::Command> scanDir(const QString &commandsDir);

} // namespace CommandCatalog
