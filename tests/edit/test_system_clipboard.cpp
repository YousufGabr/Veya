// The real Windows clipboard between two processes. Both run in a window station of their own, which has its
// own clipboard, so the user's is not touched.
#include "Clip.h"
#include "EditTest.h"
#include <QProcess>
#include <cstdio>
#include <qt_windows.h>
using namespace edittest;

static bool ownStation() {
    static const HWINSTA station = CreateWindowStationW(nullptr, 0, GENERIC_ALL, nullptr);
    if (!station || !SetProcessWindowStation(station)) return false;
    const HDESK desk = CreateDesktopW(L"Default", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    return desk && SetThreadDesktop(desk);
}
static BoardSnapshot sample(AssetMap& a) {
    BoardSnapshot s;
    s.objects = {wbtest::stroke({0, 0}, {100, 50}), wbtest::image({200, 0}, a), wbtest::textBox({0, 200}, QStringLiteral("From elsewhere"))};
    return s;
}
// Copies, tells the other process, and stays until it has read everything.
static int copyInThisProcess() {
    AssetMap a;
    const auto s = sample(a);
    wbtest::Modules m;
    edit::setClipboardData(new edit::ClipData({s.objects, a}, 0xffffffff, m.services));
    std::puts("copied");
    std::fflush(stdout);
    QThread* reader = QThread::create([] { std::getchar(); });
    QEventLoop loop;
    QObject::connect(reader, &QThread::finished, &loop, &QEventLoop::quit);
    reader->start();
    loop.exec();
    delete reader;
    return 0;
}

class T : public QObject {
    Q_OBJECT
private slots:
    void fromAnotherProcess() {
        QProcess other;
        STARTUPINFOW* info = nullptr;
        wchar_t name[256] = {};
        QVERIFY(GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, name, sizeof name, nullptr));
        std::wstring desktop = std::wstring(name) + L"\\Default";
        other.setCreateProcessArgumentsModifier([&](QProcess::CreateProcessArguments* x) {
            info = reinterpret_cast<STARTUPINFOW*>(x->startupInfo);
            info->lpDesktop = desktop.data();
        });
        other.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--copy")});
        QTRY_VERIFY_WITH_TIMEOUT(other.canReadLine() || other.state() == QProcess::NotRunning, 20000);
        QVERIFY2(other.readAllStandardOutput().contains("copied"), other.readAllStandardError());

        const QMimeData* d = edit::clipboardData();
        QVERIFY(d->hasFormat(edit::clipMime()));
        const auto clip = edit::decodeClip(d->data(edit::clipMime()));
        QVERIFY2(clip, qPrintable(clip.error));
        QCOMPARE(clip.value->objects.size(), 3);
        QCOMPARE(clip.value->assets.size(), 1);
        QCOMPARE(d->text(), QStringLiteral("From elsewhere"));
        QVERIFY(d->hasImage());
        QVERIFY(qvariant_cast<QImage>(d->imageData()).width() > 400);
        for (UINT f : {RegisterClipboardFormatW(L"image/png"), UINT(CF_DIB), UINT(CF_BITMAP)}) QVERIFY(IsClipboardFormatAvailable(f));
        QVERIFY(IsClipboardFormatAvailable(CF_UNICODETEXT));
        other.write("\n");
        QVERIFY(other.waitForFinished(10000));
    }
};

int main(int argc, char** argv) {
    const bool copy = argc > 1 && qstrcmp(argv[1], "--copy") == 0;
    if (!copy && !ownStation()) { std::printf("No window station of its own: error %lu\n", GetLastError()); return 1; }
    qputenv("WB_SYSTEM_CLIPBOARD", "1");
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication app(argc, argv);
    int code;
    if (copy) code = copyInThisProcess();
    else { T t; code = QTest::qExec(&t, argc, argv); }
    PdfiumThread::shutdown();
    return code;
}
#include "test_system_clipboard.moc"
