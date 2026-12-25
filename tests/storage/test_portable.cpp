// The helper is copied beside a portable.ini and run from there, as the app would be.
#include "StorageTest.h"
using namespace wb;
using namespace wbtest;
class T : public QObject {
    Q_OBJECT
    static QStringList tree(const QString& folder) {
        QStringList out;
        QDirIterator i(folder, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
        while (i.hasNext()) out << i.next().mid(folder.size() + 1);
        out.sort();
        return out;
    }
private slots:
    void writesOnlyInsideData() {
        QTemporaryDir dir;
        const QString program = dir.filePath(QString::fromUtf8("My \u00fcber \u0627\u0644\u0644\u0648\u062d")), exe = program + QStringLiteral("/helper.exe");
        QVERIFY(QDir().mkpath(program));
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + QStringLiteral("/storage_helper.exe"), exe));
        QVERIFY(setBytes(program + QStringLiteral("/portable.ini"), {}));
        const QString name = QStringLiteral("WhiteboardPortable-%1").arg(QCoreApplication::applicationPid());
        // Where an installed copy writes, and the folder for temporary files.
        const auto traces = [&] {
            QStringList found;
            for (auto l : {QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation, QStandardPaths::CacheLocation}) {
                QString d = QStandardPaths::writableLocation(l);
                d.replace(QCoreApplication::applicationName(), name);
                if (QFileInfo::exists(d)) found << d;
            }
            return found;
        };
        const QString temp = dir.filePath(QStringLiteral("temp")), documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        QVERIFY(QDir().mkpath(temp));
        const auto documentsBefore = QDir(documents).entryList();
        Helper* h = nullptr;
        {
            const QByteArray t = qgetenv("TEMP"), t2 = qgetenv("TMP");
            qputenv("TEMP", temp.toUtf8()); qputenv("TMP", temp.toUtf8());
            h = new Helper({QStringLiteral("portable"), name}, exe);
            qputenv("TEMP", t); qputenv("TMP", t2);
        }
        const std::unique_ptr<Helper> owner(h);
        QVERIFY(h->line("portable").has_value());
        QVERIFY(h->waitForFinished());
        QCOMPARE(h->exitCode(), 0);
        QVERIFY2(traces().isEmpty(), qPrintable(traces().join(u'|')));
        QVERIFY2(tree(temp).isEmpty(), qPrintable(tree(temp).join(u'|')));
        QCOMPARE(QDir(documents).entryList(), documentsBefore);
        QCOMPARE(QDir(program).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), (QStringList{QStringLiteral("Data"), QStringLiteral("helper.exe"), QStringLiteral("portable.ini")}));
        const auto files = tree(program + QStringLiteral("/Data"));
        QVERIFY(files.contains(QStringLiteral("settings.json")) && files.contains(QStringLiteral("Boards/One of each.wboard")));
        QCOMPARE(files.filter(QStringLiteral("Backups/")).size(), 2);

        // Moved to another place: everything is still found.
        const QString moved = dir.filePath(QStringLiteral("Other drive"));
        { Settings s(Paths::detect(program)); s.setStorageFolder(program + QStringLiteral("/Data/Chosen")); }
        QVERIFY(QDir().rename(program + QStringLiteral("/Data/Boards"), program + QStringLiteral("/Data/Chosen")));
        QVERIFY(QDir().rename(program, moved));
        App a(Paths::detect(moved));
        QVERIFY(a.settings.storageFolder().startsWith(normalized(moved)));
        QCOMPARE(a.library.boards().size(), 1);
        QCOMPARE(a.open(a.library.boards()[0].id)->document().count(), 17);
        QVERIFY(!a.settings.scribbleToErase());
    }
    void installedCopy() {
        const Paths p = Paths::detect(QCoreApplication::applicationDirPath());
        QVERIFY(!p.portable);
        QVERIFY(p.settingsFile.startsWith(normalized(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))));
        QVERIFY(p.defaultFolder.startsWith(p.data));              // never the real documents folder in tests
    }
};
WB_TEST_MAIN(T)
#include "test_portable.moc"
