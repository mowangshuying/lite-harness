#include "SlashCommandPopup.h"

#include "LayoutConstants.h"
#include "LiteLog.h"
#include "ThemeAware.h"
#include "UiScale.h"

#include <FluThemeUtils.h> // noqss 对齐批：paintEvent/styleLabels 现取主题
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QVBoxLayout>

namespace {
// 行高与内边距单源：rebuildRows（行 setFixedHeight）与 showAbove（总高显式算）必须同值，
// 否则算出来的面板高度和实际行高对不上。UiScale 是启动快照，两处现取同值。
int popupRowHeight() { return UiScale::scaled(LayoutConst::kCompletionRowHeight); }
int popupPadding() { return UiScale::scaled(4); }

// ---- noqss 对齐批：SlashCommandPopup 三主题色板（1:1 翻译
// stylesheet/<theme>/SlashCommandPopup.qss；QSS 文件随迁移退役，出处在此留档）----
struct PopupLook
{
    QColor bg;          // SlashCommandPopup{background-color}
    QColor border;      // SlashCommandPopup{border: 1px solid …}
    QColor selectedRow; // #completionRow[selected="true"]{background-color}
    QColor nameText;    // #completionName{color}
    QColor descText;    // #completionDesc{color}
};

inline PopupLook popupLook(FluTheme theme)
{
    PopupLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.bg = QColor(58, 58, 58);             l.border = QColor(255, 255, 255, 70);
        l.selectedRow = QColor(74, 74, 74);    l.nameText = QColor(255, 255, 255);
        l.descText = QColor(190, 190, 190);
        break;
    case FluTheme::AtomOneDark:
        l.bg = QColor(58, 64, 74);             l.border = QColor(255, 255, 255, 70);
        l.selectedRow = QColor(76, 84, 98);    l.nameText = QColor(255, 255, 255);
        l.descText = QColor(196, 204, 214);
        break;
    case FluTheme::Light:
    default:
        l.bg = QColor(255, 255, 255);          l.border = QColor(0, 0, 0, 42);
        l.selectedRow = QColor(241, 242, 244); l.nameText = QColor(26, 26, 26);
        l.descText = QColor(104, 104, 104);
        break;
    }
    return l;
}

// 原 QSS 几何/字号常量（三主题同值）。dark/aod「面板提亮一档 + 边框加强与消息区
// 背景拉开对比」的真机修正在上述色值里原样保留
constexpr int kPopupRadius = 8; // SlashCommandPopup{border-radius}
constexpr int kRowRadius = 4;   // #completionRow{border-radius}
constexpr int kNameBasePx = 13; // #completionName{font-size}（600 字重，随行高 30→24 收窄）
constexpr int kDescBasePx = 12; // #completionDesc{font-size}（边缘文字下限）

// 代码字号第三生效面：setFont 不经 ThemeAware::bind 的 QSS 字号改写，必须自接
// 启动快照（禁现取 fontScalePercent()，登记范式同 WorkDirPathBar::secondaryPixelSize）
inline int scaledLabelPx(int basePx)
{
    return UiScale::scaledSize(basePx, UiScale::runtimeFontScalePercent());
}

// 行容器（文件内辅助类，**刻意不带 Q_OBJECT**：无信号槽省 moc；eventFilter 侧
// qobject_cast 的目标是 QWidget 基类，不受「目标类须带 Q_OBJECT」限制——坑：cast 到
// 本类才需要它）。noqss 对齐批：原 #completionRow[selected="true"] 的动态属性 +
// unpolish/polish 链路随 QSS 退役，选中底色（圆角 4）由 paintEvent 按主题现取，
// setSelected 标志驱动重绘；主题切换由弹窗本体的 followTheme refresh 逐行 update。
class CompletionRow : public QWidget
{
public:
    explicit CompletionRow(QWidget *parent = nullptr) : QWidget(parent) {}

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        if (!m_selected)
            return; // 非选中行原 QSS 即 transparent 底，不画
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(popupLook(FluThemeUtils::getUtils()->getTheme()).selectedRow);
        painter.drawRoundedRect(rect(), kRowRadius, kRowRadius);
    }

private:
    bool m_selected = false;
};
} // namespace

SlashCommandPopup::SlashCommandPopup(QWidget *parent) : QFrame(parent)
{
    setObjectName("slashCompletionPopup");
    // **刻意**不设 Qt::Popup / Qt::ToolTip 等窗口标志：那会把本控件变成独立顶层窗口——
    // Qt::Popup 会 grab 键盘（第一次弹出后后续字符进不到 QTextEdit，边打字边过滤直接断掉），
    // 顶层窗口形态在 textChanged 信号栈里再 setParent 换宿主还牵涉原生窗口销毁重建，不稳。
    // 本控件就是**普通子控件覆盖层**（showAbove 时挂到顶层窗口下），键盘事件始终留在输入框，
    // 导航/采纳全部由 ChatMsgEdit 的 eventFilter 驱动；NoFocus 保证点它也不抢焦点。
    setFocusPolicy(Qt::NoFocus);
    setFrameShape(QFrame::NoFrame);

    m_rowsLayout = new QVBoxLayout(this);
    const int pad = popupPadding();
    m_rowsLayout->setContentsMargins(pad, pad, pad, pad);
    m_rowsLayout->setSpacing(0);

    hide();
    // noqss 对齐批：SlashCommandPopup.qss 退役——面板底/1px 边框/圆角 8 与行选中底
    // 由 paintEvent 自绘（色板 popupLook，主题现取）；行内两段文字的 palette 字色 +
    // 代码字号在 styleLabels 收口，建行后与主题切换各刷一次
    ThemeAware::followTheme(this, [this] {
        styleLabels();
        for (QWidget *row : m_rows)
            row->update();
        update();
    });
}

void SlashCommandPopup::setCandidates(const QVector<SlashCompletion::Candidate> &candidates)
{
    // 同表跳过重建：一次按键会连发 textChanged + cursorPositionChanged 两次刷新，
    // 重建已在显示中的行会闪一帧空布局（实测第二次刷新时弹窗高度塌成 10px）
    bool sameList = m_candidates.size() == candidates.size();
    if (sameList)
    {
        for (int i = 0; i < candidates.size(); ++i)
        {
            if (m_candidates.at(i).name != candidates.at(i).name
                || m_candidates.at(i).description != candidates.at(i).description)
            {
                sameList = false;
                break;
            }
        }
    }
    m_candidates = candidates;
    m_selected = 0;
    if (!sameList)
        rebuildRows();
    // 同步重排一次：delete+addWidget 的布局失效默认异步投递，同一轮里新行还停在 0×0，
    // 要立刻绘制/量尺寸就得先 activate。**面板高度不靠它**——见 showAbove 的显式算高。
    m_rowsLayout->activate();
    applySelection();
}

QString SlashCommandPopup::selectedName() const
{
    if (m_selected < 0 || m_selected >= m_candidates.size())
        return QString();
    return m_candidates.at(m_selected).name;
}

void SlashCommandPopup::moveSelection(int delta)
{
    const int next = SlashCompletion::moveSelection(m_selected, m_candidates.size(), delta);
    if (next < 0 || next == m_selected)
        return;
    m_selected = next;
    applySelection();
}

void SlashCommandPopup::rebuildRows()
{
    for (QWidget *row : m_rows)
        delete row; // 整表重建：行数 = 候选数，逐个维护索引只会引入错位
    m_rows.clear();

    const int rowHeight = popupRowHeight(); // 与 showAbove 的总高算式同源，别各写一遍
    for (int i = 0; i < m_candidates.size(); ++i)
    {
        const SlashCompletion::Candidate &candidate = m_candidates.at(i);
        auto *row = new CompletionRow(this);
        row->setObjectName("completionRow");
        row->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        row->setFixedHeight(rowHeight);
        auto *rowLayout = new QHBoxLayout(row);
        // 行内左右留白与命令名/说明的间距随行高一起收窄（10 配 30 行高、8 配 24 行高）
        rowLayout->setContentsMargins(UiScale::scaled(8), 0, UiScale::scaled(8), 0);
        rowLayout->setSpacing(UiScale::scaled(8));

        auto *nameLabel = new QLabel(CustomCommands::slashName(candidate.name), row);
        nameLabel->setObjectName("completionName");
        nameLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true); // 点击落到行上
        auto *descLabel = new QLabel(candidate.description, row);
        descLabel->setObjectName("completionDesc");
        descLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        rowLayout->addWidget(nameLabel);
        rowLayout->addWidget(descLabel, 1);
        row->installEventFilter(this);
        m_rowsLayout->addWidget(row);
        m_rows.append(row);
    }
    // 行内文字配色/字号统一收口（建行后首刷；主题切换经构造尾 followTheme 的 refresh 再刷）
    styleLabels();
}

void SlashCommandPopup::applySelection()
{
    for (int i = 0; i < m_rows.size(); ++i)
    {
        // noqss 对齐批：原 selected 动态属性 + unpolish/polish 喂 QSS 属性选择器的
        // 链路随 QSS 退役，改 CompletionRow::setSelected（标志位 + update 重绘）
        static_cast<CompletionRow *>(m_rows.at(i))->setSelected(i == m_selected);
    }
}

void SlashCommandPopup::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const PopupLook look = popupLook(FluThemeUtils::getUtils()->getTheme());
    // 原样式表：圆角 8 底 + 1px 低对比边框（SlashCommandPopup.qss；dark/aod 面板提亮
    // 一档、边框加强与消息区背景拉开对比的真机修正已在色值里保留）
    painter.setPen(QPen(look.border, 1));
    painter.setBrush(look.bg);
    painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), kPopupRadius, kPopupRadius);
}

void SlashCommandPopup::styleLabels()
{
    const PopupLook look = popupLook(FluThemeUtils::getUtils()->getTheme());
    for (QWidget *row : m_rows)
    {
        const QList<QLabel *> labels = row->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly);
        for (QLabel *label : labels)
        {
            const bool isName = label->objectName() == QLatin1String("completionName");
            QPalette pal = label->palette();
            pal.setColor(QPalette::WindowText, isName ? look.nameText : look.descText);
            label->setPalette(pal);
            // 代码字号走第三生效面：经 UiScale 启动快照缩放（原 QSS font-size 由 bind 的
            // scaleQssFontSizes 改写，去 QSS 后必须自接；登记范式 WorkDirPathBar::secondaryPixelSize）
            QFont font = label->font();
            font.setPixelSize(scaledLabelPx(isName ? kNameBasePx : kDescBasePx));
            font.setWeight(isName ? QFont::DemiBold : QFont::Normal);
            label->setFont(font);
        }
    }
}

void SlashCommandPopup::showAbove(QWidget *anchor)
{
    if (!anchor)
        return;
    QWidget *host = anchor->window();
    if (host && parentWidget() != host)
        setParent(host); // 覆盖层挂在顶层窗口下：child→child 重挂，无原生窗口重建，信号栈内安全

    // 高度**显式算**，绝不交给 adjustSize/sizeHint：rebuildRows 里 delete+addWidget 之后布局失效
    // 是异步投递的，同一轮信号栈里 sizeHint 只给到「上下 padding + 边框」的量（真机日志实锤
    // rows=1 h=10 = 4+4+2，面板塌成一条缝，用户感知就是「只剩 1 条候选时菜单不弹出」）；
    // 连补 activate() 也压不住（实测 h 仍是 10）。行数×行高 + 上下 padding + 1px 边框×2 才是
    // 真实高度，行高/padding 与 rebuildRows 同源（popupRowHeight/popupPadding）。
    const int width = qMax(anchor->width(), UiScale::scaled(LayoutConst::kCompletionPopupMinWidth));
    const int height = m_rows.size() * popupRowHeight() + 2 * popupPadding() + 2;
    setFixedSize(width, height);

    const QPoint anchorTopLeft = anchor->mapTo(host, QPoint(0, 0));
    const int gap = UiScale::scaled(LayoutConst::kCompletionPopupGap);
    int x = anchorTopLeft.x();
    int y = anchorTopLeft.y() - height - gap; // 用刚算出的显式高度，别读 height()（此刻尚未生效也一样）
    if (y < 0)
        y = anchorTopLeft.y() + anchor->height() + gap; // 上方放不下（窗口很矮）→ 落到下方
    x = qBound(0, x, qMax(0, host->width() - width));
    move(x, y);
    show();
    raise();
}

bool SlashCommandPopup::eventFilter(QObject *watched, QEvent *event)
{
    const int index = m_rows.indexOf(qobject_cast<QWidget *>(watched));
    if (index < 0)
        return QFrame::eventFilter(watched, event);

    if (event->type() == QEvent::MouseButtonPress)
    {
        m_selected = index;
        applySelection();
        emit accepted(m_candidates.at(index).name);
        return true;
    }
    if (event->type() == QEvent::Enter)
    {
        // 悬停即选中：鼠标划过哪条，回车就补哪条（与列表控件同手感）
        if (m_selected != index)
        {
            m_selected = index;
            applySelection();
        }
    }
    return QFrame::eventFilter(watched, event);
}
