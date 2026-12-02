# AGENTS.md 逐批次验收台账

<!-- 本文件不经 ProjectInstructions 注入模型（注入只读仓库根 AGENTS.md），故体量无预算约束。 -->

从 `AGENTS.md` **逐字搬入**的「逐批次复测 / 实跑登记」段落。搬运是纯移动、零改写：每块原文完整
保留，含其中「上面各组登记原样保留、本块不复用其数字」的历史值。

## 为什么搬出来（本轮实测）

- `AGENTS.md` 搬运前现值 **154,145** 码元，而注入预算 `AgentConst::kProjectInstructionsCharBudget
  = 16000`（`src/AgentConstants.h:455`），截断点在 `ProjectInstructions::formatSection` 的
  `text.left(budgetChars)`（`src/ProjectInstructions.h:82`）。
- 原 `## 构建` 节那条 CPack 条目**单行即 26,557 码元**，其第 582 码元之后全是逐批复测数字。
  于是注入窗口被打包历史整段吃掉，真正的规则（测试口径 / 架构 / 关键约定 / 发布授权 / 禁翻区）
  **一条都进不去**——`禁翻` 首次出现在 offset 81,093、`tr()` 在 74,852、`worktree` 在 43,565，
  全在窗口外。
- 这正是 `ProjectInstructions.h` 头注释自己登记的风险「截断静默吞尾：16000 字符后的规则凭空
  消失」在现仓的兑现形态。

## 新增登记的落点（纪律）

批次收口时的「××批复测 / 实跑登记 / 冒烟取证」写进**本文件末尾**，不再追加进 `AGENTS.md`——
每往 AGENTS.md 追加一次，就把它的规则往截断区外推一段，下一轮读注入内容的代理看到的更少。
`AGENTS.md` 里只留：当轮判据（现值）+ 指向本文件的一行指针。

判据口径不变：仍按「不改历史只登记」「归因一律逐修订 `git diff --numstat <rev>~..<rev>`」执行，
复算仍须 `git cat-file blob` 落原始字节再 `ReadAllLines`，不走 PowerShell 文本管道。

---
## 一、打包（CPack ZIP）逐批复测

**s18 压缩 UI 可见性批复测（本机现值；前面 s17.12 那组登记原样保留，本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + **19 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,035,095 字节**。比上句登记的 74 多出的那 1 条全在 `bin/`（18→19 枚文件），本轮实测清单为：exe + `qt.conf` + 6 枚 Qt6 运行时（Core/Core5Compat/Gui/Network/Svg/Widgets）+ 8 枚 VC 运行库（concrt140、msvcp140 及 _1/_2/_atomic_wait/_codecvt_ids、vcruntime140 及 _1）+ 3 枚图形运行时（D3Dcompiler_47/dxil/opengl32sw）。**这 1 的漂移与代码改动无关，且早于本批**：同一台机器上改动前既有的包（8:50:10、由改动前的 exe 打出）已是 57,034,437 字节，与本轮新包只差 658 字节（exe 自身长了 1,536 字节，压缩后包体只涨这么多——说明旧包里 `bin/` 也已是 19 枚文件），而两者都远高于上句的 56,361,719——本机条目数/字节数自 s17.12 那次登记后已随 Qt 安装内容漂移。**s18.2 本地四段轻量压缩卡批打包复测（本机现值，当轮实测；上面 s17.12 与 s18 两组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + 19 文件）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,037,292 字节**，sha256 `352E77C832A44BFB700C2D39F5635F12088C3EE816718698BED4BC89641DA30D`。**条目数与上句 s18 那组逐项相同**（本机 Qt 安装内容未再漂移），只字节数 +2,197（57,035,095→57,037,292）；包内 `bin/lite-harness.exe` 未压缩 35,780,096 / 压缩后 31,152,874、条目 mtime 11:59:10，与本轮构建产物 sha256 逐字相同（`A1FEA7263DF01B1F41156175D15FDCE7DA4236885395060B8A1B114D87F27D1E`，MATCH=True）——即包内 exe 确为本轮改动后的产物、不是旧 exe 重打。**宿主译文不在包内 loose 文件里**：`translations/` 那 30 枚全是 windeployqt 带来的 `qt_*.qm`，宿主自己的 `lite-harness_en_US.qm`/`zh_CN.qm` 经 `qt_add_resources(PREFIX "/i18n")` **内嵌进 exe**（运行时 `:/i18n/…`），lrelease 产物落 `build/` **本级**（不是 `build/bin/`，按 `build/bin/lite-harness_*.qm` 找会扑空），本轮 11:57:43/44 重编 → rcc `qrc_lite-harness_translations.cpp` 11:57:50 → exe 11:59:11 链接，故本批 8 条新译文随 exe 重编即进包、无需额外打包动作；根级 `install(CODE)` 清理删掉 staging `bin/` 内非 exe 文件属预期、不是漏打。**取证口径坑（本批实测）**：`.qm` 里**译文按 UTF-16 存、源串按 UTF-8 存**，故用 UTF-8 解码整文件搜英文译文必全 False（搜中文源串却 True，形成「中文在英文不在」的假不对称）——须按 UTF-16LE/BE 各搜一遍；本批 8 条按此口径全部命中（`Offloaded`/`Archived`/`oversized tool results` 命中 BE，`Micro-compacted`/`Trimmed` 命中 LE）。**s18.1 发布批打包复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 三组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + 19 文件）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,037,605 字节**，sha256 `CCC58FFFAD6893DBE929768AF8D08EF3D097CC3B177AFA6870C2B2F02641F1A2`；产物名随版本单源自动变 `build/lite-harness-s18.1-win64.zip`（`CPACK_PACKAGE_FILE_NAME` 从 `${PROJECT_VERSION}` 派生，无需手改）。条目数与上两组逐项相同，字节数 +313（57,037,292→57,037,605）；包内 `bin/lite-harness.exe` 未压缩 35,780,096 / 压缩后 31,152,887、条目 mtime 13:45:26，与本轮构建产物 sha256 逐字相同（`C971A12A75C6FD7250E33C6ADEDBF5D7C285A56573AE0D0E1CAC80F558F2B734`，MATCH=True；与 s18.2 那轮的 `A1FEA726…` 不同 → 确为新二进制，**未压缩字节数相同不代表同一产物**，PE 节对齐可吸收版本串增长的那几字节）。**版本串取证须按存储形态分别判**：包内 exe 与 `build/bin` exe 的 UTF-16LE 形态均 `s18.1` 命中 1、旧 `s18`（后不接 `.` 或数字）命中 **0**；UTF-8 侧另有 5 处 `s18` 命中，逐处查前后字节（94/75、239/104、207/238、245/191、40/124）确认全是二进制垃圾里的偶然字节序列、非版本串——只搜 ASCII 会假报「未找到」，只搜 UTF-8 会假报「有旧版残留」，两侧都要按形态判。**s18.1 CI 发布资产复测（API + Range 尾部中央目录实测，当轮；上面 s17.12 / s18 / s18.2 / s18.1 四组登记原样保留、本块不复用其数字）:** CI 资产 `lite-harness-s18.1-win64.zip` = **69 条目（10 目录 + 59 文件）**，`bin/` 19（1 目录 + **18 文件**）+ `plugins/` 19（8 目录 + **11 文件**）+ `translations/` 31（1 目录 + **30 文件**），**55,900,756 字节**，API `digest=sha256:4ded3312b402a5b04cbd1c42516c6a996b35a4d0985be75acc99bddedadce1e4`、`state=uploaded`；包内 exe 未压缩 35,780,096 / 压缩后 **31,151,425**（本地那份压缩后 31,152,887，未压缩字节数相同而压缩后不同，再次印证「未压缩字节数相同不代表同一产物」）。**条目数与 s17.12 那轮 CI 登记（69）逐项相同**，只字节数 **+42,519**（55,858,237→55,900,756）→ CI 侧条目数稳定（install-qt-action 钉住 Qt 内容），漂移只在字节数；上面那句「CI 那份本轮未复测、维持原登记」是 s18.1 本地打包轮的如实陈述，**本块即其复测**。**本地 vs CI 差异首次逐项定位（集合差实测，非推测）**：本地 75 − CI 69 = **6 枚，且 CI-only 条目为 0**（CI 是本地的严格子集）——`bin/dxil.dll` 1 枚 + `plugins/imageformats/` 的 `qicns`/`qtga`/`qtiff`/`qwbmp`/`qwebp` 5 枚；`translations/` 两侧均 **30 枚且零差异**。**故上面「两者不等源于构建环境（本机 Qt/翻译文件与 runner 上的不同）」里的「翻译文件」一项本轮被证伪**：差异全在 windeployqt 从各自 Qt 安装带出的可选组件（本机 Qt 含 dxil 与那 5 枚 imageformats 插件、runner 的 Qt 不含），与宿主译文无关（宿主 `.qm` 本就内嵌 exe、不在 loose 文件里）。**Release 元数据端到端核验**：tag 流 run `44470280450`（branch=s18.1、sha=432e70d）`completed/success`；Release `published=2026-11-19T06:37:12Z`、`draft=False`、`prerelease=False`、简介 **1516 字符**且 `### 相对 s18 的变更` 与 `### 产物` **两节均在** → 证明改用 `--cleanup=verbatim` 重打 tag 的修正端到端生效（CI 的 `Read tag annotation as release notes` 没把标题当注释剥掉）。**取证方法坑（本轮两次踩中）**：① 全量下载 56MB 在本机网络约 32KB/s，撞工具 120s 硬顶只拿到 3,874,048 字节（7%）——**条目数复测不必下整包**；② **后缀 Range（`bytes=-N`）被释放资产 CDN 拒 501 未实现**，改**显式 from-to Range**（`bytes=55638612-55900755`）即 **206** 成功（`accept_ranges=bytes`、`content_range` 回显总长 55900756）→ 只取尾部 256KB 解析 EOCD（`cd_size=8054`、`cd_offset=55892680`）+ 中央目录即得全部 69 个条目名与压缩/未压缩大小。**但 sha256 全量校验仍需整包**，本轮未做，故 digest 取 API 权威值（自更新校验本就取 API digest、不依赖本地实算）。**s18.3 多 Provider 配置批本地打包复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 / s18.1 四组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **74 条目（10 目录条目 + 64 文件）**，`bin/` 19（1 目录 + **18 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**56,437,335 字节**，sha256 `A1BB19A7C0239D35B3B24BDDF5B22DCE87C3107770E4F41009FB169426FC7AA2`；包内 `bin/lite-harness.exe` 未压缩 35,855,872 / 压缩后 31,189,231、条目 mtime 12:40:56，与 `build/bin` 产物 sha256 逐字相同（`454F8449BE9828AF3837C238A5C032DA7E8E3E1F8544743134022B9AFD9D5038`，MATCH=True）；版本串按 UTF-16LE 形态判：`s18.1` 命中 1、旧 `s18`（后不接 `.` 或数字）命中 0。出包前置门禁同轮实测：`ctest` 1/1 Passed、直跑测试 exe `pass=2695 fail=0 skip=1`（与「覆盖现状」节 s18.3 登记同值）。**条目数 75→74 的 1 枚差值精确定位在 `bin/dxil.dll`**：本机 `C:\Qt\6.9.0\msvc2022_64\bin\dxil.dll` 本轮实测**已不存在**（该目录只剩 `d3dcompiler_47.dll`），windeployqt 无从携带，故 `bin/` 回到 18 枚文件——纯环境侧 Qt 安装内容漂移，与本批代码改动无关；且按上块 CI 差异定位，**官方 CI 资产从来不含 `dxil.dll`**（本地 − CI 的 6 枚里就有它），故本形态与发布产物方向一致、不是缺漏。磁盘上更早那两份 zip 亦实测同为 74 条目 / 无 dxil（`lite-harness-s18-win64.zip` 56,395,893 字节），可见 s18/s18.2/s18.1 三组登记的 75 是当时 Qt 状态、其后本机即漂移，再次印证「每次按当轮实测重记」。**打包名仍是 `lite-harness-s18.1-win64.zip`**（`project VERSION` 未随 s18.2/s18.3 批次 bump，见「发布」节「提交信息里的批次标签不等于已发布的版本号」），本轮整包覆盖写入了磁盘上原有那份同名包（旧值 56,402,427 字节 / sha256 `092A33DAD4AF2F87DAAA8018F74C160FEE78D0A88EFE7F28F9EBE71DBDFF6D99`）——**若要把 s18.2+s18.3 的改动作为发布物，须先走「发布」节 bump 版本 + `git grep` 同步文档示例版本号，否则 Release 资产名与内容版本不符**。**取证口径坑（本轮踩中）**：CPack ZIP generator 会加一层顶层目录 `lite-harness-s18.1-win64/`，条目名是 `lite-harness-s18.1-win64/bin/…` 形态，按 `bin/`、`plugins/` 直接前缀匹配会全落空、假报「0 条目」与「取不到 `bin/lite-harness.exe`」，须先剥掉顶层目录前缀再计数。**s18.2 发布批打包复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 / s18.1 / s18.3 五组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **74 条目（10 目录条目 + 64 文件）**，`bin/` 19（1 目录 + 18 文件）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**56,437,336 字节**，sha256 `FE41ADDF3B44D2104271852933CB35626BE08EEAF0C42A9ADC2E03F8376E6833`；产物名随版本单源自动变 `build/lite-harness-s18.2-win64.zip`（本轮新建，未覆盖磁盘上 s18.1 那份同名旧包）。包内 `bin/lite-harness.exe` 未压缩 35,855,872 / 压缩后 31,189,232、条目 mtime 16:40:06，与 `build/bin` 产物 sha256 逐字相同（`A40CF7FA2F8CB0B53E2CDCA1687331F035C0F68876DF67391BC58A678D415DF4`，MATCH=True；与 s18.3 那轮的 `454F8449…` 不同 → 确为新二进制，**未压缩字节数与上轮相同仍不代表同一产物**）。条目数与上组逐项相同、字节数 +1（56,437,335→56,437,336）。**版本串取证（本轮多踩一个偏移判重坑）**: UTF-16LE 形态 `s18.2` 命中 **1**（偏移 3,726,632）、旧 `s18.1` 命中 **0**；UTF-8 侧 `s18.2` 命中 **0**（`QStringLiteral` 字面量只存 UTF-16，只搜 UTF-8 会假报「没写进去」）；UTF-16BE 侧那 1 处命中偏移 **3,726,631**、与 LE 只差 1 字节，逐字节看上下文是 `00 00 73 00 31 00 38 00 2E 00 32 00 00 00`——即**同一段 LE 字节被前移一字节读出的假第二处**，不是两份拷贝。故按形态各搜一遍时**必须用偏移判重**，否则会把一处报成「命中 2、疑有残留」。出包前置门禁同轮实测：全量 Release 构建 `BUILD_EXIT=0`、`error C`/`LNK`/`error MSB` 计数 **0**、34 条 `warning C` 全在 `3rdparty/FluentUI` 头（`FluStyleSheetUtils.h` C4100，第三方豁免）；`ctest` 两形态均 `100% tests passed, 0 tests failed out of 1`，直跑测试 exe 无夹具 `pass=1684 fail=0 skip=35`、带夹具 `pass=2695 fail=0 skip=1`（与「覆盖现状」节 s18.3 登记同值——本批只改夹具示例串、零新增断言，套件三口径仍 39/39/39）。**冒烟（按本条上方「冒烟实例的起法与驱动」口径）:** `Process::Start` + `UseShellExecute=$false` 起 `build/bin` exe，`ALIVE_AFTER_8S=True`、`TITLE=[lite-harness]`、`RESPONDING=True`、UIA `FromHandle` 顶层 3 个 Group 子节点、`CopyFromScreen` 截屏 351,689 字节、`CloseMainWindow()`（同 WM_CLOSE，走 closeEvent 守卫）后 20s 内 `EXITED_WITHIN_20S=True`/`EXITCODE=0`；安装版宿主（PID 23432）全程未动。**冒烟脚本坑（本轮踩中）:** v1 版写了 `New-Object System.Drawing.Bitmap($p.MainWindowHandle)`——把**窗口句柄当图像句柄**构造 Bitmap，脚本直接挂死撞 120s 硬顶，还留下一个 `build/bin` 孤儿实例（按可执行路径过滤收掉，未按名扫）。截屏只需按 `Screen::PrimaryScreen.Bounds` 自建 Bitmap，**别拿 HWND 构造**；另：全树 `FindAll(TrueCondition)` 在 Qt 窗口上也可能挂死，冒烟取 UIA 证据用 `TreeScope::Children` 有界遍历即可。**诚实边界:** 设置页「关于」与侧栏页脚的版本 QLabel 不经 UIA Name 暴露，视觉终态须人眼核对截图（沿用 s18.1 那轮登记的同一边界）；版本值本身由**单源编译期等价 + 二进制取证**钉住（`LITE_VERSION` 宏 → `App.cpp setApplicationVersion` → `SessionSidebar` 页脚与 `SettingsPage` 两处直读 `applicationVersion()`、无分支无硬编码，加上包内与 `build/bin` exe 的 UTF-16LE `s18.2` 各恰 1 处、旧串 0 处）。**s18.4 下拉热刷新修复批本地打包复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 / s18.1 / s18.3 / s18.2发布 六组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **74 条目（10 目录条目 + 64 文件）**，`bin/` 19（1 目录 + **18 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**56,436,143 字节**，sha256 `9C4FC2AC5294F207EE6281E24AEC8B67FE5FF5B7D931884F4E246029EAE10C45`；`loose-elsewhere=0`（顶层除三目录外无散文件，与 s18.3/s18.2发布 两组同形）。包内 `bin/lite-harness.exe` 未压缩 35,853,312 / 压缩后 31,188,039、条目 mtime 00:07:48，与 `build/bin` 产物 sha256 逐字相同（`B5615A449BFEBFE1859E834F3ED7587237046A32D02ABCDD0302255127D9FA52`，MATCH=True）→ 包内确为本批含下拉热刷新修复的二进制。**条目数与 s18.3 / s18.2发布 两组逐项相同**（本机 Qt 未再漂移、`bin/dxil.dll` 仍缺，`bin/` 稳定 18 枚文件），字节数 **−1,193**（56,437,336→56,436,143），随 exe 未压缩量 35,855,872→35,853,312（−2,560）而来。**版本串按形态取证并用偏移判重（沿用 s18.2发布 那轮定下的口径）**：UTF-16LE `s18.2` 命中 **1**（偏移 3,724,584）、`s18.1`/`s18.3`/`s18.4` 均 **0**、UTF-8 侧 `s18.2` **0**（`QStringLiteral` 只存 UTF-16）；UTF-16BE 那 1 处偏移 3,724,583 与 LE 差 **−1 字节**，即同一段 LE 被前移读出的假第二处、非两份拷贝；`LE[s18]` 分类 `total=1 bare(00,00)=0 dotted(s18.N)=1` → 无旧版独立 `s18` 残留。出包前置门禁同轮实测：全量 Release 构建 `BUILD_EXIT=0`、`error C`/`LNK`/`MSB`/`fatal` 全 **0**、7 条 `warning C` 全在 3rdparty（src/tests 各 0）；`ctest` `100% tests passed, 0 tests failed out of 1`；直跑测试 exe 带夹具 `pass=2695 fail=0 skip=1`、无夹具 `pass=1684 fail=0 skip=35`。冒烟按 §四「模型清单运行期热刷新」条目跑**带对照组**的版本（改配置→不点→名字不变；再点正中→变 `zz-alpha`），本批修复的直接验收。**打包名仍是 `lite-harness-s18.2-win64.zip`**（`project VERSION` 未随 s18.3/s18.4 批次 bump，见「发布」节「提交信息里的批次标签不等于已发布的版本号」），本轮**整包覆盖写入了磁盘上 s18.2 发布批那份同名产物**（旧值 56,437,336 字节 / sha256 `FE41ADDF3B44D2104271852933CB35626BE08EEAF0C42A9ADC2E03F8376E6833`）——**覆盖前已复制到会话 `.temp/BACKUP-lite-harness-s18.2-win64.zip.bak` 并实测备份 sha256 与原件逐字相同**，即 s18.2 发布批的本地字节证据未失；这是 s18.3 那轮登记过的同一覆盖隐患第二次发生，**若要把 s18.3+s18.4 的改动作为发布物，仍须先走「发布」节 bump 版本 + `git grep` 同步文档示例版本号，否则 Release 资产名与内容版本不符**。**自包含性实测（本轮新增做法，建议后续沿用）:** 把包解到隔离目录、**从 PATH 剥掉 Qt bin**（本轮实跑 `PATH` 只留 `C:\Windows\System32;C:\Windows`）后起 `bin/lite-harness.exe`——若打包链漏带运行时/插件，这一步必起不来，而按常规用 `build/bin` + Qt PATH 的冒烟永远测不出。实测：解包出的 exe sha256 与 `build/bin` 逐字相同（`B5615A44…`）、`ALIVE_AFTER_12S=True`、`TITLE=[lite-harness]`、`RESPONDING=True`、UIA `TreeScope::Children` 顶层 **3 个 Group**（与开发态同形）、`CloseMainWindow()`（WM_CLOSE 走 closeEvent 守卫、**非 `-Force`**）后 `EXITED_WITHIN_20S=True / waited=1s / EXITCODE=0`；`bin/qt.conf` 与根级 `plugins/platforms`、`translations/` 均在位，证明 `Prefix=..` 那套部署布局成立。**首启自建存储根：先欠证、后补证（两轮结果都留着，按登记纪律不覆盖欠证那一轮）:** 复用旧树那一轮，包内 `config/config.json`（140 字节）在启动**之前就已存在**（是撞顶的第一轮建出来的），故**那一轮没有独立证明「首启自建存储根」**，只证明写入落在包内树、dev 的 `build/config` 逐值未动（`models=23 / tokenKept=True / sessions=5`）。随后改用**全新解包树**补证，实测链：`extract_s=1` → `configDir BEFORE launch=False / config.json BEFORE=False`、顶层仅 `bin,plugins,translations` → 起进程 `ALIVE=True / TITLE=[lite-harness] / RESPONDING=True` → **`configDir AFTER launch=True`，存储根确由首启自建** → `CloseMainWindow()` 后 `EXITED=True / waited=1s / code=0` → 删树 `tree removed=True`。**落盘时点（已补测到退出之后，三点取样，非推断）:** `T0-after-extract : config dir ABSENT` → 起进程 `ALIVE=True` → `T1-at-12s-before-close : config dir PRESENT, files=0` → `CloseMainWindow()` 后 `EXITED=True / waited=1s / code=0` → `T2-after-exit : config dir PRESENT, files=1 [config.json:140]`。故两条都是实测：**存储根目录由首启自建**（T0 无 → T1 有），且 **`config.json` 不在启动时写出、而在退出阶段才落盘**（T1 零文件 → T2 一枚 140 字节）——这条对「打包后首次运行能否自愈建目录」是肯定答案，对「首启即有配置文件」则是否定答案，两者别混。另：安装版宿主全程未动。**登记过的脚本坑（本轮实测）:** 把「解包 + 起实例 + UIA + 截屏 + 清理」写进**同一个前台脚本**撞了 120s 硬顶；那轮留下一个 pkgcheck 孤儿实例（按可执行路径 `-like '*pkgcheck*'` 过滤收掉，**未把 `lite-harness` 放进 `-Name`，安装版宿主未受影响**）与一棵 99.7MB 解包树。**先前把原因归给「光解包就吃掉大半预算」已被后续实测证伪**——全新解包 56MB→~100MB 实测只花 `extract_s=1` 秒；真因**未定位**（嫌疑在同脚本串接的 UIA 遍历 / 截屏 / 删树，但没有逐项计时，故不下结论）。可复用的正解仍是**拆步 + 阶段日志落盘**：拆开后「解包 + 起实例 + 首启断言 + 优雅关 + 删树」整条实测约 20s 内跑完；那棵 99.7MB 解包树与 `inpack.exe`（34.19MB）已在实测后删除，删后实测 `.temp` 总占用 **54.03MB**、其中 **53.82MB 就是那份 zip 备份**（余为本轮脚本与日志，非二进制临时物）。另：`ProcessStartInfo` 里改 `EnvironmentVariables['PATH']` 须配 `UseShellExecute=$false`（既避开「安全警告」阻塞，也是本仓既有口径）。**本轮又踩中的脚本坑（登记以免重犯）:** 校验/冒烟脚本里写**中文字面量**——PS 5.1 按系统码页（GBK）解码无 BOM UTF-8 脚本，某个 UTF-8 尾字节会把紧随的 `"` 或换行一起吞成双字节字符，报「字符串缺少终止符」/「缺少右 `}`」这类**解析期**错误（本批连踩三次、且第三次已改对仍复发，说明靠记忆规避不可靠）；正解是**脚本连同注释一律 ASCII-only**，中文只出现在数据文件里并显式按 UTF-8 读。另：对 `s18` 这类短模式在 35MB 二进制里逐命中打印会刷屏（成百上千处偶然命中），取证须**只报分类计数**（bare/dotted/other）。**s18.4 之后重编+打包轮本地复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 / s18.1 / s18.3 / s18.2发布 / s18.4 七组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + **19 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,069,910 字节**，sha256 `9AC559AEC76D5F39B5780E7832491C22A73C265CFA143FD36A287E5D5E11E2A9`，`loose-elsewhere=0`。包内 `bin/lite-harness.exe` 未压缩 35,853,312 / 压缩后 31,185,192、条目 mtime 09:25:18，与 `build/bin` 产物 sha256 逐字相同（`92C290D4D94653DB2B5F1980B3B7241A2817DE3221BDE87A2737C0469109A1CB`，MATCH=True；与 s18.2发布 的 `A40CF7FA…`、s18.4 的 `B5615A44…` 均不同 → 确为本轮重编后的新二进制）。**本轮是新建、无覆盖**：打包前磁盘上只有 s17.9/s17.10/s17.13/s17.13.1/s18/s18.1 六份，**没有** `lite-harness-s18.2-win64.zip`，故本条登记过两次的同名包覆盖隐患这轮不成立、无需备份——这是该隐患首次未发生，**不是它被消除**，下轮仍须先盘点磁盘再打包。**条目数 74→75 的 1 枚差值定位在 `bin/dxil.dll`（未压缩 1,421,856 / 压缩后 636,392）**，与 s18.3/s18.2发布/s18.4 三轮登记的「本机 dxil 已缺、`bin/` 稳定 18 枚」相矛盾：本轮实测 `C:\Qt\6.9.0\msvc2022_64\bin` 里 `dxil.dll` **仍不存在**（`d*.dll` 只剩 `d3dcompiler_47.dll` 4,173,928 字节），它却随包进来了。**这对事实未定位**——只测到「包里有、Qt 目录里没有」，没查 windeployqt 的搜索路径（可能来自 SDK/VC 侧），故不下结论。**字节数 +633,767（56,436,143→57,069,910）归因近似闭合但不完全**：dxil 压缩后 636,392 与涨幅差 **−2,625**，残差未定位；先前把涨幅归给 `opengl32sw.dll` 的猜测被本轮实测否证（该文件两侧都在、mtime 2022-11-28，非本轮新增）。**版本串按形态取证并用偏移判重**：UTF-16LE `s18.2` 命中 **1**（偏移 1,862,388）、`s18.1`/`s18.3`/`s18.4` 在 LE/BE/UTF-8 三形态**全 0**、UTF-8 侧 `s18.2` **0**；**本轮 UTF-16BE 命中 0**——前两轮那个「与 LE 只差 1 字节的假第二处」这轮没出现，故无偏移判重问题；`LE[s18]` 分类 `total=1 bare=0 dotted=1` → 无旧版独立 `s18` 残留。出包前置门禁同轮实测：全量 Release 构建 `BUILD_EXIT=0`（三轮续跑，见「构建」节新登记）、`error C`/`LNK`/`MSB`/`fatal` 全 **0**、告警 51+53+0 条**逐条按归属分类 own-code=0**（全在 3rdparty FluentUI 头）；`ctest` `100% tests passed, 0 tests failed out of 1`（5.44 sec）、直跑测试 exe 带夹具 `pass=2695 fail=0 skip=1`、无夹具 `pass=1684 fail=0 skip=35`，两形态均 **39 套件**且逐套件求和与汇总行逐字自洽。**诚实边界：自包含性冒烟本轮未跑**（解包到隔离目录、从 PATH 剥 Qt bin 再起）——上一轮定下的做法这轮没执行，故「打包链漏带运行时/插件」这一面本轮无证据。**未 bump、未打 tag**（授权门禁生效，见「发布」节首条），包名沿用 `s18.2`，本批在台账上记为**未发布**。**本轮新踩脚本坑（登记）:** 双引号串里写 `"$(Find-All $le 's18').Count"`——子表达式返回**数组**、`.Count` 落在子表达式**外**成了字面文本，输出是数组空格连接后跟字面 `Count`；正解是 `$( (Find-All $le 's18').Count )`，把 `.Count` 收进子表达式内。**s18.5 模型管理弹窗批本地打包复测（本机现值，当轮实测；上面各组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + **19 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,095,417 字节**；`bin/` 19 文件含 `dxil.dll`（与「s18.4 之后重编+打包轮」那组同形，本机 Qt 环境漂移、与代码无关）。**真 Debug 零残留**，口径=完整模块名/插件名+`d.dll` 后缀；**坑（本轮实测）**：`qschannelbackend.dll`/`qcertonlybackend.dll` 是 **Release** 插件、名字天然以 `d.dll` 结尾，宽松正则 `q[a-z]+d\.dll` 会把它们假报成 Debug（本轮第一遍即假报 2）。包内 `bin/lite-harness.exe` 与 `build/bin` 产物 sha256 逐字相同（`F1EF5F236A5738B04BF97A95AD8491FD48C904AE6660287CFA2CB3F98F73F74D`，MATCH=True）→ 包确含本批模型管理弹窗二进制。包名 `lite-harness-s18.2-win64.zip`（`project VERSION` 未随批 bump，授权门禁生效，**本批未发布**）。出包前置门禁同轮实测：全量 Release 构建 `EXIT=0`、own-code 告警 0；`ctest` 1/1 Passed；直跑测试 exe 带夹具 `pass=2796 fail=0 skip=1`、无夹具 `pass=1785 fail=0 skip=35`（41 套件三口径 41/41/41、求和 1785 自洽）。**冒烟（dark 主题，UIA 驱动）**：设置→「管理」开弹窗、保存写 `modelPrefs` 两模型、`qwen3.8-max` 思考开关坐标点击→保存→盘上 `thinking=False`→重开恢复→`True`、Esc 关弹窗、`WM_CLOSE` 退出 `code=0`。**诚实边界**：light/atomOneDark 两主题本轮未视觉复测；解包剥 Qt PATH 的自包含冒烟本轮未跑。**s18.3 发布批打包复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 / s18.1 / s18.3 / s18.2发布 / s18.4 / s18.4之后重编 / s18.5 / s18.5仅自定义模型窗口 各组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + **19 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,139,134 字节**，sha256 `E14861062C2E086C8FBA673A8C0C892D73FAC8C0D485A573E7B6FAC60F70DD0F`，`loose-elsewhere=0`，真 Debug DLL **0**（严格口径=完整模块名/插件名+`d.dll`；宽松正则仍命中 `qschannelbackend.dll`/`qcertonlybackend.dll` 两枚 Release 插件，沿用 s18.5 那轮登记的同一坑，勿据此判残留）。产物名随版本单源自动变 `build/lite-harness-s18.3-win64.zip`；**打包前实测磁盘无同名包**（`Test-Path` False，只有 s17.9/s17.10/s17.13/s17.13.1/s18/s18.1/s18.2 七份 + 三份 s18.2 备份），故本条登记过两次的同名包覆盖隐患本轮不成立、无需备份，**下轮仍须先盘点磁盘再打包**。包内 `bin/lite-harness.exe` 未压缩 35,934,208 / 压缩后 31,254,416、条目 mtime 15:26:50，与 `build/bin` 产物 sha256 逐字相同（`6D7129B51D279425C8FDA5E3C2F2D9B172D0A247A129B90947248DEF4AD0D853`，MATCH=True）。**版本串按形态取证并用偏移判重**：UTF-16LE `s18.3` 命中 **1**（偏移 3,756,152）、`s18.2`/`s18.1` 均 **0**、UTF-8 侧 `s18.3` 与 `s18.2` 均 **0**（`QStringLiteral` 只存 UTF-16）；UTF-16BE 那 1 处偏移 3,756,151 与 LE 差 **−1 字节**，即同一段 LE 被前移读出的假第二处、非两份拷贝；`LE[s18]` 分类 `total=1 bare=0 dotted(s18.N)=1` → 无旧版独立 `s18` 残留；包内与 `build/bin` 两侧逐项同值。出包前置门禁同轮实测：全量 Release 构建（未加 `--target`）首轮 `BUILD_EXIT=0`、`error C`/`LNK`/`MSB`/`fatal` 全 **0**、122 条 `warning C` **逐条按归属分类 own-code=0**（全在 3rdparty FluentUI 头），续跑第二轮 EXIT=0 且告警 0（无重编）；`ctest` 在 build 目录跑 `100% tests passed, 0 tests failed out of 1`（0.05 sec）、直跑测试 exe 带夹具 `pass=2805 fail=0 skip=1`、无夹具 `pass=1789 fail=0 skip=35`，41 套件三口径 41/41/41、`kSuiteFloors` 求和 1789 与无夹具实跑逐条自洽（本批零新增断言，值随 s18.5 批）。**冒烟（开发态，P0 启动与构建组）**：`Process::Start` + `UseShellExecute=$false` 起 `build/bin` exe，`ALIVE_AFTER_8S=True`、`TITLE=[lite-harness]`、`RESPONDING=True`、UIA `ControlViewWalker` 顶层 **3 个 Group**、`CopyFromScreen` 截屏 168,583 字节、`CloseMainWindow()` 后 `waited=1s / EXITCODE=0`。**自包含冒烟本轮已跑**（补上 s18.5 那轮未跑的缺口）：全新解包树、`PATH` 只留 `C:\Windows\System32;C:\Windows`，实测 `extract_s=1`、顶层仅 `lite-harness-s18.3-win64`、解包 exe sha256 与 `build/bin` 逐字相同、`bin/qt.conf` + 根级 `plugins/platforms` + `translations/` 均在位、`ALIVE_AFTER_12S=True / TITLE=[lite-harness] / RESPONDING=True`、UIA 顶层 3 Group、`configDir BEFORE launch=False → AFTER launch=True`（存储根确由首启自建）、`T1_files=0 → 退出后 T2_files=1 [config.json:140]`（`config.json` 在退出阶段落盘、非启动即有）、`CloseMainWindow()` 后 `waited=1s / EXITCODE=0`、临时树已删；安装版宿主全程未动。**诚实边界**：设置页「关于」与侧栏页脚的版本 QLabel 不经 UIA Name 暴露，视觉终态须人眼核对截图 `smoke_s183_main.png`（沿用 s18.1 起同一边界）；版本值本身由单源编译期等价 + 二进制取证钉住。P0 会话生命周期与 P0 Agent 主循环两组需真实 API 凭据与人工交互，本轮未跑——本轮相对 HEAD 的改动面只有版本号与文档/注释/测试夹具示例串，零行为改动。CI 那份本轮未复测，tag 推送后由 CI 构建上传，digest 以 Release 页面资产为准。**s18.5 发布批打包复测（本机现值，当轮实测；上面 s17.12 / s18 / s18.2 / s18.1 / s18.3 / s18.2发布 / s18.4 / s18.4之后重编 / s18.5 / s18.5仅自定义模型窗口 / s18.3发布 各组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + **19 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,185,240 字节**，sha256 `D8DFBAFAB13B9D3AC7C1A1BE8C8BE5C8E9A327DCD35DEFB4B8AF19365FDF991D`，`loose-elsewhere=0`，真 Debug DLL **0**（严格口径=完整模块名/插件名+`d.dll`；宽松正则仍命中 `qschannelbackend.dll`/`qcertonlybackend.dll` 两枚 Release 插件，沿用 s18.5 那轮登记的同一坑，勿据此判残留）。产物名随版本单源自动变 `build/lite-harness-s18.5-win64.zip`；**打包前实测磁盘无同名包**（`Test-Path` False，只有 s17.9/s17.10/s17.13/s17.13.1/s18/s18.1/s18.2/s18.3 八份 + 三份 s18.2 备份），故本条登记过两次的同名包覆盖隐患本轮不成立、无需备份，**下轮仍须先盘点磁盘再打包**。`bin/` 19 枚文件实测清单：exe + `qt.conf` + 6 枚 Qt6 （Core/Core5Compat/Gui/Network/Svg/Widgets）+ 8 枚 VC 运行库 + 3 枚图形运行时（`D3Dcompiler_47`/`dxil`/`opengl32sw`）——**本轮 `dxil.dll` 又在包里**（`dxil_present=True`），与 s18.3发布 那组同形，而本机 `C:\Qt\6.9.0\msvc2022_64\bin` 早先被登记为「dxil 已缺」：这条「包里有、Qt 目录里没有」的矛盾本轮**仍未定位**（没查 windeployqt 的搜索路径），沿用 s18.4之后重编 那轮的如实陈述、不下结论。`plugins/imageformats/` 实测 **9 枚**（qgif/qicns/qico/qjpeg/qsvg/qtga/qtiff/qwbmp/**qwebp**）——即本机包内 **有** qwebp，故 s18.6 图片批登记的「发布包缺 qwebp 时走 `[图片未能显示]` 支路」在本机形态下不触发，该支路的真机证据仍只在开发态侧，勿据此判 CI 产物同形（CI 那份不含这 5 枚可选 imageformats）。包内 `bin/lite-harness.exe` 未压缩 36,012,544 / 压缩后 31,300,522、条目 mtime 14:33:04，与 `build/bin` 产物 sha256 逐字相同（`95D42EBEC7C76549DF12DF5FC4AF9E6AF9A8F5E4B21D024811C54E2C1B43C168`，MATCH=True；与 s18.3发布 的 `6D7129B5…` 不同 → 确为新二进制）。条目数与 s18.3发布 那组逐项相同，字节数 **+46,106**（57,139,134→57,185,240），随 exe 未压缩量 35,934,208→36,012,544（+78,336）而来——增量来自 s18.4~s18.6 各批代码，非本轮 bump（本轮 src 净 0，见下）。**版本串按形态取证并用偏移判重**：UTF-16LE `s18.5` 命中 **1**（偏移 3,801,752）、`s18.3`/`s18.2`/`s18.1` 均 **0**、UTF-8 侧 `s18.5` 与 `s18.3` 均 **0**（`QStringLiteral` 只存 UTF-16）；UTF-16BE 那 1 处偏移 3,801,751 与 LE 差 **−1 字节**，即同一段 LE 被前移读出的假第二处、非两份拷贝；`LE[s18]` 分类 `total=1 bare=0 dotted(s18.N)=1` → 无旧版独立 `s18` 残留；包内与 `build/bin` 两侧逐项同值。出包前置门禁同轮实测：全量 Release 构建（未加 `--target`）首轮以后台 `Start-Process` 起、**退出码未捕获**（正是「后台构建的终局结果可能不投递」那条既有登记的情形），故终局证据改用**同命令第二轮 `BUILD_EXIT=0` + 两个 exe 时间戳推进到 14:33:05/14:33:12 + 首轮日志 `error C`/`LNK`/`error MSB`/`fatal` 全 0**；首轮 122 条 `warning C` **逐条按归属分类 own-code=0**（全在 3rdparty：`FluPPUtils.h` 75、`FluStyleSheetUtils.h` 44、`FluVNavigationIconTextItem.h` 2、`FluThemeButton.h` 1；码别 C4505=75 / C4100=46 / C4456=1），第二轮告警 0（无重编）。`ctest` 在 build 目录跑 `100% tests passed, 0 tests failed out of 1`（0.10 sec）、直跑测试 exe 带夹具 `pass=3063 fail=0 skip=1`、无夹具 `pass=2047 fail=0 skip=35`，45 套件三口径 45/45/45、`kSuiteFloors` 求和 2047 与无夹具实跑逐条自洽（本轮零新增断言，值随 s18.6 服务商串家修复批）。**冒烟（开发态，P0 启动与构建组）**：`Process::Start` + `UseShellExecute=$false` 起 `build/bin` exe，`ALIVE_AFTER_8S=True`、`TITLE=[lite-harness]`、`RESPONDING=True`、UIA `ControlViewWalker` 顶层 **3 个 Group**、`CopyFromScreen` 截屏 129,008 字节、`CloseMainWindow()` 后 `EXITED_WITHIN_20S=True / EXITCODE=0`、`OWN_STILL_RUNNING=0`。**自包含冒烟本轮已跑**：全新解包树、`PATH` 只留 `C:\Windows\System32;C:\Windows`，实测 `extract_s=2`、顶层仅 `bin,plugins,translations`、`T0_config_dir_absent=True`、解包 exe sha256 与 `build/bin` 逐字相同（`95D42EBE…`）、`bin/qt.conf` + 根级 `plugins/platforms` + `translations/` 均在位、`ALIVE_AFTER_12S=True / TITLE=[lite-harness] / RESPONDING=True`、UIA 顶层 3 Group、`T1_config_dir_present=True / T1_files=0` → 退出后 `T2_files=1 [config/config.json:140]`（存储根由首启自建、`config.json` 在退出阶段落盘，与 s18.4 那轮三点取样结论一致）、`CloseMainWindow()` 后 `EXITED_WITHIN_20S=True / EXITCODE=0`、`tree_removed=True`；安装版宿主（PID 16748）全程未动。**本轮修正一条既有 UIA 口径（实测冲突，以实测为准）**：s18.4 那轮登记「取 UIA 证据用 `TreeScope::Children` 有界遍历即可」——本轮 v1 脚本正是这么写的（`FindAll(TreeScope::Children, TrueCondition)`）**仍挂死撞 120s 硬顶**，且因为整条命令尾部接了 `| Out-String`，撞顶后**一行输出都没有**、连累取证全丢，只留下一个 `build/bin` 孤儿实例（按可执行路径 `CloseMainWindow()` 收掉，**未把 `lite-harness` 放进 `-Name`**，安装版宿主未受影响）。正解两条：① 遍历改用 `TreeWalker::ControlViewWalker` 手工 `GetFirstChild`/`GetNextSibling`（本轮 v2 即此法，整条链 <30s 跑完）；② **阶段日志即时 `Add-Content` 落盘 + 后台起脚本 + 事后读日志**，别把证据押在管道返回值上。**诚实边界**：设置页「关于」与侧栏页脚的版本 QLabel 不经 UIA Name 暴露，视觉终态须人眼核对截图 `smoke_s185_main.png`（沿用 s18.1 起同一边界）；版本值本身由单源编译期等价 + 二进制取证钉住。P0 会话生命周期与 P0 Agent 主循环两组需真实 API 凭据与人工交互，本轮未跑——本轮相对 HEAD 的改动面只有版本号与文档/注释/测试夹具示例串，零行为改动。CI 那份本轮未复测，tag 推送后由 CI 构建上传，digest 以 Release 页面资产为准。**s18.5 发布批 CI 资产复测（API + 尾部 Range 中央目录实测，当轮；上面 s17.12 / s18 / s18.2 / s18.1 / s18.3 / s18.2发布 / s18.4 / s18.4之后重编 / s18.5 / s18.5仅自定义模型窗口 / s18.3发布 / s18.5发布 各组登记原样保留、本块不复用其数字）:** tag 流 run `45771490659`（branch=s18.5、sha=f7fb541）`completed/success`、用时 26m35s；main 流 `45771469588` `completed/success`、19m55s。Release `lite-harness s18.5`：`publishedAt=2026-11-26T07:21:11Z`、`isDraft=False`、`isPrerelease=False`、简介 **1878 字符**（与本地 tag 读回逐字相等）且 `### 相对 s18.3 的变更` 与 `### 产物` 两节均在、无 H1 → `--cleanup=verbatim` 端到端再次生效。**CI 资产 `lite-harness-s18.5-win64.zip` = 69 条目（10 目录 + 59 文件）**，`bin/` 19（1 目录 + **18 文件**）+ `plugins/` 19（8 目录 + **11 文件**）+ `translations/` 31（1 目录 + **30 文件**）、`loose-elsewhere=0`，**56,050,226 字节**，API `digest=sha256:57c8d9d3b70b7a0e6dc913fd5af4659460fa072dc9477270d4fc9a4cb4a4928c`、`state=uploaded`。**条目数与 s17.12 / s18.1 两轮 CI 登记（69）逐项相同**（`bin/` 18 + `plugins/` 11 + `translations/` 30 三档文件数也逐项相同）→ CI 侧条目数稳定（install-qt-action 钉住 Qt 内容），只字节数 **+149,470**（55,900,756→56,050,226）。包内 `bin/lite-harness.exe` 未压缩 **36,012,544** / 压缩后 **31,300,895**——未压缩量与本地那份**逐字相同**（36,012,544）而压缩后差 **+373**（本地 31,300,522），第三次印证「未压缩字节数相同不代表同一产物」。**本地 vs CI 集合差本轮复测**：本地 75 − CI 69 = **6 枚、CI-only=0**（CI 仍是本地的严格子集），且**这 6 枚与 s18.1 那轮定位的完全同一组**——`bin/dxil.dll`（本地压缩后 636,392）+ `plugins/imageformats/` 的 `qicns` 28,640 / `qtga` 19,949 / `qtiff` 161,787 / `qwbmp` 19,160 / `qwebp` 267,949，六枚合计 1,133,877；整包字节差本地−CI = **1,135,014**，与该合计的残差 **+1,137 未定位**（中央目录与本地文件头本身也随条目数变化，本轮没逐项拆开算，故不下结论）。**取证方法沿用**：显式 from-to Range `bytes=55788082-56050225` → **206**、`accept-ranges=bytes`、`content-range` 回显总长 **56,050,226 与 API `size` 逐字吻合**；只取尾部 256KB 解析 EOCD（`cd_size=8054`、`cd_offset=56042150`、`total=69`）+ 中央目录即得全部条目名与两路大小。**本轮新踩字段序坑（登记）**：ZIP 中央目录文件头里 **offset 20 是压缩后、offset 24 才是未压缩**（APPNOTE 4.3.12），第一遍脚本按「未压缩在前」读，把包内 exe 报成了「未压缩 31,300,895 / 压缩后 36,012,544」的**反向假数**——压缩后大于未压缩这种荒谬值就是该错的自检信号，重读后才得到上面的正确数。**诚实边界**：整包 sha256 全量校验本轮仍未做（本机约 32KB/s 必撞 120s 硬顶），故 digest 取 API 权威值——自更新校验本就取 API digest、不依赖本地实算；本轮另实测到「API `size` 与 Range 回显总长逐字相同」，即自更新侧 `size` 校验依据本轮再次成立。

  **s18.5 仅自定义模型窗口 + modelPrefs 原子列表持久化批本地打包复测（本机现值，当轮实测；上面各组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 20（1 目录 + **19 文件**）+ `plugins/` 24（8 目录 + 16 文件）+ `translations/` 31（1 目录 + 30 文件），**57,096,061 字节**，sha256 `8A9B85A36A8C31667709BF0C98D177CCD59086BCF65B2FDF703AAC7F9CC95730`，`loose-elsewhere=0`、真 Debug DLL **0**。包内 `bin/lite-harness.exe` 未压缩 35,902,976 / SHA256 `BDE4CF05C36964A6A55DF9BF3AE97A858A477349D908699E71B8AE4B17F8702D`，与 `build/bin` 产物逐字相同（MATCH=True）。出包前置门禁：全量 Release 构建 `EXIT=0`；`ctest` 1/1 Passed（4.13 sec）；直跑测试 exe 带夹具 `pass=2805 fail=0 skip=1`、无夹具 `pass=1789 fail=0 skip=35`（41 套件三口径 41/41/41，`kSuiteFloors` 求和 1789；`tst_modelprefs` 73、`tst_settingscache` 94=35+59）。**完整 UIA 冒烟**：空自定义列表→添加 `zz-smoke-custom`→思考/显示坐标点击→思考开→effort 下拉 `SetFocus` 后两次 `{UP}` 选 `medium`→窗口滑条 `RangeValuePattern.SetValue(2)`→思考关→保存盘上 `thinking=false`/`visible=false`/`effort=medium`/`window=1000000`→默认模型偏好不变→重开恢复→移除后 `customModelNames`/provider `models`/`modelPrefs` 三处同步剪除→WM_CLOSE 退出 `code=0`→恢复开发配置，`SMOKE OK`。**UIA 控件坑（本轮实测）**：`FluToggleSwitch` 不提供 TogglePattern、`FluComboBox` 不提供 ExpandCollapsePattern；前者用实际元素坐标点击，后者用 `SetFocus` + 键盘改值，`FluSlider` 则提供 RangeValuePattern。**隔离包自包含冒烟**：全新解包树、PATH 仅留 `C:\Windows\System32;C:\Windows`，起包内 exe `alive_after_10s=True`、存储根由首启自建，按**该实例 PID** 枚举可见顶层窗口发 WM_CLOSE 后 `exit_code=0`、退出时 `config/config.json` 已落盘，临时树已删；安装版宿主未动。**脚本坑（本轮实测）**：Python `subprocess.Popen` 没有 `.close_main_window()`，调用会抛 `AttributeError`；正解是 `EnumWindows` + `GetWindowThreadProcessId` 只给本次启动 PID 的可见窗口 `PostMessageW(WM_CLOSE)`，勿按进程名广播。**旧同名包覆盖前已备份**为 `build/BACKUP-lite-harness-s18.2-win64-20261124-0923.zip`，备份与原包 SHA256 均为 `F50370B537670F89D0DBAFEA7A1D8039BA83C557CD54DD44B025D8D8F01DBFFA`。**包名仍为 `lite-harness-s18.2-win64.zip`**（`project VERSION` 未 bump，授权门禁生效，**本批未发布、未提交**）。

**s18.5 cron 7 段式批本地打包复测（本机现值，当轮实测；上面各组登记原样保留、本块不复用其数字）:** 本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 19 文件 + `plugins/` 16 文件 + `translations/` 30 文件，**57,185,543 字节**，sha256 `76637EA921FB6B56651B2A05E5108030BFE3F5A4DAB5B28EE319F7AB6B4B1C40`，`loose-elsewhere=0`。包内 `bin/lite-harness.exe` 未压缩 36,014,080 / 压缩后 31,300,825、条目 mtime 15:51:56，与 `build/bin` 产物 sha256 逐字相同（`A762EFB7BB74C92EEC88B73AB6B81ABB7C44C2C91B588DE9B61F06ED7752D7C0`，MATCH=True）。**版本串按形态取证并用偏移判重**：UTF-16LE `s18.5` 命中 **1**（偏移 3,803,000）、`s18.1`/`s18.2`/`s18.3`/`s18.4` 均 **0**、UTF-8 侧 **0**；UTF-16BE 那 1 处偏移 3,802,999 与 LE 差 **−1 字节**，即同一段 LE 被前移读出的假第二处；`LE[s18]` 分类 `total=1 bare=0 dotted=1` → 无旧版独立 `s18` 残留。出包前置门禁同轮实测：全量 Release 构建 `EXIT=0`、`error C`/`LNK`/`MSB`/`fatal` 全 **0**；`ctest` `100% tests passed, 0 tests failed out of 1`；直跑测试 exe 无夹具 `pass=2058 fail=0 skip=35`、带夹具 `pass=3074 fail=0 skip=1`（45 套件三口径 45/45/45，`kSuiteFloors` 求和 2058 自洽）。**自包含冒烟本轮已跑**：全新解包树、`PATH` 只留 `C:\Windows\System32;C:\Windows`，`extract_s=0.93`、顶层仅 `bin,plugins,translations`、解包 exe sha256 与 `build/bin` 逐字相同、`T0_config_dir_absent=True`、`ALIVE_AFTER_12S=True / TITLE=[lite-harness] / RESPONDING=True`、UIA `TreeScope::Children` 顶层 **3 个 Group**、`T1_config_dir_present=True / T1_files=0`、`CloseMainWindow()` 后 `EXITED_WITHIN_20S=True / EXITCODE=0`、`T2_files=1 [config/config.json:140]`、`tree_removed=True`。**诚实边界**：冒烟退出阶段 stderr 出现一条 `can't open file for write !`（来源未定位，未影响 `EXITCODE=0` 与 `config.json` 落盘）；设置页/侧栏版本 QLabel 仍不经 UIA Name 暴露，视觉终态未人眼核对。打包名随版本单源为 `lite-harness-s18.5-win64.zip`；**本轮打包前未盘点磁盘同名包**（违反本节「下轮仍须先盘点磁盘再打包」的纪律）——事后据本节上一条登记推断：磁盘上原有 s18.5 发布批那份（**57,185,240 字节 / sha256 `D8DFBAFAB13B9D3AC7C1A1BE8C8BE5C8E9A327DCD35DEFB4B8AF19365FDF991D`**、包内 exe `95D42EBE…`）已被本轮整包覆盖、**且未备份**（那轮登记为「无需备份」，本轮也未补），旧包的本地字节证据只剩本节文字登记；若要复现旧二进制须按 `95D42EBE…` 那版源码重构建。**这是同名包覆盖隐患的第三次发生，下轮务必先 `Test-Path` 盘点再打包。**

**cron 修复批本地打包复测（本机现值，当轮实测；上面各组登记原样保留、本块不复用其数字）:** 打包前按纪律先盘点：`build/` 与桌面两份 `lite-harness-s18.5-win64.zip` 实测同为 57,185,543 字节 / sha256 `76637EA9…4B1C40`，**两份均先复制到会话 `.temp/BACKUP-build-*.bak`、`BACKUP-desktop-*.bak` 并实测四行 sha256 逐字相同**才动手（同名覆盖隐患第四次，本轮已防住，旧包字节证据未失）。本地 `cpack` 出包 = **75 条目（10 目录条目 + 65 文件）**，`bin/` 19 文件 + `plugins/` 16 文件 + `translations/` 30 文件，**57,185,789 字节**，sha256 `B8FFC2D93E0B678300CBD3314EE0825836F57D0A1C2803A1F11F96D028F6DE9F`，`loose-elsewhere=0`。包内 `bin/lite-harness.exe` 未压缩 36,016,128 / 压缩后 31,301,071、条目 mtime 18:33:52，与 `build/bin` 产物 sha256 逐字相同（`40B2541D49EEB10991B0493E06DBC466025CF1852CDB6DE0B52C5D2D66F231D1`，MATCH=True）。版本串按形态取证并用偏移判重：UTF-16LE `s18.5` 命中 **1**（偏移 3,803,992）、`s18.1`/`s18.2`/`s18.3`/`s18.4` 均 **0**、UTF-8 侧 **0**（`QStringLiteral` 只存 UTF-16）、UTF-16BE 本轮 **0 处**（与 s18.2发布/s18.4 两轮出现的「BE 前移 1 字节假第二处」不同，本轮无假第二处——仍按偏移判重口径报数，勿据此改判据）。出包前置门禁同轮实测：全量 Release 构建 `EXIT=0`、`error C`/`LNK`/`MSB`/`fatal` 全 **0**、14 条 `warning C` 全在 `3rdparty`（`src`/`tests` 各 0）；`ctest -C Release` `100% tests passed, 0 tests failed out of 1`；直跑测试 exe 无夹具 `pass=2077 fail=0 skip=35`、带夹具 `pass=3093 fail=0 skip=1`。

**本轮新发现的打包链缺陷（已实证、未修，待裁决）——`gallery.exe` 停在 Debug 形态会污染整包**：首次 cpack 出包实测 **97 条目 / 77,765,028 字节**，比基线多 **+22 条目 / +20.6MB**，多出的正是 `bin/` 6 枚（`Qt6Cored/Guid/Widgetsd/Networkd/Svgd/Core5Compatd`，未压缩合计约 74MB）+ `plugins/` 16 枚 Debug 插件（staging 内 `qsvgicon.dll` 与 `qsvgicond.dll` 成对并存）。cpack 日志给出根因：windeployqt 被跑**两次**、写同一棵 staging 树，第一次对象是 `build/3rdparty/FluentUI/bin/gallery.exe` 且自报 `64 bit, debug executable`。链条：`3rdparty/FluentUI/CMakeLists.txt:17-19` 把 `CMAKE_RUNTIME_OUTPUT_DIRECTORY` 连同 `_DEBUG`/`_RELEASE` 三个变量**全指向同一个 `${PROJECT_BINARY_DIR}/bin`**，两配置共用一个 `gallery.exe`；我在 Release 构建前跑了多轮 `--config Debug` 全量构建，把该文件留在 Debug 形态（60,399,104 字节、导入表 `Qt6Cored.dll`=True/`Qt6Core.dll`=False），后续 Release 构建判定 up-to-date **只打印 `->` 行不重链**（mtime 未变），于是 cpack 对 Debug 版 gallery 部署整套 Debug 运行时。而 `CMakeLists.txt:220` 根级清理只删 8 个垃圾目录 + glob `bin/*.exe` 里非 `lite-harness.exe` 的**可执行文件**——gallery.exe 本身被删了，它拖进来的 `.dll` glob 够不着。**上方坑②那句「及重复 Qt 运行时」隐含假设 gallery 是 Release 版（同名覆盖即隐形），没覆盖 Debug 形态**。判别实验已闭环：删整棵 `_CPack_Packages` 重打仍 77,765,028（排除残留说），删 `gallery.exe` 强制重链成 Release（43,590,656 字节、`Qt6Core.dll`=True/`Qt6Cored.dll`=False）后重打即回到 75 条目 / 57,185,789。宿主 exe 自证无关：其导入表里所有 `*d.dll` 全 False，包里那批 Debug 文件对宿主零用处。**修法待定**：① 根级 `install(CODE)` 追加删 staging `bin/*d.dll` 与 `plugins/**/*d.dll`（根治，但改打包链）；② 打包前固定跑一次全量 Release 构建（本轮即此法，零改动但靠人守）。另记本轮两个取证坑：`/[A-Za-z0-9_]+d\.dll$/` 会把 `qcertonlybackend.dll`、`qschannelbackend.dll` 误报成 Debug 后缀（名字本身以 backen**d** 结尾），基线 plugins 16 枚里本就含这两个 backend，判污染要看是否**成对**出现而非尾字母；纯 PowerShell 逐字节循环搜 36MB exe 必撞 120s 硬顶，改 `[Text.Encoding]::GetEncoding(1200/1201).GetString` + `IndexOf` 一次成型。

## 二、测试断言数与实跑登记逐批复测

    全量实跑 2558 条断言（s18 子代理上下文压缩批 HEAD 复跑，fail=0 skip=1，本批新增整套 `tst_contexttrim` 48 条、零夹具恒跑，2510+48=2558；上一批 2510，再上一批 2498；历史句保留：全量实跑 2510 条断言（s18 热力图月份标签去重批 HEAD 复跑，fail=0 skip=1，本批给 `tst_heatmapgrid` 补 12 条月份标签去重判据、零夹具恒跑，2498+12=2510；上一批 2498，再上一批 2474；历史句保留：全量实跑 2498 条断言（s18 一段版本判据批 HEAD 复跑，fail=0 skip=1，本批给 `tst_updaterules` 补 24 条一段版本判据、零夹具恒跑，2474+24=2498；上一批 2474，再上一批 2455；历史句保留：全量实跑 2474 条断言（s17.13.1 三段版本判据批 HEAD 复跑，fail=0 skip=1，本批给 `tst_updaterules` 补 19 条三段版本判据、零夹具恒跑，2455+19=2474；上一批 2455，再上一批 2300；历史句保留：全量实跑 2455 条断言（s17.12 自更新判据批 HEAD 复跑，fail=0 skip=1，本批新增整套 `tst_updaterules` 155 条、零夹具恒跑，2300+155=2455——其中进度环分母判据 `progressPercentOrUnknown` 补 18 条；上一批 2300，再上一批 2251；历史句保留：全量实跑 2300 条断言（s17.11 项目指令文件批 HEAD 复跑，fail=0 skip=1，本批新增整套 `tst_projectinstructions` 49 条、零夹具恒跑，2251+49=2300；上一批 2251，再上一批 2206；历史句保留：全量实跑 2251 条断言（s17.9 会话键算术抽头批 HEAD 复跑，fail=0 skip=1，本批新增整套 `tst_sessionkeys` 45 条、零夹具恒跑，2206+45=2251；上一批 2206，再上一批 2151；全量实跑 2206 条断言（s17.9 工具 schema 抽头批 HEAD 复跑，fail=0 skip=1，本批新增整套 `tst_toolschema` 55 条、零夹具恒跑，2151+55=2206；上一批登记 2151，再上一批 2075；历史句保留：全量实跑 2034 条断言（本轮 HEAD 复跑，fail=0 skip=1；上一轮登记的 2001 已过期——本批 `tst_usagetokens` 49→82（新增 `formatCompact` 紧凑读数 33 条，全部挂在恒跑组、不依赖 `LITE_TEST_TMPROOT`），

   **s18.5 发布批（本轮）实跑登记:** 带夹具 `pass=3063 fail=0 skip=1`、无夹具 `pass=2047 fail=0 skip=35`，`kSuiteFloors` 求和 2047 与无夹具实跑逐条自洽；三口径 45/45/45（本轮零新增套件、零新增断言）。上句 2035/3051 是 s18.6 图片输入批的现值、原样保留——**本轮 bump 前该组已过期**：`f32f34b` 给 `tst_providerspec` 加 12 条并把 该套件下界 98→110，`tests/main.cpp` 的表旁注释当时已回写 2047/3063，但本条与「覆盖现状」两处仍留旧值，**本轮一并补齐**（登记纪律：不改历史句、把被取代的值降为「上一登记」保留）。`LITE_TEST_MIN_PASS` 现值 2302 本轮**未上调**（3063>2302，门禁效力不减）。



---

## 本批新增（s18.7 优化批）

**s18.7 优化批本地复测（本机现值，当轮实测；上面各组登记原样保留、本块不复用其数字）:**
本批零打包动作（未 cpack），复测集中在测试目标与门禁：全量 Release 构建
`BUILD_EXIT=0`、`error C`/`LNK`/`error MSB`/`fatal` 全 **0**；直跑测试 exe 无夹具
`pass=2131 fail=0 skip=35`、带夹具 `pass=3147 fail=0 skip=1`，EXIT 均 0。
套件三口径 **47/47/47**（`tests/tst_*.cpp` 文件数 = `failed += runSuite(` 调用行 =
`kSuiteFloors` 表项，逐条实测相同）；`kSuiteFloors` 求和 **2131** 与无夹具实跑逐条自洽
（新增 `bashrunner` 39 + `agentsize` 15 = **+54**，两套件均零夹具恒跑，故带/不带
`LITE_TEST_TMPROOT` 两形态同增 54：2077→2131 / 3093→3147）。`LITE_TEST_MIN_PASS`
2302→**2832**（按 3147×0.9≈2832 上调，余量回到约 10%）。
> **本块首稿的 2116/3132/2818/46 是 `tst_agentsize` 落地之前的中间态**，非当轮终值；按
> 「当轮实测」口径以本稿为准，显式留痕而非静默改写。

**本批同时补回六个批次欠账的门禁余量（不是新功能附带）:** 2302 是 s18 ContextTrim 批按
2558×0.9 算的，其后 providerspec / modelprefs / imageattach / messagecontent / pastetext /
toolcallacc / scrollsettle / cron 各批加断言都没同步上调，实跑已到 3093 而门禁仍 2302——
允许 **791 条断言凭空消失而不报警**，余量从自述的约 10% 涨到 26.5%。AGENTS「断言数口径」节
「台账与 CI 注释后续上调两处同写」的纪律自本批恢复。

**BashRunner 入表的判据（本批兑现 AGENTS 自 s15 起的登记）:** `src/BashRunner.cpp` 此前是
「唯一零改动即可入测试清单却漏着」的引擎 TU——它只 include `QFileInfo`/`QProcess`/
`QStandardPaths`/`QTimer`（+ 同族纯 QtCore 的 `AgentConstants.h`），完全符合 CMakeLists
「仅允许 QtCore-only 引擎进此清单」的硬纪律，却一直没进表，导致 `dangerWarning`（安全关键）
零直测。本批入表 + 新增 `tests/tst_bashrunner.cpp` 39 条。

**仍存的覆盖边界（如实登记，勿据此判已闭合）:** 真黑名单表内容本身
（`AgentLoopDetail::bashDenyList`，14 条目）仍 0 直测——它定义在 `AgentLoopPermission.cpp`，
该 TU include `AgentLoop.h` → `QOpenAi.h`（链 Qt6::Network）且带 `Q_OBJECT` 需 moc，进不了
测试目标。`tst_bashrunner` 测的是**注入 list 后的匹配语义**（`dangerWarning` 的 denyList
形参正是为此存在）；表内容要直测需先仿 `LineEnding.h` 抽纯头，登记为下一批最小切口。
`BashRunner::start()`（起真进程 + 挂 QTimer）属接线层，同样不在直测面内。

**本批未发布（终态登记，s18.7 优化批）:** 本批只提交代码与文档——`project VERSION` 保持 **18.5**
未动、未跑 `cpack`、未打 tag、未 push。批次标签 `s18.7` **不等于**已发布版本号（口径见 AGENTS
「发布」节首条：完成批次、ctest 全绿、标签攒出连号都不构成发布授权；历史上每轮收尾自行 bump
是既定坏习惯，s18.1/s18.2 即如此，本批不沿用）。要作为发布物须用户另行授权后走「bump + `git grep`
同步文档示例版本串 + 全量构建 + ctest + cpack + 清单篇 P0 + 附注 tag（`--cleanup=verbatim`）」整条链。

## 五、发布节勘误取证（s18.7 收尾轮，2026-11-27 实测）

**GitHub 侧真值（API 直查，UA 必带否则 403）:** `releases?per_page=100` 共 **26 条**，最早一条是
`s12.6`；逐 tag 查 `releases/tags/<tag>`：`s12.2`/`s12.3`/`s12.5` 全 **404**，`s12.6` 命中
（id 403656859、正文 916 字、1 资产、draft=False）。全站 **draft 为 0 条**——这一步不可省：
`releases/tags/{tag}` 对草稿同样返回 404，只看它会误判「tag 被删、Release 转草稿」，必须再列
`releases` 全表看 draft 旗标才能排除该解释。按本地 tag 名与 Release 清单求差，**无 Release 的 tag
共 17 个**：`s00`–`s12.3` 加 `s12.5`。

**tag 计数差:** 本地 43 / 远端 42，差的是 `s12.5`——`git ls-remote origin refs/tags/s12.5` 空回，
而 `s12.2`/`s12.3`/`s12.6` 均在。`s12.5` 指向 `5079957`（2026-10-02，
`chore(i18n,docs): refresh translations and regression checklist for token metering`），
`git merge-base --is-ancestor 5079957 origin/main` 退出码 0，即**提交在远端、只缺 ref**，
属漏推或被连带删掉，从本地无法再分辨。相邻 tag 落点：`s12.3`→`a56fd5c`(09-30)、
`s12.5`→`5079957`(10-02)、`s12.6`→`7aca13f`(10-05)。

**取证坑（本轮自己踩的）:** `git ls-remote` 的参数顺序是 `<仓库> <模式>`，写成
`git ls-remote refs/tags/s12.5* origin` 会报 `does not appear to be a git repository`——
那是**命令用错**不是「远端无此 ref」，据此下结论会把工具错误当成事实。正确写法
`git ls-remote origin refs/tags/s12.5`。另：`Select-Object -First N` 截断 `git ls-remote` 管道会让
`$LASTEXITCODE` 变 -1（broken pipe），同样不代表命令失败，需要退出码时改用 `cmd /c "... > 文件"`
落盘再读。

**据此改写 AGENTS.md「发布」节三条判据:** ① 「Release 只覆盖 s12.2 起」→ 实际只覆盖 **s12.6 起**，
并补「别为补齐去推 `s12.5`」的劝阻（tag 流不受 paths 拦截，推上去即给一个从未存在过的版本新建
Release）。② 「单源只对 s12.7 起的新 tag 成立，存量 4 个是例外」→ `s12.7` 这个 tag 从未存在，
存量例外现只剩 `s12.6` 一个，「勿重跑 workflow」的告诫范围随之收窄。③ 「历史资产文件名不统一
（s12.2/s12.3/s12.5 的 zip 名为 `lite-harness-0.1.0-win64.zip`）」→ 这三条 Release 已不存在，
该口径现只对 `s12.6` 起成立。三条均为净减字或近等字改写：AGENTS.md 122,468→**122,622**
（棘轮 123,000 余量 378），6 个锚点仍全部在窗，`tst_agentsize` 实跑 15 条 fail=0。

## 六、CI 终局复验与一处漏改的补正（s18.7 收尾轮，2026-11-27 实测）

**run 45969740006（head=ec6a855，main push）终局 `completed`/`success`，用时 31 分钟**（job 本体
26.1 分钟 + 排队约 4.5 分钟）。五条判据逐条核验：① 步骤 6 `Unit tests (ctest)` = completed/success，
非 skipped；② 日志实证 `1/1 Test #1: lite-harness-tests ... Passed 4.29 sec`、
`100% tests passed, 0 tests failed out of 1`，且 `No tests were found` **零命中**——排除「在项目根跑
ctest 报 No tests were found 且退出码 0」那条假绿；③ 步骤 7 `Package (CPack ZIP)` completed/success，
步骤 8/9（读附注 / New Release）= skipped，符合「分支 push 不发布」；④ `ec6a855` 只改 AGENTS.md 与
docs/agents-ledger.md 两个路径，run 存在即证明本批新加的 paths 白名单真放行了「只改文档」那一轮；
⑤ **未成立**——见下段。

**本批留了一处「说明改了、生效值漏改」的失真（自查发现）:** `fbc1f0d` 把 MIN_PASS 的说明在四处
（yml 注释、AGENTS.md 覆盖现状、本文件、tests/main.cpp 台账注释）都写成 2832，却漏改 yml 里
**唯一生效的那行** `$env:LITE_TEST_MIN_PASS = '2818'`——2818 是 `tst_agentsize` 落地前的中间态
（3132×0.9≈2818），落地后真值应为 3147×0.9≈2832。CI 日志实证跑的就是 2818。后果是远端 main 上
AGENTS.md 与 workflow 自相矛盾。**已补正为 2832**，并在 yml 内留三行注释记下来龙去脉。
补正后本地按 `MIN_PASS=2832` 复跑 `pass=3147 fail=0 skip=1`、EXIT=0（余量 10.5%）；不带夹具
`pass=2131 fail=0 skip=35`、EXIT=0；`yaml.safe_load` 解析通过（job=build、steps=8）。

**教训（与「行数口径」条同族）:** 凡「一个数值散落在多处」的登记，改完必须
`git grep -n <旧值> -- . ':(exclude)3rdparty' ':(exclude)build'` 扫全仓确认零残留，而非按记忆逐处改——
本轮四处说明全改、偏偏漏掉唯一生效的那行，正是「按记忆改」的典型失败形态。

---

## 七、s18.8 气泡账本批（AI 回复开头被吞字修复，本机实测）

**用户报障形态:** 「AI 回复时界面少显示了一些，感觉开头被吞掉了几个字」。流式打字期间看着是对的，
**收流定稿那一刻**段首几个字消失。

**根因链（逐环实测取证的代码走查，非猜测）:**
1. `appendText` 旧写法是 `dropPlaceholder()` → `m_liveText += delta` → `ensureLiveView()` →
   `cur.insertText(delta)`——**先写账本、后取视图**；
2. `ensureLiveView()` 在 `m_liveView == nullptr`（上一段已冻结）时新建视图，并在末尾顺手
   `m_liveText.clear()`——段首那一帧刚进账本就被抹掉，而 `insertText` 已把它写进视图；
3. 于是「视图有、账本没有」错位一整段；收流时 `finalizeStreamedText()` 按账本
   `setMarkdown(m_liveText)` 整段重刷，段首那几个字再也回不来；
4. 触发前提是**本段之前发生过冻结**（思考块 / 工具块 / 权限卡 / 记忆卡 / 队友卡 / 子代理卡六类
   冻结点之一），真实 agent 回复几乎必有，故体感普遍；纯文本无工具无思考的首段不受影响
   （`m_liveView` 恒为 `m_content`，`ensureLiveView` 首行即早退，从不触发 clear）；
5. 同根因的极端形：历史回放 `appendText(content)` 一次性灌整段时账本被清成**空**，定稿
   `run.markdown.trimmed().isEmpty()` 命中 → `run.view->hide()` → **整段正文消失**。
   `appendHistoryThinkingText` 注释里那句 "the source of the vanished body" 即同族故障，
   当年只在回放侧绕开、没去根，实时侧一直留着。

**修复两半（互为冗余，两半都在）:** ① `ensureLiveView` 删掉 `m_liveText.clear()`——视图分配器
不碰账本，账本清零的唯一责任在九处冻结点（它们本就成对做「置空视图 + 清零账本」，实测
`m_liveView = nullptr` 与紧随其后的 `m_liveText.clear()` 各 9 处，逐条配对）；② `appendText`
改为**先取视图、后写账本**，从顺序上剪断因果，不依赖①永远成立。

**当轮实测（本机现值，历史各组登记原样保留、本块不复用其数字）:**
主程序全量 Release 构建 `EXIT=0`、`MessageBubbleWidget.cpp` 确已重编（告警全部来自
`3rdparty/FluentUI` 既有头 `FluStyleSheetUtils.h` C4100 / `FluPPUtils.h` C4505，非本批引入）；
直跑测试 exe 无夹具 `pass=2152 fail=0 skip=35`、带夹具 `pass=3168 fail=0 skip=1`，EXIT 均 0；
`ctest --test-dir build -C Release` 见 `1/1 Test #1: lite-harness-tests ... Passed`（非项目根假绿）、
`100% tests passed, 0 failed`、`CTEST_EXIT=0`。套件三口径 **48/48/48**（`tests/tst_*.cpp` 文件数 =
`failed += runSuite(` 调用行 = `kSuiteFloors` 表项）；`kSuiteFloors` 求和 **2152** 与无夹具实跑
逐条自洽（2131+21）。`LITE_TEST_MIN_PASS` 2832→**2851**（3168×0.9≈2851.2 取整，余量约 10%），
生效行与 yml 注释、AGENTS.md 覆盖现状、`tests/main.cpp` 台账注释、本块五处同批写——
即上一节那条教训的当轮执行。AGENTS.md 体量 **122804** 码元（棘轮上限 123000，余量 196）。

**新增套件 `tst_bubbleledger` 21 条（零夹具恒跑，两形态等量）:**
① 源码非空 + 五个函数体唯一定位（6 条）；② **核心否定式**——`ensureLiveView` 体内零
`m_liveText` 触碰、且不含任何账本写形态（2 条）；③ `appendText` 三处写入齐备 + 两个顺序
（取视图 < 写账本 < 写视图，5 条）；④ 账本与视图写的是**同一个** delta（2 条，防只改一边错位）；
⑤ 定稿确实以账本为准（`setMarkdown(m_liveText)` + `m_textRuns.append({m_liveText, m_liveView})`，
2 条——这是「账本错→显示错」因果成立的前提）；⑥ 冻结成对（`m_liveView = nullptr` 处数 ≥8 且
与紧随的 `m_liveText.clear()` 一一配对，2 条）；⑦ 开流成对 + 占位判据仍键于账本空态（2 条）。

**为什么测源码文本而非测行为（不是退而求其次）:** `MessageBubbleWidget` 继承 `FluWidget`、构造即建
`QTextBrowser`，需 `Qt6::Widgets` + moc，而测试目标只链 `Qt6::Core`（`CMakeLists.txt:195`）且刻意不跑
moc（`tests/TestHarness.h` 顶部），气泡类进不了测试 TU。但本条判据的本体就是**跨函数书写顺序**
——「谁先谁后」正是 bug 本身，源码文本断言测的恰是这条判据，行为断言反而要先把类搬进 Widgets 依赖。
先例同族：`tst_agentsize` 亦读仓库根文件做锚点断言，路径经 CMake 编译期注入 `LITE_REPO_ROOT`。

**该套件自身的一个前置坑（首稿即踩）:** 修复处在 `ensureLiveView` 里留了长注释解释「为什么这里
不能 clear」，注释必然复述 `m_liveText.clear()` 字面串——不断开注释，② 的否定式断言会**自证失败**。
故断言前先剥注释：字符串/字符字面量内的 `//` 与 `/*` 不当注释（源码有 URL 与 HTML 片段），
且换行必须保留（⑥ 的成对纪律按「紧邻下一行」判断，吃掉换行会把不相干两行粘成一行）。

**本批打包复测（cpack 出包，非发布）:** `cpack --config build/CPackConfig.cmake -B build` →
`CPACK_EXIT=0`，产物 `build/lite-harness-s18.5-win64.zip`（包名沿用 s18.5——本批未 bump、未打 tag）。
当轮实测：**75 条目（10 目录 + 65 文件）**，`bin/` 19 + `plugins/` 16 + `translations/` 30 = 65，
**57,185,879 字节**，sha256=`5956E895FD703304B44107E71ED91BC8F6DB474F7D181C5DA4F099105A38DC40`。
包内 exe 为 `lite-harness-s18.5-win64/bin/lite-harness.exe`（36,016,128 字节），**其 sha256 与盘上
`build/bin/lite-harness.exe` 逐字相同（MATCH=True）**——这条是「cpack 不触发编译、staging 只取
`build/bin/` 当前 exe」的当轮实证，也是本轮修复确已进包的唯一直接证据（exe 时间戳 16:49:33 晚于
源码改动 16:43:11）。UTF-16 形态取证：命中 `s18.5`，`s18.4`/`s18.3`/`s18.2`/`s18.1`/`s17.13` **零残留**
（`s18` 命中属正常，是 `s18.5` 的前缀）。覆盖前的旧同名包（11/26 那轮）为 57,185,789 字节、
sha256=`B8FF…DE9F`，与本轮相差 90 字节/完全不同哈希，两枚指纹并列备查、未混淆。

**取证脚本两个坑（本轮各踩一次）:** ① 统计 `bin/`/`plugins/`/`translations/` 分布时锚点不能用
`'^bin/'`——zip 条目带顶层目录前缀（`lite-harness-s18.5-win64/bin/…`），锚 `^` 会把三组全计成 0，
看着像「包是空的」；用 `Contains('/bin/')` 或 `-match '/plugins/'` 才对。② 算包内 exe 哈希**别先
落地再算**：`[System.IO.File]::WriteAllBytes((Resolve-Path -Relative $tmp), …)` 在目标文件尚不存在时
`Resolve-Path` 直接报「找不到路径」（不是编译/打包问题，纯脚本自伤）；正解是对 `ZipArchiveEntry.Open()`
的流直接 `[Security.Cryptography.SHA256]::Create().ComputeHash($stream)`，零落地。

**AGENTS.md「打包」节那条登记与本机实测冲突，按「以实测为准」在此分列（历史句原样保留、不改写）:**
该条写「本地 `cpack` 出包 = 74 条目（10 目录条目 + 64 文件），`bin/` 19 + `plugins/` 24 +
`translations/` 31，56,361,719 字节」。本轮实测为 **75 条目（10 + 65）/ 19 + 16 + 30 / 57,185,879**，
且同机 `lite-harness-s18.2-win64.zip`、`lite-harness-s18.3-win64.zip`、被本轮覆盖前的旧
`s18.5-win64.zip` 三包实测**同为 19 + 16 + 30 = 65 文件**——即本机近期一直是 75/65 形态，非本轮退化。
另该条自身数字不自洽：`19 + 24 + 31 = 74` 是**文件数**，与它同句写的「64 文件」矛盾（74 实为条目数口径）。
`plugins/` 24→16 的差额按该条自己的解释成立（本机 Qt 与 runner 不同），但「24」在本机三个历史包里
都取不到，疑为当年把 CI 侧或另一环境的数混记进本地口径。**未据此改 AGENTS.md 正文**——该节只留判据、
逐批数字归本台账，且历史值按纪律原样保留；后续若要在 AGENTS.md 重述本地包基线，应以本段实测为准重写。

**本批未做 UIA 冒烟:** 修复本体是「收流定稿那一刻段首消失」，静态取证（21 条源码断言 + 编译 + 出包
+ 包内 exe 哈希一致）只能证明改动进了包，**不能证明体感消失**。真验证需起实例发一条带工具调用的消息、
看定稿后正文开头完整，依赖真实 API 凭据，交用户当轮裁决是否跑。
## 八、s18.6 图片输入批：真机冒烟与取证（自 AGENTS.md 逐字搬运，2026-12-01）

搬运原因同「为什么搬出来」一节：AGENTS.md 会被注入到子代理上下文，`tests/tst_agentsize.cpp` 的体量
棘轮（现值 123000 码元）逼着逐批次取证走本文件。s18.7 优化批与 s18.8 气泡账本批已按此纪律搬过，
本批（web_fetch 判据批）落地时 AGENTS.md 已达 122,814 码元、仅剩 186 余量，故把 s18.6 的
三段真机取证整段移入此处，**逐字未改**，为新增的 web_fetch 判据批登记腾出窗口。

   **冒烟（真机粘贴，dark 主题，UIA 驱动）**：`Process::Start` + `UseShellExecute=$false` 起 `build/bin` exe，
   `ALIVE_AFTER_9S=True / TITLE=[lite-harness] / RESPONDING=True`；用 GDI+ 现造一张 128×96 PNG（15,789 字节）
   经 `[Clipboard]::SetImage` 入剪贴板（**注意 PS 5.1 无 `Clipboard::Flush()`、`Clipboard::Image` 亦不可赋值，
   只有 `SetImage`**），UIA 定位 `ControlType::Edit`（`EDIT_NODES=1`）→ `SetFocus` + `SendWait ^v` →
   **`BUTTONS_BEFORE=18 → BUTTONS_AFTER=20`，DELTA=恰 2**（一枚缩略图芯片 + 一枚「清除」钮，与**当时**实现形态逐字对上；该轮取证原样保留。同批随后的用户裁决删掉了「清除」钮，退图改走输入框空态的删除键，见「UI 层」ChatMsgEdit 条——现形态是 DELTA=1。按钮数差值这条判据本身仍然有效，只是期望值跟着入口变了），
   截屏 141,440 字节留证 `build/smoke-s186.png`（肉眼可见芯片里就是那张渐变图、placeholder 已含「可粘贴或拖入图片」、
   输入区抬高一行）；`CloseMainWindow()` 后 `EXITED_WITHIN_20S=True / EXITCODE=0`。
   **UIA 冒烟坑（本批实测，登记以免重犯）**：① `Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes`
   **返回值是数组**，直接接进变量再 `[...FromHandle(...)]` 会报「找不到类型 System.Windows.Automation」——
   `Add-Type` 只为把程序集装进进程，之后按全名用类型即可，别去用它的返回值；② 脚本必须在 `-STA` 下跑，
   否则剪贴板 API 直接抛异常；③ 任何「起 GUI + 断言」的脚本都要把收尾放进 `finally`，否则中途抛错留下
   `build/bin` 孤儿实例，下一轮链接当场 LNK1168。
   **诚实边界（本批未取证的两件事）**：① **端到端「模型真的看见了图」未测**——需真实视觉端点与视觉模型，
   本机默认 `deepseek-v4.1-flash-1017` 非视觉，硬发只会得到一次 400，故本轮不占用用户凭据去造一条误导性的
   绿行；data URL 形态、`lh-attach://` 绝不漏上线、同名只发一份这三条由 `tst_messagecontent` 直测，
   网络侧事实须另轮实测登记。② 附件落盘与 `history.json` 的数组形态是 `stageAttachments` + `persistHistory`
   的接线，长在链 `Qt6::Network`/`Widgets` 的 TU 上因而进不了 ctest，本轮只证到「粘贴→芯片入队」这一段真机行为。
   **本批未发布**（无 bump、无 tag、未 cpack）。
## 九、web_fetch 判据批（本机实测，2026-12-01）

**本批做了什么**：给主循环加第 28 个工具 `web_fetch`（Lead 独占——不进 SubAgent 白名单、不进队友
schema，与 `connect_mcp`/`workflow` 同口径）。三层分离：判据纯头 `src/WebRules.h`（仅 QtCore、零 IO，
304 条断言全零夹具恒跑）+ IO 引擎 `src/WebFetcher.h/.cpp`（链 Qt6::Network，**刻意不进**测试目标 TU
清单）+ 宿主接线 `src/AgentLoopWeb.cpp`（`executeTool` 第四异步特判）。零线程、零嵌套事件循环、
零新增 config.json 键、无第三方库、不经 bash/curl。

**AGENTS.md 体量已顶到棘轮（下一批的硬约束）**：本批落地后 AGENTS.md = **122,998 码元**，
`tests/tst_agentsize.cpp` 的 `kAgentsSizeRatchet` = 123000，**余量只剩 2 码元**。为塞进窗口，本批先把
s18.6 图片输入批的三段真机取证整段逐字搬进本文件第八节，再对自写的 本批新条目做两轮删减
（123,496 → 123,129 → 122,998 才落地）。**下一批凡要往 AGENTS.md 加字，必须先按同一纪律把旧批次内容
整段搬进本文件**，不许抬棘轮——`tst_agentsize` 那条注释写得很清楚：要抬高此数必须先真的把内容搬进来。
上面各组登记原样保留、不复用其数字。

**判据细节（因棘轮被压出 AGENTS.md 的部分，全文登记在此）**：

- **SSRF 门只挡字面 IP**：`checkedUrl`/`hostGuardTextFor` 刻意**不做名称解析**（DNS rebinding 是登记的
  不可覆盖面，见末段）。IPv4 挡 0/8、10/8、127/8、169.254/16、172.16/12、192.168/16、100.64/10 与全零，
  且先把 `127.1`、`0177.0.0.1` 这类简写与零填充/八进制式形态归一再判。IPv6 挡 `::1`、`::`、`fc00::/7`、
  `fe80::/10`，并把内嵌 v4 的两种写法 `::ffff:1.2.3.4` 与 `::1.2.3.4` 还原成 v4 再过 v4 门。
- **本批修掉的真实缺陷（不是新功能附带）**：`parseIpv6Groups` 先把点分尾段摊平成 2 组，剥掉尾段后余串
  若是 `::` 只剩单个 `:`，压缩标记判定随即失败 → 整串判成「不是 IP」→ **`::127.0.0.1` 曾可直接抓取本机**。
  现剥尾后若余串恰为 `:` 则还原为 `::`，`tst_webrules` 逐条钉住该形态与 `::ffff:1.2.3.4` 对照组。
- **重定向逐跳再判**：`QNetworkRequest::ManualRedirectPolicy` 取回每跳 `Location` → 再过一次
  `normalizeUrl` + `checkedUrl` + 同套 SSRF 门；https→http 降级拒收；上限 `kWebMaxRedirects`=5，
  超限折成 `Error: ` 串交还模型。
- **字节与字符双闸门**：传输侧 `kWebMaxBytes`=2MiB（`readyRead` 边下边计数，超限立即 `abort()`，
  不等整包落内存）；呈现侧 `maxCharsFromArg` 缺省 20000、钳 [200,100000]，`clampToBudget` 绝不在代理对
  中间切；截断时回执出 `first %1 of %2 characters shown` 诚实标注（与 `ProjectInstructions` 同一口径）。
- **内容类型分派**：`kindForContentType` 认 text/* 与 json/xml/html 系；类型缺失或含糊时退回首
  `kWebSniffBytes`=4096 字节嗅探——图片魔数、`%PDF`、含 NUL、`<html`/`<!doctype html`/`<body`/`<head`、
  U+FFFD 占比 >1/8 判 OtherBinary。**`isReadableKind(Unknown)` 恒 false**（fail-closed：`dispatchKind`
  已经嗅过一次，走到 Unknown 只剩空头部，宁给一行二进制提示也不把二进制倒给模型）。
- **编码**：`decodeBody` 按 UTF-8 → GB18030 → Latin-1 依次试，BOM 剥离。
- **正文抽取**：`htmlToText` 手写状态机（不用正则、不依赖 Qt 解析器）：`script`/`style`/`textarea` 等
  raw-text 标签整段吞且**未闭合吞到 EOF**；容器类按深度计数跳过、未闭合只跳开标签；`<pre>` 逐字保留
  缩进与换行；块级标签后补换行且**文档首块不产生前导空行**。`decodeEntities` 用 12 码元定窗找 `;`，
  支持 `&#NN;` 与 `&#xHH;`，越界与代理区一律拒、未知实体原样保留。
- **标题**：`pageTitle` 按 HTML RCDATA 语义——`<title>` 内部标记**按字面保留**（不剥标签）。本批在测试里
  钉住这个既有行为（刻意不改行为：改它属行为变更，且它不影响正文质量）。
- **失败口径**：九条 `Error: ` 前缀文案族（坏 URL / 超长 / scheme 非 http(s) / 带 userinfo / 字面 IP 被挡 /
  https→http 降级被拒 / 重定向超限 / 体量超限 / 超时·取消·传输失败），全部命中 `isToolFailure` 单源 →
  工具卡落 fail 态。不抛异常、不弹窗（工具侧失败一律折叠为输出字符串交还 LLM，AGENTS 首节约定）。
- **身份与超时**：UA 复用 `UpdateRules::userAgentFor()`（不为抓取另造一条身份串）；总超时
  `kWebTimeoutMs`=20000 用一次性 `QTimer`（刻意是总超时、非 idle 超时）。
- **取消收口**：`cancelActiveWebFetch()` 在 `stop()`（第七路）与 `~AgentLoop()` 同点：清槽 →
  `Request::cancel()` → 待决 tool_use 以 "(stopped)" 经 `AgentLoopDetail::makeToolResult` 直写
  `m_messages` 保 OpenAI 配对，**全路径零 emit**（析构窗口红线，与 `settleTeamOnExit`/
  `cancelActiveWorkflow`/`cancelActiveGoal` 同族）。
- **权限门刻意不接**：只读 GET、无本地写、SSRF 门内置，加 ASK 卡只会把「读个网页」变成一次交互打断；
  已登记在 AGENTS.md 该条末句。

**当轮实测（断言数一律取当轮实跑输出，不用推算链）**：

- 全量 Release 构建（无 `--target`）：`build/rel-build5.log`、`build/rel-build6.log` 均 `EXIT=0`，
  `error C`/`LNK`/`fatal` 命中 0，`warning C` 命中 0（own-code 那条 C4353 已修；FluentUI 第三方 23 条
  本轮因该目标未重编未再出现，归属分类见 s18.7 批登记）。
- 带夹具（`LITE_TEST_TMPROOT` 给**绝对盘路径** `D:\...\build\tmp-test`，直跑
  `build\tests\lite-harness-tests.exe`，`build/verify-abs.log`）：`pass=3472 fail=0 skip=1`、`EXE_EXIT=0`。
  `ctest --test-dir build -C Release --output-on-failure` 另见 `1/1 Test #1: lite-harness-tests`
  那一行（真跑，非「No tests were found」假绿）。
- 无夹具（直跑 `build\tests\lite-harness-tests.exe`，Qt bin 入 PATH）：`pass=2456 fail=0 skip=35`；
  `kSuiteFloors` 全表求和 2456 与之逐条自洽（上一登记 2152 + 本批 304）。
- 三口径互校：`tests/main.cpp` 的 `failed += runSuite(` 调用行 49、`kSuiteFloors` 表项 49、
  `tests/tst_*.cpp` 文件 49 → **49/49/49**。
- 本批自有套件全绿：`SUITE webrules pass=304 fail=0`、`SUITE toolschema pass=55 fail=0`
  （27→28 项重合断言 + `ToolNames::WEB_FETCH` 名单断言）、`SUITE agentsize pass=15 fail=0`。
- **`LITE_TEST_TMPROOT` 写成相对串造成的假回归（本批实测，勘误此前登记）**：先前几轮把该变量指成相对串
  `build/tmp-test` 时得 `pass=3403 fail=28 skip=2`，逐套件是 `SUITE worktree pass=37 fail=27`、
  `SUITE litepaths pass=29 fail=1`、`SUITE pathguard pass=21 fail=1`，另打印一条
  `FAIL: fluconfigutils: tests/tst_fluconfigutils.cpp:175`（该套件自报 `fail=0`，属既有输出缺陷，
  是「打印 29 条 vs 头部计数 28」差值的来源）。**根因不是 git 环境坏、也不是安全策略拦 junction**
  （本机手工实测 `cmd /c mklink /J` 返回 0，junction 可建），而是**相对串不是盘根**：drive-case 组因此
  转 SKIP（skip 由 1 涨到 2）而依赖盘符形态的断言成批转红。同一枚 exe 改指绝对路径后 `fail=0 skip=1`、
  `worktree pass=105 fail=0`，与全部历史日志逐字一致。**口径：跑带夹具测试必须给绝对盘路径；看到
  `worktree pass=37 fail=27` 先查 TMPROOT 形态，别当成代码回归**。此前本节把它记成「环境性既有失败
  （本批改动前的基线同形）」是错的——当时并没有做过基线对照，且本机 mklink 明明可用。
- CI `LITE_TEST_MIN_PASS` 现值 2851 本批未上调（3472 > 2851，门禁效力不减，避免逼平赌环境波动；
  口径同 s18.3/s18.5/图片输入批）。
- **本批未发布**：无版本 bump、无 tag、未 cpack，`project VERSION` 保持原值。

**不可证区（诚实登记，勿高估覆盖面）**：`WebFetcher.cpp` 的整条 Qt6::Network 执行路径（真实请求往返、
逐跳重定向的**执行**、`readyRead` 超限中断、总超时到点、取消与析构窗口）与真站点的正文抽取质量，都长在
链 Qt6::Network 的 TU 上，测试目标只链 `Qt6::Core`，因而进不了 ctest；`AgentLoopWeb.cpp` 的宿主接线
（第四异步特判的派发/延迟回填/单飞卫兵/取消收口）同属「编译期等价 + 冒烟」区。SSRF 门不解析名称，
故 DNS rebinding 天然不在覆盖面内（要覆盖需引入解析器与注入点，属另一批的事）。


## 十、AGENTS.md 逐字搬出内容（2026-12-01）

以下条目自 `AGENTS.md`「发布（tag 与 Release）」节末尾整条逐字搬出，**零改写**、历史值原样保留。
动因：AGENTS.md 每轮注入且受体量棘轮约束（判据见 `tests/tst_agentsize.cpp`），明细类内容一律落本
台账，AGENTS.md 原位只留一行指针。

- **历史资产文件名不统一，且刻意不改:** 原登记 s12.2/s12.3/s12.5 的 zip 名为
  `lite-harness-0.1.0-win64.zip`（当年 `project VERSION` 即 `0.1.0`，版本号单源化在 s12.5..s12.6
  才落地），**包内顶层目录同名**（曾实测 zip 本地文件头）。2026-11-27 复核：这三条 Release 已不存在
  （API 404、全站无 draft），故本条现只对 s12.6 起成立——包名与 tag 同名，历史包名保留不改。

- 日志条目的历史成因段（AGENTS.md 逐字搬出，零改写）：

  历史成因留此备查：当年宏尾是 `<< "] "`，在调用点补 `.noquote()` 必须写成 `(LOG_DEBUG).noquote()`（裸写的 `.` 绑到字符串字面量 → C2228），且 `Qt::noquote` manipulator 在 Qt 6.9 不存在（`qdebug.h` 只有成员函数 `noquote()` → C2039）。


## 十一、未发布批次标签清理与提交信息规矩（2026-12-01）

- **起因（用户指正）**：上一轮 feat 提交把从未进 `project VERSION`、从未打 tag 的自造批次号写进了提交
  标题。仓内先例（`docs(ledger): 登记 s18.8 …`）证明这类标签只属于台账，不属于提交信息。
- **清理面**：全仓 `s18.9` 字样由 16 处降为 **0**（`git grep -n "s18\.9" -- src tests docs AGENTS.md
  README.md CMakeLists.txt` 零命中）。分布为 AGENTS.md 5 处、`docs/doc.md` 9 处、
  `docs/agents-ledger.md` 4 处、`src/` 注释 14 处、`tests/` 注释 4 处（同一标签在多处复现）。
  改写口径：文档侧改成功能性描述（「web_fetch 判据批」「网络入口 web_fetch」），src/tests 注释直接
  删标签前缀——`lcc sXX` 只标 s03–s17 移植阶段，自造号进注释属误导。
- **AGENTS.md 码元链（当轮实测）**：122,998 → 清 5 处后 122,968 → 插规矩并搬出「历史资产文件名」条后
  **123,000**（恰等于棘轮上限、零余量）→ 再搬出日志节纯历史成因段后 **122,831**（余量 169）。
  被搬出的两段原文见本文件末节「AGENTS.md 逐字搬出内容」，AGENTS.md 原位各留一行指针。
- **新立的提交规矩（AGENTS.md「Git 提交」节）**：提交信息禁止出现未发布版本号与批次标签；版本串只在
  用户授权发布的那一轮进 `chore(release)` bump 提交与附注 tag；批次索引只写本文件，不得自造。
- **复验实跑数（当轮权威，未重新构建）**：`build/tests/lite-harness-tests.exe`，`LITE_TEST_TMPROOT`
  取绝对盘路径 → `pass=3472 fail=0 skip=1`，`EXE_EXIT=0`。逐套件抽验：`agentsize 15/0`（棘轮与六锚点
  全过）、`toolschema 55/0`、`webrules 304/0`、`toolnames 16/0`、`tooltagkind 26/0`。
- **本批未发布**：未 bump 版本、未打 tag、未 cpack。


## 十二、清理批后打包复测（本机实测，2026-12-01，非发布物）

- **对应提交:** HEAD `3aed465`（批次标签清理与提交信息规矩批）之上打包；`project VERSION` 保持 18.6，**未 bump、未打 tag**，本包是打包链复测产物而非发布物，包名沿用 `lite-harness-s18.6-win64.zip`。
- **出包前置门禁（当轮实测）:** 清理批落盘后全量 Release 增量构建（`cmake --build build --config Release`，勿加 `--target`——AGENTS.md 硬规矩）收敛：`pkg-build.log` 323 行、`error C`/`LNK`/`fatal` 计数 **0**；`warning C` 65 条逐条按归属分类 **own-code=0**（65 条全属 3rdparty/FluentUI，豁免口径同历轮）；`build/bin/lite-harness.exe` mtime 16:10:16（36,067,840 字节）、`build/tests/lite-harness-tests.exe` mtime 16:11:49 均已更新到本轮——清理批动了被广泛 include 的注释头触发级联重编，非旧产物。
- **ctest:** `ctest --test-dir build -C Release --output-on-failure` → `1/1 Test #1: lite-harness-tests ... Passed 5.78 sec`、`100% tests passed, 0 tests failed out of 1`、`CTEST_EXIT=0`；`TMPROOT` 给绝对盘路径（同第十一节判据）。
- **cpack 出包（当轮权威数字，每次重记勿沿用）:** `build/lite-harness-s18.6-win64.zip`，mtime 16:14:18，**57,210,148 字节**，sha256 `0684A41288A458826FC0C28BDED31B4FB6AEF1F3BD0B56EA0B4EDCEE27D357D8`。条目数 **75 = 10 目录 + 65 文件**；文件分计 `bin/` 19 + `plugins/` 16 + `translations/` 30 = 65 自洽；顶层唯一段 `lite-harness-s18.6-win64`；`bin/qt.conf` 22 字节在位、`bin/lite-harness.exe` 与构建树产物逐字节等值（36,067,840）。对照 AGENTS.md 历史登记的 s17.12 本地包（74 条目/10 目录+64 文件、bin 19+plugins 24+translations 31——该分计与其总数本就不自洽，属历史混乱原样保留），本轮形态当轮自洽；按「本地包数字每次打包按当轮实测重记」口径登记，不断言与历史差异原因。
- **exe 二进制版本取证:** UTF-16 形态命中 `s18.6` = 1、`s18.5` = 0、`s18.4` = 0（旧版本零残留）；ASCII 形态 `s18.6` = 0 属预期（`QStringLiteral` 存 UTF-16，只搜 ASCII 会假报未找到——AGENTS.md 发布节既有判据）。取证脚本走 latin1 大串 `String.IndexOf` 计数 + UTF-16LE 偶偏移对齐命中（逐字节 PS 循环对 36MB 必超时，本轮改法生效）。
- **冒烟实例环境:** 打包全程未动桌面安装版宿主（pid 21056，`C:\Users\admin\Desktop\lite-harness-s18-win64\`）；`BUILD_BIN_LOCKERS=0` 无占用。


## 十三、web_fetch 交付侧落盘卸载批（本机实测，2026-12-02，非发布物）

- **动机:** 承「缩减 token 消耗」讨论的第 3 项。`web_fetch` 是当时唯一「模型自己能声明预算、但默认不声明」的工具，而它拿到的整段正文会滞留历史逐轮重发。
- **根因（管线档为何恒不触发）:** `toolResultBudget` 的 large 档是 `0.6×T'`（`T'`=会话体预算=全局窗口−overhead，默认窗口下 ≈120k token），而 `kWebMaxCharsDefault=20000` 字符满额正文按 `AgentConst::estimateTokens` 折算只有英文 ≈5000 token、中文 ≈20000 token，差一到两个数量级，**该档对网页正文恒不触发**；且 `kLargeOutputThreshold=100000` 是 PostToolUse 提醒门槛（截断实际发生在 BashRunner/工具侧），不是落盘阈值——此前文档口径曾把两者混为一谈，本批按实测分开登记。
- **改动面:** ① 新增判据纯头 `src/WebOffload.h`（纪律同 `ContextTrim.h`：落盘要 IO、长在链 `Qt6::Network` 的 `CompactManager.cpp` 进不了 QtCore-only 测试目标，判据抽头才可直测）；② `AgentConstants.h` 新增 `kWebOffloadTokenThreshold=2000` / `kWebOffloadPreviewChars=1500`；③ `CompactManager` 新增 public `offloadWebFetch`，复用既有 `saveOutput`/`persistedPreview` 盘形（同一 tool_use id 只落一份，后续 snip/fit 经 `persistedOutputPath` 复用、不重写）；④ `AgentLoopWeb.cpp` 交付点接线；⑤ 开标签字面量收进 `WebOffload::persistedOpenTag()` 单源，`CompactManager.cpp` 的 `extractPersistedCandidate` 与 `persistedPreview` 两处改引它（逐字节等价重构，管线语义零改动）。
- **双向伪装陷阱（本批承重红线，两条方向相反、不可合并）:** ① 失败串绝不落盘——`Error:` 前缀是宿主唯一的失败信号（`RecoveryRules::isToolFailureText` 四前缀），一旦被 `<persisted-output>` 换形裹掉，失败的抓取就伪装成成功，模型会当正文读；② 落盘失败不得改判成功——`persistedPreview` 在 `saveOutput` 失败时交回 `Error: failed to persist tool output: <id>`，交付侧若原样下发，一次成功的抓取会被判成失败卡、诱发重试白烧一次网络请求，故失败一律退回原样正文；③ 附带修正：`keepOriginalOnFailure` 对空串同样退回原文（空串意味着上游没产出有效卸载结果，原样交回否则正文凭空消失且无痕迹）。
- **落盘可读回（决定本批是否等于丢数据的前提）:** 落盘目录是 `sessionDataRoot()/.task_outputs/tool-results/`，而 `AgentLoop::sandboxRoots()`（`AgentLoop.cpp:220-234`）已把 `sessionDataRoot()` 并入 `read_file` 围栏根，故模型能用 `read_file` 读回全文；`baseFileToolHandlers` 保持单根（子代理无会话数据根），但 `web_fetch` 是 Lead-only，不受该收窄影响。
- **当轮实测（勿沿用历史值）:** 测试目标 `--target lite-harness-tests` 编译 `EXIT=0`；`ctest --test-dir build -C Release --output-on-failure` → `1/1 Test #1: lite-harness-tests ... Passed`、`100% tests passed, 0 tests failed out of 1`、`CTEST_EXIT=0`；直跑 exe 取权威数字 `EXE_EXIT=0`、`pass=3509 fail=0 skip=1`（上一登记带夹具实跑 3472，本批 +37 自洽），逐套件 `weboffload 37/0`、`webrules 304/0`、`agentsize 15/0`。三口径互校 **50/50/50**（`tests/main.cpp` 的 `runSuite` 调用行 50、`kSuiteFloors` 表项 50、`tests/tst_*.cpp` 文件 50），`kSuiteFloors` 求和 **2493**。
- **主程序全量构建:** 改了被广泛 include 的 `AgentConstants.h` 触发级联重编，同命令跨轮续跑第四轮收敛 `MAIN_EXIT=0`，`error C`/`LNK`/`fatal` 计数 **0**、`warning C` 计数 **0**（`build/rel-main-weboffload2.log` 43 行）——IO 侧 `CompactManager.cpp`/`AgentLoopWeb.cpp` 编译验证通过（测试目标不含这两个 TU，故这一步不可省）。
- **文档口径:** `AGENTS.md`「覆盖现状」计数句四十九→五十个套件、三口径 49/49/49→50/50/50，本批详细登记落本节（正文只留当轮判据）；改后体量 **122927** 字符 < 棘轮 `kAgentsSizeRatchet=123000`（余 73），`tst_agentsize` 重跑仍 `15/0`。CI `LITE_TEST_MIN_PASS` **2851→3158**（当轮带夹具实跑 3509×0.9，同批写注释）。
- **一处遗留改动的归属说明:** 工作区在本批开始前已带有一处未提交改动——上一节「清理批后打包复测」（登记 HEAD `3aed465` 之上的打包复测，非发布物）。它属上一轮该登记而漏落的内容，与本批代码无关，本批提交时一并落盘但不并入本批改动叙述，归属以上句区分。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。


## 十四、斜杠命令 /help 批（本机实测，2026-12-02，非发布物）

- **动机:** 用户敲 `/help` 探命令，实测全仓 `"/help"` 零命中——宿主从未实现过，`/goal` 是唯一真命令。规划后用户三项裁决：① 范围只列斜杠命令（不列 28 个模型工具、不列 MCP 动态工具）；② 说明文字跟随语言切换；③ 判定放宿主入口早退（方案 A），`GoalManager` 保持只管 goal。
- **改动面:** ① 新建判据纯头 `src/SlashCommands.h`（命令名单源 + `isBare`/`hasArgument`/`argumentOf` + `renderHelp`）；② `GoalManager.cpp` 三处 `"/goal"` 字面量与 **`mid(6)` 长度耦合**改引单源（`6` 由 `goal().size()+1` 现算，命令名一改不再静默错位）；③ `AgentLoop` 新增 `commandNotice` 信号与 `/help` 早退分支；④ `ChatSessionPage` 把 `goalNotice` 的 lambda 体抽成 `showLocalNotice`，两个信号共用同一槽；⑤ i18n 两支 `.ts` 成对刷 + 补译文；⑥ 新建 `tests/tst_slashcommands.cpp`。
- **为何渲染函数放纯头而非宿主（优于初版规划）:** `QCoreApplication::translate` 在**无 QCoreApplication 实例**时直接返回源文，而测试 exe 恰好不建 app 实例（`tst_worktree.cpp:686` 是条件创建先例）——于是同一份渲染代码在 ctest 里恒出中文源文、可逐条断言。初版规划把渲染放宿主 `tr()`，代价是「说明文本进不了 ctest」，抽头后该缺口消失。命令名本身走 `QStringLiteral` 不翻译（用户要照着敲，译了就教人敲一个不存在的命令）。
- **槽共享（不复制 running/idle）:** `showLocalNotice` 是 `goalNotice` 原 lambda 体逐字搬入，零行为变更；两个 `connect` 指向同一个具名槽。守的是 `isRunning()` 两形态判据（false=零模型回显形先 `deleteLater` 移除「处理中…」占位、**禁 finishStreaming**；true=终局回显形不碰真回复气泡）——复制一份即埋下占位泡悬空 / 回复发双份的静默分叉。`ChatSessionPage.h` 里本已有 `showNotice`（FluInfoBarMgr 浮动横幅），新方法刻意异名 `showLocalNotice` 防混用。
- **零 token 是本品的主要收益:** `/help` 走本地回显，不进 `m_messages`、不入 `history.json`、不发请求。对照实现成「发给模型解释命令」，则清单文本按 CJK 折算每轮重发——与第十三节 web_fetch 卸载同一思路。
- **i18n 闭环（本批唯一的静默点）:** 漏译**不报错**，运行时回退中文源，英文环境下只会看到 `/help` 蹦中文。实测链：`scripts/update-i18n.ps1` 成对刷 → 两支 `.ts` 各 **391→398** message（7 new）、补译文后 `unfinished=0`、`filled=398` 两侧对称；`.ts` 编码实测为 UTF-8 无 BOM + 纯 LF，写回只做文本替换未动格式（AGENTS.md 登记过重排格式会把少量改动放大成上千行 diff 并毁掉 lupdate 基线）。diff 里的 `line="+290"→"+296"` 类变动是 lupdate 随 `AgentLoop.cpp` 加码正常刷新 location，非污染。
- **一条取证方法教训（值得单列）:** 先用「`UTF8.GetString(qm 字节)` 再 `Contains`」验证译文是否进包，结果 `Available commands` 命中、`Clear the goal` 未命中——**这是假阴性**：`.qm` 以压缩形式存字符串，字节不连续即搜不到，与译文有无无关。正解是 `lconvert build/lite-harness_en_US.qm -o out.xml` 转回 XML 再核，实测 7 条 SlashCommands 译文全部在位、`type` 为空（无 unfinished）。另以 `.qm` mtime 10:28:51/52 晚于 `.ts` 10:26:09 佐证 lrelease 确实重跑。与「PowerShell 管道验 UTF-8 会污染」同族：**取证方法本身会造假信号，方法不当时全绿证据也可能是假的**。
- **两个环境坑（均为复现既有登记）:** ① `update-i18n.ps1` 直接 `&` 调用被执行策略拦下（未数字签名），正解 `powershell -NoProfile -ExecutionPolicy Bypass -File`；② 新增 `tests/tst_slashcommands.cpp` 后 GLOB 未自动重评，链接报 `LNK2019: tst_slashcommands`，须先 `cmake -S . -B build` 重新 configure——与第十三节 `tst_weboffload` 撞的是同一个坑（第二次踩，说明「新增测试文件先 configure」值得进 AGENTS.md 正文，本轮先落台账）。
- **当轮实测（勿沿用历史值）:** 测试目标编译 `BUILD_EXIT=0`；`ctest --test-dir build -C Release --output-on-failure` → `1/1 Test #1: lite-harness-tests ... Passed 5.18 sec`、`100% tests passed, 0 tests failed out of 1`、`CTEST_EXIT=0`；直跑 exe `EXE_EXIT=0`、`pass=3555 fail=0 skip=1`（上一登记 3509，本批 +46 自洽），逐套件 `slashcommands 46/0`、`weboffload 37/0`、`agentsize 15/0`。三口径互校 **51/51/51**（`runSuite` 调用行 51、`kSuiteFloors` 表项 51、`tests/tst_*.cpp` 文件 51），表项求和 **2539**（上一登记 2493，+46）。
- **主程序全量构建:** `cmake --build build --config Release`（未加 `--target`，守 AGENTS.md 硬规矩）本轮**一次收敛** `MAIN_EXIT=0`，`error C`/`LNK`/`fatal` 计数 **0**、`warning C` 计数 **0**；`build/bin/lite-harness.exe` mtime 10:30:27（36,076,032 字节）、`build/tests/lite-harness-tests.exe` mtime 10:27:11 均已更新到本轮（非旧产物，判据见 AGENTS.md「后台构建的终局结果可能不投递」条）。
- **文档口径:** `AGENTS.md`「覆盖现状」五十→**五十一个套件**、三口径 50/50/50→51/51/51；因棘轮余量仅 73 字符，本批未追加而是**把第十三、九节已有的 weboffload/webrules 逐条明细从正文去重搬回台账**，改后体量 **122865** 字符 < 棘轮 `kAgentsSizeRatchet=123000`（余 135，较上轮 122927 净减 62），`tst_agentsize` 改后重跑仍 `15/0`。CI `LITE_TEST_MIN_PASS` **3158→3199**（当轮带夹具实跑 3555×0.9，同批写注释）。
- **本批未发布:** 未 bump `project VERSION`（保持 18.6）、未打 tag、未 cpack。真机冒烟（起 GUI 敲 `/help` 看中英两形态气泡）未做，属已知边界，由 46 条断言 + `lconvert` 取证覆盖。


## 十五、斜杠命令 /version 批（本机实测，2026-12-02，非发布物）

- **动机:** 用户要求「提供 /version 命令获取当前软件版本」。承接第十四节的命令单源与本地回显通道，本批是该机制的第二个消费者。
- **改动面:** ① `SlashCommands.h` 新增 `version()` 命令名、`renderVersion(const QString &appVersion)` 渲染函数，并在 `renderHelp()` 清单里追加一行（清单行数 6→7）；② `AgentLoop.cpp` 在 `/help` 分支之后、`m_goal.parseInput` 之前加 `/version` 早退分支，版本串取 `QCoreApplication::applicationVersion()`；③ 新增 `#include <QCoreApplication>`；④ i18n 两支 `.ts` 成对刷 + 补译文；⑤ `tests/tst_slashcommands.cpp` 扩 13 条断言（46→59）。
- **关键架构判据（本批最要紧的一条）:** `renderVersion` **收宿主传入的版本串参数，不在纯头里直接取 `LITE_VERSION` 宏**。实测根因：该宏只注入主目标（`CMakeLists.txt:106` `target_compile_definitions(${TGT} PRIVATE LITE_VERSION=...)`），而 `lite-harness-tests` 只拿到 `LITE_NO_FLU_LOG`（L190）与 `LITE_REPO_ROOT`（L196）——纯头一旦引用该宏，测试目标直接编译不过。传参形态两头都赢：宿主仍走版本号单源（CMake `project VERSION` → `LITE_VERSION` → `App.cpp:103 setApplicationVersion` → 本函数，零硬编码，与设置页 `SettingsPage.cpp:750`、侧栏页脚 `SessionSidebar.cpp:468` 同一个运行时值），渲染逻辑又能在 ctest 里用构造串逐条断言。该红线已钉进断言（剥注释后判 `!headerCode.contains("LITE_VERSION")`），防后来者「顺手改成取宏」。
- **空版本兜底:** `applicationVersion()` 未设时返回空串，直接渲染会得到 `lite-harness `（带尾空格的空值）——而 `/version` 正是用户唯一想看版本的入口，静默空值比报错更糟。故空串回退 `translate("未知")`，并钉两条断言（不以空格结尾、与真值形态不等）。
- **i18n 实测与一条 lupdate 启发式复现:** `scripts/update-i18n.ps1` 成对刷 → 两支 `.ts` 各 **398→401** message（3 new）。复现了 AGENTS.md 登记的坑：`lite-harness %1` 被 same-text 启发式**自动填了译文却仍标 `type="unfinished"`**；对齐既有先例（`SessionSidebar` 同名串在 `.ts` 内是 `<translation>lite-harness %1</translation>` 无 unfinished，即「品牌专名保留 tr 包裹、译文=源文恒等登记」口径）手工去掉该标记。补译：`显示当前版本`→`Show the current version`、`未知`→`unknown`、`lite-harness %1` 保持源文。终态两支各 `message=401 unfinished=0`。
- **译文是否真进包的取证（沿用第十四节纠正后的方法）:** 用 `lconvert build/lite-harness_en_US.qm -o out.xml` 转回 XML 核对，实测 SlashCommands context 内 **10 条译文全部 `type=[]`（无 unfinished）**，含本批新增三条。再次印证「`UTF8.GetString` 搜 qm 字节」会因压缩存储造假阴性，不可用作判据。`lite-harness_en_US.qm` mtime 10:51:24、52,829 字节，晚于 `.ts` 改动时刻。
- **门禁联动（本批与第十四节的差异）:** 本批**不新增套件**，只扩既有 `tst_slashcommands` 的断言数，故三口径仍 **51/51/51**（`runSuite` 调用行 51、`kSuiteFloors` 表项 51、`tests/tst_*.cpp` 文件 51），无需动套件计数；但 `kSuiteFloors` 的 `slashcommands` 下界 **46→59**、`floor_sum` **2539→2552**、CI `LITE_TEST_MIN_PASS` **3199→3211**（当轮实跑 3568×0.9）三处必须同步。
- **当轮实测（勿沿用历史值）:** 测试目标编译 `BUILD_EXIT=0`；直跑 exe `EXE_EXIT=0`、`pass=3568 fail=0 skip=1`（上一登记 3555，本批 +13 自洽），逐套件 `slashcommands 59/0`、`agentsize 15/0`。主程序全量构建（未加 `--target`）`MAIN_EXIT=0`，`error C`/`LNK`/`fatal` 与 `warning C` 计数 **0**。
- **文档口径:** `AGENTS.md`「覆盖现状」里 `tst_slashcommands` 条数 46→59 并补两条判据短语（版本串由宿主传入不碰宏 / 空版本兜底）；改后体量 **122887** 字符 < 棘轮 `kAgentsSizeRatchet=123000`（余 113），改后重跑 `tst_agentsize` 仍 `15/0`。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。真机冒烟（起 GUI 分别在中英文下敲 `/version` 看气泡）未做，属已知边界，由 59 条断言 + `lconvert` 取证覆盖。


## 十六、/help 清单换行修复批（本机实测，2026-12-02，非发布物）

- **动机:** 用户实测反馈「输入 /help 后输出没有换行，肉眼无法很好区分」。上一批已把真机冒烟列为边界，本批正是那条边界暴露出来的缺陷——**ctest 全绿也拦不住它**，因为纯头产出的串一直是对的。
- **根因（在渲染层，不在纯头）:** `renderHelp()` 确实 `lines.join(QLatin1Char('\n'))`，但 `MessageBubbleWidget::setContent` 对 Assistant 角色无条件 `m_content->setMarkdown(content)`（原 L268-273，User 支路才 `setPlainText`）。而 `showLocalNotice` 用的正是 `Role::Assistant`。CommonMark 把**单个 `\n` 判为软换行、渲染时折叠成空格**，七行清单于是挤成一段。
- **为什么不能改纯头:** `'\n'` 本身没错，错的是「把程序生成的分行文本喂给 Markdown 解析器」。若为迁就解析器去改成 `"  \n"`（硬换行）或 `"\n\n"`（段落距），等于让内容层替渲染层背锅，且 `renderHelp` 的行数门禁断言（`split('\n').size()==7`）语义会被破坏。**同类缺陷的通用教训：内容与呈现冲突时，先确认哪一层说了假话。**
- **改动面:** ① `MessageBubbleWidget.h/.cpp`：`setContent(const QString&, bool asMarkdown = true)`，分流条件改 `if (m_role == User || !asMarkdown)`；② `ChatSessionPage.h/.cpp`：`addMessage` 加同名默认参并透传；③ `showLocalNotice` 传 `false`。默认 `true` 使既有十余个 `addMessage` 调用点零改动。
- **刻意没有一刀切（本批最容易改错处）:** `ChatSessionPage.cpp:347` 的 `addMessage(Assistant, tr("*Error:* %1").arg(err))` 要的就是 markdown 加粗，若把 Assistant 全降纯文本，用户会看到字面星号。故只改 `showLocalNotice` 一条通道，并钉一条**否定式**断言（按行相邻判、容忍折行）守它不被顺手改。真机反向取证：错误气泡读回是 `Error: Connection refused`、星号已消失 → markdown 支路仍在。
- **同源危害（不止换行）:** `/goal` 回显原样带上用户写的目标条件，走 markdown 会把其中的 `*` `_` `` ` `` 当强调语法静默改写——用户看到的不是自己写的那句话。裸 `/goal` 的 `GoalManager::status()` 四行形态同受此惠。
- **测试:** `tst_slashcommands` 新增 `testNoticeRendersAsPlainText()`（+7 条，59→66）。渲染层行为无法直测（测试目标只链 `Qt6::Core`、无 moc、起不了 QWidget），沿用本仓既有「读源码剥注释后断言」口径（`tst_bubbleledger` / `tst_weboffload` 同型先例）。文件头注释同步「钉三件事」→「钉四件事」。
- **当轮实测:** 测试目标 `BUILD_EXIT=0`；直跑 exe `EXE_EXIT=0`、`pass=3575 fail=0 skip=1`（上一登记 3568，+7 自洽），逐套件 `slashcommands 66/0`、`bubbleledger 21/0`、`agentsize 15/0`；`ctest --test-dir build` `CTEST_EXIT=0`、`1/1 Test #1 Passed`、`100% tests passed`。主程序全量构建（未加 `--target`）`MAIN_EXIT=0`。
- **告警口径（本批与上一批数字不同，须分开读）:** `warning C` 计数 **33**，但逐条归类后 **`src/` 内 0 条**，33 条全在 `3rdparty/FluentUI/{FluPPUtils,FluStyleSheetUtils,FluThemeButton,FluVNavigationIconTextItem}.h`（C4100 未引用参数 / C4505 未引用内部函数）。成因：本批改了 `MessageBubbleWidget.h` 与 `ChatSessionPage.h` 两个被大量 TU 包含的头，触发重编才把这些**既有**第三方告警重新吐了一遍——不是本批引入。上一批登记「0 告警」是增量构建没重编那些 TU 的结果。**教训：告警计数只在同等重编范围下可比，改公共头后必须按「我方目录」过滤再报。**
- **真机复验（本批唯一验收点，上一批列为边界、这次补上）:** 起 `build/bin` 实例（`Process.Start` + `UseShellExecute=$false` + Qt bin 入 PATH，pid 10448），按 Y 序 dump 消息列并用 `<NL>` 显式化换行：`/help` → `NEWLINES=6 / LINES_TOTAL=7` 七行各自成行；裸 `/goal` → `NEWLINES=3 / LINES_TOTAL=4`；`/goal clear` → 单行。关窗走 `WindowPattern.Close()`（`CLOSED_CLEAN`），宿主实例全程未受影响（按 PID 操作，未按名杀）。
- **UIA 取证口径（本批踩实并纠正上一批误判）:** Qt 把气泡正文放在 **TextPattern**，`Current.Name` 恒空、`ValuePattern.Current.Value` 亦空。上一批据此判「消息区没渲染」是**错的**——按 Name 过滤的 walk 必然漏。正解：`$e.GetCurrentPattern(TextPattern).DocumentRange.GetText(-1)`。另：发送键须按名匹配（真键在 `(1032,914,30,30)`），按几何找会命中相邻图标键；`/` 的 VK 是 `VK_OEM_2 0xBF` 不是 `0x2F`（小键盘除号）。
- **一条被推翻的旧证据（重要）:** 上一批用「当轮日志 `size=0` ⇒ 无模型请求」作零 token 证据，**无效**——`FluLogUtils` 底层是 QFile，**关闭才 flush**（本文件「日志单源」条早已明写「缺它丢末段」，是我没套用）。进程在跑时读到 0 字节是缓冲假象；关窗后同一文件涨到 710/1271 字节。改用**内容判据**后结论仍成立但依据换了：只跑 `/help` `/version` 的那份日志里只有 i18n 装载与动画/导航告警、**零请求行**。
- **顺带查清的一条口径纠正:** `/goal <条件>` **不是**本地回显零模型调用——`AgentLoop.cpp:344-350` 的 `case Kind::Set` 是 `break` 而非 `return`，它把消息本体换成条件继续真实回合（日志实证 `[hook] UserPromptSubmit` + `[compact] prepare 入口 conv=12`）。只有 `Status` / `Cleared` / `Error` 三形早退回显。此前把「/goal 零模型调用」当通用结论是**以偏概全**，已在「测试」相关表述中收敛口径。
- **冒烟副作用（均不污染仓库）:** 那次 `/goal <条件>` 真实回合在 `build/config/.lite-harness/sessions` 下新建了一个会话目录（11→12 个），`build/` 整体被 `.gitignore:366` 忽略、`git check-ignore` 实证不入库；测试目标已 `/goal clear` 清掉，无残留 active goal。
- **i18n:** 本批**零新增 `tr()` 串**（`git diff` 过滤 `tr(|translate(` 命中 0），两支 `.ts` 维持 `message=401 / unfinished=0`，未跑 `update-i18n.ps1`——无源文可变即不成对刷，避免制造空 diff。
- **门禁联动:** 本批不新增套件（三口径仍 **51/51/51**），但断言数变了，同步三处——`kSuiteFloors` 的 `slashcommands` **59→66**、表项求和 **2552→2559**、CI `LITE_TEST_MIN_PASS` **3211→3217**（当轮实跑 3575×0.9）。
- **文档口径:** `AGENTS.md`「覆盖现状」条数 59→66 并加一条判据短语「回显走纯文本渲染」；改后体量 **122898** 字符 < 棘轮 `kAgentsSizeRatchet=123000`（余 102），改后重跑 `tst_agentsize` 仍 `15/0`。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。


## 十七、/compact 主动压缩命令批（本机实测，2026-12-02，非发布物）

- **动机:** 用户要求「提供命令 /compact 压缩上下文」。这是本会话「缩减 token 消耗」主线里收益最大的一项——压缩一次，后续每一轮重发的历史都变短。
- **与前两批斜杠命令的本质区别（必须写清，否则口径会被误读）:** `/help`、`/version` 是零模型调用的纯本地回显；**`/compact` 不是**——它必须调一次模型做摘要（`compactHistoryAsync` → `summarizeHistoryAsync`）。它是「花一次摘要换掉后续每轮重发」的净省，不是免费。故 `/help` 清单里把这件事写进说明（`立即压缩当前上下文（会调用一次模型做摘要）`），并钉一条断言绑住「模型」「摘要」两个词——用户若以为三条命令一样免费，会在长会话里反复敲它反而多烧。
- **改动面:** ① `SlashCommands.h` 加 `compact()` 命令名 + `renderHelp()` 追加一行（清单 7→8 行）；② `AgentLoop.h` 声明 `compactNow(focus)`；③ `AgentLoopRequest.cpp` 实现（紧邻 `applyCompressedConversation`，与其余压缩路径同文件）；④ `AgentLoop.cpp` 在 `run()` 加早退分支；⑤ i18n 两支 `.ts` 成对刷 + 补译；⑥ 测试 +13 条。
- **复用而非再造:** 直接调既有引擎口 `CompactManager::compactHistoryAsync`。仓里已有 `compact` 工具（模型侧）与批尾替换路径，再造一套压缩会漂移出第二套阈值/顺序。
- **三条设计硬约束（逐条钉断言）:**
  1. **不得续跑回合。** 批尾那条路径压缩完必须 `startChatRequest` 把本轮跑完（那是模型自己调的工具、回合未结束）；用户敲 `/compact` 时回合早已结束，续跑等于凭空多烧一整轮——正好背离本命令省 token 的目的。钉成否定式断言 `!compactBody.contains("startChatRequest")`。
  2. **空历史必须本地短路。** 实测 `compactHistoryAsync` **没有** `reactiveCompactAsync` 那样的空 conversation 短路（后者头注释明写「空 conversation 短路零请求」，前者没有），空历史直接调会白烧一次摘要、还把会话替换成一条无信息量摘要——越压越亏。故加 `m_messages.size() <= 1` 卫兵，只回显不发请求。
  3. **回显必须早于 `setRunning(true)`。** 页面发送链 `startConversation:1005` 会先建「处理中…」占位泡，而 `showLocalNotice` 摘泡判据是 `!isRunning() && m_currentBubble`（s17 Gate2 MAJOR-A）；顺序反了占位泡不会被摘，而本路径又无人 `finishStreaming`（收口散在 `:343/:525/:809/:827` 四处，无一覆盖本路径）→ 界面永久悬在转圈。钉成「两 indexOf 比先后」的顺序断言。
  4. 在途句柄挂 `m_sideRequest`（与召回/prepare/反应式同槽，§6-9 并发论证成立）：用户按停止 → cancel → done 永久静默 → 历史不被替换，取消语义白捡。
- **真机暴露并修复的一个真实缺陷（本批最有价值的一处）:** 首版锚点取 `focus.isEmpty() ? m_activeRequest : focus`，真机冷启动跑完读 `history.json` 发现摘要里 **`Current user request:` 整段是空的**。根因：`m_activeRequest` 赋值在 `AgentLoop.cpp:388`，位置**晚于**本命令的早退分支，故只有「刚跑完一轮就敲」才有值；重启/切进旧会话后敲必为空。而该字段正是压缩后续跑的锚点，空着等于把「我在忙什么」丢掉。修为三级回落：焦点参数 → `m_activeRequest` → **历史末条 user 消息**（取 `MessageContent::displayTextOf` 而非 `textOf`，后者带 `[image]` 结构标记、是喂评估器的，不该出现在用户可见摘要里；两式分工见 `MessageContent.h:186`）。这条也钉了断言——前两级看起来「也还行」，只有换会话/重启才暴露。
- **真机复验（本批全部三条路径都跑到）:** 起 `build/bin` 实例（`Process.Start` + `UseShellExecute=$false` + Qt bin 入 PATH）。① 空历史会话敲 `/compact` → 只回显「当前会话还没有可压缩的历史。」、零请求；② 冷启动切进有历史会话（`f03738a6`，16887 字节）敲 `/compact` → 回显「正在压缩上下文…」→ 独立气泡落「已压缩」卡含 `Transcript:` 路径与前后 ≈tokens，`history.json` 整段替换为**单条** `[Compacted]` 摘要、`Full transcript:` 行在、**`ANCHOR=[3090 24g 价格都12000了]` 非空**（即第③级回落生效，冷启动下只可能来自它）；③ 关窗 `WindowPattern.Close()` → `CLOSED_CLEAN`，状态灯回「空闲」无卡死。宿主实例全程未受影响（按 PID 操作，未按名杀）。
- **两处自我纠正（取证口径）:** ① 首验时 `has_Transcript=False` 是**假阴性**——模板写的是小写 `Full transcript:`（`CompactManager.cpp:687`），我按大写 `Transcript` 搜；改小写重测为 True。② 首验锚点为空用的是**改 fallback 之前的旧二进制**，重编后才验对。教训：改完必须确认 exe 时间戳晚于改动，否则验的是旧行为。
- **i18n:** `scripts/update-i18n.ps1` 成对刷 → 两支 `.ts` 各 **401→405**（4 new）。补译：`当前会话还没有可压缩的历史。`→`There is no compactable history in this session yet.`、`正在压缩上下文…`→`Compacting the context…`、`主动压缩（/compact）`→`Manual compaction (/compact)`、`立即压缩当前上下文（会调用一次模型做摘要）`→`Compact the current context now (costs one model call to summarize)`。终态两支各 `message=405 unfinished=0`。
- **当轮实测:** 测试目标与主程序全量构建（未加 `--target`）均 `EXIT=0`；直跑 exe `EXE_EXIT=0`、`pass=3588 fail=0 skip=1`（上一登记 3575，+13 自洽），`slashcommands 79/0`；`ctest --test-dir build` `CTEST_EXIT=0`、`1/1 Test #1 Passed`、`100% tests passed`。告警：本轮增量重编范围小，`warning C` 总计 **0**（含 `src/` 0）——**注意该数字与上一批的 33 不可直接比**，上一批改公共头触发大范围重编才把 3rdparty 既有告警吐出来，见台账第十六节告警口径条。
- **门禁联动:** 不新增套件（三口径仍 **51/51/51**），同步三处——`kSuiteFloors` 的 `slashcommands` **66→79**、表项求和 **2559→2572**、CI `LITE_TEST_MIN_PASS` **3217→3229**（当轮实跑 3588×0.9）。
- **文档口径:** `AGENTS.md`「覆盖现状」条数 66→79 并加判据短语「/compact 不续跑回合」，改后体量 **122915** 字符 < 棘轮 123000（余 85），改后重跑 `tst_agentsize` 仍 `15/0`。`docs/doc.md` 冒烟清单补一条 `/compact` 场景。
- **一处欠账登记:** 清单里 `/help`、`/version` **没有**对应冒烟条目（那两批只落了代码与测试，未沉淀到 `docs/doc.md`）。本批只补 `/compact` 一条，另两条待后续批次一并回填，避免在本批里悄悄扩大改动面。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。（**该句已被第十八节推翻**——用户随后授权发布，本批连同前四批折叠进 `s18.7`。历史句原样保留，不改写。）


## 十八、s18.7 发布批（本机实测，2026-12-02，**已发布**）

- **授权:** 用户先问「有啥方式能缩减 token 消耗吗」，随后逐批落地（web_fetch 卸载 / `/help` / `/version` / 回显纯文本 / `/compact`），最后明确指令「发布版本 s18.7」→ 触发「发布」节五步全流程。**授权门禁在「发布」节首条**：批次攒再多都不构成授权，本轮是用户显式指令。
- **⚠ 同号不同物（本批最需要留档的一处）:** 用户指定的发布号 `s18.7` **与历史批次标签 `s18.7` 撞名**。后者见 `CMakeLists.txt` 旧注释与 `AGENTS.md`「历史上 s18.7/s18.8 即自造占位标签，勿再沿用」——那是从未发布的批次名（其改动已折叠进 `s18.6`）。本次的 `s18.7` 是**真发布号**：进了 `project VERSION` 并打了附注 tag。读到 `s18.7` 必须先分辨语境，判据是「有没有进 `project VERSION` 并被 tag」。已在 `CMakeLists.txt` 版本注释里就地写明这条辨析，不再只靠本台账。
- **① bump 与文档 grep 同步:** 行为改动只有 `CMakeLists.txt:31` 一行（`project VERSION 18.6→18.7`）；`LITE_VERSION` 宏与 `CPACK_PACKAGE_FILE_NAME` 均从 `${PROJECT_VERSION}` 派生，零处硬编码。**但「只改一行」只对行为成立**——全仓 `18.6` 命中 **105 处**，逐处分类后只改 **24 处「当前版本示例」**（README 5 / doc.md 6 / AGENTS.md 7 / `App.cpp` 1 / `SettingsPage.cpp` 1 / `tst_compacttranscript` 1 / `tst_litepaths` 3），**刻意保留 91 处「哪一批引入」的历史批次标注**（`s18.6 图片输入批`、`s18.6 服务商串家修复批`、CMakeLists 历史链、台账历史值）。**这批保留是红线**：把历史标注改成 18.7 等于伪造「这批是 18.7 引入的」，比文档过期更糟。做法用逐行定向脚本（按行号 + 纯 ASCII 模式 `18.6→18.7`），不用全文件正则——后者会连历史值一起吞。改完 `git grep "project VERSION 18\.6\|lite-harness-s18\.6-win64\|版本 s18\.6"` 零命中才算同步完。
- **状态标记翻转的边界:** `AGENTS.md` 有 4 处「本批未发布」，**只有 L168（覆盖现状）是当前批次状态、需翻转**成「上述批次已折叠进 s18.7 发布」；L26 是规则原文（讲未授权时该写什么）、L362/L375 是历史批次登记（后者明写「`project VERSION` 保持 18.3」），**三处都动不得**。改后体量 **122927** 字符 < 棘轮 123000（余 **73**，比上批 85 又窄），改后重跑 `tst_agentsize` 仍 `15/0`。
- **② 构建:** 全量 Release（未加 `--target`）。`BUILD_EXIT` 随被 120s 硬顶杀掉的 shell 一起丢了（AGENTS.md「后台构建终局结果可能不投递」条再现），改用**独立核验产物**定性：日志末行是 `lite-harness-tests.vcxproj -> ...exe`、两 exe 均重链到 13:57、`error C`/`LNK`/`error MSB`/`fatal` 全 **0**。告警 `warning C` 总计 **122**、**`warningC_in_src=0`**（全在 3rdparty FluentUI）。**注意 122 与本会话前几轮登记的 0 / 33 / 51+53 不可直接比**——本轮改了公共头 `SlashCommands.h`+`AgentLoop.h` 触发大范围重编才把 3rdparty 既有告警吐出来，见「告警计数只在同等重编范围下可比」条。
- **② 测试:** 直跑 exe `EXE_EXIT=0`、**`pass=3588 fail=0 skip=1`**（与上一登记逐字相同——本批零新增断言，只改夹具示例串）；`ctest --test-dir build` `CTEST_EXIT=0`、**`1/1 Test #1: lite-harness-tests Passed`**、`100% tests passed`（**看到这一行才算真跑**，项目根跑 ctest 会 `No tests were found!!!` 且退 0）。逐套件：`litepaths 29/0`、`compacttranscript 40/0`（**这两个正是被改了夹具串的套件，必须确认它们在新 exe 上仍全绿**——旧测试 exe 会让全绿变假证）、`agentsize 15/0`、`slashcommands 79/0`。
- **② 打包复测（本机现值，当轮实测；上面各组历史值原样保留、本块不复用其数字）:** `cpack --config build/CPackConfig.cmake -B build` `CPACK_EXIT=0` → **`build/lite-harness-s18.7-win64.zip`**（包名随版本单源自动变，未手改 `CPACK_PACKAGE_FILE_NAME`），**57,214,112 字节**，sha256 `6F139C9B62AF496F62CC95FAD166F900AC5628CE94F580CA1BA1FF6DF7B7A76D`；**75 条目（10 目录 + 65 文件）**，`bin/` **19 文件** + `plugins/` 16 文件（含 7 个子目录条目）+ `translations/` **30 文件**，`loose_elsewhere=0`（顶层除三目录外无散文件）。**打包前实盘盘点：磁盘只有 s17.9/s17.10/s17.13/s17.13.1/s18/s18.1/s18.2/s18.3/s18.5/s18.6 十份，无 s18.7 同名包**→ 本条登记过多次的同名包覆盖隐患本轮不成立、无需备份；**下轮仍须先盘点再打包**。
- **包内 exe 取证（两条独立判据都过）:** 包内 `bin/lite-harness.exe` **36,081,664 字节**、条目 mtime 2026-12-02 13:57:06、sha256 `FC2704D20A0425D6DB3E0742249D9DB972CAED456C50A20A97DA95D5500D9CE7` **与 `build/bin` 产物逐字相同（MATCH=True）**→ 包内确为本轮改动后的新二进制、不是旧 exe 重打。版本串按形态取证并用偏移判重（沿用 s18.2发布 定下的口径）：`build/bin` exe 与包内 exe 的 **UTF-16LE 形态 `s18.7` 各命中 1**、**旧 `s18.6` / `s18.5` 命中 0**、UTF-8 侧 `s18.7` **0**（`QStringLiteral` 只存 UTF-16，只搜 UTF-8 会假报「没写进去」）；`LE[s18]` 分类 `total=1 bare=0 dotted(s18.N)=1` → 无旧版独立 `s18` 残留。本轮 **UTF-16BE 命中 0**（前几轮那个「与 LE 只差 1 字节的假第二处」没出现）。
- **真 Debug 残留 = 0（一处已知假报）:** 严格口径（完整模块名/插件名以 `d` 结尾）命中 2 枚——`plugins/tls/qcertonlybackend.dll`、`plugins/tls/qschannelbackend.dll`。**这两枚是 Release 插件、名字天然以 `d` 结尾**，s18.5 那轮已登记同一坑，勿据此判残留。
- **③ 冒烟（自包含，本机实测）:** 解包到会话 `.temp/pkgcheck-s187`（`extract_s=2` 秒，顶层仅 `lite-harness-s18.7-win64/`），**从 PATH 剥掉 Qt bin**（只留 `C:\Windows\System32;C:\Windows`）后用 `[System.Diagnostics.Process]::Start` + `UseShellExecute=$false` 起包内 exe——**这一步是唯一能测出「打包链漏带运行时/插件」的手段**，常规 `build/bin` + Qt PATH 的冒烟永远测不出。实测：`ALIVE_AFTER_12S=True`、`TITLE=[lite-harness]`、`RESPONDING=True`；**首启自建存储根**：解包后 `config_dir_BEFORE=False` → 起进程后 `configDir_AFTER_launch=True`；**`config.json` 在退出阶段才落盘**：起后 `configFiles_AFTER=0` → `CloseMainWindow()` 后 `EXITED_WITHIN_20S=True / EXITCODE=0 / configFiles_AFTER_exit=1`。两条结论别混：存储根目录确由首启自建，但「首启即有配置文件」是否定答案。宿主实例（PID 12436，跑在 `Desktop/lite-harness-s18-win64/bin/`）全程未动——按 PID/路径操作，**从未把 `lite-harness` 放进 `Stop-Process -Name`**。
- **UIA 结构证据（第三次才取到，前两次败在脚本侧）:** 顶层 **`UIA_top_children=3`、三个 `ControlType.Group`（name 均空）**，与 s18.2发布/s18.3发布 两轮登记的「UIA 顶层 3 个 Group」同形。**正解是静态字段 `[System.Windows.Automation.Condition]::TrueCondition`**——另两种写法都失败且报错有误导性：`New-Object System.Windows.Automation.Condition` 报「找不到构造函数」（`Condition` 是抽象基类）、`New-Object ...TrueCondition` 与 `[...TrueCondition]::new` 报「找不到类型」（该类型只能经静态字段取，不是可实例化类型）。**这是脚本坑不是程序缺陷**，窗口起得来、标题对、`Responding=True`、优雅退出码 0 四项当时已覆盖「包内 exe 可用」这个冒烟目的。另：`FromHandle` 前须 `Refresh()`/等足 12s，否则拿不到主窗口句柄。
- **④ 提交与 tag:** `chore(release)` 提交写明版本 bump（**本轮是版本串唯一被允许进入提交信息的那一轮**，见「发布」节首条与「提交信息禁现版本号」条的关系）。tag 走 `git tag -a s18.7 --cleanup=verbatim -F <文件>`——**`###` 标题不配 `--cleanup=verbatim` 会被当注释整行剥掉**（s17.1 实证）。附注正文即 Release 简介单源：首行「本轮定位」→ `### 相对 s18.6 的变更` → `### 产物`，**无 H1**（脚本按 `^# [^#]` 判 H1，别用 `Contains('# ')`——`### ` 里含 `# `，会假报）。打完读回校验用**字符数**（中文 3 字节/字，比字节必「像被截」）。
- **tag 前置已满足:** 「tag 只在 main 已绿后打」——`619aee8` 那条 run `46819332406` 实测 `completed / success / 15m55s`。段数闸门无需放宽（`s18.7` 两段形，`tst_updaterules` 的 `compareVersions`/`isUpdateAvailable`/`shouldCleanResidue` 三处 s18.1 两段形断言已覆盖）。
- **i18n:** 本批**零新增 `tr()` 串**（`git diff` 过滤 `tr(|translate(` 命中 0），两支 `.ts` 未动、维持 `message=405 / unfinished=0`。
- **门禁:** 本批零新增断言、零新增套件，三口径维持 **51/51/51**、`kSuiteFloors` 求和 **2572**、CI `LITE_TEST_MIN_PASS` **3229** 均不改。
- **本批已发布:** bump `project VERSION` 18.6→18.7、附注 tag `s18.7` 已推、CI 末尾 `upload-release-action` 建 Release 并上传 zip。**推 tag 即公开发布、实质不可撤回**（补救只能删 tag + 手动清 GitHub 资产）。
- **发布后端到端复核（tag 流跑完后实测，非引用历史登记）:** tag 流 `46822306710` **`completed/success`**，逐步 success 覆盖 `5 build → 6 ctest → 7 CPack → 8 Read tag annotation → 9 New Release`；同提交的 main 验收流 `46822299306` 亦 `completed/success`（20m52s）。**注意时序**：推送后立刻查 `gh release view s18.7` 得到的是 `release not found`——上传在流水线末尾，**这不是失败**，隔约 26 分钟再查才出现 Release。若按「推完即查」的直觉判失败会误动补救（删 tag 重打），代价极大，故在此写明等待窗口。
- **Release 断言全过:** `name=[lite-harness s18.7]`、`isDraft=False`、`isPrerelease=False`、`publishedAt=2026-12-02T06:34:33Z`、资产 1 枚 `lite-harness-s18.7-win64.zip`。**附注单源端到端成立**：Release `body` 941 字符 vs tag 附注 942（差一个尾换行），`TrimEnd` 后**逐字相等**，且 `### 相对 s18.6 的变更` 与 `### 产物` 两个标题都在 body 里 → `--cleanup=verbatim` 在 CI 侧同样没被剥。取 body 仍走「落盘 + 原始字节严格 UTF-8 解码」，不经 PowerShell 管道（否则中文断言必假）。
- **CI 那份资产首次当轮复测（补上 `AGENTS.md` 打包条长期挂着的「本轮未复测」欠账，本机现值、当轮实测）:** `api_size=56,078,440 字节`、`state=uploaded`、`digest=sha256:74c8bce8824fc4a74d14a260593e7996c8ef15acb32bdcec940a59b677620142`；**条目数 69（10 目录 + 59 文件）**，`bin/` **18 文件** + `plugins/` 11 文件 + `translations/` **30 文件**、`loose_elsewhere=0`、顶层前缀 `lite-harness-s18.7-win64/`。**条目数与 s17.12 那次登记的 CI 值 69 逐形态相同**，字节数 55,858,237→56,078,440（+220,203）→ 再次印证「CI 侧条目数稳定（install-qt-action 钉住 Qt 内容），漂移只在字节数」。
- **本机 vs CI 的 6 枚差首次逐项闭合（集合差实测，非推测）:** 本机 75 − CI 69 = **6 枚，且 CI 是本机的严格子集**：`bin/dxil.dll` 1 枚（CI 侧 `dxil_present=0` 实测）+ `plugins/imageformats/` 的 `qicns`/`qtga`/`qtiff`/`qwbmp`/`qwebp` 5 枚（CI 侧 imageformats 实测仅 **4 枚**：`qgif`/`qico`/`qjpeg`/`qsvg`）。逐项对得上条目差 1+5=6，字节差 1,135,672 亦由这 6 枚构成。**结论沿用 s18.1 那轮的定性并被本批再证实：差异全在 windeployqt 从各自 Qt 安装带出的可选组件，与宿主译文无关**（宿主 `.qm` 本就内嵌 exe、不在 loose 文件里，两侧 `translations/` 均 30 枚零差）。
- **⚠ 由本批实测翻出的一条产品影响（比打包口径更要紧）:** 发布包（CI 那份）**不含 `qwebp`**，而本机包含。故 `MessageBubbleWidget` 的「解不出图 → 落一条 `[图片未能显示]` 可见痕」支路，**对真实安装用户是常态可达路径，不是理论兜底**——s18.6 图片批当时在本机形态下测不到它（本机有 qwebp 故不触发），此前该支路的证据只存在于开发态。后续要复现用户侧 WEBP 表现，须按 CI 形态（剥掉那 5 枚 imageformats）测，别拿本机包内布局当基准。
- **包内 exe 交叉核对（两侧独立取数，并纠正本块先前的一条假登记）:** CI 中央目录里 `bin/lite-harness.exe` 未压缩 **36,081,152 / 压缩 31,329,109**；本机包内同一枚 **36,081,664 / 31,329,394**——**两侧并不相同，未压缩差 512 字节、压缩差 285 字节**。同一提交 `12cc271` 在两套环境编出尺寸略异的二进制属正常（Qt 头/工具链版本漂移，历来如此），**不能当「CI 没构建本轮源码」的证据**；真正钉住「本机包内确是本轮产物」的是出包那轮取的 **包内 exe sha256 与 `build/bin` 逐字相同（`FC2704D2…0D9CE7` / MATCH=True）**，那条与本轮 CI 侧数据互不冲突。**⚠ 本块初稿此处写的是「CI 与本机未压缩 36,081,664 逐字相同」，是假登记**：我在发出测量命令的同一轮就把结论写了进去，而命令结果是下一轮才回来的，实值 `uncompressed_match=False`。教训与「先写结论后收数据」同型——**跨轮并行的命令，结论只能等结果落地再写**；台账里留假断言比留空更糟，因为下轮会拿它当既有事实引用。
- **取数方法与两处坑（本批实测）:** ① **不下载整包**——本机到 assets API 实测约 55KB/s（20s 只拉到 1,117,760 字节），56MB 整包必撞 120s 工具硬顶；正解是**显式 from-to Range 取尾部 256KB** 解析 EOCD + 中央目录（实测 `code=206`、`tail_len=262144`、`cd_size=8054`、`cd_offset=56070364`、`parsed_entries=69`）。后缀式 `bytes=-N` 仍会被 CDN 拒 501，沿用 s18.1 那轮结论。② **`HttpWebRequest` 走不通**：`Accept` 是受限标头（`Headers.Add('Accept',…)` 直接抛「必须使用适当的属性或方法修改」），且缺 `User-Agent` 时 GitHub API 回 **403**；正解改用 `curl.exe -L -r from-to -H "Accept: application/octet-stream" -H "User-Agent: …" -H "Authorization: token …"`。③ **`digest` 全量校验本批未做**：算整包 sha256 需下满 56MB（同①撞顶），故按既有口径取 API 权威值——自更新校验本就取 API digest、不依赖本地实算。


## 十九、/about 软件简介命令批（本机实测，2026-12-02，非发布物）

- **动机:** 用户要求「添加命令 /about 简单介绍下软件，类似关于」。
- **在斜杠命令族里的位置:** `/help` `/version` 是零模型调用的纯本地回显，`/about` 加入同一族（第三条）；`/compact` 仍是唯一要花一次模型的那条，清单里也继续把这件事写明。
- **改动面:** ① `SlashCommands.h` 加 `about()` 命令名 + `renderAbout(appVersion)` + `renderHelp()` 追加一行（清单 8→9 行）；② `AgentLoop.cpp` 在 `/version` 分支之后加早退分支（同 `commandNotice` → `showLocalNotice` 纯文本通道，零新增信号/槽）；③ i18n 两支 `.ts` 成对刷 + 补译；④ 测试 +18 条（79→97）。
- **三条设计取舍（逐条钉断言）:**
  1. **首行必须复用 `renderVersion(appVersion)`**，不另拼一遍「品牌名 + 版本号」——那等于在本头放进第二个版本串拼装点，改天 `renderVersion` 换形态（加平台、加构建号）`/about` 就静默分叉。钉成「首行 split 后逐字等于 `renderVersion` 同参输出」，空版本兜底形态另钉一条相等。附带一条 inline 自由函数的**定义顺序硬约束**：`renderAbout` 必须排在 `renderVersion` 之后（无两阶段查找），与 `UpdateRules.h` 的 `backupSuffix`/`planSwap` 同族坑。
  2. **不写具体 Qt 版本号**（如「Qt 6.9」）：那是继 `project VERSION` / `LITE_VERSION` 之后的第三个版本字面量，工具链一改即过期，与「版本号单源」同族。钉成否定式断言 `!about.contains("Qt 6")`。
  3. **文案与设置页「关于」卡分工不同，刻意不双写同句**：那张卡讲「轻量级 C++ harness 应用 / 动手学习项目」，本串讲「这是什么软件 + 形态 + 两条指路（`/help` 与设置页）」。写成同一句即一段文案的两个副本（改一处忘另一处），故各说各的——这是分工登记，不是漏改。
- **刻意不放仓库地址（本批唯一一处「看着该做却没做」）:** owner/repo 的单源是 `UpdateManager::repoSlug()`，而该 TU 链 `Qt6::Network`——纯头引不到；若为拼一行 URL 让 `AgentLoop.cpp` 去 include `UpdateManager.h`，等于让引擎为一个展示字符串依赖自更新模块，抄一份字面量又造出第二个真相源。取舍是不放，把完整介绍指回设置页。
- **清单插入位置本身就是断言面:** `/about` 插在 `/version` 之后、`/compact` 之前（同族回显聚在前段），这把 `/compact` 那行从 `value(3)` 挪到 `value(4)`。测试同步改下标，并另钉一条 `indexOf(about) < indexOf(compact)` 的**顺序**断言——只钉「清单里有没有这条命令」而不钉位置时，挪行会让那条按行取串的内容断言读错行而静默失真。
- **i18n:** `scripts/update-i18n.ps1` 本机跑不了——未签名脚本被执行策略拦（`UnauthorizedAccess`）。正解是把脚本内那两条 `lupdate` 命令**内联执行**（参数逐字照抄，尤其 `-ts` 必须成对带上两支，缺它会同批改掉源文件语言）。两支各 **405→410**（5 new），补译后两支 `message=410 unfinished=0`。补译：`显示软件简介`→`Show a short introduction to this app`、`Qt6 桌面 AI 编码代理 harness：…`→`A Qt6 desktop AI coding-agent harness: …`、`形态：C++17 + Qt6 + FluentUI，仅 Windows；…`→`Built with C++17, Qt6 and FluentUI; Windows only; …`、`输入 %1 查看可用命令。`→`Type %1 to list the available commands.`、`完整介绍见设置页「关于」。`→`See the About section in Settings for the full description.`。**zh 支必须译文=源文**（lupdate 只登记不代填，留 `type="unfinished"` 会让 `.qm` 里回落源文，看起来对但审计口径 `unfinished=0` 当场破）。
- **当轮实测:** 测试目标 `BUILD_EXIT=0`；带夹具直跑 `EXE_EXIT=0`、**`pass=3606 fail=0 skip=1`**（上一登记 3588，+18 自洽），无夹具 **`pass=2590 fail=0 skip=35`** 与 `kSuiteFloors` 全表求和逐条对上（51 项求和 2572→2590）；逐套件 `slashcommands 97/0`、`agentsize 15/0`；`ctest --test-dir build -C Release --output-on-failure` `CTEST_EXIT=0`、**`1/1 Test #1: lite-harness-tests Passed`**、`100% tests passed`。主程序全量构建（未加 `--target`）`MAIN_EXIT=0`，`error C`/`LNK1`/`fatal` 全 **0**，`warning C` 计数 **0**（本轮增量重编范围小，与第十六节 33、第十八节 122 那两组**不可直接比**，见「告警计数只在同等重编范围下可比」条）。
- **门禁联动:** 不新增套件（三口径仍 **51/51/51**），同步三处——`kSuiteFloors` 的 `slashcommands` **79→97**、表项求和 **2572→2590**、CI `LITE_TEST_MIN_PASS` **3229→3245**（当轮实跑 3606×0.9≈3245.4 取整）。
- **文档口径:** `AGENTS.md`「覆盖现状」条数 79→97 并加一条判据短语「about 复用版本行」，改后体量 **122966** 字符 < 棘轮 123000（余 **34**，比上一批登记的 73 又窄一半——**下批再往「覆盖现状」加长句，必须先往本台账搬内容**，否则 `tst_agentsize` 棘轮当场红），改后重跑 `tst_agentsize` 仍 `15/0`。`docs/doc.md` 冒烟清单补一条 `/about`，并顺带回填第十七节登记的两条欠账（`/help`、`/version` 此前无冒烟条目），三条零模型回显合并成一个场景条目，内含「`/about` 首行与 `/version` 输出逐字相同」「`/helpfoo`、`/aboutx` 不命中」两条判据。
- **一处踩坑（命令口径）:** 把 ctest 写成 `cmake --test-dir build -C Release --output-on-failure` 会报 `CMake Error: Unknown argument --output-on-failure`——该参数属 `ctest.exe` 不属 `cmake`。AGENTS「构建」节「`ctest.exe`/`cpack.exe` 就在同目录」说的就是这件事：正解 `& '.../CMake/bin/ctest.exe' --test-dir build -C Release --output-on-failure`。表象是 `CTEST_EXIT=1` 而测试日志里没有任何 FAIL，极易误判成本批改动弄坏了测试。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。


## 二十、回显后滚动条不动修复批（本机实测，2026-12-02，非发布物）

- **报告来源:** 用户真机使用 `/about` 后报「执行命令后，输出文本后滚动条并没有滚动」，并明确「确实没有滚动到底部」。**这是既有缺陷，不是 /about 引入的**——`/help` `/version` `/goal` 回显同一条链，同样中招；只是 /about 那段是首行品牌 + 三行正文 + 两行指路的长气泡，缺口最大才被发现。前几批的斜杠命令真机复验只验了「换行有没有被 markdown 吃掉」，没验滚动落点，所以漏到今天。
- **根因（读码 + 既有注释自证，未起实例）:** `ChatSessionPage::showLocalNotice` → `addMessage` → `scrollToBottom()` → `doScrollToBottom()` 做两件事：同栈 `bar->setValue(bar->maximum())`，再挂 `m_settleTimer`（singleShot 0）补一拍。**两拍都早于 range 真正变大**：新气泡 `addWidget` 那一刻是 hidden（`QLayout::addChildWidget` 的 needShow 要等事件循环），对布局 min 贡献 0；而它的高度还要等自己被 show → `resizeEvent`（宽度变）→ `MessageBubbleWidget::updateSize()` → `view->setFixedSize()` → LayoutRequest → `QScrollAreaPrivate::updateScrollBars()` 才写进 range。更糟的是 `setContent` 里先排的那次 `scheduleSizeUpdate()` 跑到时气泡仍是 hidden，`updateSize()` 的 Assistant 支路 `if (!view || view->isHidden()) continue;` 整段跳过、什么都没测——于是补一拍读到的仍是旧 maximum。`doScrollToBottom` 的头注释其实早写了「一次性插卡无后续补滚」，当时判定为可接受，是因为只想着流式路径（每帧 delta 都 `requestScrollToBottom`，缺口被后续帧掩盖）；**一次性回显没有下一帧**，缺口就永久留在屏幕上。
- **修法（不猜拍数，改听 range 自己落地）:** 构造期给垂直滚动条加 `QScrollBar::rangeChanged` 接线，range 一变就把视野贴到新 maximum。刻意**不调 `activate()`**——range 已是新值，写一次值即可，否则每次 range 变化都跑一遍全列布局 pass，与 30ms 合并窗口的节流意图正面冲突。
- **判据抽纯头（`ScrollSettle::shouldSettleToBottom`）:** 三门——回放期抑制（`m_replaying`，由 `replayHistory` 尾部单次结算）、用户上翻不拽回（`m_userScrolledAway`）、`value < maximum` 才滚（range 收缩时交给 Qt 自己钳 value）。`ChatSessionPage` 的槽直调它，判据与真代码绑定。
- **本批最容易改错的一处（钉成断言）:** 补滚门**绝不能用 `isScrolledAway`**。range 变大那一刻，旧 value 相对新 maximum 必然「离底」，拿近底判据当门会把程序自己造成的位移误读成用户上翻 → 永不补滚 + 凭空冒出回底钮，**与本报的 bug 同形且更难查**。钉成一条对照断言：同一组入参下 `isScrolledAway(0,100,80)==true` 而 `shouldSettleToBottom(false,false,0,100)==true`，两者相反才是各自语义正确的证据。
- **接线也钉（读源码，tst_slashcommands ④ 组同型）:** 纯头判据全绿拦不住「有人把 connect 删了」——那只有真机看得见。故另钉四条：`rangeChanged` 在位、槽走纯头门、`m_programmaticScroll = true` 必在 `bar->setValue(maximum)` **之前**（顺序断言，屏蔽本行写值触发的 valueChanged）、槽体内**不得**出现 `activate()`（否定式）。
- **改动面:** `src/ScrollSettle.h` +1 纯函数；`src/ChatSessionPage.cpp` 构造期 +1 connect；`tests/tst_scrollsettle.cpp` +9 条（32→41）；`tests/tst_slashcommands.cpp` +4 条（97→101）；文档三处。
- **当轮实测:** 测试目标与主程序全量构建（未加 `--target`）均 `EXIT=0`，`error C`/`LNK1`/`fatal` 全 0；带夹具 `pass=3619 fail=0 skip=1`（上一登记 3606，+13 自洽），无夹具 `pass=2603 fail=0 skip=35` 与 `kSuiteFloors` 全表求和逐条对上（2590+9+4=2603）；逐套件 `scrollsettle 41/0`、`slashcommands 101/0`、`agentsize 15/0`；`ctest --test-dir build -C Release --output-on-failure` `CTEST_EXIT=0`、`1/1 Test #1: lite-harness-tests Passed`、`100% tests passed`。
- **门禁联动:** 不新增套件（三口径仍 51/51/51），同步三处——`kSuiteFloors` 的 `scrollsettle` **32→41**、`slashcommands` **97→101**、表项求和 **2590→2603**、CI `LITE_TEST_MIN_PASS` **3245→3257**（当轮实跑 3619×0.9≈3257.1）。
- **文档口径:** `AGENTS.md` 覆盖现状 97→101 并加判据短语「range 落地补滚接线」、`ScrollSettle.h` 条目 32→41，改后体量 **122982** 字符 < 棘轮 123000（余 **18**，比上批 34 又窄一半——**下批往 AGENTS.md 加任何东西前必须先往本台账搬内容**），改后重跑 `tst_agentsize` 仍 `15/0`。`docs/doc.md`：`ScrollSettle.h` 行补 `shouldSettleToBottom` 与「刻意不吃 isScrolledAway」的理由；斜杠命令冒烟条目追加滚动落点判据（含「凭空冒出回底钮」这一回归形态，以及「用户上翻回看时敲命令不被拽回」的反向验证）。
- **取证口径（两次改写，逐次留痕，别只读最后一句）:** ① 本批最初按「起实例 + UIA 读滚动条真值」取证，脚本写好未跑完即被用户叫停（「不要跑实例了，已经确定问题了」），当时把口径降为「依据读码 + `doScrollToBottom` 既有注释自证 + 纯头/接线断言，**非真机实测**」，并写明「别把本节当已冒烟引用」。② 用户随后在本机真机复验**通过**（回显后已贴底、无异常），①的那句限定即被推翻，按「结论被推翻就地改」改写为本条。**终态：根因与修复都有运行时证据，但运行时证据来自用户本机，不是本会话的脚本**——下轮引用时把这一层来源分清，别说成「本会话已冒烟」。③ 本会话那几次尝试确实没取到有效读数，坑逐条登记在下条；**别反过来读成「UIA 读不到滚动落点，所以只能靠代码推」**——读不到的只是滚动条数值，几何判据（气泡底 vs 视口下沿）是取得到读数的。
- **本会话 UIA 取滚动的六处脚本坑（真实成因都在脚本侧，非程序缺陷）:** ① **`bars=0`**——Qt 不把 `QScrollBar` 暴露成 UIA 节点，`FindAll(ScrollBar)` 恒空，滚动条 `RangeValue` 这条路取不到值，只能退到几何判据（用输入框 `Edit` 的 `Y` 当消息列视口下沿代理，比工作目录条更通用）。② **自定义函数取名 `R` 静默失效**——`r` 是 PowerShell 内置别名 `Invoke-History`，别名优先级**高于函数**，`R $rect` 被当历史调用、报「找不到 ID …的历史记录」，rect 全空；单字母函数名先查 `Get-Alias`。③ `New-Object SomeType(args)` **非法语法**（命令式调用不带括号参数），须 `New-Object SomeType -ArgumentList @(...)`。④ **PS 5.1 没有三元运算符**，`$x ? 'a' : 'b'` 直接解析失败（且 `$($x is $null)` 在字符串插值里同样炸），一律写 `if/else`。⑤ **全树逐个试 pattern 会撞 120s 硬顶**——`FindAll(TrueCondition)` 拿 148 节点再对每个试 4 个 pattern 的那版直接超时（进程却已起住，表象像「程序挂了」），正解是按 `PropertyCondition(ControlTypeProperty, ControlType::Text)` 过滤，只遍历 56 个 Text 节点。⑥ 气泡正文**在 `TextPattern` 不在 `Current.Name`**（台账第十六节已登记，本批复现）——按 Name 匹配文本必零命中，判「哪条是回显气泡」要 `DocumentRange.GetText(-1)`。另：`ScrollSettle.h` 头注释那句「守 Qt 时序的是会话 `.temp` 下的独立 Qt Widgets 探针」——本批那个探针**也没跑成**（MSVC 缺 `/Zc:__cplusplus`，`qcompilerdetection.h` 直接 `#error` 编译失败），未取到 Qt 侧时序数据。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。

## 二十一、AGENTS.md 测试节历史链逐字搬出（本机实测，2026-12-02，非发布物）

以下三段自 `AGENTS.md`「测试（tests/ + ctest）」与「构建」两节逐字搬出，**零改写**、历史值原样保留。
动因（当轮实测）：AGENTS.md 每轮注入且只取前 16000 码元（`AgentConst::kProjectInstructionsCharBudget`，
截断点在 `src/ProjectInstructions.h` 的 `text.left(budgetChars)`），搬运前实测 **122982 码元、投递率 13%**，
而搬出 ①② 共 **32193 码元几乎全在截断区之外**——既吃不到注入窗口，又占着体量把 `行数口径`、
`断言数口径` 的规则句、`StreamRate` 等当轮判据一路往窗外推。搬出后 `行数口径`（off 15315）与
`断言数口径`（off 15839）回到窗口内，`StreamRate`（off 16315）仍差 316 码元在窗外——初判「三者
同批回窗」被当轮实测推翻，已就地改口径，不留矛盾笔记。
顺带修一处括号失衡：原「**上述批次已折叠进 s18.7 发布**）；上一登记值…」那个 `）`，其配对的 `（`
正在本次搬出的历史链内部，剪链不剪它即留下孤儿右括号，已一并去掉。

- **搬出 ①（「覆盖现状」的「上一登记值」全链，21075 码元）:**
上一登记值「五十个套件」（s18.8 气泡账本批新增 `tst_bubbleledger`（21 条，零夹具恒跑，
  读 `src/MessageBubbleWidget.cpp` 剥注释后断言，守「视图分配绝不碰账本 / 取视图先于写账本 /
  置空视图必配清零账本」三条，即「AI 回复开头被吞几个字」的修复，逐条判据见
  `docs/agents-ledger.md` 第二节 s18.8 块）；s18.7 优化批新增 `tst_bashrunner`（39 条，零夹具恒跑，把
  `src/BashRunner.cpp` 一并加进测试目标 TU 清单，十一→十二）与 `tst_agentsize`（15 条，守
  AGENTS.md 注入窗口的锚点在窗 / 体量棘轮 / 台账不双写）两件；本机实测无夹具
  `pass=2152 fail=0 skip=35`、带夹具 `pass=3168 fail=0 skip=1`，CI `LITE_TEST_MIN_PASS`
  2302→2832（同批补回六个批次欠账的门禁余量）→**2851**（本批 +21 条按同口径 3168×0.9≈2851）；上一登记值「四十五个套件」系 s18.6 图片输入批新增 `tst_messagecontent` 与 `tst_imageattach` 两件（前者 60 条**全为零夹具恒跑组**，守 `src/MessageContent.h`：无附件必落回**纯串**的字节等价红线 / parts 组装保序与空文本段省略 / 非法附件名不进数组且全非法时退化纯串 / `textOf` 带 `[image]` 与 `displayTextOf` 不带标记的**两式分工** / `appendText` 拼接**不得丢图**这条否定式核心断言 / `imageCount` 同名去重与坏形态计 0 / `expandForWire` 的纯串与无图数组**零读盘快路径**、data URL 换装、`lh-attach://` 绝不外泄、缺文件与坏类型与越界写法三降级、同名只发一份、展开不改入参、经 QJsonDocument 往后的形态往返；后者 93 条**全为零夹具恒跑组**，守 `src/ImageAttach.h`：五类魔数正例 + 六类负例（RIFF 非 WEBP、PNG 截半、`GIF8` 主版本不全、魔数中间一位不同）/ MIME↔扩展名两向往返与 svg·tiff 拒收 / 内容哈希命名的确定性与形态 / **附件名形态守卫的 18 组负例**（`..`、分隔符、盘符、大写哈希段、非图扩展名、长度偏移、裸 scheme，每条同时断言 `urlFor` 不产出引用）/ 引用两向与外部 url·data url 反查落空 / 体量与张数闸门的 0·负数·闭区间上界·超限 1 字节 / data URL 逐字节还原且 base64 无换行；另给 `tst_compacttokens` 补 ⑦ 组图片定值成本 9 条 48→57，含「含带图消息时逐条求和仍成立」与「替换带图消息满足增量恒等式」两条承重不变量延伸；**落盘与读盘（QSaveFile、附件目录、删会话连带）在宿主侧、缩略图渲染与剪贴板取图长在 Qt6::Gui/Widgets 上，因而都进不了 ctest，由真机粘贴冒烟取证**）；上一登记「四十三个套件」为输入框粘贴纯净化批新增 `tst_pastetext` 一件（51 条**全为零夹具恒跑组**，守 `src/PasteText.h` 的归一判据：CR/CRLF/落单 CR/U+2028/U+2029 → **单** LF、C0 与 VT/FF 剥离、零宽与 BOM 与软连字符与 DEL 剥离、NBSP 族转 ASCII 空格、U+3000/ZWJ/ZWNJ/TAB 三类保留、幂等、代理对不拆、三条**否定式**断言钉住「不折叠连续空行 / 不裁行尾空白 / 不设体量上限」；控件侧「剪贴板 HTML 不再进文档」长在 Qt6::Widgets 的 `QTextEdit` 上因而进不了 ctest，由真机粘贴冒烟取证）；上一登记「四十二个套件」为串钥与 tool_call 参数修复批新增 `tst_toolcallacc` 一件（25 条**全为零夹具恒跑组**，守 `src/ToolCallAccum.h`：增量缓冲终局组装 / 占位过滤 / index 对齐 / id·type·name 覆写口径 / arguments 键存在即写回 / 首帧双写修复 / 旧接线参照逐字节等价；另给 `tst_providerspec` 加 ⑳ 凭据装配组 +8 条守串钥修复——credsForModel 路由命中/回落 + authorizationHeader 只能由路由出的 creds 构造）；上一登记「四十一个套件」为 s18.5 模型管理弹窗批新增 `tst_modelprefs` 一件（73 条**全为零夹具恒跑组**，守 `src/ModelPrefs.h`：effort 四档归一与索引 / window 0~1M 钳位与输入框文本判据 / 严格布尔（`"false"` 串不得读成 true）/ 写读往返 / 整表容错 / 显示过滤保序 / 窗口回落 / thinkingParams 关思考不带 effort / 自定义清单两形态去重；请求装配与窗口覆盖的接线在 QObject+QOpenAi TU，属不可证区，靠编译期等价 + 冒烟）；上一登记「四十个套件」为 s18.5 贴底算术守卫批新增 `tst_scrollsettle` 一件（32 条**全为零夹具恒跑组**，守 `src/ScrollSettle.h` 的 range 算术 / 新件 hidden 对布局 min 贡献 0 / 两阶段落点 / 缺口 / 近底阈值 80 边界；`ChatSessionPage::evaluateFollowState` 直调 `ScrollSettle::isScrolledAway`，故跟随态判据与真代码绑定、不是空挂。**该套件不守 Qt 滚动条 range 的时序**——那是 Qt Widgets 行为，测试目标只链 `Qt6::Core`（`CMakeLists.txt:177`），进不了 ctest；守时序的是会话 `.temp` 下的独立 Qt Widgets 探针，**未入库、不进 ctest**）；计数三口径互校一致——`tests/main.cpp` 的 `failed += runSuite(...)` 调用行 45、`kSuiteFloors` 表项 45、`tests/tst_*.cpp` 文件 45；`kSuiteFloors` 求和 2047 与本机**无夹具**全量实跑 `pass=2047 fail=0 skip=35` 逐条自洽，带夹具为 `pass=3063 fail=0 skip=1`（s18.5 发布批复测：上一登记「求和 2035 / 带夹具 3051」为 s18.6 图片输入批现值，原样保留于历史链，其 +12 全部来自 s18.6 服务商串家修复批 `f32f34b`——该批给 `tst_providerspec` 加 12 条、**不新增套件**，三口径仍 45/45/45；上一登记「四十三个套件 / 求和 1873 / 带夹具 2889」为输入框粘贴纯净化批现值，原样保留于历史链；上一登记「四十二个套件 / 求和 1822 / 带夹具 2838」为串钥与 tool_call 参数修复批现值，原样保留于历史链；上一登记「四十个套件 / 求和 1716 / 带夹具 2727」为贴底守卫批现值，原样保留于下句历史链；上一登记「三十九个套件」为 s18.3 多 Provider 批新增 `tst_providerspec` 一件（90 条**全为零夹具恒跑组**，故带/不带夹具两形态同增 90）；s18.2 本地四段轻量压缩卡批只给 `tst_toolnames` 加 9 条断言 7→16、**不新增套件**，三口径仍 38/38/38，求和与实跑随批 1585→1594 / 2596→2605；上一登记值 1585/2596 为 s18 子代理上下文压缩批现值（该批新增 `tst_contexttrim` 一件、使套件数由 37 增至 38——此归属句在 s18.3 改计数句时曾被误删，按「历史句原样保留」补回），原样保留于下句历史链）。上一登记值「三十七个套件」为 s17.12 自更新判据批新增 `tst_updaterules` 后的现值（当时三口径 37/37/37、求和 1479、带夹具 2455；其后 s17.13.1 三段版本 / s18 一段版本 / s18 热力图月份标签三批只给既有套件加断言、不改套件数，求和与实跑随批增至 1534/2510，见下「断言数口径」节），上一登记值「三十六个套件」为 s17.11 项目指令文件批新增 `tst_projectinstructions` 后的现值（当时三口径 36/36/36、求和 1324、带夹具 2300），上一登记值「三十五个套件」为 s17.9 三批抽头新增 `tst_memoryrules` / `tst_toolschema` / `tst_sessionkeys` 三件后的现值（当时三口径 35/35/35、求和 1275 与无夹具实跑 1275 自洽），其下历史句原样保留）（s17.6 批新增的 `tst_uiux` / `tst_tooltagkind` / `tst_toolnames` /
  `tst_navkeys` / `tst_layoutconst` / `tst_agentconst` 六件此前只进了 `tests/main.cpp` 与 CI 注释，
  本条枚举与计数漏登记，现补——计数以 `tests/main.cpp` 的 `failed += runSuite("<名>", tst_*())` 调用行为准，
  该注册形态自 `388c610` 起取代了早先的 `failed += tst_*()` 裸调用（本条那句旧口径写于 `ac08745`，
  改注册形态的那轮没回写它，按旧串匹配会数得 0）——
  `tst_lineending`（`LineEnding.h` 行尾口径）/ `tst_messagebus`（邮箱三重
  路径门 + M8 删除失败）/ `tst_taskstore_lease`（租约六门与双回合释放）/ `tst_worktree`（工作树十门、
  名册与大小写盘符）/ `tst_agentteams`（11/8/4 协议门与队友回合环）/ `tst_mcpmanager`（MCP 命名净化、
  拼名上限、装配碰撞与快照原子性门）/ `tst_agentrecovery`（s15 契约串逐字 + 分类器判据矩阵 + 恢复常量门，
  零夹具）/ `tst_backgroundtasks`（s15 id 序列 / 空命令拒绝 / 严格布尔 / hasPending 只查不清 / collect
   模板逐字 + 200 截断与 FIFO / s17 P1 ledgerSnapshot 台账快照形——id 升序、终态在账至收割即离账，零夹具）/ `tst_workflowmanager`（s16 身份/哈希/journal/schema/抢占/快照
   纯函数门，163 断言 = 恒跑组 121 + 夹具门控文件组 42）/ `tst_workflowruntime`（s16 limits 恒跑组 +
   端到端 19 分组含 review-changes 全环 / resume 全 cached / 脏缓存拒用 / budget / parallel 屏障 /
   pipeline 无段间屏障 / 嵌套两级门 / 抢占 / 取消 / 并发门 FIFO / 取消三形 / parallel 迟到落账 / pipeline 失败路 / agent cap 端到端 / 原语杂项与注册表同步 / 运行生命周期断环，117）/ `tst_compacttokens`（计量单源纯头
   `CompactTokens.h`：可加性 / 项与位置无关 / 替换恒等式 / 替换序列逐步对表 / 确定性 / 折算口径锚点，
   19 静态点·实跑 48 条，零夹具）/ `tst_compacttranscript`（压缩转写回溯纯头 `CompactTranscript.h`：摘要消息判据两形 label + 普通 user 消息不误判 / `Full transcript:` 解析（`(transcript unavailable)` 占位与缺失行降级）/ 路径守卫（子目录·`..` 越界·他会话根·`snip_archive.jsonl`·错扩展名全拒，反斜杠写法归一）/ JSONL 坏行与非对象行跳过 / 链式展开（单层「原文在摘要前」·两层嵌套顺序·自引用只展开一次·深度上限·读失败与不安全路径一律保留摘要），40 条零夹具恒跑）/ `tst_settingscache`（设置读缓存纯头 `SettingsCache.h`：身份三元组
   穷举 / 缺失文件态 / 200 次热读只装载一次 / 四类外部手改（等长·变长·新增·删除）立即生效 / 缓存与
   现取逐键一致（含类型与大小写变体）/ 裸逗号串 QStringList 形态不被抹平 / 写侧落盘与失效成对，
   实跑 94 条 = 恒跑组 35 + 夹具门控组 59）/ `tst_usagetokens`（用量计量纯头 `UsageTokens.h`：有效性门 /
   只增累加 / `hitRatio` 钳界与 `uncachedPrompt` 钳非负 / 嵌套 details 缺失即 0 / **`formatCompact` 的 K/M 档位边界（999·1000、999949·999950 进位升档、1e6）与 8 字符宽度上界，82 条，零夹具）/
   `tst_streamrate`（输出速度纯头 `StreamRate.h`：空账不除零 / 无效窗口不进分母也不改写 last /
   定窗判据（生成窗口不含 TTFT）/ **Σtokens ÷ ΣgenerationMs 而非各轮速率的算术平均**（同一批窗口两口径
   差 5 倍）/ 纯 tool_calls 回合无增量起点即窗口作废 / 聚合与到达顺序无关而 last 顺序敏感 /
    last 归属（`beginTurn` 只降级归属不清账，本轮无法定窗时不冒充本轮），30 条，零夹具）/
    `tst_goalmanager`（s17 goal 引擎：`parseEvaluatorJson` 六门逐字定值串 / 七决策记账矩阵（Achieved·Failed·Limit·Error·Block 的 record 与状态流转）/ 代际守卫（setGoal·replace·clear 成功即 ++，迟到代静默按默认 Allow 丢弃零记账）/ `transcriptText` 24000 预算与独占超限插标记 / CLEAR_ALIASES 六词 / stopGate 三门（无 goal·bg running·NeedEval 载荷），实跑 209 条 = 静态点 195 + 别名循环展开，零夹具）/
    `tst_cronmanager`（s17 P1：validateCron 7 字段报错族逐字 / cronFieldMatches 逗号列表全不中必假=647b22e 回归钉 + `*/0` 折叠不命中 / cronMatches 秒·年 AND + Vixie 双限定 OR、单限定只看限定侧 / pollDueJobs 亚秒余数节拍漏秒回归钉 / `*/N` 域下界锚定 + Quartz `?` 与周·月英文名（校验·匹配同源，并走 scheduleJob+pollDueJobs 全链路端到端钉「登记成功、永不触发」）/ ledgerSnapshot 走 durable=false 全程不触盘——拒绝形不入账、取消逐字回执且快照即干净，56 条，零夹具），
    `tst_uiscale`（UI 优化 P1-11：字号倍率校验界 80~200 与「缺失/空串/非数字/0/负数/越界」一律回退 100（含 `1,20` 千分位拒收）/ `scaledSize` 四舍五入不进位为 0（`1px@80%→1`、`2px@80%→2`）与 base≤0 原样透传 / DPI 策略名往返（大小写不敏感、trim、空串与错拼 `roundPreferFlour` 与数字形态 `2` 一律落 `PassThrough`）/ 几何 base64 编解码（回环等值、编码态纯 latin1 即 ini 安全、空串与纯空白交还空字节、垃圾串与截半串必短于原载荷、`encode°decode` 幂等）/ `scaleQssFontSizes` 判据（100% 恒等返回同对象、`font-size: 12px`@150%→18px、简写 `font: bold 12px "Consolas"` 与 `font: 1.5 12px` 只缩放第一个 px 字面量、`font-weight:600`/`line-height:1.5` 无 px 数字不动、注释里的 `/* font-size: 14px */` 不被当声明、值区不跨 `;` 与 `}`），68 条，零夹具、任何环境全跑），
    `tst_fluconfigstore`（FluentUI 配置落点改造：`FluConfigStore.h` 纯 QtCore 定位层——三段解析（目录/文件名/格式各自空串回落默认，`../config`+`config`+`ini` 即历史硬编码值，默认路径逐字钉住旧行为）/ 格式名折叠（`ini`·`json` 大小写不敏感、带点 `.JSON`、前后空白、错拼与数字形态一律回落 Ini，`formatFromName↔nameOfFormat` 往返幂等）/ 落点拼接（目录尾斜杠与反斜杠归一、文件名含路径分隔符拒收不越界、`ensureDirFor` 建目录且重复调用幂等）/ JSON 后端读写往返（嵌套 group 展开为点分键、`QVariantMap`↔`QJsonObject` 双向、空设备与坏 JSON 必返 false 不抛、写出的文件可被同格式读回且值等值），75 条 = 恒跑组 49 + 夹具门控组 26），
    `tst_fluconfigutils`（FluentUI 配置落点改造的门面侧：`FluConfigUtils` 注入 → 后端重建 → 读写往返端到端——缺省三段逐字复现改造前硬编码 `../config/config.ini`（组 A 纯字符串、**绝不建单例**，否则相对 CWD 的缺省落点会把测试产物写进仓库）/ 首次注入即建单例时 JSON 落点与嵌套对象形态（`config/theme` 写成 `{"config":{"theme":…}}` 而非顶层斜杠键，且不串同名 `.ini`）/ 同值重复注入必不重建（重建会 free 掉已交出的 `getSettings()` 裸指针）/ 换定位等于换文件、**旧值不迁移**（切 ini 后读到回落值、原 JSON 内容原样躺在旧处，切回 JSON 又读回自己那份）/ 文件名带扩展名时扩展名由 format 强制决定 / 既有 API（theme·language·navWidth·viewCollapsed·navStyle·exportToIni）在新后端照常往返与回落，47 条 = 恒跑组 4 + 夹具门控组 43），
    `tst_litepaths`（运行时路径锚点单源 `LitePaths.h`：存储根反推（发布包 `<pkg>/bin`→`<pkg>/config` 与开发态 `build/bin`→`build/config` 同一条规则、`..` 必被 cleanPath 折出结果、尾斜杠/反斜杠/冗余 `.` 段三种写法收敛到同一个根、空与全空白入参返空串**绝不猜一个根**）/ 根下固定文件（config.json 在存储根**本级**；旧 index.json 只剩「迁移源」一个用途、同样在根本级且不在 `.lite-harness` 里，函数名带 `legacy` 前缀防新代码误用）/ **`.lite-harness` 中间层只出现一次**（逐条数出现次数而非比整串——多拼一层是本头最容易犯且最难发现的错，引擎各自再拼叶子段就静默分叉）/ 单会话数据根 `sessions/<id>` 形态与**空 dataId 回退会话存储区本身**（改造前 `AgentLoop::sessionDataRoot()` 的「无 ID = 未隔离」语义逐字保留）/ **删除护栏前提**（数据根必须严格落在 sessionsRoot 之下、且不等于 sessionsRoot 本身；回退形态必须**不**落在 sessionsRoot 之下，否则「未隔离」被前缀检查误判恒真、删一个未隔离会话等于删全部会话）/ 跨锚点一致性（四个派生位置互不重叠且都在根内——锚点若再次分叉这里立刻红），29 条零夹具恒跑），
    `tst_pathguard`（沙箱围栏多根判定 `AgentPathGuard.h::isWithinSandboxRoots`：单根语义逐字保持改造前 `safePathIn` 行为（含「根本身放行」）/ **分隔符边界**（`work-evil` 这类共享名字前缀的兄弟目录必拒，纯 `startsWith` 会放行——改造前就有这条护栏，统一锚后不能丢）/ 第二根即会话数据根（`.temp` 与队友 `.worktrees` 统一锚到 `config/` 后不再是 workDir 子树，单根口径会把模型自己的临时目录判成越狱）/ **兄弟会话不可互达**（加的是自己那一个会话根、不是整个 sessions 根）/ 大小写不敏感（Windows 文件系统语义，放宽不越过分隔符边界）/ **fail-closed**（空根集合拒一切、空根串不得恒真、混在集合里的空根被跳过而非接管判定）/ 根入参自行 `cleanPath` 归一（反斜杠根与尾斜杠根照常命中，否则「能读到的根」与「判得出的根」分叉），21 条零夹具恒跑），
    `tst_configmerge`（配置合流不变量（P2）——**只有本套件同时握两侧入口**，因而也只有它能证明两个 owner 真在动同一个文件：① 静态对表（`LitePaths::configFilePathFor` 与 vendor `FluConfigStore::resolveFilePath` 逐字相同、宿主格式取 vendor 注册口同一枚举值、宿主键一律挂 `app/` 组）/ ② 动态合写不互覆（宿主写 `app/apiToken` 不抹掉 FluentUI 的 `config/navWidth`，反向亦然——**证否**改造规划里「两个 QSettings 实例写同一文件会互相覆盖」的错误前提，`QConfFile` 缓存键只有 absPath、`syncConfFile` 先 refresh 再 merge，单 owner 是多余约束）/ 盘上真相直读 JSON：两个子对象四把键都在、宿主键不漏顶层 / ③ **大小写口径与格式成对**（json 后端注册为 `CaseSensitive`，换大小写两侧同 miss；反证组：沿用 `Reader` 的 ini 缺省 `CaseInsensitive` 去读敏感后端会**缓存 hit 而直取 miss**——比①②更阴，错了读得到值、只是两侧给出不同答案，故 `AppSettings::keyCaseSensitivity()` 必须与 `fileFormat()` 一起交出）/ ④ **清单键的「列表形态」归一化在两种后端下都成立**（ini 裸逗号串→`QStringList`、json 数组→`QVariantList`，`AgentConst::normalizedText()` 两个判据并列；本批合流时旧写法只判 `QStringList` 会让手写 `"modelOptions":["a","b"]` 静默判未配置、回退内置清单，组 C 用 `metaType()!=QStringList` + `toString().isEmpty()` 两条现场取证钉住它为什么必须判两种），35 条 = 恒跑组 14 + 夹具门控组 21），
    `tst_sessionstore`（会话索引并入 config.json 键 `app/sessions`：① 键名口径（裸键 `sessions`、经 `scopedKey` 收成 `app/sessions`、顶层不得漏出裸 sessions）/ ② **读写换轨**——空配置读空表、首条登记字段齐全且 `createdMs` 为毫秒整数、**新条目不再含 `lastActiveMs`**、同 dataId 再登记是就地更新不追加且空 model/workDir 不覆盖既有值、`createdMs` 不被刷新、空 dataId 卫兵不写盘 / ③ **盘上真相**：`app/sessions` 必须是**数组**（不是被 flatten 成 `app/sessions/0/…`）、中文标题与 qint64 时间戳逐字往返 / ④ **核心红线：索引整表回写不得抹掉别人的键**——宿主写 `app/apiToken`、FluentUI 写 `config/navWidth`，再连写两次索引，直读盘上 JSON 三把键都必须在（裸 `QSaveFile` 重写在这里必红），另开 Reader 跨实例也看得见 / ⑤ 删光会话后键**仍是空数组**（不是消失也不是 `@Invalid`）——迁移判据「目标已是列表」正靠这个形态成立，否则残留旧文件会把用户删光的会话又搬回来 / ⑥ **坏形态降级**：手改 `sessions` 成对象 → 读成空索引、不崩不猜不写回，改回数组条目原样回来（`history.json` 从未被这次读取碰过）/ ⑦ **旧 `index.json` 一次性迁移四分支**：无旧文件返 0；正常迁移两条保真 + `lastActiveMs` 不搬 + 旧文件删除 + 幂等；**目标已是列表时只删残留绝不回写**（回写等于覆盖掉迁移后新增的会话，且只在第二次启动才暴露），空表也算已迁移、「幽灵」搬不回来；旧文件不是数组/坏 JSON → 返 -1 + 保留原文件 + 不写空表；`createdMs` 缺失或为 0 → 补当前时刻（否则恢复排序随机）；数组里混非对象元素 → 跳过该条不整体失败，101 条 = 恒跑组 4 + 夹具门控组 97），
    `tst_uiux`（命中区下限 / app/ 组前缀只拼一次 / min<default<max 区间自洽 / 只读文件写失败返回 false；静态点 16）/
    `tst_tooltagkind`（工具名→标签类别映射，26）/ `tst_toolnames`（16 = 原 7 条 ToolNames 常量表契约 + s18.2 新增 ⑦ 组 9 条本地四段压缩 UI 伪名契约 `CompactStageNames.h`：四个字面量逐条钉死 / 良构·唯一·与真工具名及 `memory` 零交集 / 映射恒 `other` 中性灰）/ `tst_navkeys`（导航/堆叠页键常量，14）/
    `tst_layoutconst`（kSidebarWidth==kNavWidth 等，23）/ `tst_agentconst`（数值域，12；**s17.9 预算恒等批追加 4 条
    `contextTokenBudgetFrom` identity 断言后现 16**——此处 12 是该批登记时的原值，按「不改历史只登记」保留）——后五件为 s17.6 P2 批新增、
    当时只进了 `tests/main.cpp` 与本条计数，枚举漏登记至今补齐（**括号内为静态 `check(` 调用点数，非实跑数**；
    实跑数须当轮跑完取，见下条「断言数口径」）/
    `tst_activityledger`（会话每日 token 消耗账本纯头 `ActivityLedger.h`：五档阈值边界（0/<5k/<20k/<50k/<100k/≥100k）/
    日期键严格 ISO 往返（斜杠写法、月日补零错位、非法月日全拒——Qt `QDate::fromString` 在 `Qt::ISODate` 下对
    `2026/11/07` 宽松接受，故判据必须自己拆到字符层）/ `accumulateSnapshot` 无效快照丢弃不进账 /
    `totalProcessed` 只算 prompt+completion / `aggregate` 跨会话合并同一天字段相加 / `windowFilter` 闭区间边界 /
    文件读写往返（QSaveFile 原子）/ 脏 JSON 与非日期键降级到空表，实跑 58 条 = 恒跑组 42 + 夹具门控组 16）/
    `tst_heatmapgrid`（热力图网格算术纯头 `HeatmapGrid.h`：371 格满矩形 / 首日 = today−370 / 末格 (52,6) 恒为
    today / 每列满 7 格且无未来日期 / `cellOf`↔`dateOfCell` 逐格互逆 / 窗口外返 {-1,-1} 不钳位不回绕 / 跨年与
    闰日边界 / **月份标签按月号去重、首列补标让位给同号 1 号锚点**（`monthLabels`：含 1 号的列贴标——
    371 天恒覆盖 ≥13 个月份实例而首尾同号跨年，不去重底部必现两个相同月份；按年+月去重抓不到这种重复；
    保留首列补标又会与相邻月标签挤压（月界距首日最近仅 1 列），让位后相邻标签恒 ≥4 列，s18 两阶段修），
    实跑 39 条，零夹具恒跑；上一登记值「实跑 27 条」为 s17.9 抽头批原值按不改历史只登记保留）——这套算术此前**零直测**（宿主 TU 是 QWidget 进不了 ctest），而它恰好
    出过两次用户可见故障（尾列留空破矩形 / 底部重复月份标签），off-by-one 只能靠断言钉、肉眼看不全。
    `tst_memoryrules`（记忆纯判据抽头 `MemoryRules.h`：`parseFrontmatter` 五条回落路径且失败时 body 必须
    保留全文 / `memorySlug` 空串与全非词字符回落 `memory`、CJK 走 unicode `\w` 不被整体打码 /
    `collapseWhitespace` 折叠全角空格 / `role==tool` 不入记忆语料 / `extractJsonArray` 手写括号状态机
    （串内 `]` 不提前闭合、`\"` 不出串、嵌套深度、首候选非法回退下一候选、未闭合返空）/
    `validateMemoryRecord` 必填四要素与 scope 白名单、空白视为缺失 / `shouldStoreMemory` 非 persistent
    一律拒 + 16 条临时标记（中英各验）+ slug/描述/正文三重去重 / `memoryDocument`↔`parseFrontmatter`
    写读往返含冒号与换行，实跑 76 条，零夹具恒跑）——这批判据此前**整族零直测**（宿主 TU include
    QOpenAi.h 链 Qt6::Network，按「仅 QtCore-only 引擎进测试清单」硬纪律进不了 ctest），而它错了不报错
    只让记忆静默变少或变脏：括号配对一漂整批丢条目、slug 一撞后写静默覆盖前一条、去重键一失效重复
    无限增长。**实测偏差登记**：源码注释原称非法 JSON 转义「≈ PyYAML 报错回落」，Qt 实际宽容接受
    `["a\q"]` 并静默吞掉反斜杠得到 `aq`（**不**回落），断言按实测行为钉、注释同步改正（见本头该条注释）。
    `tst_toolschema`（工具 schema 单源纯头 `ToolSchema.h`：信封 `type` 恒 function 且 name 非空唯一 /
    名单与 `ToolNames` 常量 + workflow 恰好 28 项完全重合（多一个是发给模型一个不存在的工具，少一个是
    执行器有工具却不让模型调）/ `required` 每项都在 `properties` 内（服务端 400 主因）/ `parameters.type`
    恒 object / compact·list_tasks·list_teammates 三块**不写** `required` 键而 `list_crons` 写空数组
    （两种形态不可合并）/ 数组专属 `items`·`minItems`·`maxItems` 只挂 `array` 且 `array` 必配 `items`、
    字符串专属 `enum`·`pattern`·`minLength`·`maxLength` 只挂 `string` / `todos.maxItems` 取
    `AgentConst::kTodoMaxItems` 而非硬编码 / `status` enum 恰为 pending·in_progress·completed / items
    **刻意不写 required**（缺 status 由执行侧兜默认，钉住以免被「顺手补齐」成服务端 400）/ 全参数无
    `default` 键 / `additionalProperties:false` 仅 create_task·update_task·create_worktree·workflow
    四把锁 / workflow 信封逐字段等于 `WorkflowManager::toolInfo()`（防手工二次书写漂移）/
    `create_worktree.name` 的 pattern `{0,63}`+首字符与 `maxLength` 64 同界 / `spawn_teammate` 的
    `task_id`·`require_plan` 不在 required、`bash` 的 required 恰为 `[command]`（SubAgent 侧剥参的前提）/
    SubAgent 白名单五工具全在 schema 内 / 惰性缓存两次取值逐字段一致，实跑 55 条，零夹具恒跑）——这套
    schema 此前**整族零直测**（宿主 TU 经 `AgentLoop.h` 传递 include `QOpenAi.h` 链 Qt6::Network），而它是
    「本地全绿、线上炸」的典型：`required` 多写一个键就整个会话第一个请求 400，而编译与既有测试全绿。
    **已知未覆盖面诚实登记**：`todos.status` 的 enum 与执行侧三值白名单的交叉断言做不了——执行侧白名单是
    `AgentLoopTodo.cpp` 里的硬编码字面量、不在纯头内，链它就要求 moc + QOpenAi；本套件只钉 schema 侧取值，
    执行侧漂移仍需人工对照。
    `tst_sessionkeys`（会话键算术纯头 `SessionKeys.h`：新建键逐字形态与 1..500 两两不同 / 恢复键必须
    **原文拼接**（不改大小写、不吞空白、空 dataId 退化为裸前缀——键与磁盘 `sessions/<dataId>` 目录名同源，
    清洗一次就会删错目录）/ 两族键共用前缀而三个非会话页键不得命中 / `seqFromKey` 只认自己产出的形态
    （无前导零）故 `Session_00000001` 判回 dataId 族 / 生成 dataId 形状恰为 8 位小写 hex（全数字仍算）/
    两族键不相交的**真实**理由是长度而非字母表（`10000000` 既是合法 8 位 hex 也是合法十进制 seq，屏障在
    seq=10^7 处失效）/ 撞车谓词钉住两个反例（短 dataId `"1"` 与 `Session_1` 撞、8 位纯数字与同值 seq 撞），
    实跑 45 条，零夹具恒跑）——键分配此前**零直测**（宿主 TU `SessionRegistry.cpp` include `<QWidget>` 与
    `ChatSessionPage.h`，硬绑 Qt6::Widgets + FluentUI 进不了 ctest），而键撞车的后果不可逆：`insert()` 用
    `QHash::operator[]` 就地覆盖，两条会话共用一个 key 后 `dataId(key)` 只指向存活那条，右键删除兄弟会话会
    连带把**另一个会话的 `sessions/<dataId>` 整目录**（历史/任务/记忆）递归抹掉。**本批证伪一条注释不变量**：
    `SessionRegistry.h` 与 `LiteHarness.cpp` 原写「hex 永不等于十进制自增，避免键冲突」，该**理由是错的**
    （数字串是 hex 子集），真正兜住的是数量级巧合（自增号到 10^7 前不足 8 位）；手改 config.json 或旧
    index.json 迁移进来的短 dataId 可直接撞车，而 `createSession` 路径上**没有** `contains()` 卫兵
    （只有 `restoreSessions` 有）。本头只算键、不改行为，加不加卫兵待用户裁决。**未覆盖面诚实登记**：
    `insert` 覆盖与 `unregister` 按值全表扫荡这两条后果侧逻辑仍不可直测（QHash 行为绑在链 Widgets 的 TU 上）。
    `tst_projectinstructions`（s17.11 项目指令文件纯头 `ProjectInstructions.h`：**两级候选顺序**——工程根必排在存储根之前（写反即「全局那份静默压住项目改的仓库规则」且零报错）/ 命中即止的**探测次数**判据（第一个命中后 `calls==1`、全不中才 `calls==候选数`、空表 `calls==0`）/ 空根与全空白根不进候选表（防拼出 `/AGENTS.md` 落到当前驱动器根）/ 空 path、空正文、全空白正文三类一律返回空串（空段省略，不产出「标题挂着、正文没有」的指令段）/ 截断如实标注 `first N of M characters shown` 且只下发前缀 / `size == budget` 不截断（差一即每轮都挂个假残篇标记）/ 预算 `<=0` = 不设预算而非全丢 / 正文与路径里的 `%N` 不被 `arg()` 二次展开 / 签名三字段任一变即换、且路径段防住「同秒改完又改回原大小」的跨层级撞车，49 条 = 静态点 49（无循环内断言，两数相等），零夹具恒跑——存在性判定经 `std::function` 注入桩、路径经 `LitePaths` 纯口，本头零 IO 零 `QCoreApplication` 依赖；**读盘接线不在本套件口径内**（`AgentLoopInstructions.cpp` 链 `AgentLoop.h`→`QOpenAi.h`→`Qt6::Network` 进不了 ctest，缓存命中/读失败重试靠编译期等价 + 冒烟））——
    `tst_updaterules`（s17.12 自更新判据纯头 `UpdateRules.h`：**版本数值比较**——`s17.9 < s17.10 < s17.11` 必须成立，字典序在这里恰好反向，而补丁位形态是本仓既定事实 / 认「主」一段（s18 起启用，缺的补丁/修订段按 0 计）/「主.补丁」两段/「主.补丁.修订」三段（s17.13.1 起启用第三段）且逐字符验数字，`+17.11` 这类 `toInt` 宽松形态一律拒；**出参个数即调用方声明的形态宽度**——只给两指出参时遇三段仍拒，绝不把 `s17.13.1` 静默截断成 `s17.13`（截断会让「已装 .1」与「已装 .0」在残留清理闸门里等价，而那正是闸门唯一要防的事）/ 资产择优只认 `-win64.zip` 后缀且含目标 tag，错平台包不会被拖下来 / digest 归一：非 64 位十六进制、`sha512:` 前缀、空值一律返回空串，而 `digestMatches` 对空串恒不等——**缺校验和即拒绝换体，不降级放行** / zip 条目映射：`..` 段、绝对路径、盘符全拒（zip-slip），且顶层目录走**白名单** `bin/plugins/translations`，`config/`（数据根）与 `log/` 进不来 / 包内根从条目清单**推导**而非写死（根目录名带版本号，随每次发布变化）/ 目录条目判定读**原始串**（归一化会吃掉尾斜杠，先归一再判就把正常包判成坏包）/ 换体计划：任一条目落不进白名单即**整批作废**而非跳过（半份计划换体留下新旧混合态比不更新更糟）/ 回滚逆序而清理正序（两者刻意不同）/ marker：一条不可删即整体 invalid，绝不部分照办 / 残留清理的版本闸门：`marker.to != 当前版本` 时不删备份——备份是旧版唯一副本 / 端点与 UA 判据（GitHub API 缺 UA 直接拒答，本机实测）/ 开发态布局闸门（exe 旁无 Qt6Core.dll 即拒，防发布包盖进构建树），198 条 = 静态点 198（无循环内断言，两数相等；s17.12 初批 137、进度环分母判据 +18、s17.13.1 三段版本判据 +19、s18 一段版本判据 +24），零夹具恒跑；**网络下载、tar 解压、改名换体、进程交接不在本套件口径内**（`UpdateManager.cpp` 链 `Qt6::Network` 进不了 ctest，靠编译期等价 + 冒烟））——
    `tst_contexttrim`（s18 子代理上下文压缩成组裁剪内核纯头 `ContextTrim.h`：**配对不变量**——assistant 带 `tool_calls` 连同其后连续 tool 结果整组删（孤立删 tool 破坏 OpenAI 配对即上游 400）/ keepHead 头部恒保留（无论多大、目标多低）/ oldest-first 只删最旧、新者保留且相对顺序不变 / 扫描位孤立 tool 跳过不删（畸形历史兜底）/ 连续多组逐组删 / 目标比常量钉死 4/5 主动与 1/2 反应式 / 幂等（已达头部再裁同目标返 false）/ changed 旗标当且仅当真的删条，48 条 = 静态点 48（无循环内断言，两数相等），零夹具恒跑；**压缩触发接线不在本套件口径内**——何时调、预算多少、锚作废、反应式恰一次在 `SubAgent`/`TeammateRuntime` 的 QObject+QOpenAi TU，进不了 ctest，靠编译期等价 + 冒烟；currentTokens 一律用纯会话体口径故减法为数学恒等、精确停点断言成立）/ `tst_providerspec`（s18.3 多 Provider 数据层纯头 `ProviderSpec.h`：基址归一与 http/https 合法性 / FNV id 确定性与防撞 / provider 解析容错与条数上限 / `models` 裸逗号串与 json 数组两形态都读得回（**只判一种即静默判成未配置**，同 `normalizedText` 老坑）/ 旧三键回落判据是「表空」而非「键缺失」（判错会把用户删空 providers 后的凭据弄丢）/ 跨 provider 保序摊平 / **按模型名路由**（大小写敏感——名字逐字进请求体，改大小写可能 404；查无返 -1 由调用方回落全局凭据）/ `/models` 三形态解析与坏 JSON 给空表不崩 / 拉取合并的跨家撞名拦截 / 表级 upsert 的撞名·非法基址·超上限拒绝，**90 条零夹具恒跑**）——
    增量**只认实跑差值、不得用推算链顶替**，口径见下条「断言数口径」）。被测生产
    源需显式列进 `CMakeLists.txt` 的测试目标清单（当前十二个 TU：TaskStore / MessageBus / WorktreeManager /
    AgentTeamsManager / McpManager / BackgroundTasksManager / WorkflowManager / WorkflowRuntime / GoalManager / CronSchedulerManager / BashRunner /
    **FluentUI 侧 `FluConfigUtils.cpp`**（它无 `Q_OBJECT`，依赖的 `FluThemeUtils.h` 虽带该宏但只取其中的 `FluTheme` 枚举、从不实例化，故既不需 QtGui/QtWidgets 也不需额外 moc）），
    **仅允许 QtCore-only 的引擎入表**。header-only 纯头（`LineEnding.h` / `AgentRecovery.h` /
    `CompactTokens.h` / `ContextTrim.h` / `SettingsCache.h` / `UsageTokens.h` / `StreamRate.h` / `GoalRules.h` / `ActivityLedger.h` / `HeatmapGrid.h`）**不占此清单**——测试直接 include 生产头即可，零 CMake 改动；带非 QtCore 依赖的
   TU（如 `CompactManager.cpp` 依赖 `QOpenAi::AsyncRequest`）**不得**为凑覆盖率塞进测试目标，
   要直测它先把纯函数抽成头。
    **仍不可证的部分（勿高估覆盖面）:** L4 主循环（`AgentLoop` 家族 17 TU、`SubAgent`、`TeammateRuntime`）
   与网络层 `QOpenAi` **零覆盖**——阻塞点在 `QOpenAi` 的函数局部 static 单例无注入点，需先引入 transport
   接口才能测。这些改动的验证手段仍是「编译期等价 + 冒烟运行 + `docs/doc.md` 清单篇」。s15 宿主接线
   （两拍续打、异步锁存与门、fallback 粘滞、bg 唤醒开回合）同属不可证区——直测仅覆盖纯头与引擎判据
   （`tst_agentrecovery` / `tst_backgroundtasks`），恢复逻辑主体仍靠编译期等价 + 冒烟。s16 宿主接线
   （单飞卫兵、runner 桥、延迟回填、stop 收口）与真 LLM 编排环同属本区——直测仅以 mock runner 与
   同步测试形态覆盖两引擎判据。s17 宿主接线（评估器异步往返、代际守卫与单飞锁存、Block 回灌续跑、
   `cancelActiveGoal` 收口、`/goal` 零模型早退分流）与真 LLM 评估环同属本区——直测仅覆盖 `GoalRules.h`
   纯头与 `GoalManager` 引擎判据（`tst_goalmanager`）。s18 子代理上下文压缩批：成组裁剪内核抽成
   `ContextTrim.h` 纯头后由 `tst_contexttrim` 直测（配对不变量/头部保护/目标比），但 `SubAgent` 主动+反应式
   压缩接线与 `TeammateRuntime` 转发后的触发/锚作废/恰一次预算仍属本区——内核可证 ≠ 接线可证。
  下一批最小切口（均已无 GUI 依赖，零改动或极小搬移即可入表；原列 `CronSchedulerManager` 的
  `validateCron`/`cronMatches` 已兑现为 `tst_cronmanager`、原列 `SessionStore` 的静态方法已兑现为
  `tst_sessionstore`、原列 `BashRunner::dangerWarning`（自 s15 起就登记「安全关键却 0 直测」，
  s18.7 兑现为 `tst_bashrunner` 39 条并把该 TU 加进入表）：
  `AgentConst::estimateTokens` /
  `AgentLoopDetail::toolSummary`/`parseToolCall`/`AgentLoop::isToolFailure`（困在带 moc 的 TU，
  需仿 `LineEnding.h` 抽纯头；s15 后失败文案族本身已有直测——`tst_agentrecovery` 契约串逐字、
  `tst_backgroundtasks` collect 模板与 "Error:" 前缀文案，函数本体仍 0 直测）/ SKILL.md frontmatter 解析。

- **搬出 ②（「断言数口径」的 CI 下界逐批上调史，11118 码元）:**
CI 注释同口径（其 `LITE_TEST_MIN_PASS=1250` 即按本轮实跑 1397
   留约 10% 余量上调，替换旧值 1066——旧值系按已过期登记数 1188 所设；s17 P1 批后实跑 1429，UI 优化
   P1-11 批后实跑 1490（新增 `tst_uiscale` 61 条，静态点 1415），两批下界均未随批上调——仍远高于
   任何夹具套件被整组 SKIP 后的恒跑残量，门禁效力不减，勿为数字好看而把下界逼到满量附近赌环境波动。
   FluentUI 配置落点改造批后实跑 1565（新增 `tst_fluconfigstore` 75 条 = 恒跑组 18 + 夹具门控组 57），
   该批按「新增套件时同步上调」把下界 1250→1400（1565×0.9≈1408，取整 1400）——注意本套件 57/75 条挂在
   `LITE_TEST_TMPROOT` 夹具门上，缺该环境变量时只残 18 条，故下界不得按满量逼平）；其后两批的下界上调（1400→1450→1600）此前只在
   CI 注释留痕、未回写本文——当时现值 `1600` 按 HEAD 实跑 1798（fail=0 skip=1，静态断言点 1543——口径为行首 `check(` 调用点，该轮按 HEAD 复核；上一轮登记的 1730 按三种口径（行首 1543 / 任意位置 1544 / 限定名 `TestHarness::check` 1357）均无法复现，视为误记、以 1543 为准）留约 10% 余量所设
   （该批新增 `tst_sessionstore` 实跑 101 条，1697+101=1798），台账与 CI 注释自本条起重新对齐，后续上调两处同写。
   **s18.6 图片输入批（本批）实跑登记:** 带夹具 `pass=3051 fail=0 skip=1`、无夹具 `pass=2035 fail=0 skip=35`，
   `kSuiteFloors` 求和 2035（新增整套 `messagecontent` 60、整套 `imageattach` 93，`compacttokens` 下界 48→57，
   其余表项逐字不变）；本批**新增两个套件**，三口径 43→45 同步为 45/45/45（`failed += runSuite(` 调用行 45、
   表项 45、`tests/tst_*.cpp` 文件 45，三处实测相同），162 条**全为零夹具恒跑组**故带/不带 `LITE_TEST_TMPROOT`
   两形态同增 162（1873→2035 / 2889→3051），无夹具侧实跑 2035 与求和 2035 逐条自洽；`LITE_TEST_MIN_PASS`
   现值 2302 本批**未上调**（3051>2302，门禁效力不减，避免逼平赌环境波动，口径同 s18.3/s18.5/串钥批）。
   **本批修的既有缺陷（不是新功能附带）**：① 三处 `content = content.toString() + text` 的拼接（bg 通知
   `AgentLoopBash.cpp`、团队事件 `AgentLoopTeam.cpp`、todo reminder `AgentLoopRequest.cpp`）对 parts 数组
   求值会把**原文连同图片一起抹掉**、只剩通知，UI 与日志都看不出丢过东西——现统一走 `MessageContent::appendText`；
   ② `AgentLoop::estimatedContextTokens()` 的锚后增量支路**就地重抄了** `estimateTokens(compactJson(...))`
   那条公式，而 AGENTS 明文「会话体 token 估算单源 `CompactTokens.h`」——抄一份就等于让锚后带图消息
   对占用条与压缩闸门同时隐身（图片定值成本只活在单源里）。现改调 `CompactTokens::messageTokens`，
   无图时两式逐值相同（本行行为零变化），这条属于「第二个口径」的历史欠账而非本批新坑。
   **本批新增的取证口径（实测）**：PowerShell 的 `System.Xml.XmlDocument.Save()` 会把 Qt `.ts` 整篇重排
   （补 BOM、`<!DOCTYPE TS>` 改成 `TS[]`、lupdate 的 4 空格缩进变 2 空格、自闭合标签加空格），
   9 条字符串的改动被放大成两文件各 ~2600 行 diff 且毁掉 lupdate 格式基线——正解是**只做文本替换**：
   按正则匹配 `<translation type="unfinished"...>` 节点、zh_CN 侧的镜像值直接从**同一 message 里前行的
   `<source>` 切出来**（脚本内不出现任何中文字面量），英文侧按文档序索引取值并先落 `.tmp` 验 XML 再覆盖原件。
   另一条同类坑：`lupdate` 的 same-text 启发式会把「已填译文」的条目仍标 `type="unfinished"`（本批 `清除`
   一条即如此），故判据必须是**节点形态**而非空串——只搜 `<translation type="unfinished"></translation>`
   会漏掉那一条，本批第一次脚本即因此报「patched 8, expected 9」而**在覆盖前中止**（守卫起了作用，
   这正是「先写 .tmp、验过再 Move-Item」存在的理由）。
   输入框粘贴纯净化批实跑登记: 带夹具 `pass=2889 fail=0 skip=1`、无夹具 `pass=1873 fail=0 skip=35`，
   `kSuiteFloors` 求和 1873（新增整套 `pastetext` 51 条、其余表项逐字不变）；本批**新增一个套件**，三口径
   42→43 同步为 43/43/43（`failed += runSuite(` 调用行 43、表项 43、`tests/tst_*.cpp` 文件 43，三处实测相同），
   51 条**全为零夹具恒跑组**故带/不带 `LITE_TEST_TMPROOT` 两形态同增 51（1822→1873 / 2838→2889），无夹具侧
   实跑 1873 与求和 1873 逐条自洽；`LITE_TEST_MIN_PASS` 现值 2302 本批**未上调**（2889>2302，门禁效力不减，
   口径同前两批）。出包前置门禁同轮实测：全量 Release 构建 `EXIT=0`、`error C`/`LNK`/`fatal` 计数 **0**、
   23 条 `warning C` 逐条按归属分类 **own-code=0**（15 条 `3rdparty/FluentUI/utils/FluPPUtils.h` + 8 条
   `FluStyleSheetUtils.h`，第三方豁免）；`ctest --test-dir build -C Release` `100% tests passed, 0 tests failed
   out of 1`。**冒烟（真机粘贴，dark 主题）**：把 CF_HTML（Impact 28pt 红字黄底两段）与 UnicodeText（53 码元，
   含 CRLF、落单 CR、U+2028、NBSP、ZWSP、FF、TAB、emoji 代理对）同置剪贴板，UIA 定位 `cls=QTextEdit` 的 Edit
   元素 → `SetFocus` + `SendWait ^v` → `ValuePattern.Value` 回读 **50 码元 / LF=3 / CR·U+2028·NBSP·ZWSP·FF 全
   False / TAB 与高代理 True**，输入区截屏 816×114 为四行统一主题色小字（无大红大字黄底）；另测
   `Clipboard.ContainsData(Html)=True`，**证伪「剪贴板里其实没有 HTML、于是整场冒烟空转」**这一种可能。
   **UIA 冒烟坑（本批实测，登记以免重犯）**：① 起进程后 **8 秒首查 `FindAll(Descendants, Edit)` 得 0、稍后二查
   得 1**——根因未定位（嫌疑是 Qt 的无障碍桥按首个 UIA 请求惰性激活、树尚未建好），别把它当成「输入框没建出来」
   的定论，判据须容错重扫；② Qt 元素的 `Current.IsVisible` 经 PS 读回**空值**，拿它当过滤条件会把唯一那个 Edit
   筛掉（本批第一版即因此 `TARGET=NONE`），改用 `BoundingRectangle` 尺寸判定；③ **`powershell -File … | tail`
   会撞工具超时**——GUI 子进程继承管道写端，bash 要等到应用退出才见 EOF（脚本本身十几秒就跑完了），起 GUI 的
   脚本一律 `> file 2>&1` 重定向再 `cat`，别接管道。**诚实边界**：本批**未**做「粘贴后按 Enter 发送、再核对
   `history.json` 字节」的盘上取证（发送口 `toPlainText()` 与气泡 `setPlainText()` 本批零改动，且回读已证内容
   为纯文本）；light / atomOneDark 两主题未视觉复测。**本批未发布**（无 bump、无 tag、未 cpack）。
   **串钥与 tool_call 参数修复批（本批）实跑登记:** 带夹具 `pass=2838 fail=0 skip=1`、无夹具 `pass=1822 fail=0 skip=35`，
   `kSuiteFloors` 求和 1822（新增整套 `toolcallacc` 25 条、`providerspec` 下界 90→98，其余表项逐字不变）；本批**新增一个套件**，
   三口径 41→42 同步为 42/42/42；25+8 条**全为零夹具恒跑组**故带/不带 `LITE_TEST_TMPROOT` 两形态同增 33
   （1789→1822 / 2805→2838），无夹具侧实跑 1822 与求和 1822 逐条自洽；`LITE_TEST_MIN_PASS` 现值 2302
   本批**未上调**（2838>2302，门禁效力不减，避免逼平赌环境波动，口径同 s18.3/s18.5 批）。**本批修复两处传输层缺陷**：
   ① 多 Provider 串钥——`QOpenAi::sendRequest` 端点按 model 路由、Authorization 却误用全局 `c.token`（多 Provider 下
   请求打到乙家端点却携带甲家 key，轻则静默 401、重则跨商泄露密钥）；凭据装配（`RequestCreds`/`credsForModel`/
   `authorizationHeader`）抽进 `ProviderSpec.h` 纯头单源，头部只能由路由出的 creds 构造，`tst_providerspec` ⑳ 钉住。
   ② SSE tool_call arguments 逐帧全量拼接 O(L²)（50KB 参数 ≈2500 帧 ≈60MB 拷贝全在 GUI 线程）——抽 `ToolCallAccum.h`
   增量缓冲（append 摊销 O(1)、终局一次组装），顺带修复**首帧非空 arguments 双写**（旧接线 `merged = tc` 已含首帧
   arguments、同帧拼接又追加一次；全仓无「刻意保留」登记，属缺陷而非 lcc 对齐偏差）；`tst_toolcallacc` 内嵌旧接线
   参照实现，首帧空/缺席族 300 条确定性序列逐字节等价、首帧非空族断言修复。两者此前都长在 QOpenAi 零直测盲区，
   本批按仓内抽纯头模式纳入 ctest。**本批未发布**（无 bump/tag，`project VERSION` 保持 18.3）。
   **s18.3 多 Provider 批（本批）实跑登记:** 带夹具 `pass=2695 fail=0 skip=1`、无夹具 `pass=1684 fail=0 skip=35`，
   `kSuiteFloors` 求和 1684（新增整套 `providerspec` 90 条、其余表项逐字不变）；本批**新增一个套件**，三口径
   38→39 同步为 39/39/39，90 条**全为零夹具恒跑组**故带/不带 `LITE_TEST_TMPROOT` 两形态同增 90
   （1594→1684 / 2605→2695），无夹具侧实跑 1684 与求和 1684 逐条自洽；`LITE_TEST_MIN_PASS` 现值 2302
   本批**未上调**（2695>2302，门禁效力不减，避免逼平赌环境波动，口径同上批）。**本批排除的假绿风险**：
   改动 `src/AgentConstants.h`（被测试目标 include）后，tests exe 时间戳晚于最新 `src/`+`tests/` 输入，
   确系真重链而非旧产物。**本批新增的 i18n 取证口径（实测，两条都是坑）**：① 两支 `.ts` 必须**同为 377
   message 且 `unfinished=0`**——`zh_CN` 是镜像目录，其 `.qm` 里搜英文 **0 命中才是正确态**（不是缺陷），
   `en_US.qm` 的英文译文须按 UTF-16LE/BE 分别搜（本批 `Manage`/`Service URL is unset` 命中 LE，
   `Add Provider`/`Cannot Save`/`Fetching` 命中 BE），只搜 UTF-8 必全 False；② `lupdate` 的 same-text 启发式
   会留下「已填译文但仍挂 `type="unfinished"`」的条目，`lrelease` 直接跳过它们，故填完**必须按 XML 节点计数
   复核**（`//translation[@type="unfinished"]`、`//message[not(source)]`），不信脚本自报的 filled 数——本批
   正是自报 44 而盘上未动，连续两次把 `zh_CN.ts` 写坏（第二次直接归零）。
   **`.ps1` 脚本编码坑（本批三次踩中，登记为口径）**：`write_file` 落的是 UTF-8 无 BOM，PS 5.1 按 GBK 读
   `.ps1`，中文注释被解码成乱码后**随机吃掉引号/括号**，表象千奇百怪（`src` 被当命令名、「字符串缺少终止符」、
   正则替换返回空串把原件清空）——脚本一律**纯 ASCII**（镜像填充本就不需要中文字面量：译文直接抄 `<source>`），
   且**先写 `.tmp` 在临时件上验 XML、验过才 `Move-Item` 覆盖原件**，杜绝原地截断写把源文件归零。
   **s18.2 本地四段轻量压缩卡批（本批）实跑登记:** 带夹具 `pass=2605 fail=0 skip=1`、无夹具 `pass=1594 fail=0 skip=35`，
   `kSuiteFloors` 求和 1594（只动 `toolnames` 下界 7→16，其余表项不变）；本批**不新增套件**（三口径仍 38/38/38），
   只给 `tst_toolnames` 加 9 条 ⑦ 组断言（新纯头 `CompactStageNames.h` 的四个 UI 伪名契约），零夹具恒跑故带/不带
   `LITE_TEST_TMPROOT` 均满足，无夹具侧实跑 1594 与求和 1594 逐条自洽、本批表项增量 9 恰等于该套件新增静态点 9；
   `LITE_TEST_MIN_PASS` 现值 2302 本批未上调（2605>2302，门禁效力不减，避免逼平赌环境波动）。上一批现值 2302 与
   实跑 2596/1585 原样保留于下句历史链。
   **workflow A+B+C 修复批（本批）实跑登记:** 带夹具 `pass=2596 fail=0 skip=1`、无夹具 `pass=1585 fail=0 skip=35`，`kSuiteFloors` 求和 1585（workflowmanager 下界 118→121、workflowruntime 3 不变）；`LITE_TEST_MIN_PASS` 现值 2302 本批未上调（2596>2302，门禁效力不减，避免逼平赌环境波动）。**现值 `2302`**（s18 子代理上下文压缩批 2259→2302，按本机实跑 2558×0.9≈2302 等量上移——本批
   新增整套 `tst_contexttrim` 48 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足；无夹具侧实跑 1582
   与 `kSuiteFloors` 求和 1582 逐条自洽，本批表项 48 恰等于该套件静态点 48）；上一批现值 `2259`（s18 热力图月份标签去重批 2248→2259，按本机实跑 2510×0.9=2259 等量上移——本批
   `tst_heatmapgrid` 39 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足；无夹具侧实跑 1534
   与 `kSuiteFloors` 求和 1534 逐条自洽，本批表项 39 恰等于该套件无夹具实跑 39（静态点 33，
   `testEveryColumnIsFull` 的 7 条循环判定折进 1 点））；上一批现值 `2248`（s18 一段版本判据批 2226→2248，按本机实跑 2498×0.9≈2248 等量上移——本批
   `tst_updaterules` 198 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足；无夹具侧实跑 1522
   与 `kSuiteFloors` 求和 1522 逐条自洽，本批表项 198 恰等于该套件静态点 198）；上一批现值 `2226`（s17.13.1 三段版本判据批 2209→2226，按本机实跑 2474×0.9≈2226 等量上移——本批给
   `tst_updaterules` 补 19 条三段版本判据、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足；无夹具侧实跑 1498
   与 `kSuiteFloors` 求和 1498 逐条自洽，本批表项 174 恰等于该套件静态点 174）；上一批现值 `2209`
   （s17.12 自更新判据批 2070→2193→2209，按本机实跑 2455×0.9≈2209 等量上移——本批
   `tst_updaterules` 155 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足；无夹具侧实跑 1479
   与 `kSuiteFloors` 求和 1479 逐条自洽，本批表项 155 恰等于该套件静态点 155，进度环分母判据 +18）；上一批现值 `2070`
   （s17.11 项目指令文件批 2025→2070，按本机实跑 2300×0.9≈2070 等量上移——本批新增整套
   `tst_projectinstructions` 49 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足；无夹具侧实跑 1324
   与 `kSuiteFloors` 求和 1324 逐条自洽，本批表项 49 恰等于该套件静态点 49）；上一批现值 `2025`
   （s17.9 会话键算术抽头批 1985→2025，按本机实跑 2251×0.9≈2025 等量上移——本批新增整套
   `tst_sessionkeys` 45 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足）；上一批现值 `1985`
   （s17.9 工具 schema 抽头批 1935→1985，按本机实跑 2206×0.9≈1985 等量上移——本批新增整套
   `tst_toolschema` 55 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足）；上一批现值 `1935`
   （s17.9 记忆判据抽头批 1867→1935，按本机实跑 2151×0.9≈1935 等量上移——本批新增整套
   `tst_memoryrules` 76 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足）；上一批现值 `1867`
   （s17.9 热力图算术抽头批 1843→1867，按本机实跑 2075×0.9≈1867 等量上移——本批新增整套
   `tst_heatmapgrid` 27 条、零夹具恒跑，故带/不带 `LITE_TEST_TMPROOT` 均满足）；
   上一批现值 `1843`（s17.9 工具判据抽头批 1834→1843，按本机实跑 2048×0.9≈1843 等量上移——本批新增 10 条
   `RecoveryRules::isToolFailureText` 断言全挂在恒跑组 `tst_agentrecovery`（该套件 24→34）、不依赖
   `LITE_TEST_TMPROOT`，故可等量上调）；上一批现值 `1834`（s17.9 上下文预算恒等批 1830→1834，按本机实跑
   2038×0.9≈1834 等量上移——该批新增的 4 条 `contextTokenBudgetFrom` identity 断言全挂在恒跑组
   `tst_agentconst`、不依赖 `LITE_TEST_TMPROOT`，故可等量上调）；
   再上一批现值 `1830`（token 紧凑读数批 1800→1830，按本机实跑 2034×0.9≈1830 等量上移——本批新增的 33 条全
   部挂在恒跑组、不依赖 `LITE_TEST_TMPROOT`，故可等量上调）；再上一批现值 `1800`（会话活动热力图批 1720→1800，
   该批新增 `tst_activityledger` 58 条 = 恒跑组 42 + 夹具门控组 16，缺该变量时残 42 条，故下界不得逼到满量附近）；
   再上一批现值 `1720`（压缩转写回放批 1680→1720，按当时实跑 1943×0.9≈1749 取整）；同条里的静态断言点
   `1543` 也已过期——`388c610` 轮 HEAD 复核为 **1868**、s17.8 紧凑读数批 HEAD 复核为 **1954**
   （= 1868 + 热力图批 58 + 本批 28，两批增量均由逐修订复算得，非推算），口径勘误（任何单一口径都不是全量，勿再单独引用）：行首调用点
   = 限定名 `TestHarness::check` **1440**（`388c610` 轮 1354 → 热力图批 1412 → 本批 1440）
   + `using TestHarness::check` 引入后的裸 `check(` **331**
   （新增套件一律走裸调用，只数限定名会少 331）+ 本地 `CHECK(cond)` 宏调用 **183**（`tst_configmerge` 35 /
   `tst_fluconfigutils` 47 / `tst_sessionstore` 101，宏体展开为 `TestHarness::check`，故只数前两样会少 183）。
   宏定义本身不计入：那 3 个套件各有一段 `#define CHECK(cond) \` + 续体 `TestHarness::check(...)`（共 6 行），
   若把续体当调用点会重复计数（虚高值随轮次变：`388c610` 轮 1357、本轮 1443，均比净限定名多那 3 行）；
   注释里的 `CHECK` 字样同样不计。静态点 **低于** 实跑数
   （本轮 1954 vs 2034；`388c610` 轮为 1868 vs 1943）不矛盾：循环/别名展开会让一个调用点跑多条（`tst_goalmanager` 195→209、`tst_settingscache`
   76→89），个别套件反向（条件分支未走到）也正常，实跑数以当轮输出为准。计数须用大小写敏感匹配（PowerShell `-match`
   默认不敏感，会把 `CHECK(` 混进裸 `check(` 得出 514 这类虚高值；`git grep` 对含高位字节的测试文件会漏行，
   以逐行读取为准）。
   另注：上文历史台账里登记的逐套拆分（`tst_fluconfigstore` 18+57、`tst_uiscale` 61 条）是**当时**的实跑值，
   套件此后加过断言——本轮逐套件插桩实跑（带夹具 pass=1943 fail=0 skip=1 / 不带夹具 pass=988 fail=0 skip=34）为
   `tst_fluconfigstore` 75 = 恒跑组 49 + 夹具门控组 26、`tst_fluconfigutils` 47 = 恒跑组 4 + 夹具门控组 43、
   `tst_settingscache` 89 = 恒跑组 35 + 夹具门控组 54、`tst_uiscale` 68 条零夹具；历史条目按「不改历史只登记」
   保留原值，当前口径以上文套件清单为准。


- **搬出 ③（构建节 CPack 条目的逐批数字与更正叙述，591 码元，2026-12-02 追加）:**
  该块在注入窗口**之内**（原 off 8894–9485，591 码元），却整段是逐批实测数字——五个特征串
  （`56,361,719`、`55,858,237`、`74 条目`、`69 条目`、`10 目录条目 + 64 文件`）经台账第一节核对
  **全部已存在**，属双写；而「曾把旧值 75 判成过期台账」的更正叙述台账没有，故整块逐字搬入此处。
  另修一处括号失衡：原「zip`（约 54MB。…」的 `（` 在正文里**从未闭合**（全文件净差 +2 的来源之一），
  压缩版已用 `）` 收口。AGENTS.md 原位只留 durable 判据（分两种产物登记、每次实测重记、校验取 API digest）。
（约 54MB。**条目数分两种产物，必须分开登记**——s17.12 自更新批实测：本地 `cpack` 出包 = **74 条目（10 目录条目 + 64 文件）**，`bin/` 19 + `plugins/` 24 + `translations/` 31，56,361,719 字节；**CI 发布的同名资产 = 69 条目（10 目录 + 59 文件）**，`bin/` 18 + `plugins/` 11 + `translations/` 30，55,858,237 字节。两者不等源于构建环境（本机 Qt/翻译文件与 runner 上的不同），不是打包 bug。本条此前只写「74」并把旧值 75 判成「过期台账」，实为**两种产物各自都对、当时没分开说**，按「文档与实测冲突以实测为准」在此分列。故口径明确为：**本地包数字每次打包按当轮实测重记，不得沿用历史值**；CI 那份（69 条目 / 55,858,237 字节）本轮未复测、维持原登记，其与自更新校验取数的关系见下句（本地字节数从来不是校验依据）。自更新下载校验走的是 **CI 那份**：其 API `size` 与实测下载字节逐字吻合，API `digest` 的 sha256 与下载文件实算哈希完全一致（本机 MATCH=True），故校验依据取 API digest 而非本地包字节数。
- **搬出后的当轮实测:** AGENTS.md 由 122982 码元降至 **91035**（降 31947，26.0%），
  注入窗口 `kProjectInstructionsCharBudget` 仍为 16000，投递率由 13% 升至 **17.6%**。`tests/tst_agentsize.cpp`
  的棘轮上限 `kAgentsSizeRatchet` 按「只准下调」同步收紧 123000→92000。六个必在窗锚点
  （`只在用户本轮明确要求时执行`、`## 关键约定`、`## 发布`、`## 构建`、`ctest`、`MIN_PASS`）首现位置
  全在切点之前，实测仍逐一在窗；`行数口径`（15315）、`断言数口径`（15839）随剪短**首次进入注入
  窗口**，`StreamRate`（16315）仍在窗外。
  断言数与套件数均未变（本批只动两份文档与 `kAgentsSizeRatchet` 一个常量，未增删任何断言），
  `kSuiteFloors` 求和与 CI `LITE_TEST_MIN_PASS=3257` 不动；两形态实跑逐字等于上一批登记
  （带夹具 `pass=3619 fail=0 skip=1`、无夹具 `pass=2603 fail=0 skip=35`）。
- **本批未发布:** 未 bump `project VERSION`、未打 tag、未 cpack。

