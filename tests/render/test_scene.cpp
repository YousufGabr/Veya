// Slots and meshes, without a window.
#include "RenderBoard.h"
using namespace wb;
using namespace wb::render;
static const Vertex& vertex(const Mesh& m, const Mesh::Part& p, quint32 i) {
    const quint32 n = m.shortIndices ? reinterpret_cast<const quint16*>(m.indices.constData())[p.firstIndex + i] : reinterpret_cast<const quint32*>(m.indices.constData())[p.firstIndex + i];
    return *reinterpret_cast<const Vertex*>(m.vertices.constData() + p.vertexOffset + n * (p.pipe == Pipe::Pencil ? sizeof(PencilVertex) : sizeof(Vertex)));
}
static double filled(const Mesh& m) {
    double a = 0;
    for (const auto& p : m.parts) for (quint32 i = 0; i < p.indexCount; i += 3) {
        const Vertex &u = vertex(m, p, i), &v = vertex(m, p, i + 1), &w = vertex(m, p, i + 2);
        a += std::abs((double(v.x) - u.x) * (double(w.y) - u.y) - (double(v.y) - u.y) * (double(w.x) - u.x)) / 2;
    }
    return a;
}
class T : public QObject {
    Q_OBJECT
    wbtest::Modules modules;
    std::shared_ptr<Graveyard> grave = std::make_shared<Graveyard>();
private slots:
    void randomEditsKeepOrder() {
        QRandomGenerator r(7);
        Document doc;
        Slots list;
        quint64 serial = 0;
        connect(&doc, &Document::changed, this, [&](const Command& c) { edit(list, c.changes, ++serial); });
        for (int step = 0; step < 1500; ++step) {
            const auto all = doc.inOrder();
            Command c;
            const int kind = r.bounded(10), n = r.bounded(20) ? 1 + r.bounded(4) : 1 + r.bounded(150);
            if (kind < 6 || all.isEmpty()) for (int i = 0; i < n; ++i) {
                Object o = *wbtest::randomObject(r);
                if (r.bounded(3) == 0 && all.size() > 1) { const auto k = r.bounded(all.size() - 1); o.z = Document::zBetween(all[k]->z, all[k + 1]->z); }
                c.changes << Change{nullptr, makeObject(std::move(o))};
            }
            else if (kind < 8) for (int i = 0; i < n; ++i) c.changes << Change{all[r.bounded(all.size())], nullptr};
            else if (kind < 9) for (int i = 0; i < n; ++i) { Object o = *all[r.bounded(all.size())]; o.z = r.bounded(2) ? doc.zTop() : doc.zBottom(); c.changes << Change{nullptr, makeObject(std::move(o))}; }
            else { doc.undo(); }
            if (!c.changes.isEmpty()) doc.apply(c);
            if (step % 10) continue;
            QVector<ObjectPtr> flat;
            for (const auto& s : list) {
                QVERIFY(!s->objects.isEmpty() && s->objects.size() <= 64);
                QVERIFY(s->kind == Slot::Ink || s->objects.size() == 1);
                for (const auto& o : s->objects) { flat << o; const QRectF b = worldBounds(*o); QVERIFY(s->bounds.adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(b)); }
            }
            QCOMPARE(flat, doc.inOrder());
        }
        for (int i = 0; i < 200 && doc.canUndo(); ++i) doc.undo();
        QVector<ObjectPtr> flat;
        for (const auto& s : list) flat << s->objects;
        QCOMPARE(flat, doc.inOrder());
    }
    void appendingFillsChunks() {
        Document doc;
        Slots list;
        connect(&doc, &Document::changed, this, [&](const Command& c) { edit(list, c.changes, 1); });
        for (int i = 0; i < 640; ++i) doc.apply({{}, {{nullptr, wbtest::stroke({i * 5.0, 0}, {i * 5.0 + 4, 9})}}, {}, {}});
        QCOMPARE(int(list.size()), 10);
    }
    void areas() {
        const QPolygonF outer{{0, 0}, {100, 0}, {100, 100}, {0, 100}}, hole{{20, 20}, {80, 20}, {80, 80}, {20, 80}}, island{{40, 40}, {60, 40}, {60, 60}, {40, 60}};
        const QPolygonF other{{200, 0}, {250, 0}, {250, 50}, {200, 50}};
        auto reversed = hole;
        std::reverse(reversed.begin(), reversed.end());
        for (const auto& rings : {QVector<QPolygonF>{outer, hole, island, other}, QVector<QPolygonF>{island, other, reversed, outer}}) {
            QCOMPARE(int(nested(rings).size()), 3);
            MeshBuilder b;
            b.area(rings, Pipe::Pencil, 0xff000000, Placement{0, 1, 5000, 7}, 0);
            b.endObject();
            QVERIFY(std::abs(filled(*b.finish(grave)) - (10000 - 3600 + 400 + 2500)) < 1);
        }
    }
    void ribbonsMatchOutlines() {
        for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter}) {
            const auto o = wbtest::wave({}, t, 0xff000000, 10, 0, 400, 20, 400);
            MeshBuilder b(0.01);
            b.object(*o, *modules.services.ink, {});
            double want = 0;
            for (const auto& r : modules.services.ink->outline(*o, 0.01)) { double a = 0; for (qsizetype i = 0, n = r.size(); i < n; ++i) { const QPointF p = r[i], q = r[(i + 1) % n]; a += p.x() * q.y() - p.y() * q.x(); } want += a / 2; }
            const double got = filled(*b.finish(grave));
            QVERIFY2(std::abs(got - std::abs(want)) < 0.015 * got, qPrintable(QStringLiteral("%1 %2").arg(got).arg(want)));
        }
    }
    void strangeInput() {                                // nothing here may crash or produce endless numbers
        QRandomGenerator r(3);
        for (int i = 0; i < 3000; ++i) {
            StrokeData s{Texture(r.bounded(4)), 0xff000000, float(r.generateDouble() * 40), {}};
            for (int k = r.bounded(8); k >= 0; --k) s.points << InkPoint{float(r.bounded(3)) * 5, float(r.bounded(3)) * 5, float(r.generateDouble())};
            FragmentData f;
            f.rings = {{}, QPolygonF{{0, 0}}, QPolygonF{{0, 0}, {0, 0}, {5, 5}}};
            for (int k = r.bounded(4); k >= 0; --k) { QPolygonF p; for (int q = r.bounded(9); q >= 0; --q) p << QPointF(r.bounded(6), r.bounded(6)); f.rings << p; }
            for (int lod = 0; lod < Lods; ++lod) {
                MeshBuilder b(lodTolerance(lod));
                Object o;
                o.data = s; b.object(o, *modules.services.ink, {});
                o.data = f; b.object(o, *modules.services.ink, {});
                const auto m = b.finish(grave);
                QCOMPARE(int(m->ranges.size()), 2);
                QVERIFY(std::isfinite(filled(*m)));
            }
        }
    }
    void liveStrokeEqualsWhole() {
        LiveStroke l(grave);
        LiveInk ink;
        ink.stroke = {Texture::Ink, 0xff000000, 6, {}};
        const auto o = wbtest::wave({}, Texture::Ink, 0xff000000, 6, 0, 3000, 40, 2000);
        const auto& points = o->as<StrokeData>()->points;
        for (qsizetype i = 0; i < points.size(); ++i) {
            ink.stroke.points = points.first(i + 1);
            ink.stablePoints = std::max(0, int(i) - 3);
            QVERIFY(l.accepts(ink));
            l.update(ink);
            if (i % 3 == 0 || i + 1 == points.size()) l.refresh(*modules.services.ink, 0.05);
        }
        double sum = filled(*l.tail());
        for (const auto& p : l.pieces()) sum += filled(*p);
        QVERIFY(l.pieces().size() > 10);
        MeshBuilder b(0.05);
        b.object(*o, *modules.services.ink, {});
        const double whole = filled(*b.finish(grave));
        QVERIFY2(std::abs(sum - whole) < whole * 1e-4, qPrintable(QStringLiteral("%1 %2").arg(sum).arg(whole)));
    }
};
WB_TEST_MAIN(T)
#include "test_scene.moc"
