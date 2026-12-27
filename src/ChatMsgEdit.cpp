#include "ChatMsgEdit.h"
#include "ModelPrefs.h" // s18.5 显示状态过滤（visibleModels）
#include <QVBoxLayout>
#include <QHBoxLayout>   // s18.6 待发图片条
#include <QLabel>        // s18.6 拒收原因提示
#include <QPixmap>       // s18.6 芯片缩略图（从待发字节现解，不落盘不留缓存）
#include <QIcon>
#include <QTextEdit>
#include <QTextCursor> // setText 的光标归位（moveCursor(QTextCursor::End)）
#include <QApplication>
#include <QClipboard>
#include <QKeySequence>
#include <QKeyEvent>
#include <QHideEvent>
#include <QMimeData>
#include <QStyle>
#include <QPainter> // noqss 对齐批：外壳底/边框自绘
#include <QInputMethodEvent>
#include <functional>
#include <algorithm>
#include "SendMsgButton.h"
#include "PlainPasteTextEdit.h" // 粘贴纯净化：判据见 PasteText.h，覆写口径见该类头注释
#include <FluScrollDelegate.h>
#include <FluAction.h>
#include <FluPMenu.h>
#include <FluComboBox.h>
#include <FluPushButton.h> // s18.6 待发图片芯片与「清除」钮（三主题 QSS 现成，不新增样式表）
#include "AgentConstants.h" // 模型清单单源（config.json 可配置，取值见 AgentConst::modelOptions()）
#include "SidebarModelSource.h" // 下拉定位判据单源（findOptionIndex 薄壳转发，tst_sidebarmodel 直测）
#include "CommandCatalog.h" // s18.10 补全候选的自定义命令来源（与 AgentLoop 共用同一扫描口）
#include "LayoutConstants.h"
#include "LitePaths.h" // s18.10 commands 目录单源（补全弹窗扫它）
#include "SlashCommandPopup.h" // s18.10 `/` 补全弹窗（判据在 SlashCompletion.h）
#include "UiScale.h" // P0 字号缩放：输入框最大高按启动倍率放大
#include "ThemeAware.h"
#include "ThemeColors.h" // noqss 对齐批：底色单源（与 BasePage.qss 同值 token）
#include <FluThemeUtils.h>

// 可选模型清单见 AgentConst::modelOptions()（AgentConstants.h）：providers 表摊平优先，
// 否则 config.json 的 modelOptions 键（逗号分隔）；**未设置即空清单**（s18.5 用户裁决，
// 不再回退内置默认）；生效清单首项为回落默认项，可用 defaultModel 键单独指定

// 模型下拉框占位宽：随清单里最长的模型名自适应。原固定 130 是按内置 qwen3.8-flash 调的，
// 配置化之后清单可长可短，写 deepseek-r1-distill-llama-70b 这类长名会被截断成看不懂的片段。
// 下限 130 保持既有观感（内置两项最长 13 字符，按此口径算得 128 落在下限，未配置时宽度不变），
// 上限 220 防超长名把右对齐工具行挤爆。系数 8 为默认字体 14px 下 latin 均宽的保守值，
// 24 给下拉箭头与内边距。定义成文件内静态函数：清单在运行期可被 reloadModelOptions 换掉，
// 宽度必须跟着重算，不能只算一次。
// 下拉候选项（B 方案）：ref = 选择身份（providerId/裸名，或 legacy 裸名），display = 显示文本
// （「providerName/裸名」，无空格；legacy 裸名原样）。两者分离因为 FluComboBox 无 itemData——显示
// 文本给人看、ref 给路由/存储用，靠 ChatMsgEdit 里的平行数组 m_modelRefs 按 index 对齐。
struct ModelOption
{
    QString ref;
    QString display;
};

// ---- noqss 对齐批：ChatMsgEdit 三主题色板（1:1 翻译 stylesheet/<theme>/ChatMsgEdit.qss）----
// QSS 文件随迁移退役，色值出处在此留档；输入区底色与 BasePage.qss 同值
// （light 249 / dark 40 / aod 40,44,52），直接复用单源 token ThemeColors::pageBg。
struct ChatEditLook
{
    QColor border;        // ChatMsgEdit{border: 2px solid …} 非焦点态
    QColor focusedBorder; // ChatMsgEdit[focused="true"]{border}
    QColor text;          // #textEdit{color}
    QColor placeholder;   // #textEdit{placeholder-text-color}（原注释：QSS 在场时 palette
                          // 的 PlaceholderText 会被 re-polish 覆盖，只能走 QSS；去 QSS 后该
                          // 障碍消失，改走 palette PlaceholderText 单源）
    QColor disabledText;  // #textEdit:disabled{color}——禁用只降字色，底色沿用正常态
                          //（用户裁决：压暗底色会让输入框「陷下去」）
};

inline ChatEditLook chatEditLook(FluTheme theme)
{
    ChatEditLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.border = QColor(255, 255, 255, 42);
        l.focusedBorder = QColor(118, 185, 237);
        l.text = QColor(255, 255, 255);
        l.placeholder = QColor(145, 145, 145);
        l.disabledText = QColor(140, 140, 140);
        break;
    case FluTheme::AtomOneDark:
        l.border = QColor(255, 255, 255, 42);
        l.focusedBorder = QColor(82, 139, 255);
        l.text = QColor(255, 255, 255);
        l.placeholder = QColor(150, 150, 150);
        l.disabledText = QColor(140, 140, 140);
        break;
    case FluTheme::Light:
    default:
        l.border = QColor(0, 0, 0, 42);
        l.focusedBorder = QColor(0, 90, 158);
        l.text = QColor(26, 26, 26);
        l.placeholder = QColor(112, 112, 112);
        l.disabledText = QColor(150, 150, 150);
        break;
    }
    return l;
}

// 原 QSS border-radius: 10px / border 宽 2px（ChatMsgEdit.qss，三主题同值）
constexpr int kChatEditRadius = 10;
constexpr int kChatEditBorderW = 2;

// 构建下拉候选清单。基址清单取 AgentConst::modelRefs()（单源：providers 非空表 → 跨家
// **不去重**的 ref 摊平，同名模型在两家下各占一条；否则旧 modelOptions 裸名）。显示名按 ref
// 的 providerId 反查服务商拼「providerName/裸名」（无空格），legacy 裸名原样。显隐过滤按**裸名**
// （modelPrefs 仍按裸名键，B 方案：同名模型跨服务商共享一份偏好）。最后按显示名排序。
// providersOut 把本次解析出的 provider 表带出去（reloadModelOptions 定位兜底项要用）：
// 下拉清单与兜底定位必须看**同一张表**，否则「按表序首个命中」在下拉里对不上路由侧。
// 带出而非让调用方再 parseProviders 一次，沿用本文件「清单取一次复用」的既有口径。
static QList<ModelOption> modelCandidates(QList<ProviderSpec::Provider> *providersOut = nullptr)
{
    const QStringList refs = AgentConst::modelRefs();
    const QList<ProviderSpec::Provider> providers =
        ProviderSpec::parseProviders(AppSettings::value(ProviderSpec::kProvidersKey));
    if (providersOut)
        *providersOut = providers;
    const QHash<QString, ModelPrefs::Prefs> prefs = ModelPrefs::allPrefs();

    QList<ModelOption> options;
    options.reserve(refs.size());
    for (const QString &ref : refs)
    {
        const QString bare = ProviderSpec::bareNameOfRef(ref);
        const auto it = prefs.constFind(bare);
        if (it != prefs.constEnd() && !it->visible)
            continue; // 显隐按裸名：无偏好 = 显示
        // 显示口径单源 dropdownLabelForRef（与侧栏 modelDisplayFor 共用，两处逐字一致）
        options.append({ref, ProviderSpec::dropdownLabelForRef(providers, ref)});
    }
    std::sort(options.begin(), options.end(),
              [](const ModelOption &a, const ModelOption &b) { return a.display < b.display; });
    return options;
}

static int modelComboWidth(const QStringList &options)
{
    int longest = 0;
    for (const QString &option : options)
        longest = qMax(longest, option.size());
    // P0 字号缩放：系数 8 是按默认 14px 字体估的每字符宽，上下限 130/340 是同一口径——
    // 三者必须一起乘倍率，否则 200% 时模型名被截成看不懂的片段（上限尤其明显）。
    // 宽度是「承载字号的固定像素」，与行高/字形位同一类，故同样走 UiScale。
    // 【B 方案】上限 220→340：显示名加了「providerName/」前缀后显著变长（当时带空格口径下
    // 实测最长「xiaomi-mimo / mimo-v2.6-pro-ultraspeed」约 38 字符 → 38*8+24≈328），原 220 会把
    // 服务商名截掉、恰好丢掉要区分的那一段。仍设上限防极端长名挤爆右对齐工具行；超出
    // 部分由下拉项 tooltip 兜底显示全文（见构造函数 setItemToolTip）。
    return UiScale::scaled(qMin(340, qMax(130, 24 + longest * 8)));
}

// 在 refs 里定位 model 对应的下拉项下标：判据单源在 SidebarModelSource.h 纯头
// （侧栏模型名与下拉共用同一兜底口径，tst_sidebarmodel 直测），此处只是消费点薄壳。
static int findOptionIndex(const QStringList &refs,
                           const QList<ProviderSpec::Provider> &providers,
                           const QString &model)
{
    return SidebarModel::findModelOptionIndex(refs, providers, model);
}

// IME 组合态判定（P0-1）见 eventFilter：中文输入法在候选词未上屏时，Enter 的语义是
// 「提交当前候选」而非「发送消息」，此刻必须放行按键，否则半截拼音会被当消息整条发出。
//
// 信号口径取「本控件收到的 QEvent::InputMethod 里 preeditString 是否非空」，理由：
// ① Qt 6.9 的 Qt::InputMethodQuery 枚举没有组合阶段查询位（无 IMQueryStage/HasPreedit），
//    想「主动问一句现在在不在组合中」在 API 层就没有入口；
// ② QInputMethod::isAnimating() 在 Windows TSF 组合期不保证为真，不可依赖；
// ③ IME 的预编辑串上下行本身就是组合起止的唯一权威事件流——非空即组合中，
//    提交/取消时必然带空 preedit 下来，旗标随之复位，无需定时器兜底。
// 代价是旗标只能由事件驱动更新（被动记录），因此 FocusOut 必须显式复位：
// 否则「组合中途点走别处」会把旗标卡在 true，回来按 Enter 永远发不出去。

ChatMsgEdit::ChatMsgEdit(QWidget *parent) : FluWidget(parent)
{
    setMaximumWidth(LayoutConst::kColumnMaxWidth);
    // P0 字号缩放：100px 上限减去上下边距与工具行后，200% 时只剩约 1.8 行可见；
    // 按倍率放大才能保持「约 3 行」的同一观感
    setMaximumHeight(UiScale::scaled(100));
    auto vMainLayout = new QVBoxLayout(this);
    vMainLayout->setContentsMargins(4, 4, 4, 4);
    vMainLayout->setSpacing(0);
    setLayout(vMainLayout);

    // ---- s18.6 待发图片条（输入框上方一行缩略图，空清单整行隐藏）----
    // 位置在输入框**之上**而非工具行里：芯片要能被看清，而工具行只有 30px 且右对齐。
    // 高度账必须一起还：本控件上限 100px 是按「约 3 行文本 + 工具行」定的，
    // 图片条一显就必须抬高，否则输入框被挤成一条缝（见 applyColumnHeight）。
    m_attachRow = new QWidget(this);
    m_attachLayout = new QHBoxLayout(m_attachRow);
    m_attachLayout->setContentsMargins(2, 2, 2, 4);
    m_attachLayout->setSpacing(0);
    m_attachStrip = new QHBoxLayout();
    m_attachStrip->setContentsMargins(0, 0, 0, 0);
    m_attachStrip->setSpacing(UiScale::scaled(6));
    m_attachLayout->addLayout(m_attachStrip);
    m_attachLayout->addStretch(1);
    m_attachHint = new QLabel(m_attachRow);
    m_attachHint->setObjectName("attachHint");
    m_attachHint->setVisible(false);
    m_attachLayout->addWidget(m_attachHint);
    m_attachRow->setVisible(false);
    vMainLayout->addWidget(m_attachRow);

    // 输入框用 PlainPasteTextEdit 而非裸 QTextEdit：QTextEdit 默认优先吃剪贴板的 text/html，
    // 从 Word / 网页 / IDE 粘一段带样式的文本，行内字号与颜色会落成逐字符 format 并盖掉
    // 本仓 QSS 给 #textEdit 的字色（深色主题下白字直接看不见，还会夹进大字号与色底）。
    // 发送口取 toPlainText()、气泡侧走 setPlainText()，故脏格式从来只污染显示、不进历史
    // 也不发给模型——修在控件层，一处同时覆盖发起页与会话页两个消费点。
    m_textEdit = new PlainPasteTextEdit(this);
    new FluScrollDelegate(m_textEdit); // 仅需 parent 联动滚轮行为，无需持有引用
    m_textEdit->setObjectName("textEdit");
    // noqss 对齐批：原 #textEdit{border: 1px solid transparent} 以透明边框压掉
    // QTextEdit 默认浮雕框，QSS 退役后显式去框，观感等价
    m_textEdit->setFrameShape(QFrame::NoFrame);
    // 空态引导：此前输入框无 placeholder，而空态引导卡在首条消息后即永久隐藏，
    // 新用户没有任何「这里能打字 / Enter 发送」的提示（Enter 与 Shift+Enter 的分工
    // 只藏在右键菜单与提交说明里）。文案在构造期取 tr()，与 language 键同语义。
    // s18.6 把图片入口也写进这里：粘贴/拖拽没有按钮，不写在框上就没人知道能做这件事。
    // 色值：原 QSS placeholder-text-color 退役后改走 palette 的 PlaceholderText
    // 角色（followTheme 首刷设置；QSS 在场时会被 re-polish 覆盖的旧障碍已随 QSS 消失）
    m_textEdit->setPlaceholderText(
        tr("输入消息，Enter 发送，Shift+Enter 换行；可粘贴或拖入图片"));
    m_textEdit->setContextMenuPolicy(Qt::CustomContextMenu);
    m_textEdit->installEventFilter(this);
    // s18.6 图片入口：剪贴板与拖拽两条路都在 PlainPasteTextEdit 里判定，落到这里入队。
    // 本控件不碰 QTextEdit 的文档——图进文档只会得到一串占位符，而发送口取的是纯文本。
    m_textEdit->setImageSink([this](const QList<ImageAttach::Pending> &images) {
        addPendingImages(images);
    });
    vMainLayout->addWidget(m_textEdit);

    connect(m_textEdit, &QTextEdit::customContextMenuRequested, this, [this](const QPoint &pos) {
        auto menu = new FluPMenu(this);

        auto addEditAction = [menu](FluAwesomeType icon, const QString &text, const QKeySequence &shortcut,
                                    bool enabled, const std::function<void()> &handler) {
            auto action = new FluAction(icon, text, menu);
            action->setShortcut(shortcut);
            action->setEnabled(enabled);
            menu->addAction(action);
            QObject::connect(action, &QAction::triggered, menu, handler);
        };

        // i18n 第八轮：右键菜单源文本统一为中文（每次弹出重建，无需 LanguageChange 处理）
        addEditAction(FluAwesomeType::Undo, tr("撤销"), QKeySequence::Undo,
                      m_textEdit->document()->isUndoAvailable(), [this]() { m_textEdit->undo(); });
        addEditAction(FluAwesomeType::Redo, tr("重做"), QKeySequence::Redo,
                      m_textEdit->document()->isRedoAvailable(), [this]() { m_textEdit->redo(); });
        menu->addSeparator();
        addEditAction(FluAwesomeType::Cut, tr("剪切"), QKeySequence::Cut,
                      m_textEdit->textCursor().hasSelection(), [this]() { m_textEdit->cut(); });
        addEditAction(FluAwesomeType::Copy, tr("复制"), QKeySequence::Copy,
                      m_textEdit->textCursor().hasSelection(), [this]() { m_textEdit->copy(); });
        // s18.6：准入判据交回控件自己问（canAcceptMimeData 与真粘贴同一条口）。
        // 此前这里裸写 hasText()，图片载荷进来菜单项是灰的、Ctrl+V 却有效——两条路必须同判据。
        addEditAction(FluAwesomeType::Paste, tr("粘贴"), QKeySequence::Paste,
                      m_textEdit->canAcceptMimeData(QApplication::clipboard()->mimeData()),
                      [this]() { m_textEdit->paste(); });
        addEditAction(FluAwesomeType::SelectAll, tr("全选"), QKeySequence::SelectAll,
                      !m_textEdit->toPlainText().isEmpty(), [this]() { m_textEdit->selectAll(); });

        menu->exec(m_textEdit->mapToGlobal(pos));
        menu->deleteLater();
    });

    auto toolSetsLayout = new QHBoxLayout();
    vMainLayout->addLayout(toolSetsLayout);
    toolSetsLayout->setContentsMargins(0, 0, 0, 0);
    // 与消息列同栏间隙单源（P2-D3）：15 此前在 ChatSessionPage 两处与本行各抄一遍
    toolSetsLayout->setSpacing(LayoutConst::kColGap);
    toolSetsLayout->setAlignment(Qt::AlignRight);

    // 模型下拉框：FluComboBox 自带三主题 QSS 与 hover/pressed 态，弹层为 FluIndicatorRoundMenu
    // （当前项左侧画主题色选中标识竖条，WinUI ComboBox 观感）；高度 30 与 SendMsgButton 同高
    m_modelComboBox = new FluComboBox(this);
    // 清单取一次复用（理由见 modelCandidates）：显示文本进下拉、ref 进平行数组 m_modelRefs，
    // 按 index 对齐。FluComboBox 无 itemData，选择身份只能存控件侧（B 方案）。
    const QList<ModelOption> modelList = modelCandidates();
    QStringList modelDisplays;
    modelDisplays.reserve(modelList.size());
    m_modelRefs.reserve(modelList.size());
    for (const ModelOption &opt : modelList)
    {
        modelDisplays.append(opt.display);
        m_modelRefs.append(opt.ref);
    }
    m_modelComboBox->addItems(modelDisplays);
    m_modelDisplays = modelDisplays; // 早退判据的基线（见 reloadModelOptions）
    m_modelComboBox->setFixedWidth(modelComboWidth(modelDisplays)); // 占位宽随清单最长显示名自适应，理由见 modelComboWidth
    // B 方案：每项挂全文 tooltip——宽度上限截断长名时，悬停仍能看到完整「providerName/裸名」
    for (int i = 0; i < modelDisplays.size(); ++i)
        m_modelComboBox->setItemToolTip(i, modelDisplays.at(i));
    // 配置驱动：弹层展开前重读清单（事件过滤器早于控件处理），改完 config.json
    // 不必重启即可在下拉里选中新加的模型；清单未变时 reloadModelOptions 整体早退。
    // 钩子必须同时挂在两个子按钮上：FluComboBox 不是 QComboBox，整块可视区被
    // m_textBtn(stretch=1) + m_iconBtn(24x24) 铺满（构造期 addWidget 时 reparent 到 combo），
    // 鼠标按下投递到子按钮并被 QPushButton 接受、不向父件传播，只装在 combo 自身的过滤器
    // 收不到——仅点到 combo 那 3px 边距才碰巧触发。这正是「设置页拉取模型后，会话页下拉
    // 仍是旧清单」的根因；combo 自身那份保留，继续覆盖键盘路径与边距点击。
    m_modelComboBox->installEventFilter(this);
    m_modelComboBox->getTextBtn()->installEventFilter(this);
    m_modelComboBox->getIconBtn()->installEventFilter(this);
    toolSetsLayout->addWidget(m_modelComboBox);

    m_sendMsgButton = new SendMsgButton(this);
    toolSetsLayout->addWidget(m_sendMsgButton);

    connect(m_sendMsgButton, &QPushButton::clicked, this, [this]() {
        // 停止形态单源判定走 m_turnBusy（与钮视觉形态同一驱动）：运行中点击只发中止，
        // 绝不把输入框残留文本当消息发出；空闲态维持原发送逻辑
        if (m_turnBusy)
        {
            emit stopRequested();
            return;
        }
        if (!m_textEdit->toPlainText().trimmed().isEmpty() || !m_pendingImages.isEmpty())
            emitSend();
    });

    // 用户改选 → 对外广播（B 方案：广播的是 **ref** 不是显示文本）。弹层触发 setCurrentIndex
    // → currentIndexChanged，从平行数组反查 ref；程序化路径在 setCurrentModel 内抑制信号，不回环。
    connect(m_modelComboBox, &FluComboBox::currentIndexChanged, this,
            [this](int index) {
                if (index >= 0 && index < m_modelRefs.size())
                    emit modelChanged(m_modelRefs.at(index));
            });

    // FluComboBox 构造未自连 themeChanged（仅其弹层自连），主题切换时需单独重刷控件本体；
    // 作为 refresh 回调尾部一并执行（原对 m_modelComboBox 的独立 connect 一并收敛，
    // 连接以本控件为 context，combo 随父销毁，生命周期等价）。
    // noqss 对齐批：ChatMsgEdit.qss 退役——外壳底/边框/焦点态由 paintEvent 自绘
    //（ThemeColors::pageBg + 文件内 chatEditLook），#textEdit 四态色迁 palette：
    // 底色、文字、placeholder、禁用字色；禁用底色显式同正常底（用户裁决：不压底）。
    ThemeAware::followTheme(this, [this] {
        const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
        const ChatEditLook look = chatEditLook(theme);
        const QColor bg = ThemeColors::pageBg(theme); // 与原 ChatMsgEdit.qss 同值同源
        QPalette pal = m_textEdit->palette();
        pal.setColor(QPalette::Base, bg);
        pal.setColor(QPalette::Text, look.text);
        pal.setColor(QPalette::PlaceholderText, look.placeholder);
        // 禁用态（turn busy）自动取 Disabled 组：只降一档字色，底色与 placeholder 不变
        pal.setColor(QPalette::Disabled, QPalette::Base, bg);
        pal.setColor(QPalette::Disabled, QPalette::Text, look.disabledText);
        pal.setColor(QPalette::Disabled, QPalette::PlaceholderText, look.placeholder);
        m_textEdit->setPalette(pal);
        update(); // 外壳底/边框重绘（焦点态边框色在 paintEvent 按 m_focused 现取）
        m_modelComboBox->onThemeChanged();
    });

    // s18.10 输入框 `/` 命令补全：文本与光标变化都重算候选（判据在纯头 SlashCompletion.h）
    connect(m_textEdit, &QTextEdit::textChanged, this, [this] { refreshSlashCompletion(); });
    connect(m_textEdit, &QTextEdit::cursorPositionChanged, this, [this] { refreshSlashCompletion(); });
}

void ChatMsgEdit::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    const ChatEditLook look = chatEditLook(theme);
    // 原样式表：底 = #textEdit 底（与 BasePage.qss 同值，单源 pageBg），2px 边框
    // 常态 rgba 低对比/焦点态主题强调色，圆角 10（ChatMsgEdit.qss）
    painter.setPen(QPen(m_focused ? look.focusedBorder : look.border, kChatEditBorderW));
    painter.setBrush(ThemeColors::pageBg(theme));
    painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), kChatEditRadius, kChatEditRadius);
}

ChatMsgEdit::~ChatMsgEdit()
{
    // 弹窗在 showAbove 里被重挂到顶层窗口下（覆盖层，不随本控件自动销毁）——这里显式回收
    delete m_slashPopup;
    m_slashPopup = nullptr;
}

void ChatMsgEdit::setCurrentModel(const QString &model)
{
    // 不在清单内回落默认项（AgentConst::defaultModel()：config.json 的 defaultModel 键，
    // 未配置即生效清单首项）；blockSignals 抑制 currentIndexChanged，
    // 程序化设置不对外回环 emit modelChanged。
    // model 是 ref（或 legacy 裸名）：findOptionIndex 先精确匹配 ref、再按裸名兜底，兜底走
    // routeRef 取表序首条（与发请求时同一张表，否则下拉显示选中甲家而实际打到乙家）。
    const QList<ProviderSpec::Provider> providers =
        ProviderSpec::parseProviders(AppSettings::value(ProviderSpec::kProvidersKey));
    int index = findOptionIndex(m_modelRefs, providers, model);
    if (index < 0)
        index = findOptionIndex(m_modelRefs, providers, AgentConst::defaultModel());
    if (index < 0)
        index = 0; // 默认项也不在清单内（配置写坏的极端情形）：取首项保底
    m_modelComboBox->blockSignals(true);
    m_modelComboBox->setCurrentIndex(index);
    m_modelComboBox->blockSignals(false);
}

QString ChatMsgEdit::currentModel() const
{
    // B 方案：返回 **ref**（选择身份），不是显示文本。下标越界（空清单）返回空串。
    const int index = m_modelComboBox->currentIndex();
    if (index >= 0 && index < m_modelRefs.size())
        return m_modelRefs.at(index);
    return QString();
}

// 重读 config.json 的可选模型清单并原地刷新下拉项（配置化改造的核心收益：改完配置
// 不必重启即可选新模型）。清单未变则整体早退——不动弹层、不发信号，避免每次点击都
// 重建 item 列表与无谓的 currentIndexChanged 广播；原选中项被配置移除时回落默认项，
// 并对外 emit modelChanged 同步后端（否则 UI 显示与实际请求模型分叉）。
// B 方案：比对与保持选中都按 **ref**（选择身份），不是显示文本。
void ChatMsgEdit::reloadModelOptions()
{
    QList<ProviderSpec::Provider> providers;
    const QList<ModelOption> options = modelCandidates(&providers);
    QStringList newRefs;
    QStringList newDisplays;
    newRefs.reserve(options.size());
    newDisplays.reserve(options.size());
    for (const ModelOption &opt : options)
    {
        newRefs.append(opt.ref);
        newDisplays.append(opt.display);
    }
    // 早退判据同时比 ref 与 display：只比 ref 时，改服务商显示名（id 不变→ref 逐字不变）
    // 会整段早退，下拉文本/tooltip/占位宽全不刷新，而侧栏现读已换新名——两处显示口径分叉。
    if (newRefs == m_modelRefs && newDisplays == m_modelDisplays)
        return; // 清单未变：整体早退

    // 清单变了才重算占位宽：配置里新写长的模型名不再被固定宽截断
    m_modelComboBox->setFixedWidth(modelComboWidth(newDisplays));

    const QString keep = currentModel(); // 当前选中项的 ref（重建后保持选中）
    m_modelComboBox->blockSignals(true);
    m_modelComboBox->clear();
    m_modelComboBox->addItems(newDisplays);
    for (int i = 0; i < newDisplays.size(); ++i)
        m_modelComboBox->setItemToolTip(i, newDisplays.at(i));
    m_modelRefs = newRefs;
    m_modelDisplays = newDisplays;
    int index = findOptionIndex(m_modelRefs, providers, keep);
    if (index < 0)
        index = findOptionIndex(m_modelRefs, providers, AgentConst::defaultModel());
    m_modelComboBox->setCurrentIndex(index < 0 ? 0 : index);
    m_modelComboBox->blockSignals(false);
    if (currentModel() != keep)
        emit modelChanged(currentModel());
}

void ChatMsgEdit::setTurnBusy(bool busy)
{
    // 本会话回合态唯一禁用来源（异步化 P4 起；宿主页面接 runningChanged 直连注入）；
    // 同值早退防噪声刷新。禁用面：输入框（Enter 发送在禁用控件上天然关闭）；发送钮不再
    // 禁用而是随 busy 切停止/发送形态（见 applyBusyState）；模型下拉不禁（改选只写成员不发起请求）
    if (m_turnBusy == busy)
        return;
    m_turnBusy = busy;
    applyBusyState();
}

void ChatMsgEdit::focusInput()
{
    // 运行中输入框处于禁用态（setTurnBusy），禁用控件拿焦点无意义且会打断
    // 「停止」钮的键盘操作，此处直接跳过
    if (m_turnBusy || !m_textEdit)
        return;
    m_textEdit->setFocus(Qt::OtherFocusReason);
}

void ChatMsgEdit::focusSendButton()
{
    // 与 focusInput 互补（见 .h 分工说明）：本方法专供「回合内」的焦点归位——
    // 权限卡裁决后两钮禁用、焦点悬空，而回合仍在跑、输入框禁用，
    // 此时钮是唯一可交互控件（停止形态），Enter 即中止。
    // 空闲态也允许调用（钮恒可点），不做 m_turnBusy 早退。
    if (m_sendMsgButton)
        m_sendMsgButton->setFocus(Qt::OtherFocusReason);
}

void ChatMsgEdit::setText(const QString &text)
{
    // P1-9 空态引导回填入口：示例提示 chip 点击后整段替换输入内容。
    // 用 setPlainText 而非 insert：chip 语义是「给我一个起点草稿」，不是往用户已打的
    // 半截稿子里插一段——追加会把两次点击的文案粘成一句不通的话。
    if (m_textEdit)
    {
        m_textEdit->setPlainText(text);
        // 光标落到文末：chip 文案常以「：」或占位结尾，用户接着打字不必先按 End
        m_textEdit->moveCursor(QTextCursor::End);
    }
}

void ChatMsgEdit::applyBusyState()
{
    m_textEdit->setEnabled(!m_turnBusy);
    // 「运行中缺停止入口」修复：发送钮不再随 busy 禁用，而是切成停止形态
    // （切成停止形态 + 实心红底），点击走 stopRequested 分支；空闲恢复发送形态。
    // 输入框禁用口径不变（Enter 发送在禁用控件上天然收不到键事件）；模型下拉不禁
    m_sendMsgButton->setStopMode(m_turnBusy);
    // tooltip 与无障碍名由 SendMsgButton::setStopMode 按形态单源维护（P1-B）：
    // 原先在这里再设一次，既双源、又因首次 setTurnBusy(false) 同值早退而漏设
    if (m_turnBusy)
        hideSlashCompletion(); // 回合运行中禁用输入框：补全弹窗一并收起，免得浮在禁用框上
}

// ---- s18.10 输入框 `/` 命令补全 ----

void ChatMsgEdit::refreshSlashCompletion()
{
    // 补全替换期间的同步信号不重算（否则替换完立刻又弹一次）
    if (m_acceptingCompletion)
        return;
    if (!m_textEdit || m_turnBusy)
    {
        hideSlashCompletion();
        return;
    }
    const QString text = m_textEdit->toPlainText();
    const int cursorPos = m_textEdit->textCursor().position();
    const SlashCompletion::Context ctx = SlashCompletion::context(text, cursorPos);
    if (!ctx.active)
    {
        hideSlashCompletion();
        return;
    }

    if (!m_slashPopup)
    {
        m_slashPopup = new SlashCommandPopup(this);
        connect(m_slashPopup, &SlashCommandPopup::accepted, this,
                [this](const QString &name) { acceptSlashCompletion(name); });
    }
    // 弹窗每次从隐藏到显示时重扫 commands 目录：新加的 .md 不必重启就能补全
    // （与 AgentLoop::run 入口重扫同口径）。弹窗可见期间复用上次结果，不每键扫盘。
    if (!m_slashPopup->isVisible())
        m_slashCandidates =
            SlashCompletion::candidates(CommandCatalog::scanDir(LitePaths::commandsDir()));

    // 前缀无匹配时回落显示全部候选而非隐藏（判据在纯头 filterOrAll）：中文 IME 会把
    // 字母转成汉字前缀（真机实测 /h 上屏成 /好 → filtered=0 → 菜单消失，用户的感知
    // 就是「敲 / 没有菜单」），保持菜单让用户 ↑↓ 选择；空格进参数区/Esc/失焦才收起
    const QVector<SlashCompletion::Candidate> filtered =
        SlashCompletion::filterOrAll(m_slashCandidates, ctx.prefix);
    if (filtered.isEmpty())
    {
        hideSlashCompletion();
        return;
    }
    m_slashPopup->setCandidates(filtered);
    m_slashPopup->showAbove(m_textEdit);
}

void ChatMsgEdit::acceptSlashCompletion(const QString &name)
{
    if (!m_textEdit || name.isEmpty())
        return;
    const QString text = m_textEdit->toPlainText();
    const int cursorPos = m_textEdit->textCursor().position();
    const SlashCompletion::Context ctx = SlashCompletion::context(text, cursorPos);
    if (!ctx.active)
    {
        hideSlashCompletion();
        return;
    }
    const SlashCompletion::Applied applied = SlashCompletion::apply(text, ctx, name);

    // 用 QTextCursor 整段替换而非 setPlainText：后者会清空撤销栈（补全后 Ctrl+Z 撤不回去）。
    // 文本与光标位置都取纯头 apply 的结果（单源），不在这里另拼一份串。
    m_acceptingCompletion = true;
    QTextCursor cursor(m_textEdit->document());
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.insertText(applied.text);
    cursor.endEditBlock();
    QTextCursor caret = m_textEdit->textCursor();
    caret.setPosition(applied.cursorPos);
    m_textEdit->setTextCursor(caret);
    m_acceptingCompletion = false;

    hideSlashCompletion();
    m_textEdit->setFocus();
}

void ChatMsgEdit::hideSlashCompletion()
{
    if (m_slashPopup && m_slashPopup->isVisible())
        m_slashPopup->hide();
}

// ---- s18.6 图片输入批 ----

void ChatMsgEdit::emitSend()
{
    const QString text = m_textEdit->toPlainText().trimmed();
    if (text.isEmpty() && m_pendingImages.isEmpty())
        return;

    // 先清空再 emit：宿主在槽里可能同步开回合（setTurnBusy → 输入框禁用），
    // 若把清空放在 emit 之后，槽内异常或重入会把这批图留在队列里、下一轮重复附带。
    const QList<ImageAttach::Pending> images = m_pendingImages;
    hideSlashCompletion(); // s18.10 发送即收起补全弹窗（clear 的 textChanged 也会兜一次）
    m_textEdit->clear();
    clearPendingImages();
    emit sendMessage(text, images);
}

void ChatMsgEdit::hideEvent(QHideEvent *event)
{
    // 页面切走/控件隐藏：覆盖层弹窗挂在顶层窗口下，不随本控件自动隐藏，必须显式收起
    hideSlashCompletion();
    FluWidget::hideEvent(event);
}

void ChatMsgEdit::addPendingImages(const QList<ImageAttach::Pending> &incoming)
{
    QString hint;
    for (const ImageAttach::Pending &pending : incoming) {
        switch (ImageAttach::rejectReason(pending.bytes, m_pendingImages.size())) {
        case ImageAttach::Reject::TooLarge:
            // 报「已拒收」而不是默默少一张：用户看得见自己贴的东西去哪了
            hint = tr("图片超过 %1 MB，已拒收")
                       .arg(qMax(1, static_cast<int>(AgentConst::kImageMaxBytes
                                                     / (1024 * 1024))));
            continue;
        case ImageAttach::Reject::TooMany:
            hint = tr("一条消息最多 %1 张图，超出的已丢弃").arg(AgentConst::kImageMaxPerMessage);
            continue;
        case ImageAttach::Reject::UnsupportedType:
            hint = tr("只支持 PNG / JPEG / GIF / WebP / BMP，已拒收");
            continue;
        case ImageAttach::Reject::None:
            break;
        }
        m_pendingImages.append(pending);
    }
    m_attachHint->setText(hint);
    m_attachHint->setVisible(!hint.isEmpty());
    rebuildAttachRow();
}

void ChatMsgEdit::clearPendingImages()
{
    m_pendingImages.clear();
    m_attachHint->clear();
    m_attachHint->setVisible(false);
    rebuildAttachRow();
}

void ChatMsgEdit::rebuildAttachRow()
{
    // 整体重建而非增删单个：芯片数封顶 4，重排成本可忽略，而「索引一致性」这类
    // bug（删第 2 张结果移除了第 3 张）正是这种手工同步最容易犯的。
    QLayoutItem *item = nullptr;
    while ((item = m_attachStrip->takeAt(0)) != nullptr) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    for (int index = 0; index < m_pendingImages.size(); ++index) {
        const ImageAttach::Pending &pending = m_pendingImages.at(index);
        auto *chip = new FluPushButton(m_attachRow);
        chip->setObjectName("attachChip");
        chip->setToolTip(tr("%1 · %2 KB · 点击移除")
                             .arg(pending.name())
                             .arg(pending.bytes.size() / 1024));
        const int side = UiScale::scaled(LayoutConst::kAttachChipSize);
        chip->setFixedSize(side, side);
        chip->setIconSize(QSize(UiScale::scaled(36), UiScale::scaled(36)));

        QPixmap thumbnail;
        if (thumbnail.loadFromData(pending.bytes) && !thumbnail.isNull()) {
            chip->setIcon(QIcon(thumbnail.scaled(
                chip->iconSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        } else {
            // 解不出来也要有个可点的位：发布包的 plugins/imageformats 实测缺 qwebp
            // （本地 75 条目 vs CI 69 的那 6 枚差值里就有它），WebP 缩略图会落空，
            // 但字节本身照样能发给模型——不能因为画不出图就说这张没附上。
            chip->setText(tr("图%1").arg(index + 1));
        }

        connect(chip, &QPushButton::clicked, this, [this, index]() {
            if (index >= m_pendingImages.size())
                return; // 理论上不会发生（每次变更整体重建），留着防日后改成增量维护
            m_pendingImages.removeAt(index);
            rebuildAttachRow();
        });
        m_attachStrip->addWidget(chip);
    }

    // 刻意**不挂**「清除」钮（用户裁决）：删最后一张之后紧接着再按一次删除键就清空了，
    // 一行里多一个按钮只会把芯片挤走、并让「清空」这件事有两个入口。
    // 键盘侧的删除判据见 eventFilter 的 Key_BackSpace / Key_Delete 分支。

    m_attachRow->setVisible(!m_pendingImages.isEmpty() || m_attachHint->isVisible());
    applyColumnHeight();
}

void ChatMsgEdit::applyColumnHeight()
{
    // 无图 = 原值 100（本批对既有视觉零改动）；有图才把图片条那一行还回来
    setMaximumHeight(UiScale::scaled(
        m_pendingImages.isEmpty() ? 100 : 100 + LayoutConst::kAttachRowExtraHeight));
}

bool ChatMsgEdit::eventFilter(QObject *watched, QEvent *event)
{
    // 模型下拉：鼠标按下/键盘展开弹层前先重读配置清单（过滤器早于控件处理，
    // 刷新发生在弹层构建之前，用户展开即见最新配置；清单未变则早退无副作用）。
    // 判据必须一并认那两个子按钮：FluComboBox 的可视区被 m_textBtn(stretch=1) +
    // m_iconBtn(24x24) 铺满，鼠标按下投递到子按钮并被 QPushButton 接受、不向父件传播，
    // 只判 combo 自身就收不到绝大多数点击——「设置页拉取模型后会话页下拉不更新」即此因。
    // 不改成连 FluComboBox::clicked()：vendor 构造期已先连了开弹层的 lambda，后连的槽
    // 只会在弹层显示之后跑，刷新晚一拍。
    // m_modelComboBox 判空不可省：本控件的过滤器有两处安装点，m_textEdit 那份在构造早期
    // （见构造函数内 installEventFilter 顺序）就先于 m_modelComboBox 创建生效，且
    // watched == m_modelComboBox 这种比较对空指针是安全的、而解引用不是。
    // 事件类型放最前短路：这份过滤器同时装在 m_textEdit 上，FocusIn/FocusOut、InputMethod、
    // 光标移动等高频事件都从本函数过，先判类型可让绝大多数事件零跨 TU 调用即出局
    //（getTextBtn/getIconBtn 定义在 FluComboBox.cpp、非头文件内联，每次都是真调用）。
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::KeyPress) &&
        m_modelComboBox &&
        (watched == m_modelComboBox || watched == m_modelComboBox->getTextBtn() ||
         watched == m_modelComboBox->getIconBtn()))
    {
        reloadModelOptions();
    }
    if (watched == m_textEdit)
    {
        if (event->type() == QEvent::InputMethod)
        {
            auto imeEvent = static_cast<QInputMethodEvent *>(event);
            // IME 组合态旗标（P0-1）：预编辑串非空 = 候选未上屏 = 组合中。
            // 只记录不拦截——事件必须继续交给 QTextEdit，否则候选词根本没法上屏。
            m_imeComposing = !imeEvent->preeditString().isEmpty();
            // 中文 IME 会把 `/` 键转成**全角顿号「、」**上屏（微软拼音/搜狗的中文标点默认
            // 映射，实测 text=「、」cursor=1）——用户此刻想要的是斜杠命令补全，不是顿号。
            // 故空输入框（trimmed，即光标在消息开头）收到「、」/「／」提交时改写为半角 '/'
            // 并立即触发补全刷新；输入框已有正文时不拦（那时顿号就是正常标点）。
            if (!m_imeComposing && m_textEdit->toPlainText().trimmed().isEmpty())
            {
                const QString commit = imeEvent->commitString();
                if (commit == QStringLiteral("、") || commit == QStringLiteral("／"))
                {
                    QTextCursor cursor = m_textEdit->textCursor();
                    cursor.beginEditBlock();
                    cursor.movePosition(QTextCursor::Start);
                    cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                    cursor.insertText(QStringLiteral("/")); // 输入框此时只有空白，整段换成 '/'
                    cursor.endEditBlock();
                    return true; // 吞掉该 IME 提交（顿号不上屏）；textChanged 随即弹出补全
                }
            }
            return false;
        }
        if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)
        {
            // 焦点态驱动外壳边框反馈（noqss 对齐批：原 focused 属性 + unpolish/polish
            // 喂 QSS 属性选择器的链路随 QSS 退役，改标志位 + update 重绘）
            m_focused = event->type() == QEvent::FocusIn;
            update();
            // 失焦显式复位旗标：组合中途被点走时，IME 未必补发空 preedit 事件，
            // 卡住的 true 会让「回来按 Enter」永远发不出去（比误发更难排查）
            if (event->type() == QEvent::FocusOut)
            {
                m_imeComposing = false;
                // 只有「焦点真的被应用内别处拿走」才收起补全弹窗。ActiveWindow 失焦是
                // **整个应用失活**（切窗口/外部窗口抢激活，IME 候选窗也走这条），此刻输入框
                // 仍是本窗口的焦点控件、回来还要继续敲——直接收就是「菜单闪一下就没了」。
                // 真机日志实锤：敲完 /v 主窗口收到 FocusOut(ActiveWindow) → 菜单被误收。
                const Qt::FocusReason reason = static_cast<QFocusEvent *>(event)->reason();
                if (reason != Qt::ActiveWindowFocusReason)
                    hideSlashCompletion();
            }
        }
        else if (event->type() == QEvent::KeyPress)
        {
            auto keyEvent = static_cast<QKeyEvent *>(event);
            // s18.10 `/` 补全弹窗的键盘导航：弹窗可见时先吃掉这几个键——不拦的话 Enter 会
            // 直接发送、Tab 会把焦点挪走、Esc 无动作。IME 组合中一律不截获（与 Enter 同卫兵）。
            if (!m_imeComposing && m_slashPopup && m_slashPopup->isVisible())
            {
                const int key = keyEvent->key();
                if (key == Qt::Key_Down)
                {
                    m_slashPopup->moveSelection(1);
                    return true;
                }
                if (key == Qt::Key_Up)
                {
                    m_slashPopup->moveSelection(-1);
                    return true;
                }
                if (key == Qt::Key_Tab)
                {
                    acceptSlashCompletion(m_slashPopup->selectedName());
                    return true;
                }
                if (key == Qt::Key_Escape)
                {
                    hideSlashCompletion();
                    return true;
                }
                if (key == Qt::Key_Return || key == Qt::Key_Enter)
                {
                    const Qt::KeyboardModifiers pure = keyEvent->modifiers() & ~Qt::KeypadModifier;
                    if (pure == Qt::NoModifier || pure == Qt::ControlModifier)
                    {
                        // 已逐字敲完整条命令名（前缀 == 选中候选）→ 不补全，放行给下面的发送分支
                        // （否则「敲完 /help 回车」得按两次）；否则先补全再让用户接着敲。
                        const SlashCompletion::Context ctx = SlashCompletion::context(
                            m_textEdit->toPlainText(), m_textEdit->textCursor().position());
                        const QString selected = m_slashPopup->selectedName();
                        if (ctx.active && selected == ctx.prefix)
                        {
                            hideSlashCompletion();
                        }
                        else
                        {
                            acceptSlashCompletion(selected);
                            return true;
                        }
                    }
                }
            }
            // s18.6 删除键退图（用户裁决：不要「清除」按钮）：输入框**空**时才接管
            // Backspace/Delete，退掉最后入队那张；有字时一律放行给 QTextEdit 正常退格——
            // 抢走有内容的退格比少一个按钮入口糟得多。删到零张即整行隐藏、高度回到原值。
            // IME 组合中不截获（与 Enter 同一条前置卫兵：此刻按键语义归输入法）。
            if (!m_imeComposing && !m_pendingImages.isEmpty()
                && (keyEvent->key() == Qt::Key_Backspace || keyEvent->key() == Qt::Key_Delete)
                && m_textEdit->toPlainText().trimmed().isEmpty())
            {
                m_pendingImages.removeLast();
                rebuildAttachRow();
                return true;
            }
            if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter)
            {
                // 输入法组合中：Enter 归输入法（提交候选），本控件一律不截获——
                // 截获会把未上屏的拼音当成品消息发出，中文用户每次敲回车都踩。
                // 旗标由上方 QEvent::InputMethod 维护（口径见该处注释）。
                if (m_imeComposing)
                    return false;

                const Qt::KeyboardModifiers pure = keyEvent->modifiers() & ~Qt::KeypadModifier;
                if (pure == Qt::ShiftModifier)
                {
                    // Shift+Enter: 插入换行，让默认处理继续
                    return false;
                }
                if (pure != Qt::NoModifier && pure != Qt::ControlModifier)
                {
                    // Alt/Meta 等组合的 Enter 语义未定义：不截获，交默认处理，
                    // 避免「任何修饰键组合都当发送」误触（原实现口径）
                    return false;
                }
                // Enter / Ctrl+Enter: 触发发送（与发送钮同一条口，附件不能只走鼠标）
                if (!m_textEdit->toPlainText().trimmed().isEmpty()
                    || !m_pendingImages.isEmpty())
                    emitSend();
                return true; // 拦截事件，不插入换行
            }
        }
    }
    return FluWidget::eventFilter(watched, event);
}
