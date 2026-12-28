# AGENTS.md — lite-harness

Qt6 桌面 AI 编码代理 harness：LLM 工具主循环、会话、记忆、定时任务，单可执行文件。

> 本文件只放**规则与判据**；逐批实测数字、历史成因、取证过程、批次标签一律进 `docs/agents-ledger.md`（不注入），新增登记写台账末尾。

## 关键约定

- 导航键取 `NavItem.h::NavKey`，页面注册与导航项同键。
- 魔法数字进 `AgentConstants.h`（agent）或 `LayoutConstants.h`（布局），不散落。
- 工具失败折叠为输出字符串交还 LLM，不抛异常、不弹窗（团队/队友/`worktree` 同口径）。
- lcc 注释以 `lcc sXX + hash` 标阶段，`3rdparty/lcc` 不入构建。
- `3rdparty/opencode` 仅为研读另一套 agent harness 的**只读参考副本**：不入构建、不入库、不注册子模块（成因与取证见台账）。勿改回、勿提交其内容、勿写进 `.gitmodules`。
- FluentUI 头在 `3rdparty/FluentUI/{controls,utils}`。
- **日志单源 `FluLogUtils`**：`App.cpp` 在 `QApplication` 后 `mkpath("../log")` + `__init()`，`exec()` 返回后 `__deinit()`（缺它丢末段；`mkpath` 必需，成因见台账）。`LOG_*` 前缀是唯一时间/定位来源，调用点经 `src/LiteLog.h`；测试侧 `LITE_NO_FLU_LOG` 退化 `qDebug().nospace().noquote()`。**写法 `LOG_XXX << …`**（裸写、无括号、无 `.noquote()`），多参数空格靠字面量。级别 `qDebug→DEBUG`/`qInfo→INFO`/`qWarning→WARN`；2 处 `qCritical` 保留（`LOG_ERR` 底层是 `qDebug()`）。每启动一个新文件、无轮转。

## Git 提交
采用中文日志

- **提交信息禁出现未发布版本号与批次标签。** 版本串只在授权发布那轮进 `chore(release)` 与附注 tag；批次索引只写台账，AGENTS.md 与提交信息不得复述、不得自造批次号。

## 发布（tag 与 Release）

- **版本 bump 与 tag 推送属发布动作，只在用户本轮明确要求时执行。** 批次完成、`ctest` 全绿、`cpack` 出包、标签连号都不构成授权；「要作为发布物须先 bump」是条件句。未授权时只提交代码与文档，`project VERSION` 不动、包名沿用旧串，台账写「本批未发布」。
- **升版本：行为一行，文档必须 grep。** 单源 CMake `project(lite-harness VERSION <数字段>)`，`LITE_VERSION` 与 `CPACK_PACKAGE_FILE_NAME` 由 `${PROJECT_VERSION}` 派生；代码禁硬编码，`s` 前缀不进 CMake 字段。改完 `git grep -n "<旧数字段>" -- . ':(exclude)3rdparty' ':(exclude)build'` 逐处同步文档示例。
- **tag 名 `s<数字段>`**；CI 过滤 `v*`/`s*`。**发新段数 tag 前必须确认 `UpdateRules::parseVersion` 已接受该段数**，否则实例静默失去自更新通道（显示「已是最新」不报错，冒烟测不出）。批次标签≠发布号，折叠只在授权那轮。
- **发布流程（无授权整条不启动）：** ① 改 `project VERSION` + grep 同步 → ② 全量 Release 构建（勿 `--target`）+ `ctest` 全绿 + `cpack`，核对 zip 名；核对 **exe 内 UTF-16 命中 `s<版本>`、旧版本零残留**（`QStringLiteral` 存 UTF-16，只搜 ASCII 会假报未找到）→ ③ 跑 `docs/doc.md` 清单篇 P0（按改动面选 P1）→ ④ 提交（写明 bump）→ ⑤ **`git tag -a`（必须附注）** + `git push origin s<版本>`（轻量 tag 被 CI throw）。
- **tag 推送即公开发布，不可撤回：** `upload-release-action` 对不存在的 Release 自动创建且 `overwrite: true`。故 tag 只在 main 已绿、包已核对后打；打错删 tag 重打，但已上传资产需手动清理。分支 push 不发布。
- **Release 标题/简介单源 = 附注 tag 正文：** CI 读 `%(contents)` 喂 `body`，标题 `lite-harness <tag>`。简介：首行定位 → `### 相对 <上一版> 的变更` + `**分组**`/`- 条目` → `### 产物`；**不写 H1**。
- **`###` 标题必须配 `--cleanup=verbatim`**（`git tag -a -F` 默认把行首 `#` 当注释剥掉）。打完**读回校验**，用**字符数**比，断言 `### 产物` 与 `### 相对 <上一版> 的变更` 仍在再推。

## 构建

- **工具链:** Qt 6.9.0 + MSVC 2022 + CMake 3.20+，C++17，仅 Windows；`CMAKE_PREFIX_PATH=C:\Qt\6.9.0\msvc2022_64`。
- **构建工具不在 PATH:** 从 `build/CMakeCache.txt` 取 `CMAKE_COMMAND`，`ctest`/`cpack` 同目录、勿写死。
- **目录/输出:** `build/`（`lite-harness.sln`）→ `build/bin/lite-harness.exe`。
- **编译:** `/W4 /utf-8`（无 `/WX`）；仅链 Qt6 Widgets/Svg/Network + FluentUI::Controls/Utils，另需 LinguistTools。
- **必须全目标**（勿 `--target` 单跑）：FluentUI install 规则 configure 期入全树清单，缺 cmark.exe 等即 cpack `file(INSTALL)` 硬错误。**死重裁剪（勿改回）**：`set(BUILD_GALLERY OFF)` 置于 FluentUI `add_subdirectory` 之前；examples 根侧设 `EXCLUDE_FROM_ALL`（`if (TARGET)` 卫兵）。
- **CI:** `.github/workflows/Windows-Qt6.9.0.yml`（push/PR 按 paths 触发构建+ctest+cpack；`v*`/`s*` tag 同流水线上传 zip）；`branches`/`tags` 必须同写。
- **前置:** `git submodule update --init 3rdparty/FluentUI`（必需）；`3rdparty/lcc` 不参与构建。
- **打包（唯一部署路径）:** `LITE_PACKAGE` 默认 ON；`cpack --config build/CPackConfig.cmake -B build`（`--config` 必带）→ `build/lite-harness-s<版本>-win64.zip`。**条目数分本地包与 CI 资产两产物，分开登记、每次实测重记**；自更新校验取 CI 资产 API `digest`。顶层 `bin/`= exe+Qt 运行时+VC 库+qt.conf，根级 `plugins/`+`translations/`。机制：① windeployqt 固定 `--dir . --libdir bin`，exe 故须 `RUNTIME DESTINATION bin`；② FluentUI 子项目在同一 staging 注册 install，根级 `install(CODE)` 整删垃圾 + 删 `bin/` 内非 lite-harness.exe；③ 根尾后发 install 覆盖才生效；④ cpack 不触发编译，staging 取 `build/bin/` 当前 exe。
- **链接坑:** Debug/Release 共用 `build/bin/`；运行中 exe 占文件 → LNK1168，重链前结束占用进程（**按路径过滤，绝不按名**，理由见台账；精确命令见台账）。清 `cl`/`msbuild`/`link`/`vctip` 须确认该轮结束后，否则可能杀掉在途构建。
- **后台构建终局可能不投递:** 不等 `task_notification`；核验 `cl`/`msbuild`/`link`/`vctip`/`cmake` 清空、exe/obj 时间戳更新到本轮，再跑 `ctest`；`Select-Object -Last N` 吞中间输出，看进度 `*> build/rel-build.log` + `Get-Content -Wait`。
- **源文件收集:** `file(GLOB CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")` + `GLOB_RECURSE "stylesheet/*.qss"`；新增无需改 CMakeLists，但 GLOB 只在 configure 期求值——新增 `.cpp` 后先重配置，否则链接期 unresolved external。
- **手工回归:** 冒烟清单 `docs/doc.md` 第三部分（`#checklist`），按改动面选 P0/P1/P2。
- **冒烟起法:** 起 exe 用 `[System.Diagnostics.Process]::Start` + `UseShellExecute=$false`（为何不用 `Start-Process` 见台账），Qt bin 注入 PATH。UIA：`FluPushButton` 可 Invoke；**导航项是 Text 节点，Invoke 不切页，须坐标点击**；截屏 `CopyFromScreen`；关窗 `WindowPattern.Close()`。

## 测试（tests/ + ctest）

- **机制:** `tests/` 纯函数单测；`LITE_TESTS` 默认 ON → `enable_testing()` + `file(GLOB tests/*.cpp CONFIGURE_DEPENDS)` + 单一 `add_test(NAME lite-harness-tests)`；产物 `build/tests/lite-harness-tests.exe`（与 `bin/` 分开，不被打包/清理误删）；测试目标只链 `Qt6::Core`。
- **本地跑:** `cmake --build build --config Release --target lite-harness-tests`，设 `$env:LITE_TEST_TMPROOT`（**必须以 `tmp-test` 结尾**、**必须落在仓库构建树内**如 `build/tmp-test`——仓库外被本机安全策略拦截，逐套件 SKIP），再 `ctest --test-dir build -C Release --output-on-failure`（需 Qt bin 在 PATH）。变量缺失/尾缀不对时十三个夹具套件 SKIP 且不计失败。
- **ctest 必须在 build 目录跑，否则假绿:** 在根目录跑 `ctest -C Release` 报 `No tests were found!!!` 且**退出码 0**。核验须见 `1/1 Test #1: lite-harness-tests`，**光看退出码必被骗**。
- **CI 门禁:** 构建后、打包前；注入 `LITE_TEST_TMPROOT` 与 `LITE_TEST_MIN_PASS`（断言下界，`tests/main.cpp` 判定——SKIP 不产生断言也不报失败，下界防假绿）；`TIMEOUT 600`。
- **新增套件:** `tests/tst_<模块>.cpp` 暴露 `int tst_<模块>()`（`TestHarness::check`、返回本套件失败数），`tests/main.cpp` 加一行；GLOB 自动纳入。测试直接 `#include` 生产头。
- **骨架取舍:** 不引 `Qt6::Test`/moc；`check` 失败不中断；计数用 C++17 inline 函数内 static。
- **三条 durable:** ① 气泡账本守「视图分配不碰账本 / 取视图先于写账本 / 置空视图必配清零账本」；② 带非 QtCore 依赖的 TU 不得为凑覆盖率塞进测试目标，先抽纯头；③ **勿高估覆盖面**——`AgentLoop` 家族主循环执行接线本体仍零覆盖（17 TU 带 moc 链 Qt6::Network，判据抽头是唯一入表路径）；判据面已全部落表：`SubAgent`/`TeammateRuntime`/`QOpenAi`/AgentLoop 工具读侧与 SKILL.md 判据已抽纯头（`SubAgentRules.h`/`TeammateRules.h`/`QOpenAiRules.h`/`ToolCallRules.h`/`SkillRules.h`，tst_subagentrules/tst_teamrules/tst_qopenairules/tst_toolcallrules/tst_skillrules 直测），薄壳本体不再单列零覆盖，靠编译期等价 + 冒烟 + 清单篇。套件/断言数见台账。
- **行数口径:** `Get-Content` 默认按 GBK 解码无 BOM UTF-8，中文尾字节吞 `0x0A` 并两行。**登记行数须用 `-Encoding UTF8` 或 `[IO.File]::ReadAllLines`，并与 LF 字节计数交叉验证**。
- **断言数口径:** 提交信息只写实跑数，静态点数（`check` 调用点）须另标、不可混写；推算链不得当实跑。**CI 下界留约 10% 余量**，勿逼到满量（夹具缺 TMPROOT 整组 SKIP 会误红）。
- **StreamRate 两层口径:** 聚合与 last 归属是两件事。`Meter::beginTurn()` 每请求置位、**只降级归属不清账**；纯 tool_calls 回合无增量起点时 last 仍是上一个可定窗，UI 措辞必须说「上一可定窗」而非「本轮」。文案走 `tr()`，措辞分叉即新词条——跑 `scripts/update-i18n.ps1`（不是 `update_i18n` 陷阱目标）。
## 架构（src/）

> 模块定位见下；**依赖图、17 TU 职责地图、工具归属、数据流、目录布局、技术债、落位决策树**见 [docs/doc.md](docs/doc.md) 第二部分（`#architecture`）——改结构须同步它。

### Agent 核心链

- **AgentLoop** — 主循环 + 31 工具（`ToolNames.h` 唯一来源）。权限门 bash 硬拒表 + ASK + **「本会话允许」**（`m_sessionAskAllowed` 键 `askAllowedKey(toolName, reason)`，门位在 `executeTool` 的 ASK 识别处，放行即 `gate.clear()` 续走；`resolvePermission(bool, bool remember)` 新重载、旧签名转发；`SubAgent::setAskAllowed` 注入谓词与登记回调共用同一张表；纯内存随会话销毁、stop 不清；deny 走无前缀拦截串不经 ASK、天然不受影响）；**异步回合 fail-closed**（返 `asyncApprovalDenied()` 定值拒）；`permissionApproval` 关闭只撤询问门，deny 表与 workflow 硬拒不变。max_tokens 两拍（8000→16000、续打 ≤2）；流错误终局 append `"[Error] "+msg`。`workflow`/`web_fetch`/`web_search` 第三/第四/第五异步特判，取消零 emit、半批 `"(stopped)"` 直写历史。`estimatedContextTokens()` 单源；`appendActivityLedger` 落 `.activity/daily.json`；`run(msg, images)` 无附件时 content 纯串、`expandForWire` 只改副本。
- **提示词单源与注入块** — `makeSystemPrompt` 静态化；每轮变化的数据**严禁写回 system**，由 `makeContextInjection` 生成 `<agent_context>` 随 payload 尾部下发。**第 0 段 = 项目指令索引**：`<workDir>/AGENTS.md` → `<configRoot>/AGENTS.md` **命中即止不叠加**，命中即拆到会话 `.agents/`（索引 + 模块文件，切分判据单源 `AgentsSplit.h`），**只注入索引**（`kAgentsIndexCharBudget = 4000`），模块按需 `read_file`；拆分/写盘失败回退整份注入（`kProjectInstructionsCharBudget = 16000` 截断并标注 `first N of M characters shown`）；**仅主循环生效**。system 尾部「Tools and workspace」「Communication」两段系对照 opencode system.txt 借鉴的静态声明（专用工具优先于 bash、edit_file 多处命中即拒、未由本代理产生的改动先读再删、GFM 渲染契约、`<agent_context>`/`<task_notification>` 为宿主代注入非用户原话）；行为纪律 bullet 与中文机制段不随借鉴改动。`createToolsDefinition` 与本段属**禁翻区**；workflow 信封单源 `WorkflowManager::toolInfo()`。
- **QOpenAi** — `ChatStream` SSE + `AsyncRequest`（done 恒一次/取消静默/超时兜底）。429/5xx 指数退避（1s…64s，`maxRetries` 默认 2、界 0~5，**无抖动**）；idle 60s 转可重试、同一预算；529 连续 2 次且配 `fallbackModelId` → 换 model；**可重试判定先于 4xx 分支**。**usage 捕获先于 choices 检查**；`kUsageGraceMs`(1500ms) 单次宽限。
- **TaskStore** — 每任务 `.task/task_<hex8>.json`，每次操作直读盘；失败折叠为字符串。租约版 claim 六门 / complete 后**不退租** / `Claimed ` 承重前缀。
- **SubAgent** — `task` 子代理：全新上下文、只回最终文本、预算 `maxToolIterations`；仅 read/write/edit/glob + bash 异步。压缩共用 `ContextTrim.h`（主动 4/5、`keepHead=2`；溢出 400 反应式恰一次/回合）。
- **BashRunner** — bash 执行单源（危险检测/截断/超时终态/QProcess）。
- **BackgroundTasksManager** — `run_in_background` 严格布尔，结果以 `<task_notification>` 注入下回合；`hasPending()` 挂 1s tick 作第 4 事件源。成功占位逐字 `[Background task %1 started] Result will arrive as a task_notification.`；失败串 `Error: Failed to start background task: %1`。
- **CronSchedulerManager** — 7 段表达式（周 0=周日），`scheduled_tasks.json`，1s 轮询（**epoch 整秒轴**）；60s 回看封顶（挂起 >60s 跨过触发点不补，登记不修）。`*/N` 用 `(value - fieldMin) % N`；`preprocessCronField` 是 validateCron 与 cronMatches 的**单源预处理**。**已裁决不动**：dow 仍 0=周日（裁决成因与旧台账处置见台账）。
- **CompactManager** — 五段管线 + 溢出反应式。**摘要失败/超时 → 放弃替换、原样保留历史**，仍发 `Error: ` 终态卡。**本地四段各一张轻量卡、不合并**（伪名取 `CompactStageNames.h`，**不入** `ToolNames.h`）；发卡判据 = 本段改动计数 >0。**红线**：`prepareAsync` 顺序/阈值/`done` 语义零改动。**阈值走 token 域**（口径见「数据与路径」），估算单源 `CompactTokens.h`。本 TU 依赖 `AsyncRequest`，**不得**塞进测试目标。**重启回放**：沿 `Full transcript:` 行读回，**只读**不写 `m_messages`；路径必须在 `.transcripts/` 直下且形如 `transcript_*.jsonl`；失败/坏行/环/超 8 层保留摘要降级。**日志**：入口观测点 `LOG_DEBUG`，`LOG_INFO` 归零。
- **MemoryManager** — `.memory/`（MEMORY.md 索引 + slug.md）；沉淀、召回（→ 注入块，system 不随召回变动）、整理（阈值重写带快照回滚）。
- **Agent Teams 引擎群** — `MessageBus`（`.mailboxes/<name>.jsonl` 破坏性读 = at-most-once、三重 fail-closed 路径门）、`WorktreeManager`（十门创建/五门移除、分支永留、remove 非工具）、`AgentTeamsManager`（Lead 7 工具 + 五本账全内存 + 11/8/4 协议门，门翻转只在队友侧）、`TeammateRuntime`（2s 心跳无头状态机，`turnRequested` 驱动、`deliverTurnResult()` 回填，零线程）。
- **McpManager** — 非 QObject：`connect_mcp` + 拼名（`mcp__{server}__{tool}`，≤64）+ 每轮 `assemble` 原子替换（origins 碰撞检测，失败保上次）+ 策略表 allow/confirm 缺省 fail-closed；动态 `mcp__` 不入 `ToolNames.h`/静态 schema；stdio 注册表由 config `app/mcpServers` 灌入，**握手成功走 `finishConnect` 不销毁进程**（`connectFired`/`alive`/`settled` 三 latch 勿合并，否则 tools/call 恒被拒）。Lead 独占。
- **WorkflowManager / WorkflowRuntime** — `WorkflowManager` 非 QObject：注册表（唯一条目 `review-changes`）/ journal（`.workflows/<runId>.journal.jsonl` 逐行追加 + resume 校验）/ AGENT_CAP / CONCURRENCY / runId 原子预留 / QSaveFile 快照 / 进程内抢占集合（跨进程锁不采=偏差，取值见 doc.md）；`setStoreDir` 推 `<会话根>/.workflows`（自愈在各入口内联 `mkpath`，**没有** `ensureStoreDirs`）。`WorkflowRuntime` 非 QObject、槽用 shared_ptr：六原语事件驱动（`singleShot(0)` 续跑）；HIT 脏缓存拒用 / MISS schema 唯一一次重试 / resume 四闸先于 journal 截断。
- **AgentLoopTeam.cpp** — 六注入装配、`leadToolCwd` 租约感知 cwd、`tryDeliverTeamEvents` 空闲唤醒收割（1s 节拍、先于 cron）、`settleTeamOnExit`。**析构期红线：`settleTeamOnExit` 内禁 emit 任何信号**（直连槽即 UB）。
- **AgentLoopWorkflow.cpp** — `startWorkflowRun`：单飞卫兵 + `WorkflowRuntime` 槽（shared_ptr）+ 待决 toolCall；runner 桥 `AsyncRequest::sendText`（max_tokens 2000，无 usage=偏差）。`cancelActiveWorkflow` 先清槽→requestCancel→在途 cancel→半批 `"(stopped)"`，**零 emit**。权限门 Hooks 三态（deny 定值 `"Permission denied by host policy"` / confirm 卡 + 异步拒 / allow），门位在 mcp__ 门后。
- **GoalManager / GoalRules / AgentLoopGoal.cpp** — goal 是**会话级 Stop 闸门、非工具**：`ToolNames.h` 零改动，唯一入口 `/goal`。最多一个 active goal；`GoalManager` 非 QObject（**账本纯内存不落盘**）。`gateGoalTerminal` 插桩（`m_messages.append` 之后、`triggerStopHooks` 之前；无 goal 首行短路=字节等价红线）。`stopGate` 三出口：无 goal→Allow；`has_running()`→Defer（**0 次评估器调用**）；否则 NeedEval（评估器经 `AsyncRequest`，三级回退与 `max_tokens` 见 doc.md）。Block 回灌续跑；其余四终局 emit `goalNotice`。**三出口都停下交还用户，goal 保持 active、不标完成、不静默清除**。`consecutiveBlocks` per-用户回合归零；**代际守卫** + 单飞锁存。

### 会话层

- **SessionStore** — 索引并入 `config.json` 键 **`app/sessions`**。**读写一律经 `SettingsCache::Reader`**，**严禁裸 `QSaveFile` 整文件重写**（同文件三个写侧 owner）。`migrateLegacyIndex()` 四分支顺序不可颠倒：无旧文件返 0；目标键已是列表只删残留**绝不回写**；解析不出数组则保留返 -1、不写空表；写成功且回读条数一致才删旧文件。
- **SessionRegistry** — 导航 key ? 反查表 + 右键监听映射；QPointer 观察、零所有权。

### 单源常量 / 纯头

- **AgentConstants.h** — 模型清单经 `textValue()`（ini 落 `QStringList`、json 落 `QVariantList`，`toString()` 都是空串，禁裸用）；**两套清单并存**：`modelOptions()` 裸名跨家去重（供按裸名展示/剪枝的旧消费点），`modelRefs()` ref 清单（providers 非空表 → `allModelRefs` **不跨家去重**，否则回落裸名 = legacy，下拉候选取这套）；`modelDisplayFor(ref)` 转友好显示名（委托 `ProviderSpec::dropdownLabelForRef`）；`contextTokenBudgetFor(model)` 入参可为 ref，先 `bareNameOfRef` 还原。含恢复/goal 常量组、`contextCharLimitValue()`、`permissionApprovalEnabled()`（缺省 true）、数据目录名（清单见「数据与路径」节）+ `{lead,agent}`。**数据目录名拼法不可改**。
- **LayoutConstants.h** — `kNavWidth`=225 / `kPageVMargin`=35 与 `kHeroVMargin`=24 / `kColGap`=15。**禁在消费点重抄字面量**。
- **NavItem.h** — 导航键 + NavItem。**ToolNames.h** — 31 工具名 + `MCP_PREFIX`。**ToolTagKind.h** — 工具→样式标签。
- **BashDenyList.h** — bash 硬拒表单源（`AgentLoopDetail::bashDenyList`，15 条 = lcc 7 条逐字 parity + lite 8 条 PowerShell 追加），header-only 仅 QtCore，经 `AgentLoopInternal.h` 引入、权限门/主循环 bash/子代理/队友四方共用；表内容由 `tst_bashrunner` ⑪ 组直测（条目/顺序/无空串无重复/追加项各命中/`--encoding`·`Format-Table`·`cipher /c` 误伤面）。删改条目前先看表内注释的追加判据。
- **LineEnding.h** — **匹配域归一到 LF、写回域按文件主导行尾还原**；两级匹配底座是 `replaceLimited`（`replaceOnce` 与 `replaceAll` 共用，分叉只留在一层——报的命中数与真换的处数才不可能失配）。**`edit_file` 五道防线**：空 `old_string` 拒绝；体量上限 `kEditFileMaxBytes`(5MB) 且不部分写；**多处命中拒绝**（有意偏离 lcc 的静默替换第一处），除非 `replace_all` 走**严格布尔**授权（`toBool()` 对字符串 `"false"` 也返真，那会让「明确说不全替」变成不可逆的批量全替）；前置 `old==new` 短路；后置 `edited==text` 无变化检——后两道必须放在**快照之前**，否则空转也吃 `kCheckpointMaxPerFile` 额度。**UTF-8 BOM 也归本头**（`bom()`/`hasBom()`，字节级保真与行尾保真同域）：`edit_file` 早已摘出补回而 `write_file` 曾会丢，同一工具族不得两种编码行为；判定必须在 `fromUtf8` **解码之前**按原始字节做（解码会吃掉 BOM）。
- **EditMissHint.h** — edit_file **失配时**的定位判据单源（零 IO；`runEditFileIn` 只在失配分支接线）。**归一化只进比较域、绝不进写回域**——写回字节仍只由 `LineEnding` 决定（opencode 把同形字符归一同时用在匹配上，为此另写偏移二分查找，lite 不跟）。投票定位**过半数一致才认**——猜错的定位比不提示更费轮次；纯符号行不投票（源码里 `}` 海量重复即噪声主导）。「已应用」提示的包含判定用 `normalize` 而**不用** `key`：**空白差异就宣称已应用是假提示**，模型会据此放弃一次本可成功的编辑。提示必须带 `read_file offset=N` next 指针——**lite 的 read_file 不带行号**，裸行号是无处对齐的悬空数字（照搬 opencode 的行号口径即错）。折叠面守边界：全角减号 U+FF0D 刻意不折叠，折叠面越宽「最像」越接近「谁都不像」。
- **EncodingGuard.h** — 文本编码合法性判据单源（零 IO）：`isWholeFileUtf8`（整读场景）与 `isWindowUtf8`（窗口/采样场景）都是 **BOM 先剥再往返**——`fromUtf8` 会吃掉前导 BOM，不剥则带 BOM 的合法文件被误判非 UTF-8。窗口口径多一步**截断尾剥离**：分页窗口与探测样本会在多字节字符中间截断，尾部半个序列解码出伪 U+FFFD，不剥会把「合法文件 + 窗口边界截断」误判非 UTF-8（read 每页挂警告、write 拒写，误判即功能性事故）。两口径刻意不同：整文件以裸前导结尾就是非法（前导必有续字节），窗口尾部可能是截断、剥。剥离层**不越权修复**：4 连续续字节 / 非法前导 0xF8+ 原样交往返判。**三面分工**：edit_file 拒绝（写回破坏性）/ read_file 警告不拒绝（只读无破坏，但模型必须知道内容受损；警告串**不得含 `Error:` 前缀**——警告不是失败，isToolFailure 会把可读内容当工具错误处理）/ write_file 拒绝覆盖（转码即越界修改，措辞如实注明「头部采样判定」，出路 = bash 转码或删除重建）；**禁再内联 `toUtf8() !=` 比较**（双写源会静默失配）。
- **ReadPaging.h** — read_file 分页判据单源（零 IO，`runReadFileIn` 只交字节，读哪几行/怎么标注全在纯头；抽头先例同 `GrepSearch.h`）。**每条截断措辞必须带可操作的 `offset=N` next 指针**——只报「还有 N 行」等于把数行的活推回模型；失败族（扫描预算超支 / 二进制拒读）走 `Error:` 前缀（`isToolFailure` 判据）。二进制拒读复用 `GrepSearch::isBinarySample`，**禁另立嗅探**。页额度三常量（行数 / 超长行摘录 / 扫描预算）进 `AgentConstants.h`，扫描预算是零线程纪律的延伸——无界扫描 = 主线程冻结，超预算必须折叠为可见说明而非静默截尾。
- **AgentRecovery.h** — `continuationPrompt()`/`asyncApprovalDenied()` 是承重措辞（禁翻区），改文案须同步 `tst_agentrecovery`、`isToolFailure` 的 `startsWith("Permission denied")` 与 TeammateRuntime 镜像。
- **StreamRate.h** — **三条不可混口径**：分母 t1→t2 **不含 TTFT**；无增量起点即窗口作废；聚合 = Σtokens ÷ ΣgenerationMs，**不是**速率算术平均。空账整行隐藏。
- **GoalRules.h** — 七决策 + `isClearAlias` 六词 + 契约串族（禁翻区）。**`parseEvaluatorJson` 六门**：剥 code fence 在最前，**顶层标量探针**拆门2/门3。`transcriptText`：最新一条独占超限就地插 `\n...[middle omitted]...\n`（头 3/4 + 尾 1/4）；其余旧条目超限**不进**而非截断。
- **WebRules.h / WebMarkdown.h / WebFetcher / AgentLoopWeb.cpp** — `WebRules.h`（零 IO）：URL 归一、**字面 IP SSRF 门**（IPv4 零填充/十进制；IPv6 `::1`/`::`/`fc00::/7`/`fe80::/10`/内嵌 v4）、重定向逐跳过门且 https→http 拒收（≤5）、双闸（2MiB / 20000）、魔数嗅探**未知即不可读**、抓取身份三头。`WebMarkdown.h`（零 IO）HTML→Markdown 单源，**空产出回落 `htmlToText`**。`WebFetcher` 链 Qt6::Network，**不得**进测试目标；`WebFetchDecide.h` 另持声明长度预检与 `cf-mitigated` 换 UA **恰一次**；**总超时预算跨跳续跑**。`startWebFetch` + `cancelActiveWebFetch`（零 emit）。**权限门刻意不接**（只读 GET）。`web_search` 同形挂网络批：判据单源 `WebSearchRules.h`（状态分级 + `Retry-After`、`published`），**空 provider 默认 open-websearch daemon**，三家缺键仍 fail-closed，Lead 独占、不跟随重定向。`web_fetch` 的 `format` 参数经 `formatFromArg`：**仅字面 `html` 命中**原样交付（解码后不丢标签、仍过字节/字符闸），其余一切（拼错/空/非字符串）落 markdown **不拒**；`WebSearch::Request` 收 `QVector<RequestSpec>`（主机 + 可选备机）：备机三键 `webSearchFallbackProvider`/`webSearchFallbackEndpoint`/`webSearchFallbackApiKey`，**空 = 无备机**（刻意不落默认 daemon）、配了不完整 fail-closed 点名备机键；主机 **429/5xx 才切**（`shouldFallback`：401/403/4xx/无响应切换修不了）且**恰一次**、总超时预算跨次续跑，终局 `withFallbackNote` 同行说出主机状态与备机失败、`Error: ` 前缀恰一个。`WebEncoding.h`（零 IO，真实调 kernel32 `MultiByteToWideChar`）按**声明**转码：BOM > HTTP `charset` > `<meta charset>`（前 4096 字节）> UTF-8，严格先行、宽松产出受损超八分之一即**回落 UTF-8 不编造**；`<windows.h>` 须在 `Stringapiset.h` 前（架构宏）且紧跟 `#undef far/near`。`WebMarkdown::selectContent` 是转换**前置步**（转换器零改动）：丢 `nav`/`aside`/`footer`、优先 `<main>` 再 `<article>`，**配不上闭合就不丢**（故不入 `isOmitted`——那条路径未闭合会抑制到 EOF），`<header>` 刻意保留；`format=html` 原样交付不走它。
- **LitePaths.h** — **唯一存储根** `configRootFor(exeDir)` = `QDir::cleanPath(exeDir + "/../config")`（空入参返空串绝不猜根），无参 `configRoot()` 无实例当场 `Q_ASSERT`。派生 `configFilePathFor`/`storeRootFor`/`sessionsRootFor`/`skillsDirFor`/`commandsDirFor`/`agentsFileFor`+`globalAgentsFile`/`update*`/`sessionDataRootFor`/`sessionAgentsDirFor`+`sessionAgentsIndexFor`（各派生语义见 doc.md；会话级 `.agents/` 字面量与 `AgentConstants::kAgentsDirName` 交叉断言同源）。**`.lite-harness` 中间层只在本头拼一次**（`tst_litepaths` 钉次数）。
- **AgentPathGuard.h::isWithinSandboxRoots** — ① **分隔符边界**（只认 `root + '/'` 或相等，纯 `startsWith` 放行 `work-evil`）；② **大小写不敏感**但不越界；③ **fail-closed**（空根集合拒一切）。调用方 `sandboxRoots(toolCwd)` = `{toolCwd, sessionDataRoot()}`——**第二根是会话数据根**。
- **ActivityLedger.h** — `dateKey`/`dateFromKey` **严格 ISO 口径**（10 字符、破折号第 4/7 位、全数字、`isValid()`——`QDate::fromString` 对 `2026/11/07` 宽松接受）；`readDaily` 脏文件降级空表；`writeDaily` 走 `QSaveFile`；`levelForTokens` 五档固定值不落配置。
- **MemoryRules.h** — 八判据 + helper 全部**具名 namespace 且 `inline`**（匿名 ns 让本头外调用点够不着且每 TU 各持一份）。
- **ProjectInstructions.h / AgentsSplit.h** — `candidatesFor` 两级顺序（工程根在前、空根跳过）、`selectExisting` 命中即止（`std::function` 注入、零 IO）、`formatSection`/`formatIndexSection`（空 path/正文/全空白返空串；超限下发前缀并标注）；`AgentsSplit` 围栏状态机切分、slug（中文关键词→英文，无词回退 `module-NN`）、索引/模块渲染、单模块截断。**绝不 include `AgentLoop.h`**。
- **UpdateRules.h** — `parseVersion`/`compareVersions`（**数值段比较**，缺段按 0；**出参个数即形态宽度**，两指调用方遇三段一律拒）、`digestMatches`（**缺校验和即拒换体的 fail-closed**）、`normalizeEntryPath`/`mapEntryToInstallRel`（zip-slip：`..`/绝对路径/盘符全拒；顶层白名单 `bin/plugins/translations`；目录条目判**原始串**）、`planSwap`/`rollbackOrder`/`cleanupOrder`（**任一条目落不进白名单即整批作废**；回滚逆序、清理正序）、`writeMarker`/`isDeletableBackupPath`（**一条不可删即整体 invalid**）、`shouldCleanResidue`（版本闸门）、`userAgentFor`（UA 硬要求）、`progressPercentOrUnknown`（**分母单源**：`total<=0` 或 `received<0` 回 -1，绝不拿 0 当分母）、`canSelfUpdate`/`refusalReason`（exe 旁无 `Qt6Core.dll` 即拒）。**定义顺序硬约束**：`backupSuffix`/`normalizeEntryPath` 先于使用者。
- **ToolSchema.h** — 28 个；`makeTool` 只支持平铺参数并**恒写 `required`**。**绝不 include `AgentLoop.h`**。
- **SessionKeys.h** — `keyForSeq`/`keyForDataId`（键常量沿用 `NavKey::SessionKeyFmt`/`SessionPrefix`）、`seqFromKey`（只认无前导零）、`isGeneratedDataId`（8 位小写 hex）、`collidesWithSeqKey`。**只算键、不改行为**。
- **ContextTrim.h** — **配对不变量**：assistant 带 `tool_calls` 必须连同其后连续 tool 结果整组删（孤立删即上游 400）；孤立 tool 跳过；只删不重组；前 `keepHead` 条恒保留。
- **CompactStageNames.h** — 四段伪名。**刻意不入 `ToolNames.h`**（否则重合断言红），但**也不散写字面量**（发射侧与 `ToolBlock` 标题表共用）。映射恒 `other`。
- **ProviderSpec.h** — **`effectiveProviders` 旧三键回落判据是「表空」而非「键缺失」**（判错会让删空 providers 后凭据静默丢失）；**`route` 大小写敏感**、查无返 **-1**；`parseModelsResponse` 三形态、坏 JSON 给空表；`upsertProvider`/`removeProvider` 等一律**返回新表、不改入参**。**模型 ref 单源**：`makeModelRef`/`parseModelRef`/`bareNameOfRef` 拼解 `providerId/裸名`——providerId 恒 `p-`+8 hex 定长 10，故**从左侧定长切**、裸名可含 `/`；不满足该形态一律判 **legacy 裸名**。**非规范 id（含合成行的 `legacy`）不得进 ref**：形态判据单源 `isProviderIdConforming`（`parseModelRef` 与 `allModelRefs` 共用），`allModelRefs` 只给它认可的 id 拼前缀，否则整串会被当裸名原样发到 wire。`allModelRefs` 摊平**不跨家去重**；`routeRef`/`credsForRef` 先按 providerId 精确命中、查无回落 `route()` 首个命中；`dropdownLabelForRef` 是**显示口径单源**「providerName/裸名」（无空格）。**跨服务商同名合法**（跨家拦截与 `duplicate-model:` 机器码已移除，连带后果见台账）。`orphanedModels(remaining, candidates)` 是**剪共享裸名记录前的判据单源**（某裸名在整张表里是否已无消费方）。
- **ModelListFetcher.h/.cpp** — **普通 TU、不进测试目标**。**坑：** 新增 `.cpp` 靠 GLOB 自动纳入，但 GLOB 只在 configure 期求值——直接 `cmake --build` 可能不编它，链接期才炸。**parent 即生命周期锚**。
- **ModelPrefs.h** — effort 四档 `low/medium/high/xhigh`；window 0~1M 钳位（0=未设回落全局）；**布尔只认严格 Bool**；`thinkingParams` 开=`enable_thinking`+`reasoning_effort`、**关=仅 `enable_thinking:false` 不带 effort**。窗口覆盖经 `contextTokenBudgetFor(model)`（**禁直调 `contextTokenBudget()`**）。**偏好恒按裸名键**（同名模型跨服务商共享一份）：`prefsFor`/`contextTokenBudgetFor` 入参可能是 ref，先 `bareNameOfRef` 还原再查。
- **ScrollSettle.h** — **只守本页算术、不守 Qt 内部时序**（守它的是独立探针）。
- **AppIcon.h** — 真值唯一在 `res/LiteHarness.svg`；`pixmap` 按主屏 DPR 现渲染。**取图标一律经本头，禁裸 `QIcon(":/res/…")`**。
- **PasteText.h + PlainPasteTextEdit.h/.cpp** — `normalize()` 只做**不可见字符**归一：CRLF/落单 CR/U+2028/U+2029 → **单** LF（CR 支必须**前瞻**）；剥 NUL 与 C0（只留 TAB/LF；U+000B/U+000C **剥离而非转 LF**）；剥 U+00AD/U+200B/U+200E·200F/U+2060/U+FEFF/U+007F；NBSP 族转 ASCII 空格。**三类保留项勿「顺手统一」**：U+3000、U+200C/U+200D、U+0009 TAB。**刻意不做内容整形**（不折叠空行、不裁行尾空白、不设体量上限——均有否定式断言）。`PlainPasteTextEdit` 只覆写虚函数、**不写 `Q_OBJECT`**：`canInsertFromMimeData` 认 `hasText()` **或**图片载荷（图走 `setImageSink`）。**「有文本就只取文本」**（剪贴板常同时挂 CF_DIB）。
- **ImageAttach.h** — `supportedMimes()`（**有序**，顺序即优先级）是三张表的唯一真值；`mimeFor(head)` 按**魔数**判类型、不经 QImage/图像插件（发布包 imageformats 条目数因机器而异）；`nameFor` **按内容哈希命名**；`isSafeName`/`nameFromUrl` 是「盘上来的串决定读哪个文件」的最后一道（拒 `..`/分隔符/盘符/大小写偏移）。`attachmentScheme()` 定私有 scheme `lh-attach://`。`rejectReason` 给**可显示的原因**。
- **MessageContent.h** — **无附件时 `fromTextAndImages` 落回纯串**。`textOf`（`[image]` 标记，**禁翻区**）；**`displayTextOf` 只取文本段、喂 UI**；`imageCount`（**与真正上线张数同口径**）；`expandForWire`（`std::function` 注入桩、零 IO）。展开只对 payload 副本做、**绝不写回 `m_messages`**（base64 落回历史会让每工具批全量重写几 MB）。三条降级可见：读不到 → `[image unavailable]`、同名只留首现、`lh-attach://` 绝不漏上线。

### UI 层

- **LiteHarness** — 主窗口：会话新建/恢复（按索引升序）/重命名/删除，关闭运行守卫。活动缓存 `m_activityCache`：`scanActivityLedgers()` 一次扫 + 增量刷新 + `pushActivityToNewChat()` 合并 push。**导航搜索项关闭（用户裁决）**：FluentUI 搜索是 jump box，重新启用需三件套同进同出（本体可见 + `updateSearchKeys` + `searchKeyChanged`），关闭走 `hideSearchItem()` 而非删控件。
- **ChatSessionPage** — 每会话一页：AgentLoop + 滚动消息流 + 输入框 + 只读路径条。**贴底口径**：`doScrollToBottom()` = `activate()` + `setValue(maximum())`，而**同栈 `maximum()` 必是旧值**（range 只在 `updateScrollBars()` 五条路径触发，全在下一轮事件循环）；修复是**补一拍**：`m_settleTimer`(singleShot 0) → `settleScrollDeferred()`，拍内重判跟随态。回放由 `m_replaying` 卫兵抑制。**合并窗口（30ms）本身健康**，勿推广成「所有路径都延帧」。两个已证伪方案勿再提（细节见台账）。滚动条被 `FluScrollBar` 隐藏，**UIA 读不到**，验收只能走独立探针。
- **NewChatPage / SettingsPage / BasePage** — 发起页（重读 `defaultWorkDir` + 活动热力图，数据由宿主 push、不直读盘、不订阅 AgentLoop）、设置页（`defaultWorkDir`/`contextCharLimit`；模型服务组仅可选卡）、基类。**模型管理弹窗** `ModelManageDialog`（遮罩 + 居中卡 + `ThemeAware::bind` 三主题）：服务商增删改名（即时落盘、删同步剪其自定义模型；改名判据单源 `renameProvider`：空名拒绝、id 恒不变故 ref 不断）、地址/Key 修改（脱敏 + Password，`maskedApiToken`/`commitEditedCurrent` 跨 TU 单源）、自定义模型单列表（**只取当前服务商 `models`**；`customModelNames` 不参与显示；**跨服务商同名放行**、`addModel` 只拦本家重复）、增删改走 `ModelServiceTarget::commit`（**移除只剪本服务商**；剪 `customNames`/`modelPrefs` 这类**按裸名跨家共享**的记录前必须过 `orphanedModels`——移除单个模型与删服务商两条路径都要，否则别家同名模型的偏好被连带抹掉）、偏好编辑攒 `m_pending` 保存才写。
- **ContributionHeatmap** — 热力图（**53 列 × 7 行 = 371 天**，**不按日历周对齐**）。纯视图，`setData` 灌入；tooltip 五字段 + **覆盖边界免责**（仅主循环与队友回合）。三主题色板硬编码（FluentUI fork 无取色口）：有消耗格基色取 FluStyleButton 背景色，档位 alpha `{0,77,140,191,230,255}`。**网格算术在纯头 `HeatmapGrid.h`**（`monthLabels`：含 1 号列贴标、按**月号**去重、首列补标让位）。不变量：末格 (52,6) 恒为今天、每列恒 7 格；**绘制不得跳过未来日期**。
- **ChatSessionPage（图片侧）** — `addMessageWithImages(role, content, thumbnails, intendedCount)`；缩略图来自 `thumbnailsFromPending`（活发）与 `thumbnailsFromNames`（回放，**先过 `ImageAttach::isSafeName` 再拼路径**）；两处都交 `QPixmap`。回放 user 文本取 `MessageContent::displayTextOf`（**不是 `textOf`**），附件名计数交 `intendedCount`，「图丢了」表现为末尾提示。`addMessage` 返回值改 `MessageBubbleWidget *`。
- **MessageBubbleWidget** — 流式气泡，首次工具/思考事件后重建为时间线。**`appendImages` 注进同一份 QTextDocument**（`addResource` + `<img>`），必须补三处：① `m_imagesBlockWidth` 并入 User 支路宽度尺（`<img>` 不贡献文本宽度）；② 追加后 `m_lastMeasuredW = -1` 作废缓存；③ **图片独占 `margin:0` 且 `font-size:1px` 的块**（`<br/>`+内联挂基线；正文字号会把 88px 图包进 ~118px 行）。**缺图标记是文字，走 `markerBlockHtml`（只消 margin、不动字号）**。对齐随气泡同侧；`intendedCount` 解不出的落「[图片未能显示]」。
- **CollapsibleBlock** — 折叠动画基类（32px 头 + 300ms OutCubic），子类 ThinkingBlock/ToolBlock/TodoCard；基类构造禁调虚函数，子类构造尾 bind。
- **ThemeAware** — 「加载 QSS + 订阅 themeChanged + 重载」样板单源。
- **SessionSidebar** — 右栏信息面板（标题/模型/工作目录/占用条+数字行/状态灯/待办/团队名册/当前目标/后台任务/定时任务/页脚版本）。**纯视图，不订阅 AgentLoop**：全部 setter 推入（后三者为观测面，空态整节隐藏）；**模型名显示经 `AgentConst::modelDisplayFor(model)`**（`setSessionMeta` 收到 ref，直显会露 `p-xxxx/model`，与下拉共用显示口径）；**宿主喂给 `setSessionMeta` 的模型串必须是下拉的 `currentModel()`（兜底后 ref），不是 `m_agentLoop->model()` 原始值**——原始值可能是清单里没有的 legacy 裸名，`setCurrentModel` 会兜底选中清单项，喂原始值则侧栏走 legacy 回落显裸名、下拉显兜底项，两处口径分叉（细节见台账）；状态灯三态合一（waiting 优先）留在本类。显隐单点 `setSidebarVisible()`：偏好 `sidebarVisible`，收起后由浮动展开钮恢复（页面直接子件、`resizeEvent` 摆位 + `raise()`）。
- **ChatStatusStrip** — 输入框下常驻条（**一行三段：轮步 + 消耗 + 速度**）。占用条/数字与状态灯**不在**本组件（归侧栏；算术单源 `UsageTokens::usageRatio`）。**纯视图、不订阅 AgentLoop、不读 config**，由 `ChatSessionPage` setter 推入；**三段全空整条隐藏**。轮步段「轮」= **用户回合**，设置页「单轮最大调用次数」= **工具调用轮次**（本段显示「步」），侧栏 goal「轮次」= **goal 续跑计数**——tooltip 必须显式锚定；`steps==0` 是合法读数照实显示。
- **ChatMsgEdit / SendMsgButton / PermissionCard / WorkDirPathBar / InputDialog** — 输入区、圆形 SVG 发送钮、内联审批卡（拒绝默认焦点、理由 EN→ZH）、工作目录条、单行输入框。输入框本体 `PlainPasteTextEdit`。**图片输入**：输入框上方一行缩略图芯片（点一枚移除；**刻意不挂「清除」按钮**），空清单整行隐藏且高度上限回原值（行高/边长在 `LayoutConstants.h`）。**退图靠删除键，判据是「输入框为空才接管」**（有字放行；过 `m_imeComposing` 卫兵）。芯片增删**整体重建**（四张封顶，防索引错位）。字节只在内存，**落盘归 AgentLoop**。发送口收成**单点 `emitSend()`**（Enter 与按钮同源，否则「钮能带图、回车丢图」）；判据「文本**或**图片非空」。右键「粘贴」启用问 `canAcceptMimeData`。**模型下拉**：候选 **ref/display 分离**（`FluComboBox` 无 itemData）——显示串进控件、ref 存平行数组 `m_modelRefs` 按 index 对齐；`currentModel()`/`modelChanged` 给 **ref**，下游 `setModel`/会话索引/history 存的皆是 ref；`findOptionIndex` 先精确匹配 ref、再按裸名兜底，**兜底必须走 `routeRef` 取表序首条**（候选按 display 排过序，排序首条 ≠ 表序首条）；`reloadModelOptions` 早退**须同时比 ref 与 display**，只比 ref 会让服务商改名不刷新。每项挂全名 tooltip 兜底截断。

## 数据与路径

- 会话数据落 **`<config>/.lite-harness/`**，存储根 `<config>` = **`<exe 目录>/../config`**（单源 `LitePaths.h`）——**不随启动目录漂移、不按 workDir 散落**。**旧数据不迁移**（用户裁决）；唯一例外是会话索引：`<config>/index.json` 并入 `config.json` 键 `app/sessions` 时**一次性迁移**（`migrateLegacyIndex`，`restoreSessions()` 开头调用），成功且回读条数一致才删旧文件。
- 带 sessionDataId 隔离到 `sessions/<id>/`（`history.json`、`.task`、`.memory`、`.transcripts`、`scheduled_tasks.json`、`.mailboxes`、`.worktrees`、`.workflows`、`.activity/daily.json`、`.attachments/`）。**`.attachments/` 是附图二进制唯一落处**（按内容哈希命名）：**`history.json` 只留 `lh-attach://<名>` 引用，base64 永不入库也不进 token 账**（成因见台账）。删会话随 `sessions/<dataId>` 整目录清。**不做跨会话共享图片缓存**。`skills/`、`commands/` **全局共享一套**。**`.workflows/`** 与 **`.activity/daily.json`** 的条目形态见 doc.md；usage 回读即时落账（QSaveFile 原子），全零日条目 remove；**覆盖边界**只含主循环与队友回合（压缩/记忆/workflow 走 `AsyncRequest` 无 usage），必须落到 tooltip。
- 设置存储 = `AppSettings.h` 单源 **`<config>/config.json`**，**与 FluentUI 配置合流同一文件**（两侧路径逐字相同、`tst_configmerge` 钉；格式必须同一 `QSettings::Format`——`QConfFile` 缓存键只按 absPath）；`fluConfigDir/File/Format` 三键**已删**（自指）；宿主键挂 `app/` 组（`scopedKey()` 单点），与 `config/*`、`translation/*` 互不可见；注册 **`Qt::CaseSensitive`**，`Reader` 的 `keyCaseSensitivity` 与格式**成对**传入。**读一律 `value()`、写一律 `setValue()`**（`Reader` 按 `(exists,mtime,size)` 惰性重载）；`AppSettings::ini()` 已摘除，**禁在消费点现构造 `QSettings`**。键清单与逐键回退值见 doc.md 事实源表（宿主键全挂 `app/` 组）。**两个启动期陷阱**：`dpiRounding` **必须 `QApplication` 构造前落定**（读值走 `bootstrapValue()`，是「读一律 `value()`」的唯一例外）；`windowGeometry` 写点在 `closeEvent` 的 `isAccepted()` 分支。**`valuesWithPrefix`** 只服务旧对象→列表迁移，**别当通用枚举口**。清单后端形态与读值口见 `AgentConstants.h` 条。**身份口径**：`modelOptions`/`defaultModel` 两键仍是**裸名**，会话索引 `model` 与 `modelChanged` 广播的才是 **ref**；旧盘裸名按 legacy 兼容读、**不迁移**（弃用注册表的裁决见台账）。
- 上下文窗口上限（`contextCharLimit`，**token 域**，默认 200000，界 10000~5000000；**键名不改**——用户手改面）。**唯一入口**：`T = 声明值本身`，`contextTokenBudget()` 现取；**每模型覆盖** `contextTokenBudgetFor(model)` 读 `modelPrefs`（200K/400K/1M），未设回落全局。**旧 `/4` 口径已退役**（常量已删，成因见台账）：端点无 `/tokenize`、`/models` 也不报窗口，**窗口只能由用户声明、声明值即权威**；恒等派生经 `contextTokenBudgetFrom()` 接缝，`static_assert` + `tst_agentconst` 四条 identity 钉死（改系数=编译失败+测试红）。压缩阈值按 `4×T'`/`0.6×T'`/`0.8×T'`（`T' = T ? overhead`）；summary 输入裁剪是独立字符常量 `kSummaryInputCharLimit = 320000`。
- 单轮最大工具调用次数（`maxToolIterations`，默认 500，界 10~1000；`maxToolIterationsValue()` 单点）；回合入口快照；SubAgent 预算同源（`start()` 快照）。
- **goal 账本纯内存不落盘、无新增目录**：随 `AgentLoop` 存亡；`restore` 已备好但 v1 **不接线**。
- **零线程原则**：全仓主线程事件驱动，轮询/异步一律 QTimer + QProcess 信号，不起线程。

## 主题 / 代码配色（noqss）

- 三主题 `light`/`dark`/`atomOneDark`。**全仓 QSS 链已退役**（`stylesheet/` 目录与 `ThemeAware::bind`/`StyleSheetUtils` 已删；FluentUI fork 亦已 noqss 自绘）：组件配色一律**代码化**——色板函数单源 `src/ThemeColors.h`（1:1 翻译自原 QSS 现值，注释留档出处）；组件接主题用构造**末尾** `ThemeAware::followTheme(widget, refresh)`（首刷 + themeChanged 重放，widget 作 context 随析构断开）；自绘件（paintEvent）在绘制时现取 `FluThemeUtils::getUtils()->getTheme()`。QDialog 无 FluWidget 自动联动，followTheme 即唯一订阅。文件内辅助类刻意不带 Q_OBJECT（省 moc；`qobject_cast` 只允许「辅助类 → Qt 基类」方向）。**新增组件不再改 CMakeLists.txt**（GLOB 仍自动拾取），也不再有同名 `.qss`。
- **字号缩放（`uiFontScale`）两个生效面**：① `QApplication` 字体（启动设一次）；③ 代码里 `setFont`/`setPixelSize` 的组件必须自己接（`WorkDirPathBar.cpp::secondaryPixelSize()` 范式）——**③必须读 `runtimeFontScalePercent()` 启动快照、禁现取 `fontScalePercent()`**，否则出现「正文已放大、路径条没变」。基准一律 **px**（`setPointSize` 的 pt/px 换算含 DPI 会让 elide 量纲脱钩）。原面②（`UiScale::scaleQssFontSizes` 改写 QSS 字号）随 QSS 链退役；该纯函数判据保留（tst_uiscale 直测钉行为），恢复任何 QSS 缩放面必须复用它而非另写。
- **浮在内容之上的浮钮禁用 `rgba` 半透明底**（气泡文字会透出，`#jumpBottomBtn`）；正确做法是**把 alpha 折进底色合成实色**，折算口径见各组件色板注释。
- **覆盖 FluentUI 自带取色**不改第三方源码：fork 已 noqss 自绘，旧 QSS 追加机制（`appendOwnSheetOverride`/qproperty）失效并退役——覆盖走**代码**：公开 setter（如 `FluScrollBar::setTrunkBackgroundColor`）或 FluentUI 色板工厂；须在主题切换的 FluentUI 内部重设**之后**重放（`applyNavAlignOverrides` 的 `singleShot(0)` 双保险时序，排 `setTheme` 的 queued lambda 之后）。**导航列滚动条 trunk 恒钉导航带色**（`LiteHarness.cpp::navTrunkColor` 单源 243/32/33,37,43，导航带色即 FluentUI 原生值）；标题栏 paintEvent 手绘不吃任何样式表。
- **语义色单源**（防手抄漂移）：每主题每语义色一个规范值、消费点同值、注释互指（`ThemeColors::accent`/`pageBg`/`pageBorder`/`sendButtonLook` 等）。语义族三条——**失败红**、**琥珀文字**（底染/描边另支）、**thinkingPreview**（12px，叠头部底 ≥4.5:1、淡于标题一档）；**改色必须三主题同批**，具体 RGB 以 `ThemeColors.h` 现值为准，不在本文件复述数值。
- **次要灰阶与边缘文字单源**：按语义分档、同档同值（Δ≤3 已归并：降级标记/路径/空态/页脚/次要文字各一档），具体 RGB 以 `ThemeColors.h` 现值为准。**边缘文字 12px ≥4.5:1**；禁用态刻意低于 4.5（WCAG 豁免），不动；**禁用态只降字色不压底色**（palette 需在 Disabled 组显式设同底——Qt 默认会把 Disabled Base 合成灰）。

## 国际化（i18n）

- **中文为源语言**：UI 一律 `tr("中文")`；英文在 `i18n/lite-harness_en_US.ts`，另有 `zh_CN.ts` 同文镜像（译文=源文，供 Linguist 审计、与 en 对称）。`qt_add_translations` 跑 lrelease 内嵌 qm（运行时 `:/i18n/lite-harness_*.qm`）。Qt 标准对话框按钮英文（qtbase 中文 qm 已摘除）；FluentUI 自带控件中文由其静态库资源提供。
- **I18n.h/.cpp 单源**：`language()` 读 `app/language`（缺省 `zh-CN`；**权威值取宿主键，不取 FluentUI 的 `translation/language`**——后者只是镜像）；`applyLanguage()` **必须在任何窗口构造前调用**；`setLanguage()` 写 config 并同步 FluConfigUtils；`requestRestart()` 走 `exit(931)` + `startDetached`，main() 对 931 只透传、**严禁二次拉起**。
- **切换=重启生效**：FluentUI 无运行中重译能力。仅常驻组件经 `changeEvent(QEvent::LanguageChange)` 重译（导航三项 / SettingsPage / NewChatPage / WorkDirPathBar / TodoCard 标题）；弹出即重建的天然取当次。历史气泡滞留旧语言（接受）。
- **新增/修改 UI 字符串**：照常写中文 `tr()`；**勿跑 `lite-harness_lupdate` 目标**（会把 FluentUI 子工程源码扫入），改跑 `scripts/update-i18n.ps1`（两条 `lupdate -recursive src -no-obsolete … -ts` 的权威单源），补英文译文再构建；漏译回退中文源。**条目数一律以当轮实测为准、按 XML 节点计数**；引用历史登记值先分清「历史登记」与「当轮判据」。
- **禁翻区**：发往 LLM 的 C 类串（system prompt、压缩摘要指令、落盘合成文本如 `(恢复：工具结果不可用)`——已 `QStringLiteral` 硬隔离）不进翻译、不入 .ts。品牌名/版本号**保留 tr 包裹**、以译文=源文恒等登记，保 Linguist 审计面完整。
- **版本号单源**：CMake `project VERSION`（数字段）→ `LITE_VERSION` 拼 `s` 前缀 → `setApplicationVersion` → 设置页/侧栏取运行时值，不许硬编码；`s` 前缀只出现在宏注入与 `CPACK_PACKAGE_FILE_NAME` 两处。**版本名与 lcc 阶段名是两回事**：阶段名到 `s17` 为止，版本名可带补丁位；自 `s18` 起主段是自有发布阶段、不再与 lcc 对应，见到主段 >17 勿判漏改。
  **段数口径**：一段（`18`，缺段按 0）、两段（`17.13`）、三段（`17.13.1`）。**解析单源在 `UpdateRules::parseVersion`**——发新段数版本前必须先确认判据已接受，否则静默失效：解析失败 → `compareVersions` 返 0 → `isUpdateAvailable` 恒 false，**实例从此看不到任何更新**（显示「已是最新」不报错），且 `shouldCleanResidue` 恒 false 使残留与备份永久滞留；冒烟测不出，只能靠 `tst_updaterules` 段数断言。改段数不升 marker `schema`：旧形态 marker 必须还能读，兼容靠 `parseVersion` 接受各形态而非放宽闸门。
  **升级路径提醒**：判据放宽只进新版本及以后实例——旧实例不认更少段远端串、解析失败即「已是最新」，故**老版本须手动下载 zip 升级**；新版之间自更新正常。须写进对应 Release 简介。
