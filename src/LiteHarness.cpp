#include "LiteHarness.h"
#include "AppIcon.h" // 程序图标 SVG 单源按需渲染
#include "LiteLog.h"
#include <FramelessHelper/Core/framelessmanager.h>
#include <FramelessHelper/Widgets/framelesswidgetshelper.h>
#include <FramelessHelper/Widgets/standardsystembutton.h>
#include <FramelessHelper/Widgets/standardtitlebar.h>
#include <FluThemeButton.h>
#include <QIcon>
#include "NewChatPage.h"
#include "ChatSessionPage.h"
#include "ContributionHeatmap.h" // 活动缓存截断窗口单源（gridStart），不在宿主侧重写 371
#include "SettingsPage.h"
#include <FluVNavigationSettingsItem.h>
#include <FluVNavigationIconTextItem.h>
#include <FluIconUtils.h>      // 导航子项运行态徽标的字形取用（applyNavBadge）
#include <FluThemeUtils.h>     // 徽标需按当前主题取图标；主题切换后重放（refreshNavBadges）
#include <FluIndicatorRoundMenu.h>
#include <FluAction.h>
#include <FluMessageBox.h>
#include <FluPushButton.h>    // 退出确认取「取消」键钉默认键（closeEvent 用，勿删）
#include "NavItem.h"          // NavItem / NavKey（本文件导航装配段依赖，勿删）
#include "LayoutConstants.h"  // LayoutConst::kWindowMinWidth/Height（P0-2 最小窗尺寸）
#include "AppSettings.h"      // P1-11 窗口几何持久化读写单点
#include "UiScale.h"          // P1-11 几何串 base64 编解码 + 键名单源
#include <QUuid>
#include "QOpenAi.h"
#include "SessionStore.h"
#include "LitePaths.h"    // 存储根单源：会话索引落点 + 旧 index.json 迁移源
#include <QDir>
#include <QFileInfo>
#include <QVector>
#include <QDateTime>
#include <QEvent>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QColor>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QCloseEvent>
#include "InputDialog.h"
#include "ThemeAware.h"
#include <FluScrollBar.h>        // 导航列内浮动滚动条（底色对齐追加块的目标控件）
#include "StyleSheetUtils.h"     // getStyleSheetDir/getQssByFileName：按 dir/theme/文件名 读追加块原文
#include "ThemeColors.h"         // noqss 对齐批：窗口底色单源（pageBg）
#include <QTimer>   // singleShot(0) 延一拍执行磁盘数据目录递归删除
#include <QDebug>   // qWarning：目录删除失败仅告警容忍（外部编辑器占用等）
#include <algorithm> // std::stable_sort（Qt6 已移除 qStableSort）

FRAMELESSHELPER_USE_NAMESPACE

namespace
{
// 幂等地把 QSS 片段追加进控件「自身样式表」尾部：先按标记截去上一次的同款片段再追加，
// 保证我方规则恒为全表最末（同表 + 同特异性 + 后序 ⇒ 对 FluentUI 原生规则必胜），
// 且主题切换重放不会让样式表无限增长。marker 必须出现在 chunk 首行。
void appendOwnSheetOverride(QWidget *w, const char *marker, const QString &chunk)
{
    QString cur = w->styleSheet();
    const int idx = cur.indexOf(QLatin1String(marker));
    if (idx >= 0)
        cur.truncate(idx);
    w->setStyleSheet(cur + chunk);
}
} // namespace

LiteHarness::LiteHarness(QWidget *parent) : FluFrameLessWidget(parent)
{
    QOpenAi::initFromSettings();
    initUi();
    initNavView();
    setupConnections();
    // 导航骨架就绪后、事件循环前恢复历史会话（不切换当前页，仍停留在 NewChatPage）
    restoreSessions();
    // 会话活动账本一次性扫描（新会话页热力图数据源）：早于首帧 show，页面切到 NewChatPage
    // 时缓存已就位。此后靠 activitySessionChanged 增量刷新。
    scanActivityLedgers();
    // 窗口尺寸/位置恢复（P1-11）：须在 show 之前——App.cpp 的 liteharness.show() 在
    // 本构造函数返回之后，故这里就是最后一个合法时机点。
    restoreWindowGeometry();
}

void LiteHarness::initUi()
{
    setWindowTitle("lite-harness");
    setWindowIcon(AppIcon::icon());

    // 最小窗口尺寸落地（P0-2）：LayoutConst::kWindowMinWidth/Height 自评审 A1 起就定义在
    // 常量头里，但从未被任何地方引用——固定宽开销（导航 225 + 侧栏 225 + 间隙 12 + 页面
    // 边距 70 = 532px）叠加后，窗口一窄消息列就被钳到 0，表现为「白屏」假象。
    // 这里补上唯一缺失的一环；常量本身仍是单源，改窄/改宽只动 LayoutConstants.h。
    setMinimumSize(LayoutConst::kWindowMinWidth, LayoutConst::kWindowMinHeight);

    m_titleBar->chromePalette()->setTitleBarActiveBackgroundColor(Qt::transparent);
    m_titleBar->chromePalette()->setTitleBarInactiveBackgroundColor(Qt::transparent);
    m_titleBar->chromePalette()->setTitleBarActiveForegroundColor(Qt::black);
    m_titleBar->chromePalette()->setTitleBarInactiveForegroundColor(Qt::black);
    m_titleBar->setFixedHeight(32);

    // 主题按钮挂载点：titlebar 固定三层布局 QHBoxLayout(顶) → 槽位1 QVBoxLayout(居中列) →
    // 槽位0 QHBoxLayout(系统按钮行)（见 standardtitlebar.cpp 构造）。原 C 风格强转+硬索引在
    // 上游结构变动时会空指针解引用/踩内存；改 qobject_cast 逐级判空，失配时 qWarning 跳过插入
    // （不崩不回归），结构正常时视觉结果与原代码一致
    auto *titleBarLayout = m_titleBar ? qobject_cast<QHBoxLayout *>(m_titleBar->layout()) : nullptr;
    auto *centerSlot = titleBarLayout ? titleBarLayout->itemAt(1) : nullptr;
    auto *centerLayout = centerSlot ? qobject_cast<QVBoxLayout *>(centerSlot->layout()) : nullptr;
    auto *buttonSlot = centerLayout ? centerLayout->itemAt(0) : nullptr;
    auto *buttonLayout = buttonSlot ? qobject_cast<QHBoxLayout *>(buttonSlot->layout()) : nullptr;
    FluThemeButton *themeButton = nullptr;
    if (buttonLayout)
    {
        themeButton = new FluThemeButton;
        // 无障碍（P1-B）：纯图标钮，读屏器只能靠名称/描述（FluentUI 未设可访问名）
        themeButton->setAccessibleName(tr("切换主题"));
        buttonLayout->insertWidget(0, themeButton);
    }
    else
    {
        LOG_WARN << "LiteHarness: unexpected titlebar layout structure, theme button not inserted";
    }

    m_navView = new FluVNavigationView;
    m_sLayout = new FluStackedLayout;
    m_contentLayout->addWidget(m_navView);
    m_contentLayout->addLayout(m_sLayout);

    // initNavView();
    if (themeButton)
        FramelessWidgetsHelper::get(this)->setHitTestVisible(themeButton);
}

void LiteHarness::initNavView()
{
    // 搜索项按用户裁决关闭（s17.1）。本处历史上反复过，机制记清以免再踩：
    // FluentUI 的导航搜索不是过滤器而是 jump box——FluVNavigationView 拿输入文本对每个
    // 子项 label 做**全等**比对，命中才 onItemClickedDirect + emit searchKeyChanged。
    // 故「可用」需三件套齐备：本体可见 + refreshSearchKeys 喂候选 + setupConnections 接
    // searchKeyChanged 切页，三者缺一即是个点不到的死输入框（a78722d 的 P0-5 曾据此把
    // 三件一起接回）。本次按相反方向同样三件一起撤——只藏本体而留候选重建与切页接线，
    // 等于每次增删改会话都白跑一遍全等候选表。
    // 隐藏走 hideSearchItem() 而非删控件：expandView/collapseView 对 Search 类型只
    // setFixedWidth + hideSearchButton（框内按钮，非本体），全程不 show() 本体，故折叠
    // 导航不会把它打回可见；唯一能复活它的 setOnlyCollapseView(false) 本仓从未调用。
    m_navView->hideSearchItem();

    // i18n 第八轮：导航三项改为中文源 + tr()，存成员指针供 LanguageChange 重译
    m_newChatItem = m_navView->insertIconTextItem(FluAwesomeType::Pencil, tr("新建对话"), NavKey::NewChatPage);
    m_newChatPage = new NewChatPage;
    m_sLayout->addWidget(NavKey::NewChatPage, m_newChatPage);

    // Sessions 分组改用 NavItem（FluVNavigationIconTextItem 最小派生）：额外具备 removeChildItem，
    // 供会话删除时摘除对应导航子项。构造参数与 insertIconTextItem(3 参) 内部所建者一致（itemType=IconText），
    // 仍经 addItemToMidLayout 注册进导航（setParentView + 布局成员），getItemByKey(NavKey::SessionsGroup) 照常命中。
    m_sessionsItem = new NavItem(FluAwesomeType::List, tr("会话"), NavKey::SessionsGroup);
    m_navView->addItemToMidLayout(m_sessionsItem);

    m_settingsItem = new FluVNavigationSettingsItem(FluAwesomeType::Settings, tr("设置"), this);
    m_settingsItem->setKey(NavKey::SettingsPage);
    m_navView->addItemToBottomLayout(m_settingsItem);

    auto settingsPage = new SettingsPage;
    m_sLayout->addWidget(NavKey::SettingsPage, settingsPage);

    // setViewWidth 仅对已存在的 item 生效，须在全部 item 插入后调用，否则新增项停留在构造默认宽度 180
    // 与 LayoutConst::kWindowMinWidth 的推导式同源（P2-D1）：改这里必须同时看得见那条算式
    m_navView->setViewWidth(LayoutConst::kNavWidth);

    /// clicked
    // emit m_navView->keyChanged(NavKey::NewChatPage);
    m_newChatItem->itemClicked();
}

void LiteHarness::setupConnections()
{
    /// navView;
    connect(m_navView, &FluVNavigationView::keyChanged, this, [=](QString key) {
        m_sLayout->setCurrentWidget(key);
    });
    // 搜索命中切页接线已随搜索项一并撤除（s17.1，见 initNavView 的三件套注释）：
    // FluVNavigationView::searchKeyChanged 只由搜索框的 currentTextChanged 全等命中发出，
    // 本体 hide 后该信号恒不发射，留着接线即是一段永不执行的死 lambda。

    /// new chat;
    connect(m_newChatPage, &NewChatPage::newChatRequested, this, &LiteHarness::createSession);

    /// theme;
    // FluFrameLessWidget 派生自 FramelessWidget（非 FluWidget），无主题自动联动：
    // 这里的显式 connect 是主题切换的唯一通路，必须保留；首刷 onThemeChanged() 保证
    // 启动即按当前主题着色标题栏（initUi 里的黑色前景是主题盲初值）。
    // 标题栏着色非 QSS 可表达（chromePalette API），保留在本槽；窗口 QSS 样板收敛到 ThemeAware::bind
    onThemeChanged();
    connect(FluThemeUtils::getUtils(), &FluThemeUtils::themeChanged, this, [this](FluTheme) { onThemeChanged(); });
    // noqss 对齐批：LiteHarness.qss 退役——窗口本体底色（= 内容页基准）经 palette 承担；
    // 原 dark/aod 的 #titleBar color:white 与 onThemeChanged 里 chromePalette 前景色
    //（light=black/dark=white）重复，安全退役。导航底色对齐追加块（窗口级 QSS 压不过
    // FluentUI 控件自身表，见 applyNavAlignOverrides 注释）保留，时序双保险：
    //  - followTheme 首刷 refresh 时同步执行一次——此刻各控件构造期自加载的自身表已就位，直接追加，首帧即正确底色；
    //  - 每次 themeChanged 再排一个 singleShot(0)——FluThemeUtils::setTheme 把「emit themeChanged +
    //    flush」打包在同一个 queued lambda 里，本回调在该 lambda 执行中排队，必然落在 flush 之后
    //    重放追加，抵消代理重写、且晚于 nav/滚动条各自的连接（构造更早）。
    QPalette windowPal = palette();
    windowPal.setColor(QPalette::Window, ThemeColors::pageBg(FluThemeUtils::getUtils()->getTheme()));
    setPalette(windowPal);
    setAutoFillBackground(true);
    ThemeAware::followTheme(this, [this] {
        QPalette windowPal = palette();
        windowPal.setColor(QPalette::Window, ThemeColors::pageBg(FluThemeUtils::getUtils()->getTheme()));
        setPalette(windowPal);
        applyNavAlignOverrides();
        QTimer::singleShot(0, this, [this] { applyNavAlignOverrides(); });
    });
}

void LiteHarness::createSession(const QString &text,
                                const QList<ImageAttach::Pending> &images)
{
    QString key = m_registry.nextSessionKey();
    // 键撞车守卫：索引里带短 dataId（非 8 位 hex）的恢复会话可能已占 Session_1，按序号生成的键
    // 与之同键——insert 就地覆盖会让前一条失去登记、页面成孤儿（nextSessionKey 每调自增，循环必终止）。
    while (m_registry.contains(key))
        key = m_registry.nextSessionKey();

    auto title = text.simplified();
    if (title.length() > 12)
        title = title.left(12) + "...";
    if (title.isEmpty())
        title = tr("新会话");

    // 会话数据目录短 ID：一次性 uuid8（不随重启复用，避免串写），与仓内 task_<hex8> 命名风格一致；
    // 与导航 UI key（Session_%1，仅进程内自增）解耦——后者不能直接当数据目录名。
    const QString sessionDataId = QString::fromLatin1(
        QUuid::createUuid().toRfc4122().toHex().left(8));

    // 新建会话页所选工作目录（默认取设置页默认目录或进程当前目录，可临时改选）
    const QString newWorkDir = m_newChatPage->currentWorkDir();

    auto sessionPage = new ChatSessionPage(sessionDataId, newWorkDir);
    // 新会话继承新建会话页选择的模型（须在 startConversation 前注入，使首轮请求即用该模型）
    sessionPage->setModel(m_newChatPage->currentModel());
    sessionPage->startConversation(text, images);
    // 登记 key→页面/数据ID（数据ID 供右键删除/重命名定位 config.json 的 app/sessions 条目；
    // 子项控件→key 于建子项后再登记）
    m_registry.insert(key, sessionPage, sessionDataId);
    m_sLayout->addWidget(key, sessionPage);

    // 登记全局会话索引：dataId/标题/模型/工作目录 + 创建时间，供下次启动恢复定位。
    // 紧随 setModel 之后，故 currentModel() 已是本会话最终模型。
    // 索引落点 = config.json 键 app/sessions（与宿主其它键同文件同口径，见 SessionStore.h）。
    // 改造前此处钉「进程当前目录」，而会话数据钉「m_workDir」——同一个逻辑存储区被两套锚
    // 切开，启动目录一变就索引看得见、数据看不见。现在两处同锚，且与所选工作目录无关：
    // 只有条目「工作目录字段」记所选目录，切换工作目录后旧会话仍可被发现。
    SessionStore::upsertEntry(
        AppSettings::reader(),
        sessionDataId, title, m_newChatPage->currentModel(), newWorkDir);

    auto sessionsItem = static_cast<NavItem *>(m_navView->getItemByKey(NavKey::SessionsGroup));
    auto childItem = m_navView->insertIconTextItem(FluAwesomeType::Message, title, key, NavKey::SessionsGroup);
    if (childItem == nullptr)
        return;
    // 登记子项本体→key（重命名/删除反查专用），并递归给子项及其全部后代装右键过滤器
    // （行区域被 m_wrapWidget1/图标/标签/箭头占满，Qt 只投递最深接收者，装主体收不到）
    hookContextMenu(childItem);
    m_registry.mapChildItem(key, childItem);
    // 运行态徽标订阅（搜索候选刷新已随搜索项撤除——原此还调 refreshSearchKeys 喂 jump
    // box 候选表，本体 hide 后那是白跑一遍全等候选重建，见 initNavView 三件套注释）
    hookNavBadge(key, sessionPage);
    // 订阅晚于 startConversation：首轮 run() 同步置 running 并已 emit runningChanged(true)，
    // 彼时零订阅者、子项也未建——不补这一句，新建会话的整个首轮导航列无运行态徽标。
    applyNavBadge(key, sessionPage->isRunning());
    // 会话活动增量刷新：AgentLoop 落账 → ChatSessionPage 转发 → 本类现读该会话
    // daily.json 灌缓存 → push 到 NewChatPage 热力图。sender 为页面：页面销毁自动断连。
    connect(sessionPage, &ChatSessionPage::activitySessionChanged, this,
            [this, sessionDataId](const QString &) { refreshActivityForDataId(sessionDataId); });

    // 子项构造默认宽 180，addItem 不会继承父宽；借 setItemWidth 的递归语义将全部子项对齐到父项当前宽
    // （与 Gallery "先建 item 后 setViewWidth" 的启动期对齐语义一致）
    sessionsItem->setItemWidth(sessionsItem->width());

    // 高度维护的不变量：本体固定高度 = 图标行 + 当前**可见**的子项容器（s17.13.1）。
    // adjustItemHeight 把子项总高算进本体固定高度，却不看 wrapWidget2 是否真在显示——容器隐藏时
    // 调它 = 把不可见行算进本体 → 「会话」那一行被空白撑高、下缘整体下移（用户报的现象）。
    // 原写法拿「子项条数 == 1」当判据，只在「分组空 → 建第一条」这一格碰巧对（折叠态命中
    // onItemClicked 的 Expanding 分支），第二条起就踩进坑；而「点过零子项分组」留下的
    // 「逻辑已展开但容器未显示」内部态下，onItemClicked 走 Collapsing 收口到 30、随后子项自己的
    // onItemClicked 又经 adjustItemHeight(m_parentItem) 把不可见行算回来——翻转语义堵不住这个态，
    // 故两分支都落到显式终态：容器已在显示 → 只重算高度；没在显示 → revealChildren 一次摆正
    // （show 容器 + 逻辑态 + 箭头字形 + 重算高度，幂等，重复调不改变结果）。
    if (m_navView->isLong())
    {
        if (sessionsItem->getWrapWidget2()->isVisible())
            sessionsItem->adjustItemHeight(sessionsItem);
        else
            sessionsItem->revealChildren();
    }
    childItem->onItemClicked();
}

void LiteHarness::restoreSessions()
{
    // 索引读写一律经 AppSettings::reader()：格式（vendor jsonFormat）与键折叠口径是**成对**
    // 绑死的，本处绝不自拼 QSettings——配错不报错，只会让缓存与直取给出两个不同答案
    // （SettingsCache.h 不变量④，对表断言见 tst_configmerge）。
    const SettingsCache::Reader &reader = AppSettings::reader();
    // 一次性迁移旧存储根下的 index.json → config.json 键 app/sessions。
    // 必须早于 loadIndex：迁移成功后旧文件即删除，两次启动不会重复搬。
    SessionStore::migrateLegacyIndex(reader, LitePaths::legacyIndexFilePath());

    const QVariantList index = SessionStore::loadIndex(reader);
    if (index.isEmpty())
        return;

    // 收集并按创建时间升序稳定排序，使恢复后导航顺序与历史创建顺序一致。
    // 排序键刻意是 createdMs 而非 lastActiveMs——后者原先每批历史落盘都续活一次，是本次
    // 索引并入 config.json 唯一的写放大来源（重写整份配置并互相打穿两侧读缓存），
    // 且全仓无任何读取方，故随本次合并连字段一起删除（理由见 SessionStore.h 顶部）。
    QVector<QVariantMap> entries;
    entries.reserve(index.size());
    for (const QVariant &v : index)
        entries.append(v.toMap());
    std::stable_sort(entries.begin(), entries.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("createdMs")).toLongLong()
             < b.value(QStringLiteral("createdMs")).toLongLong();
    });

    auto sessionsItem = static_cast<NavItem *>(m_navView->getItemByKey(NavKey::SessionsGroup));
    for (const QVariantMap &e : std::as_const(entries))
    {
        const QString dataId = e.value(QStringLiteral("dataId")).toString();
        if (dataId.isEmpty())
            continue;
        // 导航 key 用 "Session_" + 十六进制 dataId：hex 永不等于新会话的十进制自增，避免键冲突
        const QString key = SessionRegistry::keyForDataId(dataId);
        if (m_registry.contains(key))
            continue;

        // 恢复时沿用条目记录的工作目录；目录已不存在则静默回退进程当前目录，
        // 避免因外部删/移目录导致会话无法打开（数据仍在其原 sessions/<dataId> 下按所选根解析）
        const QString entryWork = e.value(QStringLiteral("workDir")).toString();
        const QString finalWork = (!entryWork.isEmpty() && QFileInfo(entryWork).isDir())
                                      ? entryWork
                                      : QDir::currentPath();

        auto page = new ChatSessionPage(dataId, finalWork);
        // 惰性恢复（评审 C1 的正解）：启动路径只挂空页，首次切入才载盘重放历史。
        // 原此直调 restoreFromDisk() 让懒加载设计整体失效——主窗口构造同栈为每个会话
        // 重建数百气泡的 widget 树，会话一多就是启动卡顿；配套的
        // scheduleRestoreFromDisk()/showEvent 消费链因无调用点成了死代码。
        // 改为置旗：AgentLoop 在页构造内已建好，载盘与重放推迟到 showEvent。
        page->scheduleRestoreFromDisk();
        // 恢复会话同样登记页面与 key→dataId，使其可被右键删除/重命名
        m_registry.insert(key, page, dataId);
        m_sLayout->addWidget(key, page);

        const QString title = e.value(QStringLiteral("title")).toString();
        // 用索引标题播种会话页：否则重启后右侧面板恒显占位「新会话」与导航不一致；
        // 播种后 maybeCaptureSessionTitle 也不会再用首条消息覆盖历史改名结果
        page->setSessionTitle(title);
        auto childItem = m_navView->insertIconTextItem(FluAwesomeType::Message, title, key, NavKey::SessionsGroup);
        if (childItem == nullptr)
            continue;
        // 恢复的子项同样登记本体 + 递归装右键过滤器（同 createSession）
        hookContextMenu(childItem);
        m_registry.mapChildItem(key, childItem);
        // 恢复的会话同样要接运行态徽标：否则重启后首轮对话的导航态恒为静默
        hookNavBadge(key, page);
        // 恢复会话也接活动增量：与 createSession 同法，页面销毁自动断连
        connect(page, &ChatSessionPage::activitySessionChanged, this,
                [this, dataId](const QString &) { refreshActivityForDataId(dataId); });
        // 同 createSession：子项默认宽 180 不继承父宽，恢复后统一对齐到父项当前宽
        sessionsItem->setItemWidth(sessionsItem->width());
        // 恢复不切换当前页（不调 childItem->onItemClicked），仅按需展开/调高保持导航视觉一致。
        // 判据与 createSession 完全同源（子项容器是否真在显示，s17.13.1）：本循环跑在构造期、
        // 窗口尚未 show，isVisible() 对一切子项恒为 false——revealChildren 恰好是想要的终态（容器
        // 显示 + 高度算对），且幂等：第二条子项再走一遍也只是把同一件事做第二次，不会像
        // onItemClicked 那样按翻转语义把已展开的分组又折回去。
        if (m_navView->isLong())
        {
            if (sessionsItem->getWrapWidget2()->isVisible())
                sessionsItem->adjustItemHeight(sessionsItem);
            else
                sessionsItem->revealChildren();
        }
    }
}

void LiteHarness::hookContextMenu(QWidget *childItem)
{
    // 会话子项行区域被后代控件占满（m_wrapWidget1/indicator/iconButton/label/arrow），
    // Qt 鼠标事件只投递最深接收者 → 必须给本体与全部后代逐一装过滤器并登记，
    // 否则 item 级过滤器永远收不到 press/release（右键菜单不弹 + 释放漏给基类误翻页）。
    auto *item = qobject_cast<FluVNavigationIconTextItem *>(childItem);
    if (!item)
        return;
    QList<QWidget *> targets;
    targets.append(item);
    const QList<QWidget *> descendants = item->findChildren<QWidget *>();
    targets.append(descendants);
    for (QWidget *w : std::as_const(targets))
    {
        w->installEventFilter(this);
        m_registry.watchWidget(item->getKey(), w);
    }
}

FluVNavigationIconTextItem *LiteHarness::resolveSessionItem(QWidget *w) const
{
    // 沿父子链向上找首个登记在册的会话子项本体（后代命中 → 归位到本体）
    for (QWidget *p = w; p; p = p->parentWidget())
    {
        if (m_registry.isWatched(p))
            return qobject_cast<FluVNavigationIconTextItem *>(p);
    }
    return nullptr;
}

bool LiteHarness::eventFilter(QObject *watched, QEvent *event)
{
    // 仅处理登记在册控件（会话子项本体或其后代）上的右键。基类 mouseReleaseEvent
    // 不辨按键即 emit itemClicked，会在右键时误翻页；故按下/释放均吞掉，itemClicked 永不触发。
    // 菜单弹出时机必须在「释放之后延一拍」：若在 press 内直接 exec，右键物理未抬起、
    // 平台随后派发的上下文菜单消息会使刚弹出的模态菜单瞬间被关闭（表现为右键无反应）。
    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget || !m_registry.isWatched(widget))
        return FluFrameLessWidget::eventFilter(watched, event);

    const QEvent::Type type = event->type();
    // 键盘上下文菜单（P1-B）：Shift+F10 / 菜单键走 QEvent::ContextMenu，不产生鼠标事件，
    // 此前只处理 press/release —— 键盘用户完全无法重命名或删除会话。
    // 只接 Keyboard 触发：鼠标右键的 ContextMenu 由下面 press/release 路径（延一拍）负责，
    // 两条路都弹会各弹一次菜单。
    if (type == QEvent::ContextMenu)
    {
        auto *ce = static_cast<QContextMenuEvent *>(event);
        if (ce->reason() != QContextMenuEvent::Keyboard)
            return true; // 鼠标右键：已由 press/release 路径处理，这里吞掉不转给基类
        auto *item = resolveSessionItem(widget);
        if (!item)
            return false;
        showSessionMenu(item, ce->globalPos());
        return true;
    }
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease)
        return FluFrameLessWidget::eventFilter(watched, event);

    auto *me = static_cast<QMouseEvent *>(event);
    if (me->button() != Qt::RightButton && !(me->buttons() & Qt::RightButton))
        return FluFrameLessWidget::eventFilter(watched, event);

    auto *item = resolveSessionItem(widget);
    if (!item)
        return false; // 已登记的右键一律吞掉，不放行（防漏给基类触发 itemClicked）

    if (type == QEvent::MouseButtonPress)
        return true; // 按下即吞（不弹菜单：press 内 exec 会被随后的 WM_CONTEXTMENU 关闭）

    // 释放：命中判定用「会话子项本体」的 rect（事件可能来自本体之外的后代控件，
    // 后代坐标无法与本体 rect 直接比较，故用全局坐标映射回本体系）
    const QPoint pInItem = item->mapFromGlobal(me->globalPosition().toPoint());
    if (item->rect().contains(pInItem))
    {
        const QPoint gp = me->globalPosition().toPoint();
        QTimer::singleShot(0, this, [this, item, gp]() {
            // 延拍期间子项可能已被删除（如切页/删会话），查表复核
            if (m_registry.isWatched(item))
                showSessionMenu(item, gp);
        });
    }
    return true; // 释放同样吞掉，规避基类 mouseReleaseEvent 触发 itemClicked
}

void LiteHarness::showSessionMenu(QWidget *childItem, const QPoint &globalPos)
{
    const QString key = m_registry.keyForChildItem(childItem);
    if (key.isEmpty())
        return;
    auto menu = new FluIndicatorRoundMenu(this);
    auto renameAction = new FluAction(FluAwesomeType::Edit, tr("重命名"), menu);
    auto deleteAction = new FluAction(FluAwesomeType::Delete, tr("删除会话"), menu);
    connect(renameAction, &QAction::triggered, this, [this, key]() { renameSession(key); });
    connect(deleteAction, &QAction::triggered, this, [this, key]() { deleteSession(key); });
    menu->addAction(renameAction);
    menu->addAction(deleteAction);
    // FluIndicatorRoundMenu 继承 FluPMenu（= QMenu），exec 是 QMenu 的阻塞式弹出，
    // 与旧版 FluRoundMenu 的「动画定位 + show() 立即返回」不同。生命周期仍交给
    // Qt::WA_DeleteOnClose（exec 返回即隐藏 → close → DeleteOnClose 自行回收），
    // 此处不 deleteLater。
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->exec(globalPos);
}

void LiteHarness::renameSession(const QString &key)
{
    if (!m_registry.contains(key))
        return;
    const QString dataId = m_registry.dataId(key);
    if (dataId.isEmpty())
        return;

    // 据 key 找回导航子项（注册表持观察指针，子项已销毁时自然为空）
    auto *childItem = qobject_cast<FluVNavigationIconTextItem *>(m_registry.childItem(key));
    if (!childItem)
        return;

    const QString oldTitle = childItem->getLabel()->text();
    // FluentUI 风格输入框（与删除确认的 FluMessageBox 同款骨架），替代原生 QInputDialog
    const auto [input, ok] = InputDialog::getInputText(this, tr("重命名会话"), tr("名称"), oldTitle);
    const QString text = input.simplified();
    if (!ok || text.isEmpty() || text == oldTitle)
        return;

    childItem->getLabel()->setText(text);
    // 标题变长可能撑破导航宽，按长导航重算该项高度保持换行显示正确。
    // 与 createSession 同一判据（s17.13.1）：子项容器没在显示时重算会把空白算进本体固定高度，
    // 表现为「会话」行被撑高、下缘下移；改名不增删行，容器不可见时什么都不做才是对的。
    if (m_navView->isLong())
    {
        if (auto *grp = static_cast<NavItem *>(m_navView->getItemByKey(NavKey::SessionsGroup)))
            if (grp->getWrapWidget2()->isVisible())
                grp->adjustItemHeight(childItem);
    }
    // 仅更新索引标题（model/workDir 传空即不覆盖）；读写经 AppSettings::reader() 单源
    // （与登记/恢复/删除四处同源，口径成对绑死，此处不自拼 QSettings）
    SessionStore::upsertEntry(
        AppSettings::reader(),
        dataId, text, QString(), QString());

    // 回填会话页：右侧信息面板的标题单源在 ChatSessionPage，不推这一步即表现为「导航已改、面板仍旧」。
    // 顺序上先落 index 再推页面：页面标题为纯内存态，index 才是重启后的权威来源。
    if (auto *page = m_registry.page(key))
        page->setSessionTitle(text);
}

void LiteHarness::deleteSession(const QString &key)
{
    if (!m_registry.contains(key))
        return;
    ChatSessionPage *page = m_registry.page(key);
    const QString dataId = m_registry.dataId(key);
    if (!page)
        return;

    FluMessageBox box(tr("删除会话"),
                      tr("确定删除该会话及其全部数据（任务/记忆/历史）吗？此操作不可撤销。"), this);
    if (box.exec() != QDialog::Accepted)
        return;

    // 运行中的循环先停止（取消流/杀进程），避免删除后仍有回调触碰将亡页
    if (page->isRunning())
        page->stop();

    // 若正显示被删页，先切回新建会话页，避免堆叠布局 currentWidget 悬空
    if (m_sLayout->currentWidget() == page)
    {
        if (auto *newChat = static_cast<FluVNavigationIconTextItem *>(m_navView->getItemByKey(NavKey::NewChatPage)))
            newChat->onItemClicked(); // 触发 itemClicked→onItemClicked→keyChanged，堆叠切至 NewChatPage
    }

    // 趁 page 仍存活捕获会话数据根（deleteLater 析构后 AgentLoop 不复存在，无法再取）
    const QString dataRoot = page->sessionDataRoot();

    // 从分组摘除导航子项（deleteLater 在 removeChildItem 内完成）
    if (auto *grp = static_cast<NavItem *>(m_navView->getItemByKey(NavKey::SessionsGroup)))
        grp->removeChildItem(key);
    m_sLayout->removeWidget(key, page); // 仅移出堆叠，不销毁（page 的注销登记在下一步统一执行）
    page->deleteLater();                // 当前页已切走，安全回收会话页及其子控件

    // 注销登记：页面/数据ID/子项本体→key/受控控件表→key 一并摘除（与原四表清理同位置同时序）。
    // （过滤器表若不清理，已 delete 控件的悬空地址可能被新控件复用导致误命中）
    m_registry.unregister(key);

    // 移出 config.json 的 app/sessions 条目（读写经 AppSettings::reader() 单源）
    SessionStore::removeEntry(
        AppSettings::reader(), dataId);

    // 连同磁盘数据目录一并删除。仅对已隔离会话（dataId 非空）执行——未注入 ID 时
    // sessionDataRoot() 回退会话存储区本身（含全部 sessions 与 skills），据此护栏避免误删全局数据。
    // 存储根统一到 config/ 之后，回退根不再落在 workDir 子树里、而是全应用共享的**唯一**目录，
    // 误删半径从「单个项目」放大到「所有项目的所有会话」，故在 dataId 之外再加一道**路径前缀**护栏：
    // 只有严格落在 sessionsRoot 之下的目录才允许递归删除。两条护栏任一失守都足以毁掉全部历史，
    // 单靠一条不算数（改造前那版靠「回退根恰好也在 workDir 里」这种巧合，巧合已随锚点统一消失）。
    // singleShot(0) 延一拍：确保 page 的 deleteLater→~AgentLoop 完成（杀子进程/停 cron）后目录无占用，
    // removeRecursively 方可成功；返回 false 仅告警容忍（外部编辑器占用等），不阻断。
    const QString sessionsRoot = LitePaths::sessionsRoot();
    if (!dataId.isEmpty() && !dataRoot.isEmpty()
        && !sessionsRoot.isEmpty()
        && QDir::cleanPath(dataRoot).startsWith(QDir::cleanPath(sessionsRoot) + QLatin1Char('/'),
                                                Qt::CaseInsensitive))
    {
        QTimer::singleShot(0, this, [dataRoot] {
            if (!QDir(dataRoot).removeRecursively())
                LOG_WARN << "session data dir removal failed: " << dataRoot;
        });
    }
    else if (!dataId.isEmpty())
    {
        LOG_WARN << "session data dir not under sessions root, refuse to delete: " << dataRoot;
    }

    // 活动缓存剔除：磁盘目录已随上面递归删除清掉，缓存若无此步则该会话的历史日仍会留在
    // 热力图上（本进程内），直到下次重启扫描才归位。push 让 NewChatPage 立刻见到合并视图变化。
    // QHash::remove 返 bool（有无命中），非条目数——命中即 push，未命中说明该会话从未落账
    if (m_activityCache.remove(dataId))
        pushActivityToNewChat();
}

void LiteHarness::hookNavBadge(const QString &key, ChatSessionPage *page)
{
    if (page == nullptr)
        return;
    // sender 为页面：页面对象销毁即自动断开，无需手工 unregister 连接。
    // 捕获 key 而非 childItem：子项可能被删除重建，每次按 key 现查注册表。
    connect(page, &ChatSessionPage::navRunningChanged, this,
            [this, key](bool running) { applyNavBadge(key, running); });
}

void LiteHarness::scanActivityLedgers()
{
    m_activityCache.clear();
    // 只遍历已登记的会话（未登记=当前进程不知其存在；旧磁盘残留目录不清理也不进热力图，
    // 与 config.json 索引口径同源）
    const QStringList keys = m_registry.keys();
    for (const QString &key : keys)
    {
        const QString dataId = m_registry.dataId(key);
        if (dataId.isEmpty())
            continue;
        // push=false：本循环只负责「读文件 + 填缓存」。原先每刷一个会话都调一次
        // pushActivityToNewChat()，而它内部要遍历**全部**已缓存会话重算合并表并推一次
        // 热力图重绘——N 个会话即 N 次全量合并 = O(N²)，且 N 次 update() 里前 N-1 次的
        // 终态都会被最后一次覆盖，纯浪费。循环结束后统一 push 一次，首帧终态不变。
        refreshActivityForDataId(dataId, /*push=*/false);
    }
    pushActivityToNewChat();
}

void LiteHarness::refreshActivityForDataId(const QString &dataId, bool push)
{
    if (dataId.isEmpty())
        return;
    const QString path = LitePaths::activityDailyPathFor(LitePaths::sessionDataRoot(dataId));
    // 只缓存热力图窗口内的日期（371 天滚动满矩形，窗口单源取 ContributionHeatmap::gridStart，
    // 不在这里另写一个 371）。ActivityLedger.h 的 windowFilter 早就声明了「读侧一次性截断」
    // 却从未接线，于是账龄越久、每次落账的跨会话合并都要把全部历史日重算一遍——视图只用
    // 最近 371 格，其余是纯浪费。显示口径不变：paintEvent 本就只看窗口内（cellPosition 对
    // 窗口外返 {-1,-1}），文件侧仍全量保留、只追加不删。
    const QDate today = QDate::currentDate();
    m_activityCache.insert(dataId,
                           ActivityLedger::windowFilter(ActivityLedger::readDaily(path),
                                                        ContributionHeatmap::gridStart(today),
                                                        today));
    // push=false 时只填缓存、不合并重绘：供 scanActivityLedgers 启动循环使用（循环外统一
    // push 一次）。增量路径（:254/:349 两个落账信号）走默认 true，单会话刷新后立刻上屏。
    if (push)
        pushActivityToNewChat();
}

void LiteHarness::pushActivityToNewChat()
{
    // 跨会话合并（同一天多会话相加）——Aggregate 语义见 ActivityLedger.h
    QHash<QDate, ActivityLedger::DayTotal> merged;
    for (auto it = m_activityCache.constBegin(); it != m_activityCache.constEnd(); ++it)
    {
        for (auto d = it.value().constBegin(); d != it.value().constEnd(); ++d)
        {
            ActivityLedger::DayTotal &slot = merged[d.key()];
            slot.prompt += d.value().prompt;
            slot.completion += d.value().completion;
            slot.cached += d.value().cached;
            slot.reasoning += d.value().reasoning;
            slot.calls += d.value().calls;
        }
    }
    if (m_newChatPage)
        m_newChatPage->setActivityData(merged);
    emit activityCacheChanged();
}

void LiteHarness::applyNavBadge(const QString &key, bool running)
{
    auto *childItem = qobject_cast<FluVNavigationIconTextItem *>(m_registry.childItem(key));
    if (childItem == nullptr || childItem->getIconButton() == nullptr)
        return;
    // 空闲态回落到子项自持字形（getAwesomeType）而非硬编码 Message：
    // 建项字形若日后调整，徽标回落不会把它悄悄改掉。
    const FluAwesomeType type = running ? FluAwesomeType::Streaming : childItem->getAwesomeType();
    childItem->getIconButton()->setIcon(
        FluIconUtils::getFluentIcon(type, FluThemeUtils::getUtils()->getTheme()));
}

void LiteHarness::refreshNavBadges()
{
    // 运行态一律现查页面（isRunning 为单源），本类不自持 bool 表，杜绝两处状态漂移
    for (const QString &key : m_registry.keys())
    {
        if (auto *page = m_registry.page(key))
            applyNavBadge(key, page->isRunning());
    }
}

void LiteHarness::onThemeChanged()
{
    // 原 if/else 两分支仅前景色一处差异（light=black / dark=white），背景恒透明；
    // 变化参数提取为变量后单套调用收口，消除重复 4+3 行（行为与原分支逐句等价）
    const QColor foreground = FluThemeUtils::isLightTheme() ? QColor(Qt::black) : QColor(Qt::white);
    m_titleBar->chromePalette()->setTitleBarActiveBackgroundColor(Qt::transparent);
    m_titleBar->chromePalette()->setTitleBarInactiveBackgroundColor(Qt::transparent);
    m_titleBar->chromePalette()->setTitleBarActiveForegroundColor(foreground);
    m_titleBar->chromePalette()->setTitleBarInactiveForegroundColor(foreground);
    m_titleBar->minimizeButton()->setActiveForegroundColor(foreground);
    m_titleBar->closeButton()->setActiveForegroundColor(foreground);
    m_titleBar->maximizeButton()->setActiveForegroundColor(foreground);
    m_titleBar->show();

    // 徽标重放（延一拍）：FluVNavigationIconTextItem::onThemeChanged 是 FluentUI 侧
    // 按 m_awesomeType 的无条件重设，会把运行态字形冲回 Message。本槽与子项槽订阅同一
    // themeChanged 信号，先后次序不可依赖，故与 applyNavAlignOverrides 同法延后重放。
    QTimer::singleShot(0, this, [this] { refreshNavBadges(); });
}

// 把导航列/滚动条底色覆盖块追加到 FluentUI 控件「自身样式表」尾部。
// 为何窗口级 QSS 不行（9e7fcf2 像素实证）：FluentUI 各控件把主题 QSS 经
// setStyleSheet 挂在自身，Qt 级联中越靠近控件的表越优先，祖先（窗口）表无论
// 特异性多高都压不过——导航带实测恒为原生 243/32/33,37,43 而非基准色。
// 自身表内追加则同表同特异性、后序必胜；qproperty 规则（滚动条 trunk）亦住自身表，同理。
void LiteHarness::applyNavAlignOverrides()
{
    if (!m_navView)
        return;

    // 路径与 FluentUI 控件自加载完全同源：dir(=:/stylesheet/) + 小写主题名 + 文件名
    const QString dir = StyleSheetUtils::getStyleSheetDir();
    const QString theme = FluThemeUtils::getThemeName();
    constexpr const char *kMarker = "/*lh-nav-align*/";

    // 1) 导航本体与 widget1/2/3（追加块见 stylesheet/<theme>/LiteHarnessNavAlign.qss）
    const QString navChunk =
        StyleSheetUtils::getQssByFileName(dir + theme + "/LiteHarnessNavAlign.qss");
    if (!navChunk.isEmpty())
        appendOwnSheetOverride(m_navView, kMarker, navChunk);

    // 2) 导航列内浮动滚动条 trunk（构造即存在、随导航常驻，findChildren 一次全覆盖；
    //    仅 nav 子树，聊天页等其他滚动条不受影响）
    const QString barChunk =
        StyleSheetUtils::getQssByFileName(dir + theme + "/LiteHarnessScrollBarAlign.qss");
    if (!barChunk.isEmpty())
    {
        const auto bars = m_navView->findChildren<FluScrollBar *>();
        for (FluScrollBar *bar : bars)
            appendOwnSheetOverride(bar, kMarker, barChunk);
    }
}

// 退出守卫：AgentLoop 回合含流式请求与工具子进程，直接关窗会丢失未完成回合
// （历史仅持久化已落盘部分）。有运行中会话时先确认；确认退出则逐个 stop()
// （各自收敛网络请求/子进程）后照常走基类关闭链；取消则 ignore 事件。
// 与 deleteSession 的“删前停”逻辑相互独立，此处不改其行为。
void LiteHarness::closeEvent(QCloseEvent *event)
{
    // alivePages 已滤除悬挂观察指针（等价原 page&& 守卫），守卫逻辑本身不动
    QList<ChatSessionPage *> running;
    for (ChatSessionPage *page : m_registry.alivePages())
    {
        if (page->isRunning())
            running.append(page);
    }

    if (!running.isEmpty())
    {
        // FluMessageBox 只有「确定/取消」两键、无 Yes/No 形态，故原 Yes/No 在此映射为
        // 确定＝退出、取消＝不退出。**默认键必须钉在「取消」**：原 QMessageBox::question
        // 显式传 defaultButton=No，回车＝不退出；而 FluMessageBox 不给按钮设默认键，实测
        // （等价控件树 + 真实 exec() 事件循环）裸用时回车与空格都命中排首位的「确定」＝
        // 直接退出——那是丢未完成回合的数据丢失级回归，不是观感问题。
        // 杠杆只有 QPushButton::setDefault：Qt 6.9 的 QDialog 没有 setDefaultButton/
        // defaultButton 公开 API（探针编译实证 C2039），而 setDefault(true) 实测同时把
        // 焦点也带过去（回车/空格/Esc 三条路全部收敛到「不退出」），无需再 setFocus。
        // 取按钮只能按类型 findChild：FluMessageBox 的按钮是 protected 且无 getter，而其内
        // 唯一的 FluPushButton 就是取消键（「确定」是 FluStyleButton，二者均直接继承
        // QPushButton、互不为父子类，故按类型取不会串到确定键）。取不到就退回裸行为——
        // 宁可少一层保护，也不要崩在退出路径上。
        FluMessageBox box(tr("退出确认"),
                          tr("任务仍在运行，退出将丢失未完成回合。确定退出吗？"), this);
        if (auto *cancel = box.findChild<FluPushButton *>())
            cancel->setDefault(true);
        if (box.exec() != QDialog::Accepted)
        {
            event->ignore();
            return;
        }
        for (ChatSessionPage *page : running)
            page->stop();
    }

    FluFrameLessWidget::closeEvent(event);
    // 几何持久化（P1-11）：只在事件真的被接受时落盘——上面「任务仍在运行」的确认
    // 分支会 event->ignore() 并提前 return，那条路一次都不写，于是取消退出不会把
    // 半途状态盖掉上一次的存档。
    // 刻意不另加「空存档不写」的判据：saveGeometry() 恒非空（它总带版本号与矩形），
    // 真要防的是「把默认尺寸当偏好存下去」，而那由 restoreWindowGeometry 的缺省分支
    // 负责（无存档即保持默认），两侧不对称才是正确的分工。
    if (event->isAccepted())
        AppSettings::setValue(UiScale::kWindowGeometryKey,
                              UiScale::encodeGeometry(saveGeometry()));
}

// 窗口尺寸/位置恢复（P1-11）：config.json 键 windowGeometry（saveGeometry 的 base64）。
// 无存档 / 串被手改坏 → decodeGeometry 交出空字节串 → 直接 return，保持
// FluFrameLessWidget 的默认尺寸与位置：**绝不猜一个尺寸**（猜出来的尺寸会盖掉默认值，
// 而默认值是 Qt 按屏幕与工作区算出来的，比任何猜测都可信）。
// 换显示器/改分辨率的情况不在本仓兜：QWidget::restoreGeometry 自带合法性校验
// （qwidget.cpp 实证：存档屏幕序号越界即回落 0、存档宽度与当前屏宽比超 1.5 直接
// return false 不恢复），复刻那套判据只会长出第二个口径。
void LiteHarness::restoreWindowGeometry()
{
    const QByteArray geometry =
        UiScale::decodeGeometry(AppSettings::value(UiScale::kWindowGeometryKey).toString());
    if (geometry.isEmpty())
        return;
    if (!restoreGeometry(geometry))
        qInfo() << "LiteHarness: saved window geometry rejected by Qt (screen changed?), keeping default";
}

// i18n 第八轮：语言切换走「重启生效」链路（主窗口构造前 translator 已装好，本钩子
// 正常不命中）；保留为「运行中广播」的兜底通道——Qt 在 QTranslator 安装/移除时向
// 全部 widget 发送 QEvent::LanguageChange，若未来演进为免重启切换，导航文本即时重译
void LiteHarness::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
    FluFrameLessWidget::changeEvent(event);
}

void LiteHarness::retranslateUi()
{
    // 导航三项 label 文本重取 tr()（item 常驻，仅文本需重译；key 不变）
    if (m_newChatItem && m_newChatItem->getLabel())
        m_newChatItem->getLabel()->setText(tr("新建对话"));
    if (m_sessionsItem && m_sessionsItem->getLabel())
        m_sessionsItem->getLabel()->setText(tr("会话"));
    if (m_settingsItem && m_settingsItem->getLabel())
        m_settingsItem->getLabel()->setText(tr("设置"));
}
