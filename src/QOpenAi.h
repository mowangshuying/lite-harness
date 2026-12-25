#pragma once

#include <QObject>
#include <QJsonObject>

#include <functional>

class QTimer;

namespace QOpenAi {

// ---- SSE 流式客户端（传输层）----
//
// s15 错误恢复扩展（lcc s15 af26862 recovery.py withRetry 语义下沉，本轮接线）：
//   ① idle 静默超时转可重试：重试预算尚存则与 429/5xx 同走 scheduleRetry 退避重发通道，
//      预算耗尽维持原终态文案（口径逐字节不变）；
//   ② 过载（529/overloaded）连续计数：达到 AgentConst::kMaxConsecutive529 界且配置了
//      fallback 模型（config.json 键 fallbackModelId，空=禁用）即自动换模重发，
//      每条流至多换一次；收到任一有效 SSE 帧即清零（lcc 成功即清零语义）；
//   ③ finish_reason 值随 messageFinished 一并上抛——length 两拍恢复的上层消费在后续 lane，
//      本轮只开通道、不改任何既有行为。
//
// 与 lcc 的偏差清单（均刻意，勿「修」回 lcc 口径）：
//   - lcc 的 withRetry 包在 loop 外层（每次 LLM 调用过一遍恢复层）；lite 包在传输层内——
//     ChatStream 一次请求即 lcc 的一次完整调用，重试/换模语义等价，仅包裹层级不同；
//   - 退避序列保持 lite 既有 1s,2s,4s…封顶 64s 无抖动（lcc 为 500ms·2^n 封顶 32s + 25%
//     抖动；语义等价，不采抖动以保行为可复现）；
//   - lcc 的 timeout 判据含异常类型名鸭子匹配；lite 由超时标志位触发本分支，不经文本判据；
//   - lite 总时长哨兵保持直接终态不重试（lcc timeout 可重试；总超时是最终兜底，
//     重发会让单回合总等待翻倍）；
//   - max_tokens 两拍恢复与 [Error] 降级返回发生在 loop 层、不属于本类（后续 lane）。
class ChatStream : public QObject
{
    Q_OBJECT
public:
    explicit ChatStream(QObject *parent = nullptr);
    ~ChatStream() override;

    // 流处理模式：Chat 解析 choices[].delta；LegacyCompletion 解析 choices[].text
    enum class Mode
    {
        Chat,
        LegacyCompletion,
    };

    // 主动取消流（调用后不再 emit 任何信号）
    void cancel();

    // 本流是否已因连续过载切换到 fallback 模型（s15，lcc s15 af26862）。
    // 传输层内部以此保证每条流至多换一次；上层（后续 lane）可据此在日志/展示标注换模。
    bool switchedToFallback() const;

signals:
    // enable_thinking 推理增量
    void thinkingDelta(const QString &delta);
    // 正式回答增量
    void textDelta(const QString &delta);
    // 完整 assistant 消息（含 content / reasoning_content / tool_calls）。
    // s15（lcc s15 af26862）：附 finish_reason 值（服务端原文 stop/length/tool_calls 等，
    // 未见则为空串）——length 两拍恢复的上层消费在后续 lane，本轮仅开通道。
    void messageFinished(const QJsonObject &fullMessage, const QString &finishReason);
    // 错误
    void error(const QString &message);
    // 服务端 usage 对象（prompt_tokens / completion_tokens / total_tokens 等原样透出）。
    // 修3 契约 C-2：仅在成功路径、且 usage 非空时发射，恒先于 messageFinished（直连，
    // 顺序有保证）。不并入 assistantMsg——塞进去会随历史落盘污染持久化与计量。
    void usageReceived(const QJsonObject &usage);
    // P1-9 观测面：退避重试已排期（唯一发射点在 scheduleRetry，覆盖 idle 静默超时与
    // 429/5xx 两条可重试路径）。attempt 从 1 起、totalAttempts 为本流预算上限、
    // delayMs 为本次等待时长。上层据此把「界面静默等待」显式化；不接则行为零变化。
    void retryScheduled(int attempt, int totalAttempts, int delayMs);

private:
    void startRequest(const QJsonObject &input, Mode mode = Mode::Chat);
    void sendRequest();
    void readIncoming();
    void processFrame(const QByteArray &frame);
    void finishStream();
    void scheduleRetry();
    void cleanupReply();

    friend class CategoryChat;
    friend class CategoryCompletion;

private:
    class Private;
    Private *d;
};

// ---- 一次性异步文本请求（异步链迁移 P0，契约 docs/doc.md 第五部分 §2）----
//
// 为什么要它：记忆召回/沉淀/整理与压缩摘要等侧链在异步迁移前走嵌套事件循环的
// 阻塞链，GUI 线程被同步等待劫持。
// AsyncRequest 复用 ChatStream 的流式组装（自带 5xx/429 退避重试、idle 静默超时、
// 配置缺失延迟 error、析构 abort reply），只提取 choices[0].message.content 正文，
// 以 done(content, error) 恰好一次的回调形态交付——网络零新代码，行为语义与阻塞链对齐。
//
// 契约：
//   - done 恰好调用一次：messageFinished / error / 总超时三条终态路径共用 m_done
//     门闩，首到终态生效、后到路径吞掉（error 与 finished 竞态防线）；
//   - error 为空串 = 成功；超时、网络错误、配置缺失一律折叠为 error 字符串，
//     不抛异常不弹窗，调用方降级路径接住（与"工具侧失败折叠为输出字符串"约定一致）；
//   - cancel() 后 done 永久静默；对象终态后自行 deleteLater，调用方持 QPointer 观察即可；
//   - parent 即生命周期锚：锚析构 = 请求作废（回调丢弃、ChatStream 析构 abort 在途 reply）。
//
// 迁移落账：P1 召回链、P2 沉淀/整理链、P3 压缩链已改走本类；阻塞族与其配套的
// 等待期禁发送网关已于 P4 整体删除（现行不变量见 docs/doc.md 第五部分 §1，收口顺序见 §5）。
class AsyncRequest : public QObject
{
    Q_OBJECT
public:
    // 发起一次性异步文本请求。input 为 /chat/completions 请求体（stream 参数由内部接管）。
    // totalTimeoutMs 总超时（默认 120000，沿用迁移前阻塞链的总时限）；<=0 表示不设总时限，
    // 仅依赖 ChatStream 的 idle 静默超时兜底。
    static AsyncRequest *sendText(const QJsonObject &input, QObject *parent,
                                  std::function<void(const QString &content, const QString &error)> done,
                                  int totalTimeoutMs = 120000);

    // 主动取消：调用后 done 永不触发，对象 deleteLater 自清理
    void cancel();

private:
    explicit AsyncRequest(QObject *parent);

    void start(const QJsonObject &input, int totalTimeoutMs);
    // 终态唯一出口：m_done 首到门闩 → 停表/取消流 → 交付回调 → deleteLater 自清理
    void fireDone(const QString &content, const QString &error);

    ChatStream *m_stream = nullptr;   // 子对象：流式组装执行者
    QTimer *m_totalTimer = nullptr;   // 子对象：总超时哨兵（idle 会因持续收字节重置，杀不死"慢而不断"的流，需总量防线）
    std::function<void(const QString &, const QString &)> m_handler; // sendText 移交的回调
    bool m_done = false;              // 防重入门闩，镜像 ChatStream::Private::done 的首到门闩语义
};

class CategoryChat
{
public:
    // 发起一次流式聊天请求，返回一个可监听信号的 ChatStream（parent 为其父对象）
    ChatStream *createStream(const QJsonObject &input, QObject *parent);
};

class CategoryCompletion
{
public:
    // 发起一次流式 legacy 补全请求（/completions），返回一个可监听信号的 ChatStream
    ChatStream *createStream(const QJsonObject &input, QObject *parent);
};

// ---- 传输替换注入缝（此前无注入点：chat()/completion() 是函数局部 static 单例，
//      传输硬编码 QNetworkAccessManager，GUI 级测试无法替身化）----
// 注入后 CategoryChat/CategoryCompletion::createStream 一律经工厂产出流，AsyncRequest
// 与六条侧链（压缩/记忆/goal 评估器/队友等）同走此口。空 factory = 真实网络传输（默认）。
// 注意：本缝面向 GUI 级测试/嵌入宿主；纯函数测试目标（Qt6::Core）不链本 TU，判据侧
// 的可测性由 QOpenAiRules.h 承担，两半分工。
using StreamFactory = std::function<ChatStream *(const QJsonObject &input, QObject *parent,
                                                 ChatStream::Mode mode)>;

// 注入流工厂（传空 std::function 即恢复真实传输）；线程口径与 setUrl 等 setter 相同
// （进程级单例，主线程设置期调用）
void setStreamFactory(StreamFactory factory);

// 聊天入口（/chat/completions）
CategoryChat &chat();

// legacy 补全入口（/completions）
CategoryCompletion &completion();

// ---- 运行时配置（默认值来自 initFromSettings，可在运行期覆盖）----

// 设置 / 获取接口基础 URL（如 https://api.example.com/v1，不含端点路径）
void setUrl(const QString &url);
QString url();

// 设置 / 获取 Bearer Token
void setToken(const QString &token);
QString token();

// 设置 / 获取最大重试次数（仅 5xx / 429，指数退避；默认 AgentConst::kMaxRetriesDefault，
// 启动由 initFromSettings 读 config.json 的 maxRetries 键注入，校验界见 AgentConstants.h）
void setMaxRetries(int retries);
int maxRetries();

// 设置 / 获取过载换模后备模型 ID（s15，lcc s15 af26862 recovery.py fallbackModel；默认空=禁用）。
// 启动由 initFromSettings 读 config.json 的 fallbackModelId 键注入；529/overloaded 族错误
// 连续达 AgentConst::kMaxConsecutive529 时，ChatStream 重发体的 model 字段改用此值（每流至多一次）。
void setFallbackModelId(const QString &modelId);
QString fallbackModelId();

// 设置 / 获取流式静默超时（毫秒，默认 60000）：每收到数据即重置，长回复不误杀；<=0 表示不限时
void setTimeout(int milliseconds);
int timeout();

// 设置 / 获取调试日志开关（输出请求 URL、请求体、状态码、SSE 帧）
void setVerbose(bool enabled);
bool verbose();

// 初始化：从 config.json 键 apiBaseUrl / apiToken 读取配置，并注入 maxRetries / fallbackModelId
// （后两者经 AgentConst 单点取值，见 AgentConstants.h）
void initFromSettings();

// 重读 config.json 的 app/providers 表并注入运行时（s18.3 多 Provider）。
// 设置页每次写盘后调一次即可热生效、无需重启；未配 providers 键时表为空，所有请求
// 一律回落 setUrl/setToken 那一份全局凭据——旧三键配置的行为因此逐字不变。
// 刻意只暴露这个动作、不把 Provider 类型放进本头：调用方要用数据就 include
// ProviderSpec.h 自行 loadProviders()，避免 QOpenAi 的公开面被第三方数据结构绑住。
void reloadProviders();

} // namespace QOpenAi
