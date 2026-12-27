#pragma once

#include <FluWidget.h>
#include <QVector>

class QLabel;
class QPushButton;
class QShortcut;

// 权限确认卡片（s03：危险操作审批）：
//   AgentLoop::permissionRequired 到达时挂进当前流式气泡的时间线（与工具块同一套
//   约定，回合外兜底挂会话流底部），包含
//   警示徽章 + "需要权限确认" + 等宽工具名标签 + 请求词条 + 关键参数（中部省略 + tooltip）
//   + reason 中文转译（琥珀点缀）+ 「拒绝 / 允许」按钮（拒绝持有默认焦点，安全优先）。
//   用户裁决后整卡收起，仅留一行弱化的"已允许/已拒绝"留痕停在时间线该位置。
// 不使用系统模态对话框：AgentLoop 为事件驱动异步，卡片内嵌于消息流不打断阅读。
class PermissionCard : public FluWidget
{
    Q_OBJECT

public:
    explicit PermissionCard(QWidget *parent = nullptr);

    // toolName: bash/read_file/write_file/edit_file/glob/...
    // summary:  命令或路径摘要（等宽单行展示，超长中部省略）
    // reason:   后端英文短句，UI 内映射为中文（未知原样展示）
    void setPermissionRequest(const QString &toolName, const QString &summary,
                              const QString &reason);

    bool isResolved() const { return m_resolved; }

    // 外部强制收口为"已拒绝"留痕（不发信号）：用于用户 stop/回合异常结束时，
    // 与后端 stop() 的自动拒绝回填保持一致，避免重复裁决。
    void resolveDenySilently();

signals:
    // 用户点击「允许/拒绝」时发射一次（点击即置 m_resolved，杜绝双击竞态）；
    // 由会话页转呼 AgentLoop::resolvePermission(allow)
    void userResolved(bool allow);
    // 用户点击「本会话允许」时发射一次：等价于允许 + 把 (toolName, reason) 记入会话级放行表，
    // 由会话页转呼 AgentLoop::resolvePermission(true, /*remember=*/true)
    void userRememberResolved();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    // reason 英文短句 -> 中文转译（未知原样返回）
    static QString translateReason(const QString &reason);
    // 工具名 -> 中文待决词条（请求执行/请求读取/...），未知回退"请求执行"。
    // 与 ToolBlock::toolTitleText 的完成词条（已执行/已读取）同一套动词根
    static QString toolPendingText(const QString &toolName);

    void handleDecision(bool allow);       // 按钮点击统一入口（含防重入）
    void handleRemember();                 // 「本会话允许」：锁定 + 留痕带后缀 + 发 userRememberResolved
    void applyTrace(bool allow, bool remembered = false); // body -> 单行留痕
    // 键盘裁决快捷键（P1-7）：Esc/N 拒绝、Y 允许。context 取 WidgetWithChildrenContext
    // ——只在焦点落在本卡（含两个钮）时生效，绝不劫持全局按键（否则用户在输入框
    // 打字母 y、在别处按 Esc 关弹窗都会被误吞成一次权限裁决）。
    // 裁决后必须整体禁用：留痕态的卡片还挂在时间线里，快捷键若继续活着，
    // 事后按 Y 会对一张已定局的卡再发一次 userResolved。
    void setDecisionShortcutsEnabled(bool enabled);
    void refreshTexts();                   // 按当前宽度重算摘要/留痕省略
    void applyColors();                    // noqss 对齐批：全卡配色（QLabel palette + 字体面③；自绘件经 update 读色组现取）
    static QString singleLineText(const QString &text); // 换行/制表压平 + 折叠空白

private:
    // —— 待决态主体 ——
    QWidget *m_body = nullptr;
    QLabel *m_badgeLabel = nullptr;        // 圆形 "!" 警示徽章（QSS 着色）
    QLabel *m_titleLabel = nullptr;        // "需要权限确认"
    QLabel *m_tagLabel = nullptr;          // 等宽工具名标签（bash/write_file/...）
    QLabel *m_verbLabel = nullptr;         // 中文待决词条（"请求写入"等）
    QLabel *m_summaryLabel = nullptr;      // 关键参数（等宽，中部省略，tooltip 全文）
    QLabel *m_reasonLabel = nullptr;       // 转译后的风险原因（琥珀色）
    QPushButton *m_denyButton = nullptr;   // 拒绝（默认焦点）
    QPushButton *m_allowButton = nullptr;  // 允许（琥珀描边，弱于拒绝一档）
    QPushButton *m_rememberButton = nullptr; // 本会话允许（与允许同款描边；无快捷键，防 Y 误触成放行整会话）
    // —— 裁决留痕 ——
    QWidget *m_traceWidget = nullptr;
    QLabel *m_traceIcon = nullptr;         // ✓ / ✕
    QLabel *m_traceLabel = nullptr;        // "已允许 · 请求写入 · <摘要>"

    QString m_toolName;
    QString m_summary;                     // 摘要原文（省略显示 + tooltip 全文）
    bool m_resolved = false;
    QVector<QShortcut *> m_decisionShortcuts; // Esc/N=拒绝、Y=允许（本体即本卡，随卡析构）
};
