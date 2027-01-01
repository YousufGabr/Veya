// "Updates" in QML: checks GitHub Releases latest.json, downloads and SHA-256 verifies the installer,
// and launches Inno Setup silently with auto-relaunch.
#pragma once
#include "Storage.h"
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>

namespace wb {
class AppController;

struct UpdateManifest {
    QString version;
    QString tag;
    QString publishedAt;
    QString notes;
    QString installerUrl;
    qint64 installerSize = 0;
    QString sha256;
    QString releaseUrl;
    QString minSupportedVersion;
};

class UpdateController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured CONSTANT)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    Q_PROPERTY(bool downloading READ downloading NOTIFY stateChanged)
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    Q_PROPERTY(bool bannerVisible READ bannerVisible NOTIFY stateChanged)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
    Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY stateChanged)
    Q_PROPERTY(qint64 installerSize READ installerSize NOTIFY stateChanged)
    Q_PROPERTY(QString installerSizeText READ installerSizeText NOTIFY stateChanged)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    Q_PROPERTY(double downloadProgress READ downloadProgress NOTIFY downloadProgressChanged)
    Q_PROPERTY(QString lastCheckedText READ lastCheckedText NOTIFY lastCheckedChanged)
    Q_PROPERTY(bool dialogOpen READ dialogOpen WRITE setDialogOpen NOTIFY dialogOpenChanged)
public:
    UpdateController(ISettings& settings, AppController& app, QObject* parent = nullptr);
    ~UpdateController() override;

    static bool isNewerVersion(const QString& remote, const QString& current);
    static bool isAllowedDownloadUrl(const QUrl& url);
    static Result<UpdateManifest> parseManifest(const QByteArray& jsonBytes);
    static QString fileSha256Hex(const QString& filePath);
    static QStringList buildInstallerArgs(bool portable, const QString& appDir);

    bool configured() const { return !m_manifestUrl.isEmpty(); }
    QString currentVersion() const;
    QString state() const { return m_state; }
    bool checking() const { return m_state == QLatin1String("checking"); }
    bool downloading() const;
    bool available() const { return m_available; }
    bool bannerVisible() const;
    QString latestVersion() const { return m_manifest.version; }
    QString releaseNotes() const { return m_manifest.notes; }
    qint64 installerSize() const { return m_manifest.installerSize; }
    QString installerSizeText() const;
    QString releaseUrl() const { return m_manifest.releaseUrl; }
    QString errorText() const { return m_errorText; }
    double downloadProgress() const { return m_downloadProgress; }
    QString lastCheckedText() const;
    bool dialogOpen() const { return m_dialogOpen; }
    void setDialogOpen(bool open);

    Q_INVOKABLE void checkForUpdates(bool manual = true);
    Q_INVOKABLE void openDialog();
    Q_INVOKABLE void remindLater();
    Q_INVOKABLE void skipVersion();
    Q_INVOKABLE void startDownload();
    Q_INVOKABLE void cancelDownload();

signals:
    void stateChanged();
    void downloadProgressChanged();
    void lastCheckedChanged();
    void dialogOpenChanged();

private:
    void setState(const QString& s, const QString& error = {});
    void setProgress(double p);
    void handleManifestReply(QNetworkReply* reply, bool manual);
    void handleDownloadFinished(QNetworkReply* reply);
    void abortDownload();
    void cleanupOldInstallers() const;
    static QString updatesDir();

    ISettings& m_settings;
    AppController& m_app;
    QNetworkAccessManager m_nam;
    QString m_manifestUrl;
    QString m_state = QStringLiteral("idle");
    UpdateManifest m_manifest;
    QString m_errorText;
    double m_downloadProgress = 0.0;
    bool m_available = false;
    bool m_dismissedThisSession = false;
    bool m_dialogOpen = false;
    bool m_downloadCancelled = false;
    QPointer<QNetworkReply> m_checkReply;
    QPointer<QNetworkReply> m_downloadReply;
    QFile m_partFile;
    QString m_partPath;
    QString m_finalPath;
};
}  // namespace wb
