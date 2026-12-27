#include "TodoCard.h"
#include "TodoState.h" // s18.9 渲染收口批：todo 三态归一抽头（tst_todostate 直测）

#include <QColor>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include <FluThemeUtils.h> // noqss 对齐批：refreshTheme/行三态现取主题
#include <FluUtils.h>

#include "UiScale.h" // P0 字号缩放：行高/记号位按启动倍率放大

// 行几何常量与 TodoCard.cpp 行高公式保持耦合：
//   行高 26px、列表上下边距各 4px、行间距 2px（原 QSS 注释随样式表退役，出处口径在此）
// P0：行高与记号位是「字号的从属量」——行高若写死 26px，200% 时中文上下被削；
// 故这两项统一经 UiScale::scaled 取值。
static constexpr int kRowHeight = 26;
static constexpr int kListVerticalMargin = 4;
static constexpr int kListSpacing = 2;
static constexpr int kMarkSize = 16;

static int rowHeight() { return UiScale::scaled(kRowHeight); }
static int markSize() { return UiScale::scaled(kMarkSize); }

namespace {
// ---- noqss 对齐批：TodoCard 三主题色板（1:1 翻译 stylesheet/<theme>/TodoCard.qss；
// QSS 文件随迁移退役，出处在此留档）。头部基础态无描边（原 #todoHeader 无 border 规则），
// 焦点态只用实色加深/提亮表达（P1-6 口径：引入 border 会令内容内缩抖动）。
struct TodoLook
{
    BlockHeaderLook headerBase, headerHover, headerFocus;
    QColor title; // #todoTitle 14px bold
    QColor count; // #todoCount 12px Consolas
    QColor listBg; // #todoList 淡染底（与 ToolBlock #toolOutput 同款，状态面板气质）
    QColor pendingMark, pendingText; // 待办：空心圆 + 常规灰字
    QColor activeBg, activeMark, activeText; // 进行中：琥珀实心圆 + 淡染底行 + 加粗正文
    QColor doneMark, doneText; // 已完成：绿勾（留痕绿）+ 留痕灰字
};

inline TodoLook todoLook(FluTheme theme)
{
    TodoLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.headerBase  = {QColor(43, 43, 43), QColor()};
        l.headerHover = {QColor(47, 47, 47), QColor()};
        l.headerFocus = {QColor(58, 58, 58), QColor()};
        l.title = QColor(220, 220, 220);
        l.count = QColor(153, 153, 153);
        l.listBg = QColor(255, 255, 255, 5);
        l.pendingMark = QColor(163, 163, 163); l.pendingText = QColor(153, 153, 153);
        l.activeBg = QColor(255, 196, 10, 14); l.activeMark = QColor(255, 214, 122);
        l.activeText = QColor(220, 220, 220);
        l.doneMark = QColor(108, 203, 91); l.doneText = QColor(163, 163, 163);
        break;
    case FluTheme::AtomOneDark:
        l.headerBase  = {QColor(43, 47, 55), QColor()};
        l.headerHover = {QColor(47, 51, 58), QColor()};
        l.headerFocus = {QColor(58, 63, 71), QColor()};
        l.title = QColor(210, 214, 222);
        l.count = QColor(171, 178, 191);
        l.listBg = QColor(255, 255, 255, 8);
        l.pendingMark = QColor(147, 157, 167); l.pendingText = QColor(171, 178, 191);
        l.activeBg = QColor(229, 192, 123, 14); l.activeMark = QColor(229, 192, 123);
        l.activeText = QColor(212, 216, 224);
        l.doneMark = QColor(152, 195, 121); l.doneText = QColor(147, 157, 167);
        break;
    case FluTheme::Light:
    default:
        l.headerBase  = {QColor(243, 243, 243), QColor()};
        l.headerHover = {QColor(236, 236, 236), QColor()};
        l.headerFocus = {QColor(224, 224, 224), QColor()};
        l.title = QColor(60, 60, 60);
        l.count = QColor(96, 96, 96);
        l.listBg = QColor(0, 0, 0, 8);
        l.pendingMark = QColor(92, 92, 92); l.pendingText = QColor(96, 96, 96);
        l.activeBg = QColor(194, 127, 0, 14); l.activeMark = QColor(157, 93, 0);
        l.activeText = QColor(60, 60, 60);
        l.doneMark = QColor(16, 124, 16); l.doneText = QColor(92, 92, 92);
        break;
    }
    return l;
}

// 列表面板底（文件内辅助类，刻意不带 Q_OBJECT）：原 #todoList 的 QSS 淡染底退役，
// paintEvent 现取（色值经 refreshTheme 的 setTint 注入）。
class TintedPanel : public QWidget
{
public:
    explicit TintedPanel(QWidget *parent = nullptr) : QWidget(parent) {}

    void setTint(const QColor &c) { m_bg = c; update(); }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        if (!m_bg.isValid())
            return;
        QPainter painter(this);
        painter.fillRect(rect(), m_bg);
    }

private:
    QColor m_bg;
};

// 行容器（文件内辅助类，刻意不带 Q_OBJECT）：原 #todoRow[status="active"] 的 QSS 淡染底
// 退役，active 态底由 paintEvent 按主题现取；status 动态属性保留为判定源（pending/done
// 基态即透明）。行本身直角（原 QSS 无 border-radius）。
class TodoRow : public QWidget
{
public:
    explicit TodoRow(QWidget *parent = nullptr) : QWidget(parent) {}

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        if (property("status").toString() != QLatin1String("active"))
            return;
        QPainter painter(this);
        painter.setPen(Qt::NoPen);
        painter.setBrush(todoLook(FluThemeUtils::getUtils()->getTheme()).activeBg);
        painter.drawRect(rect());
    }
};
} // namespace

TodoCard::TodoCard(QWidget *parent) : CollapsibleBlock(parent)
{
    // ---- 标题栏：[任务清单] …… [done/total] [▼]，与 ToolBlock 头部同款实色底与圆角 ----
    auto *headerLayout = initHeader("todoHeader", 12, 0, 10, 0);

    m_titleLabel = createTitleLabel("todoTitle");
    m_titleLabel->setText(tr("任务清单"));

    // 计数标签为本类独有件，不进基类装配管线
    m_countLabel = new QLabel(m_header);
    m_countLabel->setObjectName("todoCount");

    m_arrowLabel = createGlyphLabel("todoArrow");

    headerLayout->addWidget(m_titleLabel);
    headerLayout->addStretch(1);
    headerLayout->addWidget(m_countLabel);
    headerLayout->addWidget(m_arrowLabel);

    // ---- 列表区：QScrollArea 承载行容器，超上限内部滚动 ----
    // 基类装配：NoFrame / 横条恒关 / 竖条按需 + stackUnder 头部之下 + 点击过滤 + 最小高度
    m_scroll = initScrollContent("todoScroll");
    // noqss 对齐批：原 #todoScroll{background transparent} QSS 退役——viewport 默认按
    // palette Base 填白底，须显式关闭透出卡片底
    m_scroll->viewport()->setAutoFillBackground(false);

    m_list = new TintedPanel(m_scroll);
    m_list->setObjectName("todoList"); // 淡染底见文件内 TintedPanel（noqss，refreshTheme 注入）
    m_listLayout = new QVBoxLayout(m_list);
    m_listLayout->setContentsMargins(0, kListVerticalMargin, 0, kListVerticalMargin);
    m_listLayout->setSpacing(kListSpacing);
    m_scroll->setWidget(m_list);
    // QScrollArea::setWidget 强制 content widget autofill（背景 = palette Window 色），
    // 不关会在淡染面板底上叠一层 Window 色差（同侧栏 inner 的真机回归根因）
    m_list->setAutoFillBackground(false);
    m_scroll->setWidgetResizable(true); // 行容器随视口取宽，自然高度超出视口时纵向滚动

    // 限高走基类默认策略（expandedHeightCap 返回此值），单源引用常量
    m_maxExpandedHeight = kMaxListHeight;

    // 主题装配：基类 initTheme 委托 ThemeAware::followTheme —— refreshTheme 首刷（头部
    // 三态色板 + 列表面板/行三态配色，构造尾调用虚派发安全）+ refreshIcons 首刷 +
    // themeChanged 订阅重放；noqss 对齐批：原 bind 的 QSS 链路（三态颜色全部由 QSS
    // 属性选择器控制）退役，色板 todoLook 单源
    initTheme();

    // 快照卡形态：与 Thinking/Tool 同款 initCollapsed——默认折叠 32px 留痕条。
    // 会话页灌入快照后即冻结；头部 done/total 计数传达进度，点击展开回看当时态；
    // 实时最新观看职能已迁右侧侧栏「任务清单」节
    initCollapsed();
}

void TodoCard::changeEvent(QEvent *event)
{
    // i18n 第八轮：常驻卡片标题重译（Qt 按控件逐个投递 LanguageChange）
    if (event->type() == QEvent::LanguageChange)
        m_titleLabel->setText(tr("任务清单"));
    CollapsibleBlock::changeEvent(event);
}

void TodoCard::setTodos(const QJsonArray &todos)
{
    setVisible(!todos.isEmpty()); // 空列表整卡收起：保留挂载位，等待下次出现

    rebuildRows(todos);

    // 头部完成计数（done/total），朴素呈现，语义在 tooltip
    m_countLabel->setText(QStringLiteral("%1/%2").arg(m_doneCount).arg(m_totalCount));
    m_countLabel->setToolTip(tr("已完成 %1/%2").arg(m_doneCount).arg(m_totalCount));

    scheduleMeasure(); // 下一帧按最终宽度/行高同步高度并平滑跟到位移动画
}

void TodoCard::rebuildRows(const QJsonArray &todos)
{
    clearRows();

    m_totalCount = todos.size();
    m_doneCount = 0;

    for (const QJsonValue &value : todos)
    {
        const QJsonObject obj = value.toObject();
        const QString text = obj.value(QLatin1String("content")).toString();

        // 三态归一单源（TodoState.h）：in_progress→active、completed→done、其余 pending——
        // 记号字形与行状态字符串与 SessionSidebar 同源
        const TodoState::Normalized n =
            TodoState::normalize(obj.value(QLatin1String("status")).toString());
        if (n.done)
            m_doneCount++;
        const QString rowStatus = n.state;

        auto *row = new QWidget(m_list);
        row->setObjectName("todoRow");
        row->setProperty("status", rowStatus);
        row->setFixedHeight(rowHeight());
        row->setToolTip(text);

        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(10, 0, 10, 0);
        rowLayout->setSpacing(8);

        // 状态记号：文本字形（○ 待办 / ● 进行中 / ✓ 完成），颜色由 QSS 行状态选择器控制
        auto *mark = new QLabel(row);
        mark->setObjectName("todoMark");
        mark->setFixedSize(markSize(), markSize());
        mark->setAlignment(Qt::AlignCenter);
        mark->setText(n.mark);

        auto *textLabel = new QLabel(row);
        textLabel->setObjectName("todoText");
        textLabel->setTextInteractionFlags(Qt::NoTextInteraction);

        rowLayout->addWidget(mark);
        rowLayout->addWidget(textLabel, 1);
        m_listLayout->addWidget(row);

        m_rows.append(Row{row, textLabel, text});
    }

    refreshRowTexts();
    updateGeometry();
    // noqss 对齐批：行是动态重建件，重建尾部补一次配色收口（新行即时着色，与主题切换
    // 重放共用同一函数）
    refreshRowsTheme();
}

void TodoCard::refreshTheme()
{
    // noqss 对齐批：TodoCard.qss 退役——头部三态色板（基础态无描边、focus 只用实色加深
    // 的 P1-6 口径原样保留）+ 标题/计数 + 列表面板底 + 行三态，全部按主题现取（todoLook 单源）
    const TodoLook look = todoLook(FluThemeUtils::getUtils()->getTheme());
    m_header->setLookFn([look](BlockHeader::State state) {
        switch (state)
        {
        case BlockHeader::State::Focus: return look.headerFocus;
        case BlockHeader::State::Hover: return look.headerHover;
        case BlockHeader::State::Base:  return look.headerBase;
        }
        return look.headerBase;
    });
    m_header->setCornerRadius(0); // 原 #todoHeader 无 border-radius（直角，与家族另两块不同）
    styleLabel(m_titleLabel, look.title, 14, true);
    styleLabel(m_countLabel, look.count, 12, false,
               {QStringLiteral("Consolas"), QStringLiteral("Courier New")});
    static_cast<TintedPanel *>(m_list)->setTint(look.listBg);
    refreshRowsTheme();
}

void TodoCard::refreshRowsTheme()
{
    const TodoLook look = todoLook(FluThemeUtils::getUtils()->getTheme());
    for (const Row &row : m_rows)
    {
        const QString status = row.widget->property("status").toString();
        const bool active = status == QLatin1String("active");
        const bool done = status == QLatin1String("done");
        const QColor markColor = active ? look.activeMark : done ? look.doneMark : look.pendingMark;
        const QColor textColor = active ? look.activeText : done ? look.doneText : look.pendingText;
        // 行内记号位经 findChild 取（Row 结构刻意只存文本 label——原实现同样不持它）
        if (QLabel *mark = row.widget->findChild<QLabel *>(QStringLiteral("todoMark")))
            styleLabel(mark, markColor, 12, false);
        // active 态正文加粗（原 QSS font-weight: bold 只上进行中行）
        styleLabel(row.textLabel, textColor, 13, active);
        row.widget->update(); // TodoRow 淡染底 paintEvent 现取，触发重绘
    }
}

void TodoCard::clearRows()
{
    for (const Row &row : m_rows)
        delete row.widget; // 同时从列表布局摘除
    m_rows.clear();
}

QString TodoCard::elidedFor(const Row &row, int avail) const
{
    QFontMetrics fm(row.textLabel->font());
    return fm.elidedText(row.fullText, Qt::ElideRight, avail);
}

void TodoCard::refreshRowTexts()
{
    // 行可用宽 = 视口宽 - 行左侧透明描边 2 - 行边距 10+10 - 记号位 - 间距 8 - 余量 2
    // （记号位随字号倍率放大，故取 markSize() 而非裸 16，否则省略宽会算偏、文字溢出被裁）
    const int avail = qMax(40, m_scroll->viewport()->width() - (2 + 10 + markSize() + 8 + 10 + 2));
    for (const Row &row : m_rows)
        row.textLabel->setText(elidedFor(row, avail));
}

void TodoCard::refreshIcons()
{
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    m_arrowLabel->setPixmap(FluIconUtils::getFluentIconPixmap(
        m_expanded ? FluAwesomeType::ChevronUp : FluAwesomeType::ChevronDown, theme, 14, 14));
}

void TodoCard::scheduleMeasure()
{
    // 不复用基类实现的动画守卫：该守卫防的是流式 token 风暴下"动画中途重测覆盖
    // 终点回弹"；本类测量即重定向动画（measureContent 直接 startHeightAnimation），
    // 动画中途来新数据若被守卫拦下，终点仍按旧行数计算，行会被裁剪。
    // 触发源均为低频用户事件（setTodos/块宽变化），无风暴风险。
    // 不能以 &CollapsibleBlock::measureContent 取基类 protected 成员（C2248），
    // 用 lambda 经 this 虚派发落到本类 measureContent
    QTimer::singleShot(0, this, [this] { measureContent(); });
}

void TodoCard::measureContent()
{
    // 列表自然高度纯由行数决定（单行等高，无需文档测量）；封顶后滚动条占据的宽度
    // 由 QScrollArea 自行处理，行省略宽经 onGeometryApplied 随视口刷新
    const int n = m_rows.size();
    const int naturalHeight = n == 0
                                  ? 0
                                  : kListVerticalMargin * 2 + n * rowHeight() + (n - 1) * kListSpacing;
    m_fullContentHeight = qMin(naturalHeight, expandedHeightCap());

    // 依据当前展开态把内容高度平滑跟到新值（数量变化时的"就地刷新"动效仅此一处，克制）；
    // 目标与当前可见高度一致则无需起动画
    const int target = m_expanded ? m_fullContentHeight : 0;
    if (m_contentHeight == target)
    {
        updateGeometry();
        return;
    }
    startHeightAnimation(target);
}

void TodoCard::onGeometryApplied()
{
    // 行文本省略宽随视口变化（高度不随宽度变，无需重测/重排）
    refreshRowTexts();
}
