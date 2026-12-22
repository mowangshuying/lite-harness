// 自定义斜杠命令目录扫描实现（仅 QtCore，判据在 CustomCommands.h）。
// 落点单源：调用方传 LitePaths::commandsDir()（AgentLoop::scanCommands 与
// ChatMsgEdit 的 `/` 补全弹窗共用这一个扫描口，避免两份目录遍历各自漂移）。

#include "CommandCatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace CommandCatalog {

QVector<CustomCommands::Command> scanDir(const QString &commandsDir)
{
    QVector<CustomCommands::Command> commands;
    if (commandsDir.isEmpty())
        return commands;
    if (!QFileInfo(commandsDir).isDir())
        return commands;

    // 越界防护根：解析后的文件必须仍位于 commands 目录内（符号链接指向外部 → 跳过）
    const QString root = QFileInfo(commandsDir).canonicalFilePath();
    if (root.isEmpty())
        return commands;

    // 文件名升序遍历；只认 *.md（后缀大小写不敏感，见 CustomCommands::nameFromFileName）
    QStringList files = QDir(commandsDir).entryList(QDir::Files);
    files.sort();

    for (const QString &fileName : files)
    {
        if (!fileName.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive))
            continue;
        const QString path = QDir(commandsDir).filePath(fileName);
        const QFileInfo info(path);
        const QString resolved = info.canonicalFilePath();
        if (resolved.isEmpty() || (resolved != root && !resolved.startsWith(root + QLatin1Char('/'))))
            continue; // 逃逸出 commands 根 → 跳过

        QFile file(resolved);
        if (!file.open(QIODevice::ReadOnly))
            continue; // 单文件读失败静默跳过（与 scanSkills 同口径）
        const QString content = QString::fromUtf8(file.readAll());

        const CustomCommands::Command cmd = CustomCommands::parseDocument(fileName, content);
        if (cmd.name.isEmpty())
            continue; // 文件名不合法 / 与内置命令重名 / 空正文

        // 同名覆盖（保留先插入位置，对齐 scanSkills 的 python dict 语义）——
        // 大小写不敏感的文件系统上 `Review.md` 与 `review.md` 不可能并存，此处仍按精确名比对
        bool replaced = false;
        for (CustomCommands::Command &existing : commands)
        {
            if (existing.name == cmd.name)
            {
                existing = cmd;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            commands.append(cmd);
    }

    return commands;
}

} // namespace CommandCatalog
