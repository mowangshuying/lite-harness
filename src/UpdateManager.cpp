// 自更新编排层实现：网络、落盘、校验、提权拉起安装器、进程交接。
//
// 分工纪律：所有「算得出但做错」的判断一律在 UpdateRules.h（纯头、进 ctest）；本 TU 只做
// IO、状态推进与进程交接。把判据写回这里等于让它当场失去全部直测覆盖——本文件链
// Qt6::Network 与 shell32，按 CMakeLists「仅允许 QtCore-only 引擎进测试清单」的硬纪律进不了 ctest。
//
// 全链零嵌套事件循环：网络走 QNetworkReply 信号；ShellExecuteW 的同步等待是系统模态
// UAC 的用户动作（用户不点谁都没进展），不是我们自建的嵌套循环。
//
// 安装器路线的时序依据（本机实测，见台账安装包批）：
//   · 非提权 shell 静默跑 admin 安装器 → exit 2 中止（UAC 无法应答）⇒ 必须 runas 提权；
//   · 运行中的 exe 会被 NSIS File 覆盖撞文件锁 ⇒ 拉起安装器后本实例必须尽快退出，
//     安装器侧再以 EXTRA_PREINSTALL Sleep 兜住「进程终止慢于文件复制」的竞态；
//   · FINISHPAGE_RUN 在 /S 静默模式不生效 ⇒ 新实例由安装器尾部 IfSilent+Exec 拉起（CMakeLists）。
// 旧 zip 换体路线（改名腾位/写入新体/marker 清残留）随 Program Files 形态一起退役，
// 其三条实测依据（运行中 exe 可改名/原路径可写/改名镜像不可删）不再被任何代码引用。

#include "UpdateManager.h"

#include "LitePaths.h"
#include "LiteLog.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QWidget>

#include <windows.h>
#include <shellapi.h>

namespace {

// 检查请求的总超时。API 调用是小请求，卡住不如报错——UI 上「检查中」无限转圈与
// 「已是最新」「网络不通」三者同形，是本功能最坏的观测面。
constexpr int kCheckTransferTimeoutMs = 15000;
// 下载静默超时：50MB 安装包不设总时限，但 30s 零字节进账即判链路已死。
constexpr int kDownloadIdleTimeoutMs = 30000;
// 进程交接的退出码：931 已被语言切换自重启占用（gallery 惯例），更新用 932，
// 让日志与外部观察者能区分两种自重启。
constexpr int kRestartForUpdateExitCode = 932;

} // namespace

UpdateManager::UpdateManager(QObject *parent)
    : QObject(parent), m_net(new QNetworkAccessManager(this))
{
}

UpdateManager::~UpdateManager()
{
    if (m_downloadFile) {
        m_downloadFile->close();
        delete m_downloadFile;
        m_downloadFile = nullptr;
    }
    delete m_downloadHash;
    m_downloadHash = nullptr;
    if (m_idleTimer) {
        m_idleTimer->stop();
        delete m_idleTimer;
        m_idleTimer = nullptr;
    }
    // 安装器批起无子进程需要收口（tar 解压已退役）；ShellExecute 拉起的安装器是
    // 独立进程，生命周期归它自己与 NSIS 卸载登记，本对象析构不追杀。
}

QString UpdateManager::repoSlug()
{
    // 产品身份单源：owner/repo 只在这里出现一次，URL 一律经 UpdateRules::releaseApiUrl 拼。
    return QStringLiteral("mowangshuying/lite-harness");
}

QString UpdateManager::updateDirPath() const
{
    return LitePaths::updateDirFor(LitePaths::configRoot());
}

QString UpdateManager::archivePath() const
{
    return LitePaths::updateArchivePathFor(LitePaths::configRoot());
}

UpdateManager::LayoutFacts UpdateManager::probeLayout()
{
    // 两项事实只在这里探一次，两个出口共用同一份值。
    LayoutFacts facts;
    const QString exeDir = QCoreApplication::applicationDirPath();
    // 发布包/安装包实测 bin/ 里有 Qt6Core.dll；开发态 build/bin 实测 0 个 Qt6*.dll
    // （windeployqt 只在 CPack staging 里跑）。这条探测就是开发态与安装形态的区分判据。
    facts.hasQtRuntime = QFileInfo::exists(exeDir + QStringLiteral("/Qt6Core.dll"));
    facts.hasConfigRoot = QFileInfo(LitePaths::configRoot()).isDir();
    // 「安装根可写」探测随 zip 换体一起退役：写安装树的是提权后的安装器，运行实例
    // 在 Program Files 下本来就不该可写（config/log 子目录的写权限由安装器 icacls 授权）。
    return facts;
}

bool UpdateManager::installLooksLikeRelease()
{
    const LayoutFacts facts = probeLayout();
    return UpdateRules::canSelfUpdate(facts.hasQtRuntime, facts.hasConfigRoot);
}

QString UpdateManager::selfUpdateRefusal()
{
    const LayoutFacts facts = probeLayout();
    return UpdateRules::refusalReason(facts.hasQtRuntime, facts.hasConfigRoot);
}

void UpdateManager::setStage(UpdateManager::Stage stage, const QString &detail)
{
    m_stage = stage;
    emit stageChanged(stage, detail);
}

void UpdateManager::cancel()
{
    m_cancelled = true;
    if (m_reply)
        m_reply->abort();
    setStage(Stage::Idle, QStringLiteral("cancelled"));
}

// ---------------------------------------------------------------- ① 检查

void UpdateManager::checkLatest()
{
    // 重入卫兵：m_reply 是单指针，在途时再发请求会覆写它——旧 reply 泄漏、其 readyRead
    // 闭包改读新 reply，下载数据不再落盘/入哈希，好包最终被误报 digest_mismatch。
    // 不改 stage：忙态回流不得打断在途流程的观测面（UI 侧对 busy 令牌同样不落文案）。
    if (isBusy()) {
        emit checkFinished(false, QString(), QStringLiteral("busy"));
        return;
    }
    if (!installLooksLikeRelease()) {
        // 开发态直接拒，并给出可辨原因——不能让它长得像「没有新版本」。
        emit checkFinished(false, QString(), selfUpdateRefusal());
        return;
    }
    const QString url = UpdateRules::releaseApiUrl(repoSlug());
    if (url.isEmpty()) {
        emit checkFinished(false, QString(), QStringLiteral("bad_repo_slug"));
        return;
    }

    m_cancelled = false;
    setStage(Stage::Checking, QString());

    QNetworkRequest req{QUrl(url)};
    // UA 是硬要求（本机实测：不带 UA 被 GitHub 直接拒答，而该失败在 UI 上与
    // 「已是最新」「网络不通」三者同形）。
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  UpdateRules::userAgentFor(QCoreApplication::applicationVersion()));
    req.setTransferTimeout(kCheckTransferTimeoutMs);

    m_reply = m_net->get(req);
    connect(m_reply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        const bool cancelled = m_cancelled;
        reply->deleteLater();
        if (cancelled)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            const QString detail = QStringLiteral("network: %1").arg(reply->errorString());
            setStage(Stage::Failed, detail);
            emit checkFinished(false, QString(), detail);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) {
            setStage(Stage::Failed, QStringLiteral("bad_json"));
            emit checkFinished(false, QString(), QStringLiteral("bad_json"));
            return;
        }
        const QJsonObject release = doc.object();
        m_remoteTag = release.value(QStringLiteral("tag_name")).toString();
        const QJsonArray assets = release.value(QStringLiteral("assets")).toArray();

        // 只取 win64 安装包（判据单源纯头）：将来 Release 若挂 mac/linux 或工具类资产，
        // 「取第一个 .exe」会把错平台/错用途的安装器拖下来提权执行——安装器以 admin 跑，
        // 下错包比 zip 时代严重一个量级，必须严格后缀 + tag 双过滤。
        QStringList names;
        for (const QJsonValue &v : assets)
            names.append(v.toObject().value(QStringLiteral("name")).toString());
        const QString assetName = UpdateRules::pickAssetName(names, m_remoteTag);
        if (assetName.isEmpty()) {
            setStage(Stage::Failed, QStringLiteral("no_win64_asset"));
            emit checkFinished(false, m_remoteTag, QStringLiteral("no_win64_asset"));
            return;
        }
        QJsonObject chosen;
        for (const QJsonValue &v : assets) {
            const QJsonObject asset = v.toObject();
            if (asset.value(QStringLiteral("name")).toString() == assetName) {
                chosen = asset;
                break;
            }
        }
        m_assetUrl = chosen.value(QStringLiteral("browser_download_url")).toString();
        // digest 缺失即拒绝：没有校验和就不下载不安装（纯头 digestMatches 的 fail-closed）。
        m_apiDigest = UpdateRules::normalizeDigest(chosen.value(QStringLiteral("digest")).toString());
        m_assetSize = UpdateRules::assetSizeOrUnknown(
            static_cast<qint64>(chosen.value(QStringLiteral("size")).toDouble()));
        if (m_apiDigest.isEmpty() || m_assetUrl.isEmpty()) {
            setStage(Stage::Failed, QStringLiteral("no_digest"));
            emit checkFinished(false, m_remoteTag, QStringLiteral("no_digest"));
            return;
        }

        const bool hasUpdate = UpdateRules::isUpdateAvailable(
            QCoreApplication::applicationVersion(), m_remoteTag);
        setStage(Stage::Idle, hasUpdate ? QStringLiteral("update_available")
                                        : QStringLiteral("up_to_date"));
        emit checkFinished(hasUpdate, m_remoteTag, QString());
    });
}

// ---------------------------------------------------- ②③ 下载 / 校验

void UpdateManager::stageUpdate(const QString &assetUrl, const QString &apiDigest, qint64 declaredSize)
{
    // 重入卫兵（同 checkLatest）：在途时再进会泄漏上一轮的 hash/file/idleTimer，
    // 且两个下载流写同一个归档路径。不改 stage，只回 busy。
    if (isBusy()) {
        emit staged(false, QStringLiteral("busy"));
        return;
    }
    m_apiDigest = UpdateRules::normalizeDigest(apiDigest.isEmpty() ? m_apiDigest : apiDigest);
    m_assetUrl = assetUrl.isEmpty() ? m_assetUrl : assetUrl;
    m_assetSize = declaredSize > 0 ? declaredSize : m_assetSize;
    if (m_apiDigest.isEmpty() || m_assetUrl.isEmpty()) {
        setStage(Stage::Failed, QStringLiteral("no_digest"));
        emit staged(false, QStringLiteral("no_digest"));
        return;
    }

    QDir().mkpath(updateDirPath());
    QFile::remove(archivePath()); // 上次失败的残档不得参与本次校验

    m_cancelled = false;
    m_downloadHash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_downloadFile = new QFile(archivePath());
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString detail = QStringLiteral("open_failed: %1").arg(m_downloadFile->errorString());
        delete m_downloadFile;
        m_downloadFile = nullptr;
        delete m_downloadHash;
        m_downloadHash = nullptr;
        setStage(Stage::Failed, detail);
        emit staged(false, detail);
        return;
    }

    setStage(Stage::Downloading, QString());

    QNetworkRequest req{QUrl(m_assetUrl)};
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  UpdateRules::userAgentFor(QCoreApplication::applicationVersion()));
    m_reply = m_net->get(req);

    // 静默看门狗：大文件不设总时限，但链路死掉必须能收口。
    m_idleTimer = new QTimer(this);
    m_idleTimer->setInterval(kDownloadIdleTimeoutMs);
    m_idleTimer->setSingleShot(true);
    connect(m_idleTimer, &QTimer::timeout, this, [this]() {
        if (m_reply)
            m_reply->abort();
    });
    m_idleTimer->start();

    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (m_idleTimer)
            m_idleTimer->start(); // 有进账即续命
        emit progressChanged(received, total > 0 ? total : m_assetSize);
    });
    connect(m_reply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_downloadFile || !m_reply)
            return;
        const QByteArray chunk = m_reply->readAll();
        if (chunk.isEmpty())
            return;
        if (m_downloadHash)
            m_downloadHash->addData(chunk); // 边下边算：50MB 安装包不二次全量读盘
        if (m_downloadFile->write(chunk) != chunk.size()) {
            m_downloadFile->close();
            if (m_reply)
                m_reply->abort();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, [this]() { onArchiveWritten(); });
}

void UpdateManager::onArchiveWritten()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    const bool cancelled = m_cancelled;
    if (reply)
        reply->deleteLater();
    if (m_idleTimer) {
        m_idleTimer->stop();
        m_idleTimer->deleteLater();
        m_idleTimer = nullptr;
    }
    if (m_downloadFile) {
        m_downloadFile->close();
        delete m_downloadFile;
        m_downloadFile = nullptr;
    }
    if (cancelled) {
        QFile::remove(archivePath());
        // 摘要是 `new QCryptographicHash`（stageUpdate 里裸 new、无父对象），三条终局路径
        // 必须成对释放：错误分支与成功路径都删了，独漏本分支——下一次 stageUpdate 直接覆盖
        // 指针，于是每次「下载中→取消」永久泄漏一枚（50MB 下载的增量哈希，含内部 buffer）。
        delete m_downloadHash;
        m_downloadHash = nullptr;
        setStage(Stage::Idle, QStringLiteral("cancelled"));
        return;
    }
    if (reply && reply->error() != QNetworkReply::NoError) {
        const QString detail = QStringLiteral("download: %1").arg(reply->errorString());
        QFile::remove(archivePath());
        delete m_downloadHash;
        m_downloadHash = nullptr;
        setStage(Stage::Failed, detail);
        emit staged(false, detail);
        return;
    }

    setStage(Stage::Verifying, QString());
    const QString computed = m_downloadHash
        ? QString::fromLatin1(m_downloadHash->result().toHex())
        : QString();
    delete m_downloadHash;
    m_downloadHash = nullptr;

    if (!UpdateRules::digestMatches(computed, m_apiDigest)) {
        // 校验不过：删档、绝不提权执行。安装器以 admin 运行，这一步是唯一防线。
        QFile::remove(archivePath());
        setStage(Stage::Failed, QStringLiteral("digest_mismatch"));
        emit staged(false, QStringLiteral("digest_mismatch"));
        return;
    }

    // 校验通过：安装包在位（.update/incoming.exe），等用户确认「安装并重启」再拉起。
    // 不在此处自动 runInstaller——提权与退出重启必须经用户明确确认（UI 二次问句）。
    setStage(Stage::ReadyToInstall, QString());
    emit staged(true, QString());
}

// ---------------------------------------------------- ④ 提权拉起安装器 / 进程交接

bool UpdateManager::runInstaller(QWidget *window, QString *error)
{
    // 失败一律先写 stage 外变量再按指针非空写出（applySwap 时代的解引用教训同构）。
    // 除 not_staged/installer_missing 外**都不改 stage**：安装包已校验在盘，拒一次 UAC
    // 不该把用户推回「重新下载」——ReadyToInstall 原地保留，重试只再花一次 ShellExecute。
    auto fail = [&](const QString &reason, bool resetStage) -> bool {
        if (resetStage)
            setStage(Stage::Failed, reason);
        if (error)
            *error = reason;
        return false;
    };

    if (m_stage != Stage::ReadyToInstall)
        return fail(QStringLiteral("not_staged"), true);
    const QString installer = archivePath();
    if (!QFileInfo::exists(installer))
        return fail(QStringLiteral("installer_missing"), true);

    // 提权拉起（同步等 UAC 应答）：runas + /S 静默。返回值 ≤32 为失败码——
    // SE_ERR_ABORT(1)/SE_ERR_ACCESSDENIED(5) 覆盖「用户拒了 UAC」。ShellExecuteW 声明
    // 返回 HINSTANCE（指针形态），C++ 不做隐式指针→整转换，比较处显式落 INT_PTR。
    const HINSTANCE rc = ShellExecuteW(nullptr, L"runas",
                                       reinterpret_cast<LPCWSTR>(installer.utf16()),
                                       L"/S", nullptr, SW_HIDE);
    if (reinterpret_cast<INT_PTR>(rc) <= 32)
        return fail(QStringLiteral("installer_declined"), false);

    // 安装器已在提权上下文启动。本实例必须尽快退出释放文件锁：退出走 window->close()
    // 的「任务仍在运行」守卫——自更新不是这条守卫的豁免理由（丢未完成回合是数据丢失级）。
    // 守卫被取消的坏边：安装器会因文件锁部分失败，但应用无恙、装完手动重启即可（用户
    // 已确认的体验取舍，见 UpdateManager.h 时序注释）。
    if (window && !window->close()) {
        LOG_WARN << "[update] installer launched but exit guard cancelled; installer may fail on locked files";
        return fail(QStringLiteral("exit_guard_cancelled"), false);
    }

    setStage(Stage::Installing, QString());
    LOG_INFO << "[update] installer launched elevated, exiting for upgrade to" << m_remoteTag;
    // 末窗关闭已同步触发 quit()（exitCode=0），而 exit() 先同步改写 exitCode、
    // 事件循环处理 Quit 时才读取——故 932 覆盖 0，与语言重启的 931 同款语义。
    qApp->exit(kRestartForUpdateExitCode);
    return true;
}
