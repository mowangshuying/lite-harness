#pragma once

// Agent 常量单源头：收敛散落的魔法数/字面量（模型清单、max_tokens、bash 超时、
// 输出截断上限、中间目录名、glob 有界化参数）。纯 header-only，被 include 即可编译，
// 无需加入 CMake 源列表。
// 使用方：AgentLoop.cpp / SubAgent.cpp / BashRunner.cpp / ChatMsgEdit.cpp / CompactManager.cpp /
// MemoryManager.cpp / SettingsPage.cpp（上下文上限设置卡）。

#include <QString>
#include <QStringList>
#include <QtGlobal> // qsizetype
#include <QMetaType> // textValue 判返回值形态
#include <QVariant>  // textValue 取原始值
#include "AppSettings.h"
#include "ModelPrefs.h" // s18.5 每模型偏好：contextTokenBudgetFor 的覆盖判据单源
#include "ProviderSpec.h" // s18.3 多 Provider：模型清单单源上移到 provider 表，normalizedText 转发过去
namespace AgentConst {

// 可选模型清单：内置兜底两项 + config.json 覆盖（键 modelOptions，逗号分隔）。
// 用户裁决（配置化改造）：加模型改配置文件即可，下拉框即时可选，不再改代码重编。
// 生效清单首项为回落默认项（AgentLoop::model() 不在清单内时下拉显示并选中它），
// 也可用 defaultModel 键越过首项单独指定默认模型。
// 值带不带引号都认：ini 后端的裸逗号串（QStringList）与 json 后端的数组（QVariantList）
// 两种「列表」形态，都由 textValue 归一化回逗号串。
inline const QString kModelOptionsKey = QStringLiteral("modelOptions");
inline const QString kDefaultModelKey = QStringLiteral("defaultModel");

// 「一串」的两种列表形态 → 逗号串回接（纯函数，零 QSettings/零夹具，故可进 ctest 直测）。
// 为什么必须判**两种**形态，这是配置文件由 ini 合流成 json 后才出现的分叉：
//   · ini 后端：手改时值一般不带引号，而「逗号分隔的一串」恰好是 QSettings ini 的列表语法，
//     被解析成 QStringList；
//   · json 后端：自定义格式的 flatten 走 QJsonValue::toVariant()，数组落 **QVariantList**
//     而非 QStringList（Qt 6.9 实测：typeId=9，`== QStringList` 判据为假）。
// 两种形态的 .toString() 都返回空串，一旦被当成标量取走，配置就被误判「未配置」而静默变成
// 空清单——合流前只判 QStringList 是对的，合流后只判 QStringList 会让用户手写
// `"modelOptions": ["a","b"]`（JSON 下最自然的清单写法）读不回。故两个判据并列，缺一不可。
// 标量键若被写成逗号串，回接后带逗号 → 校验不过 → 按既有语义回退默认值。
inline QString normalizedText(const QVariant &stored)
{
    // 实现已上移到 ProviderSpec::listToCsv 并在那边单源（provider 的 models 字段要认同样
    // 两种形态）。留这层转发而不是再抄一份：两处各持一套判据必然漂移，而漂移的后果是
    // 「同一个列表键，A 处读得回、B 处静默判未配置」。tst_configmerge 仍直测本函数，
    // 语义逐字不变。
    return ProviderSpec::listToCsv(stored);
}

// 取值归一化（读侧唯一入口）：取原始值走 AppSettings::value()（缓存解析产物，按文件身份惰性
// 重载）而非现构造 QSettings——本函数被 modelOptions/defaultModel/fallbackModelIdValue 共用，
// 消费点已下沉到 per-tool 级。归一化本体是上面的纯函数 normalizedText，此处只做取数转发。
inline QString textValue(const QString &key)
{
    return normalizedText(AppSettings::value(key));
}
constexpr qsizetype kModelOptionsMax = 32; // 清单条数上限（防手工篡改塞进超长清单）

// 逗号分隔串 → 清单：切分去空项、逐项 trim、去重、截断上限。纯函数，
// 读侧（modelOptions）与设置页写侧（ModelListSettingCard 展示/回写）共用同一口径。
inline QStringList parseModelOptions(const QString &stored)
{
    QStringList result;
    const QStringList parts = stored.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts)
    {
        const QString name = part.trimmed();
        if (name.isEmpty() || result.contains(name))
            continue;
        result.append(name);
        if (result.size() >= kModelOptionsMax)
            break;
    }
    return result;
}

// 生效清单单点取值：providers 非空表摊平优先，否则旧 modelOptions 键解析结果。
// **未设置即空清单**（用户裁决 s18.5）：不再回退内置默认项，下拉/请求模型都为空，
// 由用户自行添加模型；空清单时 defaultModel() 返回空串，消费点须容忍空模型。
inline QStringList modelOptions()
{
    // s18.3 多 Provider：**只有 providers 键真配出非空表**才走 provider 摊平。
    // 刻意不用 loadProviders()（它会把旧三键合成一条）：那条合成路径的截断口径是
    // kModelsPerProviderMax=64，而旧路径是 parseModelOptions 的 kModelOptionsMax=32，
    // 让合成值喂给本函数会把旧配置的 32 条上限静默放宽到 64（docs/doc.md:711 的验收项即漂）。
    // 故这里只认新键，未配新键时下面两行读旧键。
    const QList<ProviderSpec::Provider> configured =
        ProviderSpec::parseProviders(AppSettings::value(ProviderSpec::kProvidersKey));
    if (!configured.isEmpty())
    {
        const QStringList flattened = ProviderSpec::allModels(configured);
        if (!flattened.isEmpty())
            return flattened;
    }
    return parseModelOptions(textValue(kModelOptionsKey));
}

// 生效 **ref 清单**单点取值（B 方案：跨服务商同名模型可区分）。providers 非空表 →
// allModelRefs（**不跨家去重**，同名模型在两家下各占一条 ref）；否则回落旧 modelOptions
// 键的裸名清单（无 providerId 前缀 = legacy，routeRef 走首个命中，行为与改造前逐字一致）。
// 消费方：ChatMsgEdit 下拉候选。与 modelOptions()（裸名、跨家去重）并存——后者供「按裸名
// 展示/剪枝」的旧消费点（ModelManageDialog 剪 customModelNames、设置页展示）。
inline QStringList modelRefs()
{
    const QList<ProviderSpec::Provider> configured =
        ProviderSpec::parseProviders(AppSettings::value(ProviderSpec::kProvidersKey));
    if (!configured.isEmpty())
    {
        const QStringList refs = ProviderSpec::allModelRefs(configured);
        if (!refs.isEmpty())
            return refs;
    }
    return parseModelOptions(textValue(kModelOptionsKey));
}

// ref → 友好显示名（口径单源 ProviderSpec::dropdownLabelForRef）：侧栏模型名用，与下拉候选
// 显示逐字一致（「providerName/裸名」无空格，legacy 裸名原样）。读盘经 SettingsCache 缓存，廉价。
inline QString modelDisplayFor(const QString &ref)
{
    return ProviderSpec::dropdownLabelForRef(
        ProviderSpec::parseProviders(AppSettings::value(ProviderSpec::kProvidersKey)), ref);
}

// 默认模型单点取值（AgentLoop 构造期 MODEL_ID 环境变量为空、下拉框回落选中时共用）：
// defaultModel 非空且确在生效清单内才采信，否则取清单首项（防配置指向不存在的模型）。
// 清单为空（未设置任何模型）返回空串，绝不 first() 越界。
inline QString defaultModel()
{
    const QStringList options = modelOptions();
    const QString stored = textValue(kDefaultModelKey).trimmed();
    if (!stored.isEmpty() && options.contains(stored))
        return stored;
    return options.isEmpty() ? QString() : options.first();
}

// ---- s15 过载换模后备模型（lcc s15 af26862 recovery.py fallbackModel / env.py FALLBACK_MODEL_ID）----
// 传输层连续过载（529/overloaded）达 kMaxConsecutive529 上限时，重发体 model 字段改用此值。
// 空串 = 禁用换模（对照 lcc env.py 的 "or None" 归一：未配置则全程不换模，行为与 s15 前逐字节一致）。
// 刻意**不做** defaultModel 式的「清单内才采信」校验：fallback 语义是给清单外的另一服务兜底，
// 且换模失败自然回落既有错误链，无须入口设闸。读值必须经 textValue（同清单键纪律，防逗号串形态误判未配置）。
inline const QString kFallbackModelKey = QStringLiteral("fallbackModelId");
inline QString fallbackModelIdValue()
{
    return textValue(kFallbackModelKey).trimmed();
}

// LLM 请求输出上限（lcc s06 create 调用显式 max_tokens=8000，主/子两条链一致）
constexpr int kMaxTokens = 8000;

// ---- s15 错误恢复参数（对照 lcc s15 af26862 recovery.py 常量块 :17-21）----
// kMaxConsecutive529 本轮由 QOpenAi 传输层消费；另两个的消费点在 AgentLoop 恢复接线（后续 lane），
// 先入本头单源，防后续 lane 各处字面量分叉。
// 偏差登记：lcc 的 MAX_RETRIES=3 与退避（500ms·2^n 封顶 32s + 25% 抖动）**不采**——lite 重试预算
// 与退避沿用 config.json 键 maxRetries 的既有口径（1s,2s,4s…封顶 64s 无抖动），语义等价，
// 不引入随机抖动也保证事件驱动下的行为可复现。
constexpr int kEscalatedMaxTokens = 16000; // max_tokens 溢出第一拍：升档到该值重发（lcc ESCALATED_MAX_TOKENS）
constexpr int kMaxConsecutive529 = 2;      // 连续过载计数界：达到即换 fallback 模型（lcc MAX_CONSECUTIVE_529）
constexpr int kMaxRecoveryRetries = 2;     // 恢复级重试预算（lcc MAX_RECOVERY_RETRIES，后续 lane 消费）

// ---- s17 goal loop 常量（对照 lcc s17 a20fdec goal_manager.py 常量块 L38-43）----
// 消费点在 GoalRules.h / GoalManager 引擎层；前三个是契约值（评估器单次输出上限、条件长度门、
// 转录渲染预算），第四个同时是 config.json 键 stopHookBlockCap 的缺省回退值。
constexpr int kGoalEvaluatorMaxTokens = 512;    // lcc DEFAULT_EVALUATOR_MAX_TOKENS：评估器不传 tools 的单发上限
constexpr int kGoalMaxConditionLength = 4000;   // lcc MAX_GOAL_LENGTH：goal 条件长度门（超限折叠逐字错误串）
constexpr int kGoalTranscriptCharLimit = 24000; // lcc TRANSCRIPT_CHAR_LIMIT：评估器转录预算（从新往回累加）

// 评估器专用模型（lcc env GOAL_EVALUATOR_MODEL_ID，port ⑦ 三级回退的 lite 形）：
// 空串 = 用主循环当前模型。读值必须经 textValue（同 fallbackModelId 的裸逗号串纪律）。
// 刻意不做「清单内才采信」校验：与 fallbackModelId 同理，评估器允许挂在模型清单外的服务上。
inline const QString kGoalEvaluatorModelKey = QStringLiteral("goalEvaluatorModelId");
inline QString goalEvaluatorModelIdValue()
{
    return textValue(kGoalEvaluatorModelKey).trimmed();
}

// 连续 block 上限（lcc env STOP_HOOK_BLOCK_CAP + GoalController block_cap 唯一守卫 L249-250）：
// 校验只有下界 >=1（lcc 无上限，不另造）；缺失/非整数/<1 一律回退 kGoalStopHookBlockCap。
constexpr int kGoalStopHookBlockCap = 8; // lcc DEFAULT_STOP_HOOK_BLOCK_CAP：连续 block 超限即 limit（不清 goal）
inline const QString kStopHookBlockCapKey = QStringLiteral("stopHookBlockCap");
inline int stopHookBlockCapValue()
{
    bool ok = false;
    const qlonglong stored = AppSettings::value(kStopHookBlockCapKey).toLongLong(&ok);
    if (!ok || stored < 1)
        return kGoalStopHookBlockCap;
    return static_cast<int>(stored);
}

// 采样参数（对齐 opencode 配置 temperature 0.1 / topP 0.75）：低温让工具调用决策
// 更确定、少随机性绕路；端点不认这些字段时回退服务端默认，无副作用。
constexpr double kTemperature = 0.1;
constexpr double kTopP = 0.75;

// ---- 工具调用轮次上限（第十二轮：改为可设置项） ----
// 防止模型反复请求工具形成死循环（原 kMaxToolIterations=300，自 AgentLoop.cpp 匿名 ns
// 收敛）。用户可在设置页调整，落 config.json 配置文件（键 maxToolIterations）。校验界
// [10,1000]：下界防误设 0/过小值导致回合刚起步即被掐死，上界是失控防线的天花板——
// 再大也只是放大死循环损失，无正当用途。
constexpr int kMaxToolIterationsDefault = 500; // 未设置时的默认上限（用户裁决值）
constexpr int kMaxToolIterationsMin = 10;      // 校验下界
constexpr int kMaxToolIterationsMax = 1000;    // 校验上界
inline const QString kMaxToolIterationsKey = QStringLiteral("maxToolIterations");

// 轮次上限单点取值：config.json 配置文件读取 + 范围校验 + 默认回退。设置页（展示/校验回写）与
// AgentLoop（回合入口快照）共用同一实现，避免多处读盘/校验口径分叉；缺失、
// 非整数、越界（含手工篡改配置文件）一律回退默认值。存储单源见 AppSettings.h
// （存储根下唯一的 config.json，宿主键挂 `app/` 组）；取值经 AppSettings::value() 的读缓存，
// 调用频率不再受读盘成本约束。
inline int maxToolIterationsValue()
{
    bool ok = false;
    const qlonglong stored = AppSettings::value(kMaxToolIterationsKey).toLongLong(&ok);
    if (!ok || stored < kMaxToolIterationsMin || stored > kMaxToolIterationsMax)
        return kMaxToolIterationsDefault;
    return static_cast<int>(stored);
}

// ---- 网络重试次数（429 / 5xx 指数退避）----
// QOpenAi 的重试上限。原默认 0 且全仓无 setMaxRetries 调用方，退避链路运行时不可达；
// 现由 QOpenAi::initFromSettings 读本键注入。校验界 [0,5]：下界 0 保留「不重试」语义
// （用户裁决），上界防手工改配置把单回合拖成分钟级等待（退避 1s,2s,4s…，5 次累计约 31s）。
constexpr int kMaxRetriesDefault = 2; // 未设置时的默认重试次数（用户裁决值）
constexpr int kMaxRetriesMin = 0;     // 校验下界（0 = 关闭重试）
constexpr int kMaxRetriesMax = 5;     // 校验上界
inline const QString kMaxRetriesKey = QStringLiteral("maxRetries");

// 重试次数单点取值：config.json 读取 + 范围校验 + 默认回退（与 maxToolIterationsValue 同纪律，
// 含同走 AppSettings::value() 读缓存）。
// 消费方：QOpenAi::initFromSettings（启动注入）；缺失、非整数、越界一律回退默认值。
inline int maxRetriesValue()
{
    bool ok = false;
    const qlonglong stored = AppSettings::value(kMaxRetriesKey).toLongLong(&ok);
    if (!ok || stored < kMaxRetriesMin || stored > kMaxRetriesMax)
        return kMaxRetriesDefault;
    return static_cast<int>(stored);
}

// PostToolUse large_output 提醒阈值（字符数，lcc 语义独立于 kOutputCharLimit 截断上限：
// 截断发生在 BashRunner/工具侧，此处是"未截断的超长输出"给模型的额外提醒门槛）
constexpr qsizetype kLargeOutputThreshold = 100000;

// todo_write 清单项数上限（schema maxItems，超限交模型重试）
constexpr int kTodoMaxItems = 20;

// task 子代理实时进度行的在卡条数上限（UI 侧裁剪）：超限丢弃最旧行、保留最新窗口，
// 日志顶部标注省略条数。子代理轮次预算与主循环同源可设置（默认 500 轮）× 每轮多工具时
// 日志可远超单卡承载，
// 60 行足够回看近况且限高滚动区不膨胀（进度行由 ToolBlock 消费）
constexpr int kSubagentProgressMaxLines = 60;

// glob 工具结果展示条数（超出部分折叠为 "more matches omitted" 提示；
// 受 kGlobCollectLimit 收集上限约束，见上方注释的相对关系）
constexpr qsizetype kGlobDisplayLimit = 200;

// bash 工具执行超时（毫秒）：前台/后台/子代理三处共用
constexpr int kBashTimeoutMs = 120000;

// bash 超时回填给模型的错误文案：由 kBashTimeoutMs 派生，避免常量与文案漂移
// （逐字符等于原硬编码 "Error: Timeout (120s)"，前缀 "Error: " 为主循环错误族格式）
inline const QString kBashTimeoutError =
    QStringLiteral("Error: Timeout (%1s)").arg(kBashTimeoutMs / 1000);

// 工具输出字符截断上限（bash 前台/后台、read_file 共用；lcc [:50000] 语义）
constexpr qsizetype kOutputCharLimit = 50000;

// read_file 分页的字符预算 = kOutputCharLimit 减去本预留：截断说明后置追加在正文之后，
// 预算必须给 note 留出位置，否则裁窗后的正文 + note 仍会越过展示线（ReadPaging::fitLinesToCharBudget）。
constexpr int kReadPageNoteReserveChars = 2000;

// read_file 读入字节上限（挂起审计防御加固：约 4×kOutputCharLimit 的字节口径）：
// runReadFileIn 原为同步 readAll，LLM 指到数百 MB 文件时主线程冻结秒级（零线程纪律下
// 只能限量读）。超限只读开头 kReadFileMaxBytes 字节并在返回文本尾部附截断说明；
// 展示层截断仍由 kOutputCharLimit 负责，本上限只界定"读进内存的字节量"。
constexpr qint64 kReadFileMaxBytes = 200000;

// read_file 分页判据（参照 opencode read-filesystem.ts 的 MAX_READ_LINES / EXCERPT_CHARS，
// lite 有意偏差见台账）：
//  · kReadFileMaxLines——单页行数上限，limit 缺省值与封顶值（opencode 同款 Math.min 钳位）。
//    没有它，2000 行的短行文件会先撞 50000 字符展示线、被腰斩得不知从哪续；行数线让
//    「续读 offset=N」有确定落点。
//  · kReadLineExcerptChars——超长单行只留头部摘录的字符数（opencode EXCERPT_CHARS=2000）。
//    一行 minified JS 就能吃满整页预算，摘录让「一行毁一页」变成「一行占一行」。
//  · kReadFileScanMaxBytes——offset 定位的扫描预算封顶。opencode 流式无上限（它有线程模型），
//    lite 零线程同步读，无界扫描 = 主线程冻结，正是 kReadFileMaxBytes 当初防的事；
//    超预算折叠为可见说明（引导 grep），不静默截尾。
constexpr int kReadFileMaxLines = 2000;
constexpr int kReadLineExcerptChars = 2000;
constexpr qint64 kReadFileScanMaxBytes = 8000000;

// edit_file 体量上限（字节）：与 read_file 的 kReadFileMaxBytes 同属「挂起审计防御加固」族。
// 零线程纪律下 edit_file 必须整文件读入，且要做多次整串拷贝（UTF-8 往返等价预检、
// 行尾两级匹配的归一化与还原），数百 MB 文件会冻结主线程秒级——read_file 已因此加了限量读，
// edit_file 不能反而无界。超限直接拒绝编辑并回可判定错误，不尝试部分读写（部分写会毁文件）。
// 取值远大于任何真实源文件/文档，只拦「LLM 指到巨型文件」这类异常，不误伤正常编辑。
constexpr qint64 kEditFileMaxBytes = 5 * 1024 * 1024;

// write_file 覆盖已存在文件时的行尾探测读入字节数：只为统计主导行尾（CRLF vs 裸 LF），
// 不需全文——大文件整体读进内存纯属浪费。64KB 足以覆盖任何真实文件的行尾样本；
// 已知边界：窗口内一个换行都没有（超长单行文件）时判为 LF，见 runWriteFileIn 注释。
constexpr qint64 kEndingProbeBytes = 65536;

// ---- edit_file 失配提示（判据单源 EditMissHint.h）----
// `text not found` 是本工具最高频的失败，而它把「重读文件、自己找差异」的活全推回模型：
// 一次失配 = 一次 read_file 往返 + 一轮上下文膨胀。故失配时回「文件里最接近的行」，下一轮
// 就能改对（参照 opencode edit.ts 的 missHint）。三个数都是「提示够用 vs 别把文件吐进
// 上下文」的权衡，不是可调参——调大即每轮多烧上下文，调小即提示失效退化为空报错。
constexpr int kEditHintMaxLines = 12;      // 最多回几行（再多就是整段回显文件）
constexpr int kEditHintMaxLineChars = 200; // 单行摘录上限：一行 minified 代码不该吃掉整条提示
// new_string 短于这个长度就不做「已应用」判定：短串（`}`、`);`、`return`）满文件都是，
// 判了只会把模型往错误方向引——这条是否定式判据，缺它即假提示。
constexpr int kEditHintMinNewChars = 20;

// ---- 图片附件闸门（s18.6 图片输入批，判据单源 ImageAttach.h）----
// 单张落盘字节上限。超限**拒绝**而非缩放：缩放要重编码（JPEG 有损），等于把用户给的
// 原图偷偷换掉；与 kEditFileMaxBytes 那条「超限不尝试部分读写」同族取舍。
// 这个数还有一层代价必须知道：图片随历史**每个工具批重发一次**（payload 里它是常驻的），
// 4MB × 4 张 = 一次请求多出 16MB 上行，所以上限卡在单张而不是总量。
constexpr qint64 kImageMaxBytes = 4 * 1024 * 1024;

// 单条用户消息的图片张数上限（同一回合多张截图）。
constexpr int kImageMaxPerMessage = 4;

// 魔数嗅探所需读取字节数：最长魔数是 RIFF....WEBP 的 12 字节，留足余量。
constexpr qint64 kImageSniffBytes = 32;

// 单张图片在**本地 token 估算**里的定值成本（消费点 CompactTokens::messageTokens）。
// 为什么必须是定值而不是按 base64 字符折算：旁路文件形态下历史里只有一行 `lh-attach://`
// 引用（几十字符），若继续沿用字符折算，一条带图消息会被估成近乎 0 token，
// 压缩闸门与占用条都对不上账。定值取视觉模型单张图的常见量级，
// 它只是本地预算的一把尺，真值仍以 usage.prompt_tokens 回读为准（token 锚口径不变）。
constexpr qsizetype kImageTokenCost = 1200;

// ---- web_fetch gates (network batch; judgment single source WebRules.h) ----
// Downloaded byte cap, enforced while reading the stream (not after). A fetched page is
// hostile input of unbounded size: extraction walks every character on the GUI thread,
// so an unbounded body freezes the window before any length check could run. 2 MB is
// still above any real documentation page's raw HTML, so it only traps "endpoint is
// actually a big binary", which is exactly the case we refuse rather than truncate.
constexpr qint64 kWebMaxBytes = 2 * 1024 * 1024;

// Extracted characters handed back to the model. Deliberately a *character* budget like
// kProjectInstructionsCharBudget, not a token one: the value is a cost floor for the
// context bar, while usage.prompt_tokens stays the authority. 20 000 chars is a whole
// README for most pages yet stays well under the smallest declared window.
constexpr int kWebMaxCharsDefault = 20000;
constexpr int kWebMaxCharsMin = 200;      // below this the receipt is noise, refuse it
constexpr int kWebMaxCharsMax = 100000;   // cap the arg: a model asking for 10 M chars can be denied

// HTML→Markdown 转换的输出软上限（UTF-16 字符，非字节）。转换是纯内存放大：相对链接补成
// 绝对 URL、表格补分隔行、每个 token 可能带反斜杠转义，2 MiB 的 body 理论上能产出远超
// max_chars 的中间串。命中即停止追加（已生成的块保留），交付侧仍按 max_chars 截断并标注。
// 取 kWebMaxCharsMax 的 8 倍：正常页面永远碰不到，只挡 pathological 输入把内存吃满。
constexpr qsizetype kWebMarkdownSoftChars = 800000;

// web_fetch 交付侧卸载阈值（token 估算域，消费点 WebOffload::shouldOffload）。
// 为什么管线自带的阈值不管用：toolResultBudget 的 large 档是 0.6×T'（T'=会话体预算
// =全局窗口−overhead，默认窗口下 ≈120k token），而 web_fetch 满额正文才
// kWebMaxCharsDefault=20000 字符（英文 ≈5000 token、中文 ≈20000 token），差一到两个
// 数量级，**该档对网页正文恒不触发**。于是整段 receipt 自交付起滞留 history.json，
// 此后每一轮请求都重发——一次抓取的成本按轮数倍乘。管线是全局兜底，管不了
// 「单条结果相对对话本身太大」这一层，故交付侧另设一档。
// 取 2000：满额页必落盘（英文 5000 > 2000），显式传小 max_chars 的中等结果直通
// （2000 字符英文 ≈500 token < 2000，不打扰）；红线由 tst_weboffload 钉住
// 「默认满额必然触发」——kWebMaxCharsDefault 若被调到阈值以下，本功能静默失效。
constexpr qsizetype kWebOffloadTokenThreshold = 2000;
// 卸载后留在历史里的预览长度（字符域，与 kBudgetPreviewChars/kFitPreviewChars 同域）。
// 取 1500 而非沿用 budget 档的 2000：交付侧这条会在**每一轮**重复计费，预览越短省得越多，
// 但短到看不见正文首段就只剩「有个文件」的信息量，模型会去 read_file 回读（白多一轮）。
// 1500 字符够装下 receipt 头部（Fetched/Status/Kind/Title/Extracted 约 150~250 字符）
// 加正文首段，让模型据此判断要不要读全文。
constexpr qsizetype kWebOffloadPreviewChars = 1500;

// URL length ceiling. Not a browser compatibility number - a 100 KB "URL" is a pasted
// document or an exploit payload, and it would be written into history.json and resent on
// every turn if we accepted it. 4 KB is generous for a query-heavy real-world link.
constexpr int kWebMaxUrlLength = 4096;

// Hard wall-clock cap per fetch (QTimer, restarted never - total, not idle). Two numbers
// would be dishonest here: Qt's transfer timeout covers stalls only, and a server that
// trickles bytes forever is the case the tool must survive.
constexpr int kWebTimeoutMs = 20000;

// Bytes inspected for content-type sniffing and the charset/meta probe. Kept small on
// purpose: sniffing only needs the head, and the whole body is capped anyway.
constexpr qint64 kWebSniffBytes = 4096;

// Redirect ceiling. Browsers allow ~20; a fetch tool needs far fewer because a chain that
// long is either a CDN dance (already served by the final hop) or a loop.
constexpr int kWebMaxRedirects = 5;

// ---- web_search gates（provider 搜索批；判据单源 WebSearchRules.h）----
// 三配置键（裸名；app/ 前缀由 AppSettings::scopedKey 统一拼，同 fallbackModelId 纪律）。
// 缺省 fail-closed：provider 未配或键不齐时 web_search 折叠 Error: 交还模型，请求不出门
// （同 McpManager 缺省策略哲学）。endpoint 是用户配置而非模型输入，故不走字面 IP SSRF 门
// （自建局域网 SearXNG 是合法用例，登记在 WebSearchRules.h 头注释）。
inline const QString kWebSearchProviderKey = QStringLiteral("webSearchProvider");
inline const QString kWebSearchEndpointKey = QStringLiteral("webSearchEndpoint");
inline const QString kWebSearchApiKeyKey = QStringLiteral("webSearchApiKey");
// 读值一律经 textValue（裸逗号串纪律，防逗号串形态误判未配置）；provider 大小写不敏感。
inline QString webSearchProviderValue()
{
    return textValue(kWebSearchProviderKey).trimmed().toLower();
}
inline QString webSearchEndpointValue()
{
    return textValue(kWebSearchEndpointKey).trimmed();
}
inline QString webSearchApiKeyValue()
{
    return textValue(kWebSearchApiKeyKey).trimmed();
}

// 备机三键（web_search fallback）：主机答 429/5xx 时切换**恰一次**。键名与主机三键平行、
// 各带 Fallback 中段，判据复用 WebSearchRules::configurationProblem（备机配了却不完整同样
// fail-closed——一个被静默忽略的备机比一个报错的备机更难在需要它的时候被发现）。
// 备机为空 = 无备机，与主机「空 = 默认后端」**刻意不同**：空备机若也落默认 daemon，
// 每台机器都会在主机限流后多打一次本机、用户从未要求过的请求。
inline const QString kWebSearchFallbackProviderKey = QStringLiteral("webSearchFallbackProvider");
inline const QString kWebSearchFallbackEndpointKey = QStringLiteral("webSearchFallbackEndpoint");
inline const QString kWebSearchFallbackApiKeyKey = QStringLiteral("webSearchFallbackApiKey");

inline QString webSearchFallbackProviderValue()
{
    return textValue(kWebSearchFallbackProviderKey).trimmed().toLower();
}

inline QString webSearchFallbackEndpointValue()
{
    return textValue(kWebSearchFallbackEndpointKey).trimmed();
}

inline QString webSearchFallbackApiKeyValue()
{
    return textValue(kWebSearchFallbackApiKeyKey).trimmed();
}

// brave/tavily 官方端点默认值（endpoint 键留空即用官方地址，允许覆盖指向代理/自建网关）；
// searxng 刻意无默认——实例地址只有用户知道，猜一个等于对内网乱指。
// openwebsearch 是**默认后端**，它的默认基址是本机 daemon：3210 取自上游 `localDaemon.js` 的
// `DEFAULT_PORT`（实测钉死）。README 表里的 `PORT=3000` 是 MCP HTTP 监听端口，与 daemon 地址
// 不同轴，勿照抄成这里。
inline const QString kWebSearchBraveEndpoint =
    QStringLiteral("https://api.search.brave.com/res/v1/web/search");
inline const QString kWebSearchTavilyEndpoint = QStringLiteral("https://api.tavily.com/search");
inline const QString kWebSearchDaemonEndpoint = QStringLiteral("http://127.0.0.1:3210");

// 结果条数域：默认 5；上限 10。两家商业 API 的硬上限都是 20，取 10 是给回执预算的上界：
// 10 条 × snippet ≈300 字符 ≈ 3000 字符，仍远低于 kWebMaxCharsDefault=20000 与卸载阈值档，
// 满额直通不落盘（交付侧 offloadWebFetch 只对极端超配 provider 才可能触发）。
constexpr int kWebSearchMaxResultsDefault = 5;
constexpr int kWebSearchMaxResultsMax = 10;


// ChatStream 总时长哨兵（毫秒，挂起审计防御加固：对齐同文件 AsyncRequest 的总量防线）：
// idle 静默超时每收字节即重置，杀不死"慢而不断"的流——上游持续发字节（间隔 < idle 窗口）
// 却永不发 [DONE]/finish_reason 时，主链回合永不终结。总量上限按主链长回复场景取 30 分钟；
// <=0 表示不设总时限。
constexpr int kStreamTotalTimeoutMs = 1800000;

// ---- 上下文窗口上限（第九轮：改为可设置项；s17.9：语义定为 token 域） ----
// 原 CompactManager 文件级常量（旧值 50000 字符）在第九轮收为本键的可设置面，默认值其后
// 经用户裁决定为 200000（即本常量，勿读成「50000 是本默认值」）；用户可在设置页
// 调整，落 config.json 配置文件（键 contextCharLimit）。压缩阈值按会话体预算等比派生
// （batch=4×T'、large=0.6×T'、压缩目标=0.8×T'——比例与原 lcc 常量在旧 50000 字符
// 基准下逐一对应；派生表达式写死在 CompactManager.cpp 消费点的**内联**算式里
// （`toolResultBudget` 的 `*4` / `*6/10`、`prepareAsync` 的 `*8/10`），不经 helper——
// 原 `contextCharLimit()` helper 已随 s17.9 删除，防比例漂移靠的是「只此一处」而非函数封装）；
// 唯摘要输入裁剪自 s17.9 起是独立字符域常量、不再从本上限派生（见 CompactManager.cpp）。
constexpr qsizetype kContextCharLimitDefault = 200000; // 未设置时的主上限（用户裁决值）
constexpr qsizetype kContextCharLimitMin = 10000;      // 校验下界
constexpr qsizetype kContextCharLimitMax = 5000000;    // 校验上界
inline const QString kContextCharLimitKey = QStringLiteral("contextCharLimit");

// 主上限单点取值：config.json 配置文件读取 + 范围校验 + 默认回退。设置页（展示/校验回写）
// 直接调本函数；压缩管线**不直接调它**，而是经下面的 `contextTokenBudget()` 取值
// （s17.9 起该函数是恒等转发，故两侧仍是同一个数、口径不分叉——管线侧只认预算这一个入口，
// 将来若预算口径要变，只改 `contextTokenBudgetFrom` 一处即可）；缺失、
// 非整数、越界（含手工篡改配置文件）一律回退默认值。存储单源见 AppSettings.h
// （存储根下唯一的 config.json）；取值经 AppSettings::value() 读缓存——本函数被
// contextTokenBudget 复用，而后者已下沉到 per-tool 级消费点（ChatSessionPage 侧栏刷新），
// 每次现构造 QSettings 的读盘成本不再可忽略（§9.10 问题②）。
inline qsizetype contextCharLimitValue()
{
    bool ok = false;
    const qlonglong stored = AppSettings::value(kContextCharLimitKey).toLongLong(&ok);
    if (!ok || stored < kContextCharLimitMin || stored > kContextCharLimitMax)
        return kContextCharLimitDefault;
    return static_cast<qsizetype>(stored);
}

// ---- token 估算与预算派生（修4：计量口径 token 化；s17.9：窗口即声明值） ----
// 触发与 UI 从「UTF-16 字符数」切换到 token 估算：CJK 码点 1 字符 ≈ 1 token，
// 其余 4 字符 ≈ 1 token（向上取整）。这个折算率是实测出来的（qwen3.8-flash 上中文
// 三个独立测点 1.0025~1.010 字符/token），所以分子这把尺是准的，别去动它。
// s17.9 裁决（丁-3）：**预算不再 ÷4**。旧写法 `contextCharLimitValue() / 4` 是给分母
// 硬造一个 token 数——那个 4 假设「内容全是英文」（4 字符/token），而分子对中文按 1:1 计，
// 于是用户声明 1,024,000 的窗口，实际生效只有 256,000。端点既无 /tokenize（实测 404）
// 也不在 /models 里报窗口元数据（实测只有 id/created/owned_by/object），窗口问不到，
// 只能由用户声明——那声明值就该是权威值，不该再被二次换算。
// contextCharLimit 键名沿用不改（它是用户手改面，改名会让既有配置文件里的值静默失联）；
// 语义自此为「上下文窗口上限（token）」。不新增设置键（裁决）。
// 锚点校准（usage.prompt_tokens 回填）在宿主侧与本估算组合，本头只提供纯函数估算，零 JSON 依赖。

// CJK 区段判定（估算用粗分类，非严格字族学）：假名/汉字/日韩谚文/兼容汉字/全角半角。
// 落在 U+2E80–U+9FFF、U+AC00–U+D7AF、U+F900–U+FAFF、U+FF00–U+FFEF 之外的一律按 4:1 折算。
// 注意中文标点区段 U+3000–303F（。、《》「」【】等）在首段范围内**已被覆盖**，
// 勿误判为漏计而扩区——扩区会动到实测钉死的折算口径。
inline bool isCjkCodePoint(char16_t u)
{
    return (u >= 0x2E80 && u <= 0x9FFF) || (u >= 0xAC00 && u <= 0xD7AF)
        || (u >= 0xF900 && u <= 0xFAFF) || (u >= 0xFF00 && u <= 0xFFEF);
}

// UTF-16 码元串 → token 估算：CJK 每码元计 1，其余按 4 字符=1 token 向上取整
// （代理对按 2 个非 CJK 码元参与折算，与全仓 UTF-16 字符计量口径同源的近似，登记偏差）。
// 已知低估方向（登记，勿"修"折算率）：变音拉丁字母（é 等）与 emoji（代理对计 0.5）
// 实际多为 1~3 token/字，4:1 会低估——后果是压缩触发略滞后于真实占用，由服务端
// 溢出 400 → 反应式压缩兜底（isContextOverflowError），不会静默丢历史；锚定路径
// 每次 usage 回读自校正，低估只存在于两次回读之间的外推窗口。
inline qsizetype estimateTokens(const QString &text)
{
    qsizetype cjk = 0;
    for (const QChar ch : text) {
        if (isCjkCodePoint(ch.unicode()))
            ++cjk;
    }
    const qsizetype other = text.size() - cjk;
    return cjk + (other + 3) / 4;
}

// 预算派生单点（入参纯函数，零配置依赖）：s17.9 起声明值即窗口，恒等返回。
// 之所以抽一个「看起来多余」的恒等函数，是给「不再 ÷4」这条留一个能进 ctest 的接缝——
// contextTokenBudget() 要读 config.json（经 AppSettings::value 走 reader()，要求
// QCoreApplication 实例），测试里调不动；本函数 constexpr、可被 static_assert 与
// tst_agentconst 双重钉死。改回任何换算（÷4 之类）会当场编译失败 + 测试转红。
constexpr qsizetype contextTokenBudgetFrom(qsizetype declaredLimit)
{
    return declaredLimit;
}
static_assert(contextTokenBudgetFrom(1024000) == 1024000,
              "context budget must stay identical to the declared window (s17.9: no /4)");

// 全局 token 预算单点取值：现取现用（与 contextCharLimitValue 同纪律，改设置下一回合生效）。
inline qsizetype contextTokenBudget()
{
    return contextTokenBudgetFrom(contextCharLimitValue());
}

// s18.5 每模型窗口覆盖：modelPrefs 里该模型设了显式档（200K/400K/1M）即用之，
// 未设回落全局键。消费点（压缩管线/子代理/队友/侧栏占用条）一律改调本口，
// 禁再直调 contextTokenBudget()——直调会让弹窗滑条静默失效。
inline qsizetype contextTokenBudgetFor(const QString &model)
{
    // B 方案：model 可能是 ref（providerId/裸名），而 modelPrefs 按裸名键——先还原裸名再查窗口覆盖。
    return ModelPrefs::effectiveWindow(ModelPrefs::allPrefs(),
                                       ProviderSpec::bareNameOfRef(model),
                                       static_cast<int>(contextTokenBudget()));
}

// usage 尾 chunk 宽限毫秒（修3）：流 finished 后等待末个 SSE chunk 携带 usage 落地的
// 短窗口，超时即按无 usage 交付（估算口径兜底）。消费方：QOpenAi::ChatStream（lane A）。
constexpr int kUsageGraceMs = 1500;

// ---- 会话数据根下的中间目录名（叶子段）单源 ----
// 根路径统一由 AgentLoop::sessionDataRoot()（含 .lite-harness 中间层/会话段）或各引擎
// 注入的 workDirSink 提供，此处只收敛最后拼接的叶子段，防止 AgentLoop/CompactManager
// 多份拼法漂移。**拼法逐字符不可改动——涉及既有落盘数据的读取兼容**（历史会话的
// .task/.transcripts 等按旧名写盘，任何改名等价于数据丢失）。
inline const QString kTaskDirName = QStringLiteral(".task"); // 任务图（一任务一 JSON）
inline const QString kTempDirName = QStringLiteral(".temp"); // prompt 临时目录（system prompt 引导语指向）
inline const QString kTranscriptsDirName = QStringLiteral(".transcripts"); // 压缩转写 JSONL
inline const QString kToolResultsDirName =
    QStringLiteral(".task_outputs/tool-results"); // 大工具输出卸载（含一级子目录）
inline const QString kMemoryDirName = QStringLiteral(".memory"); // 记忆存储（MEMORY.md 索引 + slug 记录）
inline const QString kMailboxesDirName = QStringLiteral(".mailboxes"); // 团队消息总线邮箱（一人一个 JSONL，lcc s13）
inline const QString kWorktreesDirName = QStringLiteral(".worktrees"); // git worktree 隔离目录（一任务一 checkout，lcc s13）
inline const QString kWorkflowDirName = QStringLiteral(".workflows"); // workflow 台账目录（lcc s16 env _ensure_store：首用时建、构造不 mkdir——目录创建自愈在引擎写/读入口各自内联的 mkpath（`reserveRunId`/`writeJsonAtomic`/`saveLastRun`/`WfJournal::open`），宿主只推路径；引擎里**没有** ensureStoreDirs 这个函数，勿按该名去找）
// 项目指令拆分产物（会话级派生缓存）：`<会话根>/.agents/` 下 AGENTS.md（索引）+ agents-<模块>.md。
// 拼法单源在此，但 LitePaths.h 不得 include 本头（AgentConstants → AppSettings → LitePaths 成环），
// 故 LitePaths::sessionAgentsDirFor 里那份字面量由 tst_litepaths/tst_agentconst 交叉断言钉死逐字相等。
inline const QString kAgentsDirName = QStringLiteral(".agents");
// 编辑快照（write_file/edit_file 写前的**原文副本**，一次写一份，按内容哈希命名）：
// 落点 `<会话根>/.checkpoint/`，与 .task/.memory/.transcripts/.attachments 同族分片惯例——
// 删会话即连带清快照，**不做跨会话共享缓存**（共享会让「删一个会话」牵连别的会话的恢复点，
// 同 .attachments 那条裁决理由）。
// 拼法同上方纪律：逐字符不可改，涉及既有落盘数据的读取兼容。
inline const QString kCheckpointDirName = QStringLiteral(".checkpoint");

// ---- 队友保留名单源（lcc message_bus.py:17 RESERVED_TEAMMATE_NAMES={"lead","agent"}，
// 原注释「供 Lane B/C/D 复用」——gate① M7 收口进本头，casefold 比较）----
// **双重语义提醒**（fix-4 须在侧别分清，勿混用）：
//  · "lead"  = 消息总线保留收件名——Lead 的邮箱名，队友不得占用（spawn 侧拒用）；
//  · "agent" = 双重身份——既是邮箱保留名（同上拒 spawn），又是 TaskStore Lead owner 键
//    （无租约回落 workDir 的 owner 判定，TaskStore 租约/释放语义，与本名单无关）。
// 本轮只立单源：MessageBus 路径三关**不**查保留名（lcc 同款，本类只 fail-closed 路径），
// 真正的拒 spawn 校验在 fix-4 AgentTeamsManager 侧消费本单源。
inline const QStringList kReservedTeammateNames = {
    QStringLiteral("lead"), QStringLiteral("agent"),
};

inline bool isReservedTeammateName(const QString &name)
{
    // casefold 口径：lcc python `name.lower() in RESERVED` 的等价物（名单仅 ASCII，
    // Qt::CaseInsensitive 足够；邮箱名正则本身大小写敏感，比较只在保留名判定处放宽）
    for (const QString &reserved : kReservedTeammateNames) {
        if (name.compare(reserved, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

// ---- 团队空闲心跳节拍单源（Gate② FIND-N3：自 AgentTeamsManager.h 文件尾迁入本头）----
// lcc agent_teams_manager.py:185 `IDLE_SCAN_INTERVAL = 2.0`（wait_for_work :998-1023 的
// 轮询节拍，一拍的活=看信箱+扫任务板两张嘴）。消费方：TeammateRuntime 空闲心跳 QTimer
// （毫秒域，故存 int 毫秒而非秒，2000ms=2.0s 逐值对位）。
constexpr int kTeamIdleScanIntervalMs = 2000;

// ---- glob 工具（runGlobIn）有界化参数 ----
// runGlobIn 在 GUI 线程同步递归遍历（全仓零线程约定，不改线程模型），必须硬限界：
// 原 QDirIterator 无上限且进入 .git/build 等巨型目录，大仓库直接冻结 UI。
// 剪枝目录名（大小写不敏感整目录跳过；覆盖 VCS/构建产物/依赖/缓存/虚拟环境常见巨头）：
inline const QStringList kGlobPruneDirNames = {
    QStringLiteral(".git"),          QStringLiteral("build"),
    QStringLiteral("node_modules"),  QStringLiteral("out"),
    QStringLiteral("x64"),           QStringLiteral(".vs"),
    QStringLiteral("__pycache__"),   QStringLiteral(".venv"),
    QStringLiteral("venv")};

// 遍历条目硬上限（目录+文件合计计数，超限停止遍历并在结果尾部附截断提示）
constexpr qsizetype kGlobScanEntryLimit = 20000;

// 命中收集硬上限（匹配且过 safePathIn 的文件数；须大于展示条数 200，
// 否则上限先于展示窗口生效、"more matches omitted" 提示失去意义）
constexpr qsizetype kGlobCollectLimit = 2000;

// ---- grep 工具（runGrepIn）有界化参数 ----
// 与 glob 同族：GUI 线程同步遍历（全仓零线程约定），必须硬限界。遍历条目上限与剪枝目录名
// **复用** kGlobScanEntryLimit / kGlobPruneDirNames——同一套 BFS，另立一份字面量就是两处漂移，
// 后果是「glob 敢遍历的目录 grep 不敢」，用户看到的是「搜不到那段代码」。
// 单文件体量复用 kReadFileMaxBytes（与 read_file 同一条「超限不整读」纪律）。

// 全局命中行硬上限（跨文件累计；超限停止收集并附截断说明）。
// 取值口径：与 glob 的展示上限 200 同量级——grep 的每条命中带正文，比 glob 的纯路径更占字符，
// 200 条命中 + 上下文在 50000 字符截断（BashRunner::truncateOutput）之内，不触发二次截断。
constexpr qsizetype kGrepMaxHits = 200;

// 单文件命中硬上限（防一个文件里的海量命中吃掉全局额度、把其余文件全挤掉——
// 检索的价值在覆盖面，不在单文件的密度）。
constexpr qsizetype kGrepMaxHitsPerFile = 50;

// 上下文行数硬上限（模型请求超过此数即钳位，不照单全收：
// 上下文是「命中行两侧各 N 行」，N 越大输出越接近整文件转储，检索退化成读文件）。
constexpr qsizetype kGrepContextMaxLines = 10;

// ---- 编辑快照（.checkpoint）参数 ----
// 单文件保留的快照条数上限（超出即删最旧的**快照正文**，台账行保留——追加式台账的删除
// 等于重写整文件，与逐行追加纪律冲突）。取值口径：一次大改通常十几轮编辑，20 条足够
// 回退到改动前；再大就是把快照当版本库用了，那是 git 的活。
constexpr qsizetype kCheckpointMaxPerFile = 20;

// ---- 项目指令文件（AGENTS.md）注入预算（s17.11）----
// 注入块第 0 段的字符上限（UTF-16 码元计数，与全仓字符计量口径同源）。AGENTS.md 是
// 「每轮都随 payload 尾部重发」的注入段而非一次性 system 段，不设上限就等于把仓库规则
// 全文按工具轮数倍乘进 token 账——本仓 AGENTS.md 实测 122,971 字节，按 CJK 1:1 折算
// 是每轮数万 token，故必须设预算。超限只下发前缀并在段标题里标注「前 N / 共 M 字符」
// （截断可见，判据单源 ProjectInstructions::formatSection）。
// 刻意不做成 config.json 键：这是提示词体量纪律而非用户偏好，与 kUsageGraceMs /
// kStreamTotalTimeoutMs 同族——常量单点、无设置页、无回退分支。
constexpr qsizetype kProjectInstructionsCharBudget = 16000;

// ---- 项目指令拆分（会话级 `.agents/`）预算（s18.9）----
// 拆分后常驻注入的只有 `.agents/AGENTS.md`（大纲+索引），模块正文按需 read_file：
//   · 索引预算远小于整份预算——索引只有 H1/导语/每模块一行，4000 已含足量余量；
//   · 单模块上限沿用「提示词体量纪律」的 16000，超限在模块文件尾部标注残篇。
// 两个常量分开命名：消费点不同（索引每轮进 payload，模块只在模型主动读时付费），
// 合并成一个数就会让「索引被撑爆」与「模块被截断」两种失效无法分别调。
// 拆分/写盘失败时回退整份注入，仍用上面的 kProjectInstructionsCharBudget（fail-open 红线）。
constexpr qsizetype kAgentsIndexCharBudget = 4000;
constexpr qsizetype kAgentsModuleCharBudget = 16000;

// ---- 工具执行权限审批开关（s17.2：设置页「工具执行权限审批」） ----
// config.json 键 permissionApproval：true=需要审批（缺省，命中询问规则弹 PermissionCard 挂起队列），
// false=无需审批（三道「询问类」门一律放行）。纯布尔无区间校验；键缺失或写成读不出来的串一律回退
// true——回退方向刻意选更保守的一侧：配置解析不出来时宁可多问一次，也不静默放行。
// 消费方两处同源：AgentLoopHooks.cpp 内置 permission 钩子（ASK 规则门 / mcp__ confirm 门 /
// workflow confirm 门）与 AgentLoopTeam.cpp 队友 permissionCheck 注入。
// **本开关撤的是「问不问」，不是「许不许」**：bash 硬拒绝黑名单（拒绝先于用户意志）与 workflow
// 策略表的 deny 态都是定值硬拒，不受开关影响照常回填拒绝文本。
// 生效时机：钩子每次工具调用现取（经 AppSettings::value() 读缓存，零 QSettings 构造），故改完
// 下一个工具调用即生效，无需重启、无需新会话——与 contextCharLimit 同口径，不同于 maxToolIterations
// 的回合入口快照。
constexpr bool kPermissionApprovalDefault = true; // 未设置时需要审批
inline const QString kPermissionApprovalKey = QStringLiteral("permissionApproval");
inline bool permissionApprovalEnabled()
{
    // 只认严格 Bool（设置页经 JSON 后端写的就是 bool）；手改的字符串 "true"/"false" 显式认。
    // 不走裸 toBool()：它对 `""`/JSON null 得 false——与上行「读不出来一律回退 true」相反，
    // 是 fail-open（手改配置写空值即静默关审批），而 "abc" 反而得 true，方向乱。
    const QVariant v = AppSettings::value(kPermissionApprovalKey, kPermissionApprovalDefault);
    if (v.typeId() == QMetaType::Bool)
        return v.toBool();
    if (v.typeId() == QMetaType::QString) {
        const QString s = v.toString().trimmed().toLower();
        if (s == QLatin1String("true"))
            return true;
        if (s == QLatin1String("false"))
            return false;
    }
    return kPermissionApprovalDefault;
}

// 数值域编译期自洽（P3-5）：min/default/max 写反时，取值函数会把**所有**合法配置判成非法、
// 全部静默回退默认，表现是「设置页改了不生效」且没有任何报错。单测能抓到，但编译期更早、
// 也不依赖谁记得跑测试。
static_assert(kContextCharLimitMin < kContextCharLimitDefault
                  && kContextCharLimitDefault < kContextCharLimitMax,
              "contextCharLimit: min < default < max");
static_assert(kMaxToolIterationsMin < kMaxToolIterationsDefault
                  && kMaxToolIterationsDefault < kMaxToolIterationsMax,
              "maxToolIterations: min < default < max");
// maxRetries 下界是 0（= 关闭重试），故用 <= 而非 <
static_assert(kMaxRetriesMin <= kMaxRetriesDefault && kMaxRetriesDefault <= kMaxRetriesMax,
              "maxRetries: min <= default <= max");

} // namespace AgentConst
