// 侧栏/下拉模型显示判据守卫（侧栏单点收口批）。
//
// 守什么：SidebarModelSource.h::findModelOptionIndex 的判据链——空 model → -1、精确
// ref 命中、legacy 裸名走 routeRef **providers 表序**兜底（非规范 id 反推裸名形态）、
// route 查无退回 refs 裸名首条、全落空 → -1；外加「侧栏与下拉同源」的接线断言
// （读源码，沿 tst_agentsize 先例，LITE_REPO_ROOT 编译期注入）。
//
// 为什么值得守：用户实报「打开程序后侧栏模型名与下拉不一致」——宿主把
// m_agentLoop->model() 的原始裸名喂给侧栏，而下拉 setCurrentModel 兜底选了另一条，
// 两处各走各的。分叉根因是「兜底到哪一条」只活在 ChatMsgEdit.cpp 文件内 static 里，
// 宿主侧无法复用。本套件把升格后的单源判据钉死，接线断言防「薄壳被改回副本」。
//
// 不守什么（诚实边界）：setCurrentModel→currentModel 的 UI 时序（Qt Widgets 行为，
// 测试目标只链 Qt6::Core 进不了 ctest）；dropdownLabelForRef/modelDisplayFor 的显示串
// 判据由 tst_providerspec 守，不重复。

#include "TestHarness.h"
#include "SidebarModelSource.h"

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QStringList>

#ifndef LITE_REPO_ROOT
#define LITE_REPO_ROOT ""
#endif

namespace {

using TestHarness::check;

ProviderSpec::Provider makeProvider(const QString &id, const QString &name,
                                    const QStringList &models)
{
    ProviderSpec::Provider p;
    p.id = id;
    p.name = name;
    p.baseUrl = QStringLiteral("https://example.com/v1");
    p.token = QStringLiteral("sk-test");
    p.models = models;
    return p;
}

// 读仓库源文件（接线断言用）：与 tst_agentsize 同形态，取不到返回 false 走诚实 skip
bool readSource(const QString &relPath, QString *out)
{
    const QString root = QString::fromUtf8(LITE_REPO_ROOT);
    if (root.isEmpty())
        return false;
    QFile f(root + QLatin1Char('/') + relPath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray raw = f.readAll();
    if (raw.isEmpty())
        return false;
    *out = QString::fromUtf8(raw);
    return true;
}

int countOccurrences(const QString &haystack, const QString &needle)
{
    int n = 0;
    int at = haystack.indexOf(needle);
    while (at >= 0) {
        ++n;
        at = haystack.indexOf(needle, at + needle.size());
    }
    return n;
}

} // namespace

int tst_sidebarmodel()
{
    // ---- ① 基础形态：空值与精确命中 ----
    const QList<ProviderSpec::Provider> providersAlpha = {
        makeProvider(QStringLiteral("p-1a2b3c4d"), QStringLiteral("Alpha"),
                     {QStringLiteral("m1"), QStringLiteral("m2")}),
    };
    const QStringList refsAlpha = {QStringLiteral("p-1a2b3c4d/m1"),
                                   QStringLiteral("p-1a2b3c4d/m2")};
    check(SidebarModel::findModelOptionIndex(refsAlpha, providersAlpha, QString()) == -1,
          "sidebarmodel: empty model -> -1");
    check(SidebarModel::findModelOptionIndex(QStringList(), providersAlpha,
                                            QStringLiteral("m1")) == -1,
          "sidebarmodel: empty refs -> -1");
    check(SidebarModel::findModelOptionIndex(refsAlpha, providersAlpha, refsAlpha.at(0)) == 0,
          "sidebarmodel: exact ref hit first");
    check(SidebarModel::findModelOptionIndex(refsAlpha, providersAlpha, refsAlpha.at(1)) == 1,
          "sidebarmodel: exact ref hit last");

    // ---- ② legacy 裸名 → routeRef 命中规范家 → 反推 ref ----
    check(SidebarModel::findModelOptionIndex(refsAlpha, providersAlpha,
                                             QStringLiteral("m2")) == 1,
          "sidebarmodel: bare name fallback -> conforming ref");

    // ---- ③ 同名模型挂两家：兜底按 providers 表序，不是排序首条 ----
    // 核心回归判据（防「下拉显示选中甲家、请求实际打到乙家」）：表序 [Zed, Alpha]
    // 都有 shared；refs 按 display 排过序 → "Alpha/shared" 在前、"Zed/shared" 在后。
    // 正确判据取表序首中 Zed → 反推下标 1；若误取排序首条会命中 0。
    const QList<ProviderSpec::Provider> providersTwo = {
        makeProvider(QStringLiteral("p-1a2b3c4d"), QStringLiteral("Zed"),
                     {QStringLiteral("shared")}),
        makeProvider(QStringLiteral("p-2b2b3c4d"), QStringLiteral("Alpha"),
                     {QStringLiteral("shared")}),
    };
    const QStringList refsTwo = {QStringLiteral("p-2b2b3c4d/shared"),
                                 QStringLiteral("p-1a2b3c4d/shared")};
    check(SidebarModel::findModelOptionIndex(refsTwo, providersTwo,
                                             QStringLiteral("shared")) == 1,
          "sidebarmodel: same-name two providers -> table order, not sorted-first");

    // ---- ④ 非规范 id（旧三键合成行 id="legacy"）→ want 反推为裸名形态 ----
    // allModelRefs 对非规范 id 给裸名，兜底反推必须同口径，否则「拼得出、解不回」。
    const QList<ProviderSpec::Provider> providersLegacy = {
        makeProvider(QStringLiteral("legacy"), QStringLiteral("Legacy"),
                     {QStringLiteral("m1")}),
    };
    const QStringList refsLegacy = {QStringLiteral("m1")};
    check(SidebarModel::findModelOptionIndex(refsLegacy, providersLegacy,
                                             QStringLiteral("p-deadbeef/m1")) == 0,
          "sidebarmodel: non-conforming id -> want is bare form");

    // ---- ⑤ route 查无 → refs 裸名首条兜底；全落空 → -1 ----
    const QStringList refsOrphan = {QStringLiteral("p-1a2b3c4d/m1"),
                                    QStringLiteral("orphan")};
    check(SidebarModel::findModelOptionIndex(refsOrphan, providersAlpha,
                                             QStringLiteral("p-deadbeef/orphan")) == 1,
          "sidebarmodel: route miss -> bare-name first entry");
    check(SidebarModel::findModelOptionIndex(refsOrphan, providersAlpha,
                                             QStringLiteral("p-deadbeef/ghost")) == -1,
          "sidebarmodel: all miss -> -1");

    // ---- ⑥ 死 ref（providerId 已删）→ 回落表序命中家的 ref（与路由同家） ----
    const QList<ProviderSpec::Provider> providersBeta = {
        makeProvider(QStringLiteral("p-2b2b3c4d"), QStringLiteral("Beta"),
                     {QStringLiteral("shared")}),
    };
    const QStringList refsBeta = {QStringLiteral("p-2b2b3c4d/shared")};
    check(SidebarModel::findModelOptionIndex(refsBeta, providersBeta,
                                             QStringLiteral("p-1a2b3c4d/shared")) == 0,
          "sidebarmodel: dead providerId ref -> live provider ref");

    // ---- ⑦ 接线断言（读源码）：薄壳只转发、侧栏喂值单点 ----
    QString editSrc;
    QString pageSrc;
    QString pageHdr;
    if (!readSource(QStringLiteral("src/ChatMsgEdit.cpp"), &editSrc)
        || !readSource(QStringLiteral("src/ChatSessionPage.cpp"), &pageSrc)
        || !readSource(QStringLiteral("src/ChatSessionPage.h"), &pageHdr)) {
        TestHarness::skip("sidebarmodel: SKIP (repo sources not reachable via LITE_REPO_ROOT)\n");
        return 0;
    }
    check(editSrc.contains(QLatin1String("#include \"SidebarModelSource.h\"")),
          "sidebarmodel: ChatMsgEdit includes the pure header");
    check(editSrc.contains(QLatin1String(
              "return SidebarModel::findModelOptionIndex(refs, providers, model);")),
          "sidebarmodel: findOptionIndex delegates to the kernel");
    // 判据内核不得在消费点复制第二份（副本即分叉种子）
    check(!editSrc.contains(QLatin1String("ProviderSpec::isProviderIdConforming")),
          "sidebarmodel: kernel not duplicated in ChatMsgEdit");
    check(pageHdr.contains(QLatin1String("void syncSidebarModel();")),
          "sidebarmodel: ChatSessionPage declares the helper");
    check(pageSrc.contains(QLatin1String("void ChatSessionPage::syncSidebarModel()")),
          "sidebarmodel: ChatSessionPage implements the helper");
    // 全文件 setSessionMeta 调用点唯一 = helper 内部（六处消费点全走单点）
    check(countOccurrences(pageSrc, QStringLiteral("setSessionMeta(")) == 1,
          "sidebarmodel: setSessionMeta call site is single");
    // 原始值喂侧栏的旧形态必须绝迹
    check(!pageSrc.contains(QLatin1String("setSessionMeta(m_sessionTitle, m_agentLoop")),
          "sidebarmodel: no raw backend-model feeding");

    return 0;
}
