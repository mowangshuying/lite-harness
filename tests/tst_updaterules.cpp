// tst_updaterules.cpp —— 自更新判据纯头直测（src/UpdateRules.h，header-only 零 IO）
// 被测：版本解析与数值比较 / 发布资产择优（NSIS 安装包判据）/ digest 归一与比对 /
//       端点与 UA / 下载进度分母判据 / 可自更新性判定。
//
// 本套件为什么必须存在（不是凑覆盖率）：自更新是「一次做错、用户环境不可恢复」的操作，
// 而下面每条判据出错时程序都不会报错，只会安静地把环境搞坏：
//   · 版本比较若走字典序，`"s17.9" > "s17.11"` 为真——补丁位形态是本仓既定事实
//     （s17.10、s17.11 已发布），于是 17.11 的用户永远看不到 17.12 之后，或反向误判把
//     旧包当新版装上去。
//   · 资产判据宽松：安装器以 admin 运行，下错包=任意代码提权执行——错平台/错版本/
//     错后缀的资产都必须在择优层被拒，这比 zip 时代「下错包只是换体失败」严重一个量级。
//   · digest 缺失时若放行：等于「没校验也照样安装」，而安装器是提权执行的，校验和
//     是唯一防线，缺失必须 fail-closed。
// 这些在冒烟里全都看不出来（点一下「更新」照样转圈、照样报成功），只能逐条断言。
//
// 形态沿革：s17.12~s19.5 走 zip 下载+就地换体，本套件曾钉 zip 条目映射（zip-slip 白名单）、
// 换体计划与回滚顺序、marker 残留清理判据等段。发布形态改为仅 NSIS 安装包（用户裁决：
// 停发 zip）后，这些判据随 UpdateRules.h 对应段一起退役，成因链见台账安装包批。
//
// 零夹具依赖（不读 LITE_TEST_TMPROOT）：所有盘上事实以值或清单传入，本头零 IO，
// 任何环境全量执行。网络下载、提权拉起安装器、重启交接属 IO 侧
// （UpdateManager.cpp 链 Qt6::Network 因而进不了 ctest），验证手段是编译期等价 + 冒烟。

#include "TestHarness.h"

#include "UpdateRules.h"

#include <QString>
#include <QStringList>

namespace {

using TestHarness::check; // 判据密度高，逐条写 TestHarness:: 前缀会淹没判据本身

} // namespace

int tst_updaterules()
{
    // 返回失败增量而非裸 0：check 只累全局计数，硬写 return 0 会让 SUITE 行报 fail=0
    // 而进程退出码非零（本仓 main.cpp 的一致性门禁正是为此而设）。
    const int failBefore = TestHarness::failCount();

    // ---- ⓪ 形态校验兑现注释承诺：非 64 位 hex 两侧都不得相等；空版本段即拒 ----
    const QString h64(64, QLatin1Char('a'));
    check(UpdateRules::digestMatches(h64, QString(64, QLatin1Char('A'))),
          "digestMatches: 64-hex pair equal case-insensitively");
    check(!UpdateRules::digestMatches(QStringLiteral("abc"), QStringLiteral("ABC")),
          "digestMatches: short non-hex pair not equal (fail-closed)");
    check(!UpdateRules::digestMatches(h64, h64 + QLatin1Char('\n')),
          "digestMatches: trailing newline is not 64 hex");
    check(!UpdateRules::digestMatches(h64.left(63), h64.left(63)), "digestMatches: 63 chars rejected");
    int mm = 0, pp = 0, cc = 0;
    check(!UpdateRules::parseVersion(QStringLiteral("s17..13"), &mm, &pp),
          "parseVersion: empty middle segment rejected");
    check(!UpdateRules::parseVersion(QStringLiteral("17."), &mm, &pp), "parseVersion: trailing dot rejected");
    check(!UpdateRules::parseVersion(QStringLiteral(".17"), &mm, &pp), "parseVersion: leading dot rejected");
    check(!UpdateRules::parseVersion(QStringLiteral("s17.13."), &mm, &pp, &cc),
          "parseVersion: trailing dot (three-segment) rejected");

    // ---- ① 版本解析：认一段（s18 起）/「主.补丁」两段/「主.补丁.修订」三段，形态不符一律拒 ----
    int major = 0, patch = 0, micro = 0;
    check(UpdateRules::parseVersion(QStringLiteral("s17.11"), &major, &patch),
          "parseVersion: s-prefixed two-segment parses");
    check(major == 17 && patch == 11, "parseVersion: s17.11 -> (17,11)");
    check(UpdateRules::parseVersion(QStringLiteral("17.9"), &major, &patch) && major == 17 && patch == 9,
          "parseVersion: bare numeric form parses too");
    check(UpdateRules::parseVersion(QStringLiteral("v17.10"), &major, &patch) && patch == 10,
          "parseVersion: legacy v-prefix accepted (tag history v0.1.0)");
    check(UpdateRules::parseVersion(QStringLiteral("  s17.12  "), &major, &patch) && patch == 12,
          "parseVersion: surrounding whitespace trimmed");
    check(!UpdateRules::parseVersion(QString(), &major, &patch), "parseVersion: empty rejected");
    check(UpdateRules::parseVersion(QStringLiteral("s17"), &major, &patch) && major == 17 && patch == 0,
          "parseVersion: single segment parses since s18 (missing patch zero-padded, never rejected)");
    check(!UpdateRules::parseVersion(QStringLiteral("17.11.2"), &major, &patch),
          "parseVersion: a third segment is refused when the caller only asks for two, never truncated");
    check(UpdateRules::parseVersion(QStringLiteral("s17.13.1"), &major, &patch, &micro)
              && major == 17 && patch == 13 && micro == 1,
          "parseVersion: three-segment form parses once the caller asks for the third segment");
    check(UpdateRules::parseVersion(QStringLiteral("s17.13"), &major, &patch, &micro)
              && micro == 0,
          "parseVersion: two-segment form zero-pads the third segment (s17.13 == s17.13.0)");
    check(!UpdateRules::parseVersion(QStringLiteral("s17.13.x"), &major, &patch, &micro),
          "parseVersion: non-numeric third segment rejected");
    check(!UpdateRules::parseVersion(QStringLiteral("s17.13.1.2"), &major, &patch, &micro),
          "parseVersion: four segments rejected - the shipped shape is one to three");
    check(!UpdateRules::parseVersion(QStringLiteral("17.11.2"), &major, nullptr, &micro),
          "parseVersion: null out pointer rejected even on the three-segment overload");
    check(!UpdateRules::parseVersion(QStringLiteral("s17.x"), &major, &patch),
          "parseVersion: non-numeric patch rejected");
    check(!UpdateRules::parseVersion(QStringLiteral("+17.11"), &major, &patch),
          "parseVersion: toInt's tolerance for a leading sign is NOT inherited");
    check(UpdateRules::parseVersion(QStringLiteral("17.11 "), &major, &patch) && patch == 11,
          "parseVersion: trailing space tolerated (outer trim), body still two clean segments");
    check(!UpdateRules::parseVersion(QStringLiteral("s17.11"), nullptr, &patch),
          "parseVersion: null out pointer rejected, not dereferenced");
    // 一段形态（s18 起启用）：阶段 tag s13–s17 本就单段，但那时自更新模块尚未存在；
    // s18 起模块必须认得自身版本，否则 isUpdateAvailable 恒 false、静默断掉更新通道。
    // 一段没有可截断的尾段，故两指出参也接受（与三段的宽度规则不冲突）。
    check(UpdateRules::parseVersion(QStringLiteral("s18"), &major, &patch, &micro)
              && major == 18 && patch == 0 && micro == 0,
          "parseVersion: s18 -> (18,0,0) with all three out params");
    check(UpdateRules::parseVersion(QStringLiteral("18"), &major, &patch) && major == 18 && patch == 0,
          "parseVersion: bare single segment parses");
    check(UpdateRules::parseVersion(QStringLiteral("v18"), &major, &patch) && major == 18,
          "parseVersion: v-prefixed single segment parses");
    check(UpdateRules::parseVersion(QStringLiteral("  s18  "), &major, &patch) && major == 18,
          "parseVersion: single segment trimmed like the other shapes");
    check(!UpdateRules::parseVersion(QStringLiteral("s1a"), &major, &patch),
          "parseVersion: non-numeric single segment rejected");
    check(!UpdateRules::parseVersion(QStringLiteral("s"), &major, &patch),
          "parseVersion: prefix alone leaves zero segments, rejected");
    check(!UpdateRules::parseVersion(QStringLiteral("+18"), &major, &patch),
          "parseVersion: leading sign rejected on single segment too");
    check(!UpdateRules::parseVersion(QStringLiteral("s18"), nullptr, &patch),
          "parseVersion: null major out pointer rejected on single segment");

    // ---- ② 数值比较：字典序会在这里骗人，必须钉死 ----
    // 本仓真实发布链：s17.9 -> s17.10 -> s17.11。字典序认为 "17.9" > "17.10"，
    // 于是老用户会被判成「已是最新」而永远收不到更新，或反向被降级。
    check(UpdateRules::compareVersions(QStringLiteral("s17.10"), QStringLiteral("s17.9")) > 0,
          "compareVersions: 17.10 > 17.9 (lexicographic order would say the opposite)");
    check(UpdateRules::compareVersions(QStringLiteral("s17.11"), QStringLiteral("s17.12")) < 0,
          "compareVersions: 17.11 < 17.12");
    check(UpdateRules::compareVersions(QStringLiteral("s17.11"), QStringLiteral("s17.11")) == 0,
          "compareVersions: identical versions compare equal");
    check(UpdateRules::compareVersions(QStringLiteral("s18.0"), QStringLiteral("s17.99")) > 0,
          "compareVersions: major dominates patch");
    check(UpdateRules::compareVersions(QStringLiteral("bad"), QStringLiteral("s17.11")) == 0,
          "compareVersions: unparsable input yields 0 (treated as not-an-update)");
    // 三段形态（s17.13.1 起启用）。这三条钉的是「补丁位与修订位谁大」——
    // 若只比前两段，s17.13.1 会被判成与 s17.13 相等，刚发的补丁版当场消失。
    check(UpdateRules::compareVersions(QStringLiteral("s17.13.1"), QStringLiteral("s17.13")) > 0,
          "compareVersions: s17.13.1 > s17.13 (the third segment must participate, not be ignored)");
    check(UpdateRules::compareVersions(QStringLiteral("s17.13.1"), QStringLiteral("s17.14")) < 0,
          "compareVersions: the patch segment still outranks the revision segment (s17.13.1 < s17.14)");
    check(UpdateRules::compareVersions(QStringLiteral("s17.13.10"), QStringLiteral("s17.13.9")) > 0,
          "compareVersions: third segment compares numerically, not lexicographically");
    check(UpdateRules::compareVersions(QStringLiteral("s17.13"), QStringLiteral("s17.13.0")) == 0,
          "compareVersions: a missing third segment is zero, so s17.13 == s17.13.0");
    // 一段（s18）：缺段按 0 计的跨形态等值，与跨阶段量级。
    check(UpdateRules::compareVersions(QStringLiteral("s18"), QStringLiteral("s17.13.1")) > 0,
          "compareVersions: s18 > s17.13.1 (a new stage outranks any patch/revision)");
    check(UpdateRules::compareVersions(QStringLiteral("s18"), QStringLiteral("s18.0")) == 0,
          "compareVersions: s18 == s18.0 (missing patch is zero)");
    check(UpdateRules::compareVersions(QStringLiteral("s18"), QStringLiteral("s18.0.0")) == 0,
          "compareVersions: s18 == s18.0.0 (both missing segments are zero)");
    check(UpdateRules::compareVersions(QStringLiteral("s18"), QStringLiteral("s18.1")) < 0,
          "compareVersions: s18 < s18.1 (the patch segment still participates)");
    check(UpdateRules::compareVersions(QStringLiteral("s9"), QStringLiteral("s10")) < 0,
          "compareVersions: single segments compare numerically, not lexicographically");

    // ---- ③ 是否该更新：宁可不更新，也不基于垃圾串动手 ----
    check(UpdateRules::isUpdateAvailable(QStringLiteral("s17.11"), QStringLiteral("s17.12")),
          "isUpdateAvailable: newer remote tag offers an update");
    check(!UpdateRules::isUpdateAvailable(QStringLiteral("s17.11"), QStringLiteral("s17.11")),
          "isUpdateAvailable: same version is not an update");
    check(!UpdateRules::isUpdateAvailable(QStringLiteral("s17.12"), QStringLiteral("s17.11")),
          "isUpdateAvailable: older remote never downgrades");
    check(UpdateRules::isUpdateAvailable(QStringLiteral("s17.9"), QStringLiteral("s17.10")),
          "isUpdateAvailable: 17.9 -> 17.10 IS an update (the patch-digit trap)");
    check(!UpdateRules::isUpdateAvailable(QStringLiteral("s17.11"), QStringLiteral("nightly")),
          "isUpdateAvailable: unparsable remote tag refuses to update");
    check(!UpdateRules::isUpdateAvailable(QString(), QStringLiteral("s17.12")),
          "isUpdateAvailable: unparsable local version refuses to update");
    // 三段：这两条是「发 s17.13.1」能不能被看见的正反两面。
    check(UpdateRules::isUpdateAvailable(QStringLiteral("s17.13"), QStringLiteral("s17.13.1")),
          "isUpdateAvailable: s17.13 -> s17.13.1 IS an update (the reason three segments exist)");
    check(!UpdateRules::isUpdateAvailable(QStringLiteral("s17.13.1"), QStringLiteral("s17.13")),
          "isUpdateAvailable: s17.13.1 never downgrades to s17.13");
    // 一段：「发 s18」能否被看见的正反两面，与装上 s18 后的自等价。
    // 注意方向：s17.13.1 实例的旧判据不认单段远端串，应用内看不到 s18（须手动升级）；
    // 这里钉的是**放宽后**的判据（s18 起实例之间、以及新判据回看旧版）的行为。
    check(UpdateRules::isUpdateAvailable(QStringLiteral("s17.13.1"), QStringLiteral("s18")),
          "isUpdateAvailable: s17.13.1 -> s18 IS an update once one segment is accepted");
    check(!UpdateRules::isUpdateAvailable(QStringLiteral("s18"), QStringLiteral("s17.13.1")),
          "isUpdateAvailable: s18 never downgrades to s17.13.1");
    check(!UpdateRules::isUpdateAvailable(QStringLiteral("s18"), QStringLiteral("s18.0")),
          "isUpdateAvailable: s18 vs s18.0 is equality, not an update");
    check(UpdateRules::isUpdateAvailable(QStringLiteral("s18"), QStringLiteral("s18.1")),
          "isUpdateAvailable: s18 -> s18.1 IS an update");
    check(UpdateRules::isUpdateAvailable(QStringLiteral("s17.13.1"), QStringLiteral("s17.13.2")),
          "isUpdateAvailable: s17.13.1 -> s17.13.2 offers the next revision");

    // ---- ④ 资产择优（安装包判据）：安装器以 admin 运行，下错包=提权执行错代码 ----
    // 判据曾是 "-win64.zip"（换体形态）；停发 zip 后同步改为 "-win64.exe"，
    // 且**旧 zip 资产必须不再被选中**——zip 换体在 Program Files 下不可行，
    // 把 zip 拖下来只会以 digest_mismatch 之外的方式失败或做出半新半旧的事。
    const QStringList assets = {
        QStringLiteral("lite-harness-s17.12-darwin.tar.gz"),
        QStringLiteral("lite-harness-s17.12-win64.exe"),
        QStringLiteral("lite-harness-s17.12-linux-x64.tar.gz"),
    };
    check(UpdateRules::pickAssetName(assets, QStringLiteral("s17.12"))
              == QStringLiteral("lite-harness-s17.12-win64.exe"),
          "pickAssetName: selects the win64 installer among other platforms");
    check(UpdateRules::pickAssetName(assets, QString())
              == QStringLiteral("lite-harness-s17.12-win64.exe"),
          "pickAssetName: empty tag still filters by -win64.exe suffix");
    check(UpdateRules::pickAssetName(assets, QStringLiteral("s17.11")).isEmpty(),
          "pickAssetName: tag mismatch yields no asset rather than a wrong-version installer");
    check(UpdateRules::pickAssetName(
              {QStringLiteral("lite-harness-s17.12.exe")}, QString()).isEmpty(),
          "pickAssetName: an exe without the -win64 suffix is not accepted");
    // 退役反钉：zip 时代资产在新判据下必须落选（存量旧 Release 的 zip 不会被新实例误下）
    check(UpdateRules::pickAssetName(
              {QStringLiteral("lite-harness-s17.12-win64.zip")}, QStringLiteral("s17.12")).isEmpty(),
          "pickAssetName: legacy -win64.zip assets are no longer selected (installer-only era)");
    // 同名双资产（过渡期 Release 可能 zip+exe 并存）：必须取 exe
    const QStringList dual = {
        QStringLiteral("lite-harness-s17.12-win64.exe"),
        QStringLiteral("lite-harness-s17.12-win64.zip"),
    };
    check(UpdateRules::pickAssetName(dual, QStringLiteral("s17.12"))
              == QStringLiteral("lite-harness-s17.12-win64.exe"),
          "pickAssetName: co-located legacy zip never outranks the installer exe");
    const QStringList dup = {
        QStringLiteral("lite-harness-s17.12-win64.exe"),
        QStringLiteral("lite-harness-s17.11-win64.exe"),
    };
    check(UpdateRules::pickAssetName(dup, QString())
              == QStringLiteral("lite-harness-s17.11-win64.exe"),
          "pickAssetName: multiple hits resolve to the sorted first (no API-order drift)");
    check(UpdateRules::pickAssetName(QStringList(), QStringLiteral("s17.12")).isEmpty(),
          "pickAssetName: empty asset list yields nothing");

    // ---- ⑤ digest：缺失/形态错一律当「不可信」，绝不因缺而降级放行 ----
    const QString good = QStringLiteral("sha256:") + QString(64, QLatin1Char('a'));
    check(UpdateRules::normalizeDigest(good) == QString(64, QLatin1Char('a')),
          "normalizeDigest: strips the sha256: prefix");
    check(UpdateRules::normalizeDigest(QStringLiteral("SHA256:") + QString(64, QLatin1Char('A')))
              == QString(64, QLatin1Char('a')),
          "normalizeDigest: lowercases hex (API casing is not a contract)");
    check(UpdateRules::normalizeDigest(QString(64, QLatin1Char('b'))) == QString(64, QLatin1Char('b')),
          "normalizeDigest: bare hex without prefix accepted");
    check(UpdateRules::normalizeDigest(QStringLiteral("sha256:") + QString(63, QLatin1Char('a'))).isEmpty(),
          "normalizeDigest: 63 chars is not a sha256");
    check(UpdateRules::normalizeDigest(QStringLiteral("sha256:") + QString(64, QLatin1Char('g'))).isEmpty(),
          "normalizeDigest: non-hex characters rejected");
    check(UpdateRules::normalizeDigest(QString()).isEmpty(), "normalizeDigest: empty stays empty");
    check(UpdateRules::normalizeDigest(QStringLiteral("sha512:") + QString(128, QLatin1Char('c'))).isEmpty(),
          "normalizeDigest: a sha512 digest is not silently reinterpreted as sha256");

    const QString hex = QString(64, QLatin1Char('d'));
    check(UpdateRules::digestMatches(hex, hex), "digestMatches: equal digests pass");
    check(UpdateRules::digestMatches(hex.toUpper(), hex), "digestMatches: comparison is case-insensitive");
    check(!UpdateRules::digestMatches(hex, QString(64, QLatin1Char('e'))),
          "digestMatches: different digests fail");
    check(!UpdateRules::digestMatches(QString(), hex),
          "digestMatches: empty computed digest never passes (fail-closed)");
    check(!UpdateRules::digestMatches(hex, QString()),
          "digestMatches: missing API digest never passes -- no digest means no install");

    // ---- ⑥ 可自更新性：开发态必须拒绝，否则安装器会在构建树上跑 ----
    // 第三参数 isWritableInstallRoot 已随 zip 换体退役：写安装树的是提权后的安装器，
    // Program Files 对运行实例只读是**常态**而非拒绝理由（config/log 写权限由安装器
    // icacls 授权解决，见 CMakeLists 安装包批注释）。
    check(UpdateRules::canSelfUpdate(true, true),
          "canSelfUpdate: release layout with config root is allowed");
    check(!UpdateRules::canSelfUpdate(false, true),
          "canSelfUpdate: dev layout (no Qt runtime beside exe) is refused");
    check(!UpdateRules::canSelfUpdate(true, false),
          "canSelfUpdate: missing config root is refused (data root location unknown)");
    check(!UpdateRules::canSelfUpdate(false, false),
          "canSelfUpdate: all-false is refused");
    check(UpdateRules::refusalReason(true, true).isEmpty(),
          "refusalReason: allowed layout reports no reason");
    check(UpdateRules::refusalReason(false, true) == QStringLiteral("dev_layout"),
          "refusalReason: dev layout names itself (UI must not say a generic failure)");
    check(UpdateRules::refusalReason(true, false) == QStringLiteral("no_config_root"),
          "refusalReason: missing config root names itself");
    // 两条同时不满足时报第一条：顺序即优先级，dev_layout 最先（开发态是最常见误触面）
    check(UpdateRules::refusalReason(false, false) == QStringLiteral("dev_layout"),
          "refusalReason: precedence is dev_layout first");

    // ---- ⑦ 端点字符串：拼错的后果是「静默没有更新」，UI 上看不出来 ----
    check(UpdateRules::releaseApiUrl(QStringLiteral("mowangshuying/lite-harness"))
              == QStringLiteral("https://api.github.com/repos/mowangshuying/lite-harness/releases/latest"),
          "releaseApiUrl: canonical Releases endpoint for the shipped slug");
    check(UpdateRules::releaseApiUrl(QStringLiteral("  mowangshuying/lite-harness  "))
              == UpdateRules::releaseApiUrl(QStringLiteral("mowangshuying/lite-harness")),
          "releaseApiUrl: surrounding whitespace does not change the endpoint");
    check(UpdateRules::releaseApiUrl(QStringLiteral("mowangshuying")).isEmpty(),
          "releaseApiUrl: a slug without owner/repo yields NO url rather than a guaranteed-404 one");
    check(UpdateRules::releaseApiUrl(QString()).isEmpty(), "releaseApiUrl: empty slug yields no url");
    check(!UpdateRules::releaseApiUrl(QStringLiteral("a/b/c")).isEmpty(),
          "releaseApiUrl: a slug containing slashes is passed through (owner/repo is the contract)");

    // GitHub REST API 缺 User-Agent 一律拒答——本机实测：不带 UA 失败、带 UA 返回 200。
    // 而这个失败在 UI 上与「网络不通」「已是最新」完全同形，所以 UA 是判据不是风格。
    const QString ua = UpdateRules::userAgentFor(QStringLiteral("s17.11"));
    check(ua.startsWith(QStringLiteral("lite-harness/")), "userAgentFor: identifies the product");
    check(ua.contains(QStringLiteral("s17.11")), "userAgentFor: carries the running version (support asks for it)");
    check(UpdateRules::userAgentFor(QString()).contains(QStringLiteral("unknown")),
          "userAgentFor: empty version degrades to a literal 'unknown', never an empty UA");
    check(UpdateRules::userAgentFor(QString()).contains(QStringLiteral("lite-harness/")),
          "userAgentFor: still non-empty and product-prefixed without a version");

    check(UpdateRules::assetSizeOrUnknown(55858237) == 55858237,
          "assetSizeOrUnknown: a declared size passes through (progress denominator)");
    check(UpdateRules::assetSizeOrUnknown(0) == -1 && UpdateRules::assetSizeOrUnknown(-5) == -1,
          "assetSizeOrUnknown: a missing size becomes -1, never 0 (0 would render a 100% instant progress)");

    // ---- ⑧ 进度分母判据（环与说明位文案共用，s17.12）----
    // 这条判据出错时不抛异常、不返回失败，只是把一个还在下的包显示成「已下完」或反过来。
    check(UpdateRules::progressPercentOrUnknown(50, 100) == 50,
          "progressPercentOrUnknown: a known denominator yields the plain percentage");
    check(UpdateRules::progressPercentOrUnknown(0, 100) == 0,
          "progressPercentOrUnknown: zero bytes of a known total is a real 0%, not 'unknown'");
    check(UpdateRules::progressPercentOrUnknown(100, 100) == 100,
          "progressPercentOrUnknown: a finished download reads exactly 100");
    // 未知分母必须走 -1 出口。这是 assetSizeOrUnknown 刻意留 -1 而不是 0 的全部理由：
    // 拿 0 当分母要么除零、要么被钳成 100%，而 100% 会让用户以为已经下完。
    check(UpdateRules::progressPercentOrUnknown(1024, -1) == -1,
          "progressPercentOrUnknown: an unknown denominator (-1) is never a percentage");
    check(UpdateRules::progressPercentOrUnknown(1024, 0) == -1,
          "progressPercentOrUnknown: a zero denominator is refused, not divided by");
    check(UpdateRules::progressPercentOrUnknown(-1, 100) == -1,
          "progressPercentOrUnknown: a negative received is 'unknown', never a negative ring");
    // received > total 在真实链路里会发生（Content-Length 中途变化、多算了头部字节），
    // 137% 画在环上是几何无意义的（弧长溢出整圆）。
    check(UpdateRules::progressPercentOrUnknown(137, 100) == 100,
          "progressPercentOrUnknown: received beyond total clamps to 100, never an over-full arc");
    check(UpdateRules::progressPercentOrUnknown(9223372036854775807LL, 9223372036854775807LL) == 100,
          "progressPercentOrUnknown: INT64_MAX takes the clamp path, not the received * 100 overflow");
    check(UpdateRules::progressPercentOrUnknown(9223372036854775807LL, 1) == 100,
          "progressPercentOrUnknown: a huge received over a tiny total still clamps instead of wrapping");
    // 上面两条都落在 `received >= total` 的钳位分支里，**碰不到**真正危险的那条路：
    // `received < total` 且 received 超过 INT64_MAX/100 时，`received * 100` 是有符号溢出（UB）。
    // 这三条钉住分路本身，而不是钉住一个恰好安全的输入组合。
    check(UpdateRules::kPercentSafeMax == 9223372036854775807LL / 100,
          "kPercentSafeMax: the integer-path ceiling is INT64_MAX/100, single-sourced with the function body");
    check(UpdateRules::progressPercentOrUnknown(UpdateRules::kPercentSafeMax, 9223372036854775807LL) == 0,
          "progressPercentOrUnknown: exactly at the ceiling still takes the exact integer path");
    check(UpdateRules::progressPercentOrUnknown(UpdateRules::kPercentSafeMax + 1, 9223372036854775807LL) < 100,
          "progressPercentOrUnknown: one past the ceiling switches paths and still never reports a finished download");
    // 最该钉的一条：received = total-1（还差一个字节没下完）时，双精度舍入会把比值抬成整 100.0，
    // 于是「还差一个字节」显示成「已下完」——正是这条判据存在的全部理由所要防的事。
    // 浮点分支的再钳一次把这条路堵死：无论舍入往哪边，结果都必须是 99。
    check(UpdateRules::progressPercentOrUnknown(9223372036854775806LL, 9223372036854775807LL) == 99,
          "progressPercentOrUnknown: total-1 over total reads 99, never a rounding-made 100 (the fake 'done' state)");
    check(UpdateRules::progressPercentOrUnknown(9223372036854775806LL, 9223372036854775807LL)
              != UpdateRules::progressPercentOrUnknown(9223372036854775807LL, 9223372036854775807LL),
          "progressPercentOrUnknown: an unfinished download is distinguishable from a finished one at the top end");
    // 整数截断口径要钉死：渲染层若以为它是四舍五入，会在 99.6% 处显示 100% 而实际还在下。
    check(UpdateRules::progressPercentOrUnknown(999, 1000) == 99,
          "progressPercentOrUnknown: truncates toward zero, so a partial download never reads 100");
    check(UpdateRules::progressPercentOrUnknown(1, 3) == 33 && UpdateRules::progressPercentOrUnknown(2, 3) == 66,
          "progressPercentOrUnknown: thirds truncate consistently (no rounding drift between text and ring)");
    // 真实包体尺寸：55,858,237 字节是本机实测 CI 资产大小，中途值必须落在 (0,100) 内。
    check(UpdateRules::progressPercentOrUnknown(27929118, 55858237) == 49,
          "progressPercentOrUnknown: a real asset size yields a plausible mid-download percentage");

    return TestHarness::failCount() - failBefore;
}
