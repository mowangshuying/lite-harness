// tst_editcheckpoint.cpp —— 编辑快照判据单源直测（src/EditCheckpoint.h，header-only 零 CMake
// 改动即入 ctest，仿 tst_webrules / tst_memoryrules / TodoState 先例）。
//
// 抽头动机：写前快照的落盘动作长在 AgentLoopFileTools.cpp（include AgentLoop.h，进不了
// QtCore-only 测试目标），而三条承重判据——路径→快照键映射、台账行的渲染/解析、按文件裁剪
// 最旧快照——全是纯函数。
//
// 为什么必须测：
//  · keyForPath 的大小写不敏感是「同一个文件的两条恢复点必须落同一个键」的唯一保障——
//    Windows 路径大小写不敏感，漂移的后果是 restore 只认一半恢复点，且全程无报错；
//  · snapshotFileName 的 seq 零填充保证字典序 == 写入序，不填充则 "k.10" < "k.9"，
//    裁剪会删掉最新的那条、留下最旧的（恢复点被反向淘汰）；
//  · pruneLedger 的「只删正文、不删台账行」是追加式台账的纪律（删行=重写整文件），
//    坏行不参与计数是脏台账降级为空表的前提。
//
// 零夹具恒跑：落盘归消费点（AgentLoopFileTools.cpp），本套件不碰盘。

#include "TestHarness.h"

#include "EditCheckpoint.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace {

using TestHarness::check;

// 造一条台账行（走生产渲染口，不手写 JSON——测的是真实产物）
QString line(const QString &path, const QString &file)
{
    return EditCheckpoint::renderLedgerLine(path, file, 10);
}

} // namespace

int tst_editcheckpoint()
{
    const int before = TestHarness::failCount();

    // ---- ① 路径→键：大小写不敏感、确定性、SHA1 长度 ----
    check(EditCheckpoint::keyForPath(QStringLiteral("D:/Work/A.cpp"))
              == EditCheckpoint::keyForPath(QStringLiteral("d:/work/a.cpp")),
          "key: same file under different case maps to the same key");
    check(EditCheckpoint::keyForPath(QStringLiteral("D:/Work/A.cpp"))
              != EditCheckpoint::keyForPath(QStringLiteral("D:/Work/B.cpp")),
          "key: different files map to different keys");
    check(EditCheckpoint::keyForPath(QStringLiteral("D:/Work/A.cpp"))
              == EditCheckpoint::keyForPath(QStringLiteral("D:/Work/A.cpp")),
          "key: deterministic across calls");
    check(EditCheckpoint::keyForPath(QStringLiteral("D:/Work/A.cpp")).size() == 40,
          "key: sha1 hex is 40 chars (fixed-length file names)");

    // ---- ② 快照文件名：seq 零填充 4 位，字典序 == 写入序 ----
    check(EditCheckpoint::snapshotFileName(QStringLiteral("k"), 1)
              == QStringLiteral("k.0001.orig"),
          "name: seq zero-padded to 4 digits");
    check(EditCheckpoint::snapshotFileName(QStringLiteral("k"), 9)
              .compare(EditCheckpoint::snapshotFileName(QStringLiteral("k"), 10)) < 0,
          "name: lexicographic order equals write order (9 before 10)");

    // ---- ③ 台账行渲染/解析往返 ----
    const QString rendered = EditCheckpoint::renderLedgerLine(QStringLiteral("D:/a.cpp"),
                                                              QStringLiteral("k.0001.orig"), 123);
    bool ok = false;
    const QJsonObject o = EditCheckpoint::parseLedgerLine(rendered, &ok);
    check(ok, "ledger: rendered line parses back");
    check(o.value(QStringLiteral("p")).toString() == QStringLiteral("D:/a.cpp"),
          "ledger: path round-trips");
    check(o.value(QStringLiteral("f")).toString() == QStringLiteral("k.0001.orig"),
          "ledger: file name round-trips");
    check(o.value(QStringLiteral("n")).toInt() == 123, "ledger: byte count round-trips");

    // ---- ④ 坏行降级：非 JSON / 非对象整行丢弃、ok=false（脏台账降级为空表）----
    bool bad = true;
    const QJsonObject badObj = EditCheckpoint::parseLedgerLine(QStringLiteral("not json"), &bad);
    check(!bad && badObj.isEmpty(), "ledger: malformed line drops with ok=false and empty object");
    bool arr = true;
    const QJsonObject arrObj = EditCheckpoint::parseLedgerLine(QStringLiteral("[1,2]"), &arr);
    check(!arr && arrObj.isEmpty(), "ledger: top-level array is not a ledger line");

    // ---- ⑤ latestSnapshot：取该文件最后一条；别家文件与坏行都不参与 ----
    const QStringList ledger = {
        line(QStringLiteral("D:/a.cpp"), QStringLiteral("a.0001.orig")),
        line(QStringLiteral("D:/b.cpp"), QStringLiteral("b.0001.orig")),
        QStringLiteral("garbage"),
        line(QStringLiteral("D:/a.cpp"), QStringLiteral("a.0002.orig")),
    };
    check(EditCheckpoint::latestSnapshot(ledger, QStringLiteral("D:/a.cpp"))
              == QStringLiteral("a.0002.orig"),
          "latest: last matching line wins, dirty line skipped");
    check(EditCheckpoint::latestSnapshot(ledger, QStringLiteral("D:/b.cpp"))
              == QStringLiteral("b.0001.orig"),
          "latest: other files' lines do not interfere");
    check(EditCheckpoint::latestSnapshot(ledger, QStringLiteral("D:/c.cpp")).isEmpty(),
          "latest: no snapshot for an unrecorded path returns empty");
    check(EditCheckpoint::latestSnapshot(QStringList{}, QStringLiteral("D:/a.cpp")).isEmpty(),
          "latest: empty ledger returns empty");

    // ---- ⑥ pruneLedger：同文件保最近 N 条，返回应删的最旧正文 ----
    QStringList many;
    for (int i = 1; i <= 5; ++i)
        many.append(line(QStringLiteral("D:/a.cpp"),
                         EditCheckpoint::snapshotFileName(QStringLiteral("k"), i)));
    const QStringList doomed = EditCheckpoint::pruneLedger(many, 3, QStringLiteral("D:/a.cpp"));
    check(doomed == QStringList{QStringLiteral("k.0001.orig"), QStringLiteral("k.0002.orig")},
          "prune: oldest beyond the cap are doomed, newest kept");
    check(EditCheckpoint::pruneLedger(many, 5, QStringLiteral("D:/a.cpp")).isEmpty(),
          "prune: at the cap nothing is doomed");
    check(EditCheckpoint::pruneLedger(many, 10, QStringLiteral("D:/a.cpp")).isEmpty(),
          "prune: under the cap nothing is doomed");

    // 别家文件的条目不占本文件额度（否则一个文件写多了会把别的恢复点裁掉）
    QStringList mixed = many;
    for (int i = 1; i <= 4; ++i)
        mixed.append(line(QStringLiteral("D:/b.cpp"),
                         EditCheckpoint::snapshotFileName(QStringLiteral("m"), i)));
    check(EditCheckpoint::pruneLedger(mixed, 3, QStringLiteral("D:/b.cpp"))
              == QStringList{QStringLiteral("m.0001.orig")},
          "prune: per-file quota, other files do not consume it (4 recorded, keep 3, doom 1)");

    // 坏行不参与计数（脏台账不得把恢复点裁掉）
    QStringList dirty = many;
    dirty.insert(0, QStringLiteral("garbage"));
    check(EditCheckpoint::pruneLedger(dirty, 5, QStringLiteral("D:/a.cpp")).isEmpty(),
          "prune: dirty lines do not count toward the quota");

    return TestHarness::failCount() - before;
}
