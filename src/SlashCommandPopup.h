#pragma once

// 输入框 `/` 命令补全弹窗（s18.10）。
//
// 只做「把候选摆出来 + 画选中行 + 接鼠标点击」；**判据全在纯头 SlashCompletion.h**
// （何时弹、过滤、补全后文本、选中项挪动），键盘导航由 ChatMsgEdit 的 eventFilter 驱动
// （弹窗刻意不取焦点：普通子控件覆盖层 + NoFocus，绝不设 Qt::Popup/Qt::ToolTip——前者会
//  grab 键盘把输入流打断，键盘始终留在输入框）。
//
// 高度**显式算**（见 showAbove）：行增删后布局失效是异步投递的，adjustSize/sizeHint 在同
// 一轮信号栈里只给到 padding+边框的量，面板会塌成一条缝，所以这里不信布局给的尺寸。
//
// 位置：贴在输入框**上方**（输入区在窗口底部，下方没有空间）；上方放不下才落到下方。

#include "SlashCompletion.h"

#include <QFrame>
#include <QVector>

class QLabel;
class QVBoxLayout;
class QPaintEvent;

class SlashCommandPopup : public QFrame
{
    Q_OBJECT
public:
    explicit SlashCommandPopup(QWidget *parent = nullptr);

    // 整表替换候选（每次按键后由 ChatMsgEdit 重算），选中项回到首项
    void setCandidates(const QVector<SlashCompletion::Candidate> &candidates);
    int count() const { return m_candidates.size(); }
    // 当前选中命令名（**不含**前导 '/'）；空表返回空串
    QString selectedName() const;
    // 上下键挪选中项（环绕，判据走 SlashCompletion::moveSelection）
    void moveSelection(int delta);

    // 贴在 anchor（输入框本体）上方显示；必要时重挂到顶层窗口下（子控件覆盖层，不抢焦点）
    void showAbove(QWidget *anchor);

signals:
    // 鼠标点中某一行（键盘路径由 ChatMsgEdit 自己调补全）
    void accepted(const QString &name);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    /// noqss 对齐批：面板底色/1px 边框/圆角 8 由本函数自绘（原 SlashCommandPopup.qss 退役）
    void paintEvent(QPaintEvent *event) override;

private:
    void rebuildRows();
    void applySelection();
    // noqss 对齐批：行内命令名/说明的 palette 字色 + 代码字号（13px 600 / 12px，经
    // UiScale 启动快照缩放——代码 setFont 不走 QSS 收口点的第三生效面）。
    // rebuildRows 建行后与 followTheme 的 refresh 各刷一次
    void styleLabels();

    QVector<SlashCompletion::Candidate> m_candidates;
    QVector<QWidget *> m_rows;
    QVBoxLayout *m_rowsLayout = nullptr;
    int m_selected = 0;
};
