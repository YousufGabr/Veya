#include "UpdateController.h"
#include "AppController.h"
#include "Branding.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QVersionNumber>

namespace wb {
namespace {

constexpr qint64 AutoCheckIntervalMs = 12LL * 3600 * 1000;
constexpr qint64 HashChunkBytes = 64 * 1024;
constexpr int ManifestTimeoutMs = 15000;
constexpr int DownloadTimeoutMs = 60000;

bool isHexSha256(const QString& s) {
    if (s.size() != 64) return false;
    for (const QChar c : s) {
        const ushort u = c.unicode();
        const bool ok = (u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f') || (u >= u'A' && u <= u'F');
        if (!ok) return false;
    }
    return true;
}

QVersionNumber parseStrictVersion(const QString& raw, bool* okOut = nullptr) {
    const QString trimmed = raw.trimmed();
    qsizetype suffixIndex = -1;
    const QVersionNumber v = QVersionNumber::fromString(trimmed, &suffixIndex);
    const bool valid = !v.isNull() && suffixIndex == trimmed.size();
    if (okOut) *okOut = valid;
    return valid ? v : QVersionNumber();
}

}  // namespace

UpdateController::UpdateController(ISettings& settings, AppController& app, QObject* parent)
    : QObject(parent), m_settings(settings), m_app(app), m_manifestUrl(QStringLiteral(WB_UPDATE_MANIFEST_URL).trimmed()) {
    connect(&m_settings, &ISettings::changed, this, [this](const QString& key) {
        if (key == QLatin1String("lastUpdateCheckMs")) emit lastCheckedChanged();
        else if (key == QLatin1String("skippedUpdateVersion")) emit stateChanged();
    });
    if (configured() && !qEnvironmentVariableIsSet("WB_DISABLE_UPDATE_CHECK")) {
        QPointer<UpdateController> self(this);
        QTimer::singleShot(2500, this, [self] {
            if (self) self->checkForUpdates(false);
        });
        QTimer::singleShot(5000, this, [self] {
            if (self) self->cleanupOldInstallers();
        });
    }
}

UpdateController::~UpdateController() {
    if (m_checkReply) {
        m_checkReply->disconnect(this);
        m_checkReply->abort();
        m_checkReply->deleteLater();
    }
    abortDownload();
}

bool UpdateController::isNewerVersion(const QString& remote, const QString& current) {
    bool remoteOk = false;
    bool currentOk = false;
    const QVersionNumber r = parseStrictVersion(remote, &remoteOk);
    const QVersionNumber c = parseStrictVersion(current, &currentOk);
    if (!remoteOk || !currentOk) return false;
    return QVersionNumber::compare(r, c) > 0;
}

bool UpdateController::isAllowedDownloadUrl(const QUrl& url) {
    if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0) return false;
    const QString host = url.host().toLower();
    return host == QLatin1String("github.com")
        || host == QLatin1String("objects.githubusercontent.com")
        || host == QLatin1String("release-assets.githubusercontent.com");
}

Result<UpdateManifest> UpdateController::parseManifest(const QByteArray& jsonBytes) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return {{}, tr("The update manifest could not be read.")};
    }
    const QJsonObject o = doc.object();
    const QString version = o.value(QStringLiteral("version")).toString().trimmed();
    bool verOk = false;
    parseStrictVersion(version, &verOk);
    if (!verOk) return {{}, tr("The update manifest contains an invalid version.")};

    const QString installerUrl = o.value(QStringLiteral("installerUrl")).toString().trimmed();
    if (!isAllowedDownloadUrl(QUrl(installerUrl))) {
        return {{}, tr("The update download address is not allowed.")};
    }

    const QString sha256 = o.value(QStringLiteral("sha256")).toString().trimmed().toLower();
    if (!isHexSha256(sha256)) {
        return {{}, tr("The update manifest contains an invalid checksum.")};
    }

    const QJsonValue sizeVal = o.value(QStringLiteral("installerSize"));
    qint64 size = 0;
    if (!sizeVal.isUndefined() && !sizeVal.isNull()) {
        if (!sizeVal.isDouble()) return {{}, tr("The update manifest contains an invalid file size.")};
        size = sizeVal.toInteger(-1);
        if (size < 0) return {{}, tr("The update manifest contains an invalid file size.")};
    }

    UpdateManifest m;
    m.version = version;
    m.tag = o.value(QStringLiteral("tag")).toString().trimmed();
    m.publishedAt = o.value(QStringLiteral("publishedAt")).toString().trimmed();
    m.notes = o.value(QStringLiteral("notes")).toString();
    m.installerUrl = installerUrl;
    m.installerSize = size;
    m.sha256 = sha256;
    m.releaseUrl = o.value(QStringLiteral("releaseUrl")).toString().trimmed();
    m.minSupportedVersion = o.value(QStringLiteral("minSupportedVersion")).toString().trimmed();
    return {m, {}};
}

QString UpdateController::fileSha256Hex(const QString& filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buf;
    buf.resize(HashChunkBytes);
    while (!f.atEnd()) {
        const qint64 n = f.read(buf.data(), buf.size());
        if (n < 0) return {};
        if (n > 0) hash.addData(QByteArrayView(buf.constData(), n));
    }
    return QString::fromLatin1(hash.result().toHex());
}

QStringList UpdateController::buildInstallerArgs(bool portable, const QString& appDir) {
    QStringList args{QStringLiteral("/SILENT"), QStringLiteral("/SUPPRESSMSGBOXES")};
    if (portable) {
        args << QStringLiteral("/PORTABLE=1")
             << QStringLiteral("/DIR=%1").arg(QDir::toNativeSeparators(appDir));
    }
    args << QStringLiteral("/RELAUNCH=1");
    return args;
}

QString UpdateController::currentVersion() const { return QStringLiteral(WB_APP_VERSION); }

bool UpdateController::downloading() const {
    return m_state == QLatin1String("downloading")
        || m_state == QLatin1String("verifying")
        || m_state == QLatin1String("installing");
}

bool UpdateController::bannerVisible() const {
    return m_available
        && !m_dismissedThisSession
        && m_manifest.version != m_settings.skippedUpdateVersion();
}

QString UpdateController::installerSizeText() const {
    if (m_manifest.installerSize <= 0) return {};
    return QLocale().formattedDataSize(m_manifest.installerSize, 1, QLocale::DataSizeTraditionalFormat);
}

QString UpdateController::lastCheckedText() const {
    const qint64 ms = m_settings.lastUpdateCheckMs();
    if (ms <= 0) return {};
    return QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms), QLocale::ShortFormat);
}

void UpdateController::setDialogOpen(bool open) {
    if (m_dialogOpen == open) return;
    m_dialogOpen = open;
    emit dialogOpenChanged();
}

void UpdateController::setState(const QString& s, const QString& error) {
    if (m_state == s && m_errorText == error) return;
    m_state = s;
    m_errorText = error;
    emit stateChanged();
}

void UpdateController::setProgress(double p) {
    const double clamped = std::clamp(p, 0.0, 1.0);
    if (qFuzzyCompare(m_downloadProgress + 1.0, clamped + 1.0)) return;
    m_downloadProgress = clamped;
    emit downloadProgressChanged();
}

QString UpdateController::updatesDir() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(base).filePath(QStringLiteral("Updates"));
}

void UpdateController::cleanupOldInstallers() const {
    const QDir dir(updatesDir());
    if (!dir.exists()) return;
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo& fi : entries) {
        if (m_downloadReply && (fi.absoluteFilePath() == m_partPath || fi.absoluteFilePath() == m_finalPath)) continue;
        QFile::remove(fi.absoluteFilePath());
    }
}

void UpdateController::checkForUpdates(bool manual) {
    if (!configured() || checking() || downloading()) return;
    if (!manual) {
        const qint64 last = m_settings.lastUpdateCheckMs();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (last > 0 && now - last < AutoCheckIntervalMs) return;
    }

    const QUrl url(m_manifestUrl);
    if (!isAllowedDownloadUrl(url)) {
        if (manual) setState(QStringLiteral("error"), tr("The update server address is invalid."));
        return;
    }

    setState(QStringLiteral("checking"));
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(ManifestTimeoutMs);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral(WB_APP_NAME "/" WB_APP_VERSION));

    QNetworkReply* reply = m_nam.get(req);
    m_checkReply = reply;
    connect(reply, &QNetworkReply::redirected, this, [reply](const QUrl& target) {
        if (!isAllowedDownloadUrl(target)) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, manual] {
        handleManifestReply(reply, manual);
    });
}

void UpdateController::handleManifestReply(QNetworkReply* reply, bool manual) {
    if (m_checkReply == reply) m_checkReply = nullptr;
    const auto err = reply->error();
    const QUrl finalUrl = reply->url();
    const QByteArray body = reply->readAll();
    reply->deleteLater();

    if (err != QNetworkReply::NoError || !isAllowedDownloadUrl(finalUrl)) {
        if (manual) {
            setState(QStringLiteral("error"), tr("Could not check for updates. Check your internet connection and try again."));
        } else {
            setState(QStringLiteral("idle"));
        }
        return;
    }

    const Result<UpdateManifest> parsed = parseManifest(body);
    if (!parsed) {
        if (manual) setState(QStringLiteral("error"), parsed.error);
        else setState(QStringLiteral("idle"));
        return;
    }

    m_settings.setLastUpdateCheckMs(QDateTime::currentMSecsSinceEpoch());
    emit lastCheckedChanged();

    m_manifest = *parsed.value;
    if (isNewerVersion(m_manifest.version, currentVersion())) {
        m_available = true;
        if (manual) {
            m_dismissedThisSession = false;
            if (m_settings.skippedUpdateVersion() == m_manifest.version) {
                m_settings.setSkippedUpdateVersion({});
            }
        }
        setState(QStringLiteral("available"));
        if (manual) setDialogOpen(true);
    } else {
        m_available = false;
        setState(manual ? QStringLiteral("upToDate") : QStringLiteral("idle"));
    }
}

void UpdateController::openDialog() {
    if (!m_available) return;
    setDialogOpen(true);
}

void UpdateController::remindLater() {
    m_dismissedThisSession = true;
    setDialogOpen(false);
    emit stateChanged();
}

void UpdateController::skipVersion() {
    if (m_available && !m_manifest.version.isEmpty()) {
        m_settings.setSkippedUpdateVersion(m_manifest.version);
    }
    setDialogOpen(false);
    emit stateChanged();
}

void UpdateController::startDownload() {
    if (!m_available || downloading()) return;
    const QUrl url(m_manifest.installerUrl);
    if (!isAllowedDownloadUrl(url)) {
        setState(QStringLiteral("error"), tr("The update download address is not allowed."));
        return;
    }

    const QString dirPath = updatesDir();
    if (!QDir().mkpath(dirPath)) {
        setState(QStringLiteral("error"), tr("Could not create the updates folder."));
        return;
    }

    const QString fileName = QStringLiteral(WB_APP_NAME "-%1-Setup.exe").arg(m_manifest.version);
    m_finalPath = QDir(dirPath).filePath(fileName);
    m_partPath = m_finalPath + QStringLiteral(".part");
    QFile::remove(m_partPath);
    QFile::remove(m_finalPath);

    m_partFile.setFileName(m_partPath);
    if (!m_partFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setState(QStringLiteral("error"), tr("Could not save the update file."));
        return;
    }

    m_downloadCancelled = false;
    setProgress(0.0);
    setState(QStringLiteral("downloading"));
    setDialogOpen(true);

    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(DownloadTimeoutMs);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral(WB_APP_NAME "/" WB_APP_VERSION));

    QNetworkReply* reply = m_nam.get(req);
    m_downloadReply = reply;

    connect(reply, &QNetworkReply::redirected, this, [this, reply](const QUrl& target) {
        if (!isAllowedDownloadUrl(target)) {
            reply->abort();
            setState(QStringLiteral("error"), tr("The update download redirected to an untrusted address."));
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        const qint64 denom = total > 0 ? total : m_manifest.installerSize;
        if (denom > 0) setProgress(double(received) / double(denom));
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (!m_partFile.isOpen()) return;
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty() && m_partFile.write(chunk) != chunk.size()) {
            m_partFile.close();
            QFile::remove(m_partPath);
            reply->abort();
            setState(QStringLiteral("error"), tr("Could not write the update file. Check available disk space."));
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        handleDownloadFinished(reply);
    });
}

void UpdateController::abortDownload() {
    if (m_downloadReply) {
        m_downloadReply->disconnect(this);
        m_downloadReply->abort();
        m_downloadReply->deleteLater();
        m_downloadReply = nullptr;
    }
    if (m_partFile.isOpen()) m_partFile.close();
    if (!m_partPath.isEmpty()) QFile::remove(m_partPath);
}

void UpdateController::cancelDownload() {
    if (!downloading() || m_state == QLatin1String("installing")) return;
    m_downloadCancelled = true;
    abortDownload();
    setProgress(0.0);
    setState(m_available ? QStringLiteral("available") : QStringLiteral("idle"));
}

void UpdateController::handleDownloadFinished(QNetworkReply* reply) {
    if (m_downloadReply == reply) m_downloadReply = nullptr;
    const auto err = reply->error();
    const QUrl finalUrl = reply->url();
    const QByteArray tail = reply->readAll();
    reply->deleteLater();

    if (m_downloadCancelled) {
        if (m_partFile.isOpen()) m_partFile.close();
        QFile::remove(m_partPath);
        return;
    }

    if (m_partFile.isOpen()) {
        if (!tail.isEmpty() && m_partFile.write(tail) != tail.size()) {
            m_partFile.close();
            QFile::remove(m_partPath);
            setState(QStringLiteral("error"), tr("Could not write the update file. Check available disk space."));
            return;
        }
        m_partFile.flush();
        m_partFile.close();
    }

    if (err != QNetworkReply::NoError || !isAllowedDownloadUrl(finalUrl)) {
        QFile::remove(m_partPath);
        if (m_state != QLatin1String("error")) {
            setState(QStringLiteral("error"), tr("Download failed. Check your internet connection and try again."));
        }
        return;
    }

    setProgress(1.0);
    setState(QStringLiteral("verifying"));
    const QString actualSha = fileSha256Hex(m_partPath);
    if (actualSha.isEmpty() || actualSha != m_manifest.sha256) {
        QFile::remove(m_partPath);
        setState(QStringLiteral("error"), tr("The downloaded update failed verification and was deleted."));
        return;
    }

    QFile::remove(m_finalPath);
    if (!QFile::rename(m_partPath, m_finalPath)) {
        QFile::remove(m_partPath);
        setState(QStringLiteral("error"), tr("Could not prepare the installer file."));
        return;
    }

    setState(QStringLiteral("installing"));
    if (!m_app.mayClose()) {
        setDialogOpen(false);
        setState(QStringLiteral("available"));
        return;
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    const bool portable = QFileInfo::exists(appDir + QStringLiteral("/portable.ini"));
    const bool launched = QProcess::startDetached(m_finalPath, buildInstallerArgs(portable, appDir));
    if (!launched) {
        setState(QStringLiteral("error"), tr("Could not launch the update installer."));
        return;
    }
    QCoreApplication::quit();
}

}  // namespace wb
