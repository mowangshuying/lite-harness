#include "ThinkingBlock.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QScrollBar>
#include <QTextCursor>
#include <QTimer>
#include <QtMath>

#include <FluThemeUtils.h> // noqss 对齐批：refreshTheme 现取主题
#include <FluUtils.h>

namespace {
// ---- noqss 对齐批：ThinkingBlock 三主题色板（1:1 翻译 stylesheet/<theme>/ThinkingBlock.qss；
// QSS 文件随迁移退役，出处在此留档）。头部 hover 态描边沿用基础态（原 QSS :hover 只写
// background），focus 态描边换主题强调色 + 一档加深（P1-6 焦点环口径）。
struct ThinkingLook
{
    BlockHeaderLook headerBase, headerHover, headerFocus;
    QColor title;   // #thinkingTitle 13px
    QColor preview; // #thinkingPreview 12px（淡于标题一档，叠头部底 ≥4.5:1 的既有口径）
    QColor contentBg;     // #thinkingContent background-color
    QColor contentBorder; // #thinkingContent border-left 2px
    QColor contentText;   // #thinkingContent color
};

inline ThinkingLook thinkingLook(FluTheme theme)
{
    ThinkingLook l;
    switch (theme)
    {
    case FluTheme::Dark:
        l.headerBase  = {QColor(43, 43, 43), QColor(255, 255, 255, 8)};
        l.headerHover = {QColor(47, 47, 47), QColor(255, 255, 255, 8)};
        l.headerFocus = {QColor(55, 55, 55), QColor(118, 185, 237)};
        l.title = QColor(163, 163, 163);
        l.preview = QColor(148, 148, 148);
        l.contentBg = QColor(255, 255, 255, 5);
        l.contentBorder = QColor(255, 255, 255, 12);
        l.contentText = QColor(163, 163, 163);
        break;
    case FluTheme::AtomOneDark:
        l.headerBase  = {QColor(43, 47, 55), QColor(56, 60, 68)};
        l.headerHover = {QColor(47, 51, 58), QColor(56, 60, 68)};
        l.headerFocus = {QColor(55, 59, 66), QColor(82, 139, 255)};
        l.title = QColor(171, 178, 191);
        l.preview = QColor(145, 152, 165);
        l.contentBg = QColor(255, 255, 255, 8);
        l.contentBorder = QColor(62, 68, 81);
        l.contentText = QColor(147, 157, 167);
        break;
    case FluTheme::Light:
    default:
        l.headerBase  = {QColor(243, 243, 243), QColor(0, 0, 0, 12)};
        l.headerHover = {QColor(236, 236, 236), QColor(0, 0, 0, 12)};
        l.headerFocus = {QColor(230, 230, 230), QColor(0, 90, 158)};
        l.title = QColor(96, 96, 96);
        l.preview = QColor(110, 110, 110);
        l.contentBg = QColor(0, 0, 0, 8);
        l.contentBorder = QColor(0, 0, 0, 24);
        l.contentText = QColor(92, 92, 92);
        break;
    }
    return l;
}
} // namespace

ThinkingBlock::ThinkingBlock(QWidget *parent) : CollapsibleBlock(parent)
{
    // 常规展开限高：进行态恒折叠不可见，故无压缩分支（见 expandedHeightCap 覆写）
    m_maxExpandedHeight = kMaxThinkingHeight;

    // ---- 标题栏：图标 + 耗时文案 + 折叠箭头 ----
    auto *headerLayout = initHeader("thinkingHeader", 12, 0, 10, 0);

    m_iconLabel = createGlyphLabel("thinkingIcon");
    m_titleLabel = createTitleLabel("thinkingTitle");
    m_arrowLabel = createGlyphLabel("thinkingArrow");
    // 进行态预览行（P1 思考块）：思考期间块保持折叠，最新输出行显示在这里 ——
    // 替代原先「自动展开 + 单行限高 + 钉底滚动」那套（块会张开，用户读成「一直在输出」）。
    // 占 stretch 位：空文本时也不让布局跳动；文本按可用宽度 ElideRight。
    m_previewLabel = createTitleLabel("thinkingPreview");
    m_previewLabel->setTextFormat(Qt::PlainText);

    headerLayout->addWidget(m_iconLabel);
    headerLayout->addWidget(m_titleLabel);
    headerLayout->addWidget(m_previewLabel, 1);
    headerLayout->addWidget(m_arrowLabel);

    // ---- 思考内容区：纯文本，尺寸固定为 min(自然高度, 上限)，动画期间仅平移 ----
    initContent("thinkingContent");

    // 主题装配必须在子类构造尾：此刻 m_iconLabel/m_arrowLabel 已赋值，
    // initTheme 内虚派发 refreshTheme/refreshIcons 才安全（基类构造期调虚函数的经典陷阱）
    initTheme();

    initCollapsed();
}

void ThinkingBlock::setThinkingContent(const QString &thinkingText)
{
    // 思考内容走纯文本路径（性能优于 HTML），文本颜色由 palette Text 控制（refreshTheme 设置）。
    // 经基类 setContentText 入账：回放写入时块恒折叠，懒物化下只存串不建文档，展开时回填
    setContentText(thinkingText);
}

void ThinkingBlock::setThinkingDuration(int seconds)
{
    m_durationSeconds = qMax(0, seconds);
    m_titleLabel->setText(durationText());
}

void ThinkingBlock::finishWithoutDuration()
{
    // Neutral terminal title without a duration claim; collapsed state is the
    // constructor default (initCollapsed), user expansion shows full content
    m_titleLabel->setText(tr("已完成思考"));
}

// ---- 流式进行态 ----

void ThinkingBlock::startLive()
{
    if (m_live)
        return;
    m_live = true;
    m_liveDots = 0;
    m_liveTail.clear();
    m_previewText.clear();
    m_titleLabel->setText(liveText());
    m_previewLabel->clear();

    // 圆点轮播骨架（400ms 懒建定时器）已下沉基类；预览行经 onLiveTick 同表刷新
    startLiveTimer();

    // 进行态不允许展开（用户裁决）：思考期间只看顶部预览行，结束后再手动展开看全文。
    // 若该块此前被展开过（同块复用 / 异常路径），这里强制收起，避免「张开」观感回归。
    if (m_expanded)
        setExpanded(false);
}

void ThinkingBlock::stopLive(int seconds)
{
    stopLiveTimer();
    setThinkingDuration(seconds);
    // 预览让位给终态标题；块保持折叠（进行态从未展开过，无需再折叠一次）。
    // 此后用户点头部即可展开看全文（toggleExpanded 不再受进行态闸门限制）。
    m_previewLabel->clear();
    m_previewText.clear();
    m_liveTail.clear();
}

void ThinkingBlock::appendLiveText(const QString &delta)
{
    // 经基类 appendContentText 入账：进行态恒折叠（startLive 强制收起 + toggleExpanded 拒绝），
    // 懒物化下折叠态没有文档，每 delta 只累加 QString——不再触发 contentsChanged→
    // scheduleMeasure 的逐 delta singleShot，也不再往文档片段表追加碎片
    appendContentText(delta);

    // 预览行只取「当前输出行」，故只保留文本末尾窗口：整段思考不常驻内存，
    // 取当前行也不需要全文。
    m_liveTail += delta;
    if (m_liveTail.size() > 512)
        m_liveTail = m_liveTail.right(512);

    // 不在此刷新预览：每 delta 刷标签会让头部每秒重排几十次，统一由 400ms 轮播 tick
    // （onLiveTick）刷新。钉底跟随同理删除 —— 进行态不允许展开，内容区不可见。
}

void ThinkingBlock::onLiveTick()
{
    updatePreview();
}

void ThinkingBlock::updatePreview()
{
    if (m_previewLabel == nullptr)
        return;
    // 当前输出行 = 末尾窗口里最后一个换行之后的部分
    const int nl = m_liveTail.lastIndexOf(QLatin1Char('\n'));
    QString line = (nl >= 0) ? m_liveTail.mid(nl + 1) : m_liveTail;
    line.replace(QLatin1Char('\r'), QLatin1Char(' '));
    line = line.trimmed();
    if (!line.isEmpty())
        m_previewText = line;
    // 刚换行、当前行尚无内容时保留上一行，避免预览闪空。
    // 宽度在布局完成前可能为 0：先放完整行，下一次 tick 再按真实宽度省略。
    const int avail = m_previewLabel->width();
    m_previewLabel->setText(avail > 0
                                ? m_previewLabel->fontMetrics().elidedText(m_previewText, Qt::ElideRight, avail)
                                : m_previewText);
}

QString ThinkingBlock::liveText() const
{
    // 进行态同步显示已耗时：让用户随时看到本轮思考跑了多久（不足 1 秒不占位，
    // 首帧标题早于起表，天然走此分支）。轮播每 400ms 重取文案，秒数随之跳动
    const QString dots = QStringLiteral(".").repeated(m_liveDots);
    const int elapsed = liveElapsedSeconds();
    if (elapsed < 1)
        return tr("思考中") + dots;
    return tr("思考中 · %1").arg(durationPhrase(elapsed)) + dots;
}

int ThinkingBlock::expandedHeightCap() const
{
    // 恒用构造期写入的完整限高：进行态已不允许展开（startLive 强制折叠），
    // 原先「进行态压缩为单行」的分支随之失效，删掉以免留一个走不到的口径
    return m_maxExpandedHeight;
}

void ThinkingBlock::toggleExpanded()
{
    // 进行态不允许展开（用户裁决）：思考期间只看顶部预览行，点头部无反应。
    // 终态（stopLive 之后 m_live 已复位）才允许展开看全文。
    if (m_live)
        return;
    setExpanded(!m_expanded);
}

void ThinkingBlock::refreshTheme()
{
    // noqss 对齐批：ThinkingBlock.qss 退役——头部三态色板 + 两段 label + 内容区 inset
    // 全部按主题现取（色板 thinkingLook 单源）；followTheme 首刷与 themeChanged 重放各调一次
    const ThinkingLook look = thinkingLook(FluThemeUtils::getUtils()->getTheme());
    m_header->setLookFn([look](BlockHeader::State state) {
        switch (state)
        {
        case BlockHeader::State::Focus: return look.headerFocus;
        case BlockHeader::State::Hover: return look.headerHover;
        case BlockHeader::State::Base:  return look.headerBase;
        }
        return look.headerBase;
    });
    m_header->setCornerRadius(6); // 原 QSS #thinkingHeader border-radius: 6px
    styleLabel(m_titleLabel, look.title, 13, false);
    styleLabel(m_previewLabel, look.preview, 12, false);
    // 内容区：淡染底 + 2px 左条 + 字色。原 QSS padding: 4px 8px 以 documentMargin 单值收口
    //（水平对齐原 8px；垂直 4→8 的差在折叠展开观感里不可辨）
    // 内容区 inset 配色：懒物化下折叠态 m_content 为空则跳过——ensureContent 建出控件后
    // 补调一次本函数（幂等），followTheme 首刷与 themeChanged 重放口径不变
    if (m_content)
    {
        InsetBrowser *inset = m_content; // 基类成员已是 InsetBrowser*，无需转型（转型曾打在基类实例上=越界写）
        inset->setInsetLook(look.contentBg, look.contentBorder);
        QPalette pal = inset->palette();
        pal.setColor(QPalette::Text, look.contentText);
        inset->setPalette(pal);
        inset->document()->setDocumentMargin(8);
    }
}

void ThinkingBlock::refreshIcons()
{
    const FluTheme theme = FluThemeUtils::getUtils()->getTheme();
    m_iconLabel->setPixmap(FluIconUtils::getFluentIconPixmap(FluAwesomeType::Lightbulb, theme, 16, 16));
    m_arrowLabel->setPixmap(FluIconUtils::getFluentIconPixmap(
        m_expanded ? FluAwesomeType::ChevronUp : FluAwesomeType::ChevronDown, theme, 14, 14));
}

QString ThinkingBlock::durationText() const
{
    return tr("思考了 %1").arg(durationPhrase(m_durationSeconds));
}

QString ThinkingBlock::durationPhrase(int seconds) const
{
    // 时长短语单源：终态「思考了 …」与进行态「思考中 · …」共用同一分支，
    // 避免两处各自演化出不同的秒/分口径
    if (seconds < 1)
        return tr("< 1 秒");
    if (seconds < 60)
        return tr("%1 秒").arg(seconds);
    return tr("%1 分 %2 秒").arg(seconds / 60).arg(seconds % 60);
}
