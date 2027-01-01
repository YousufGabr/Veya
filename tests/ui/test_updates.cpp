// Unit tests for UpdateController helpers and update-related settings persistence.
#include "Paths.h"
#include "Settings.h"
#include "TestMain.h"
#include "UpdateController.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

using namespace wb;

class T : public QObject {
    Q_OBJECT
private slots:
    void versionComparison() {
        QVERIFY(UpdateController::isNewerVersion(QStringLiteral("1.0.1"), QStringLiteral("1.0.0")));
        QVERIFY(UpdateController::isNewerVersion(QStringLiteral("1.10.0"), QStringLiteral("1.2.0")));
        QVERIFY(UpdateController::isNewerVersion(QStringLiteral("2.0.0"), QStringLiteral("1.99.99")));
        QVERIFY(!UpdateController::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("1.0.0")));
        QVERIFY(!UpdateController::isNewerVersion(QStringLiteral("0.9.9"), QStringLiteral("1.0.0")));
        QVERIFY(!UpdateController::isNewerVersion(QStringLiteral("1.2.0"), QStringLiteral("1.10.0")));
        QVERIFY(!UpdateController::isNewerVersion(QString(), QStringLiteral("1.0.0")));
        QVERIFY(!UpdateController::isNewerVersion(QStringLiteral("1.2.0-beta"), QStringLiteral("1.0.0")));
        QVERIFY(!UpdateController::isNewerVersion(QStringLiteral("abc"), QStringLiteral("1.0.0")));
    }

    void allowedDownloadUrls() {
        QVERIFY(UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com/YousufGabr/Whiteboard/releases/download/v1.1.0/Veya-1.1.0-Setup.exe"))));
        QVERIFY(UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("https://objects.githubusercontent.com/github-production-release-asset/123"))));
        QVERIFY(UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("https://release-assets.githubusercontent.com/github-production-release-asset/123"))));
        QVERIFY(UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("HTTPS://GITHUB.COM/YousufGabr/Whiteboard/releases/latest/download/latest.json"))));

        QVERIFY(!UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("http://github.com/YousufGabr/Whiteboard/releases/download/v1.1.0/Veya-1.1.0-Setup.exe"))));
        QVERIFY(!UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com.evil.com/Veya-1.1.0-Setup.exe"))));
        QVERIFY(!UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("https://example.com/Veya-1.1.0-Setup.exe"))));
        QVERIFY(!UpdateController::isAllowedDownloadUrl(QUrl(QStringLiteral("file:///C:/temp/Veya-1.1.0-Setup.exe"))));
        QVERIFY(!UpdateController::isAllowedDownloadUrl(QUrl()));
    }

    void manifestParsing() {
        const QString goodShaUpper = QStringLiteral("A1B2C3D4E5F60718293A4B5C6D7E8F90123456789ABCDEF0123456789ABCDEF0");
        const QJsonObject validObj{
            {QStringLiteral("version"), QStringLiteral("1.2.3")},
            {QStringLiteral("tag"), QStringLiteral("v1.2.3")},
            {QStringLiteral("publishedAt"), QStringLiteral("2027-01-01T00:00:00Z")},
            {QStringLiteral("notes"), QStringLiteral("- Faster sync\n- Bug fixes")},
            {QStringLiteral("installerUrl"), QStringLiteral("https://github.com/YousufGabr/Whiteboard/releases/download/v1.2.3/Veya-1.2.3-Setup.exe")},
            {QStringLiteral("installerSize"), 48234112},
            {QStringLiteral("sha256"), goodShaUpper},
            {QStringLiteral("releaseUrl"), QStringLiteral("https://github.com/YousufGabr/Whiteboard/releases/tag/v1.2.3")},
            {QStringLiteral("minSupportedVersion"), QStringLiteral("1.0.0")}
        };
        const auto ok = UpdateController::parseManifest(QJsonDocument(validObj).toJson());
        QVERIFY(ok);
        QCOMPARE(ok.value->version, QStringLiteral("1.2.3"));
        QCOMPARE(ok.value->tag, QStringLiteral("v1.2.3"));
        QCOMPARE(ok.value->installerSize, 48234112LL);
        QCOMPARE(ok.value->sha256, goodShaUpper.toLower());
        QCOMPARE(ok.value->notes, QStringLiteral("- Faster sync\n- Bug fixes"));

        // Invalid JSON
        QVERIFY(!UpdateController::parseManifest(QByteArrayLiteral("{not json")));

        // Invalid version
        auto badVer = validObj;
        badVer[QStringLiteral("version")] = QStringLiteral("v1.2.3");
        QVERIFY(!UpdateController::parseManifest(QJsonDocument(badVer).toJson()));

        // Short / non-hex checksum
        auto shortSha = validObj;
        shortSha[QStringLiteral("sha256")] = QStringLiteral("abcd");
        QVERIFY(!UpdateController::parseManifest(QJsonDocument(shortSha).toJson()));
        auto nonHexSha = validObj;
        nonHexSha[QStringLiteral("sha256")] = QString(64, QLatin1Char('z'));
        QVERIFY(!UpdateController::parseManifest(QJsonDocument(nonHexSha).toJson()));

        // Disallowed URL
        auto badUrl = validObj;
        badUrl[QStringLiteral("installerUrl")] = QStringLiteral("https://evil.example/Veya-1.2.3-Setup.exe");
        QVERIFY(!UpdateController::parseManifest(QJsonDocument(badUrl).toJson()));
        auto httpUrl = validObj;
        httpUrl[QStringLiteral("installerUrl")] = QStringLiteral("http://github.com/YousufGabr/Whiteboard/releases/download/v1.2.3/Veya-1.2.3-Setup.exe");
        QVERIFY(!UpdateController::parseManifest(QJsonDocument(httpUrl).toJson()));

        // Negative size
        auto negSize = validObj;
        negSize[QStringLiteral("installerSize")] = -5;
        QVERIFY(!UpdateController::parseManifest(QJsonDocument(negSize).toJson()));
    }

    void sha256Verification() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("payload.bin"));
        const QByteArray payload = QByteArrayLiteral("Veya update verification payload");
        const QString expected = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(payload), payload.size());
        }
        QCOMPARE(UpdateController::fileSha256Hex(path), expected);
        QVERIFY(UpdateController::fileSha256Hex(path) != QString(64, QLatin1Char('0')));
        QCOMPARE(UpdateController::fileSha256Hex(dir.filePath(QStringLiteral("missing.bin"))), QString());
    }

    void installerArgs() {
        const QStringList installed = UpdateController::buildInstallerArgs(false, QStringLiteral("C:/Apps/Veya"));
        QCOMPARE(installed, (QStringList{QStringLiteral("/SILENT"), QStringLiteral("/SUPPRESSMSGBOXES"), QStringLiteral("/RELAUNCH=1")}));

        const QStringList portable = UpdateController::buildInstallerArgs(true, QStringLiteral("D:/USB/Veya"));
        QCOMPARE(portable, (QStringList{QStringLiteral("/SILENT"),
                                        QStringLiteral("/SUPPRESSMSGBOXES"),
                                        QStringLiteral("/PORTABLE=1"),
                                        QStringLiteral("/DIR=%1").arg(QDir::toNativeSeparators(QStringLiteral("D:/USB/Veya"))),
                                        QStringLiteral("/RELAUNCH=1")}));
    }

    void settingsPersistence() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Paths paths;
        paths.settingsFile = dir.filePath(QStringLiteral("settings.json"));
        paths.defaultFolder = dir.filePath(QStringLiteral("Boards"));

        {
            Settings s(paths);
            QCOMPARE(s.lastUpdateCheckMs(), 0LL);
            QCOMPARE(s.skippedUpdateVersion(), QString());
            s.setLastUpdateCheckMs(1798700000123LL);
            s.setSkippedUpdateVersion(QStringLiteral("1.4.2"));
            QVERIFY(s.save());
        }
        {
            Settings reloaded(paths);
            QCOMPARE(reloaded.lastUpdateCheckMs(), 1798700000123LL);
            QCOMPARE(reloaded.skippedUpdateVersion(), QStringLiteral("1.4.2"));
        }
    }
};

WB_TEST_MAIN(T)
#include "test_updates.moc"
