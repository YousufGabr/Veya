#include "EditTest.h"
using namespace edittest;

class T : public QObject {
    Q_OBJECT
private slots:
    void thicknessPolicies_data() {
        QTest::addColumn<int>("policy");
        QTest::addColumn<bool>("strokeScales");
        QTest::addColumn<bool>("shapeScales");
        QTest::newRow("handwriting only") << int(ThicknessPolicy::HandwritingOnly) << true << false;
        QTest::newRow("everything") << int(ThicknessPolicy::Everything) << true << true;
        QTest::newRow("never") << int(ThicknessPolicy::Never) << false << false;
    }
    void thicknessPolicies() {
        QFETCH(int, policy); QFETCH(bool, strokeScales); QFETCH(bool, shapeScales);
        EditBoard b;
        b.services.settings->setThicknessPolicy(ThicknessPolicy(policy));
        FragmentData f;
        f.rings = {QPolygonF{{-50, -40}, {50, -40}, {50, 40}, {-50, 40}}};
        Object fo; fo.origin = {0, 0}; fo.data = f;
        const auto s = b.add(wbtest::stroke({-50, -40}, {50, 40}, Texture::Pen, 6)), h = b.add(wbtest::shape(ShapeKind::Polygon, {0, 0}, {100, 80}, 6)),
                   g = b.add(makeObject(fo));
        const auto thickness = [&](const ObjectPtr& o) {
            const auto n = b.doc().object(o->id);
            if (const auto* x = n->as<StrokeData>()) return double(x->thickness);
            return double(n->as<ShapeData>()->thickness);
        };
        const auto width = [&](const ObjectPtr& o) {
            const auto n = b.doc().object(o->id);
            if (const auto* x = n->as<StrokeData>()) return double(x->points.last().x - x->points.first().x);
            if (const auto* x = n->as<ShapeData>()) return QPolygonF(x->vertices).boundingRect().width();
            return n->as<FragmentData>()->rings[0].boundingRect().width();
        };
        const auto t = b.services.newTool(ToolId::Select);
        for (bool group : {false, true}) for (const auto& o : {s, h, g}) {
            b.selection.set(group ? QSet<ObjectId>{s->id, h->id, g->id} : QSet<ObjectId>{o->id});
            // Corner with Shift: the same factor in both directions
            const QPointF c = b.handle(1, 1);
            b.drag(*t, {c, c * 2, c * 2.5}, Qt::ShiftModifier);
            double k = width(o) / 100;
            QVERIFY(k > 1.5);
            if (o != g) QCOMPARE_LT(std::abs(thickness(o) / 6 - ((o == s ? strokeScales : shapeScales) ? k : 1)), 1e-3);
            b.doc().undo();
            // One side: the root of the factor
            const QPointF e = b.handle(1, 0);
            b.drag(*t, {e, e + QPointF(50, 0), e + QPointF(100, 0)});
            k = width(o) / 100;
            QVERIFY(k > 1.5);
            if (o != g) QCOMPARE_LT(std::abs(thickness(o) / 6 - ((o == s ? strokeScales : shapeScales) ? std::sqrt(k) : 1)), 1e-3);
            b.doc().undo();
            b.services.edit->resizeBy(1.5);
            QCOMPARE_LT(std::abs(width(o) - 150), 1e-3);
            if (o != g) QCOMPARE_LT(std::abs(thickness(o) - ((o == s ? strokeScales : shapeScales) ? 9 : 6)), 1e-3);
            b.doc().undo();
        }
    }
    void limits() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Select);
        const auto o = b.add(wbtest::shape(ShapeKind::Polygon, {0, 0}, {100, 80}, 2));
        b.selection.set({o->id});
        b.drag(*t, {b.handle(1, 1), {0, 0}, {-300, -300}});     // beyond the other side: no flipping
        QRectF r = QPolygonF(b.doc().object(o->id)->as<ShapeData>()->vertices).boundingRect();
        QVERIFY(r.width() >= MinObjectSize - 1e-6 && r.height() >= MinObjectSize - 1e-6 && r.width() < 8);
        QCOMPARE(b.doc().object(o->id)->as<ShapeData>()->vertices[0], r.topLeft());
        b.doc().undo();
        for (int i = 0; i < 100; ++i) b.services.edit->resizeBy(10);
        QVERIFY(decodeObject(encodeObject(*b.doc().object(o->id))));  // still a size that files accept
        for (int i = 0; i < 100; ++i) b.services.edit->resizeBy(0.1);
        QVERIFY(decodeObject(encodeObject(*b.doc().object(o->id))));
        for (double bad : {0.0, -1.0, double(NAN), double(INFINITY)}) b.services.edit->resizeBy(bad);
        b.services.edit->rotateBy(NAN);
        b.services.edit->nudge({NAN, 0});
        QVERIFY(decodeObject(encodeObject(*b.doc().object(o->id))));
    }
    void smallHandwritingKeepsItsShape() {
        EditBoard b;
        b.doc().load(wbtest::handwriting(100));
        b.services.edit->selectAll();
        const auto before = b.doc().inOrder();
        b.services.edit->resizeBy(0.1);
        for (const auto& o : before) {
            const auto n = b.doc().object(o->id);
            const QRectF r = localBounds(*o), q = localBounds(*n);
            QCOMPARE_LT(std::abs(q.width() / r.width() - 0.1), 1e-3);
            QCOMPARE_LT(std::abs(q.height() / r.height() - 0.1), 1e-3);
        }
    }
    void textBoxes() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Select);
        const auto o = b.add(wbtest::textBox({0, 0}, QStringLiteral("Some words that wrap when the box gets narrow")));
        b.selection.set({o->id});
        const auto box = [&] { return *b.doc().object(o->id)->as<TextBoxData>(); };
        const auto now = [&] { return b.doc().object(o->id); };
        const QPointF h = b.handle(1, 0), corner = b.handle(-1, -1);
        b.drag(*t, {h, {h.x() - 200, 0}, {h.x() - 350, 0}});
        QCOMPARE(box().runs[0].size, 20.f);
        QCOMPARE_LT(std::abs(box().width - (o->as<TextBoxData>()->width - 350)), 0.01);
        QVERIFY(box().height > 70);                              // several lines now
        QCOMPARE_LT(dist(b.handle(-1, -1), corner), 0.01);       // the text grows downwards
        QCOMPARE_LT(std::abs(b.services.text->layout(*now())->size().height() - box().height), 0.01);
        b.doc().undo();
        const QPointF c = b.handle(1, 1);
        b.drag(*t, {c, c * 1.5, c * 2});                         // corners change the font in proportion
        QCOMPARE_LT(std::abs(box().runs[0].size - 30), 0.01);
        QCOMPARE_LT(std::abs(box().width / box().height - o->as<TextBoxData>()->width / o->as<TextBoxData>()->height), 1e-3);
    }
    void emojiInAStretchedGroup() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Select);
        const auto n = b.add(wbtest::note({0, 0}, QStringLiteral("a"))), e = b.add(wbtest::emoji({50, 50}));
        b.services.edit->selectAll();
        const QPointF h = b.handle(1, 0);
        b.drag(*t, {h, h + QPointF(100, 0), h + QPointF(200, 0)});
        QCOMPARE(b.doc().object(n->id)->as<NoteData>()->size, QSizeF(400, 200));
        QCOMPARE(b.doc().object(e->id)->origin, QPointF(200, 50));   // stays at its place on the note
    }
    void rotatingAFullTurn() {
        QRandomGenerator r(5);
        for (int round = 0; round < 40; ++round) {
            AssetMap a;
            BoardSnapshot s;
            for (int i = 0; i < 1 + round % 12; ++i) s.objects << wbtest::randomObject(r, &a);
            EditBoard b(s, a);
            b.services.edit->selectAll();
            const auto before = b.doc().inOrder();
            double left = 360;
            const auto t = b.services.newTool(ToolId::Select);
            b.spy.setView({b.spy.frame->center, 0.06}, false);
            for (int step = 0; left > 0; ++step) {
                double d = std::min(left, 1 + r.generateDouble() * 80);
                if (step % 2) b.services.edit->rotateBy(d);
                else {                                              // with the pointer
                    const double was = b.doc().object(before[0]->id)->rotation;
                    const QPointF h = b.handle(0, 0), c = b.spy.frame->center;
                    QTransform m;
                    m.rotate(d);
                    b.drag(*t, {h, c + m.map(h - c)});
                    d = std::fmod(b.doc().object(before[0]->id)->rotation - was + 720, 360.0);
                }
                left -= d;
                if (left < 0) { b.services.edit->rotateBy(left); left = 0; }
                if (step == 2) { b.doc().undo(); b.doc().redo(); }
            }
            for (const auto& o : before) {
                const auto n = b.doc().object(o->id);
                QCOMPARE_LT(dist(n->origin, o->origin), 0.01);
                const double turn = std::fmod(n->rotation - o->rotation + 720, 360.0);
                QCOMPARE_LT(std::min(turn, 360 - turn), 1e-6);
                QCOMPARE(n->data.index(), o->data.index());
            }
        }
    }
    void nudgesJoin() {
        EditBoard b;
        const auto o = b.add(wbtest::emoji({0, 0})), p = b.add(wbtest::emoji({100, 0}));
        b.doc().load(b.doc().snapshot());
        const auto steps = [&] { int n = 0; while (b.doc().canUndo()) { b.doc().undo(); ++n; } return n; };
        b.selection.set({o->id});
        for (int i = 0; i < 10; ++i) b.services.edit->nudge({1, 0});
        QCOMPARE(b.doc().object(o->id)->origin, QPointF(10, 0));
        QCOMPARE(steps(), 1);
        QCOMPARE(b.doc().object(o->id)->origin, QPointF(0, 0));
        b.services.edit->nudge({1, 0});
        QTest::qWait(600);
        b.services.edit->nudge({1, 0});
        QCOMPARE(steps(), 2);
        b.services.edit->nudge({1, 0});
        b.selection.set({p->id});
        b.services.edit->nudge({1, 0});
        QCOMPARE(steps(), 2);
        b.services.edit->nudge({1, 0});
        b.services.edit->recolor(0xffff0000);        // emoji: nothing to recolor, no step
        b.services.edit->rotateBy(10);
        b.services.edit->nudge({1, 0});
        QCOMPARE(steps(), 3);
    }
    void orderAndDuplicates() {
        EditBoard b;
        QVector<ObjectPtr> o;
        for (int i = 0; i < 5; ++i) o << b.add(wbtest::emoji({100.0 * i, 0}));
        b.doc().load(b.doc().snapshot());
        const auto order = [&] { QString s; for (const auto& x : b.doc().inOrder()) for (int i = 0; i < 5; ++i) if (x->id == o[i]->id) s += QString::number(i); return s; };
        b.selection.set({o[1]->id, o[3]->id});
        b.services.edit->toFront();
        QCOMPARE(order(), QStringLiteral("02413"));
        b.services.edit->toFront();                  // already there: no empty undo step
        b.doc().undo();
        QVERIFY(!b.doc().canUndo());
        b.services.edit->toBack();
        QCOMPARE(order(), QStringLiteral("13024"));
        b.services.edit->duplicate();
        QCOMPARE(b.selection.ids().size(), 2);
        b.services.edit->duplicate();
        QCOMPARE(b.doc().count(), 9);
        const auto last = b.doc().inOrder().last(2);
        QCOMPARE(last[0]->origin, o[1]->origin + QPointF(32, 32));
        QCOMPARE(last[1]->origin, o[3]->origin + QPointF(32, 32));
        QCOMPARE(b.selection.ids(), (QSet<ObjectId>{last[0]->id, last[1]->id}));
        b.doc().undo();
        QVERIFY(b.selection.isEmpty());              // what no longer exists is not selected
        QVERIFY(!b.spy.frame);
    }
    void recolorAndNotes() {
        AssetMap a;
        EditBoard b(wbtest::oneOfEach(a), a);
        b.services.edit->selectAll();
        b.services.edit->recolor(0xff123456);
        for (const auto& o : b.doc().inOrder()) {
            if (const auto* s = o->as<StrokeData>()) QCOMPARE(s->color, 0xff123456);
            if (const auto* s = o->as<ShapeData>()) QCOMPARE(s->color, 0xff123456);
            if (const auto* s = o->as<TextBoxData>()) QCOMPARE(s->runs[0].color, 0xff123456);
            if (o->as<EmojiData>() || o->as<ImageData>() || o->as<PdfPageData>()) QCOMPARE(o->revision, 1u);
        }
        b.services.edit->recolor(0xff123456);
        b.doc().undo();
        QVERIFY(!b.doc().canUndo());
    }
};
WB_TEST_MAIN(T)
#include "test_actions.moc"
