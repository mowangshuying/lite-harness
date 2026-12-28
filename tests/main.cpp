// 测试入口：逐个调用套件，汇总计数，失败以非零退出码交给 ctest 判定。
// 新增套件只需在此加一行调用（套件实现见 tests/tst_<模块>.cpp）。
//
// 假绿门禁（s17.6 引入全局下界，s17.9 补逐套件下界）：套件的诚实跳过通道是
// TestHarness::skip + return 0——它既不计失败也不产生断言。于是「环境变量没配」的环境
// （曾经的 CI）里 4/5 套件整组 SKIP，进程仍返回 0，ctest 判通过：门禁形同虚设。
//
// 两道门禁各挡一类失效：
//   ① 全局 LITE_TEST_MIN_PASS（CI 注入）——挡「夹具变量整体缺失」这种一次性掉几百条的
//      塌方（本机实测：带夹具 2075 / 不带 1099，差 976，远大于余量）。
//   ② 下面的 kSuiteFloors 逐套件下界——挡「某个套件静默消失」。全局下界挡不住这条：
//      31 个套件里 30 个的实跑条数都小于全局余量（204），删掉 main 里任意一行 runSuite
//      调用（除 agentteams 263 条）CI 仍然全绿。逐套件表把「每个套件至少跑到多少条」
//      变成硬条件，并且**表里有的名字必须被跑到**——套件被取消注册或改名同样判失败。
//
// 下界取值口径（重要，别照抄带夹具的数）：一律取该套件**不设 LITE_TEST_TMPROOT** 时的
// 实跑条数，即「最坏情况也成立」的下限，故本地无夹具跑与 CI 带夹具跑都恒满足；
// 后续给套件**加**断言无需改表（下界只朝下约束），只有「套件消失」或「断言被删到低于
// 下限」才触发。四个纯夹具套件（messagebus / taskstore_lease / worktree / agentteams）
// 无夹具时本就 0 条，下界记 0——它们靠「必须被跑到」那条兜住，不靠条数。
// 本机不设 LITE_TEST_MIN_PASS 时行为不变（②始终生效，与夹具无关）。

#include "TestHarness.h"

#include <QtGlobal>
#include <cstdio>
#include <cstring>

int tst_lineending();
int tst_messagebus();
int tst_taskstore_lease();
int tst_worktree();
int tst_agentteams();
int tst_mcpmanager();
int tst_agentrecovery();      // s15：零夹具，任何环境全跑
int tst_backgroundtasks();    // s15：零夹具，任何环境全跑
int tst_workflowmanager();    // s16：纯函数组恒跑 + 文件产物组夹具门控
int tst_workflowruntime();    // s16：limits/脚本组恒跑 + 端到端组夹具门控
int tst_compacttokens();      // 计量单源纯头（CompactTokens.h），零夹具，任何环境全跑
int tst_settingscache();      // 设置读缓存纯头（SettingsCache.h），判据组恒跑 + 文件组夹具门控
int tst_usagetokens();        // 用量计量纯头（UsageTokens.h），零夹具，任何环境全跑
int tst_streamrate();         // 输出速度纯头（StreamRate.h），零夹具，任何环境全跑
int tst_goalmanager();        // s17：goal 引擎六门/七决策/转录预算，零夹具，任何环境全跑
int tst_cronmanager();        // s17 P1：cron 判据 + 台账快照，零夹具（durable=false 不触盘），任何环境全跑
int tst_uiscale();            // UI 优化 P1-11：字号/DPI 策略名/几何编解码判据，零夹具，任何环境全跑
int tst_fluconfigstore();     // FluentUI 配置定位层（FluConfigStore.h）：三段定位/格式折叠/JSON 后端，判据组恒跑 + 文件组夹具门控
int tst_fluconfigutils();     // FluentUI 配置门面（FluConfigUtils）：configure 注入→后端重建→读写往返，缺省组恒跑 + 落盘组夹具门控
int tst_litepaths();          // 运行时路径锚点单源（LitePaths.h）：存储根反推/中间层只一次/空 ID 回退，零夹具恒跑
int tst_pathguard();          // 沙箱围栏多根判定（AgentPathGuard.h）：边界/大小写/fail-closed，零夹具恒跑
int tst_configmerge();        // 配置合流不变量（P2）：两侧同路径同格式、合写不互覆、json 大小写口径，判据组恒跑 + 落盘组夹具门控
int tst_sessionstore();       // 会话索引并入 config.json（app/sessions）：读写换轨、不抹别人键、坏形态降级、旧 index.json 迁移四分支
int tst_uiux();               // P1 UI 优化：命中区下限/组前缀契约/写失败可观测/数值域自洽，判据组恒跑 + 写失败组夹具门控
int tst_tooltagkind();        // P2：工具名→标签类别映射（ToolTagKindNames.h），零夹具恒跑
int tst_toolnames();          // P2：工具名常量表契约（ToolNames.h 交叉映射），零夹具恒跑
int tst_navkeys();            // P2：导航键前缀一致性（NavKeys.h），零夹具恒跑
int tst_layoutconst();        // P2：布局常量自洽（LayoutConstants.h），零夹具恒跑
int tst_agentconst();         // P2：智能体数值域与键名契约（AgentConstants.h），零夹具恒跑
int tst_compacttranscript();  // 压缩转写回溯（CompactTranscript.h），零夹具恒跑
int tst_activityledger();     // 会话每日 token 消耗账本（ActivityLedger.h）：阈值/日期键/累加/求和/截断恒跑 + 读写往返/脏数据降级夹具门控
int tst_heatmapgrid();        // 热力图网格算术（HeatmapGrid.h）：371 满矩形 / 末格恒为 today / cellOf↔dateOfCell 互逆 / 窗口外 / 月份标签按月号去重、首列补标让位给同号 1 号锚点，零夹具恒跑
int tst_memoryrules();      // 记忆纯判据（MemoryRules.h）：frontmatter 回落/slug 撞名/括号配对状态机/去重门槛/写读往返，零夹具恒跑
int tst_toolschema();       // 工具 schema 单源（ToolSchema.h）：信封骨架/required⊆properties/类型专属关键字配对/todo enum+maxItems 同源/无 default/additionalProperties 四把锁/workflow 委托同源，零夹具恒跑
int tst_sessionkeys();      // 会话键算术纯头（SessionKeys.h）：两族键形态/归属反解/生成 dataId 形状/不相交的真实理由(长度非字母表)/撞车谓词与旧注释证伪，零夹具恒跑
int tst_projectinstructions(); // s17.11 项目指令文件纯头（ProjectInstructions.h）：两级候选顺序/命中即止的探测次数/空段省略/截断如实标注/'%'不展开/签名三字段任一变即换，零夹具恒跑
int tst_agentssplit();         // s18.9 项目指令拆分纯头（AgentsSplit.h）：围栏状态机/H1·H2·H3 归属/多 H1 降级/slug 与撞名/索引渲染/单模块截断/CRLF 归一，零夹具恒跑
int tst_updaterules();         // s17.12 自更新判据纯头（UpdateRules.h）：版本数值比较(补丁位陷阱/三段形态 s17.13.1 起/一段形态 s18 起)/资产择优/digest fail-closed/zip 条目映射挡 zip-slip/包根推导/换体计划确定性/marker 一条不可删即整体作废，零夹具恒跑
int tst_providerspec();      // s18.3 多 Provider 数据层纯头（ProviderSpec.h）：基址归一与合法性、id 确定性防撞、解析容错与上限、旧三键回落、按模型名路由、/models 三形态解析、拉取合并撞名拦截，零夹具恒跑
int tst_contexttrim();         // 上下文成组裁剪内核纯头（ContextTrim.h）：配对不变量/keepHead 头部保护/oldest-first/孤立 tool 兜底/目标比 4/5 与 1/2/幂等，零夹具恒跑
int tst_scrollsettle();        // s18.5 贴底算术与跟随态判据纯头（ScrollSettle.h）：range 算术/新件 hidden 对布局 min 贡献 0/两阶段落点/缺口/近底阈值 80 边界，零夹具恒跑
int tst_modelprefs();          // s18.5 模型管理弹窗每模型偏好纯头（ModelPrefs.h）：effort 四档归一/window 三档互映/严格布尔/显示过滤保序/窗口回落/thinkingParams 关思考不带 effort/自定义清单两形态，零夹具恒跑
int tst_toolcallacc();         // SSE tool_calls 增量累加器纯头（ToolCallAccum.h）：增量缓冲终局组装/占位过滤/index 对齐/覆写口径/首帧双写修复/旧接线参照等价，零夹具恒跑
int tst_pastetext();           // 粘贴文本归一纯头（PasteText.h）：行尾归一/C0 与隐形字符剥离/空白族折叠/三类保留项/幂等/代理对不拆，零夹具恒跑
int tst_messagecontent();      // s18.6 图片输入批消息 content 形态纯头（MessageContent.h）：纯串/parts 两形态组装/摊平带标记/拼接不丢图/张数去重/发送末段展开与三降级/历史往返，零夹具恒跑
int tst_bubbleledger();      // s18.8 流式气泡账本守卫（读 src/MessageBubbleWidget.cpp 剥注释后断言）：ensureLiveView 绝不碰 m_liveText、appendText 取视图先于写账本、每个 m_liveView=nullptr 必配 m_liveText.clear()——用户报「AI 回复开头被吞几个字」的回归守卫，零夹具恒跑
int tst_slashcommands();       // 斜杠命令单源纯头（SlashCommands.h，零 IO）：命令名逐字/裸命令与带参判定/argumentOf 与旧 mid(6) 逐字节等价/help 清单覆盖每条命令与六别名/版本串由宿主传入不碰宏/about 简介首行复用版本行/help 清单行数与命令行下标双钉/回显串不命中失败前缀/读源码钉隔离（不 include AgentLoop.h、GoalManager 不再持字面量、两信号共用一个槽），零夹具恒跑
int tst_weboffload();          // web_fetch 交付侧卸载判据纯头（WebOffload.h，零 IO）：阈值三态/失败串绝不落盘（防 Error: 前缀被换形洗白）/已卸载形态幂等/落盘失败退回原样（防成功抓取被误判失败）/默认满额必触发/盘形字面量单源，零夹具恒跑
int tst_webrules();            // web_fetch 判据纯头（WebRules.h，零 IO）：URL 归一与校验/SSRF 字面 IP 门（含十进制与 IPv6 形态）/重定向逐跳再判/字节与字符双闸门/内容类型分派/HTML→正文抽取与实体解码/失败文案前缀/回执截断标注，零夹具恒跑，不发任何真实网络请求
int tst_agentsize();           // s18.7 文档分层批闸门：AGENTS.md 注入窗口锚点在窗 + 台账落点存在且与正文不双写（体量棘轮 s18.8 经用户裁决移除；读仓库根两文件，仅 QtCore，LITE_REPO_ROOT 编译期注入）
int tst_bashrunner();          // s18.7 bash 执行链判据（BashRunner.cpp，首个「零改动即可入表却漏着」的 QtCore 引擎 TU）：dangerWarning 匹配语义与 Error: 承重前缀 / 空条目等于全拦 / truncateOutput 上限判据 > 非 >= 与 isEmpty 兜底 / finalizeOutput 超时分支先于读缓冲，零夹具恒跑
int tst_imageattach();         // s18.6 图片附件载荷纯头（ImageAttach.h）：魔数嗅探含五类正例与六类负例/MIME↔扩展名两向往返/内容哈希命名/附件名形态守卫（越界·分隔符·盘符全拒）/引用两向/体量与张数闸门边界/data URL 拼装，零夹具恒跑
int tst_agentteamtools();      // 队友侧 10 工具 schema 判据（AgentTeamTools.h 抽头批，AgentLoopTeam.cpp 首个可测切口）：数量与名字集合逐字（submit_plan/send_message 不在 ToolNames 用字面量）/ D5 Lead 独占件与 mcp__ 零出现 / OpenAI 信封与 parameters.object / list_tasks 省略 required 键（lcc 同型）/ bash 无 run_in_background / desc 句号 parity 逐字 / static 缓存稳定性，零夹具恒跑
int tst_webfetchdecide();      // WebFetcher 编排层纯决策判据（WebFetchDecide.h 抽头批，WebFetcher 链 Qt6::Network 进不了测试目标）：重定向判定 3xx 且带 Location（300/399 边界含）/ body 溢出按实际累积字节判且恰在上限不触发 / 终局失败折叠优先级序（溢出 > 超时 > 无响应 > 非 2xx > 200 但 transport 错）逐场景钉死，文案单源仍在 WebRules，零夹具恒跑
int tst_webmarkdown();       // web_fetch HTML→Markdown 纯头（WebMarkdown.h，零 IO）：scanTag 属性解析（引号内 '>' 不切标签）/ escapeText 行首 '#'/'N.' 与 '>' 单转义 / resolveHref 相对→绝对与 javascript: 丢弃 / 标题段落列表代码引用表格强调各成形态 / 空强调擦除标记（防悬挂 '**' 连锁错配）/ pre 内 markup 只出文本 / hidden 与 aria-hidden 抑制不外溢 / ragged 与 colspan 表格降级不编造网格 / 未闭合与游离闭合标签降级 / 400 层嵌套不崩 / 软上限截断保头部，零夹具恒跑
int tst_webencoding();       // web_fetch 声明字符集解码纯头（WebEncoding.h，零 IO；真实调用 kernel32 MultiByteToWideChar，确定性无副作用）：BOM 四态 / UTF-16 手工字节序 / Content-Type 与 <meta charset> 提取（引号·大小写·首声明胜出·嗅探窗外不算）/ 别名→代码页表与 iso-8859-N·cp125N 泛化 / 真实转码向量（GBK·Big5·Shift-JIS·EUC-KR·Latin-1·cp1252）/ 严格先行与「八分之一受损即拒」回落 / BOM > HTTP > meta > UTF-8 优先级链，零夹具恒跑
int tst_memoryrecall();       // 召回链纯逻辑判据（MemoryRecall.h 抽头批，MemoryManager include QOpenAi.h 进不了测试目标）：recentUserText 倒序取非空 user 正序拼接与 4000 截断 / dialogueText 12 条窗口与 unknown 兜底 / keywordMemorySelection 分词规则（英文 3+、CJK 2+，lcc 逐字）与计分降序文件名升序 tie-break 及零分排除 / buildRecallPrompt catalog 空白折叠与模板逐字 / parseRecallSelection 整数门槛越界去重封顶，零夹具恒跑
int tst_themelink();           // 主题链接色单源纯头（ThemeLinkColor.h）：三主题映射 / 未知回落 / #RRGGBB 字面格式，零夹具恒跑
int tst_customcommands();      // 用户自定义斜杠命令纯头（CustomCommands.h）：文件名→命令名/保留名拒收/frontmatter description/$ARGUMENTS 与 $1..$9 展开/无占位符参数追加/help 自定义段插尾注之前/LitePaths commands 目录单源/接线隔离（读源码），零夹具恒跑
int tst_todostate();
int tst_grep();            // 内容检索判据纯头（GrepSearch.h）：glob 模式转正则（自 runGlobIn 迁入，glob/grep 共用）/ 二进制 NUL 嗅探 / 行切分末尾换行不产空行 / 命中与上下文装配（相邻命中合并、远距分段、上下文钳边界、单文件上限、CRLF 归一）/ 空命中与两条截断说明各自独立，零夹具恒跑
int tst_editcheckpoint();  // 编辑快照判据纯头（EditCheckpoint.h）：路径→键大小写不敏感同键 / seq 零填充保字典序==写入序 / 台账行渲染解析往返 / 坏行降级 / latestSnapshot 取末条且不被别家与脏行干扰 / pruneLedger 按文件额度裁最旧正文，零夹具恒跑
int tst_readpaging();      // read_file 分页判据纯头（ReadPaging.h，参照 opencode offset/limit/next）：limit 归一 / 窗口算术（正 offset、负 offset 尾部倒数、past-end 回交尾、空文件）/ 超长行摘录边界 / 截断措辞带可操作 next 指针 / Error 折叠前缀 / 接线读源钉 IO 侧真调判据且旧 QTextStream 切行已让位，零夹具恒跑
int tst_editmishint();     // edit_file 失配定位判据纯头（EditMissHint.h，参照 opencode missHint）：同形字符与空白归一（只进比较域）/ 行投票定位（过半数门槛、纯符号行不投票）/ 「new_string 已应用」提示与短串假提示防线 / 最接近行带 offset=N next 指针且不越匹配区 / 接线读源钉失配真调判据 + 归一化绝不进写回域 + BOM 单源，零夹具恒跑
int tst_encodingguard();  // 文本编码合法性判据纯头（EncodingGuard.h）：窗口截断尾剥离（防「合法文件+窗口边界截断」误判）/ BOM 先剥再往返（fromUtf8 吃 BOM）/ 窗口与整文件两口径（整文件裸前导即非法、窗口尾部可剥）/ 接线读源钉三面分工（edit 拒绝 / read 警告不含 Error: / write 拒绝覆盖且先于快照），零夹具恒跑
int tst_mcpprotocol();     // MCP stdio 传输层判据纯头（McpProtocol.h）：请求帧四键+结尾换行 / 通知帧不带 id / initialize 参数 / 按 '\n' 分帧且尾段留缓冲 / 空行不是消息 / frameId 只认 double（字符串 id 不是配对键，悬挂请求永不收口）/ 错误帧承重前缀 / tools/list 丢无名工具 / tools/call 取文与 isError 前缀 / 非 text 项不拼接，零夹具恒跑，不发任何进程或网络请求          // todo 三态归一判据（TodoState.h 渲染收口批，setTodos/rebuildRows 两处逐字一致映射抽头）：in_progress→active（●）/ completed→done（✓）/ 其余→pending（○）记号码点与行状态字符串逐字钉死 + 未知空串前向兼容，零夹具恒跑
int tst_websearchrules();  // web_search 判据纯头（WebSearchRules.h，零 IO）：provider 名单解析 / 配置门 fail-closed（brave/tavily 要 key、searxng 要 endpoint 且不代猜 scheme）/ max_results 钳制 / 三 provider 请求装配（GET/POST、URL 编码承重、header 与 body 形态）/ 内容类型闸（验证码页拒收）/ 两族 JSON 解析与形状卫兵（错误载荷不得读成零命中）/ 回执诚实标注 / 终局失败折叠优先级序，零夹具恒跑，不发任何真实网络请求
int tst_slashcompletion(); // s18.10 输入框 `/` 补全纯判据（SlashCompletion.h）+ 目录扫描口（CommandCatalog.cpp）：上下文判定/前缀过滤/应用补全/选中环绕/候选表合并/描述单源/接线隔离，零夹具恒跑 + 目录扫描夹具组
int tst_sidebarmodel();    // 侧栏/下拉模型显示判据单源（SidebarModelSource.h）：空值/精确 ref/routeRef 表序兜底（防「显示甲家打到乙家」）/非规范 id 反推裸名/route 查无退裸名首条/全落空 -1 + 接线读源断言（薄壳转发、setSessionMeta 单点），零夹具恒跑
int tst_qopenairules();       // QOpenAi 传输层纯判据头（QOpenAiRules.h 抽头批，QOpenAi.cpp 链 Qt6::Network 进不了本目标）：重试判定 429/5xx 与 4xx 分界/指数退避钳 [0,6] 防位移 UB/尾斜杠归一与端点拼装/错误体解析核（残体合并+message[code]+截400+空体回落）/529 换模三条件（达界+配置非空+未消耗），零夹具恒跑
int tst_replaychunk();         // 长会话分帧回放纪律（读 src/ChatSessionPage.cpp 剥注释后断言）：两档常量值钉 40/5 与阈值>帧/replayHistory 分流+游标置位+禁输入/续帧 singleShot(0,this) 让出且不碰 m_replaying 与贴底/末帧独占 m_replaying 落地+唯一贴底+恢复输入+游标复位+模型三步/restoreFromDisk 尾三步已挪走/clearMessageStream 中止防御/零线程，零夹具恒跑
int tst_subagentrules();       // SubAgent 判据纯头（SubAgentRules.h 抽头批，SubAgent.cpp 链 Qt6::Network 进不了本目标）：白名单 6 件过滤与顺序保持/bash 剥 run_in_background（schema 层禁后台）与非白名单剔除/透传逐字段相等/system prompt 锚点/停跑与兜底与 API 失败文案，零夹具恒跑
int tst_collapsiblelazy();     // 折叠块懒物化书写纪律（读 src/CollapsibleBlock.cpp、ToolBlock.cpp、ThinkingBlock.cpp/.h 剥注释后断言）：懒创建三件套/真值源先落账/折叠态解引用守空/折叠态免测量/子类零直写文档/徽标 isHidden 判占位，零夹具恒跑
int tst_teamrules();           // TeammateRuntime 判据纯头（TeammateRules.h 抽头批，TeammateRuntime.cpp 带编排依赖进不了本目标）：system prompt 插值与修④段/任务卡三段逐字含空行形态/锚外推同口径算术与无效四分支/锚采纳守卫边界/shutdown ack/信箱类型归一与托盘文案/消息形态三件（role 字面量·tool_calls 条件插入·tool 三键），零夹具恒跑
int tst_toolcallrules();       // 工具调用读侧判据纯头（ToolCallRules.h 抽头批，AgentLoop 家族带 moc 链 Qt6::Network 进不了本目标）：toolSummary 逐工具摘要与固定文案/callToolName·callToolArgsText 读法/parseToolCall 严格解析（errorText 承重前缀与 100 字符截断）/parseToolArgsText 宽容解析，零夹具恒跑
int tst_skillrules();          // 技能判据纯头（SkillRules.h 抽头批，AgentLoopSkills.cpp 带 moc 进不了本目标）：frontmatter 定位与极简 YAML 平面标量（last-wins/引号剥离/name:x 拒）/name·description 缺省推导与 #·空白清洗/catalog 拼装，零夹具恒跑

// 逐套件下界表（口径见文件头②）：floor = 该套件不设 LITE_TEST_TMPROOT 时的实跑条数。
// 全表求和 = 1585（s17.12 自更新判据批 +137、进度环分母判据 +18、s17.13.1 三段版本判据 +19、
// s18 一段版本判据 +24、s18 热力图月份标签去重 +12、s18 子代理上下文压缩成组裁剪内核 +48、workflow A+B+C 修复批 +3 后），
// 与本机无夹具全量实跑 pass=1585 fail=0 skip=35 逐条对上；带夹具实跑 pass=2596 fail=0 skip=1
// （s18 子代理压缩批两形态复测；旧注「夹具通道跑不起来」系 s17.13.1 批本机现象，夹具根须落在仓库构建树内）。
// s18.5 贴底算术守卫批 +32 后全表求和 = 1716，与本机无夹具全量实跑 pass=1716 fail=0 skip=35 逐条对上；
// 带夹具实跑 pass=2727 fail=0 skip=1（套件 40 个，三口径 40/40/40）。上面 1585/2596 那组是 s18 子代理
// 压缩批的现值，按「历史登记值原样保留」不动，本块不复用其数字。
// s18.5 模型管理弹窗批 +73（tst_modelprefs，零夹具恒跑）后全表求和 = 1789，与本机无夹具全量实跑
// pass=1789 fail=0 skip=35 逐条对上；带夹具实跑 pass=2805 fail=0 skip=1（套件 41 个，三口径 41/41/41）。
// 串钥与 tool_call 参数修复批 +33（新增 tst_toolcallacc 25 条、providerspec ⑳ 凭据装配 +8，
// 均零夹具恒跑）后全表求和 = 1822，与本机无夹具全量实跑 pass=1822 fail=0 skip=35 逐条对上；
// 带夹具实跑 pass=2838 fail=0 skip=1（套件 42 个，三口径 42/42/42）。
// 输入框粘贴纯净化批 +51（新增整套 tst_pastetext，守 PasteText.h 的归一判据，零夹具恒跑）后全表
// 求和 = 1873，与本机无夹具全量实跑 pass=1873 fail=0 skip=35 逐条对上；带夹具实跑 pass=2889
// fail=0 skip=1（套件 43 个，三口径 43/43/43；上面 1822/2838 那组是本批前一登记的现值，按
// 「历史登记值原样保留」不动，本块不复用其数字）。
// s18.6 图片输入批 +162（新增整套 tst_messagecontent 60 条守 MessageContent.h 的形态判据、
// 整套 tst_imageattach 93 条守 ImageAttach.h 的嗅探/命名/形态守卫/闸门/data URL；另给
// tst_compacttokens 补 ⑦ 组图片定值成本 9 条，48→57）后全表求和 = 2035，与本机无夹具全量
// 实跑 pass=2035 fail=0 skip=35 逐条对上；带夹具实跑 pass=3051 fail=0 skip=1（套件 45 个，
// 三口径 45/45/45）。三组全为零夹具恒跑——图片这件事的判据没有一处需要盘上夹具，读盘在
// 宿主侧、本批判据全是纯函数（附件字节经 std::function 注入桩，同 ProjectInstructions 那套）。
// 上面 1873/2889 那组是本批前一登记的现值，按「历史登记值原样保留」不动。
// 服务商模型列表串家修复轮 +12（给 tst_providerspec 补 ㉑ 组 ownerIdOfModel 判据：归属命中/
// 别家不误命中/查无与空白名不认领/空表/与 route 同 trim 口径/逐条对表 3 条循环展开/
// 手改重名取首个 + allModels 同向，零夹具恒跑）后全表求和 = 2047，与本机无夹具全量实跑
// pass=2047 fail=0 skip=35 逐条对上；带夹具实跑 pass=3063 fail=0 skip=1（套件仍 45 个，
// 三口径 45/45/45，本轮不新增套件）。上面 2035/3051 那组是图片输入批的现值，原样保留。
// cron 7 段式批 +11（tst_cronmanager 26→37：validateCron 7 字段报错族、秒/年 AND 匹配、
// pollDueJobs 逐秒补匹配，零夹具恒跑）后全表求和 = 2058，与本机无夹具全量实跑
// pass=2058 fail=0 skip=35 逐条对上；带夹具实跑 pass=3074 fail=0 skip=1（套件仍 45 个，
// 三口径 45/45/45，本轮不新增套件）。上面 2047/3063 那组是服务商模型列表串家修复轮的现值，原样保留。
// cron 漏秒修复批 +3（tst_cronmanager 37→40：新增 testPollSubSecondDrift 钉住 pollDueJobs 补匹配
// 基准带亚秒余数时「整轮零检查、被跨过的整秒永不回补」——QTimer 1s 节拍相邻两拍的墙钟差可略
// 小于 1s（上拍被事件循环延迟、本拍追平），带 .500 余数的 QDateTime 基准会让 from > moment，
// 秒位限定表达式整周期漏触发（实测 999ms 稳态节拍跑 20000 拍仅覆盖 1 枚整秒）；基准改 epoch
// 整秒轴 m_lastPollSec 后每枚整秒至多查一次且不漏，零夹具恒跑）后全表求和 = 2061，与本机无
// 夹具全量实跑 pass=2061 fail=0 skip=35 逐条对上；带夹具实跑 pass=3077 fail=0 skip=1（套件仍
// 45 个，三口径 45/45/45，本轮不新增套件）。上面 2058/3074 那组是 cron 7 段式批的现值，原样保留。
// cron 锚定与 Quartz 写法批 +12（tst_cronmanager 40→52：testStepAnchorAndQuartzAliases 钉 `*/N`
// 以各字段**自己的域下界**为锚——日位 */2 得 1,3,5… 而非旧 `value%N` 的 2,4,6…（「每 N 天」整体
// 偏一天、1 号永不触发），月位 */3 得 1,4,7,10，年位 */10 以 1970 为锚；逗号项内步长透传锚
// （`2,*/4` 的步长项仍按域下界）；下界 0 字段两锚法逐字等价作回归护栏。另钉 `?` 占位仅日/周位
// 合法且**校验与匹配同源**（否则「登记成功、永不触发」测不出）、周名 SUN..SAT 与月名 JAN..DEC
// 大小写不敏感展开、未知字母名仍逐字拒绝，零夹具恒跑）后全表求和 = 2073，与本机无夹具全量实跑
// pass=2073 fail=0 skip=35 逐条对上；带夹具实跑 pass=3089 fail=0 skip=1（套件仍 45 个，
// 三口径 45/45/45）。上面 2061/3077 那组是 cron 漏秒修复批的现值，原样保留。
// cron 端到端收口批 +4（tst_cronmanager 52→56：在 testStepAnchorAndQuartzAliases 尾部补
// scheduleJob + pollDueJobs 全链路——`0 30 9 ? * MON *` 登记成功、周一带毫秒余数节拍真触发、
// marker 落整秒 09:30:00、周二同时分不触发。纯静态判据测不出「validateCron 与 cronMatches
// 任一侧漏 preprocessCronField」造成的「登记成功、永不触发」，只有走全链路才钉得住同源契约；
// 零夹具恒跑）后全表求和 = 2077，与本机无夹具全量实跑 pass=2077 fail=0 skip=35 逐条对上；
// 带夹具实跑 pass=3093 fail=0 skip=1（套件仍 45 个，三口径 45/45/45）。上面 2073/3089 那组
// 是 cron 锚定与 Quartz 写法批的现值，原样保留。
// s18.7 优化批 +54（新增 tst_bashrunner 39 条：把自 s15 起就登记「dangerWarning 安全关键却
// 0 直测」却一直没兑现的 src/BashRunner.cpp 加进测试目标 TU 清单并钉住四组判据——
// dangerWarning 匹配语义与 "Error: " 承重前缀 / 空条目等于全拦 / truncateOutput 判据是 >
// 非 >= 且兜底走 isEmpty 非 trimmed / finalizeOutput 超时分支先于读缓冲；新增 tst_agentsize
// 15 条：守 AGENTS.md 注入窗口的 6 个规则锚点在窗 + 体量棘轮 + 台账落点非空且与正文不双写，
// 仓库根路径经 CMake 编译期注入 LITE_REPO_ROOT，不用 `../..` 反推以免把构建布局变成隐式契约。
// 两套件均零夹具恒跑，故两形态等量上涨）后全表求和 = 2131，与本机无夹具全量实跑
// pass=2131 fail=0 skip=35 逐条对上；带夹具实跑 pass=3147 fail=0 skip=1（套件三口径
// 47/47/47）。上面 2077/3093 那组是 cron 端到端收口批的现值，原样保留。
// s18.8 气泡账本批 +21（新增整套 tst_bubbleledger 21 条，守 src/MessageBubbleWidget.cpp 三条
// 纪律：视图分配绝不碰账本 / 取视图先于写账本 / 每个 m_liveView 置空必配账本清零——即用户报
// 「AI 回复开头被吞几个字」的回归守卫。气泡类需 Qt6::Widgets+moc 进不了测试 TU，故沿
// tst_agentsize 先例读源码剥注释后断言；本条判据本就是「跨函数书写顺序」，文本断言测的是本体
// 而非副本）后全表求和 = 2152，与本机无夹具全量实跑 pass=2152 fail=0 skip=35 逐条对上；
// 带夹具实跑 pass=3168 fail=0 skip=1（套件三口径 48/48/48）。上面 2131/3147 那组是 s18.7
// 优化批现值，原样保留。CI LITE_TEST_MIN_PASS 2832→**2851**（3168×0.9≈2851.2 取整，余量约 10%）。
// **本批同时补回被六个批次欠账的 CI 门禁余量**：2302 是 s18 ContextTrim 批按 2558×0.9 算的，
// 其后 providerspec/modelprefs/imageattach/messagecontent/pastetext/toolcallacc/scrollsettle/
// cron 各批加断言都没上调下界，实跑已到 3093 而门禁仍 2302——余量从自述的约 10% 悄悄涨到
// 26.5%（允许 791 条断言凭空消失不报警）。现按同一口径 3147×0.9≈2832 上调，余量回到约 10%；
// AGENTS「断言数口径」节「台账与 CI 注释后续上调两处同写」的纪律自本批恢复。
// web_fetch 判据批 +304（新增整套 tst_webrules 304 条，守 src/WebRules.h 纯头：URL 归一与
// 校验族 / SSRF 字面 IP 门（IPv4 十进制与零填充、IPv6 压缩与内嵌 v4、环回与站点本地与唯一本地）/
// 重定向逐跳再判与 https→http 降级拒绝 / 字节与字符双闸门 / 内容类型分派与魔数嗅探 / HTML→正文
// 状态机（raw-text 跳过、容器跳过、pre 逐字、实体解码、截断标注）/ 九条 "Error: " 文案前缀 /
// 回执形态，零夹具恒跑——判据全是纯函数，IO 侧 WebFetcher.cpp 链 Qt6::Network 因而进不了测试目标，
// 本套件刻意不发任何真实网络请求）后全表求和 = 2456，与本机无夹具全量实跑 pass=2456 fail=0 skip=35
// 逐条对上；带夹具实跑 pass=3403 fail=28 skip=2（套件三口径 49/49/49，实测三处相同）。
// 那 28 条全部落在本批未触碰的 worktree/litepaths/pathguard——本机 `mklink /J` 被安全策略拒、
// 夹具根非盘根，属环境性既有失败（上一轮基线同形），非本批回归。CI LITE_TEST_MIN_PASS 现值 2851
// 本批未上调（3403 > 2851，门禁效力不减，口径同 s18.3/s18.5/图片输入批）。上面 2152/3168 那组
// 是 s18.8 气泡账本批现值，原样保留。
// 上一登记「求和 1275 / 无夹具 1099」两处本就不等——1099 是
// s17.9 热力图批的旧值随批漏改，自本条起以实跑为准。
// s18.9 项目指令拆分批 +70（新增整套 tst_agentssplit 70 条，守 src/AgentsSplit.h 纯头：
// 围栏状态机（```/~~~、3 空格缩进、未闭合吞尾）/ H1·H2·H3 归属与多 H1 降级 / slug 关键词
// 映射与撞名 -2 / 索引渲染（generated 标记·加载纪律·模块清单·正文不泄漏）/ 单模块截断 /
// CRLF 归一；另给 tst_projectinstructions 补 ⑧ 组 11 条（49→60）、tst_litepaths 补 ⑤ 组 5 条
// （29→34）、tst_agentconst 补 ⑥ 组 5 条（16→21）——四套件均零夹具恒跑）后全表求和 = 2694，
// 与本机无夹具全量实跑 pass=2694 fail=0 skip=35 逐条对上；带夹具实跑 pass=3710 fail=0 skip=1
// （套件 52 个，三口径 52/52/52）。上面 3403/2456 那组是 web_fetch 判据批的现值，原样保留。
// CI LITE_TEST_MIN_PASS 现值 2851 本批未上调（3710 > 2851，门禁效力不减，口径同前几批）。
// web_search 判据批 +133（新增整套 tst_websearchrules 133 条，守 src/WebSearchRules.h 纯头：
// provider 名单解析 / 配置门 fail-closed（brave/tavily 要 key、searxng 要 endpoint 且不代猜
// scheme）/ max_results 钳制 / 三 provider 请求装配（GET/POST、URL 编码承重、header 与 body
// 形态）/ 内容类型闸（text/html 验证码页拒收，text/* 宽松前缀已收窄为仅 text/plain）/ 两族
// JSON 解析与形状卫兵（{"detail":...} 错误载荷不得读成零命中）/ 回执诚实标注（预算裁剪时
// Results 行只计实含块数）/ 终局失败折叠优先级序镜像 WebFetchDecide，零夹具恒跑）后全表
// 求和 = 2909，与本机带夹具全量实跑 pass=3943 fail=0 skip=1 逐条对上（套件 60 个，三口径
// 60/60/60）。同批 AGENTS.md 搬出批把 7 处实测数字/历史成因搬进台账并压缩本批从句，
// AGENTS.md 终态 27,834 < 28,000 棘轮内（本批前 HEAD 基线 27,991，峰值曾触 28,171）。
// 服务商改名入口批 +12（给 tst_providerspec 补 ⑤'''' 组 renameProvider 判据：改名与 trim、
// id/baseUrl/token/models 全字段保留、别家不受牵连、纯函数不改入参、改名后 ref 仍按 providerId
// 精确路由、dropdownLabelForRef 显新名、空名与纯空白拒绝并报 empty-provider-name、未知 id 拒绝、
// 与他家重名放行、超长截到 kProviderNameMax，零夹具恒跑）后 providerspec 146→158。
// **本批同时清掉 kSuiteFloors 的跨批欠账**：登记前全表求和 2909，无夹具实跑已到 2979，
// 差 70 分处五套件的陈旧下界——providerspec 110→158（+48，其中本批 +12、此前各批欠 36）、
// projectinstructions 49→60（+11）、agentteamtools 35→41（+6）、litepaths 29→32（+3）、
// agentconst 16→18（+2）。逐处按当轮实跑核对后补齐，求和 2909+70 = **2979** 与本机无夹具
// 全量实跑 `pass=2979 fail=0 skip=35` 逐条对上；带夹具实跑 `pass=3991 fail=0 skip=1`
// （套件 60 个，三口径 60/60/60，本批不新增套件）。
// **口径纠正**：上一条把「求和 2909」写成与**带夹具** 3943 对上，与本表自述口径（floor = 不设
// LITE_TEST_TMPROOT 的实跑条数，故求和应对**无夹具**值）矛盾——2909 恰是当时的无夹具求和，
// 那句是拿错了对照列、不是判据变了。此后各批：求和对无夹具、CI 下界对带夹具，两列别混。
// CI LITE_TEST_MIN_PASS 3581→**3591**（3991×0.9≈3591.9 取整，仍留约 10% 余量）。
// 主题链接色批：新套件 themelink +5（ThemeLinkColor.h 纯头，零夹具恒跑、两形态等量上浮）
// → 求和 2979→2984、带夹具 3991→3996，CI 下界 3591→**3596**（3996×0.9≈3596.4 取整）。
// s18.10 输入框 `/` 补全批：新套件 slashcompletion +66（SlashCompletion.h 纯头 + CommandCatalog
// 扫描口，零夹具恒跑 66 条 + 目录扫描夹具组 5 条）→ 无夹具求和 3050→**3117**；带夹具
// 4062→**4134**（+66 恒跑 +5 夹具），CI 下界 3655→**3720**（4134×0.9≈3720.6 取整，仍留约 10%）。
// 同批 tst_customcommands 66→67（扫描口抽到 CommandCatalog.cpp 后多一条「AgentLoop 走共用
// 扫描口」的接线断言），故 +1 计入上面的 3050→3117（66+1=67）。
// s18.10 真机修正批 +1（tst_slashcompletion 66→67：中文 IME 把 `/` 键转全角顿号「、」上屏——
// 空输入框收到「、」/「／」提交须改写半角 '/' 的接线断言；真机 slashdiag 日志实锤
// text=「、」→ctx active=false，修后 text=/ →active=true→弹窗显示）→ 无夹具求和 3117→**3118**；
// 带夹具 4134→**4135**，CI 下界 3720→**3721**（4135×0.9≈3721.5 取整，仍留约 10%）。
// s18.10 真机修正批二 +4（slashcompletion 67→71：纯头新增 filterOrAll——中文 IME 把字母
// 转成汉字前缀，真机日志实锤敲 /h 上屏成 /好 → filtered=0 → 菜单自动隐藏，用户感知即
// 「敲 / 没有菜单」；改法=前缀无匹配回落全部候选保持菜单可 ↑↓ 选择。filterOrAll 直测 3 条
// + 接线断言 1 条）→ 无夹具求和 3118→**3122**；带夹具 4135→**4139**，CI 下界 3721→**3725**
// （4139×0.9≈3725.1 取整，仍留约 10%）。
// s18.10 真机修正批四 +3（slashcompletion 71→74：真机日志实锤两个「菜单没弹出」真凶——
// ① 5→1 候选重建行后布局失效异步投递，同轮 adjustSize 拿到 h=10 塌成一条缝（setCandidates
// 与 showAbove 各补 layout()->activate()）；② 外部窗口抢激活派发 FocusOut(ActiveWindow)
// 被当作用户离开输入框直接收菜单（豁免该 reason）。接线断言 3 条）→ 无夹具求和 3122→**3125**；
// 带夹具 4139→**4142**，CI 下界 3725→**3727**（4142×0.9≈3727.8 取整，仍留约 10%）。
// s18.10 真机修正批五 +2（slashcompletion 74→76：批四那两处 activate() **实测没救回高度**——
// 重建后同轮 sizeHint 仍只给到 padding+边框的量（rows=1 h=10），弹窗照旧塌成一条缝；改法不是
// 继续哄布局，而是 showAbove **显式算高**（行数×行高+上下 padding+边框）后 setFixedSize，彻底
// 不碰 adjustSize/sizeHint。断言换成「显式定高 + 禁 adjustSize + 行高/padding 单源」3 条、
// 删掉失效的 activate 断言 1 条）→ 无夹具求和 3125→**3127**；带夹具 4142→**4144**，
// CI 下界 3727→**3729**（4144×0.9≈3729.6 取整，仍留约 10%）。
// QOpenAi 抽头批 +54（新整套 tst_qopenairules，守 src/QOpenAiRules.h 纯头：重试判定
// 429/5xx 与 4xx 分界——「可重试判定先于 4xx 分支」是行为红线，429 判成硬错误则退避链成
// 死代码 / 指数退避钳 [0,6] 防位移 UB / 尾斜杠归一与端点拼装 / 错误体解析核（残体合并、
// message+[code]、非 JSON 截 400、空体回落）/ 529 换模三条件（达界+配置非空+未消耗），
// 零夹具恒跑——QOpenAi.cpp 链 Qt6::Network 进不了本目标，五组红线承重件原先锁在其匿名
// namespace 零直测；同批 parseErrorDetail 薄壳化 + 加传输替换注入缝 setStreamFactory
// （GUI 级测试替身入口；纯函数目标不链本 TU，判据半仍在纯头）。本套件 floor 54 与无夹具
// 实跑逐条对上；全表求和 3537 而无夹具实跑已到 3837（差 300 = s18.8 清跨批欠账后各批
// 加断言不抬 floor 的累积产物，floor 只朝下约束无需抬；求和与实跑只在清欠账批强制对上）
// → 无夹具实跑 pass=3837 fail=0 skip=36（本批套件无 skip 点，较旧登记 35 多的 1 个是
// 历史批次夹具门控 skip 点）；带夹具实跑 pass=4872 fail=0 skip=1。
// CI LITE_TEST_MIN_PASS 3949→**4384**（4872×0.9≈4384.8 取整，仍留约 10% 余量）。
// /clear 命令批 +12（slashcommands 101→110：/clear 清单存在性 + 「不可恢复/会话本体保留」
// 措辞两半 + entries 末位位置钉 + 读源码四钉——run() 拦截走单源且只发请求信号 / clearSession
// 长在 history TU 且显式删 history.json / transcript 清理复用 isSafeTranscriptPath 路径守卫 /
// 页面侧 confirmClearSession 确认框接线；customcommands 67→69：保留名表加 clear 的循环断言
// 随表扩张；slashcompletion 76→77：entries 六条的逐条渲染断言随单源扩张。另三处 /help 行数
// 钉 9→10 同批同步（tst_slashcommands / tst_slashcompletion / tst_customcommands——第三处
// 首轮实测才暴露漏改，fail=1 红在「加命令必须跟改」的刻意耦合上，正是这些钉存在的意义））
// 后全表求和 = 3549，与本机无夹具全量实跑 pass=3849 fail=0 skip=36 逐条对上；带夹具实跑
// pass=4884 fail=0 skip=1。CI LITE_TEST_MIN_PASS 4384→**4395**（4884×0.9≈4395.6 取整，
// 仍留约 10% 余量）。
// 长会话回放冻结治理批 +26（新增整套 tst_replaychunk 26 条，读 src/ChatSessionPage.cpp 剥注释
// 断言：同步回放 530 条 = 1.6s UI 冻结 → 两档分帧——≤40 条同步、与改造前逐字节等价；超过则
// 5 条/帧 + singleShot(0, this) 让出。页面链 Widgets 进不了本目标，跨函数纪律读源码钉死：
// 回放旗落地恰两处（末帧 + 中止）/ 贴底单次结算 / 续帧让出绑 this 且不碰旗与贴底 / 中止守卫
// 以游标身份比对早退（lambda 持旧游标、链不会自行断——该漏洞正是本套件首轮钉出）/ 输入守卫
// 成对 / 三步同步挪入末帧 / 零线程）后全表求和 = 3575，与本机无夹具全量实跑 pass=3875 fail=0
// skip=36 逐条对上；带夹具实跑 pass=4910 fail=0 skip=1。CI LITE_TEST_MIN_PASS 4395→**4419**
// （4910×0.9≈4419 取整，仍留约 10% 余量）。工程教训：并行改动与本批撞车时 main.cpp 曾出现
// 声明/floors/注册各两份——套件跑两遍、floors 表重名使第二表项永远 -1 触发 GATE FAIL
// 「未被执行」，门禁②如期拦住重复登记。
// 判据抽头批（SubAgent + TeammateRuntime）+85（新增整套 tst_subagentrules 27 条守
// src/SubAgentRules.h 纯头：白名单 6 件过滤与顺序保持 / bash 剥 run_in_background（schema
// 层禁后台，执行层双保险在 SubAgent::executeTool）/ 非白名单与无名条目剔除 / 非 bash 透传
// 逐字段相等 / system prompt 锚点与纯函数 / 停跑·兜底·API 失败三文案逐字；新增整套
// tst_teamrules 58 条守 src/TeammateRules.h 纯头：system prompt 插值与修④段四短语 /
// 任务卡三段逐字含前导空行与空 description 照拼空行（FIND-H 判据本体）/ 锚外推同口径
// 算术与无效四分支 -1 / 锚采纳守卫边界对 / shutdown ack 两键 / 信箱类型归一与托盘文案 /
// 消息形态三件（role 字面量·tool_calls 条件插入·tool 三键）。两生产 TU 进不了测试目标
//（SubAgent.cpp 链 Qt6::Network；TeammateRuntime.cpp include AgentTeamsManager/MessageBus
// 带编排依赖且带 moc），判据抽纯头直测、生产 TU 留薄壳转发（SubAgent 6 处 / TeammateRuntime
// 14 处；锚无效的 -1 回落分支留薄壳侧——全量估算依赖 CompactManager 链 Network），
// 零覆盖名单随之只剩 AgentLoop 主循环本体。两套件均零夹具恒跑，两口径等量上涨；
// teamrules 首轮 floors 预填 61 被 GATE②拦下（静态点数≠实跑数，老教训被自家门禁抓了现行），
// 按实跑校准 58）后全表求和 = 3660，而无夹具实跑已到 3960（差 300 = qopenairules 批登记的
// 既有欠账，floor 只朝下约束无需抬；求和与实跑只在清欠账批强制对上）→ 无夹具实跑
// pass=3960 fail=0 skip=36；带夹具实跑 pass=4995 fail=0 skip=1（套件三口径 73/73/73）。
// CI LITE_TEST_MIN_PASS 4419→**4495**（4995×0.9≈4495.5 取整，仍留约 10% 余量）。
// 判据抽头批（AgentLoop 读侧收尾）+100（新增整套 tst_toolcallrules 63 条守 src/ToolCallRules.h
// 纯头：toolSummary 30 工具摘要口径与固定文案禁翻区 / ToolCallView / parseToolCall 严格解析
// errorText 承重前缀与 100 字符截断 / parseToolArgsText 宽容解析 / callToolName·callToolArgsText·
// callToolArgs；tst_skillrules 37 条守 src/SkillRules.h 纯头：SKILL.md frontmatter 定位与极简 YAML
// 平面标量（last-wins / 成对引号剥离 / name:x 拒）/ name·description 缺省推导与清洗 / catalog 拼装。
// AgentLoop 家族带 moc 链 Qt6::Network 进不了本目标，判据抽纯头、AgentLoopInternal.h using 引入
// 保 AgentLoopDetail::* 调用点写法不变，AgentLoopTools/AgentLoopSkills 留 IO 薄壳；toolcallrules
// floors 首轮按静态点预填 64 被实跑揭穿（63）、skillrules 预填 41 且首轮一条断言期望值写错
//（不成对引号场景漏写保留首引号），修正后按实跑校准 37）后全表求和 = 3760，无夹具实跑
// pass=4060 fail=0 skip=36（差 300 仍系 qopenairules 批登记的既有欠账，floor 只朝下约束）；
// 带夹具实跑 pass=5095 fail=1 skip=1——fail=1 为 worktree canonical 断言，stash 本批改动重编
// 基线版同形复现（pass=4995 fail=1），实证环境既有失败（junction 夹具 mklink /J rc=1 本机不可用），
// 非本批回归。
// CI LITE_TEST_MIN_PASS 4495→**4585**（5095×0.9≈4585.5 取整，仍留约 10% 余量）。
// 上面 3875/4910 那组是长会话回放冻结治理批现值，原样保留。
struct SuiteFloor {
    const char *name;
    int floor;
};
static const SuiteFloor kSuiteFloors[] = {
    {"lineending", 50},         {"messagebus", 0},          {"taskstore_lease", 0},
    {"worktree", 0},            {"agentteams", 0},          {"mcpmanager", 45},
    {"agentrecovery", 33},      {"backgroundtasks", 43},    {"workflowmanager", 117},
    {"workflowruntime", 3},     {"compacttokens", 54},      {"settingscache", 35},
    {"usagetokens", 82},        {"streamrate", 30},         {"goalmanager", 209},
    {"cronmanager", 55},        {"uiscale", 68},            {"fluconfigstore", 49},
    {"fluconfigutils", 4},      {"litepaths", 32},          {"pathguard", 21},
    {"configmerge", 14},        {"sessionstore", 3},        {"uiux", 7},
    {"tooltagkind", 26},        {"toolnames", 16},          {"navkeys", 6},
    {"layoutconst", 4},         {"agentconst", 18},         {"compacttranscript", 40},
    {"activityledger", 37},        {"heatmapgrid", 39},
    {"memoryrules", 76},
    {"toolschema", 54},
    {"sessionkeys", 44},
    {"projectinstructions", 60},
    {"agentssplit", 66},
    {"updaterules", 195},
    {"contexttrim", 48},         {"providerspec", 158},
    {"scrollsettle", 35},
    {"modelprefs", 73},
    {"toolcallacc", 25},
    {"pastetext", 51},
    {"messagecontent", 58},
    {"imageattach", 91},
    {"bashrunner", 36},
    {"agentsize", 14}, // s18.8 用户裁决移除体量棘轮断言，下界随实跑 15→14
    {"bubbleledger", 21},
    {"collapsiblelazy", 48},   // 折叠块懒物化批（QSS 版重放）：读源码文本断言，零夹具两种口径同 48；+2 为 releaseContent 守卫不对称钉（TodoCard 误毁崩溃回归）
    {"webrules", 303},
    {"weboffload", 36},
    {"slashcommands", 110},
    {"agentteamtools", 41},
    {"webfetchdecide", 19},
    {"memoryrecall", 23},
    {"todostate", 7},
    {"grep", 31},
    {"editcheckpoint", 21},
    {"readpaging", 42},
    {"editmishint", 56},
    {"encodingguard", 30},
    {"mcpprotocol", 37},
    {"websearchrules", 133},
    {"webmarkdown", 120},
    {"webencoding", 73},
    {"themelink", 5},
    {"customcommands", 69},
    {"slashcompletion", 77},
    {"sidebarmodel", 17},
    {"qopenairules", 54},
    {"replaychunk", 26},
    {"subagentrules", 27},
    {"teamrules", 58},
    {"toolcallrules", 63},
    {"skillrules", 37},
};
static constexpr int kSuiteFloorCount =
    static_cast<int>(sizeof(kSuiteFloors) / sizeof(kSuiteFloors[0]));

// 每个表项的实跑 pass 数；-1 = 本轮没跑到（套件被取消注册/改名 → 下面判硬失败）。
static int g_suitePass[kSuiteFloorCount];

static int suiteFloorIndexOf(const char *name)
{
    for (int i = 0; i < kSuiteFloorCount; ++i) {
        if (std::strcmp(kSuiteFloors[i].name, name) == 0)
            return i;
    }
    return -1;
}

static int runSuite(const char *name, int (*fn)())
{
    const int before = TestHarness::passCount();
    const int f = fn();
    const int passed = TestHarness::passCount() - before;
    std::printf("SUITE %s pass=%d fail=%d\n", name, passed, f);

    const int idx = suiteFloorIndexOf(name);
    if (idx < 0) {
        // 表里没有这个套件：新套件忘了登记，或表项被改名——两者都会让下界形同虚设，硬失败。
        std::printf("GATE FAIL: suite '%s' 不在 kSuiteFloors 表内（新增套件须登记下界）\n", name);
        return f + 1;
    }
    g_suitePass[idx] = passed;
    return f;
}

int main()
{
    // 崩溃取证：stdout 被重定向时（ctest 正是读 stdout）是**全缓冲**的，进程段错误时缓冲区
    // 永不刷出——日志一片空白，看不到崩在哪个套件（实测：崩掉的跑法 0 行输出）。关掉缓冲，
    // 让最后一条 SUITE 行留在盘上。逐行 flush 的开销在本规模可忽略。
    setvbuf(stdout, nullptr, _IONBF, 0);

    // -1 = 本轮未跑到。必须显式初始化：静态数组零初始化会让「套件被删/改名」与
    // 「跑到了一次、产出 0 条」不可区分，而前者正是本门禁要抓的失效。
    for (int i = 0; i < kSuiteFloorCount; ++i)
        g_suitePass[i] = -1;

    int failed = 0;
    failed += runSuite("lineending", tst_lineending);
    failed += runSuite("messagebus", tst_messagebus);
    failed += runSuite("taskstore_lease", tst_taskstore_lease);
    failed += runSuite("worktree", tst_worktree);
    failed += runSuite("agentteams", tst_agentteams);
    failed += runSuite("mcpmanager", tst_mcpmanager);
    failed += runSuite("agentrecovery", tst_agentrecovery);
    failed += runSuite("backgroundtasks", tst_backgroundtasks);
    failed += runSuite("workflowmanager", tst_workflowmanager);
    failed += runSuite("workflowruntime", tst_workflowruntime);
    failed += runSuite("compacttokens", tst_compacttokens);
    failed += runSuite("settingscache", tst_settingscache);
    failed += runSuite("usagetokens", tst_usagetokens);
    failed += runSuite("streamrate", tst_streamrate);
    failed += runSuite("goalmanager", tst_goalmanager);
    failed += runSuite("cronmanager", tst_cronmanager);
    failed += runSuite("uiscale", tst_uiscale);
    failed += runSuite("fluconfigstore", tst_fluconfigstore);
    failed += runSuite("fluconfigutils", tst_fluconfigutils);
    failed += runSuite("litepaths", tst_litepaths);
    failed += runSuite("pathguard", tst_pathguard);
    failed += runSuite("configmerge", tst_configmerge);
    failed += runSuite("sessionstore", tst_sessionstore);
    failed += runSuite("uiux", tst_uiux);
    failed += runSuite("tooltagkind", tst_tooltagkind);
    failed += runSuite("toolnames", tst_toolnames);
    failed += runSuite("navkeys", tst_navkeys);
    failed += runSuite("layoutconst", tst_layoutconst);
    failed += runSuite("agentconst", tst_agentconst);
    failed += runSuite("compacttranscript", tst_compacttranscript);
    failed += runSuite("activityledger", tst_activityledger);
    failed += runSuite("heatmapgrid", tst_heatmapgrid);
    failed += runSuite("memoryrules", tst_memoryrules);
    failed += runSuite("toolschema", tst_toolschema);
    failed += runSuite("sessionkeys", tst_sessionkeys);
    failed += runSuite("projectinstructions", tst_projectinstructions);
    failed += runSuite("updaterules", tst_updaterules);
    failed += runSuite("contexttrim", tst_contexttrim);
    failed += runSuite("providerspec", tst_providerspec);
    failed += runSuite("scrollsettle", tst_scrollsettle);
    failed += runSuite("modelprefs", tst_modelprefs);
    failed += runSuite("toolcallacc", tst_toolcallacc);
    failed += runSuite("pastetext", tst_pastetext);
    // s18.6 图片输入批：两张新纯头各一套件，全零夹具恒跑
    failed += runSuite("messagecontent", tst_messagecontent);
    failed += runSuite("imageattach", tst_imageattach);
    // s18.7 bash 执行链判据批：BashRunner.cpp 入测试目标（首个「零改动即可入表却漏着」的
    // QtCore 引擎 TU，AGENTS「覆盖现状」自 s15 登记 dangerWarning 安全关键却 0 直测，本批兑现）
    failed += runSuite("bashrunner", tst_bashrunner);
    // s18.7 文档分层批闸门：守 AGENTS.md 注入窗口的锚点在窗 + 台账落点非空且不双写（体量棘轮 s18.8 移除）
    failed += runSuite("agentsize", tst_agentsize);
    // web_fetch 判据批：URL/SSRF/重定向/闸门/内容分派/HTML 抽取/实体/回执形态，零夹具恒跑
    failed += runSuite("webrules", tst_webrules);
    // web_fetch 交付侧卸载批：判据抽纯头（落盘 IO 在 CompactManager.cpp 链 Network 进不了本目标），
    // 钉住「双向伪装」两条红线——失败串不得被洗成成功、落盘失败不得把成功抹成失败
    failed += runSuite("weboffload", tst_weboffload);
    // 斜杠命令单源批：/help 落地时顺带把散在 GoalManager 的 "/goal" 字面量与 mid(6) 耦合收为单源
    failed += runSuite("slashcommands", tst_slashcommands);
    // s18.8 流式气泡账本守卫：钉住「视图分配绝不碰账本 + 取视图先于写账本 + 冻结成对」，
    // 用户报「AI 回复开头被吞几个字」的根因即 ensureLiveView 新建段视图时顺手 clear 账本
    failed += runSuite("bubbleledger", tst_bubbleledger);
    // 折叠块懒物化批（QSS 版重放）：钉住「折叠态只存 QString、内容区控件首次展开才建、
    // 折叠归零即释放、折叠态免测量、子类写入一律经基类入口」——长会话内存按块数线性
    // 累积的根因即每个折叠块常驻一套 QTextBrowser；类进不了测试目标，判据是跨函数
    // 书写顺序，同 tst_bubbleledger 范式读源码文本断言，零夹具恒跑
    failed += runSuite("collapsiblelazy", tst_collapsiblelazy);
    // s18.9 项目指令拆分批：AGENTS.md 命中后切成会话 `.agents/`（索引 + 模块），只注入索引。
    // 判据全在 AgentsSplit.h 纯头（围栏状态机/归属/slug/渲染/截断），零夹具恒跑。
    failed += runSuite("agentssplit", tst_agentssplit);
 failed += runSuite("agentteamtools", tst_agentteamtools);
 failed += runSuite("webfetchdecide", tst_webfetchdecide);
 failed += runSuite("memoryrecall", tst_memoryrecall);
 failed += runSuite("todostate", tst_todostate);
 // 内容检索判据批：GrepSearch.h 纯头（遍历与围栏在 AgentLoopFileTools.cpp，include AgentLoop.h
 // 进不了测试目标），判据全为纯函数，零夹具恒跑
 failed += runSuite("grep", tst_grep);
 // 编辑快照判据批：EditCheckpoint.h 纯头（落盘归消费点），判据全为纯函数，零夹具恒跑
 failed += runSuite("editcheckpoint", tst_editcheckpoint);
 // read_file 分页批：ReadPaging.h 纯头（runReadFileIn include AgentLoop.h 进不了测试目标，
 // 判据抽头同 GrepSearch.h 先例），判据全为纯函数，零夹具恒跑
 failed += runSuite("readpaging", tst_readpaging);
 // edit_file 失配定位批：EditMissHint.h 纯头（runEditFileIn include AgentLoop.h 进不了测试
 // 目标，判据抽头同 ReadPaging.h 先例），判据全为纯函数，零夹具恒跑
 failed += runSuite("editmishint", tst_editmishint);
 // 编码合法性判据批：EncodingGuard.h 纯头（三面接线长在 AgentLoopFileTools.cpp，include
 // AgentLoop.h 进不了测试目标，判据抽头同 ReadPaging.h 先例），判据全为纯函数，零夹具恒跑
 failed += runSuite("encodingguard", tst_encodingguard);
 // MCP stdio 传输层判据批：McpProtocol.h 纯头（连接态长在 McpManager.cpp，QProcess 信号 +
 // QTimer + 回调，形态上进不了纯函数直测），判据全为纯函数，零夹具恒跑、不起任何进程
 failed += runSuite("mcpprotocol", tst_mcpprotocol);
 // web_search 判据批：WebSearchRules.h 纯头（引擎 WebSearcher.cpp 链 Qt6::Network 进不了本
 // 目标），判据全为纯函数，零夹具恒跑、不发任何真实网络请求
 failed += runSuite("websearchrules", tst_websearchrules);
 // web_fetch HTML→Markdown 批：WebMarkdown.h 纯头（转换全为纯函数，无 IO 无时钟），
 // 守「模型读到的正文形态」这一层——opencode webfetch 默认 markdown 的同款能力，
 // 零夹具恒跑、不发任何真实网络请求
 failed += runSuite("webmarkdown", tst_webmarkdown);
 // web_fetch 声明字符集解码批：WebEncoding.h 纯头（判据全为纯函数 + 确定性 kernel32
 // 转码调用，无 IO 无时钟），守「GBK/Big5/Shift-JIS 页不再整页 U+FFFD、而声明被字节
 // 推翻时回落 UTF-8 不比修前更差」这两半——零夹具恒跑、不发任何真实网络请求
 failed += runSuite("webencoding", tst_webencoding);
 // 主题链接色单源批：ThemeLinkColor.h 纯头（消费点 MessageBubbleWidget 文档后处理，
 // QTextDocument 链 QtGui 进不了本目标），三主题映射 + 未知回落 + 字面格式，零夹具恒跑
 failed += runSuite("themelink", tst_themelink);
 // 用户自定义斜杠命令批：CustomCommands.h 纯头（config/.lite-harness/commands/*.md →
 // /name 展开为模板文本），判据全为纯函数，零夹具恒跑
 failed += runSuite("customcommands", tst_customcommands);
 // s18.10 输入框 `/` 补全批：SlashCompletion.h 纯头（上下文判定/过滤/应用/选中环绕/候选
 // 合并）+ CommandCatalog.cpp 扫描口（与 AgentLoop 共用），零夹具恒跑 + 目录扫描夹具组
 failed += runSuite("slashcompletion", tst_slashcompletion);
 // 侧栏模型显示单点收口批：判据内核升格进 SidebarModelSource.h（下拉 findOptionIndex
 // 与侧栏 syncSidebarModel 共用同一兜底口径），接线读源断言防薄壳被改回副本
 failed += runSuite("sidebarmodel", tst_sidebarmodel);
 // QOpenAi 抽头批：传输层判据从匿名 namespace 升格进 QOpenAiRules.h 纯头（QOpenAi.cpp
 // 链 Qt6::Network 进不了本目标），重试/退避/端点/错误体/529 换模五组红线承重件直测；
 // 同批加传输替换注入缝 setStreamFactory（GUI 级测试替身入口；纯函数目标不链本 TU，
 // 判据半仍在纯头）
 failed += runSuite("qopenairules", tst_qopenairules);
 // 长会话回放冻结治理批：同步回放 530 条 = 1.6s UI 冻结 → 两档分帧（≤40 条同步等价、
 // 超过则 5 条/帧 + singleShot(0) 让出）。页面链 Widgets 进不了本目标，分帧的跨函数
 // 纪律（m_replaying 只在末帧落地、贴底只在末帧、输入守卫成对、零线程）读源码钉死
 failed += runSuite("replaychunk", tst_replaychunk);
 // 判据抽头批（SubAgent + TeammateRuntime）：两个生产 TU 分别链 Qt6::Network / 带编排
 // 依赖进不了测试目标，判据抽纯头（SubAgentRules.h/TeammateRules.h）由本两套件直测，
 // 生产 TU 留薄壳转发——零覆盖名单随之只剩 AgentLoop 主循环本体
 failed += runSuite("subagentrules", tst_subagentrules);
 failed += runSuite("teamrules", tst_teamrules);
 // 判据抽头批（AgentLoop 读侧收尾）：AgentLoop 家族 17 TU 带 moc 链 Qt6::Network 进不了
 // 本目标，toolSummary/parseToolCall 族抽 ToolCallRules.h、SKILL.md 判据抽 SkillRules.h
 // 由本两套件直测——零覆盖名单的判据面至此全部落表，余下仅主循环执行接线本体
 failed += runSuite("toolcallrules", tst_toolcallrules);
 failed += runSuite("skillrules", tst_skillrules);

    const int passed = TestHarness::passCount();
    const int failedTotal = TestHarness::failCount();
    const int skipped = TestHarness::skipCount();
    std::printf("pass=%d fail=%d skip=%d\n", passed, failedTotal, skipped);
    // failed 与 failCount() 应一致；不一致说明有套件漏返回失败数，一并视为不通过
    if (failed != 0 || failedTotal != 0)
        return 1;

    // 门禁②：逐套件下界（无条件生效，与 LITE_TEST_MIN_PASS 无关）。
    // 表里每个名字都必须被跑到、且实跑条数不低于下界——这两条一起把「套件静默消失」
    // 从「靠全局余量兜」变成硬失败。下界取无夹具实跑值，故本机不带 LITE_TEST_TMPROOT
    // 跑也恒满足，不会假红。
    for (int i = 0; i < kSuiteFloorCount; ++i) {
        if (g_suitePass[i] < 0) {
            std::printf("GATE FAIL: suite '%s' 未被执行（注册行被删或改名？）\n",
                        kSuiteFloors[i].name);
            return 2;
        }
        if (g_suitePass[i] < kSuiteFloors[i].floor) {
            std::printf("GATE FAIL: suite '%s' pass=%d < 下界 %d（断言组被跳过/注释掉？）\n",
                        kSuiteFloors[i].name, g_suitePass[i], kSuiteFloors[i].floor);
            return 2;
        }
    }

    // 断言下界：低于该量级即说明有套件没跑到（夹具缺失/环境变量未注入），判不通过。
    // 阈值取全量套件实测量级的下浮值，留个别环境夹具（junction / git）偶发不可用的余量；
    // 新增套件时同步上调，CI 侧的实际数值见 .github/workflows/Windows-Qt6.9.0.yml。
    // 用 qEnvironmentVariableIntValue 而非 std::getenv：后者在 MSVC /W4 下报 C4996
    int minPass = 0;
    if (qEnvironmentVariableIsSet("LITE_TEST_MIN_PASS"))
        minPass = qEnvironmentVariableIntValue("LITE_TEST_MIN_PASS");
    if (minPass > 0 && passed < minPass)
    {
        std::printf("GATE FAIL: pass=%d < LITE_TEST_MIN_PASS=%d (suites skipped? "
                    "check LITE_TEST_TMPROOT)\n",
                    passed, minPass);
        return 2;
    }

    // 门禁③：skip 上界（CI 注入 LITE_TEST_MAX_SKIP；本机不设则不判）。
    // 为什么需要：TestHarness::skip 既不计失败也不产生断言，全测试目标有 42 处 skip 点，
    // 「夹具形态被改坏」会让整组静默降级而进程仍返回 0——下界①②只能兜住「掉了很多断言」，
    // 兜不住「掉的那部分恰好都以 skip 形式消失」。CI 现值 1（唯一诚实 skip 是 junction 夹具，
    // 见 tst_messagebus），超出即说明有第二处开始跳过，必须人看。
    if (qEnvironmentVariableIsSet("LITE_TEST_MAX_SKIP")) {
        const int maxSkip = qEnvironmentVariableIntValue("LITE_TEST_MAX_SKIP");
        if (maxSkip >= 0 && skipped > maxSkip) {
            std::printf("GATE FAIL: skip=%d > LITE_TEST_MAX_SKIP=%d（有套件静默降级？）\n",
                        skipped, maxSkip);
            return 3;
        }
    }
    return 0;
}
