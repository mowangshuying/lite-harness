#pragma once

#include <QPushButton>

class SendMsgButton : public QPushButton
{
    Q_OBJECT
public:
    SendMsgButton(QWidget *parent = nullptr);
    ~SendMsgButton();

    /// 两形态单源切换：false=发送箭头（默认，NewChatPage 恒此态零变化），
    /// true=停止方块（会话页回合运行中由 ChatMsgEdit 注入）。形态经
    /// ThemeColors::sendButtonLook 的 stopMode 分支做钮环染色，图标随形态在
    /// updateIcon 换字形
    void setStopMode(bool stop);

protected:
    /// 自绘（noqss 对齐批）：圆角钮体（三态色板 ThemeColors::sendButtonLook，
    /// hover/pressed 由 underMouse/isDown 判定）+ 居中图标。原
    /// ThemeAware::bind("SendMsgButton.qss") 的 QSS 链路退役
    void paintEvent(QPaintEvent *event) override;

    /// 按当前形态重取字形图标（组件特有行为；画笔恒白不随主题，
    /// 主题切换经 followTheme 走 update 重绘）
    void updateIcon();

    bool m_stopMode = false; // 停止形态标记（默认发送）
};
