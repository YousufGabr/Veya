#include "EditTest.h"
#include <QSignalSpy>
using namespace edittest;

struct FakeEditing final : ITextEditing {
    void setContext(ToolContext*) override {}
    void begin(ObjectId id) override { m_id = id; m_active = true; emit changed(); }
    void commit() override { m_active = false; ++commits; emit changed(); }
    bool active() const override { return m_active; }
    ObjectId current() const override { return m_id; }
    TextRun currentFormat() const override { return {}; }
    void applyFormat(const QVariantMap&) override {}
    ObjectId m_id;
    bool m_active = false;
    int commits = 0;
};

struct ReadOnly final : IBoardSession {
    explicit ReadOnly(IBoardSession& r) : real(r) {}
    QUuid boardId() const override { return real.boardId(); }
    bool readOnly() const override { return true; }
    Document& document() override { return real.document(); }
    IAssetStore& assets() override { return real.assets(); }
    QString title() const override { return real.title(); }
    QVector<PenProfile> pens() const override { return real.pens(); }
    void setPens(QVector<PenProfile>) override {}
    Viewport viewport() const override { return real.viewport(); }
    void setViewport(Viewport) override {}
    void setThumbnail(const QImage&) override {}
    BoardSnapshot snapshot() const override { return real.snapshot(); }
    SaveState saveState() const override { return real.saveState(); }
    QString saveError() const override { return {}; }
    bool saveCopyTo(const QString&) override { return false; }
    bool flush(int) override { return true; }
    IBoardSession& real;
};

class T : public QObject {
    Q_OBJECT
private slots:
    void everyGestureIsOneStep() {
        AssetMap a;
        const auto all = wbtest::oneOfEach(a);
        EditBoard b(all, a);
        b.spy.setView({{700, 500}, 0.4}, false);
        const auto t = b.services.newTool(ToolId::Select);
        const auto before = state(b.doc());
        const auto pointers = b.doc().inOrder();
        const auto once = [&](QPointF from, QPointF to, Qt::KeyboardModifiers m = {}) {
            QSignalSpy changes(&b.doc(), &Document::changed);
            const auto ids = b.selection.ids();
            b.drag(*t, {from, from + (to - from) / 3, to}, m);
            QCOMPARE(changes.size(), 1);
            QVERIFY(state(b.doc()) != before);
            QVERIFY(b.spy.clean());
            QCOMPARE(b.selection.ids(), ids);
            const auto after = state(b.doc());
            b.doc().undo();
            QCOMPARE(b.doc().inOrder(), pointers);
            QCOMPARE(state(b.doc()), before);
            QVERIFY(!b.doc().canUndo());
            b.doc().redo();
            QCOMPARE(state(b.doc()), after);
            b.doc().undo();
        };
        const auto gestures = [&] {
            for (int x : {-1, 0, 1}) for (int y : {-1, 0, 1}) {
                if (y && !x && b.doc().object(*b.selection.ids().cbegin())->as<ShapeData>() && b.spy.frame->size.height() < 60) continue;
                const QPointF h = b.handle(x, y);
                const QPointF out = x || y ? h + (h - b.spy.frame->center) * 0.3 : h + QPointF(90, 40);
                once(h, out);
                once(h, out, Qt::ShiftModifier);
            }
        };
        b.services.edit->selectAll();
        gestures();
        for (const auto& o : pointers) {
            b.selection.set({o->id});
            // Very flat objects have no useful handles for their height.
            if (std::min(b.spy.frame->size.width(), b.spy.frame->size.height()) * b.spy.view().zoom < 40) continue;
            gestures();
        }
    }
    void frameFollowsPointerAndOppositeSideStays() {
        QRandomGenerator r(3);
        for (ThicknessPolicy p : {ThicknessPolicy::HandwritingOnly, ThicknessPolicy::Everything, ThicknessPolicy::Never}) {
            EditBoard b;
            b.services.settings->setThicknessPolicy(p);
            for (int round = 0; round < 60; ++round) {
                b.services.edit->selectAll();
                b.services.edit->deleteSelected();
                QSet<ObjectId> ids;
                bool rotated = false;
                const int n = round % 3 ? 1 : 5;
                for (int i = 0; i < n; ++i) {
                    ObjectPtr o;
                    do o = wbtest::randomObject(r); while (o->type() == ObjectType::TextBox || o->type() == ObjectType::Emoji);
                    Object q = *o;
                    q.origin = {r.generateDouble() * 200 - 100, r.generateDouble() * 200 - 100};
                    if (n > 1 && round % 2) q.rotation = 0;
                    rotated = rotated || q.rotation != 0;
                    ids.insert(b.add(makeObject(q))->id);
                }
                b.selection.set(ids);
                const auto f = *b.spy.frame;
                if (std::min(f.size.width(), f.size.height()) < 60) continue;
                const auto axes = [&](QPointF v) { QTransform t; t.rotate(-f.rotation); return t.map(v - f.center); };
                const auto t = b.services.newTool(ToolId::Select);
                for (const auto [x, y] : {QPair(1, 1), QPair(-1, -1), QPair(1, 0), QPair(0, -1), QPair(-1, 1)}) {
                    for (double by : {0.7, 1.4}) {
                        const QPointF h = b.handle(x, y), fixed = b.handle(-x, -y);
                        const QPointF to = f.center + (h - f.center) * (2 * by - 1);
                        b.drag(*t, {h, (h + to) / 2, to});
                        QCOMPARE_LT(dist(b.handle(-x, -y), fixed), 0.02);
                        if (!(n > 1 && rotated)) {
                            const QPointF now = axes(b.handle(x, y)), want = axes(to);
                            // A line that keeps its thickness cannot become thinner than that: then its geometry is at the minimum.
                            QPolygonF line;
                            if (const auto* h1 = b.doc().inOrder()[0]->as<ShapeData>(); h1 && n == 1 && h1->kind != ShapeKind::Ellipse) line = h1->vertices;
                            if (const auto* s1 = b.doc().inOrder()[0]->as<StrokeData>(); s1 && n == 1) for (const auto& q : s1->points) line << QPointF(q.x, q.y);
                            const QRectF core = line.isEmpty() ? QRectF(0, 0, 1000, 1000) : line.boundingRect();
                            const bool stoppedX = by < 1 && core.width() < MinObjectSize + 0.01, stoppedY = by < 1 && core.height() < MinObjectSize + 0.01;
                            if (x && !stoppedX) QVERIFY2(std::abs(now.x() - want.x()) < 0.5, qPrintable(QStringLiteral("round %1 type %2: %3 instead of %4").arg(round).arg(int(b.doc().inOrder()[0]->type())).arg(now.x()).arg(want.x())));
                            if (y && !stoppedY) QCOMPARE_LT(std::abs(now.y() - want.y()), 0.5);
                        }
                        b.doc().undo();
                    }
                }
            }
        }
    }
    void shiftSwitchesProportions() {
        AssetMap a;
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Select);
        const auto ratio = [](QSizeF s) { return s.width() / s.height(); };
        const auto img = b.add(wbtest::image({0, 0}, a, {120, 60}));
        const auto sizeOf = [&](ObjectId id) { return b.doc().object(id)->as<ImageData>()->size; };
        b.selection.set({img->id});
        b.drag(*t, {b.handle(1, 1), {100, 40}, {130, 90}});
        QCOMPARE_LT(std::abs(ratio(sizeOf(img->id)) - 2), 1e-9);
        QVERIFY(sizeOf(img->id).width() > 130);
        b.doc().undo();
        b.drag(*t, {b.handle(1, 0), {100, 0}});
        QCOMPARE_LT(std::abs(ratio(sizeOf(img->id)) - 2), 1e-9);
        b.doc().undo();
        b.drag(*t, {b.handle(1, 1), {100, 40}, {130, 90}}, Qt::ShiftModifier);
        QCOMPARE_LT(dist({sizeOf(img->id).width(), sizeOf(img->id).height()}, {190, 120}), 1e-6);
        b.services.edit->deleteSelected();

        const auto box = b.add(wbtest::shape(ShapeKind::Polygon, {0, 0}, {200, 100}, 4));
        b.selection.set({box->id});
        b.drag(*t, {b.handle(1, 1), {140, 60}, {150, 150}}, Qt::ShiftModifier);
        const QRectF r = QPolygonF(b.doc().object(box->id)->as<ShapeData>()->vertices).boundingRect();
        QCOMPARE_LT(std::abs(ratio(r.size()) - 2), 1e-6);
    }
    void groupWithRotatedMemberIsNotSlanted() {
        EditBoard b;
        const auto x = b.add(wbtest::shape(ShapeKind::Polygon, {0, 0}, {100, 100}, 2));
        const auto y = b.add(rotated(wbtest::shape(ShapeKind::Polygon, {150, 0}, {80, 40}, 2), 30, {150, 0}));
        b.services.edit->selectAll();
        QCOMPARE(b.spy.frame->rotation, 0.0);
        const auto t = b.services.newTool(ToolId::Select);
        const QPointF h = b.handle(1, 0);
        b.drag(*t, {h, h + QPointF(60, 0), h + QPointF(100, 0)});
        for (const auto& [id, w] : {QPair(x->id, 1.0), QPair(y->id, 2.0)}) {
            const QRectF r = QPolygonF(b.doc().object(id)->as<ShapeData>()->vertices).boundingRect();
            QCOMPARE_LT(std::abs(r.width() / r.height() - w), 1e-6);
            QVERIFY(r.height() > (w == 1.0 ? 110 : 44));
        }
    }
    void rotating() {
        EditBoard b;
        const auto o = b.add(wbtest::note({0, 0}, QStringLiteral("x")));
        b.selection.set({o->id});
        const auto t = b.services.newTool(ToolId::Select);
        const double r = 128;                         // the handle is 28 units above the note
        const auto at = [&](double deg) { const double a = qDegreesToRadians(deg); return QPointF(std::sin(a), -std::cos(a)) * r; };
        b.send(*t, Phase::Press, at(0));
        b.send(*t, Phase::Move, at(33), Qt::ShiftModifier);
        QCOMPARE(b.spy.frame->badge, QStringLiteral("30\u00b0"));
        QCOMPARE_LT(std::abs(b.spy.frame->rotation - 30), 1e-9);
        QVERIFY(!b.spy.lifted.isEmpty());
        b.grab().save(QStringLiteral("p06-rotating.png"));
        QCOMPARE(b.doc().object(o->id), o);           // nothing changes before the release
        b.send(*t, Phase::Release, at(33));
        QCOMPARE_LT(std::abs(b.doc().object(o->id)->rotation - 33), 1e-9);
        QVERIFY(b.spy.frame->badge.isEmpty());
        QCOMPARE_LT(std::abs(b.spy.frame->rotation - 33), 1e-9);
        // Shift gives multiples of 15 degrees on the board, not relative to the start.
        b.drag(*t, {at(33), at(60), at(80)}, Qt::ShiftModifier);
        QCOMPARE_LT(std::abs(b.doc().object(o->id)->rotation - 75), 1e-9);
        // Without Shift it stops at multiples of 45 degrees when it comes close, and nowhere else. Ctrl: nowhere.
        for (const auto& [to, is] : {QPair(86.0, 90.0), QPair(94.0, 90.0), QPair(97.0, 97.0), QPair(132.0, 135.0), QPair(120.0, 120.0), QPair(183.0, 180.0), QPair(357.0, 0.0)}) {
            const double from = b.doc().object(o->id)->rotation;
            b.drag(*t, {at(from), at(from + 20), at(to)});
            QCOMPARE_LT(std::abs(b.doc().object(o->id)->rotation - is), 1e-6);
        }
        b.send(*t, Phase::Press, at(0));
        b.send(*t, Phase::Move, at(47), Qt::ControlModifier);
        b.send(*t, Phase::Release, at(47), Qt::ControlModifier);
        QCOMPARE_LT(std::abs(b.doc().object(o->id)->rotation - 47), 1e-6);
    }
    void linesHaveTwoEnds() {
        for (const double turn : {0.0, 70.0, 200.0}) for (const bool arrow : {false, true}) {
            EditBoard b;
            Object made = *wbtest::shape(ShapeKind::Line, {0, 0}, {200, 80}, 4);
            std::get<ShapeData>(made.data).headEnd = arrow;
            made.rotation = turn;
            const auto o = b.add(makeObject(made));
            b.selection.set({o->id});
            const auto t = b.services.newTool(ToolId::Select);
            const auto ends = [&] { const auto n = b.doc().object(o->id); const auto w = worldTransform(*n); const auto& v = n->as<ShapeData>()->vertices; return std::pair(w.map(v[0]), w.map(v[1])); };
            const auto near = [](QPointF p, QPointF q) { return dist(p, q) < 1e-6; };
            const auto was = ends();
            QVERIFY(b.spy.frame->line);
            // The handles are exactly the ends, whichever is on which side.
            const QPointF l = b.handle(-1, 0), r = b.handle(1, 0);
            QVERIFY((near(l, was.first) && near(r, was.second)) || (near(l, was.second) && near(r, was.first)));
            QVERIFY(b.handle(0, 0).y() <= b.spy.frame->center.y());        // above
            // Each end follows the pointer, the other one and the look stay.
            b.drag(*t, {was.second, {10, -170}, {150, -140}});
            QVERIFY(near(ends().first, was.first) && near(ends().second, {150, -140}));
            b.drag(*t, {was.first, {-10, 50}, {-210, 160}});
            QVERIFY(near(ends().first, {-210, 160}) && near(ends().second, {150, -140}));
            const auto n = b.doc().object(o->id);
            QCOMPARE(n->as<ShapeData>()->thickness, 4.f);
            QCOMPARE(n->as<ShapeData>()->headEnd, arrow);
            QVERIFY(b.spy.clean());
            // Shift: steps of 15 degrees around the other end. Never shorter than the least size.
            b.drag(*t, {ends().second, {100, 100}, {190, 150}}, Qt::ShiftModifier);
            QCOMPARE_LT(std::abs(ends().second.y() - 160), 1e-6);
            b.drag(*t, {ends().second, {-100, 160}, {-210, 160}});
            QCOMPARE_LT(std::abs(dist(ends().first, ends().second) - MinObjectSize), 1e-6);
            b.drag(*t, {ends().second, {-100, 160}, {90, 160}});
            // Turning stops when the line lies level, although the object's own angle is another one.
            const QPointF h = b.handle(0, 0), c = b.spy.frame->center;
            b.drag(*t, {h, c + QPointF(60, -60), c + QPointF(100, -3)});
            QCOMPARE_LT(std::abs(ends().first.x() - ends().second.x()), 1e-6);
            // Every step can be taken back.
            while (b.doc().canUndo() && b.doc().object(o->id) && !(near(ends().first, was.first) && near(ends().second, was.second))) b.doc().undo();
            QVERIFY(b.doc().object(o->id));
        }
        EditBoard b;                                  // several objects, or no line: the usual frame
        const auto x = b.add(wbtest::shape(ShapeKind::Line, {0, 0}, {200, 80}, 4)), y = b.add(wbtest::shape(ShapeKind::Polygon, {300, 0}, {80, 80}, 4));
        b.selection.set({x->id, y->id});
        QVERIFY(!b.spy.frame->line);
        b.selection.set({y->id});
        QVERIFY(!b.spy.frame->line);
    }
    void lasso() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Select);
        const auto word = b.add(wbtest::stroke({-50, 0}, {50, 0})), other = b.add(wbtest::stroke({200, 0}, {400, 0})), note = b.add(wbtest::note({0, 300}, {}));
        const auto frame = b.add(wbtest::shape(ShapeKind::Polygon, {0, 0}, {700, 500}, 4));
        b.ctx.options = {{QStringLiteral("lasso"), true}};
        const auto around = [](QPointF c, double rx, double ry) { QList<QPointF> v; for (int i = 0; i <= 40; ++i) v << c + QPointF(rx * std::cos(i * M_PI / 21), ry * std::sin(i * M_PI / 21)); return v; };
        const QSet<ObjectId> one{word->id};
        const auto path = around({0, 0}, 80, 40);
        b.send(*t, Phase::Press, path[0]);
        for (const auto& p : path) b.send(*t, Phase::Move, p);
        QVERIFY(b.spy.lasso.size() > 30 && !b.spy.marquee);
        QVERIFY(b.selection.isEmpty());
        b.send(*t, Phase::Release, path.last());
        QVERIFY(b.spy.clean());
        QCOMPARE(b.selection.ids(), one);             // not the large shape around everything
        QVERIFY(!b.doc().canUndo() || b.doc().object(word->id) == word);
        // It may begin on an object, which does not move then.
        b.selection.clear();
        b.drag(*t, around({300, 0}, 130, 40) << QPointF(430, 0));
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{other->id});
        b.selection.clear();
        b.drag(*t, {{0, 0}, {60, -30}, {-60, -30}, {-60, 30}, {60, 30}, {60, -20}});
        QCOMPARE(b.selection.ids(), one);
        QCOMPARE(b.doc().object(word->id), word);
        // Half of it or more counts, less does not. An L-shaped path leaves out what a rectangle would take.
        b.selection.clear();
        b.drag(*t, {{100, -20}, {100, 20}, {250, 20}, {250, -20}});
        QVERIFY(b.selection.isEmpty());
        b.drag(*t, {{-120, -60}, {-120, 420}, {130, 420}, {130, 190}, {-90, 190}, {-90, -60}});
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{note->id});
        // Inside the frame of the selection it takes hold of it.
        QVERIFY(b.services.edit->holds(b.spy.toScreen({0, 300})) && !b.services.edit->holds(b.spy.toScreen({0, 0})));
        b.drag(*t, {{10, 290}, {30, 290}, {60, 310}});
        QCOMPARE(b.doc().object(note->id)->origin, QPointF(50, 320));
        // A tap selects or, beside everything, clears.
        b.drag(*t, {{0, 0}});
        QCOMPARE(b.selection.ids(), one);
        b.drag(*t, {{0, 120}});
        QVERIFY(b.selection.isEmpty());
        b.send(*t, Phase::Press, path[0]);
        for (const auto& p : path) b.send(*t, Phase::Move, p);
        t->cancel(b.ctx);
        QVERIFY(b.spy.clean() && b.selection.isEmpty());
        Q_UNUSED(frame);
    }
    void handlesWorkWhileDrawingShapes() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Arrow);
        b.drag(*t, {{0, 0}, {50, 10}, {200, 40}});
        const auto first = b.doc().inOrder().last();
        b.drag(*t, {{200, 40}, {220, 60}, {240, -100}});          // the end that is still marked
        QCOMPARE(b.doc().count(), 1);
        const auto n = b.doc().object(first->id);
        QCOMPARE_LT(dist(worldTransform(*n).map(n->as<ShapeData>()->vertices[1]), {240, -100}), 1e-6);
        QVERIFY(b.spy.clean());
        b.send(*t, Phase::Press, {240, -100});
        b.send(*t, Phase::Move, {300, 0});
        t->cancel(b.ctx);
        QVERIFY(b.spy.clean());
        QCOMPARE(b.doc().object(first->id), n);
        b.drag(*t, {{0, 200}, {50, 210}, {200, 240}});            // elsewhere the next one begins
        QCOMPARE(b.doc().count(), 2);
    }
    void lineStyle() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Shape);
        b.ctx.options = {{QStringLiteral("shape"), QStringLiteral("ellipse")}, {QStringLiteral("style"), 2}};
        b.drag(*t, {{10, 10}, {60, 30}, {90, 50}});
        const auto o = b.doc().inOrder().last();
        QCOMPARE(o->as<ShapeData>()->style, LineStyle::Dotted);
        const auto note = b.add(wbtest::note({0, 300}, {}));
        b.selection.set({o->id, note->id});
        b.services.edit->setLineStyle(LineStyle::Dashed);
        QCOMPARE(b.doc().object(o->id)->as<ShapeData>()->style, LineStyle::Dashed);
        QCOMPARE(b.doc().object(note->id), note);
        const auto now = b.doc().object(o->id);
        b.services.edit->setLineStyle(LineStyle::Dashed);        // nothing to do, no step
        QCOMPARE(b.doc().object(o->id), now);
        b.doc().undo();
        QCOMPARE(b.doc().object(o->id)->as<ShapeData>()->style, LineStyle::Dotted);
    }
    void escRestoresEverything() {
        EditBoard b;
        const auto o = b.add(wbtest::note({0, 0}, QStringLiteral("x"))), p = b.add(wbtest::note({250, 0}, QStringLiteral("y")));
        b.doc().load(b.doc().snapshot());
        const auto t = b.services.newTool(ToolId::Select);
        const auto start = [&](QPointF from, QPointF to, Qt::KeyboardModifiers m = {}) {
            b.selection.set({o->id});
            const auto frame = *b.spy.frame;
            b.send(*t, Phase::Press, from, m);
            b.send(*t, Phase::Move, to, m);
            t->cancel(b.ctx);
            QVERIFY(b.spy.clean());
            QCOMPARE(b.selection.ids(), QSet<ObjectId>{o->id});
            QCOMPARE(b.spy.frame->center, frame.center);
            QCOMPARE(b.spy.frame->size, frame.size);
            b.send(*t, Phase::Move, to * 2);          // what still arrives has no effect
            b.send(*t, Phase::Release, to * 2);
            QVERIFY(b.spy.clean() && !b.doc().canUndo());
            QCOMPARE(b.selection.ids(), QSet<ObjectId>{o->id});
        };
        start({0, 0}, {80, 50});
        start({250, 0}, {80, 50});
        start({100, 100}, {150, 130});
        start({0, -128}, {80, -50});
        start({0, 250}, {80, 190});
        QCOMPARE(b.doc().object(p->id)->origin, p->origin);
    }
    void selecting() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Select);
        const auto low = b.add(wbtest::note({0, 0}, QStringLiteral("a"))), high = b.add(wbtest::note({60, 0}, QStringLiteral("b")));
        const auto line = b.add(wbtest::stroke({-200, 200}, {200, 200}));
        const auto click = [&](QPointF p, Qt::KeyboardModifiers m = {}) { b.drag(*t, {p}, m); return b.selection.ids(); };
        QCOMPARE(click({30, 0}), QSet<ObjectId>{high->id});       // the topmost
        QCOMPARE(click({-70, 30}), QSet<ObjectId>{low->id});
        QCOMPARE(click({100, 206}), QSet<ObjectId>{line->id});    // 6 pixels tolerance
        QVERIFY(click({100, 230}).isEmpty());
        b.spy.setView({{0, 0}, 0.25}, false);
        QCOMPARE(click({100, 223}), QSet<ObjectId>{line->id});    // pixels, not units
        b.spy.setView({{0, 0}, 1}, false);
        click({30, 0});
        QCOMPARE(click({-70, 30}, Qt::ControlModifier).size(), 2);
        QCOMPARE(click({-70, 30}, Qt::ControlModifier), QSet<ObjectId>{high->id});
        click({-70, 30}, Qt::ControlModifier);
        QCOMPARE(click({-70, 30}), QSet<ObjectId>{low->id});       // a click on one of several selects only it
        QVERIFY(!b.spy.marquee);
        // Shift starts a frame even over an object, and nothing moves.
        b.selection.clear();
        b.send(*t, Phase::Press, {0, 0}, Qt::ShiftModifier);
        b.send(*t, Phase::Move, {170, 110}, Qt::ShiftModifier);
        QVERIFY(b.spy.marquee && b.spy.lifted.isEmpty());
        b.send(*t, Phase::Release, {170, 110}, Qt::ShiftModifier);
        QVERIFY(b.selection.isEmpty());                           // less than half of either
        b.drag(*t, {{-110, -130}, {40, 110}}, {});
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{low->id});
        b.drag(*t, {{-10, 180}, {260, 230}}, Qt::ControlModifier);
        QCOMPARE(b.selection.ids(), (QSet<ObjectId>{low->id, line->id}));   // slightly more than half of the line
        b.drag(*t, {{10, 230}, {260, 180}}, {});
        QVERIFY(b.selection.isEmpty());
    }
    void picturesMoveOnSecondClickOnly() {
        AssetMap a;
        EditBoard b({}, a);
        const auto img = b.add(wbtest::image({0, 0}, a, {120, 80}));
        const auto pdf = b.add(wbtest::pdfPage({450, 0}, a));
        const auto noteObj = b.add(wbtest::note({-300, 0}, QStringLiteral("n")));
        b.doc().load(b.doc().snapshot());
        const auto t = b.services.newTool(ToolId::Select);

        for (const auto& pic : {img, pdf}) {
            const QPointF start = pic->origin;
            b.selection.clear();
            // First drag selects without moving.
            b.drag(*t, {start, start + QPointF(40, 20), start + QPointF(90, 50)});
            QCOMPARE(b.selection.ids(), QSet<ObjectId>{pic->id});
            QCOMPARE(b.doc().object(pic->id)->origin, start);
            QVERIFY(!b.doc().canUndo());
            QVERIFY(b.spy.clean());
            // Second drag (already selected) moves it in one undo step.
            b.drag(*t, {start, start + QPointF(30, 15), start + QPointF(60, 40)});
            QCOMPARE(b.doc().object(pic->id)->origin, start + QPointF(60, 40));
            QVERIFY(b.doc().canUndo());
            b.doc().undo();
            QCOMPARE(b.doc().object(pic->id)->origin, start);
            QVERIFY(!b.doc().canUndo());
        }

        // Ctrl+drag on unselected picture adds it to selection without moving either object.
        b.selection.set({noteObj->id});
        b.drag(*t, {img->origin, img->origin + QPointF(50, 30)}, Qt::ControlModifier);
        QCOMPARE(b.selection.ids(), (QSet<ObjectId>{noteObj->id, img->id}));
        QCOMPARE(b.doc().object(noteObj->id)->origin, noteObj->origin);
        QCOMPARE(b.doc().object(img->id)->origin, img->origin);
        QVERIFY(!b.doc().canUndo());
        // Next drag moves both together.
        b.drag(*t, {img->origin, img->origin + QPointF(40, 25)});
        QCOMPARE(b.doc().object(noteObj->id)->origin, noteObj->origin + QPointF(40, 25));
        QCOMPARE(b.doc().object(img->id)->origin, img->origin + QPointF(40, 25));
        b.doc().undo();

        // Non-picture objects (e.g. sticky note) still move on first drag.
        b.selection.clear();
        b.drag(*t, {noteObj->origin, noteObj->origin + QPointF(30, 20)});
        QCOMPARE(b.doc().object(noteObj->id)->origin, noteObj->origin + QPointF(30, 20));
    }
    void doubleClickEditsText() {
        EditBoard b;
        FakeEditing editing;
        ITextEditing* const usual = std::exchange(b.services.textEditing, &editing);
        const auto t = b.services.newTool(ToolId::Select);
        const auto note = b.add(wbtest::note({0, 0}, QStringLiteral("a"))), e = b.add(wbtest::emoji({250, 0}));
        for (const auto& o : {note, e}) {
            b.drag(*t, {o->origin});
            b.send(*t, Phase::Press, o->origin, {}, 2);
            b.send(*t, Phase::Release, o->origin);
            QCOMPARE(editing.active(), o == note);
            if (o == note) {
                QCOMPARE(editing.current(), note->id);
                b.send(*t, Phase::Press, {0, 250});
                b.send(*t, Phase::Release, {0, 250});
                QCOMPARE(editing.commits, 1);
            }
        }
        b.services.textEditing = usual;
    }
    void scrollsAtTheEdge() {
        EditBoard b;
        const auto o = b.add(wbtest::note({0, 0}, QStringLiteral("a")));
        const auto t = b.services.newTool(ToolId::Select);
        const QPointF edge(395, 0);                   // 5 pixels from the right edge
        b.send(*t, Phase::Press, {0, 0});
        b.send(*t, Phase::Move, {200, 0});
        b.send(*t, Phase::Move, edge);
        QTRY_VERIFY(b.spy.view().center.x() > 100);
        const QPointF end = b.spy.toBoard({795, 300});
        QVERIFY(end.x() > edge.x());
        b.send(*t, Phase::Release, end);
        QCOMPARE(b.doc().object(o->id)->origin, end);
        const double x = b.spy.view().center.x();
        QTest::qWait(80);
        QCOMPARE(b.spy.view().center.x(), x);         // stands still again
        // A click near the edge does not scroll.
        b.spy.setView({b.doc().object(o->id)->origin - QPointF(390, 0), 1}, false);
        const auto view = b.spy.view().center;
        const QPointF c = b.doc().object(o->id)->origin;
        b.send(*t, Phase::Press, c);
        b.send(*t, Phase::Move, c - QPointF(5, 0));
        QTest::qWait(80);
        QCOMPARE(b.spy.view().center, view);
        t->cancel(b.ctx);
    }
    void otherDeviceDuringADrag() {
        EditBoard b;
        const auto o = b.add(wbtest::note({0, 0}, QStringLiteral("a")));
        const auto t = b.services.newTool(ToolId::Select), e = b.services.newTool(ToolId::Erase);
        b.send(*t, Phase::Press, {0, 0});
        b.send(*t, Phase::Move, {50, 0});
        b.add(wbtest::stroke({300, 0}, {350, 0}));    // the pen finishes a stroke
        QCOMPARE(b.spy.frame->center, QPointF(50, 0));
        b.drag(*e, {{300, -20}, {300, 20}});          // but a second gesture on the same canvas must wait
        QCOMPARE(b.doc().count(), 2);
        b.send(*t, Phase::Move, {60, 0});
        b.send(*t, Phase::Release, {60, 0});
        QCOMPARE(b.doc().object(o->id)->origin, QPointF(60, 0));
        // The dragged object itself is deleted: the drag ends without bringing it back.
        b.send(*t, Phase::Press, {60, 0});
        b.send(*t, Phase::Move, {90, 0});
        b.services.edit->deleteSelected();
        b.send(*t, Phase::Move, {95, 0});
        b.send(*t, Phase::Release, {95, 0});
        QVERIFY(!b.doc().object(o->id) && b.spy.clean() && !b.spy.frame);
        b.doc().undo();
        QCOMPARE(b.doc().object(o->id)->origin, QPointF(60, 0));
    }
    void readOnlyBoards() {
        AssetMap a;
        EditBoard b(wbtest::oneOfEach(a), a);
        ReadOnly session(*b.session);
        ToolContext c{session, b.spy, b.selection, *b.services.settings, b.services, b.ctx.pen, {}};
        auto& e = *b.services.edit;
        e.setContext(&c);
        const auto before = b.doc().inOrder();
        e.selectAll();
        QCOMPARE(b.selection.ids().size(), before.size());
        QVERIFY(b.spy.frame && !b.spy.frame->handles);
        e.copy(); e.paste({}); e.cut(); e.duplicate(); e.deleteSelected(); e.recolor(0xffff0000); e.setNoteFill(0xffff0000);
        e.toFront(); e.toBack(); e.rotateBy(10); e.nudge({1, 1}); e.resizeBy(2);
        for (ToolId id : {ToolId::Select, ToolId::Erase, ToolId::Shape, ToolId::Arrow}) {
            const auto t = b.services.newTool(id);
            for (Phase p : {Phase::Press, Phase::Move, Phase::Release}) {
                const QPointF at = p == Phase::Press ? QPointF(0, 0) : QPointF(150, 60);
                t->event({Device::Mouse, p, b.spy.toScreen(at), at, 0.5, false, Qt::LeftButton, {}, 1, 1}, c);
            }
            QVERIFY(b.spy.clean());
        }
        QCOMPARE(b.doc().inOrder(), before);
        e.setContext(nullptr);
    }
    void shapes() {
        EditBoard b;
        const auto t = b.services.newTool(ToolId::Shape), a = b.services.newTool(ToolId::Arrow);
        b.ctx.options = {{QStringLiteral("shape"), QStringLiteral("rectangle")}};
        b.drag(*t, {{10, 10}, {60, 30}, {-90, 50}}, Qt::ShiftModifier);
        auto o = b.doc().inOrder().last();
        QCOMPARE(o->origin, QPointF(-40, 60));
        QCOMPARE(QPolygonF(o->as<ShapeData>()->vertices).boundingRect(), QRectF(-50, -50, 100, 100));
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{o->id});
        QVERIFY(b.spy.clean());
        b.drag(*a, {{0, 0}, {50, 30}, {100, 23}}, Qt::ShiftModifier);
        o = b.doc().inOrder().last();
        const auto* s = o->as<ShapeData>();
        QCOMPARE_LT(std::abs(QLineF(s->vertices[1], s->vertices[0]).angle() - 165), 1e-6);
        QVERIFY(s->headEnd && !s->headStart);
        const int n = b.doc().count();
        b.drag(*t, {{0, 0}, {1, 1}});                 // a click places nothing
        QCOMPARE(b.doc().count(), n);
        b.send(*t, Phase::Press, {0, 0});
        b.send(*t, Phase::Move, {90, 90});
        QCOMPARE(b.spy.preview.size(), 1);
        t->cancel(b.ctx);
        b.send(*t, Phase::Release, {90, 90});
        QCOMPARE(b.doc().count(), n);
        QVERIFY(b.spy.clean());
    }
};
WB_TEST_MAIN(T)
#include "test_gestures.moc"
