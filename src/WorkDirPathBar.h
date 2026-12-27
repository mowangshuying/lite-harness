#pragma once

#include <QString>
#include <QWidget>

class QLabel;
class QEvent;
class QToolButton;

/// 只读工作目录展示条：「工作目录  <中间省略的全路径>」
/// （caption QLabel#workDirCaption + 路径 QLabel#workDirPath）。
///
/// 自 NewChatPage / ChatSessionPage 两份同构代码提取：12px 次要灰字（字号在代码里
/// 设定，与 elide 的 QFontMetrics 量纲一致），路径 ToolTip 恒为全量、
/// 可见文本随 label 宽度中间省略（eventFilter 捕获 Resize 重算）。
///
/// 主题跟随（noqss 对齐批）：配色自治——构造尾自挂 ThemeAware::followTheme，
/// 字色走匿名区 workDirLook 色板（1:1 翻译原 NewChatPage.qss/ChatSessionPage.qss
/// 两页同值的 #workDir* 后代选择器），不再依赖宿主页面样式表。
///
/// 浏览按钮可选：enableBrowse() 追加 BrowseButton#workDirBrowse（自绘文字钮，
/// hover 提亮强调色 + rgba 淡染）并发 browseRequested()
/// （NewChatPage 用；ChatSessionPage 只读展示不带入口）。目录选取与持久化策略归页面，
/// 本组件只负责展示与交互透传。
class WorkDirPathBar : public QWidget
{
    Q_OBJECT

public:
    explicit WorkDirPathBar(QWidget *parent = nullptr);

    /// 设置展示路径（组件对目录本身无读写语义，页面是数据源）
    void setPath(const QString &path);
    QString path() const { return m_path; }

    /// 追加「浏览」按钮（幂等：重复调用直接忽略），点击经 browseRequested() 透传
    void enableBrowse();

signals:
    /// 浏览按钮被点击（页面连接后弹 QFileDialog 并回调 setPath()）
    void browseRequested();

protected:
    // QLabel Resize 事件：栏宽被页面 resizeEvent 钳制时 label 被动变宽窄，需重算中间省略
    bool eventFilter(QObject *watched, QEvent *event) override;

    // i18n 第八轮：常驻组件，LanguageChange 时重译「工作目录」题注与「浏览」钮
    void changeEvent(QEvent *event) override;

private:
    void refreshDisplay();
    // noqss 对齐批：题注/路径字色收口（workDirLook 单源）+ 浏览钮触发重绘
    //（其三态底/字色由 BrowseButton::paintEvent 按主题现取）。构造尾 followTheme
    // 首刷与 themeChanged 重放各调一次；enableBrowse 建钮后再补一次
    void applyThemeColors();

    QLabel *m_caption = nullptr;
    QLabel *m_pathLabel = nullptr;
    QToolButton *m_browseButton = nullptr; // enableBrowse 建的按钮（非空即已启用，作重复调用守卫）
    QString m_path; // 全路径；可见文本是它的省略快照
};
