#include "BoardFactory.h"
#include "TestMain.h"
#include <QSignalSpy>
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void boardsKeepTheirContent() {
        wbtest::Modules m;
        AssetMap assets;
        const auto original = wbtest::oneOfEach(assets);
        const auto id = m.services.library->add(original, assets);
        QVERIFY2(id, qPrintable(id.error));
        QVector<QByteArray> expected;
        {
            const auto r = m.services.library->open(*id.value);
            QVERIFY2(r.session, qPrintable(r.error));
            Document& d = r.session->document();
            QCOMPARE(d.count(), int(original.objects.size()));
            d.apply({QStringLiteral("add"), {{nullptr, wbtest::emoji({5, 5})}}, std::pair{d.style(), BoardStyle{0xff112233, Pattern::Dots, 20}}, {}});
            d.apply({QStringLiteral("delete"), {{d.inOrder().first(), nullptr}}, {}, {}});
            d.apply({QStringLiteral("move"), {{nullptr, moved(d.inOrder().first(), {7, 8})}}, {}, {}});
            r.session->setViewport({{10, 20}, 2});
            auto pens = r.session->pens();
            pens[0].thickness = 9;
            r.session->setPens(pens);
            r.session->setPens({});                       // ignored
            QVERIFY(r.session->flush(5000));
            for (const auto& o : d.inOrder()) expected << encodeObject(*o);
        }
        const auto r = m.services.library->open(*id.value);
        QVERIFY2(r.session, qPrintable(r.error));
        QVector<QByteArray> now;
        for (const auto& o : r.session->document().inOrder()) now << encodeObject(*o);
        QCOMPARE(now, expected);
        QCOMPARE(r.session->document().style(), (BoardStyle{0xff112233, Pattern::Dots, 20}));
        QCOMPARE(r.session->viewport().zoom, 2.0);
        QCOMPARE(r.session->pens().first().thickness, 9.f);
        for (auto it = assets.cbegin(); it != assets.cend(); ++it) {
            QCOMPARE(r.session->assets().get(it.key()), it->first);
            QCOMPARE(r.session->assets().mime(it.key()), it->second);
        }
    }
    void assetsAreStoredOnce() {
        wbtest::Modules m;
        const auto s = m.board();
        const auto a = s->assets().put("hello", QStringLiteral("text/plain"));
        QCOMPARE(a.size(), 32);
        QCOMPARE(s->assets().put("hello", QStringLiteral("text/plain")), a);
        QCOMPARE(s->assets().get(a), QByteArray("hello"));
        QVERIFY(s->assets().get(QByteArray(32, 'x')).isEmpty());
    }
    void library() {
        wbtest::Modules m;
        auto& lib = *m.services.library;
        QSignalSpy changed(&lib, &IBoardLibrary::changed);
        const auto id = lib.create(QStringLiteral("First"), m.services.settings->backgroundPresets().first().style, m.services.settings->penPresets().first().pens);
        QVERIFY(id && !changed.isEmpty());
        QCOMPARE(lib.boards().size(), 1);
        auto r = lib.open(*id.value);
        QVERIFY(r.session);
        QCOMPARE(lib.open(*id.value).problem, OpenProblem::InUse);
        QVERIFY(lib.rename(*id.value, QStringLiteral("Second")));
        QCOMPARE(r.session->title(), QStringLiteral("Second"));
        r.session.reset();
        QCOMPARE(lib.boards().first().title, QStringLiteral("Second"));
        QVERIFY(!lib.rename(*id.value, QStringLiteral("  ")));
        lib.remove(*id.value);
        QVERIFY(lib.boards().isEmpty());
        lib.undoRemove(*id.value);
        QCOMPARE(lib.boards().size(), 1);
        QCOMPARE(lib.open(newId()).problem, OpenProblem::Missing);
    }
    void settings() {
        wbtest::Modules m;
        auto& s = *m.services.settings;
        QCOMPARE(s.mouseTool(), ToolId::Select);
        QCOMPARE(s.tabletTool(), ToolId::Draw);
        QVERIFY(s.scribbleToErase() && s.startupAnimation() && !s.exportPattern());
        QCOMPARE(s.thicknessPolicy(), ThicknessPolicy::HandwritingOnly);
        QCOMPARE(s.penButton1(), PenAction::Select);
        QCOMPARE(s.backgroundPresets().size(), 1);
        QCOMPARE(s.defaultBackgroundPreset(), s.backgroundPresets().first().id);
        QCOMPARE(s.penPresets().size(), 1);
        QCOMPARE(s.penPresets().first().pens.size(), 3);
        QCOMPARE(s.defaultPenPreset(), s.penPresets().first().id);
        QSignalSpy spy(&s, &ISettings::changed);
        s.setScribbleToErase(false);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toString(), QStringLiteral("scribbleToErase"));
        s.setEraserSizePx(5000);
        QCOMPARE(s.eraserSizePx(), 200.f);
        s.setRecentColors(QVector<QRgb>(20, 0xff123456));
        QCOMPARE(s.recentColors().size(), 8);
        s.setBackgroundPresets({});
        QCOMPARE(s.backgroundPresets().size(), 1);
        s.setPenPresets({});
        QCOMPARE(s.penPresets().size(), 1);
        auto p = s.penPresets();
        p[0].pens.clear();
        s.setPenPresets(p);
        QCOMPARE(s.penPresets().first().pens.size(), 3);
        s.setDefaultPenPreset(newId());
        QCOMPARE(s.defaultPenPreset(), s.penPresets().first().id);
        s.setDefaultBackgroundPreset(newId());
        QCOMPARE(s.defaultBackgroundPreset(), s.backgroundPresets().first().id);

        // Each kind has its own list and its own default.
        spy.clear();
        const auto pens = s.penPresets().first().id;
        const BackgroundPreset night{newId(), QStringLiteral("Night"), {0xff101010, Pattern::Dots, 40}};
        s.setBackgroundPresets(s.backgroundPresets() << night);
        s.setDefaultBackgroundPreset(night.id);
        QCOMPARE(s.defaultBackgroundPreset(), night.id);
        QCOMPARE(s.defaultPenPreset(), pens);
        QCOMPARE(s.penPresets().size(), 1);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(0).first().toString(), QStringLiteral("backgroundPresets"));
        QCOMPARE(spy.at(1).first().toString(), QStringLiteral("defaultBackgroundPreset"));
    }
};
WB_TEST_MAIN(T)
#include "test_storage.moc"
