#pragma once

// 自更新判据单源（header-only、仅 QtCore，纪律同 ProjectInstructions.h / MemoryRules.h）：
// 版本解析与比较、发布资产择优、digest 归一、下载进度判据、可自更新性判定。
//
// 为什么单独成头：IO 侧（QNetworkAccessManager / ShellExecute）链 Qt6::Network/平台 API
// 因而进不了 ctest，而下面每条判据都是「跑得出但做错事」的高危面，错了不可挽回：
//   · 版本比较走字典序：`"s17.9" > "s17.11"` 为真，于是 17.11 的用户永远收不到 17.12 的更新，
//     或反向误判把旧版当新版——补丁位是本仓既定形态（s17.10/s17.11），这不是假想。
//   · 资产判据宽松：Release 将来若挂 mac/linux 资产，「取第一个 .exe」会把错平台的安装器
//     拖下来提权执行——安装器是要以 admin 跑别人写的脚本的，比下错 zip 严重一个量级。
//   · digest 缺失放行：安装器以提权运行，被替换的包=任意代码以 SYSTEM 边界执行，
//     校验和是唯一防线，缺失必须 fail-closed。
//
// 历史形态说明：s17.12~s19.5 走「zip 下载→解包→就地换体」，本头曾承载 zip 条目映射、
// 换体计划、回滚顺序、marker 残留清理判据等段。s19.5 后发布形态改为**仅 NSIS 安装包**
// （用户裁决：停发 zip；Program Files 下非提权进程写不了安装树，就地换体天然不可行），
// 更新流程变为「下载 .exe → 校验 → 提权静默运行安装器 → 本实例退出 → 安装器覆盖并拉起
// 新实例」。退役判据的成因与实测链见台账 s17.12 批与安装包批登记。
//
// 本头零 IO、零平台调用：所有「盘上事实」由调用方以值或探针传入，因此可全量 ctest。

#include <QLatin1String>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace UpdateRules {

// ---- 版本 ----

// 解析版本串为数值段：剥可选前缀字母（s/v），按 '.' 分段取十进制。
// 形态为「主」一段（s18 起启用，缺的补丁/修订段按 0 计）、「主.补丁」两段，
// 或「主.补丁.修订」三段（s17.13.1 起启用第三段）。
// **出参个数就是调用方声明的形态宽度**：给了 `micro` 才接受三段；只给两指出参时遇到三段
// 一律返回 false，而不是把第三段悄悄丢掉——静默截断会把 `s17.13.1` 读成 `s17.13`。
// 一段没有可截断的尾段，故两指出参也接受（patch 交 0）。
// 段数 >3、任一段非纯数字、`+17.11` 这类 toInt 宽松形态同样拒。
inline bool parseVersion(const QString &text, int *major, int *patch, int *micro = nullptr)
{
    if (major == nullptr || patch == nullptr)
        return false;
    QString body = text.trimmed();
    if (body.isEmpty())
        return false;
    const QChar head = body.at(0);
    if (head == QLatin1Char('s') || head == QLatin1Char('S')
        || head == QLatin1Char('v') || head == QLatin1Char('V'))
        body = body.mid(1);
    // KeepEmptyParts：SkipEmptyParts 会把 `s17..13`/`17.`/`.17` 静默收成合法形态（与「任一段非纯
    // 数字即拒」矛盾）；保留空段后 toInt 对 "" 报失败即整体拒。
    const QStringList parts = body.split(QLatin1Char('.'), Qt::KeepEmptyParts);
    if (parts.size() < 1 || parts.size() > 3)
        return false;
    if (parts.size() == 3 && micro == nullptr)
        return false; // 调用方不读第三段 → 拒，绝不静默截断成两段
    bool okMajor = false;
    bool okPatch = true;
    bool okMicro = true;
    const int m = parts.at(0).toInt(&okMajor);
    const int p = parts.size() >= 2 ? parts.at(1).toInt(&okPatch) : 0;
    const int r = parts.size() == 3 ? parts.at(2).toInt(&okMicro) : 0;
    // toInt 对 "+3"/" 3" 等形态可能宽松通过，这里再逐字确认是纯数字
    for (const QString &seg : parts) {
        if (seg.isEmpty())
            return false;
        for (const QChar c : seg) {
            if (!c.isDigit())
                return false;
        }
    }
    if (!okMajor || !okPatch || !okMicro)
        return false;
    *major = m;
    *patch = p;
    if (micro != nullptr)
        *micro = r; // 缺段按 0 计：s18 == s18.0 == s18.0.0、s17.13 == s17.13.0
    return true;
}

// 数值比较：负=左小、0=相等、正=左大。任一解析失败返回 0（当作「不是更新」，
// 宁可不更新也不基于垃圾串动手——fail-closed 与全仓「解析不出来回退更保守一侧」同调）。
// 逐段比到第三段：`s17.13.1 > s17.13`（第三段按 0 补）必须成立，否则刚发的补丁版
// 会被判成「不是更新」。
inline int compareVersions(const QString &left, const QString &right)
{
    int lm = 0, lp = 0, lr = 0, rm = 0, rp = 0, rr = 0;
    if (!parseVersion(left, &lm, &lp, &lr) || !parseVersion(right, &rm, &rp, &rr))
        return 0;
    if (lm != rm)
        return lm < rm ? -1 : 1;
    if (lp != rp)
        return lp < rp ? -1 : 1;
    if (lr != rr)
        return lr < rr ? -1 : 1;
    return 0;
}

// 是否该更新：远端 tag 严格大于本地版本串。
inline bool isUpdateAvailable(const QString &localVersion, const QString &remoteTag)
{
    return compareVersions(remoteTag, localVersion) > 0;
}

// ---- 发布资产 ----

// 从资产名清单里挑出本包应下的那一个：以 `-win64.exe` 结尾（NSIS 安装包，安装包批后
// 唯一发布形态），且（若给了 tag）含该 tag。多个命中时取字典序首个（确定性，不随 API
// 返回顺序漂移）；无命中返回空串。
// 刻意不做「取第一个 .exe」这种宽松匹配：将来 Release 若挂 mac/linux 或调试工具类
// .exe 资产，宽松匹配会把错平台的安装器拖下来提权执行。
// 历史注：判据曾是 `-win64.zip`（s17.12~s19.5 换体形态）；存量旧实例只认 zip，
// 新 Release 停发 zip 后它们自更新断粮、需手动装一次安装包过渡（用户裁决 A 立即断）。
inline QString pickAssetName(const QStringList &names, const QString &tag)
{
    QStringList hits;
    for (const QString &name : names) {
        if (!name.endsWith(QStringLiteral("-win64.exe")))
            continue;
        if (!tag.isEmpty() && !name.contains(tag))
            continue;
        hits.append(name);
    }
    if (hits.isEmpty())
        return QString();
    hits.sort();
    return hits.first();
}

// digest 归一：API 给的是 `sha256:<hex>`，剥前缀并转小写；形态不对返回空串
// （空串在调用侧一律当「不可信、拒绝安装」，绝不因缺失而放行）。
inline QString normalizeDigest(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    const int colon = trimmed.indexOf(QLatin1Char(':'));
    QString hex = colon < 0 ? trimmed : trimmed.mid(colon + 1);
    hex = hex.toLower();
    if (hex.size() != 64)
        return QString();
    for (const QChar c : hex) {
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9'))
              || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))))
            return QString();
    }
    return hex;
}

// 校验和比对：两者都必须是非空 64 位十六进制，任一为空即不等（fail-closed）。
// 安装器将以 admin 运行，校验不过=绝不提权执行，这条比 zip 时代更重。
inline bool digestMatches(const QString &computedHex, const QString &apiDigestHex)
{
    // 形态校验兑现注释的 fail-closed：两侧都必须是非空 64 位十六进制，`abc`/`ABC` 不得因大小写
    // 折叠而相等（capturedLength 钉 64，规避 PCRE `$` 允许末尾换行的怪癖）。
    static const QRegularExpression hex64(QStringLiteral("^[0-9A-Fa-f]{64}$"));
    for (const QString &side : {computedHex, apiDigestHex}) {
        if (side.isEmpty())
            return false;
        const QRegularExpressionMatch m = hex64.match(side);
        if (!m.hasMatch() || m.capturedLength(0) != side.size())
            return false;
    }
    return computedHex.compare(apiDigestHex, Qt::CaseInsensitive) == 0;
}

// ---- 端点字符串（拼错即 404/403，且失败只表现为「没有更新」，故必须钉死） ----

// Releases API 地址。ownerRepo 由调用方给（本仓 slug 是产品身份，不该散在 URL 字面量里）。
inline QString releaseApiUrl(const QString &ownerRepo)
{
    const QString slug = ownerRepo.trimmed();
    if (slug.isEmpty() || !slug.contains(QLatin1Char('/')))
        return QString(); // 形态不对就返回空，让调用方报错，而不是发一个必 404 的请求
    return QStringLiteral("https://api.github.com/repos/") + slug + QStringLiteral("/releases/latest");
}

// User-Agent。GitHub REST API 缺 UA 一律拒答（本机实测：不带 UA 的请求直接失败，
// 带 UA 才 200），而这个失败在 UI 上和「网络不通」「没有新版本」长得一模一样。
inline QString userAgentFor(const QString &version)
{
    return QStringLiteral("lite-harness/") + (version.isEmpty() ? QStringLiteral("unknown") : version)
        + QStringLiteral(" (self-update-check)");
}

// 从 API 响应里取包体字节数（用于下载进度与「下载完整性初筛」）。取不到返回 -1。
inline qint64 assetSizeOrUnknown(qint64 declaredSize)
{
    return declaredSize > 0 ? declaredSize : -1;
}

// progressPercentOrUnknown 的整数路径安全上界：超过它 `received * 100` 就是有符号溢出。
// 单源在这里而不是散在函数体里写裸数字——函数体与注释必须引用同一个数。
constexpr qint64 kPercentSafeMax = 9223372036854775807LL / 100; // = INT64_MAX / 100

// 下载进度的**分母判据**：返回 0~100 的百分比，未知分母返回 -1（形态同 assetSizeOrUnknown）。
// 抽进本头而不是留在卡里，理由有三条，每条都是「写错不报错、只把 UI 骗了」：
//   · 未知分母必须有一个诚实出口。上面那个函数刻意把「取不到大小」留成 -1 而不是 0，
//     就是为了不在进度里渲染出一个看起来合理的假数字。若这里把 -1/0 当分母去除，
//     要么除零、要么被钳成 100%——用户会据此判断「已经下完了」，而实际还在下。
//   · 环与文案必须同源。说明位文案（`正在下载 %1… 47%`）与进度环吃的是同一个
//     QNetworkReply::downloadProgress，两处各判一次「有没有分母」就会分叉：
//     文案给百分比而环在空转，或反之。单源在这条判据上，不在渲染层。
//   · `received > total` 要钳到 100 而不是照算。Content-Length 中途变化或多算字节时，
//     137% 这种值画在环上是几何无意义的（弧长溢出整圆）。
// 顺序是判据的一部分：先判 `received >= total` 再乘 100。反过来写会在
// received 接近 INT64_MAX 时溢出，把一个正常完成的下载显示成一个奇怪的百分比。
// 但「先钳位」只挡住了 `received >= total` 那一半：`received < total` 且
// received > INT64_MAX/100（约 9.2e16 字节 = 92 PB）时，`received * 100` 仍是有符号
// 溢出（UB）。这种包不存在，但**判据不该靠「调用方给不出这种数」来保证安全**——
// 本头其余每条判据的立场都是「输入来自外部，畸形输入的后果由本头承担」，
// 所以这里按量级分路，把溢出面彻底消掉，而不是只在注释里登记它。
// 分路阈值取 INT64_MAX/100：低于它，整数路径精确；高于它，改用 double——
// 此时包体已是 92 PB 量级，双精度 53 位尾数的相对误差（约 1e-16）远低于 1 个百分点，
// 而换来的是「绝无未定义行为」。
// double 分支必须再钳一次 99：received < total 在数学上保证结果 < 100，但浮点舍入
// 可能把 `total-1 / total` 舍成 100.0，那正好是这条判据存在的理由所要防的事——
// 一个「看起来已经下完」的假 100%。
inline int progressPercentOrUnknown(qint64 received, qint64 total)
{
    if (total <= 0 || received < 0)
        return -1;                  // 分母未知 / 无进账：交给不定态渲染，不编造百分比
    if (received >= total)
        return 100;                 // 下完了：钳到整圆，不画 137% 的溢出弧
    if (received <= kPercentSafeMax)
        return static_cast<int>(received * 100 / total); // 整数路径，逐位精确
    const double percent = static_cast<double>(received) * 100.0 / static_cast<double>(total);
    return percent >= 100.0 ? 99 : static_cast<int>(percent);
}

// ---- 可自更新性 ----

// 布局判定入参：由 IO 侧探测后以值传入（本头不 stat 任何东西）。
//   hasQtRuntimeNextToExe —— 发布包实测 bin/ 里有 Qt6Core.dll；开发态 build/bin 实测 0 个。
//   hasConfigRoot         —— <exe>/../config 存在（数据根在位；下载暂存与设置都落它下面）。
// 安装器批起「安装根可写」不再是判据：写安装树的是**提权后的安装器**，不是运行实例；
// Program Files 下非提权进程本来就写不动安装树，旧换体形态的 read_only_install 拒绝
// 随换体一起退役（安装包的 config/log 写权限由安装器 icacls 授权 Users 解决，见台账）。
inline bool canSelfUpdate(bool hasQtRuntimeNextToExe, bool hasConfigRoot)
{
    return hasQtRuntimeNextToExe && hasConfigRoot;
}

// 拒绝原因（供 UI 如实显示，不笼统报「更新失败」）。返回空串 = 可以更新。
inline QString refusalReason(bool hasQtRuntimeNextToExe, bool hasConfigRoot)
{
    if (!hasQtRuntimeNextToExe)
        return QStringLiteral("dev_layout");      // 开发态构建树，禁止走安装器
    if (!hasConfigRoot)
        return QStringLiteral("no_config_root");  // 非常规安装，数据根位置不明
    return QString();
}

} // namespace UpdateRules
