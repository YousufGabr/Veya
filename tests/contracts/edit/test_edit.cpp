#include "TestBoard.h"
using namespace wb;
class T : public QObject {
    Q_OBJECT
private slots:
    void actionsAreOneStep() {
        AssetMap a;
        const auto s = wbtest::oneOfEach(a);
        wbtest::TestBoard b(s, a);
        auto& e = *b.services.edit;
        const int n = b.doc().count();
        const auto state = [&] { QVector<QByteArray> v; for (const auto& o : b.doc().inOrder()) v << encodeObject(*o); return v; };
        const auto before = state();
        const auto once = [&](auto f) {
            e.selectAll();
            QCOMPARE(b.selection.ids().size(), n);
            f();
            QVERIFY(state() != before);
            b.doc().undo();
            QCOMPARE(state(), before);
            QVERIFY(!b.doc().canUndo());
        };
        once([&] { e.deleteSelected(); QCOMPARE(b.doc().count(), 0); });
        once([&] { e.duplicate(); QCOMPARE(b.doc().count(), 2 * n); });
        once([&] { e.recolor(0xff00ff00); });
        once([&] { e.setNoteFill(0xffd0e8ff); });
        once([&] { e.rotateBy(15); });
        once([&] { e.nudge({1, 0}); });
        once([&] { e.resizeBy(1.5); });
        once([&] { e.cut(); QCOMPARE(b.doc().count(), 0); });
        once([&] { e.paste(QPointF(0, 0)); QCOMPARE(b.doc().count(), 2 * n); });
        b.selection.set({b.doc().inOrder().first()->id});
        const auto id = b.doc().inOrder().first()->id;
        e.toFront();
        QCOMPARE(b.doc().inOrder().last()->id, id);
        e.toBack();
        QCOMPARE(b.doc().inOrder().first()->id, id);
    }
    void selecting() {
        wbtest::TestBoard b;
        const auto o = wbtest::emoji({0, 0}), p = wbtest::emoji({200, 0});
        b.doc().apply({{}, {{nullptr, o}, {nullptr, p}}, {}, {}});
        const auto t = b.services.newTool(ToolId::Select);
        b.use(*t, {{0, 0}});
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{o->id});
        b.use(*t, {{200, 0}}, {}, Qt::ControlModifier);
        QCOMPARE(b.selection.ids().size(), 2);
        b.use(*t, {{0, 200}});
        QVERIFY(b.selection.isEmpty());
        b.use(*t, {{-100, -100}, {100, 100}});
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{o->id});
        b.use(*t, {{0, 0}, {20, 10}, {50, 30}});
        QCOMPARE(b.doc().object(o->id)->origin, QPointF(50, 30));
        b.doc().undo();
        QCOMPARE(b.doc().object(o->id)->origin, QPointF(0, 0));
    }
    void erasersSparePictures() {
        AssetMap a;
        wbtest::TestBoard b(wbtest::oneOfEach(a), a);
        QSet<ObjectId> pictures;
        for (const auto& o : b.doc().inOrder()) if (o->type() == ObjectType::Image || o->type() == ObjectType::PdfPage) pictures.insert(o->id);
        QVERIFY(pictures.size() >= 2);
        const auto t = b.services.newTool(ToolId::Erase);
        for (EraseMode m : {EraseMode::Normal, EraseMode::Object}) {
            const auto before = b.doc().inOrder();
            QList<QPointF> path;
            for (double y = -100; y < 1300; y += 8) { path << QPointF(-100, y) << QPointF(700, y) << QPointF(1300, y) << QPointF(1900, y); }
            QList<QPointF> fine;
            for (qsizetype i = 1; i < path.size(); ++i) for (int k = 0; k < 20; ++k) fine << path[i - 1] + (path[i] - path[i - 1]) * (k / 20.0);
            b.use(*t, fine, {{QStringLiteral("mode"), int(m)}});
            for (const auto& id : pictures) { QVERIFY(b.doc().object(id)); QCOMPARE(b.doc().object(id)->revision, 1u); }
            QVERIFY(b.doc().count() < before.size() || m == EraseMode::Normal);
            QVERIFY(b.doc().canUndo());
            b.doc().undo();
            QCOMPARE(b.doc().inOrder(), before);
        }
    }
    void placingShapes() {
        wbtest::TestBoard b;
        for (const char* k : {"line", "rectangle", "ellipse", "triangle", "diamond"}) {
            const auto t = b.services.newTool(ToolId::Shape);
            b.selection.clear();                // as choosing the tool does; the handles of the last shape would come first
            b.use(*t, {{0, 0}, {50, 40}, {100, 80}}, {{QStringLiteral("shape"), QString::fromLatin1(k)}});
            const auto o = b.doc().inOrder().last();
            QCOMPARE(o->type(), ObjectType::Shape);
            QCOMPARE(o->as<ShapeData>()->thickness, b.context->pen.thickness);
            QVERIFY(QLineF(o->origin, {50, 40}).length() < 1);
        }
        b.selection.clear();
        const auto t = b.services.newTool(ToolId::Arrow);
        b.use(*t, {{0, 0}, {50, 40}, {100, 80}}, {{QStringLiteral("double"), true}});
        QVERIFY(b.doc().inOrder().last()->as<ShapeData>()->headStart && b.doc().inOrder().last()->as<ShapeData>()->headEnd);
    }
};
WB_TEST_MAIN(T)
#include "test_edit.moc"
