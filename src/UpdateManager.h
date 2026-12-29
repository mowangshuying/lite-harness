#pragma once

// 自更新编排层：检查 → 下载 → 校验 → 提权拉起 NSIS 安装器 → 本实例退出 → 安装器覆盖并拉起新实例。
//
// 分工纪律（与 ProjectInstructions.h / AgentLoopInstructions.cpp 同构）：
// 所有「算得出但做错」的判断一律在 UpdateRules.h（纯头、可 ctest）；本类只做 IO、
// 状态推进与进程交接。本类链 Qt6::Network 与 shell32，因而**永不进 ctest 清单**——
// 若有人把判据写回这里，它就当场失去全部直测覆盖。
//
// 全链零嵌套事件循环：网络走 QNetworkReply 信号；提权拉起用 ShellExecuteW（同步等 UAC
// 结果，属系统模态用户动作，不是嵌套循环）。
//
// 形态沿革（细节见台账 s17.12 批与安装包批）：
//   · s17.12~s19.5 走「zip 下载 → tar 解包 → 改名腾位就地换体 → 新实例删残留」，
//     依赖三条实测：运行中 exe 可改名、原路径可写新体、改名后的镜像不可删。
//   · 发布形态改为仅 NSIS 安装包（用户裁决：停发 zip、装 C:\Program Files\lite-harness）后，
//     换体路线天然死亡——非提权进程写不动 Program Files；且安装树 config/log 的写权限
//     由安装器 icacls 授权 Users 解决。旧实测依据随换体一起退役，不再适用。
//   · 存量旧实例（只认 zip）在新 Release 停发 zip 后自更新断粮，需手动装一次安装包过渡
//     （用户裁决 A 立即断，接受）。
//
// 更新时序（用户已确认的体验）：
//   下载校验通过（ReadyToInstall）→ 用户点「安装并重启」→ ShellExecuteW runas /S（弹一次
//   UAC）→ 拉起成功才走 window->close() 退出守卫 → qApp->exit(932)；安装器静默覆盖安装树
//   并拉起新实例（NSIS IfSilent Exec）。UAC 被拒 = 应用继续运行、可重试；守卫被取消 =
//   安装器因文件锁部分失败，应用无恙、稍后重试——两个坏边都只损失「这次更新」。

#include <QObject>
#include <QString>

#include "UpdateRules.h"

class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QTimer;
class QCryptographicHash; // m_downloadHash 成员指针（边下边算），定义在 .cpp include
class QWidget; // runInstaller 的形参；定义在 .cpp 里 include（此处只需指针）

class UpdateManager : public QObject
{
    Q_OBJECT
public:
    // 状态机的阶段。UI 只按阶段渲染文案，不自行推断进度。
    enum class Stage {
        Idle,
        Checking,
        Downloading,
        Verifying,
        ReadyToInstall, // 安装包已落地并校验通过，等待用户点「安装并重启」
        Installing,     // 安装器已提权拉起，本实例正在退出（终态，不会再变）
        Failed,
    };
    Q_ENUM(Stage)

    explicit UpdateManager(QObject *parent = nullptr);
    ~UpdateManager() override;

    // 产品身份单源：owner/repo 只在这里出现一次，URL 拼装经 UpdateRules::releaseApiUrl。
    static QString repoSlug();

    // 安装布局探测：两项事实只在这里探一次，两个出口共用同一份值——
    // 各写一遍就会有一处过期，而「能不能更新」与「为什么不能」必须来自同一次观测。
    // writable 已随换体形态退役（写安装树的是提权安装器，不是运行实例）。
    struct LayoutFacts {
        bool hasQtRuntime = false;
        bool hasConfigRoot = false;
    };
    static LayoutFacts probeLayout();
    static bool installLooksLikeRelease();
    static QString selfUpdateRefusal();

    // ① 检查：异步 GET releases/latest。结果经 checkFinished 交付。
    void checkLatest();

    // ②③ 下载 + digest 校验。全程不触碰安装树，失败即弃，可随时 cancel()。
    // 校验通过 → Stage::ReadyToInstall + emit staged(true)；安装动作在 runInstaller。
    void stageUpdate(const QString &assetUrl, const QString &apiDigest, qint64 declaredSize);

    // ④ 提权拉起安装器（ShellExecuteW runas + /S 静默）并交接进程：
    // 成功拉起 → window->close() 过「任务仍在运行」守卫 → qApp->exit(932)。
    // UAC 被拒/拉起失败 → false 且**不改 stage**（安装包已在校验位，仍 ReadyToInstall，
    // 用户直接重试不必重下载）；守卫被取消 → false（安装器已在跑，可能撞文件锁部分失败，
    // 应用无恙）。失败原因经 error 出参交付（installer_declined / exit_guard_cancelled /
    // installer_missing / not_staged）。调用方必须先拿到用户对「将退出并重启、需要管理员
    // 授权」的明确确认。
    bool runInstaller(QWidget *window, QString *error);

    Stage stage() const { return m_stage; }
    QString remoteTag() const { return m_remoteTag; }
    QString remoteAssetUrl() const { return m_assetUrl; }
    QString remoteDigest() const { return m_apiDigest; }
    qint64 remoteSize() const { return m_assetSize; }

    void cancel();

signals:
    // hasUpdate=false 且 error 为空 = 已是最新；error 非空 = 检查失败（与「没更新」必须可辨）。
    void checkFinished(bool hasUpdate, const QString &remoteTag, const QString &error);
    void stageChanged(UpdateManager::Stage stage, const QString &detail);
    void progressChanged(qint64 received, qint64 total);
    void staged(bool ok, const QString &error);

private:
    void setStage(UpdateManager::Stage stage, const QString &detail);
    // 在途判定：网络请求在跑即忙。校验是同步段、无事件循环，不存在「阶段在忙但指针已空」
    // 的可重入窗口；Installing 是终态（本实例正在退出），同样视为忙。
    bool isBusy() const { return m_reply != nullptr || m_stage == Stage::Installing; }
    QString updateDirPath() const;
    QString archivePath() const;

    void onArchiveWritten(); // 下载完成 → 进校验 → 通过后 ReadyToInstall

    QNetworkAccessManager *m_net = nullptr;
    QNetworkReply *m_reply = nullptr;             // 在途请求（检查或下载），cancel() 的对象
    QFile *m_downloadFile = nullptr;              // 下载落盘句柄（仅下载期非空）
    QTimer *m_idleTimer = nullptr;                // 下载静默看门狗（有进账即续命）
    QCryptographicHash *m_downloadHash = nullptr; // 边下边算的摘要（50MB 不二次全量读盘）
    QString m_remoteTag;
    QString m_assetUrl;
    QString m_apiDigest;
    qint64 m_assetSize = -1;
    Stage m_stage = Stage::Idle;
    bool m_cancelled = false;
};
