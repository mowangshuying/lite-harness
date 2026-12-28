#include "ToolBlock.h"
#include "ToolTagKind.h"
#include "ToolNames.h" // 工具名集中常量（lcc a6d29b9）；"memory" 为 UI 伪键保持字面量
#include "CompactStageNames.h" // 本地四段压缩的 UI 伪名（与 CompactManager 发射侧同源）
#include "AgentConstants.h" // kSubagentProgressMaxLines 进度行上限

#include <QColor>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>

#include <FluThemeUtils.h> // noqss 对齐批：refreshTheme/TagLabel/applyOutcome 现取主题
#include <FluUtils.h>

namespace {

// 等宽字体族（原 QSS font-family: Consolas, "Courier New", monospace；styleLabel 里
// setStyleHint(Monospace) 兜底），五处共用一份
inline const QStringList &monoFamilies()
{
    static const QStringList kFamilies{QStringLiteral("Consolas"), QStringLiteral("Courier New")};
    return kFamilies;
}

// ---- noqss 对齐批：ToolBlock 三主题色板（1:1 翻译 stylesheet/<theme>/ToolBlock.qss；
// QSS 文件随迁移退役，出处在此留档）。头部 hover 态描边沿用基础态（原 QSS :hover 只写
// background），focus 态描边换主题强调色 + 一档加深（P1-6 焦点环口径，与 ThinkingBlock
// 同一套）。工具名标签六种 toolTagKind 语义色只回答「这是哪类工具」，成败状态色只上
// 字形位——类别色与状态色分层的既有承诺在此原样保留。
struct ToolLook
{
    BlockHeaderLook headerBase, headerHover, headerFocus;
    QColor icon;   // #toolIcon 14px bold Consolas（$ 提示符）
    QColor tagText; // #toolTag 中性字色 12px Consolas（未知类别兜底）
    QColor tagBg;   // #toolTag 中性小片底
    QColor title;   // #toolTitle 13px
    QColor command; // #toolCommand 12px Consolas
    QColor outputBg, outputBorder, outputText; // #toolOutput（底 + 左条 2px + 字色）
    QColor outcomeOk, outcomeFail, outcomeStopped; // #toolOutcome[outcome=...] 13px bold
    QColor kindRead, kindReadBg;
    QColor kindSearch, kindSearchBg;
    QColor kindWrite, kindWriteBg;
    QColor kindRun, kindRunBg;
    QColor kindPlan, kindPlanBg;
    QColor kindDelegate, kindDelegateBg;
};

inline ToolLook toolLook(FluTheme theme)
{
    ToolLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.headerBase  = {QColor(43, 43, 43), QColor(255, 255, 255, 8)};
        l.headerHover = {QColor(47, 47, 47), QColor(255, 255, 255, 8)};
        l.headerFocus = {QColor(55, 55, 55), QColor(118, 185, 237)};
        l.icon = QColor(153, 153, 153);
        l.tagText = QColor(200, 200, 200); l.tagBg = QColor(255, 255, 255, 14);
        l.title = QColor(153, 153, 153);
        l.command = QColor(200, 200, 200);
        l.outputBg = QColor(255, 255, 255, 5); l.outputBorder = QColor(255, 255, 255, 12);
        l.outputText = QColor(163, 163, 163);
        l.outcomeOk = QColor(108, 203, 91); l.outcomeFail = QColor(255, 117, 117);
        l.outcomeStopped = QColor(163, 163, 163);
        l.kindRead = QColor(126, 180, 230);     l.kindReadBg = QColor(126, 180, 230, 30);
        l.kindSearch = QColor(115, 200, 214);   l.kindSearchBg = QColor(115, 200, 214, 30);
        l.kindWrite = QColor(198, 146, 226);    l.kindWriteBg = QColor(198, 146, 226, 30);
        l.kindRun = QColor(235, 160, 90);       l.kindRunBg = QColor(235, 160, 90, 30);
        l.kindPlan = QColor(226, 190, 105);     l.kindPlanBg = QColor(226, 190, 105, 30);
        l.kindDelegate = QColor(140, 205, 152); l.kindDelegateBg = QColor(140, 205, 152, 30);
        break;
    case FluTheme::AtomOneDark:
        l.headerBase  = {QColor(43, 47, 55), QColor(56, 60, 68)};
        l.headerHover = {QColor(47, 51, 58), QColor(56, 60, 68)};
        l.headerFocus = {QColor(55, 59, 66), QColor(82, 139, 255)};
        l.icon = QColor(171, 178, 191);
        l.tagText = QColor(212, 216, 224); l.tagBg = QColor(255, 255, 255, 16);
        l.title = QColor(171, 178, 191);
        l.command = QColor(212, 216, 224);
        l.outputBg = QColor(255, 255, 255, 8); l.outputBorder = QColor(62, 68, 81);
        l.outputText = QColor(147, 157, 167);
        l.outcomeOk = QColor(152, 195, 121); l.outcomeFail = QColor(242, 117, 126);
        l.outcomeStopped = QColor(147, 157, 167);
        l.kindRead = QColor(97, 175, 239);      l.kindReadBg = QColor(97, 175, 239, 28);
        l.kindSearch = QColor(86, 182, 194);    l.kindSearchBg = QColor(86, 182, 194, 28);
        l.kindWrite = QColor(186, 141, 221);    l.kindWriteBg = QColor(186, 141, 221, 28);
        l.kindRun = QColor(209, 154, 102);      l.kindRunBg = QColor(209, 154, 102, 28);
        l.kindPlan = QColor(229, 192, 123);     l.kindPlanBg = QColor(229, 192, 123, 28);
        l.kindDelegate = QColor(152, 195, 121); l.kindDelegateBg = QColor(152, 195, 121, 28);
        break;
    case FluTheme::Light:
    default:
        l.headerBase  = {QColor(243, 243, 243), QColor(0, 0, 0, 12)};
        l.headerHover = {QColor(236, 236, 236), QColor(0, 0, 0, 12)};
        l.headerFocus = {QColor(230, 230, 230), QColor(0, 90, 158)};
        l.icon = QColor(96, 96, 96);
        l.tagText = QColor(60, 60, 60); l.tagBg = QColor(0, 0, 0, 10);
        l.title = QColor(96, 96, 96);
        l.command = QColor(60, 60, 60);
        l.outputBg = QColor(0, 0, 0, 8); l.outputBorder = QColor(0, 0, 0, 24);
        l.outputText = QColor(92, 92, 92);
        l.outcomeOk = QColor(16, 124, 16); l.outcomeFail = QColor(196, 43, 44);
        l.outcomeStopped = QColor(110, 110, 110);
        l.kindRead = QColor(30, 96, 176);      l.kindReadBg = QColor(30, 96, 176, 18);
        l.kindSearch = QColor(0, 120, 143);    l.kindSearchBg = QColor(0, 128, 152, 18);
        l.kindWrite = QColor(142, 76, 172);    l.kindWriteBg = QColor(142, 76, 172, 18);
        l.kindRun = QColor(167, 88, 26);       l.kindRunBg = QColor(190, 100, 30, 18);
        l.kindPlan = QColor(141, 103, 19);     l.kindPlanBg = QColor(150, 110, 20, 18);
        l.kindDelegate = QColor(39, 125, 69);  l.kindDelegateBg = QColor(40, 128, 70, 18);
        break;
    }
    return l;
}

// 工具名标签字色/小片底按 toolTagKind 动态属性分派（ToolTagKind::applyTo 打属性的单源
// 链路不变；未知工具归 other 保持中性小片）
inline QPair<QColor, QColor> tagKindColors(const ToolLook &look, const QString &kind)
{
    if (kind == QLatin1String("read"))     return {look.kindRead, look.kindReadBg};
    if (kind == QLatin1String("search"))   return {look.kindSearch, look.kindSearchBg};
    if (kind == QLatin1String("write"))    return {look.kindWrite, look.kindWriteBg};
    if (kind == QLatin1String("run"))      return {look.kindRun, look.kindRunBg};
    if (kind == QLatin1String("plan"))     return {look.kindPlan, look.kindPlanBg};
    if (kind == QLatin1String("delegate")) return {look.kindDelegate, look.kindDelegateBg};
    return {look.tagText, look.tagBg};
}

inline QColor outcomeColor(const ToolLook &look, const QString &state)
{
    if (state == QLatin1String("ok"))      return look.outcomeOk;
    if (state == QLatin1String("fail"))    return look.outcomeFail;
    return look.outcomeStopped; // stopped 与未知态同归中性灰（原 QSS 未知态无规则）
}

// 工具名标签（文件内辅助类，**刻意不带 Q_OBJECT**：无信号槽省 moc；成员声明仍是
// QLabel*）。原 #toolTag 的 QSS 圆角小片底（含六种语义色 + padding 1px 6px）退役——
// 底色由 paintEvent 按 toolTagKind 属性现取，文字内缩原 padding 量垂直居中；
// sizeHint 补回 padding 量：refreshSummaryLabel 的省略宽算式按「含 padding 的标签宽」
// 反推（leadWidth = m_tagLabel->sizeHint().width()），不补则命令行省略号算错。
class TagLabel : public QLabel
{
public:
    explicit TagLabel(QWidget *parent = nullptr) : QLabel(parent) {}

    QSize sizeHint() const override
    {
        const QSize base = QLabel::sizeHint();
        return QSize(base.width() + 2 * kTagPadX, base.height() + 2 * kTagPadY);
    }

    // 必须与 sizeHint 同口径：QLabel 默认 minimumSizeHint 不含这里补的 padding，
    // 头部空间紧张时 QHBoxLayout 会把徽标压到该 minimum，而 paintEvent 按
    // rect().adjusted(±kTagPadX) 画字——压掉的部分直接吃字。徽标是身份件，
    // 不可压缩（挤压预算留给 m_summaryLabel，它本就有中部省略）。
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        const auto colors = tagKindColors(toolLook(FluThemeUtils::getUtils()->getTheme()),
                                          property("toolTagKind").toString());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors.second);
        painter.drawRoundedRect(rect(), kTagRadius, kTagRadius);
        painter.setPen(colors.first);
        painter.setFont(font());
        // 勿用局部变量 text 遮蔽 QLabel::text()（坑台账 C2064）
        painter.drawText(rect().adjusted(kTagPadX, 0, -kTagPadX, 0), Qt::AlignCenter, QLabel::text());
    }

private:
    static constexpr int kTagPadX = 6;  // 原 QSS padding: 1px 6px（左右）
    static constexpr int kTagPadY = 1;  // 原 QSS padding: 1px 6px（上下，垂直居中吸收）
    static constexpr int kTagRadius = 4; // 原 QSS border-radius: 4px
};

} // namespace

ToolBlock::ToolBlock(QWidget *parent) : CollapsibleBlock(parent)
{
    // 展开限高恒为 kMaxOutputHeight（基类默认 expandedHeightCap 即返回该值）
    m_maxExpandedHeight = kMaxOutputHeight;

    // ---- 标题栏：bash 为 [$ + 已执行]，其余工具为 [等宽工具名标签 + 中文词条]，
    //      再接单行省略的关键参数与折叠箭头 ----
    auto *headerLayout = initHeader("toolHeader", 12, 4, 10, 4);

    m_iconLabel = createGlyphLabel("toolIcon");
    m_iconLabel->setText(QStringLiteral("$"));

    // 非 bash 工具的等宽名字标签（read_file / write_file / ...），默认隐藏；
    // 与 $ 提示符互斥显示，隐藏时 QHBoxLayout 不计入宽度与间距。
    // noqss 对齐批：圆角小片底（含六种 toolTagKind 语义色）由 TagLabel 自绘现取
    m_tagLabel = new TagLabel(m_header);
    m_tagLabel->setObjectName("toolTag");
    m_tagLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    m_tagLabel->hide();

    m_titleLabel = createTitleLabel("toolTitle");
    m_titleLabel->setText(tr("已执行"));

    // 成败字形位（B1）：终态卡点亮 ✓/✕（失败红色由 QSS [outcome="fail"] 决定），
    // live 进行态隐藏；未知态时保持中性隐藏，隐藏件不占宽度与间距
    m_outcomeLabel = createGlyphLabel("toolOutcome");
    m_outcomeLabel->hide();

    m_summaryLabel = new QLabel(m_header);
    m_summaryLabel->setObjectName("toolCommand");
    m_summaryLabel->setTextInteractionFlags(Qt::NoTextInteraction);

    m_arrowLabel = createGlyphLabel("toolArrow");

    headerLayout->addWidget(m_iconLabel);
    headerLayout->addWidget(m_tagLabel);
    headerLayout->addWidget(m_titleLabel);
    headerLayout->addWidget(m_outcomeLabel);
    headerLayout->addWidget(m_summaryLabel, 1);
    headerLayout->addWidget(m_arrowLabel);

    // ---- 输出内容区：纯文本，尺寸固定为 min(自然高度, 上限)，动画期间仅平移 ----
    initContent("toolOutput");

    // 主题装配必须在子类构造尾：initTheme 内虚派发 refreshTheme/refreshIcons 需要
    // m_arrowLabel 已赋值（基类构造期调虚函数的经典陷阱）
    initTheme();

    initCollapsed();
}

QString ToolBlock::toolTitleText(const QString &toolName)
{
    // 中文完成词条：与 lcc 各工具语义对齐，朴素直译；未知工具回退"已执行"
    if (toolName == ToolNames::BASH)
        return tr("已执行");
    if (toolName == ToolNames::READ_FILE)
        return tr("已读取");
    if (toolName == ToolNames::WRITE_FILE)
        return tr("已写入");
    if (toolName == ToolNames::EDIT_FILE)
        return tr("已编辑");
    if (toolName == ToolNames::RESTORE_FILE)
        return tr("已恢复"); // 回滚到写前快照（快照机制的出口，见 EditCheckpoint.h）
    if (toolName == ToolNames::GLOB)
        return tr("已查找");
    if (toolName == ToolNames::GREP)
        return tr("已检索"); // 内容检索（与 glob 的按名查找区分：一个是找文件、一个是找代码）
    if (toolName == ToolNames::TASK)
        return tr("已代办"); // 子代理代为完成该任务（s06 task 工具）
    if (toolName == ToolNames::LOAD_SKILL)
        return tr("已加载"); // 按技能名载入 SKILL.md 全文（s07 load_skill 工具）
    if (toolName == ToolNames::COMPACT)
        return tr("已压缩"); // 压缩会话上下文释放额度（s08 compact 工具）
    // s18.2 本地四段轻量压缩卡：四段各自一张、四个不同标题（不合并成一张汇总卡）。
    // 名字单源在 CompactStageNames.h（UI 伪键，非模型工具名，同下方 "memory" 先例不入
    // ToolNames.h）；标签类别未识别落 other 中性灰，三主题 QSS 零改动。
    // 只加完成词条、**不加失败词条**：四段是纯本地操作，卡片 output 恒不以 `Error: ` 开头
    // → ok 恒 true，失败词条写了就是恒不可达的死文案（s18 压缩失败卡那条教训）。
    if (toolName == CompactStageNames::BUDGET)
        return tr("已卸载"); // tool_result_budget：超大工具结果落盘换预览
    if (toolName == CompactStageNames::SNIP)
        return tr("已归档"); // snip_compact：中段历史归档到 snip_archive.jsonl
    if (toolName == CompactStageNames::MICRO)
        return tr("已微压缩"); // micro_compact：已消化的旧工具结果换 Format B 标记
    if (toolName == CompactStageNames::FIT)
        return tr("已裁剪"); // fit_tool_results：工具结果换 1000 字符预览
    if (toolName == QLatin1String("memory"))
        return tr("已记忆"); // 记忆写入/合并等事件的合成卡片（s09 记忆系统）
    if (toolName == ToolNames::CREATE_TASK)
        return tr("已建任务"); // 创建任务节点（s10 任务系统）
    if (toolName == ToolNames::UPDATE_TASK)
        return tr("已连依赖"); // 更新任务/建立依赖边（s10 任务系统）
    if (toolName == ToolNames::LIST_TASKS)
        return tr("任务清单"); // 列出全部任务概览（s10 任务系统）
    if (toolName == ToolNames::GET_TASK)
        return tr("任务详情"); // 查看单个任务详情（s10 任务系统）
    if (toolName == ToolNames::CLAIM_TASK)
        return tr("已认领"); // 认领任务（s10 任务系统）
    if (toolName == ToolNames::COMPLETE_TASK)
        return tr("已完成"); // 完成任务（s10 任务系统）
    if (toolName == ToolNames::SCHEDULE_CRON)
        return tr("已排定时"); // 登记定时任务（s12 cron 系统）
    if (toolName == ToolNames::LIST_CRONS)
        return tr("定时清单"); // 列出定时任务（s12 cron 系统）
    if (toolName == ToolNames::CANCEL_CRON)
        return tr("已取消定时"); // 取消定时任务（s12 cron 系统）
    if (toolName == ToolNames::SPAWN_TEAMMATE)
        return tr("已建队友"); // 创建队友（s13 团队系统）
    if (toolName == ToolNames::LIST_TEAMMATES)
        return tr("队友清单"); // 列出在簿队友（s13 团队系统）
    if (toolName == ToolNames::SEND_MESSAGE)
        return tr("已发消息"); // 向队友/Lead 投递消息（s13 团队系统）
    if (toolName == ToolNames::REQUEST_SHUTDOWN)
        return tr("已请下线"); // 请求队友下线（s13 团队系统）
    if (toolName == ToolNames::REQUEST_PLAN)
        return tr("已索计划"); // 要求队友先交计划（s13 团队系统）
    if (toolName == ToolNames::REVIEW_PLAN)
        return tr("已评计划"); // 批准/驳回队友计划（s13 团队系统）
    if (toolName == ToolNames::CREATE_WORKTREE)
        return tr("已建工作树"); // 创建并绑定任务 worktree（s13 团队系统）
    return tr("已执行");
}

QString ToolBlock::toolFailText(const QString &toolName)
{
    // 中文失败词条（B1）：与成功词条同密度朴素直译，未知工具回退"执行失败"
    if (toolName == ToolNames::BASH)
        return tr("执行失败");
    if (toolName == ToolNames::READ_FILE)
        return tr("读取失败");
    if (toolName == ToolNames::WRITE_FILE)
        return tr("写入失败");
    if (toolName == ToolNames::EDIT_FILE)
        return tr("编辑失败");
    if (toolName == ToolNames::RESTORE_FILE)
        return tr("恢复失败"); // 无快照 / 快照不可读 / 写回失败，均折叠为可判定错误文本
    if (toolName == ToolNames::GLOB)
        return tr("查找失败");
    if (toolName == ToolNames::GREP)
        return tr("检索失败"); // 内容检索失败（正则非法 / 越界 / 遍历超限均折叠为可判定错误文本）
    if (toolName == ToolNames::TASK)
        return tr("代办失败"); // 子代理任务未达成（s06 task 工具）
    if (toolName == ToolNames::LOAD_SKILL)
        return tr("加载失败"); // 技能载入失败（s07 load_skill 工具）
    if (toolName == ToolNames::COMPACT)
        return tr("压缩失败"); // 上下文压缩失败（s08 compact 工具）
    if (toolName == QLatin1String("memory"))
        return tr("记忆失败"); // 记忆事件合成卡的失败态（s09 记忆系统）
    if (toolName == ToolNames::CREATE_TASK)
        return tr("建任务失败"); // 任务节点创建失败（s10 任务系统）
    if (toolName == ToolNames::UPDATE_TASK)
        return tr("依赖登记失败"); // 依赖边更新失败（s10 任务系统）
    if (toolName == ToolNames::LIST_TASKS)
        return tr("清单读取失败"); // 任务总览读取失败（s10 任务系统）
    if (toolName == ToolNames::GET_TASK)
        return tr("详情读取失败"); // 单任务详情读取失败（s10 任务系统）
    if (toolName == ToolNames::CLAIM_TASK)
        return tr("认领失败"); // 任务认领失败（s10 任务系统）
    if (toolName == ToolNames::COMPLETE_TASK)
        return tr("完结失败"); // 任务完结失败（s10 任务系统）
    if (toolName == ToolNames::SCHEDULE_CRON)
        return tr("定时登记失败"); // 定时任务登记失败（s12 cron 系统）
    if (toolName == ToolNames::LIST_CRONS)
        return tr("定时清单读取失败"); // 定时任务总览读取失败（s12 cron 系统）
    if (toolName == ToolNames::CANCEL_CRON)
        return tr("取消定时失败"); // 定时任务取消失败（s12 cron 系统）
    if (toolName == ToolNames::SPAWN_TEAMMATE)
        return tr("建队友失败"); // 队友创建失败（s13 团队系统）
    if (toolName == ToolNames::LIST_TEAMMATES)
        return tr("队友清单读取失败"); // 在簿队友读取失败（s13 团队系统）
    if (toolName == ToolNames::SEND_MESSAGE)
        return tr("消息投递失败"); // 团队消息投递失败（s13 团队系统）
    if (toolName == ToolNames::REQUEST_SHUTDOWN)
        return tr("下线请求失败"); // 队友下线请求失败（s13 团队系统）
    if (toolName == ToolNames::REQUEST_PLAN)
        return tr("索计划失败"); // 计划要求投递失败（s13 团队系统）
    if (toolName == ToolNames::REVIEW_PLAN)
        return tr("计划评审失败"); // 计划批复失败（s13 团队系统）
    if (toolName == ToolNames::CREATE_WORKTREE)
        return tr("工作树创建失败"); // worktree 创建失败（s13 团队系统）
    return tr("执行失败");
}

void ToolBlock::setToolExecution(const QString &toolName, const QString &summary, const QString &output, bool ok)
{
    // live 进行态收口：停轮播（基类 stopLiveTimer 复位 m_live），标题/标签由下方按终态重建
    stopLiveTimer();
    m_taskLive = false;

    m_toolName = toolName;
    m_summary = summary;

    // 头部呈现方案：bash 保留 "$" 提示符观感；其余工具隐藏 $、显示等宽工具名标签。
    // 中文词条统一承担"动作 + 成败态"语义（ok 选完成/失败词表），工具名标签承担"哪个工具"。
    const bool prompt = usesPromptGlyph();
    m_iconLabel->setVisible(prompt);
    m_tagLabel->setVisible(!prompt);
    if (!prompt)
        m_tagLabel->setText(toolName);
    // 工具名标签按语义类别着色：这里只打类别属性 toolTagKind，具体颜色由主题 QSS 的
    // [toolTagKind=...] 决定；未知工具归 other，沿用中性小片底色。
    // 类别色与状态色分层（ToolTagKind 头注释承诺）：成败只上字形位，不染标签。
    ToolTagKind::applyTo(m_tagLabel, toolName);
    m_titleLabel->setText(ok ? toolTitleText(toolName) : toolFailText(toolName));

    // 成败字形位点亮（B1，判定单源在 AgentLoop::isToolFailure，本类不嗅探输出）
    applyOutcome(ok ? "ok" : "fail", ok ? QStringLiteral("\u2713") : QStringLiteral("\u2715"));

    refreshSummaryLabel();

    // 输出走纯文本路径（50k 字符内性能可控），颜色/等宽字体由 QSS 控制；
    // task 卡带子代理进度日志（live 收口路径）：进度段 + 分隔行前置在结果之前，
    // 执行轨迹与终态输出同区保留可回看（进度行为 UI 瞬态，历史重放无此数据属预期）
    QString body = output.isEmpty() ? tr("(无输出)") : output;
    if (!m_subagentLines.isEmpty())
    {
        QStringList lines = displayedSubagentLines();
        lines.append(QString());
        lines.append(tr("──── 子代理最终结果 ────"));
        lines.append(QString());
        lines.append(body);
        body = lines.join(QLatin1Char('\n'));
    }
    // 经基类 setContentText 入账：回放/终态写入时块恒折叠，懒物化下只存串不建文档，
    // 用户展开时才回填——长会话里每个工具块省下 QTextBrowser 全套常驻开销
    setContentText(body);
}

void ToolBlock::startLive(const QString &liveTitle)
{
    if (m_live)
        return;
    m_live = true;
    m_liveTitle = liveTitle;
    m_liveDots = 0;

    // live 期工具身份未知：隐藏 $ 提示符与工具名标签，仅留轮播标题 + 箭头；
    // 成败字形位同隐（结果尚未产生，不许预设）
    m_iconLabel->hide();
    m_tagLabel->hide();
    m_outcomeLabel->hide();
    m_summaryLabel->clear();
    m_titleLabel->setText(liveText());

    // 圆点轮播骨架（400ms 相位 0..3 循环）已下沉基类
    startLiveTimer();
}

QString ToolBlock::liveText() const
{
    return m_liveTitle + QStringLiteral(".").repeated(m_liveDots);
}

// ---- task 子代理 live 进度 ----

void ToolBlock::startTaskLive()
{
    if (m_taskLive)
        return;
    m_taskLive = true;
    m_live = true;
    m_liveTitle = tr("子代理执行中");
    m_liveDots = 0;

    // 与记忆 startLive 不同：工具身份恒知（task），保留等宽工具名标签按 delegate
    // 类别着色；头部形态 = [task 标签 + 轮播标题 + 最新进度行（关键参数位）]；
    // 成败字形位隐藏（子代理尚未收口，不许预设）
    m_toolName = ToolNames::TASK;
    m_iconLabel->hide();
    m_tagLabel->show();
    m_tagLabel->setText(ToolNames::TASK);
    ToolTagKind::applyTo(m_tagLabel, ToolNames::TASK);
    m_outcomeLabel->hide();
    m_titleLabel->setText(liveText());

    // 建卡保持默认折叠（用户裁决——与思考块/队友卡同纪律：live 期间不自动张开，
    // 免「块张开＝一直在输出」的误读）；进展走头部摘要行，要看逐条进度点击头部手动展开
    startLiveTimer();
}

void ToolBlock::appendSubagentProgress(int turnNo, const QString &toolName, const QString &summary)
{
    // 单行 = 「第 N 轮 · 工具名  关键参数」；summary 压单行（bash 命令行可能含换行）
    QString line = tr("第 %1 轮").arg(turnNo) + QStringLiteral(" · ") + toolName;
    if (!summary.isEmpty())
        line += QStringLiteral("  ") + summary.simplified();

    // 超限策略：滑窗丢最旧（上限见 AgentConst::kSubagentProgressMaxLines），
    // 省略条数在日志顶部常驻标注——整体重组写法下提示行只有一条、永不重复
    while (m_subagentLines.size() >= AgentConst::kSubagentProgressMaxLines)
    {
        m_subagentLines.removeFirst();
        ++m_subagentDropped;
    }
    m_subagentLines.append(line);

    renderSubagentLog();

    // 展开态钉底跟随最新行（延一帧等测高后取最大值；折叠态内容不可见，零副作用）；
    // lambda 执行时再判：懒物化下若期间已折叠归零，m_content 已释放
    if (m_expanded)
    {
        QTimer::singleShot(0, this, [this]() {
            if (!m_expanded || !m_content)
                return;
            QScrollBar *bar = m_content->verticalScrollBar();
            bar->setValue(bar->maximum());
        });
    }

    // 头部关键参数位同步为最新行（折叠态也可见进展；tooltip 全文，宽度省略按块宽重算）
    m_summary = line;
    refreshSummaryLabel();
}

void ToolBlock::finishTaskLiveAborted()
{
    if (!m_taskLive)
        return;
    m_taskLive = false;
    stopLiveTimer();

    // 中断终局：task 未达成「已代办」语义，标题切「已中断」，头部关键参数位保留最新
    // 进度行作现场线索；折叠但日志不销毁（stop/error 终局后 toolOutputReady("task")
    // 不再到达，此处是唯一收口点——由气泡 finishStreaming 兜底驱动）
    m_titleLabel->setText(tr("已中断"));
    applyOutcome("stopped", QStringLiteral("\u25a0")); // 灰方块：无结果终态（与常规卡同纪律）
    setExpanded(false);
}

// ---- s13 队友 live 卡三件套（观测面 a；信号语义见 AgentLoop::teammateProgress/
// teammateSettled 注释，type/outcome 均为数据域 token，本类只负责译词条展示）----

namespace {
// 队友活动行 content 段字符上限（超限截断加省略号）：AgentConstants.h 不在本轮写域，
// 文件内常量登记偏差——纯观感参数，不涉协议/数据兼容
constexpr int kTeammateContentMaxChars = 120;
} // namespace

void ToolBlock::startTeammateLive(const QString &teammateName)
{
    if (m_teammateLive)
        return;
    m_teammateLive = true;
    m_live = true;
    m_teammateName = teammateName;
    m_liveTitle = tr("队友 %1 执行中").arg(teammateName);
    m_liveDots = 0;

    // 身份标签用派生工具名 spawn_teammate（ToolTagKind plan 类别着色，与团队工具卡
    // 同源色系；成败字形位在终局前隐藏——队友没有「工具成败」只有生命周期）
    m_toolName = ToolNames::SPAWN_TEAMMATE;
    m_iconLabel->hide();
    m_tagLabel->show();
    m_tagLabel->setText(ToolNames::SPAWN_TEAMMATE);
    ToolTagKind::applyTo(m_tagLabel, ToolNames::SPAWN_TEAMMATE);
    m_outcomeLabel->hide();
    m_titleLabel->setText(liveText());

    startLiveTimer();
    // P8 需求1：建卡保持默认折叠（用户冒烟裁决——队友执行不自动展开工具块）。
    // 折叠态头部摘要仍逐行更新最新活动（refreshSummaryLabel 链），点击头部即可
    // 手动展开看全队列；钉底滚动只对已展开卡生效，折叠侧零副作用。终局
    // finishTeammateLive 亦收壳不强制展开（同款纪律）。
}

void ToolBlock::appendTeammateProgress(const QString &type, const QString &content)
{
    // 数据域 token → 中文词条；未知 token 原样透传（宁可显协议名，不编造误导词条）
    QString label;
    if (type == QLatin1String("turn"))
        label = tr("回合推进");
    else if (type == QLatin1String("result"))
        label = tr("交付成果");
    else if (type == QLatin1String("error"))
        label = tr("出错");
    else if (type == QLatin1String("idle_notification"))
        label = tr("空闲待命");
    else
        label = type;

    // 轮播标题随相位切换：空闲期不再显「执行中」；result/error/turn 均属工作相位切回
    // 执行中（词条与 startTeammateLive 初值同源字面）
    if (type == QLatin1String("idle_notification"))
        m_liveTitle = tr("队友 %1 空闲待命").arg(m_teammateName);
    else
        m_liveTitle = tr("队友 %1 执行中").arg(m_teammateName);
    if (m_live)
        m_titleLabel->setText(liveText());

    // 回合推进（turn）纯心跳无信息量：不落活动行、不占折叠摘要——折叠栏头部要的是
    // 当前执行中的命令（由 teammateToolProgress → appendSubagentProgress 的逐工具行进
    // 驱动，bash 摘要即 command 本身）。其余事件照常记日志/驱动摘要。
    if (type == QLatin1String("turn"))
        return;

    // 单行 = 「词条 · 内容摘要」；content 为队友侧文本可能多行/超长：压单行 + 截断
    //（上限文件内常量——AgentConstants.h 不在本轮写域，偏差已登记）
    QString line = label;
    if (!content.isEmpty())
    {
        QString flat = content.simplified();
        if (flat.size() > kTeammateContentMaxChars)
            flat = flat.left(kTeammateContentMaxChars) + QStringLiteral("…");
        line += QStringLiteral(" · ") + flat;
    }

    // 超限策略/钉底跟随/头部关键参数位同步：与 appendSubagentProgress 同款（复用
    // 同一 m_subagentLines 窗口与渲染链——task/队友两形态互斥共槽，一卡只走一条链）
    while (m_subagentLines.size() >= AgentConst::kSubagentProgressMaxLines)
    {
        m_subagentLines.removeFirst();
        ++m_subagentDropped;
    }
    m_subagentLines.append(line);
    renderSubagentLog();
    if (m_expanded)
    {
        // lambda 执行时再判：懒物化下若期间已折叠归零，m_content 已释放（同 appendSubagentProgress）
        QTimer::singleShot(0, this, [this]() {
            if (!m_expanded || !m_content)
                return;
            QScrollBar *bar = m_content->verticalScrollBar();
            bar->setValue(bar->maximum());
        });
    }
    m_summary = line;
    refreshSummaryLabel();
}

void ToolBlock::finishTeammateLive(const QString &outcome)
{
    if (!m_teammateLive)
        return;                          // 幂等：兜底扫与逐名终局不双收口
    m_teammateLive = false;
    stopLiveTimer();

    // 三种终局语义（见 AgentLoop::teammateSettled 注释）：自报完成点亮 ok 字形；
    // 退出/中止共用灰方块「无结果终态」（与 task 中断/常规卡 stopped 同纪律）
    if (outcome == QLatin1String("completed"))
    {
        m_titleLabel->setText(tr("队友 %1 已交付").arg(m_teammateName));
        applyOutcome("ok", QStringLiteral("\u2713"));
    }
    else if (outcome == QLatin1String("exited"))
    {
        m_titleLabel->setText(tr("队友 %1 已退出").arg(m_teammateName));
        applyOutcome("stopped", QStringLiteral("\u25a0"));
    }
    else
    {
        m_titleLabel->setText(tr("队友 %1 已中止").arg(m_teammateName));
        applyOutcome("stopped", QStringLiteral("\u25a0"));
    }
    setExpanded(false);
}

// ---- B3 常规工具事前 live 卡 ----

void ToolBlock::startToolLive(const QString &toolName, const QString &summary)
{
    if (m_live)
        return;
    m_live = true;
    // 进行态词条按工具族取词：压缩侧链是秒级到分钟级的摘要 LLM 往返（s18 补事前卡，
    // 见 CompactManager::phaseSink），「执行中」太泛，按词表同款朴素直译给「压缩中」；
    // 其余工具维持原形态，零行为变更
    m_liveTitle = (toolName == ToolNames::COMPACT) ? tr("压缩中") : tr("执行中");
    m_liveDots = 0;

    // 身份可见形态与终态卡同款（bash $ / 其余等宽标签 + 类别着色）——toolStarted
    // 已带 AgentLoopDetail::toolSummary 同源摘要，头部即展示「哪个工具 + 关键参数」的进行态版本；
    // 成败字形位隐藏（结果尚未产生）
    m_toolName = toolName;
    m_summary = summary;
    const bool prompt = usesPromptGlyph();
    m_iconLabel->setVisible(prompt);
    m_tagLabel->setVisible(!prompt);
    if (!prompt)
        m_tagLabel->setText(toolName);
    ToolTagKind::applyTo(m_tagLabel, toolName);
    m_outcomeLabel->hide();
    m_titleLabel->setText(liveText());
    refreshSummaryLabel();

    // 圆点轮播骨架（400ms 相位 0..3 循环）已下沉基类；保持 initCollapsed 折叠形态，
    // 不自动展开（与 task 卡同纪律）——高频工具执行时防内容区闪跳
    startLiveTimer();
}

void ToolBlock::finishToolLiveAborted()
{
    // 仅 live 进行态可收中断终局（已被 setToolExecution 收过终态/从未 live 均 no-op）
    if (!m_live)
        return;
    stopLiveTimer();

    // 中断终局（stop/error 收口时该工具不再经 toolOutputReady 回流）：标题切
    // 「已停止」+ 灰方块字形位，折叠留痕；输出区留空属预期（结果从未产生）
    m_titleLabel->setText(tr("已停止"));
    applyOutcome("stopped", QStringLiteral("\u25a0"));
    setExpanded(false);
}

void ToolBlock::applyOutcome(const char *state, const QString &glyph)
{
    // noqss 对齐批：原「动态属性喂 QSS 选择器 + unpolish/polish 重取样式」链路随 QSS
    // 退役——outcome 属性保留为判定源，字形色在此按属性现取（与 refreshTheme 重放共用
    // 同一收口 outcomeColor），字形用文本字符零新图标资源
    m_outcomeLabel->setText(glyph);
    m_outcomeLabel->setProperty("outcome", QLatin1String(state));
    m_outcomeLabel->show();
    QPalette pal = m_outcomeLabel->palette();
    pal.setColor(QPalette::WindowText,
                 outcomeColor(toolLook(FluThemeUtils::getUtils()->getTheme()), QLatin1String(state)));
    m_outcomeLabel->setPalette(pal);
}

QStringList ToolBlock::displayedSubagentLines() const
{
    QStringList display = m_subagentLines;
    if (m_subagentDropped > 0)
        display.prepend(tr("…更早 %1 条进度已省略").arg(m_subagentDropped));
    return display;
}

void ToolBlock::renderSubagentLog()
{
    // 经基类 setContentText 入账（进度卡恒折叠，懒物化下整体重组只重写 QString）
    setContentText(displayedSubagentLines().join(QLatin1Char('\n')));
}

QString ToolBlock::singleLineSummary() const
{
    // 头部单行显示：换行/制表压成空格，连续空白折叠（tooltip 与展开输出保留原文）
    QString line = m_summary;
    line.replace(QLatin1Char('\r'), QLatin1Char(' '));
    line.replace(QLatin1Char('\n'), QLatin1Char(' '));
    line.replace(QLatin1Char('\t'), QLatin1Char(' '));
    return line.simplified();
}

void ToolBlock::refreshSummaryLabel()
{
    if (m_summary.isEmpty())
    {
        m_summaryLabel->setText(QString());
        m_summaryLabel->setToolTip(QString());
        return;
    }

    const QString text = singleLineSummary();

    // 头部可用宽度 = 块宽 - 固定装饰（左右边距 12+10、前置标签、箭头 16、3 段间距 8*3）- 标题宽。
    // 前置标签：bash 为 16px 的 $；其余为按内容自适应的等宽工具名标签（sizeHint 含 QSS padding）
    const int leadWidth = usesPromptGlyph()
                              ? m_iconLabel->width()
                              : m_tagLabel->sizeHint().width();
    // 固定装饰一律取自单源（P2-D7）：16/8 此前是从 initHeader/createGlyphLabel
    // 手抄过来的字面量，改那边不会让这边报错，只会让省略号算错（表现为「命令行了尾」）。
    // 左右边距 12/10 是本类构造时传给 initHeader 的自有值，仍留在本处（不是抄来的）。
    static constexpr int kHeaderChrome = 12 + 10 + kGlyphSize + kHeaderSpacing * 3;
    // 成败字形位点亮时（终态卡）再占一个字形位宽 + 1 段间距；live 期隐藏不计。
    // 判据用 !isHidden() 不用 isVisible()：后者含祖先传导态，回放/新建期块尚未 show
    // 时恒 false → 这里少扣 24px → summary 省略过头撑爆头部 → 徽标被 QHBoxLayout 压
    // 到 minimumSizeHint、adjusted(±6) 画字即裁（用户截图「edit_file 显示不全，展开
    // 后正常」——展开的 resize 重跑本函数，此时已 show，判据碰巧正确）。
    // 同坑裁决先例见 ChatStatusStrip::isEmpty 注释（isHidden=控件自己的显隐意愿）。
    const int outcomeExt = !m_outcomeLabel->isHidden() ? kGlyphSize + kHeaderSpacing : 0;
    const int avail = qMax(40, width() - kHeaderChrome - outcomeExt - leadWidth
                                  - m_titleLabel->sizeHint().width());

    QFontMetrics fm(m_summaryLabel->font());
    m_summaryLabel->setText(fm.elidedText(text, Qt::ElideMiddle, avail));
    m_summaryLabel->setToolTip(text);
    m_header->setToolTip(usesPromptGlyph()
                             ? text
                             : QStringLiteral("%1  %2").arg(m_toolName, text));
}

void ToolBlock::onGeometryApplied()
{
    // 基类 resizeEvent 已按块宽定位头部/内容几何，此处重排关键参数省略
    refreshSummaryLabel();
}

void ToolBlock::refreshTheme()
{
    // noqss 对齐批：ToolBlock.qss 退役——头部三态色板 + 五段 label（$ 提示符/标题/关键
    // 参数等宽）+ 工具名标签语义色 + 输出区 inset + 成败字形位，全部按主题现取（toolLook 单源）
    const ToolLook look = toolLook(FluThemeUtils::getUtils()->getTheme());
    m_header->setLookFn([look](BlockHeader::State state) {
        switch (state)
        {
        case BlockHeader::State::Focus: return look.headerFocus;
        case BlockHeader::State::Hover: return look.headerHover;
        case BlockHeader::State::Base:  return look.headerBase;
        }
        return look.headerBase;
    });
    m_header->setCornerRadius(6); // 原 QSS #toolHeader border-radius: 6px
    styleLabel(m_iconLabel, look.icon, 14, true, monoFamilies());
    styleLabel(m_titleLabel, look.title, 13, false);
    styleLabel(m_summaryLabel, look.command, 12, false, monoFamilies());
    // 工具名标签：字色打底（中性档），语义色在 TagLabel::paintEvent 按 toolTagKind 属性现取
    styleLabel(m_tagLabel, look.tagText, 12, false, monoFamilies());
    m_tagLabel->update();
    // 输出区：淡染底 + 2px 左条 + 字色（原 QSS padding: 4px 8px 以 documentMargin 单值
    // 收口，水平对齐原 8px，与 thinkingContent 同口径）
    // 内容区 inset 配色：懒物化下折叠态 m_content 为空则跳过，ensureContent 建出控件后
    // 补调一次本函数（幂等）；下方字形位重着色与内容区无关，恒执行
    if (m_content)
    {
        InsetBrowser *inset = m_content; // 基类成员已是 InsetBrowser*，无需转型（转型曾打在基类实例上=越界写）
        inset->setInsetLook(look.outputBg, look.outputBorder);
        QPalette pal = inset->palette();
        pal.setColor(QPalette::Text, look.outputText);
        inset->setPalette(pal);
        inset->document()->setDocumentMargin(8);
    }
    // 成败字形位按当前 outcome 属性重取（终态卡在主题切换后保持状态色）
    if (m_outcomeLabel->isVisible() || m_outcomeLabel->property("outcome").isValid())
    {
        QPalette outcomePal = m_outcomeLabel->palette();
        outcomePal.setColor(QPalette::WindowText,
                            outcomeColor(look, m_outcomeLabel->property("outcome").toString()));
        m_outcomeLabel->setPalette(outcomePal);
    }
}

void ToolBlock::refreshIcons()
{
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    m_arrowLabel->setPixmap(FluIconUtils::getFluentIconPixmap(
        m_expanded ? FluAwesomeType::ChevronUp : FluAwesomeType::ChevronDown, theme, 14, 14));
}
