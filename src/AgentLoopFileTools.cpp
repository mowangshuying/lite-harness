// 沙箱文件工具（本地 IO，同步执行）：safePathIn 逃逸判定 + read_file / write_file / edit_file / glob。
// 全部为静态实现，宿主与子代理各传各的 workDir（见 AgentLoop::baseFileToolHandlers）。

#include "AgentLoop.h"

#include "AgentConstants.h"
#include "AgentPathGuard.h" // 沙箱围栏多根判定单源（纯头，可进 ctest 直测）
#include "BashRunner.h"
#include "LineEnding.h" // 行尾归一单源：edit_file 两级匹配 / write_file 覆盖保真（read_file 交还 LF 文本）
#include "GrepSearch.h" // 内容检索判据单源（纯头、可进 ctest 直测）+ glob 模式转正则单源
#include "EditCheckpoint.h" // 编辑快照判据单源（纯头、可进 ctest 直测）
#include "LitePaths.h" // .checkpoint 落点单源（目录名与 AgentConst::kCheckpointDirName 交叉断言）
#include "ReadPaging.h" // read_file 分页判据单源（纯头、可进 ctest 直测）
#include "EditMissHint.h" // edit_file 失配定位判据单源（纯头、可进 ctest 直测）
#include "EncodingGuard.h" // 文本编码合法性判据单源（纯头、可进 ctest 直测）

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>

// glob 模式转正则**不在本文件**：已迁至 GrepSearch.h::globToRegex（纯头、可进 ctest 直测）。
// 理由：glob 与 grep 共用同一个模式翻译口，留在本文件的匿名 ns 里等于「glob 匹配语义零直测」，
// 而 grep 要复用就得复制一份——两处漂移的后果是「glob 列得出的文件 grep 匹配不到」。
// 迁头后 runGlobIn 与 runGrepIn 都调 GrepSearch::globToRegex，语义逐字不变（tst_grep ① 组钉）。

namespace {

// 台账逐行读回（脏行整行丢弃、不参与计数，同 ActivityLedger::readDaily 的降级纪律）。
// 行切分口径同 runReadFileIn / GrepSearch::splitLines：末尾换行不产生空行。
QStringList readLedgerLines(const QString &ledgerPath)
{
    QStringList lines;
    QFile lf(ledgerPath);
    if (!lf.open(QIODevice::ReadOnly))
        return lines; // 台账不存在 = 尚无快照，正常态（不是错误）
    const QString text = QString::fromUtf8(lf.readAll());
    lf.close();
    int start = 0;
    for (int i = 0; i < text.size(); ++i)
    {
        if (text.at(i) == QLatin1Char('\n'))
        {
            lines.append(text.mid(start, i - start));
            start = i + 1;
        }
    }
    if (start < text.size())
        lines.append(text.mid(start));
    return lines;
}

// 写前快照：把原文落到 `<会话根>/.checkpoint/`，台账逐行追加（同 .journal.jsonl 的追加纪律）。
// 三条刻意取舍：
//  ① `checkpointDir` 为空 = 无会话数据根（子代理/队友），**跳过且不算失败**——这是既有事实，
//     把「不适用」报成失败会让子代理每次写文件都挂一条噪声提示；
//  ② 快照失败**不阻断写入**：快照是保险不是写入前置条件，失败折叠为输出尾部的可见提示
//     （B1：一切失败折叠为可判定文本，且必须可见）；
//  ③ 超限文件跳过快照：部分快照被 restore 写回会把文件截断——「恢复」洗成「毁文件」比没有
//     快照更糟，宁可不保。
bool saveSnapshot(const QString &checkpointDir, const QString &absPath,
                  const QByteArray &original, QString *note)
{
    if (checkpointDir.isEmpty())
        return true;
    if (original.isEmpty())
        return true; // 新建文件无原文可快照（空快照无恢复价值）

    QDir().mkpath(checkpointDir);
    const QString ledgerPath = LitePaths::checkpointLedgerFor(checkpointDir);
    const QStringList lines = readLedgerLines(ledgerPath);
    const QString key = EditCheckpoint::keyForPath(absPath);

    // 下一个 seq = 该文件已有快照条数 + 1（按台账计数，不依赖盘上文件名）
    int seq = 1;
    for (const QString &line : lines)
    {
        bool ok = false;
        const QJsonObject o = EditCheckpoint::parseLedgerLine(line, &ok);
        if (ok && o.value(QStringLiteral("p")).toString() == absPath)
            ++seq;
    }

    const QString fileName = EditCheckpoint::snapshotFileName(key, seq);
    QFile sf(checkpointDir + QLatin1Char('/') + fileName);
    if (!sf.open(QIODevice::WriteOnly))
    {
        if (note)
            *note = QStringLiteral(" [快照未保存：%1]").arg(sf.errorString());
        return false;
    }
    if (sf.write(original) != original.size())
    {
        sf.close();
        if (note)
            *note = QStringLiteral(" [快照未保存：写入不完整]");
        return false;
    }
    sf.close();

    const QString rendered = EditCheckpoint::renderLedgerLine(absPath, fileName, original.size());
    QFile la(ledgerPath);
    if (!la.open(QIODevice::Append))
    {
        if (note)
            *note = QStringLiteral(" [快照台账未写入：%1]").arg(la.errorString());
        return false;
    }
    const QByteArray lineBytes = (rendered + QLatin1Char('\n')).toUtf8();
    la.write(lineBytes);
    la.close();

    // 裁剪：同文件只保最近 kCheckpointMaxPerFile 条正文（台账行保留——追加式台账的删除
    // 等于重写整文件，与逐行追加纪律冲突；指向已删正文的行是惰性的，restore 按名查盘查不到）
    QStringList merged = lines;
    merged.append(rendered);
    const QStringList doomed = EditCheckpoint::pruneLedger(merged,
                                                           int(AgentConst::kCheckpointMaxPerFile), absPath);
    for (const QString &name : doomed)
        QFile::remove(checkpointDir + QLatin1Char('/') + name);
    return true;
}

// 全文数行（只数换行不存内容，成本 = 读一遍字节）：超预算返 -1。
// 口径同 GrepSearch::splitLines：末尾换行不产生空行。
qint64 countLinesCapped(QFile &file, qint64 budget)
{
    file.seek(0);
    qint64 scanned = 0;
    qint64 newlines = 0;
    bool lastIsNewline = false;
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(AgentConst::kEndingProbeBytes);
        if (chunk.isEmpty())
            break;
        scanned += chunk.size();
        if (scanned > budget)
            return -1;
        for (const char c : chunk)
            if (c == '\n')
                ++newlines;
        lastIsNewline = chunk.endsWith('\n');
    }
    if (scanned == 0)
        return 0; // 空文件
    return newlines + (lastIsNewline ? 0 : 1);
}

// 定位第 line 行（1-based）的首字节：跳过 line-1 个换行。超预算返 -1；
// 目标行不存在时返文件尾（调用方据 *linesSeen / *lastIsNewline 判越界并回交尾部一页，
// 总行数 = linesSeen + (lastIsNewline ? 0 : 1)，口径同 splitLines 的「末尾换行不产生空行」）。
qint64 seekLineStart(QFile &file, qint64 line, qint64 budget, qint64 *linesSeen, bool *lastIsNewline)
{
    file.seek(0);
    *linesSeen = 0;
    *lastIsNewline = false;
    if (line <= 1)
        return 0;
    const qint64 want = line - 1;
    qint64 scanned = 0;
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(AgentConst::kEndingProbeBytes);
        if (chunk.isEmpty())
            break;
        scanned += chunk.size();
        if (scanned > budget)
            return -1;
        *lastIsNewline = chunk.endsWith('\n');
        int from = 0;
        for (;;) {
            const int idx = chunk.indexOf('\n', from);
            if (idx < 0)
                break;
            ++(*linesSeen);
            if (*linesSeen == want)
                return file.pos() - (chunk.size() - idx - 1);
            from = idx + 1;
        }
    }
    return file.pos(); // EOF：目标行不存在
}

} // namespace

QString AgentLoop::safePathIn(const QStringList &roots, const QString &p, QString *error)
{
    // 围栏是**根集合**而非单根：roots[0] 是工具 cwd（相对路径的解析基准），其余根只参与
    // 包含性判定。改造前会话数据根落在 <workDir>/.lite-harness/ 之内，单根围栏顺带把它
    // 覆盖；存储根统一到 exe 同级 config/ 后，`.temp` 等会话目录不再在 workDir 之下，
    // 单根判定会把模型自己的临时目录判成越狱（写一次弹一次审批卡）。
    // 空集合 fail-closed：无根可比即拒，不让「没配围栏」滑成「围栏全开」。
    if (roots.isEmpty())
    {
        if (error)
            *error = QStringLiteral("Error: Path escapes workspace: %1").arg(p);
        return QString();
    }

    // 相对路径按首个根（工具 cwd）解析，绝对路径直接使用；cleanPath 归一化 "../" 与分隔符（Windows 反斜杠转正斜杠）
    const QString joined = QDir::isAbsolutePath(p)
        ? QDir::cleanPath(p)
        : QDir::cleanPath(roots.first() + QLatin1Char('/') + p);

    // 存在部分尽量取 canonical path（消解符号链接/大小写真实形态）；
    // 文件尚不存在时（write 场景）规范化已存在的父目录后接原文件名
    const QFileInfo info(joined);
    QString absPath;
    if (info.exists())
    {
        const QString canonical = info.canonicalFilePath();
        absPath = canonical.isEmpty() ? joined : canonical;
    }
    else
    {
        const QString canonicalParent = QFileInfo(info.dir().absolutePath()).canonicalFilePath();
        absPath = canonicalParent.isEmpty()
            ? joined
            : QDir::cleanPath(canonicalParent + QLatin1Char('/') + info.fileName());
    }

    // 前缀比较带目录分隔符边界（防 "D:/work" 误判 "D:/work-evil"），Windows 下大小写不敏感
    // ——判定口径整体外提 AgentPathGuard::isWithinSandboxRoots（本类带 Q_OBJECT 进不了
    // 只链 Qt6::Core 的测试目标，外提后这条安全边界才有红线测试）
    if (!AgentPathGuard::isWithinSandboxRoots(absPath, roots))
    {
        if (error)
            *error = QStringLiteral("Error: Path escapes workspace: %1").arg(p);
        return QString();
    }
    return absPath;
}

QString AgentLoop::runReadFileIn(const QStringList &roots, const QJsonObject &args)
{
    const QString path = args.value(QStringLiteral("path")).toString();
    QString err;
    const QString abs = safePathIn(roots, path, &err);
    if (abs.isEmpty())
        return err;

    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly))
        return QStringLiteral("Error:%1").arg(file.errorString());

    // 二进制拒读（opencode BinaryFileError 同款）：NUL 嗅探判据复用 GrepSearch::isBinarySample
    // 单源（grep 侧同款，tst_grep ② 组钉）。只嗅样本不嗅全文：成本恒定。改造前二进制文件
    // 会被当文本整读，模型收到一串 U+FFFD 乱码。
    const QByteArray probe = file.read(AgentConst::kEndingProbeBytes);
    file.seek(0);
    if (GrepSearch::isBinarySample(probe))
        return ReadPaging::binaryNote(path);

    // 分页协议（参照 opencode read-filesystem.ts 的 offset/limit/next，偏差见 ReadPaging.h 头注）：
    // limit 缺省与封顶都是 kReadFileMaxLines；offset 1-based、负数从尾部倒数、正越界回交尾部。
    const int limit = ReadPaging::clampLimit(args.value(QStringLiteral("limit")).toInt());
    const qint64 offset = qint64(args.value(QStringLiteral("offset")).toDouble());
    const qint64 size = QFileInfo(abs).size();

    QStringList lines;
    qint64 firstLine = 1;
    // 三类尾注分开装：`note` 是带 next 指针的截断说明（字符预算裁窗时整体替换），`tailNote`
    // 是 past-end 说明、`warn` 是编码警告——后两者与 next 无关，裁窗不得把它们冲掉。
    // 全部后置追加在 truncateOutput 之后：先拼进正文会被 50000 字符展示线吃掉，警告必须可见。
    QString note;
    QString tailNote;
    QString warn;
    // 非 UTF-8 警告（判据单源 EncodingGuard.h）：**只警告不拒绝**——read 是只读操作无
    // 破坏性，拒绝会让「99% 合法 + 1 处坏字节」的日志文件完全不可读；但模型必须知道
    // 看到的是受损文本（U+FFFD），不得引用乱码、不得对它发起编辑。同一函数两路
    // （小文件整读 / 大文件窗口）共用一份串，避免同 TU 字面量双写。
    const QString garbledNote = QStringLiteral(
        "\n[警告：该文件不是合法 UTF-8，乱码处显示为 U+FFFD；edit_file/write_file 会拒绝"
        "编辑，请先用 bash 转码]");

    if (size <= AgentConst::kReadFileMaxBytes)
    {
        // 小文件整读（挂起审计防御加固的既有路径）：行切分交单源 GrepSearch::splitLines
        // （口径同旧 QTextStream 逐行读：末尾换行不产生空行），行尾归一交 LineEnding::toLf。
        const QByteArray raw = file.readAll();
        if (!EncodingGuard::isWholeFileUtf8(raw))
            warn += garbledNote;
        const QStringList all = GrepSearch::splitLines(LineEnding::toLf(QString::fromUtf8(raw)));
        const ReadPaging::Window w = ReadPaging::resolveWindow(offset, limit, int(all.size()));
        firstLine = w.firstLine;
        lines = all.mid(w.firstLine - 1, w.lineCount);
        if (w.pastEnd)
            tailNote += ReadPaging::pastEndNote(offset, int(all.size()));
        const int shownEnd = w.firstLine + w.lineCount - 1;
        if (shownEnd < all.size())
            note += ReadPaging::moreLinesNote(int(all.size()) - shownEnd, qint64(shownEnd) + 1);
    }
    else
    {
        // 大文件分页：先按扫描预算定位窗口起点行首，再从该字节限量读 kReadFileMaxBytes——
        // 改造前深 offset 只能读开头（offset 参数对大文件等于不存在），现在任意行可达。
        qint64 target = offset > 0 ? offset : 1;
        qint64 totalLines = -1;
        if (offset < 0)
        {
            totalLines = countLinesCapped(file, AgentConst::kReadFileScanMaxBytes);
            if (totalLines < 0)
                return ReadPaging::scanBudgetNote(AgentConst::kReadFileScanMaxBytes, offset);
            target = qMax<qint64>(1, totalLines + offset + 1);
        }
        qint64 seen = 0;
        bool lastNl = false;
        qint64 startByte = seekLineStart(file, target, AgentConst::kReadFileScanMaxBytes, &seen, &lastNl);
        if (startByte < 0)
            return ReadPaging::scanBudgetNote(AgentConst::kReadFileScanMaxBytes, offset);
        bool pastEnd = false;
        if (startByte >= size)
        {
            // 正 offset 越过文件末尾：扫描已数到总行数，回交尾部一页（opencode past-end 同款）
            totalLines = seen + (lastNl ? 0 : 1);
            target = qMax<qint64>(1, totalLines - limit + 1);
            startByte = seekLineStart(file, target, AgentConst::kReadFileScanMaxBytes, &seen, &lastNl);
            if (startByte < 0)
                return ReadPaging::scanBudgetNote(AgentConst::kReadFileScanMaxBytes, offset);
            pastEnd = true;
        }
        file.seek(startByte);
        const QByteArray raw = file.read(AgentConst::kReadFileMaxBytes);
        if (!EncodingGuard::isWindowUtf8(raw))
            warn += garbledNote; // 窗口内含非法字节：剥截断尾后仍往返不等才是真非法
        const bool reachedEof = file.atEnd();
        QStringList all = GrepSearch::splitLines(LineEnding::toLf(QString::fromUtf8(raw)));
        // 窗口末尾的半行不是完整行（opencode 同款取舍）：整窗就这一行时交摘录而不是空页
        bool partialTail = false;
        if (!reachedEof && !all.isEmpty() && !raw.endsWith('\n'))
        {
            const QString partial = all.takeLast();
            if (all.isEmpty())
                all.append(partial);
            else
                partialTail = true;
        }
        firstLine = target;
        const int kept = int(qMin<qint64>(all.size(), limit));
        lines = all.mid(0, kept);
        if (pastEnd)
            tailNote += ReadPaging::pastEndNote(offset, totalLines);
        if (kept < all.size())
            note += ReadPaging::limitNote(target + kept);
        else if (!reachedEof || partialTail)
            note += ReadPaging::byteCapNote(AgentConst::kReadFileMaxBytes, target + kept);
    }

    // 超长行摘录（opencode EXCERPT_CHARS 语义）：一行 minified JS 不该吃掉整页
    for (int i = 0; i < lines.size(); ++i)
        lines[i] = ReadPaging::clipOversizedLine(lines.at(i), int(firstLine) + i,
                                                 AgentConst::kReadLineExcerptChars);

    // 字符预算裁窗（判据单源 ReadPaging::fitLinesToCharBudget）：truncateOutput 按 kOutputCharLimit
    // 硬切且无标记，此前与分页 next 指针脱节——2000 行 × 66 字符被砍到 893 行，note 却按 2000 行算：
    // 第 894~2000 行要么静默消失（窗口=全文时零 note）要么被 next 跳过。按行累加到预算前缀，
    // 裁了就用裁后行数重算 next（替换掉按未裁窗口算的 moreLines/limit/byteCap 说明）。
    const int budgeted = ReadPaging::fitLinesToCharBudget(
        lines, int(AgentConst::kOutputCharLimit - AgentConst::kReadPageNoteReserveChars));
    if (budgeted < lines.size()) {
        note = ReadPaging::charBudgetNote(firstLine + budgeted);
        lines = lines.mid(0, budgeted);
    }

    // 截断与空输出兜底与 bash 同口径（lcc [:50000] + 空则默认文案），单源于 BashRunner
    return BashRunner::truncateOutput(lines.join(QLatin1Char('\n'))) + warn + tailNote + note;
}

QString AgentLoop::runWriteFileIn(const QStringList &roots, const QJsonObject &args,
                                  const QString &checkpointDir)
{
    const QString path = args.value(QStringLiteral("path")).toString();
    const QString content = args.value(QStringLiteral("content")).toString();
    QString err;
    const QString abs = safePathIn(roots, path, &err);
    if (abs.isEmpty())
        return err;

    // 行尾保真 + BOM 保真 + 编码防线（判据单源 EncodingGuard.h）——**先于快照与 mkpath**：
    // 编码拒绝不该留快照（白占 kCheckpointMaxPerFile 额度，同 edit「校验全通过后才落
    // 快照」纪律）也不该建目录（拒绝路径零副作用）。只读开头 kEndingProbeBytes 字节做
    // 样本，不为探测把大文件整体读进内存；已知边界：开头窗口内一个换行都没有（超长
    // 单行文件）时判为 LF，属可接受偏差。
    bool hadBom = false;
    QString rendered = content;
    if (QFile::exists(abs))
    {
        QFile probe(abs);
        if (probe.open(QIODevice::ReadOnly))
        {
            const QByteArray headBytes = probe.read(AgentConst::kEndingProbeBytes);
            probe.close();
            // BOM 判定必须在**解码之前**按原始字节做（QString::fromUtf8 会吃掉前导 BOM，
            // 解码后就看不见了）。BOM 保真是补齐与 edit_file 的一致性：那边精心摘出补回，
            // 这边曾会把带 BOM 文件的标记丢掉——同一工具族不得两种编码行为。
            hadBom = LineEnding::hasBom(headBytes);
            // 编码防线：覆盖非 UTF-8 文件 = 把整个文件静默转码为 UTF-8，用户磁盘上的文件
            // 编码被改属越界修改（同「覆盖写顺手删 BOM」同款哲学），拒绝并给出路。判定
            // 口径如实说明是头部采样：头部合法不证明全文合法，但全文判定需整读大文件
            // 违反零线程纪律；头部非法已足以拦住绝大多数真实场景（GBK 文件从头就有
            // 多字节）。isWindowUtf8 内部剥 BOM 与截断尾——64KB 边界可能截在多字节
            // 字符中间，不剥会把合法文件误判非 UTF-8。
            if (!EncodingGuard::isWindowUtf8(headBytes))
                return QStringLiteral("Error: %1 不是合法 UTF-8（按头部 %2 字节采样判定），"
                                      "覆盖会把整个文件转码为 UTF-8，已拒绝——"
                                      "请先用 bash 转码或删除后重建")
                    .arg(path)
                    .arg(AgentConst::kEndingProbeBytes);
            // 行尾保真：覆盖已存在文件时沿用其主导行尾（模型给的 content 天然是 LF，直写
            // 会把整个 CRLF 文件翻转成 LF，产出全文件 diff 噪声）；新建文件按 content
            // 原样落盘，不臆造行尾。
            rendered = LineEnding::apply(content, LineEnding::dominant(QString::fromUtf8(headBytes)));
        }
    }

    // 写前快照（保险，不是写入前置条件）。新建文件无原文可快照；超限文件快照会残缺——
    // 两者都跳过，且跳过原因必须可见（模型据此知道「这次改动不可回退」）。
    QString snapNote;
    if (!checkpointDir.isEmpty() && QFile::exists(abs))
    {
        if (QFileInfo(abs).size() > AgentConst::kReadFileMaxBytes)
            snapNote = QStringLiteral(" [快照跳过：原文件超过 %1 字节，恢复会截断]")
                           .arg(AgentConst::kReadFileMaxBytes);
        else
        {
            QFile old(abs);
            if (old.open(QIODevice::ReadOnly))
            {
                const QByteArray orig = old.readAll();
                old.close();
                saveSnapshot(checkpointDir, abs, orig, &snapNote);
            }
        }
    }

    // 自动创建父目录（对齐 mkdir(parents=True)）
    if (!QDir().mkpath(QFileInfo(abs).dir().absolutePath()))
        return QStringLiteral("Error:cannot create directory:%1").arg(QFileInfo(abs).dir().absolutePath());

    // 原子写防止中途失败毁目标文件（旧 QFile Truncate 在磁盘满/崩溃时留下半截内容），
    // 对齐同文件 persistHistory 的 QSaveFile 纪律；失败时 cancelWriting 丢弃临时文件不伤目标
    QSaveFile file(abs);
    if (!file.open(QIODevice::WriteOnly))
        return QStringLiteral("Error: %1").arg(file.errorString()); // lcc run_write 带空格（G3）
    const QByteArray bytes = hadBom ? (LineEnding::bom() + rendered.toUtf8()) : rendered.toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        const QString reason = file.errorString();
        file.cancelWriting(); // 丢弃临时文件并关闭句柄，目标路径不受影响
        return QStringLiteral("Error: %1").arg(reason);
    }
    return QStringLiteral("Wrote %1 bytes to %2%3").arg(bytes.size()).arg(path, snapNote);
}

QString AgentLoop::runEditFileIn(const QStringList &roots, const QJsonObject &args,
                                 const QString &checkpointDir)
{
    const QString path = args.value(QStringLiteral("path")).toString();
    // lcc s10 破坏性改名跟随（tools_manager.py EDIT_FILE schema）：old_text/new_text → old_string/new_string，
    // schema properties、required 与本处读键三处同步；handler 行为文案不变
    const QString oldString = args.value(QStringLiteral("old_string")).toString();
    const QString newString = args.value(QStringLiteral("new_string")).toString();
    // replace_all 走**严格布尔**（口径同 run_in_background / ModelPrefs 布尔判据）：
    // `toBool()` 对字符串 "false" 也返真（非空即真），那会让「明确说不全替」变成全替，
    // 而全替是不可逆的批量改动。非布尔类型一律当没给，落回逐处确认的保守侧。
    const QJsonValue replaceAllFlag = args.value(QStringLiteral("replace_all"));
    const bool replaceAll = replaceAllFlag.type() == QJsonValue::Bool && replaceAllFlag.toBool();
    QString err;
    const QString abs = safePathIn(roots, path, &err);
    if (abs.isEmpty())
        return err;

    // 空 old_string 拒绝：indexOf("") 恒返回 0，原语义会把 new_string 静默前插到文件开头
    // （模型漏填参数即毁文件头部），属明显误用，先行短路不读盘
    if (oldString.isEmpty())
        return QStringLiteral("Error: old_string 为空，拒绝编辑（会在 %1 开头静默插入 new_string）").arg(path);

    // 无变化前置短路：两串逐字相同即无事可做，不读盘也不落快照（opencode edit.ts 同款门）。
    // 缺这道门时这次「编辑」会读整文件、落一份与现状相同的快照、再写一次同内容——
    // 白占 kCheckpointMaxPerFile 额度，把真正需要回退的那格挤掉。
    if (oldString == newString)
        return QStringLiteral("Error: old_string 与 new_string 完全相同，无需编辑（%1）").arg(path);

    // 体量防线（对齐 read_file 的 kReadFileMaxBytes 纪律）：整文件读入 + 多次整串拷贝在
    // 零线程下会冻结主线程，超限直接拒绝，不尝试部分读写
    const qint64 fileSize = QFileInfo(abs).size();
    if (fileSize > AgentConst::kEditFileMaxBytes)
        return QStringLiteral("Error: %1 超过 edit_file 体量上限（%2 > %3 字节），拒绝编辑")
            .arg(path)
            .arg(fileSize)
            .arg(AgentConst::kEditFileMaxBytes);

    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly))
        return QStringLiteral("Error:%1").arg(file.errorString());
    const QByteArray raw = file.readAll();

    // BOM 显式摘出（实测：QString::fromUtf8 会吃掉前导 UTF-8 BOM，解码结果首字符即正文）。
    // 不摘出会有两个后果：① 编码守卫拿含 BOM 的 raw 与已去 BOM 的 toUtf8() 比较恒不等，
    // 带 BOM 的合法源文件被误判为「非 UTF-8」而拒绝编辑；② 写回时 BOM 被静默删除——对以
    // BOM 标注编码的源文件（中文 Windows / MSVC 常见）属越界修改。故此处摘出、写回时原样补回，
    // 守卫按去 BOM 后的正文字节比较。
    const bool hadBom = LineEnding::hasBom(raw);
    const QByteArray body = hadBom ? raw.mid(LineEnding::bom().size()) : raw;
    const QString text = QString::fromUtf8(body);

    // 编码防线（判据单源 EncodingGuard.h）：fromUtf8 把非法字节解码成 U+FFFD，写回即
    // 永久损坏原文件且全程无告警（中文 Windows 上的 GBK 源文件属现实场景）。往返字节
    // 不等价 → 判定非 UTF-8，拒绝编辑并回可判定错误（B1 约定），不静默毁文件。
    if (!EncodingGuard::isWholeFileUtf8(body))
    {
        file.close();
        return QStringLiteral("Error: %1 不是合法 UTF-8，拒绝编辑（写回会把非法字节永久替换为 U+FFFD）")
            .arg(path);
    }

    // 只替换第一处（对齐 str.replace(old, new, 1)）；行尾两级匹配单源于 LineEnding.h——
    // read_file 交还模型的是 LF 归一化文本，直接拿原文匹配会让多行 old_string 在 CRLF
    // 文件上必然失配，而 LF new_string 原样插入又会混入裸 LF
    bool matched = false;
    int matchCount = 0;
    const QString edited = replaceAll
        ? LineEnding::replaceAll(text, oldString, newString, &matched, &matchCount)
        : LineEnding::replaceOnce(text, oldString, newString, &matched, &matchCount);
    if (!matched)
    {
        file.close();
        // 失配是本工具最高频的失败，光回 `text not found` 等于把「重读文件、自己找差异」
        // 的活推回模型（一次 read_file 往返 + 一轮上下文）。定位判据在 EditMissHint.h：
        // 先判「new_string 已在文件里」（重复编辑是第二大成因），再回投票定出的最接近行。
        // 归一化只进比较域、绝不进写回域——写回字节仍由 LineEnding 两级匹配决定。
        const QString applied = EditMissHint::alreadyAppliedHint(text, newString);
        if (!applied.isEmpty())
            return QStringLiteral("Error: text not found in %1\n\n%2").arg(path, applied);
        const QStringList fileLines = GrepSearch::splitLines(LineEnding::toLf(text));
        const QString near = EditMissHint::closestLinesHint(oldString, fileLines);
        if (near.isEmpty())
            return QStringLiteral("Error: text not found in %1").arg(path);
        return QStringLiteral("Error: text not found in %1\n\n%2").arg(path, near);
    }
    // 歧义拒绝（**有意偏离** lcc str.replace(old, new, 1) 的静默替换第一处）：命中多处时
    // 改哪一处取决于文件里恰好先出现哪个，模型无从判断，静默改错位置比失败更危险
    // （曾按 lcc 语义替换第一处）。回可判定错误并要求补上下文使其唯一，交模型自行重试。
    // replace_all=true 是显式授权「每处都要改」（重命名变量这类正当场景），此时放行全替。
    if (matchCount > 1 && !replaceAll)
    {
        file.close();
        return QStringLiteral("Error: old_string 在 %1 中命中 %2 处，拒绝编辑"
                              "（补充上下文使其唯一，或置 replace_all=true 全替）")
            .arg(path)
            .arg(matchCount);
    }

    // 无变化后置检：两级匹配会把 old/new 按文件主导行尾渲染，old 与 new 只差行尾时匹配
    // 会成功但产出与原文逐字相同。放在**快照之前**——否则这次空转也吃掉一格快照额度。
    if (edited == text)
    {
        file.close();
        return QStringLiteral("Error: %1 没有实际变化，未写盘"
                              "（old_string 与 new_string 在该文件现行行尾口径下等价）").arg(path);
    }

    // 保持"读全文→替换→写回"语义，仅写回改原子（QSaveFile）：防止写回中途失败毁原文件；
    // 先 close 读句柄，避免 Windows 下 commit 的重命名被自身打开句柄阻塞
    file.close();
    // 写前快照：放在**全部校验通过之后、写回之前**——校验失败的编辑不落快照，
    // 否则一次会话里的每次失配尝试都会堆快照，把 kCheckpointMaxPerFile 额度吃光，
    // 真正需要回退的那次改动反而被裁掉。
    QString snapNote;
    if (!checkpointDir.isEmpty())
        saveSnapshot(checkpointDir, abs, raw, &snapNote);
    // BOM 原样补回（见读入处注释）：编辑只应改动匹配区间，不得顺带删掉文件的编码标记
    const QByteArray bytes = hadBom ? (LineEnding::bom() + edited.toUtf8()) : edited.toUtf8();
    QSaveFile out(abs);
    if (!out.open(QIODevice::WriteOnly))
        return QStringLiteral("Error:%1").arg(out.errorString());
    if (out.write(bytes) != bytes.size() || !out.commit()) {
        const QString reason = out.errorString();
        out.cancelWriting(); // 丢弃临时文件，不伤目标
        return QStringLiteral("Error:%1").arg(reason);
    }
    // 回执带**实际替换处数**：replace_all 下静默全替而不说数量，模型无从发现自己
    // 多换了地方（matchCount 是替换前统计的命中总数，非 replace_all 时恒为 1——
    // >1 已在上面被拒，故此数就是真换的处数）。
    return QStringLiteral("Edited %1 (%2 处)%3").arg(path).arg(matchCount).arg(snapNote);
}

QString AgentLoop::runGlobIn(const QStringList &roots, const QJsonObject &args)
{
    // 遍历根固定取首个根（工具 cwd）：会话数据根只参与包含性判定，不作为遍历起点——
    // glob 是「在项目里找文件」的工具，把 config 根一起遍历会把别的会话文件混进结果。
    // 空根集合无从遍历，与 safePathIn 同口径 fail-closed。
    if (roots.isEmpty())
        return QStringLiteral("Error: no sandbox root configured");
    const QString workDir = roots.first();

    // 统一分隔符风格（模型可能给出反斜杠模式）
    QString pattern = args.value(QStringLiteral("pattern")).toString();
    pattern.replace(QLatin1Char('\\'), QLatin1Char('/'));

    const QRegularExpression re = GrepSearch::globToRegex(pattern);
    if (!re.isValid())
        return QStringLiteral("Error:%1").arg(re.errorString());

    // 以工作区为根递归遍历，按相对路径匹配；结果过滤 safePathIn 逃逸项（如符号链接指向外部）。
    // 有界化改造（GUI 线程同步遍历，全仓零线程约定不改线程模型）：原 QDirIterator(Subdirectories)
    // 无条目上限且会进入 .git/build 等巨型目录，大仓库直接冻结 UI。现按显式目录队列 BFS：
    // 剪枝 kGlobPruneDirNames 命中的整目录、遍历条目与收集命中各设硬上限，超限即停止并附提示。
    // 取舍登记：上限触发时收集集是"遍历序前 N 条命中"，最终展示（排序+前 200）不再保证是
    // 全集中字典序前 200；未触限时集合与结果序和原实现完全一致（BFS/DFS 序差被末尾 sort 抹平）。
    QStringList collected;
    QSet<QString> seen;
    qsizetype scanned = 0; // 已遍历条目数（目录+文件合计，与原 iterator 逐项产出粒度一致）
    bool truncated = false;

    // 剪枝名单的 O(1) 查找形态：kGlobPruneDirNames 的判定口径是 Qt::CaseInsensitive
    // （Windows 文件系统大小写不敏感，见下方调用处注释），故这里以「全小写 QSet + 条目名
    // toLower」等价复刻——名单 9 项纯 ASCII，toLower 与 case-insensitive 比较逐值同解。
    // 单源仍是 AgentConst::kGlobPruneDirNames（本集合由它派生，不另立硬编码清单）。
    // 原写法每个目录条目都要对 9 项各做一次大小写折叠比较，最坏 20000×9 次。
    static const QSet<QString> pruneLower = [] {
        QSet<QString> s;
        for (const QString &name : AgentConst::kGlobPruneDirNames)
            s.insert(name.toLower());
        return s;
    }();

    // relativeFilePath 的基准目录在遍历期间恒定，提出循环：原写法每个命中条目都
    // QDir(workDir) 现构造一个 QDir（含路径清理），命中数千条即数千次。
    const QDir relBase(workDir);

    QStringList dirQueue; // 显式待遍历目录队列（头指针消费、尾部追加子目录——BFS）
    dirQueue.append(workDir);
    for (qsizetype head = 0; head < dirQueue.size() && !truncated; ++head)
    {
        const QDir dir(dirQueue.at(head));
        // AllEntries|NoDotAndDotDot：目录+文件同表返回，含隐藏项——与原 QDirIterator 纳入口径一致
        const QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
        for (const QFileInfo &info : entries)
        {
            if (++scanned > AgentConst::kGlobScanEntryLimit)
            {
                truncated = true;
                break;
            }
            if (info.isDir())
            {
                // 剪枝：VCS/构建/依赖/缓存目录整棵跳过（Windows 文件系统大小写不敏感，比较同样不敏感）
                if (!AgentConst::kGlobPruneDirNames.contains(info.fileName(), Qt::CaseInsensitive))
                    dirQueue.append(info.absoluteFilePath());
                continue;
            }
            const QString rel = relBase.relativeFilePath(info.absoluteFilePath());
            if (!re.match(rel).hasMatch())
                continue;
            QString err;
            // 越界过滤同样走根集合：符号链接指向围栏外时按整条丢弃，判定口径必须与
            // read/write/edit 一致，否则「能 glob 到但读不到」
            if (safePathIn(roots, rel, &err).isEmpty())
                continue;
            if (!seen.contains(rel))
            {
                seen.insert(rel);
                collected.append(rel);
                if (collected.size() >= AgentConst::kGlobCollectLimit)
                {
                    truncated = true;
                    break;
                }
            }
        }
    }

    QStringList shown;
    if (collected.isEmpty())
    {
        shown.append(QStringLiteral("(no matches)"));
    }
    else
    {
        collected.sort();
        shown = collected.mid(0, AgentConst::kGlobDisplayLimit); // 输出前 kGlobDisplayLimit 条
        if (collected.size() > AgentConst::kGlobDisplayLimit)
            shown.append(QStringLiteral("...(more matches omitted; narrow the pattern)"));
    }
    if (truncated)
        shown.append(QStringLiteral("...(truncated: scan limits reached; narrow the pattern)"));
    return shown.join(QLatin1Char('\n'));
}

QString AgentLoop::runGrepIn(const QStringList &roots, const QJsonObject &args)
{
    // 内容检索（沙箱内同步遍历，与 runGlobIn 同形：显式队列 BFS + 剪枝 + 硬限界）。
    // 匹配与输出形态全在 GrepSearch.h（纯头直测）；本函数只做遍历、围栏过滤与读盘。
    // 空根集合 fail-closed，与 safePathIn / runGlobIn 同口径。
    if (roots.isEmpty())
        return QStringLiteral("Error: no sandbox root configured");

    const QString pattern = args.value(QStringLiteral("pattern")).toString();
    if (pattern.trimmed().isEmpty())
        return QStringLiteral("Error: grep needs a non-empty 'pattern'");

    // 正则非法必须回可判定错误（B1）：QRegularExpression 构造失败不抛，静默空匹配会把
    // 「正则写错」洗成「代码里没这段」，模型据此判定功能不存在——比报错更糟。
    const QRegularExpression re(pattern);
    if (!re.isValid())
        return QStringLiteral("Error: invalid regex pattern: %1").arg(re.errorString());

    // 检索基准：默认工作区根；path 给出时经 safePathIn 解析——grep 能读到的范围必须与
    // read_file 能读到的范围一致，否则出现「搜得到、读不到」的假线索。
    const QString pathArg = args.value(QStringLiteral("path")).toString();
    QString baseDir;
    if (pathArg.trimmed().isEmpty())
    {
        baseDir = roots.first();
    }
    else
    {
        QString err;
        const QString abs = safePathIn(roots, pathArg, &err);
        if (abs.isEmpty())
            return err;
        baseDir = abs;
    }
    if (!QFileInfo(baseDir).isDir())
        return QStringLiteral("Error: path is not a directory: %1").arg(pathArg);

    // 文件过滤（可选）：与 glob 工具同一翻译口（GrepSearch::globToRegex 单源，勿另立）
    const QString globArg = args.value(QStringLiteral("glob")).toString();
    const bool useFilter = !globArg.trimmed().isEmpty();
    QRegularExpression fileFilter;
    if (useFilter)
    {
        QString g = globArg;
        g.replace(QLatin1Char('\\'), QLatin1Char('/')); // 模型可能给反斜杠模式（同 runGlobIn）
        fileFilter = GrepSearch::globToRegex(g);
        if (!fileFilter.isValid())
            return QStringLiteral("Error:%1").arg(fileFilter.errorString());
    }

    // 上下文与命中额度：模型给的数钳进常量界，不照单全收——上下文过大等于整文件转储，
    // 检索退化成读文件；max_results 只允许收窄、不允许超过 kGrepMaxHits（防把截断防线关掉）。
    int context = args.value(QStringLiteral("context_lines")).toInt();
    if (context < 0)
        context = 0;
    if (context > int(AgentConst::kGrepContextMaxLines))
        context = int(AgentConst::kGrepContextMaxLines);
    qsizetype maxHits = AgentConst::kGrepMaxHits;
    const int requested = args.value(QStringLiteral("max_results")).toInt();
    if (requested > 0 && requested < maxHits)
        maxHits = requested;

    // 剪枝名单 O(1) 查找形态：与 runGlobIn 同款（同一份 kGlobPruneDirNames 派生，不另立清单）。
    // 判定口径 Qt::CaseInsensitive，名单 9 项纯 ASCII，toLower 与大小写折叠逐值同解。
    static const QSet<QString> pruneLower = [] {
        QSet<QString> s;
        for (const QString &name : AgentConst::kGlobPruneDirNames)
            s.insert(name.toLower());
        return s;
    }();

    const QDir relBase(baseDir); // relativeFilePath 基准在遍历期恒定（同 runGlobIn 的提出循环优化）
    QStringList blocks;
    qsizetype scanned = 0;   // 已遍历条目数（目录+文件合计，与 runGlobIn 计数粒度一致）
    qsizetype totalHits = 0; // 跨文件累计命中行
    bool scanTruncated = false;
    bool hitCapReached = false;

    QStringList dirQueue;
    dirQueue.append(baseDir);
    for (qsizetype head = 0; head < dirQueue.size() && !scanTruncated && !hitCapReached; ++head)
    {
        const QDir dir(dirQueue.at(head));
        // AllEntries|NoDotAndDotDot：目录+文件同表，含隐藏项——与 runGlobIn 纳入口径一致
        const QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
        for (const QFileInfo &info : entries)
        {
            if (++scanned > AgentConst::kGlobScanEntryLimit)
            {
                scanTruncated = true;
                break;
            }
            if (info.isDir())
            {
                if (!AgentConst::kGlobPruneDirNames.contains(info.fileName(), Qt::CaseInsensitive))
                    dirQueue.append(info.absoluteFilePath());
                continue;
            }
            const QString rel = relBase.relativeFilePath(info.absoluteFilePath());
            if (useFilter && !fileFilter.match(rel).hasMatch())
                continue;
            // 越界过滤走**绝对路径**（不是 rel）：rel 的基准是 baseDir，而 safePathIn 把相对路径
            // 按 roots.first() 解析——path 指向子目录时拿 rel 去判定会把「子目录内文件」解析到
            // 工作区根的同名路径上，围栏判定与真实文件不是同一个东西。
            QString err;
            if (safePathIn(roots, info.absoluteFilePath(), &err).isEmpty())
                continue;
            // 体量防线：与 read_file 同一条「超限不整读」——grep 整读大文件会冻结 GUI 线程
            if (info.size() > AgentConst::kReadFileMaxBytes)
                continue;

            QFile file(info.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly))
                continue; // 读不了的文件静默跳过（占用/权限），不毁整次检索
            const QByteArray raw = file.read(AgentConst::kReadFileMaxBytes);
            file.close();
            if (GrepSearch::isBinarySample(raw))
                continue; // 二进制整文件跳过（NUL 嗅探，不引图像插件）

            int hits = 0;
            const QString block = GrepSearch::formatBlock(rel, QString::fromUtf8(raw), re,
                                                          context, int(AgentConst::kGrepMaxHitsPerFile),
                                                          &hits);
            if (block.isEmpty())
                continue;
            blocks.append(block);
            totalHits += hits;
            if (totalHits >= maxHits)
            {
                hitCapReached = true;
                break;
            }
        }
    }

    // 终局截断走 BashRunner::truncateOutput 单源（与 read_file / glob / bash 同一条 50000 字符线）
    return BashRunner::truncateOutput(GrepSearch::render(blocks, hitCapReached, scanTruncated));
}

QString AgentLoop::runRestoreFile(const QJsonObject &args)
{
    const QString path = args.value(QStringLiteral("path")).toString();
    const QStringList roots = sandboxRoots(leadToolCwd());
    QString err;
    const QString abs = safePathIn(roots, path, &err);
    if (abs.isEmpty())
        return err;

    const QString sessionRoot = sessionDataRoot();
    const QString checkpointDir = LitePaths::checkpointDirFor(sessionRoot);
    const QStringList lines = readLedgerLines(LitePaths::checkpointLedgerFor(sessionRoot));
    const QString name = EditCheckpoint::latestSnapshot(lines, abs);
    if (name.isEmpty())
        return QStringLiteral("Error: no snapshot for %1").arg(path);

    QFile sf(checkpointDir + QLatin1Char('/') + name);
    if (!sf.open(QIODevice::ReadOnly))
        return QStringLiteral("Error: snapshot unreadable: %1").arg(name);
    const QByteArray bytes = sf.readAll();
    sf.close();

    // 恢复前先把**当前内容**快照：恢复本身也是一次写。不可回退的恢复等于把「撤销」做成单向门
    // ——恢复错了同样得能退回去。超限文件当前内容不快照，理由与写前快照同。
    QString snapNote;
    if (QFile::exists(abs) && QFileInfo(abs).size() <= AgentConst::kReadFileMaxBytes)
    {
        QFile cur(abs);
        if (cur.open(QIODevice::ReadOnly))
        {
            const QByteArray curBytes = cur.readAll();
            cur.close();
            saveSnapshot(checkpointDir, abs, curBytes, &snapNote);
        }
    }

    // 写回原子（QSaveFile），与 write_file / edit_file 同一条纪律：中途失败不毁目标文件
    QSaveFile out(abs);
    if (!out.open(QIODevice::WriteOnly))
        return QStringLiteral("Error: %1").arg(out.errorString());
    if (out.write(bytes) != bytes.size() || !out.commit())
    {
        const QString reason = out.errorString();
        out.cancelWriting();
        return QStringLiteral("Error: %1").arg(reason);
    }
    return QStringLiteral("Restored %1 from snapshot %2 (%3 bytes)%4")
        .arg(path, name).arg(bytes.size()).arg(snapNote);
}
