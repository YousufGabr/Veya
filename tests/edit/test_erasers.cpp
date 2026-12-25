#include "EditTest.h"
#include <QSignalSpy>
using namespace edittest;

// Real pieces: strokes lose the points inside the circle and fall apart there. The other ink becomes a smaller piece.
struct Cutter final : IInkGeometry {
    explicit Cutter(const IInkGeometry& r) : real(r) {}
    Ribbon ribbon(const StrokeData& s, double t) const override { return real.ribbon(s, t); }
    QVector<QPolygonF> outline(const Object& o, double t) const override { return real.outline(o, t); }
    QVector<QPolygonF> grainOutline(const Object& o, qsizetype n) const override { return real.grainOutline(o, n); }
    bool hit(const Object& o, QPointF p, double t) const override { return real.hit(o, p, t); }
    std::optional<QVector<ObjectPtr>> erase(const ObjectPtr& o, const QVector<QPointF>& path, double radius) const override {
        const auto* s = o->as<StrokeData>();
        if (!s) {
            if (!isInk(o->type())) qFatal("asked to erase something that is not ink");
            for (const auto& p : path) if (real.hit(*o, p, radius)) return QVector<ObjectPtr>{piece(*resized(o, 0.9, 0.9, o->origin, ThicknessPolicy::Never))};
            return {};
        }
        QVector<ObjectPtr> out;
        QVector<InkPoint> run;
        bool cut = false;
        const auto flush = [&] {
            if (run.size() > 1) { Object n = *o; std::get<StrokeData>(n.data).points = run; out << piece(*recentred(n)); }
            run.clear();
        };
        for (const auto& p : s->points) {
            const QPointF w = worldTransform(*o).map(QPointF(p.x, p.y));
            bool in = false;
            for (qsizetype i = 0; i < path.size(); ++i) {
                const QLineF l(path[std::max<qsizetype>(0, i - 1)], path[i]);
                for (int k = 0; k <= 20; ++k) in = in || dist(l.pointAt(k / 20.0), w) < radius;
            }
            if (in) { cut = true; flush(); } else run << p;
        }
        flush();
        if (!cut) return {};
        return out;
    }
    static ObjectPtr piece(Object o) { o.id = newId(); o.revision = 0; return makeObject(std::move(o)); }
    const IInkGeometry& real;
};

struct EraserBoard : EditBoard {
    EraserBoard(const BoardSnapshot& s, const AssetMap& a) : EditBoard(s, a), usual(services.ink), cutter(*services.ink) { services.ink = &cutter; }
    ~EraserBoard() { services.ink = usual; }
    IInkGeometry* usual;
    Cutter cutter;
};

class T : public QObject {
    Q_OBJECT
private slots:
    void acrossEveryType() {
        AssetMap a;
        const auto all = wbtest::oneOfEach(a);
        EraserBoard b(all, a);
        const auto t = b.services.newTool(ToolId::Erase);
        QList<QPointF> path;
        for (double y = -50; y < 1300; y += 40) for (int i = 0; i <= 60; ++i) path << QPointF(int(y / 40) % 2 ? 1900 - i * 34 : -140 + i * 34, y);
        for (EraseMode m : {EraseMode::Normal, EraseMode::Object}) {
            b.ctx.options = {{QStringLiteral("mode"), int(m)}};
            QSignalSpy changes(&b.doc(), &Document::changed);
            const auto before = b.doc().inOrder();
            b.drag(*t, path);
            QCOMPARE(changes.size(), 1);
            QVERIFY(b.spy.clean());
            QVERIFY(b.spy.circle);
            for (const auto& o : before) {
                const bool picture = o->type() == ObjectType::Image || o->type() == ObjectType::PdfPage;
                if (picture || (m == EraseMode::Normal && !isInk(o->type()))) QCOMPARE(b.doc().object(o->id), o);
                else QVERIFY(!b.doc().object(o->id));
            }
            for (const auto& o : b.doc().inOrder()) if (!before.contains(o)) QVERIFY(m == EraseMode::Normal && isInk(o->type()));
            b.doc().undo();
            QCOMPARE(b.doc().inOrder(), before);
            QVERIFY(!b.doc().canUndo());
        }
    }
    void piecesKeepTheirPlace() {
        AssetMap a;
        EraserBoard b({}, a);
        const auto low = b.add(wbtest::emoji({0, 60})), line = b.add(wbtest::stroke({-200, 0}, {200, 0}, Texture::Pen, 4)), high = b.add(wbtest::emoji({0, 120}));
        const auto t = b.services.newTool(ToolId::Erase);
        b.send(*t, Phase::Press, {-60, -30});
        b.send(*t, Phase::Move, {-60, 30});
        QCOMPARE(b.spy.hidden, QSet<ObjectId>{line->id});   // the result is visible before the release
        QCOMPARE(b.spy.preview.size(), 2);
        QCOMPARE(b.doc().object(line->id), line);
        b.send(*t, Phase::Move, {60, 40});
        b.send(*t, Phase::Move, {60, -30});
        QCOMPARE(b.spy.preview.size(), 3);
        b.send(*t, Phase::Release, {60, -30});
        const auto o = b.doc().inOrder();
        QCOMPARE(o.size(), 5);
        QCOMPARE(o.first()->id, low->id);
        QCOMPARE(o.last()->id, high->id);
        for (int i = 1; i < 4; ++i) QCOMPARE(o[i]->z, line->z);
        b.doc().undo();
        QCOMPARE(b.doc().inOrder(), (QVector<ObjectPtr>{low, line, high}));
    }
    void fastMovesLeaveNoGaps() {
        AssetMap a;
        EraserBoard b({}, a);
        for (int i = 0; i < 20; ++i) b.add(wbtest::stroke({i * 30.0 - 300, -50}, {i * 30.0 - 300, 50}));
        const auto t = b.services.newTool(ToolId::Erase);
        b.ctx.options = {{QStringLiteral("mode"), int(EraseMode::Object)}};
        b.send(*t, Phase::Press, {-390, 0});
        b.send(*t, Phase::Move, {390, 0});                  // one single jump
        QCOMPARE(b.spy.faded.size(), 20);
        QCOMPARE(b.doc().count(), 20);
        t->cancel(b.ctx);
        QVERIFY(b.spy.clean() && !b.spy.circle);
        QCOMPARE(b.doc().count(), 20);
        b.drag(*t, {{-390, 0}, {390, 0}});
        QCOMPARE(b.doc().count(), 0);
    }
    void circleAndSettings() {
        AssetMap a;
        EraserBoard b({}, a);
        const auto line = b.add(wbtest::stroke({-200, 0}, {200, 0}, Texture::Pen, 2));
        b.services.settings->setEraserSizePx(40);
        b.services.settings->setEraseMode(EraseMode::Object);
        const auto t = b.services.newTool(ToolId::Erase);
        b.send(*t, Phase::Hover, {10, 50});
        QCOMPARE(b.spy.circle->radiusPx, 20.0);
        QCOMPARE(b.spy.circle->screen, b.spy.toScreen({10, 50}));
        b.drag(*t, {{0, 25}});
        QCOMPARE(b.doc().count(), 1);
        b.spy.setView({{0, 0}, 0.5}, false);                // the circle is measured on the screen
        b.drag(*t, {{0, 25}});
        QCOMPARE(b.doc().count(), 0);                       // and the mode comes from the setting
        b.doc().undo();
        QCOMPARE(b.doc().object(line->id), line);
        t->cancel(b.ctx);
        QVERIFY(!b.spy.circle);
    }
};
WB_TEST_MAIN(T)
#include "test_erasers.moc"
