cmake_minimum_required(VERSION 3.20)
# 版本号与阶段 tag 对齐（当前 s19.8.1）：CMake project VERSION 只收数字点分，故存数字段 19.8.1，
# 展示/打包用的 s 前缀统一在 LITE_VERSION 宏与 CPACK_PACKAGE_FILE_NAME 两处拼接（历史：s00 前身即 v0.1.0）
# 补丁位（.13）沿用 s13.1 / s16.1 / s17.1 / s17.2 先例；s18 起版本主段是 lite-harness 自有发布阶段，
# 不再与 lcc 参照阶段一一对应（lcc 子模块 tag 到 s17 为止），见到主段 >17 勿判漏改。
# 补丁位只表发布次序、不要求连号：s17.4 经用户裁决跳过且后续不再启用，故序列为
# s17.1 → s17.2 → s17.3 → s17.5 → s17.6 → s17.7 → s17.8 → s17.9 → s17.10 → s17.11 → s17.12 → s17.13 → s17.13.1 → s18 → s18.1 → s18.2 → s18.3 → s18.5 → s18.6 → s18.7 → s18.7.1 → s18.7.2 → s18.7.3 → s18.7.5 → s18.7.6 → s18.7.7 → s18.7.8 → s18.7.9 → s18.8 → s18.8.1 → s18.8.2 → s18.8.3 → s18.8.5 → s19 → s19.1 → s19.2 → s19.3 → s19.5 → s19.6 → s19.7 → s19.8 → s19.8.1，
# s17.13.1 启用第三段「修订位」（首个三段发布版），s18 回到单段阶段形态（parseVersion 同步放宽认一段，
# 发前判据须同步放宽，见 AGENTS「发布」节）；见到断档勿判漏改、更勿回填一个 s17.4 tag。
# s18.1 起启用第二段「补丁位」（阶段 s18 内第一个补丁发布版）；parseVersion 自 s18 起已认一/二/三段，
# 故本次 bump 无需再放宽判据——tst_updaterules 已有 s18.1 两段形断言（compareVersions / isUpdateAvailable /
# shouldCleanResidue 三处），发前闸门已被测试钉住。
# s18.2 是阶段 s18 内第二个补丁发布版（仍两段形，parseVersion 判据无需再放宽）；s18.2 与 s18.3 两个
# 批次的改动按「提交信息里的批次标签折叠进下一个连号版本发布」先例（s17.12.1/s17.12.2 → s17.13）一并折叠进 s18.2 发布。
# s18.3 是阶段 s18 内第三个补丁发布版（仍两段形，parseVersion 判据无需再放宽——tst_updaterules 那三处
# s18.1 两段形断言同样覆盖本次形态）；s18.4 与 s18.5 两个批次的改动按同一先例一并折叠进本次发布。
# s18.5 是阶段 s18 内第四个补丁发布版（仍两段形，parseVersion 判据无需再放宽——tst_updaterules 那三处
# s18.1 两段形断言同样覆盖本形态）；s18.4 下拉热刷新批、s18.5 模型管理弹窗批、s18.6 图片输入批与
# 服务商串家修复批的改动按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.6 是阶段 s18 内第五个补丁发布版（仍两段形，parseVersion 判据无需再放宽——tst_updaterules 那三处
# s18.1 两段形断言同样覆盖本形态）；s18.7 优化批与 s18.8 气泡账本批的改动按同一先例（批次标签折叠进
# 下一个连号版本发布）一并折叠进本次发布。
# s18.7 是阶段 s18 内第六个补丁发布版（仍两段形，parseVersion 判据无需再放宽——tst_updaterules 那三处
# s18.1 两段形断言同样覆盖本形态）；web_fetch 一等工具批、其交付侧落盘卸载批、/help 与 /version 两条
# 斜杠命令批、本地回显纯文本渲染修复批与 /compact 主动压缩批，按同一先例（批次标签折叠进下一个连号
# 版本发布）一并折叠进本次发布。
# ⚠ 同号不同物，勿混：上条历史里的「s18.7 优化批」与「s18.8 气泡账本批」是**未发布的批次标签**（其
# 改动已折叠进 s18.6），只出现在 docs/agents-ledger.md 的批次索引里；本次的 s18.7 是**发布号**、进
# project VERSION 并打 tag。AGENTS.md「提交信息里禁止出现未发布的版本号与批次标签」正是为防这两类
# 串台而立的规矩，读到 s18.7 先分辨语境。
# s18.7.1 是阶段 s18 内第七个发布版，也是 s17.13.1 之后第二个**三段形**（修订位）发布版：
# parseVersion 自 s18 起已认一/二/三段，故判据无需放宽——tst_updaterules 那三处 s17.13.1 三段形断言
# （parseVersion 三段解析 / compareVersions 逐段比 / shouldCleanResidue 三段等值）同样覆盖本形态。
# 本次只折叠 AGENTS.md 指令分层拆分批（会话 .agents 索引 + 模块按需加载）与随批台账登记，
# 按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.7.2 是阶段 s18 内第八个发布版（**三段形**——s18.7.1 起即主.补丁.修订，本行原写「回到两段形」系措辞错误、本批顺带纠正；parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；构建优化批（FluentUI 死重裁剪、PCH 预编译头、CI 补课
# 与 actions 升级 checkout v7/upload-artifact v7、LICENSE）、四个测试切口批（AgentTeamTools/
# WebFetchDecide/MemoryRecall/TodoState）、台账取数脚本与增长阈值登记、TodoState 渲染收口批，
# 按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.7.3 是阶段 s18 内第九个发布版（仍三段形，parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；气泡重排防抖批（长对话拖窗口卡死治理）、Release
# 全程序优化 /GL+/LTCG 批（含启动基线首测）与 profiler 深挖批（采样工具链受阻实录与场景级 CPU
# 归因登记），按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.7.5 是阶段 s18 内第十个发布版（仍三段形，parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；**s18.7.4 经用户裁决跳过且不再回填**（沿用 s17.4 先例，
# 补丁位只表发布次序不要求连号，见到断档勿判漏改）；会话回放冻结重绘批（恢复链 -7.5%）与恢复
# 画像插桩登记批，按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.7.6 是阶段 s18 内第十一个发布版（仍三段形，parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；模型标识 ref 批（providerId/裸名 ref，跨服务商同名可区分）、
# 复核修正批（AGENTS.md 回注入窗、非规范 providerId 形态闸门、下拉裸名兜底与路由同口径、
# 早退判据带上 display）、跨家共享裸名记录误删修复批（orphanedModels 判据单源）与单源署名
# 补全批，按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.7.7 是阶段 s18 内第十二个发布版（仍三段形，parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；服务商改名批（renameProvider 纯函数只写 name、模型管理弹窗服务商
# 行补「修改」钮与 empty-provider-name 机器码文案、i18n 同补；ref 前缀是 providerId 故改名不断
# 存量引用），按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.7.8 是阶段 s18 内第十三个发布版（仍三段形，parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；本次发布只含模型下拉显示口径去空格批：显示口径单源
# `dropdownLabelForRef` 的分隔符由 " / " 改为 "/"，会话页下拉与右侧栏同步显形，
# ref 形态 / wire 裸名 / modelPrefs 裸名键与盘上配置零改动（纯显示层，无数据兼容影响）。
# s18.7.9 是阶段 s18 内第十四个发布版（仍三段形，parseVersion 判据无需再放宽——tst_updaterules
# 的三段形断言同样覆盖本形态）；本次发布含用户自定义斜杠命令批与输入框 `/` 命令补全弹窗批
# （含五轮真机修正与观感收紧），按同一先例（批次标签折叠进下一个连号版本发布）一并折叠入库。
# s18.8 是阶段 s18 内第十五个发布版（**两段形**，延续阶段内 s18.1~s18.7 补丁位先例；
# parseVersion 判据无需再放宽——tst_updaterules 两段形断言同样覆盖本形态）；本次发布含
# web_fetch/web_search 参照 opencode 优化批（URL 凭据改判解析字段、抓取身份三头、WebMarkdown.h
# HTML→Markdown 单源、超时预算跨跳续跑、Cloudflare 挑战换 UA 恰一次、web_search 状态分级）、
# open-websearch 默认后端批（providerForName/resolveProvider 拆分、POST /search 信封解析）、
# MCP 接入批（open-websearch stdio + McpManager 三 latch 生命周期修复）与用户裁决移除
# AGENTS.md 体量棘轮批，按同一先例（批次标签折叠进下一个连号版本发布）一并折叠入库。
# s18.8.1 是阶段 s18 内第十六个发布版（**三段形修订位**，阶段 s18 内首个——先例 s17.13.1）；
# parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据（tst_updaterules 三段断言沿用）；
# 本次发布含侧栏模型名初始显示对齐修复批（宿主改喂下拉兜底后 currentModel()）、模型兜底
# 判据单源升格批（SidebarModelSource.h 纯头 + syncSidebarModel() 六处收口、恢复会话路径
# 补侧栏同步缺口、tst_sidebarmodel 17 条守卫、CI 下界 3729→3949），按同一先例一并折叠入库。
# s18.8.5 是阶段 s18 内第十九个发布版（仍三段形修订位，parseVersion 自 s18 起认一/二/三段，
# 本次 bump 无需放宽判据——tst_updaterules 三段断言沿用）；**s18.8.4 经用户裁决跳过且不再回填**
# （沿用 s17.4/s18.7.4 先例，补丁位只表发布次序不要求连号，见到断档勿判漏改）；本次发布折叠四批：
# 搜索服务下拉框宽度修复批（FluSettingsSelectBox 固定宽 120 装不下「默认（open-websearch）」）、
# QOpenAi 传输判据抽纯头直测批（QOpenAiRules.h + tst_qopenairules 54 条 + setStreamFactory 注入缝）、
# /clear 斜杠命令批（确认框把关、清消息不删会话、InfoBar 回显、tst 三套件 +26、i18n 5 词条）、
# 长会话回放冻结治理批（两档分帧回放 + tst_replaychunk 26 条、CI 下界 4395→4419），
# 按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s18.8.3 是阶段 s18 内第十八个发布版（仍三段形修订位，延续 s18.8.1/s18.8.2 先例；parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据（tst_updaterules 三段断言沿用））；本次发布含全库缺陷调研修复两批（工作流执行环 runner 字符串回包经 parseRunnerJson 解析、pipeline 穿段器自引用环与 run() 同步早退断环、worktree 门①改判会话根、MCP tools/call 超时表续期与析构收口、web_search 备机形状解析与 Retry-After GMT、web_fetch 重定向预算差一、压缩链 snip 头切点配对与 compact 工具回填、流错误帧终局、后台 bash 免前台超时、权限门围栏根同源、纯头判据十余处）、read_file 分页字符预算裁窗、流式重试气泡复位、SSRF 字面 IP 门补齐网段、worktree 门④租约 canonical 复校与旧索引迁移维持只删不回写的裁决登记，按同一先例一并折叠进本次发布。
# s18.8.2 是阶段 s18 内第十七个发布版（**三段形修订位**，延续 s18.8.1 先例；parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据（tst_updaterules 三段断言沿用））；本次发布含真黑名单表抽纯头直测批（BashDenyList.h 纯头 + tst_bashrunner ⑪ 组 13 条）、权限卡「本会话允许」第三键批（AgentLoop::m_sessionAskAllowed + resolvePermission 新重载 + SubAgent::setAskAllowed 注入 + PermissionCard 新键 + 三主题 qss 双选择器 + i18n 3 条成对）、系统提示词对照 opencode 增补工具与沟通声明批、web_fetch 按声明字符集转码批（WebEncoding.h + tst_webencoding 73 条）、web_fetch HTML 正文先剥样板批（WebMarkdown::selectContent + tst_webmarkdown +28）、web_fetch format 参数原样交付 HTML 批（WebRules OutputFormat + tst_webrules +7）与 web_search 主机 429/5xx 切备机恰一批（webSearchFallback 三键 + tst_websearchrules +36），按同一先例一并折叠入库。
# s19 是新阶段 s19 的首个发布版（一段阶段形态，parseVersion 自 s18 起认一/二/三段，
# 本次 bump 无需放宽判据——tst_updaterules 一段断言沿用）；本次发布折叠 noqss 全链迁移五批与
# fork 对齐批（QSS 链整体退役：stylesheet/ 目录、ThemeAware::bind、FluStyleSheetUtils 删除，
# 三主题色板单源 ThemeColors.h + followTheme 收口，fork QSS→paintEvent 自绘）——性能实测
# （同机同口径：UIA 点击标题栏主题钮→页面底色分类翻转，基线 s18.8.5 与本版各 10 次取均值）：
# 主题切换端到端 218ms→77ms（-65%），启动到主窗口 629ms→609ms（持平），工作集 137MB→124MB（-9.5%）；
# 并含修复批：侧栏滚动区底色（setWidget 隐藏 autofill 三处）、收起钮原生浅底（HideButton）、
# 关于卡三主题跟随（FluSettingsVersionBox 遮蔽基类色板成员）、工具输出/思考/待办 FluentUI
# 滚动条代理（FluScrollBar 装回）、发送按钮字形首刷（updateIcon 同值早退漏首刷），
# 按同一先例（批次标签折叠进下一个连号版本发布）一并折叠进本次发布。
# s19.1 是阶段 s19 的首个补丁发布版（两段补丁位形态，parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据——
# tst_updaterules 两段形态断言沿用）；本次发布含折叠块内容懒物化（CollapsibleBlock 折叠态只存纯文本：内容区控件/
# 文档/布局首次展开才建 ensureContent、折叠动画归零即释放 releaseContent，真值源恒 m_contentText、子类写入经
# setContentText/appendContentText；基类 measureContent 折叠态直接返回，ThinkingBlock 同款覆写上提；新增
# tst_collapsiblelazy 45 条源码书写顺序断言）——长会话回放实测（同机同口径：300 块×21KB 合成夹具，UIA 点导航打开、
# CPU 连续空闲判定回放完成、不插 UIA 深遍历，改动前后各 2 次）：Private 210→150MB（-29%），回放 CPU 27.1s→4.25s
# （-84%），墙钟 ≈36s→≈12s；细节与测量偏差登记见台账。
# s19.2 是阶段 s19 的第二个补丁发布版（两段补丁位形态，parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据——
# tst_updaterules 两段形态断言沿用）；本次发布收口 s19.1 后全部 UI 回归修复批：遮罩式弹窗 parent 约定（FluMessageBox
# 遮罩铺满父控件，/clear 与语言设置确认框传页面致遮罩只盖半窗 → window()，全库排查另两形态无漏网）、FluLineEdit
# placeholder 字色（fork 合入：Qt6 未显式设 PlaceholderText 角色时回落 Disabled/Text，dark/aod 禁用档 31% 白深色底
# 几乎不可见 → textPlaceholder 三主题档 light 112 / dark 145 / aod 150 与 app 侧 ChatMsgEdit 同值互指）、任务清单
# 展开空白（懒物化批 ensureContent 幂等守卫误用文本形态专属 m_content，列表形态恒空致守卫失效、展开误建空
# InsetBrowser 顶掉 QScrollArea → 守卫改 m_contentArea）、工具徽标裁字（TagLabel 补 minimumSizeHint 与 sizeHint
# 同口径不可压缩 + refreshSummaryLabel outcomeExt 判占位改 !isHidden()，isVisible 含祖先传导态回放期恒假少扣 24px，
# 同 ChatStatusStrip 裁决）；tst_collapsiblelazy 45→49 钉回归；细节与本地包数字见台账。
# s19.3 是阶段 s19 内第三个补丁发布版（两段补丁位形态，parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据——
# tst_updaterules 两段形断言沿用）；本次发布是 noqss 全链退役（用户裁决「还是使用 QSS，不用 noqss 了」）：revert 链
# 11 批回退 noqss 迁移批链（ThemeColors 色板/followTheme/自绘件全退，stylesheet/ 57 个 qss 与 ThemeAware::bind 加载链
# 恢复），db8bf73 部分回退（ThemeAware/BasePage/LiteHarness NavAlign 回 fork FluStyleSheetUtils、内联复刻
# StyleSheetUtils.h 删除；菜单类迁移保留——新 fork db5a44ce 同样已删旧菜单类）；正交功能批按 QSS 基线重放：
# 懒物化（initContent 登记式、ensureContent 首展懒建 QTextBrowser——块级 QSS 经 polish 级联匹配子控件无需逐控件
# bind、releaseContent 折叠归零销毁、守卫用 m_contentArea——s19.1 TodoCard 空白回归教训）、outcomeExt isHidden
# 判占位；SendMsgButton 图标首刷与遮罩 parent、VersionBox 纯指针批保留不回退。fork placeholder 修复按 QSS 形态
# 重做（三主题 FluLineEdit.qss placeholder-text-color light 112 / dark 145 / aod 150，指针 a900cf93 已获用户批复）；
# tst_collapsiblelazy 按 QSS 结构改写 46 断言（删 refreshTheme/TagLabel 两个 noqss 专属钉），CI 下界 4585→4626；细节见台账。
# s19.5 是阶段 s19 内第四个补丁发布版（两段补丁位形态，parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据——
# tst_updaterules 两段形断言沿用；补丁位按用户指定跳过 s19.4——只表发布次序不要求连号，s17.4 跳过先例）；本次发布
# 是 s19.3 的崩溃修复版：任务清单「展开→折叠→再展开」即崩（懒物化重放批把 releaseContent 守卫从原版 m_content
# 误泛化为 m_contentArea——TodoCard 列表形态 m_content 恒空、m_contentArea 指向构造期自建的 QScrollArea，折叠动画
# 归零时误毁列表内容区，再展开 ensureContent 守空误建 QTextBrowser、m_scroll 悬空访问 viewport 即崩）。两侧守卫
# 刻意不对称入档：ensureContent 守 m_contentArea 防列表误物化（s19.1 空白教训）、releaseContent 守 m_content 防
# 列表误毁；tst_collapsiblelazy 两侧各钉 46→48（顺序钉+反钉），AGENTS.md 记不对称纪律；细节见台账。
# s19.6 是阶段 s19 内第五个补丁发布版（两段补丁位形态，parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据——
# tst_updaterules 两段形断言沿用）；本次发布是首个**仅安装包**版本（用户裁决停发 zip）：自更新链从「下载 zip 就地换体」
# 改为「下载 -win64.exe → SHA256 校验 → 提权静默运行安装器 → 本实例退出 → 装完自动重启」（UpdateManager::runInstaller），
# 安装器侧配套 Sleep 2500 等 exe 锁 / icacls 授权 Users 写 config+log / IfSilent 拉起新实例；Release 只挂 NSIS 安装包。
# zip 时代旧实例（≤s19.5）判据只认 zip、收不到本 Release，须手动下载安装包升级（写进 Release 简介）。
# s19.7 是阶段 s19 内第六个补丁发布版（两段补丁位形态，parseVersion 自 s18 起认一/二/三段，本次 bump 无需放宽判据——
# tst_updaterules 两段形断言沿用）；**仅版本号重发**（用户裁决）：代码与 s19.6 完全一致（s19.6 之后 main 零代码变更），
# 只 bump 版本号并重新产出安装包；顺带修正本头注「数字段」与 doc.md 清单篇页脚示例在 s19.6 批的同类漏改（都停在 19.5/s19.5）。
# s19.8 是阶段 s19 内第七个补丁发布版（两段形态，判据沿用）：**带变更发布**——① 工具执行权限审批总开关
# （permissionApproval=无需审批）联动禁止列表：bash 硬拒黑名单与 workflow deny 五处调用点一并放行（用户裁决，
# 工作区越界拦截不受影响）；② 侧栏「上下文」节新增五分区占用明细（AgentLoop::contextBreakdown 与总数同源、
# 加总恒等，三主题 #ctxDetail QSS 与 #ctxNumbers 同档同值）。
# s19.8.1 是阶段 s19 内首个三段「修订位」发布版（parseVersion 自 s18 起认一/二/三段，判据沿用
# 无需放宽；tst_updaterules 三段断言沿用）：**带变更发布**——① 关于卡描述半宽换行修复（vendor
# FluSettingsVersionBox::addWidget 尾部 addStretch 吃掉剩余宽度，app 侧改经 getWrap2Layout 独占
# 一行 Expanding 吃满宽度，vendor 零改动）；② 主题下拉 AtomOneDark 中文译「暗色」（用户裁决撤销
# 专名豁免，zh_CN 译文承担，en 恒等）。
project(lite-harness VERSION 19.8.1)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${PROJECT_BINARY_DIR}/bin")

# 组件裁剪：本工程实际仅使用 Widgets / Svg(FluentUI 需要) / Network(LLM 请求)
# Charts、Core5Compat 由 FluentUI 子构建自行 find_package，根处无需重复申请；Xml 无任何引用
# 已删除注释掉的 Qt5 探测行（历史死代码）
# LinguistTools（i18n 第八轮）：提供 Qt6::lupdate/lrelease 导入目标，供下方 qt_add_translations
find_package(QT NAMES Qt6 REQUIRED COMPONENTS Widgets Svg Network LinguistTools)
find_package(Qt6 REQUIRED COMPONENTS Widgets Svg Network LinguistTools)

# MSVC IDE 调试环境：将 Qt bin 目录注入 VS 调试器 PATH，保证 F5 调试可加载 DLL
# 已删除中间变量的 message(STATUS) 噪音输出，仅保留最终结果提示
if (MSVC_IDE)
	get_target_property(V_LOCATION ${Qt6Widgets_LIBRARIES} IMPORTED_LOCATION)
	cmake_path(GET V_LOCATION PARENT_PATH V_RUN_PATH)
	set(CMAKE_VS_DEBUGGER_ENVIRONMENT "PATH=%PATH%;${V_RUN_PATH}")
	message(STATUS "CMAKE_VS_DEBUGGER_ENVIRONMENT: ${CMAKE_VS_DEBUGGER_ENVIRONMENT}")
endif()

# 构建死重裁剪：gallery（124 个源文件 + 大 qrc 资源）编译产物只被下方 install(CODE)
# 剥除段扔掉，打包条目数与它无关。vendor 的 option(BUILD_GALLERY ...) 见到父作用域
# 已存在的同名普通变量时不覆盖（CMake option 语义），故必须在 add_subdirectory **之前**
# set 才生效——gallery 整体退出构建图，其 install 规则也随之不注册，cpack 的
# file(INSTALL) 清单里不再有 Gallery exe。这正是 s12.2「cpack 缺 gallery.exe 硬错误
# 中止」教训的反方向根治：当年 install 规则引用缺失目标文件即炸，如今规则根本不注册。
set(BUILD_GALLERY OFF)
# add_subdirectory(src)
add_subdirectory(3rdparty/FluentUI)
# examples demo（155 个源文件）链 qscintilla/qrcode/Charts/Core5Compat/ads 全家，但
# vendor 的 examples/CMakeLists.txt 没有 install 规则、产物从不进 staging（剥除段删的
# bin/ 多余 exe 全部来自 gallery），编译纯粹是死重。EXCLUDE_FROM_ALL 让无 --target 的
# 全量构建跳过它；其依赖的第三方库（qscintilla/qrcode/cmark/ads）是 3rdparty 段直接
# add_library 的常规目标、仍在 all 里（controls 本就链它们），不受影响。vendor 无门
# （add_subdirectory("examples") 无条件执行），submodule 不改，此为纯根侧关法；
# if(TARGET) 卫兵防 vendor 改名后 configure 直接失败（目标名取目录名，见其 CMakeLists
# 的 cmake_path(GET ... FILENAME ModName)）。
if (TARGET examples)
	set_target_properties(examples PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
# 摘除 sqlite / sqlite_orm 子构建：全仓零引用（src/ 与 FluentUI 均经 grep 核实），
# 免去约 25 万行 C 死重编译；3rdparty 目录保留，仅移出构建图
# 原全局 include_directories 一并移除：sqlite_orm/include 随死依赖删除，
# FluentUI controls/utils 两行下方改为 target_include_directories（作用域收敛到本目标）

# 源文件列表自动化：CONFIGURE_DEPENDS 在构建时检测文件增删并自动重新 configure，
# 取代手工枚举（易漏加新文件）；路径相对 CMAKE_CURRENT_SOURCE_DIR（仓库根）
file(GLOB src CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

# QSS 主题样式表自动化（light/dark/atomOneDark 三主题，原手工枚举 36 项），理由同上
# 注意：file(GLOB) 返回绝对路径，而 qt_add_resources 对绝对路径要求显式 QT_RESOURCE_ALIAS；
# 这里统一转回相对仓库根路径，与原手工清单 "./stylesheet/..." 形态一致，
# 保证 QRC 别名仍为 /stylesheet/<theme>/<name>.qss，运行时 FluStyleSheetUtils 路径解析不受影响
file(GLOB_RECURSE qss CONFIGURE_DEPENDS "stylesheet/*.qss")
set(qss_rel "")
foreach(f ${qss})
    file(RELATIVE_PATH rf ${CMAKE_CURRENT_SOURCE_DIR} ${f})
    list(APPEND qss_rel "./${rf}")
endforeach()
source_group(TREE ${CMAKE_SOURCE_DIR} FILES ${qss})

set(res
        "./res/LiteHarness.ico"
        "./res/LiteHarness.svg"
)
source_group(TREE ${CMAKE_SOURCE_DIR} FILES ${res})

set(TGT lite-harness)
# 原 ${inc} 引用随空的 set(inc "") 一并删除（从未有内容，死变量）
# WIN32：链接成 GUI 子系统（PE subsystem=2）。原先缺省形态走 /SUBSYSTEM:CONSOLE（=3），
# 双击 exe 时 Windows 会额外分配一个黑控制台窗口（Qt 无控制台入口，窗口里也没有任何输出，
# 纯噪音）。入口仍是 App.cpp 的 int main()：Qt6::Gui 传递引入的 Qt6::EntryPoint 按
# WIN32_EXECUTABLE 属性选择 WinMain→main 桥接，源码零改动。
# 单测目标 lite-harness-tests 保持 CONSOLE（ctest 要读 stdout），不在此列。
add_executable(${TGT} WIN32 ${src} "${CMAKE_CURRENT_SOURCE_DIR}/LiteHarness.rc")

# FluentUI 头文件搜索路径：由全局 include_directories 迁移为仅作用于本目标，
# 避免污染后续 add_subdirectory 的构建（等价性：原全局块位于 FluentUI 子构建之后，仅本可执行消费）
target_include_directories(${TGT} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/FluentUI/controls
    ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/FluentUI/utils
)

# MSVC：/W4 提升警告可见性；/utf-8 统一源码与执行字符集（避免中文注释按系统代码页误读）
# 不加 /WX：第三方/存量警告不致中断构建
target_compile_options(${TGT} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8>)

# 全程序优化（s18.9 性能批，Release only）：C++ 正统性能开关——/GL 全程序编译 +
# /LTCG 链接时代码生成，跨 TU 内联、死代码消除、更优寄存器分配，运行时与体积双收益
# （此前 Release 仅单 TU /O2，跨模块优化缺席）。FluentUI 静态库非 /GL 编译不影响链接
#（非 GL obj 仅不做跨模块优化，LTCG 对可用的部分照常工作）。测试目标刻意不加：
# 56 套件只测引擎逻辑、LTCG 链接慢拖累快速迭代，主程序才吃得到这份收益。
# 代价登记：LTCG 禁用增量链接——Release 全量链接耗时上升（本地实测入台账）。
set_target_properties(${TGT} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

# 版本号单源：CMake project VERSION（数字段）→ LITE_VERSION 宏（拼 s 前缀=s19.8.1）→ 运行时 setApplicationVersion
# → 设置页版本标签 / 侧栏页脚（原 tr("0.0.1") 硬编码与 CMake 版本脱节，另案修并入此）
target_compile_definitions(${TGT} PRIVATE LITE_VERSION="s${PROJECT_VERSION}")

# PCH（构建提速批）：扇入统计（src/ 全部 cpp+h 的 #include<> 计数）驱动选头——
# QString 57 / QJsonArray 44 / QJsonObject 41 / QStringList 34 / QVector 29 / QJsonDocument 26 /
# QDir 21 / QHash 21 / QFileInfo 20 / QTimer 19 / QFile 18 / QHBoxLayout 16 / QDebug 15 /
# QList 15 / QLabel 14 / QPair 12 / QVBoxLayout 12 / QStyle 11 / QRegularExpression 11 / QSet 11，
# 另收仓库两大高频自维护头 AgentConstants.h（fan-in 33）与 LiteLog.h（fan-in 27）。LiteLog.h 在
# 主目标无 LITE_NO_FLU_LOG，走 FluLogUtils 正常分支，FluentUI/utils 已在上方 include 路径；其
# qDebug 退化分支仅测试目标使用，测试目标刻意不加 PCH（Qt6::Core-only、纯函数套件增量本就轻）。
# 代价：首次 configure 后全量重编一次（生成 .pch + 各 TU 挂 force-include）；收益：此后任何
# 触及上述头的改动（含 AUTOMOC 重跑）重编大幅缩短。MSVC 语法 per-target，不污染 FluentUI 子构建。
target_precompile_headers(${TGT} PRIVATE
    <QString>
    <QStringList>
    <QVector>
    <QList>
    <QHash>
    <QSet>
    <QPair>
    <QJsonDocument>
    <QJsonObject>
    <QJsonArray>
    <QDir>
    <QFileInfo>
    <QFile>
    <QTimer>
    <QDebug>
    <QRegularExpression>
    <QLabel>
    <QHBoxLayout>
    <QVBoxLayout>
    <QStyle>
    "src/AgentConstants.h"
    "src/LiteLog.h"
)

### qss
qt_add_resources(${TGT} "qss" PREFIX "/" FILES ${qss_rel})

### icon
qt_add_resources(${TGT} "res" PREFIX "/" FILES ${res})

### i18n（第八轮：中文源文本 + Qt Linguist 链路，重启生效）
# qt_add_translations 内部（Qt6LinguistToolsMacros.cmake 实证）：lrelease 把 .ts 编为
# <bin_dir>/lite-harness_en_US.qm（ALL 目标，随主构建生成），并经
# qt_add_resources(PREFIX "/i18n" BASE <bin_dir>) 内嵌 → 运行时路径
# :/i18n/lite-harness_en_US.qm（I18n.cpp 写死此路径，两侧同源核实）。
# .ts 由手动运行 lupdate 维护，**勿用生成的 lite-harness_lupdate 目标**（实证：
# qt_add_translations 无 SOURCE_TARGETS 时延迟收集全部源目标，会把 FluentUI 子工程
# 源码一并扫入 —— 曾灌入 1776 条外部串）。手跑命令须显式限定 src 目录。
# lite-harness_zh_CN.ts 为中文源语言的镜像目录（译文与源文同文）：本身无翻译功能
# （源即中文，运行时任何缺失都回退源文），价值在于 Linguist 审计统一清单 + 与
# en_US 目录结构对称。lupdate 手跑命令须带 -source-language zh_CN -target-language zh_CN。
qt_add_translations(${TGT} TS_FILES i18n/lite-harness_en_US.ts;i18n/lite-harness_zh_CN.ts NO_GENERATE_PLURALS_TS_FILE)
# qtbase 官方中文 qm 已按裁决摘除（免 136KB 二进制入库）：Qt 标准对话框
# （QFileDialog/QMessageBox 等）按钮回退英文，属已知取舍。
# FluentUI 的 Controls.zh-CN.qm 由其静态库自带资源提供（同 /i18n/ 路径），中文不受影响。

target_link_libraries(${TGT} PRIVATE 
    FluentUI::Controls
    FluentUI::Utils
    Qt6::Network
)

# ---- 单元测试（ctest）----
# 只测纯函数（当前十套件：LineEnding 行尾口径 / MessageBus / TaskStore 租约 / WorktreeManager /
# AgentTeamsManager / McpManager（s14）/ AgentRecovery 逐字串与判据（s15）/
# BackgroundTasksManager 收割台账（s15）/ WorkflowManager 身份·journal·快照（s16）/
# WorkflowRuntime 编排状态机与 review-changes（s16）），不引 Qt6::Test/moc——测试对象无信号槽需求，
# 少一个组件依赖与 DLL 负担，本地 cl 与 CI 都能直接起来（取舍理由见 tests/TestHarness.h 顶部）。
# 输出目录与主 exe 分开（build/tests 而非 build/bin）：CPack 的 staging 与根级 install(CODE)
# 清理都围绕 bin/ 展开，测试 exe 不进去，杜绝被误打包或被清理规则误删。
option(LITE_TESTS "Build lite-harness unit tests (ctest)" ON)
if (LITE_TESTS)
	enable_testing()
	file(GLOB test_src CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
	# 被测生产源需显式列出——仅允许 QtCore-only 的引擎进此清单（s13 P1 起）
	# FluentUI 侧只进 FluConfigUtils.cpp：它没有 Q_OBJECT（无信号槽），依赖的 FluThemeUtils.h
	# 也只取 FluTheme 枚举、从不实例化 FluThemeUtils，故不需要 QtGui/QtWidgets 也不需要额外 moc。
	add_executable(lite-harness-tests ${test_src}
		3rdparty/FluentUI/utils/FluConfigUtils.cpp
		src/TaskStore.cpp
		src/MessageBus.cpp
		src/WorktreeManager.cpp
		src/AgentTeamsManager.cpp
		src/McpManager.cpp
		src/BackgroundTasksManager.cpp
		src/WorkflowManager.cpp
		src/WorkflowRuntime.cpp
		src/GoalManager.cpp
		src/CronSchedulerManager.cpp
		# s18.7 bash 执行链判据批：BashRunner 只 include QFileInfo/QProcess/QStandardPaths/
		# QTimer（+ AgentConstants.h 同族纯 QtCore 头），完全符合上方「仅允许 QtCore-only 引擎
		# 进此清单」的硬纪律——它此前是**唯一零改动即可入表却漏着**的引擎 TU，AGENTS「覆盖现状」
		# 自 s15 起就登记「dangerWarning 安全关键却 0 直测」，本批兑现。
		src/BashRunner.cpp
		# s18.10 输入框 `/` 补全批：CommandCatalog.cpp 是自定义命令目录扫描口（QDir/QFile/
		# QFileInfo + CustomCommands.h 纯头），同样 QtCore-only——进此清单才能直测扫描判据
		# （文件名升序/保留名拒收/空正文拒收/frontmatter description 透传）。
		src/CommandCatalog.cpp
	)
	set_target_properties(lite-harness-tests PROPERTIES
		RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/tests"
		RUNTIME_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/tests"
		RUNTIME_OUTPUT_DIRECTORY_RELEASE "${PROJECT_BINARY_DIR}/tests"
	)
	# src/ 入搜索路径：测试直接 include 生产头（LineEnding.h 等 header-only 单源），
	# 测的是真实编译产物而非复制出来的算法副本
	# FluentUI/utils 入搜索路径：FluConfigStore.h 是纯 QtCore 的定位层（不拖 QtGui/QtWidgets），
	# 链 Qt6::Core 就能验路径解析与 JSON 读写往返，无需把 FluentUI::Utils 拉进测试目标
	target_include_directories(lite-harness-tests PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/src"
		"${CMAKE_CURRENT_SOURCE_DIR}/tests"
		"${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/FluentUI/utils"
	)
	# 与主目标同款 /W4 /utf-8；Qt6::Core 由上方 Widgets 的依赖传递保证可用，无需再 find_package
	target_compile_options(lite-harness-tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8>)
	# LITE_NO_FLU_LOG：TaskStore.cpp / AgentTeamsManager.cpp / BackgroundTasksManager.cpp 等
	# 同进主目标与本测试目标，均已迁
	# (LOG_XXX).noquote() 宏（FluLogUtils 前缀，见 src/LiteLog.h）。测试只链 Qt6::Core、不引
	# FluentUI::Utils，故本宏让 LiteLog.h 走退化分支（LOG_DEBUG→qDebug），(qDebug()).noquote()
	# 语法同样成立：ctest 继续读 stdout，测试 exe 也不被拖进 Qt6::Gui 的 DLL 依赖。
	target_compile_definitions(lite-harness-tests PRIVATE LITE_NO_FLU_LOG)
	# s18.7 文档分层批：tst_agentsize 要读仓库根的 AGENTS.md 与 docs/agents-ledger.md。
	# 仓库根经编译期注入，不用运行时反推——测试 exe 在 build/tests/，靠 `../..` 猜源码树会把
	# 构建布局变成隐式契约（换生成器或挪输出目录即静默走 skip 分支，闸门形同虚设）。
	# file(TO_CMAKE_PATH) 归一分隔符：Windows 反斜杠直接进 C 字符串字面量会被当转义吃掉。
	file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}" LITE_REPO_ROOT_FWD)
	target_compile_definitions(lite-harness-tests PRIVATE
		LITE_REPO_ROOT="${LITE_REPO_ROOT_FWD}")
	target_link_libraries(lite-harness-tests PRIVATE Qt6::Core)
	add_test(NAME lite-harness-tests COMMAND lite-harness-tests)
	# 超时兜底：套件含 git 子进程与文件 IO，挂死时不得拖住 CI 到 workflow 的 45 分钟上限
	set_tests_properties(lite-harness-tests PROPERTIES TIMEOUT 600)
endif()

# ---- CPack packaging (the single deployment/packaging path) ----

# The old in-place 'deploy' windeployqt custom target was removed as
# redundant; this install+CPack chain is now the only way to produce a
# distributable output. Pipeline: cpack -B build stages into an internal tree
# by running the generated cmake_install.cmake (defaults to Release for
# multi-config VS), then archives it. All app data (QSS/i18n/icon) is
# resource-embedded and every dependency (FluentUI & friends) is a static
# lib, so the package is just lite-harness.exe + Qt runtime + VC runtime,
# produced by the official qt_generate_deploy_app_script (windeployqt under
# the hood, which keeps the VC compiler runtime on by default).
# Pattern mirrors 3rdparty/FluentUI gallery packaging already vendored here.
option(LITE_PACKAGE "Generate CPack ZIP packaging for lite-harness" ON)
if (LITE_PACKAGE)
	# bin/ layout matches QtDeploySupport defaults (windeployqt deploys the Qt
	# DLLs and qt.conf next to the exe under bin/, plugins/translations at the
	# stage root, resolved from qt.conf at runtime).
	install(TARGETS ${TGT} RUNTIME DESTINATION bin)

	# Deploys Qt DLLs/plugins next to the staged exe at install (staging) time.
	qt_generate_deploy_app_script(
		TARGET ${TGT}
		OUTPUT_SCRIPT lite_harness_deploy_script
		NO_UNSUPPORTED_PLATFORM_ERROR)
	install(SCRIPT ${lite_harness_deploy_script})

	# The FluentUI sub-project registers its own install rules in the same tree
	# (Gallery exe + a duplicated Qt runtime under bin/, third-party
	# include/lib/share leftovers from cmark/ads/qmsetup). CMake includes child
	# cmake_install.cmake files before this directory's own rules, so this
	# root-level remove-code reliably runs last and strips them from the stage.
	install(CODE [[
		foreach(_junk include lib share res stylesheet code config i18n)
			file(REMOVE_RECURSE "${CMAKE_INSTALL_PREFIX}/${_junk}")
		endforeach()
		file(GLOB _stage_exes "${CMAKE_INSTALL_PREFIX}/bin/*.exe")
		foreach(_exe IN LISTS _stage_exes)
			if(NOT _exe MATCHES "lite-harness\\.exe$")
				file(REMOVE "${_exe}")
			endif()
		endforeach()
	]])

	set(CPACK_PACKAGE_NAME "${PROJECT_NAME}")
	set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
	set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-s${PROJECT_VERSION}-win64")
	# 安装包批改造（用户裁决：停发 zip，Release 只挂 NSIS 安装包）：自更新链已从「下载 zip
	# 就地换体」改为「下载 .exe → 校验 → 提权静默运行安装器 → 本实例退出 → 装完自动重启」
	# （UpdateManager::runInstaller，pickAssetName 判据同步改 -win64.exe）。zip 时代的双产物
	# 口径作废，成因与迁移链见台账安装包批。
	set(CPACK_GENERATOR "NSIS")
	# ---- NSIS 安装器外观与行为 ----
	set(CPACK_NSIS_DISPLAY_NAME "lite-harness")                      # Apps & features 显示名
	set(CPACK_NSIS_PACKAGE_NAME "lite-harness s${PROJECT_VERSION}")  # 安装器顶部标题（版本号随单源）
	set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\lite-harness.exe")    # 快捷方式图标取 exe 内嵌资源
	set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/LiteHarness.ico")
	set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/res/LiteHarness.ico")
	set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "${PROJECT_NAME}")        # 固定键：跨版本升级能找到旧安装
	set(CPACK_PACKAGE_INSTALL_DIRECTORY "lite-harness")
	set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)               # 检出旧版先询问卸载（配合固定键）
	set(CPACK_NSIS_MUI_FINISHPAGE_RUN "lite-harness.exe")            # 完成页勾选直启
	set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)                            # 高 DPI 屏安装界面不模糊
	set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/mowangshuying/lite-harness")
	# 安装路径=所有用户传统形态（用户裁决）：模板默认 $PROGRAMFILES64 + RequestExecutionLevel admin，
	# 即装到 C:\Program Files\lite-harness，双击安装弹一次 UAC 属正常流程；模板注册表/快捷方式走
	# SHCTX，admin 级即 HKLM——Apps & features 全机器可见。per-user($LOCALAPPDATA\Programs) 方案
	# 曾试（免 UAC）被否，勿改回；细节见台账。
	# 自更新交接在安装器侧的两条配套，实体在 cmake/nsis/{pre,post}install.nsh，这里只 !include：
	# ① 预等 2.5s：runInstaller 拉起安装器后本实例才走 close/exit，进程终止与文件句柄释放
	#    晚于安装器首个 File 指令，不等会撞锁部分失败（手动安装无进程在跑，多等无感）；
	# ② 数据根 config/ 与日志 log/ 都在安装目录下（<exe>/../config 单源），Program Files 对
	#    非提权进程只读——不授权 Users 则安装版实例写不了设置/会话/日志/自更新暂存，整个
	#    产品形态不可用。先预建再 /T 递归授权（首启 mkpath 在无写权限目录下会直接失败）。
	# 为什么不内联在 EXTRA 串里（本批实测四坑，勿回退）：CPack 写出 CPackConfig.cmake 时
	# **原样写出值**，cpack 读回再按 CMake 规则解一遍——引号必须写双转义 `\\\"`（值 `\"`，
	# 读回 `"`）；反斜杠给一层会被 `\c` 当转义吃掉并把 set 串提前截断，必须双写（值两个、
	# 读回一个）；NSIS 注释用 `#` 不用 `;`（CMake 列表分隔符）；且 NSIS 指令里路径必须是反斜杠
	# （`$INSTDIR/config` 会被吃掉 `/` 建成 `<INSTDIR>config`——首个安装版实测落在 Program Files
	# 根下），`!include` 同样不认正斜杠绝对路径（实测 could not find）。多行片段走 .nsh 文件
	# 一次绕开内容转义；include 路径经 TO_NATIVE_PATH 取反斜杠形态后逐个双写再入串。
	file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nsis/preinstall.nsh" _lh_nsh_pre)
	file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/nsis/postinstall.nsh" _lh_nsh_post)
	string(REPLACE "\\" "\\\\" _lh_nsh_pre "${_lh_nsh_pre}")
	string(REPLACE "\\" "\\\\" _lh_nsh_post "${_lh_nsh_post}")
	set(CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS "!include \\\"${_lh_nsh_pre}\\\"")
	set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "!include \\\"${_lh_nsh_post}\\\"")
	# 只打包 Unspecified 组件：FluentUI 子项目把第三方（qtadvanceddocking）的 include/share
	# 注册成了独立组件 headers/license，CPack 按组件分目录 staging，根级 install(CODE) 剥除段
	# 挂在 Unspecified 下够不着兄弟目录——首个安装版实测把 230KB 的 ads 头文件与 license
	# 装进了安装目录。这两个组件运行期零引用，直接排除出打包清单（剥除段保留兜 Unspecified 内泄漏）。
	set(CPACK_COMPONENTS_ALL Unspecified)
	include(CPack)
endif()
