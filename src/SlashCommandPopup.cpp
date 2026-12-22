#include "SlashCommandPopup.h"

#include "LayoutConstants.h"
#include "LiteLog.h"
#include "ThemeAware.h"
#include "UiScale.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace {
// 行高与内边距单源：rebuildRows（行 setFixedHeight）与 showAbove（总高显式算）必须同值，
// 否则算出来的面板高度和实际行高对不上。UiScale 是启动快照，两处现取同值。
int popupRowHeight() { return UiScale::scaled(LayoutConst::kCompletionRowHeight); }
int popupPadding() { return UiScale::scaled(4); }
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
    ThemeAware::bind("SlashCommandPopup.qss", this);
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
        auto *row = new QWidget(this);
        row->setObjectName("completionRow");
        row->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        row->setFixedHeight(rowHeight);
        row->setProperty("selected", false);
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
}

void SlashCommandPopup::applySelection()
{
    for (int i = 0; i < m_rows.size(); ++i)
    {
        QWidget *row = m_rows.at(i);
        row->setProperty("selected", i == m_selected);
        // 动态属性驱动的 QSS 必须重 polish，否则选中高亮不刷新（FluentUI 同款做法）
        row->style()->unpolish(row);
        row->style()->polish(row);
        const QList<QLabel *> labels = row->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly);
        for (QLabel *label : labels)
        {
            label->style()->unpolish(label);
            label->style()->polish(label);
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
