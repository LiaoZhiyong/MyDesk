#pragma once

#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

class UpdateManager : public QObject {
    Q_OBJECT
public:
    enum class State {
        Idle,
        Checking,
        UpToDate,
        UpdateAvailable,
        Downloading,
        Installing,
        Error
    };
    Q_ENUM(State)

    struct ReleaseInfo {
        bool valid = false;
        QString tagName;
        QString version;       // normalized semantic version without leading v/V
        QString title;
        QString notes;
        QString pageUrl;
        QString assetName;
        QString assetUrl;       // browser_download_url (fallback / web download)
        QString apiAssetUrl;    // GitHub API asset URL; avoids github.com web DNS issues
        QString sha256;        // lowercase hex digest, empty when GitHub provides none
        qint64 assetSize = 0;
    };

    explicit UpdateManager(const QString &currentVersion, QObject *parent = nullptr);
    ~UpdateManager() override;

    State state() const { return m_state; }
    QString statusText() const { return m_statusText; }
    int progressPercent() const { return m_progressPercent; }
    const ReleaseInfo &release() const { return m_release; }
    QString currentVersion() const { return m_currentVersion; }
    bool canUpgrade() const { return m_state == State::UpdateAvailable && m_release.valid; }

    static int compareVersions(const QString &a, const QString &b);
    static ReleaseInfo parseReleaseJson(const QByteArray &json, QString *error = nullptr);

    void checkForUpdates(bool manual);
    void startUpgrade(const QString &configPath);
    void cancel();

signals:
    void stateChanged();
    void checkCompleted(bool updateAvailable, bool manual, const QString &message);
    void upgradeReadyToQuit();
    void upgradeFailed(const QString &message);

private:
    void setState(State state, const QString &statusText, int progressPercent = 0);
    void applyCheckResult(const ReleaseInfo &info, const QString &errorMessage, bool manual, quint64 generation);
    void applyUpgradeProgress(int percent, quint64 generation);
    void applyUpgradeFailure(const QString &message, quint64 generation);
    void applyUpgradeReady(const QString &scriptPath, const QString &zipPath,
                           const QString &configPath, quint64 generation);

    QString m_currentVersion;
    State m_state = State::Idle;
    QString m_statusText;
    int m_progressPercent = 0;
    ReleaseInfo m_release;
    std::shared_ptr<std::atomic_bool> m_cancelToken = std::make_shared<std::atomic_bool>(false);
    quint64 m_generation = 0;
};
