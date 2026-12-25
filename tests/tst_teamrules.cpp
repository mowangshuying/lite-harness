// tst_teamrules.cpp —— TeammateRuntime 判据纯头直测（src/TeammateRules.h，header-only 零 CMake 改动）
// 被测：system prompt / 任务卡三段 / 锚外推与采纳守卫 / shutdown ack / 信箱托盘文案 / 消息形态三件
//
// 本套件的存在意义：TeammateRuntime.cpp include AgentTeamsManager/MessageBus/TaskStore 等
// 编排依赖且带 moc，物理上进不了只链 Qt6::Core 的测试目标（agents-tests「零覆盖名单」原四项
// 之一）——发往 LLM 的 C 类串（lcc 逐字对齐的禁翻区）、上下文锚簿记算术（错了即上下文窗口
// 误判）、信箱文案（措辞漂移 Lead 模型即感知）原先一条断言都没有。判据抽到纯头后由本套件
// 钉死；TeammateRuntime.cpp 留薄壳转发 + 编排状态机。
//
// 覆盖面边界（勿高估）：测的是**判据本体**，不是 TeammateRuntime 的状态机接线
//（心跳/挂起批/清算链/租约三时点）——那些在编排 TU，验证手段仍是编译期等价 + 冒烟。
// 全量估算回落（CompactManager::estimateTokens + overhead）依赖链 Network 的 TU，不进本套件。
//
// 零夹具依赖（不读 LITE_TEST_TMPROOT），任何环境全量执行。

#include "TestHarness.h"

#include "TeammateRules.h"
#include "AgentConstants.h" // 锚外推手工比对的同口径估算单源

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QVector>

namespace {

// 锚后单条消息的同口径估算（与 TeammateRules::anchorExtrapolatedTokens 内部一致：
// Compact JSON 串行化 → estimateTokens）
qint64 msgTokens(const QJsonObject &msg)
{
    return AgentConst::estimateTokens(
        QString::fromUtf8(QJsonDocument(msg).toJson(QJsonDocument::Compact)));
}

// ---- system prompt：插值锚点 + 修④硬约束段关键短语 ----
void testSystemPrompt()
{
    const QString sp = TeammateRules::systemPrompt(QStringLiteral("worker-1"),
                                                   QStringLiteral("coder"));
    TestHarness::check(sp.startsWith(QStringLiteral("You are 'worker-1', a coder.")),
                       "systemPrompt：name/role 插值锚点句");
    TestHarness::check(!sp.contains(QStringLiteral("%1")) && !sp.contains(QStringLiteral("%2")),
                       "systemPrompt：无残留占位符");
    TestHarness::check(sp.contains(QStringLiteral("[Assigned task]")),
                       "systemPrompt：防重领句在位（已领任务不再 claim_task）");
    TestHarness::check(sp.contains(QStringLiteral("complete_task"))
                           && sp.contains(QStringLiteral("submit_plan"))
                           && sp.contains(QStringLiteral("send_message")),
                       "systemPrompt：三个协议工具名在位");
    TestHarness::check(sp.contains(QStringLiteral("address the coordinator as 'lead'")),
                       "systemPrompt：lead 称呼契约在位");
    // 修④（有意偏离 lcc，防队友无限工具循环）：完成判定与收尾契约四短语
    TestHarness::check(sp.contains(QStringLiteral(
                           "Treat the task as finished only when every deliverable")),
                       "systemPrompt：修④完成判定句在位");
    TestHarness::check(sp.contains(QStringLiteral("NO tool calls")),
                       "systemPrompt：修④纯文本收尾契约在位");
    TestHarness::check(sp.contains(QStringLiteral("Do not call complete_task")),
                       "systemPrompt：修④提前完成禁令在位");
    TestHarness::check(sp.endsWith(QStringLiteral(
                           "do not run file/shell tools or call complete_task.")),
                       "systemPrompt：修④审批挂起禁令收尾（段尾锚点）");
    TestHarness::check(sp == TeammateRules::systemPrompt(QStringLiteral("worker-1"),
                                                        QStringLiteral("coder")),
                       "systemPrompt：纯函数（同入参同输出）");
    TestHarness::check(TeammateRules::systemPrompt(QString(), QString())
                           .startsWith(QStringLiteral("You are '', a .")),
                       "systemPrompt：空 name/role 无分支（照拼空位）");
}

// ---- 任务卡三段：前导空行形态是 FIND-H 修复的判据本体 ----
void testTaskCardSections()
{
    // assignedTaskSection：lcc :829-832 逐字（含前导空行）
    TestHarness::check(
        TeammateRules::assignedTaskSection(QStringLiteral("t1"), QStringLiteral("Fix bug"),
                                           QStringLiteral("Do it\nwell"), QStringLiteral("D:/w"))
        == QStringLiteral("\n\n[Assigned task t1] Fix bug\nDo it\nwell\nWork directory: D:/w"),
        "assignedTaskSection：逐字形态含前导空行与 Work directory 行");
    // 空 description 无分支照拼空行（lcc f-string 直接插值成空行）
    TestHarness::check(
        TeammateRules::assignedTaskSection(QStringLiteral("t1"), QStringLiteral("S"),
                                           QString(), QStringLiteral("X"))
        == QStringLiteral("\n\n[Assigned task t1] S\n\nWork directory: X"),
        "assignedTaskSection：空 description 无分支照拼空行");
    TestHarness::check(
        TeammateRules::assignedTaskSection(QString(), QString(), QString(), QString())
        == QStringLiteral("\n\n[Assigned task ] \n\nWork directory: "),
        "assignedTaskSection：全空入参无分支（照拼空位）");

    // autoClaimSection：lcc :1015-1021 逐字（appendUser 独立成条故无前导空行）
    TestHarness::check(
        TeammateRules::autoClaimSection(QStringLiteral("t2"), QStringLiteral("Do"),
                                        QStringLiteral("steps"), QStringLiteral("D:/x"))
        == QStringLiteral("[Auto-claimed task t2] Do\nsteps\nWork directory: D:/x"),
        "autoClaimSection：逐字形态无前导空行");
    TestHarness::check(
        TeammateRules::autoClaimSection(QStringLiteral("t2"), QStringLiteral("Do"),
                                        QString(), QStringLiteral("D:/x"))
        == QStringLiteral("[Auto-claimed task t2] Do\n\nWork directory: D:/x"),
        "autoClaimSection：空 description 无分支照拼空行");

    // planRequiredSection：lcc :836-837 逐字（含前导空行）
    TestHarness::check(
        TeammateRules::planRequiredSection()
        == QStringLiteral("\n\n[Plan required] Submit a plan and wait for Lead approval "
                          "before changing files or using bash."),
        "planRequiredSection：逐字形态含前导空行");
    // 两段互异（防合并漂移：任务卡段与 plan 段各自独立追加）
    TestHarness::check(TeammateRules::assignedTaskSection(QString(), QString(), QString(), QString())
                           != TeammateRules::planRequiredSection(),
                       "任务卡段与 plan 段互异");
}

// ---- 锚外推：锚值 + 锚后每条估算；无效四分支回落 -1 ----
void testAnchorExtrapolation()
{
    QVector<QJsonObject> messages;
    messages.append(TeammateRules::userMessage(QStringLiteral("anchor-here")));   // [0] 锚点
    messages.append(TeammateRules::assistantMessage(QStringLiteral("hi"), QJsonArray()));
    messages.append(TeammateRules::toolResultMessage(QStringLiteral("call_1"),
                                                     QStringLiteral("out")));

    // 有效：外推 = 锚值 + 锚后两条的同口径估算（与实现同一算术，钉口径不钉字面量）
    const qint64 anchor = 12345;
    qint64 expect = anchor;
    for (int i = 1; i < messages.size(); ++i) {
        expect += msgTokens(messages.at(i));
    }
    TestHarness::check(
        TeammateRules::anchorExtrapolatedTokens(messages, anchor, 1, false) == expect,
        "锚外推 = 锚值 + 锚后每条估算（同口径算术）");
    TestHarness::check(
        TeammateRules::anchorExtrapolatedTokens(messages, anchor, 1, false) > anchor,
        "锚外推严格大于锚值（锚后消息估算非负且有内容）");

    // 边界：锚 count == size（锚后无新消息）→ 恰返回锚值
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, 500, 3, false) == 500,
                       "锚 count==size：外推恰为锚值本身");
    // 边界：空 messages + count=0 合法（0<=0）
    TestHarness::check(
        TeammateRules::anchorExtrapolatedTokens(QVector<QJsonObject>(), 42, 0, false) == 42,
        "空 messages + count=0：合法，返回锚值");

    // 无效四分支 → -1（调用方回落全量估算）
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, 0, 1, false) == -1,
                       "锚 prompt=0：无效 → -1");
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, -7, 1, false) == -1,
                       "锚 prompt<0：无效 → -1");
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, anchor, 1, true) == -1,
                       "锚后改写：无效 → -1");
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, anchor, -1, false) == -1,
                       "锚 count<0：无效 → -1");
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, anchor, 4, false) == -1,
                       "锚 count 越界：无效 → -1");
    // 边界：count == size 合法、count == size+1 拒绝的邻居对
    TestHarness::check(TeammateRules::anchorExtrapolatedTokens(messages, 500, 3, false) != -1
                           && TeammateRules::anchorExtrapolatedTokens(messages, 500, 4, false) == -1,
                       "锚 count 边界对：==size 收、size+1 拒");
}

// ---- 锚采纳守卫：prompt<=0 / countAtSend<0 / 越界 → 拒锚 ----
void testAnchorAdoptable()
{
    TestHarness::check(TeammateRules::anchorAdoptable(100.0, 3, 3),
                       "守卫：countAtSend==messageCount 合法（请求体一致口径）");
    TestHarness::check(TeammateRules::anchorAdoptable(100.0, 0, 3),
                       "守卫：countAtSend=0 合法（形态边界）");
    TestHarness::check(!TeammateRules::anchorAdoptable(100.0, 4, 3),
                       "守卫：countAtSend 越界拒锚");
    TestHarness::check(!TeammateRules::anchorAdoptable(100.0, -1, 3),
                       "守卫：countAtSend<0 拒锚");
    TestHarness::check(!TeammateRules::anchorAdoptable(0.0, 1, 3),
                       "守卫：prompt_tokens=0 拒锚");
    TestHarness::check(!TeammateRules::anchorAdoptable(-1.0, 1, 3),
                       "守卫：prompt_tokens<0 拒锚");
    TestHarness::check(!TeammateRules::anchorAdoptable(100.0, 1, 0),
                       "守卫：空消息表时 count>0 拒锚");
    TestHarness::check(TeammateRules::anchorAdoptable(100.0, 0, 0),
                       "守卫：空消息表 count=0 合法（边界邻居对）");
    TestHarness::check(TeammateRules::anchorAdoptable(0.5, 2, 5),
                       "守卫：小数 prompt_tokens 合法（usage 是浮点域）");
}

// ---- shutdown ack：JSON 形态与回执文案（lcc :915-917 逐字）----
void testShutdownAck()
{
    const QJsonObject ack = TeammateRules::shutdownAck(QStringLiteral("rid-9"));
    TestHarness::check(ack.size() == 2, "shutdownAck：恰两键");
    TestHarness::check(ack.value(QStringLiteral("request_id")).toString()
                           == QStringLiteral("rid-9"),
                       "shutdownAck：request_id 回带请求身份");
    TestHarness::check(ack.value(QStringLiteral("approve")).toBool() == true,
                       "shutdownAck：approve=true 字面量");
    TestHarness::check(TeammateRules::shutdownAck(QString())
                           .value(QStringLiteral("request_id"))
                           .toString()
                           .isEmpty(),
                       "shutdownAck：空 rid 无分支照拼空串");
    TestHarness::check(TeammateRules::shutdownAcknowledgedText()
                           == QStringLiteral("Shutdown acknowledged."),
                       "shutdownAcknowledgedText：回执文案逐字");
}

// ---- 信箱类型归一与托盘文案（lcc handle_inbox 逐字）----
void testInboxTray()
{
    TestHarness::check(TeammateRules::inboxTypeName(QString()) == QStringLiteral("message"),
                       "inboxTypeName：空 type 视作 message");
    TestHarness::check(TeammateRules::inboxTypeName(QStringLiteral("message"))
                           == QStringLiteral("message"),
                       "inboxTypeName：message 恒等");
    TestHarness::check(TeammateRules::inboxTypeName(QStringLiteral("plan_request"))
                           == QStringLiteral("plan_request"),
                       "inboxTypeName：已知类型透传");
    TestHarness::check(TeammateRules::inboxTypeName(QStringLiteral("shutdown_request"))
                           == QStringLiteral("shutdown_request"),
                       "inboxTypeName：协议类型透传（归一只动空串）");

    TestHarness::check(TeammateRules::trayFromMessage(QStringLiteral("alice"),
                                                      QStringLiteral("hello"))
                           == QStringLiteral("[Message from alice] hello"),
                       "trayFromMessage：托盘文案逐字");
    TestHarness::check(TeammateRules::trayFromMessage(QString(), QString())
                           == QStringLiteral("[Message from ] "),
                       "trayFromMessage：空入参无分支");
    TestHarness::check(TeammateRules::trayPlanRequired(QStringLiteral("do it"))
                           == QStringLiteral("[Plan required] do it"),
                       "trayPlanRequired：托盘文案逐字");
    // 两族文案前缀互异（防措辞合并漂移）
    TestHarness::check(TeammateRules::trayPlanRequired(QStringLiteral("x"))
                               != TeammateRules::trayFromMessage(QStringLiteral("x"),
                                                                 QStringLiteral("")),
                       "两族托盘文案互异");
}

// ---- OpenAI 消息形态三件：role 字面量 / tool_calls 条件插入 / tool 三键 ----
void testMessageShapes()
{
    const QJsonObject um = TeammateRules::userMessage(QStringLiteral("c"));
    TestHarness::check(um.size() == 2
                           && um.value(QStringLiteral("role")).toString()
                                  == QStringLiteral("user")
                           && um.value(QStringLiteral("content")).toString()
                                  == QStringLiteral("c"),
                       "userMessage：两键 role=user/content（无多余键）");

    QJsonArray calls;
    QJsonObject call;
    call.insert(QStringLiteral("id"), QStringLiteral("call_1"));
    call.insert(QStringLiteral("type"), QStringLiteral("function"));
    QJsonObject fn;
    fn.insert(QStringLiteral("name"), QStringLiteral("bash"));
    fn.insert(QStringLiteral("arguments"), QStringLiteral("{}"));
    call.insert(QStringLiteral("function"), fn);
    calls.append(call);

    const QJsonObject am0 = TeammateRules::assistantMessage(QStringLiteral("text"), QJsonArray());
    TestHarness::check(am0.size() == 2 && !am0.contains(QStringLiteral("tool_calls")),
                       "assistantMessage：无工具不带 tool_calls 键（条件插入）");
    TestHarness::check(am0.value(QStringLiteral("role")).toString()
                           == QStringLiteral("assistant"),
                       "assistantMessage：role 字面量");
    const QJsonObject am1 = TeammateRules::assistantMessage(QStringLiteral("text"), calls);
    TestHarness::check(am1.size() == 3 && am1.value(QStringLiteral("tool_calls")) == calls,
                       "assistantMessage：带工具带 tool_calls 键且值相等");
    TestHarness::check(am1.value(QStringLiteral("content")).toString()
                           == QStringLiteral("text"),
                       "assistantMessage：文本与 tool_calls 并存");

    const QJsonObject tm = TeammateRules::toolResultMessage(QStringLiteral("call_1"),
                                                            QStringLiteral("out"));
    TestHarness::check(tm.size() == 3
                           && tm.value(QStringLiteral("role")).toString()
                                  == QStringLiteral("tool")
                           && tm.value(QStringLiteral("tool_call_id")).toString()
                                  == QStringLiteral("call_1")
                           && tm.value(QStringLiteral("content")).toString()
                                  == QStringLiteral("out"),
                       "toolResultMessage：三键 role=tool/tool_call_id/content");
    TestHarness::check(!tm.contains(QStringLiteral("tool_calls")),
                       "toolResultMessage：不带 tool_calls 键");
    // 三件形态互异（role 字面量分派协议位）
    TestHarness::check(TeammateRules::userMessage(QStringLiteral("x"))
                                   .value(QStringLiteral("role"))
                               != TeammateRules::toolResultMessage(QStringLiteral("i"),
                                                                   QStringLiteral("x"))
                                   .value(QStringLiteral("role")),
                       "三件形态：user 与 tool 的 role 互异");
}

} // namespace

int tst_teamrules()
{
    const int before = TestHarness::failCount();
    testSystemPrompt();
    testTaskCardSections();
    testAnchorExtrapolation();
    testAnchorAdoptable();
    testShutdownAck();
    testInboxTray();
    testMessageShapes();
    return TestHarness::failCount() - before;
}
