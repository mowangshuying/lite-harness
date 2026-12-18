// tst_mcpprotocol.cpp —— MCP stdio 传输层判据单源直测（src/McpProtocol.h，header-only 零 CMake
// 改动即入 ctest，仿 tst_webrules / tst_grep / GrepSearch 先例）。
//
// 抽头动机：McpManager 的连接态长在 McpManager.cpp（QProcess 信号 + QTimer + 回调），形态上进
// 不了纯函数直测；而 MCP 的全部承重面——帧构造、换行分帧、响应配对、tools/list 解析、
// tools/call 取文、错误帧判定——都是纯函数。
//
// 为什么必须测：
//  · 分帧按 '\n' 切、尾段留缓冲：按字节数猜边界会把一条消息劈成两条解析，表现为
//    「工具清单少几个」且全程无报错；
//  · frameId 只认 double：认字符串 id 会让 server 自报的 id 成为配对键，与我们的整型 id
//    永不相交，悬挂请求永不收口 → tool_use 无配对 tool_result → 下一请求 400；
//  · toolCallText 的 isError 前缀是 isToolFailure 的判据，缺它把一次失败的工具调用洗成
//    「工具返回了空结果」，模型据此判定功能正常。
//
// 零夹具恒跑：不发任何真实进程、不发任何网络请求，判据全为纯函数。

#include "TestHarness.h"

#include "McpProtocol.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace {

using TestHarness::check;

// 从帧文本解回对象（走生产解析口，不手写 JSON 字面量）
QJsonObject obj(const QString &frame)
{
    bool ok = false;
    return McpProtocol::parseFrame(frame, &ok);
}

} // namespace

int tst_mcpprotocol()
{
    const int before = TestHarness::failCount();

    // ---- ① 请求帧：jsonrpc/id/method/params 四键 + 结尾换行 ----
    const QByteArray req = McpProtocol::requestFrame(7, QStringLiteral("tools/list"), QJsonObject());
    const QJsonObject reqObj = obj(QString::fromUtf8(req));
    check(reqObj.value(QStringLiteral("jsonrpc")).toString() == QStringLiteral("2.0"),
          "frame: request carries jsonrpc 2.0");
    check(reqObj.value(QStringLiteral("id")).toInt() == 7, "frame: request carries the id");
    check(reqObj.value(QStringLiteral("method")).toString() == QStringLiteral("tools/list"),
          "frame: request carries the method");
    check(reqObj.contains(QStringLiteral("params")), "frame: request carries params");
    check(req.endsWith('\n'), "frame: request ends with a newline (framing is part of the wire)");

    // 通知帧**不带 id**（带 id 就是请求，server 会回一条响应，多一条无人配对的悬挂）
    const QByteArray note = McpProtocol::notificationFrame(QStringLiteral("notifications/initialized"),
                                                           QJsonObject());
    const QJsonObject noteObj = obj(QString::fromUtf8(note));
    check(!noteObj.contains(QStringLiteral("id")), "frame: notification carries no id");
    check(noteObj.value(QStringLiteral("method")).toString() == QStringLiteral("notifications/initialized"),
          "frame: notification carries the method");
    check(note.endsWith('\n'), "frame: notification ends with a newline");

    // ---- ② initialize 参数：协议版本串 + clientInfo + capabilities ----
    const QJsonObject init = McpProtocol::initializeParams(QStringLiteral("lite-harness"), QStringLiteral("1.0"));
    check(init.value(QStringLiteral("protocolVersion")).toString() == QStringLiteral("2024-11-05"),
          "initialize: protocol version string verbatim");
    check(init.value(QStringLiteral("clientInfo")).toObject().value(QStringLiteral("name")).toString()
              == QStringLiteral("lite-harness"),
          "initialize: clientInfo.name verbatim");
    check(init.contains(QStringLiteral("capabilities")), "initialize: capabilities present");

    // ---- ③ 分帧：只消费完整帧，尾段交回缓冲区 ----
    QByteArray rest;
    const QByteArray stream = QByteArray("{\"id\":1}\n{\"id\":2}\n{\"id\":3");
    const QStringList frames = McpProtocol::completeFrames(stream, &rest);
    check(frames.size() == 2, "framing: only complete lines are consumed");
    check(rest == QByteArray("{\"id\":3"), "framing: incomplete tail returned to the buffer");
    check(frames.at(0).contains(QStringLiteral("1")), "framing: first frame kept in order");

    // 无换行的整段（一条都不可消费）——原样交回，不得解析
    QByteArray rest2;
    check(McpProtocol::completeFrames(QByteArray("{\"id\":9"), &rest2).isEmpty()
              && rest2 == QByteArray("{\"id\":9"),
          "framing: a lone partial line yields no frames");

    // 空行不是消息（server 常往 stdout 打空行）
    QByteArray rest3;
    const QStringList f3 = McpProtocol::completeFrames(QByteArray("\n\n{\"id\":5}\n"), &rest3);
    check(f3.size() == 1, "framing: blank lines are dropped, not parsed as messages");
    check(rest3.isEmpty(), "framing: trailing newline leaves nothing buffered");

    // ---- ④ 解析与配对 ----
    check(!obj(QStringLiteral("not json")).isEmpty() == false, "parse: malformed frame gives empty object");
    bool bad = true;
    McpProtocol::parseFrame(QStringLiteral("not json"), &bad);
    check(!bad, "parse: malformed frame sets ok=false");
    check(McpProtocol::frameId(obj(QStringLiteral("{\"id\":42}"))) == 42, "id: numeric id pairs");
    check(McpProtocol::frameId(obj(QStringLiteral("{\"id\":\"42\"}"))) == -1,
          "id: string id is NOT a pairing key (never intersects our integer ids)");
    check(McpProtocol::frameId(obj(QStringLiteral("{\"method\":\"notifications/cancelled\"}"))) == -1,
          "id: notification has no id and is ignored for pairing");

    // ---- ⑤ 错误帧 → 可判定文本（B1 前缀）----
    const QString err = McpProtocol::errorText(obj(QStringLiteral("{\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}")));
    check(err.startsWith(QStringLiteral("Error: ")), "error: carries the isToolFailure prefix");
    check(err.contains(QStringLiteral("Method not found")), "error: carries the server message");
    check(err.contains(QStringLiteral("-32601")), "error: carries the code");
    check(McpProtocol::errorText(obj(QStringLiteral("{\"result\":{\"ok\":1}}"))).isEmpty(),
          "error: a success frame is not an error");

    // ---- ⑥ tools/list 解析 ----
    // 入参层级是 **result 对象**（生产路径 handleFrame 传 `obj.value("result")`），不是整帧。
    // 传整帧会让 tools 数组查不到、解析出 0 条——本套件此前就踩了这条，而紧随其后的
    // `found.at(0)` 越界索引在 release 下直接段错误（本批首次 ctest 崩掉的根因，
    // 取证见台账）。故先取 result，且所有索引一律走空表护栏。
    const QJsonObject listResult = obj(QStringLiteral(
        "{\"result\":{\"tools\":[{\"name\":\"search\",\"description\":\"d\",\"inputSchema\":{\"type\":\"object\"}},"
        "{\"name\":\"\",\"description\":\"x\"}]}}")).value(QStringLiteral("result")).toObject();
    const QList<McpProtocol::DiscoveredTool> found = McpProtocol::toolsFromListResult(listResult);
    check(found.size() == 1, "tools/list: unnamed tool dropped, not registered");
    // 越界索引是 UB：空清单时取空串，让断言如实报「解析出 0 条」而不是把进程弄崩
    const QString firstName = found.isEmpty() ? QString() : found.at(0).rawName;
    const QString firstDesc = found.isEmpty() ? QString() : found.at(0).description;
    const QString firstType = found.isEmpty()
        ? QString()
        : found.at(0).parameters.value(QStringLiteral("type")).toString();
    check(firstName == QStringLiteral("search"), "tools/list: raw name preserved (policy key uses it)");
    check(firstDesc == QStringLiteral("d"), "tools/list: description carried");
    check(firstType == QStringLiteral("object"), "tools/list: inputSchema carried");
    check(McpProtocol::toolsFromListResult(QJsonObject()).isEmpty(),
          "tools/list: empty result yields no tools");

    // ---- ⑦ tools/call 取文：isError 前缀是承重判据 ----
    // 同样传 **result 对象**（不是整帧），与生产路径同层级。
    const QJsonObject okResult = obj(QStringLiteral(
        "{\"content\":[{\"type\":\"text\",\"text\":\"alpha\"},{\"type\":\"text\",\"text\":\"beta\"}]}"));
    const QString text = McpProtocol::toolCallText(okResult);
    check(text == QStringLiteral("alpha\nbeta"), "toolCall: text parts joined in order");
    check(!text.startsWith(QStringLiteral("Error:")), "toolCall: a success result carries no error prefix");

    const QJsonObject errResult = obj(QStringLiteral(
        "{\"isError\":true,\"content\":[{\"type\":\"text\",\"text\":\"boom\"}]}"));
    check(McpProtocol::toolCallText(errResult) == QStringLiteral("Error: boom"),
          "toolCall: isError gets the failure prefix (missing it launders a failure into an empty result)");

    const QJsonObject emptyErr = obj(QStringLiteral("{\"isError\":true}"));
    check(McpProtocol::toolCallText(emptyErr).startsWith(QStringLiteral("Error: ")),
          "toolCall: isError with no content still fails visibly");

    const QJsonObject emptyOk = obj(QStringLiteral("{\"content\":[]}"));
    check(McpProtocol::toolCallText(emptyOk) == QStringLiteral("(no output)"),
          "toolCall: empty success says (no output), not an empty string");

    // 非 text 项（image/resource）不参与拼接——拼进去会把二进制引用当正文交给模型
    const QJsonObject mixed = obj(QStringLiteral(
        "{\"content\":[{\"type\":\"image\",\"data\":\"x\"},{\"type\":\"text\",\"text\":\"t\"}]}"));
    check(McpProtocol::toolCallText(mixed) == QStringLiteral("t"),
          "toolCall: non-text content parts are not concatenated");

    return TestHarness::failCount() - before;
}
