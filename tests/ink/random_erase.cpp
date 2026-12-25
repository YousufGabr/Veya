// 25,000 random erases on random ink; four programs with different seeds make 100,000.
#include "InkTest.h"
#include <QtConcurrent>
#include <atomic>
#ifndef SEED
#define SEED 1
#endif
using namespace inktest;

class T : public QObject {
    Q_OBJECT
    static ObjectPtr random(Rng& r) {
        for (;;) {
            ObjectPtr o;
            if (r.g.bounded(3) == 0) o = written(Texture(r.g.bounded(4)), float(r.u(0.5, 40)), r.u(0.01, 1.2), r.g.generate());
            else o = wbtest::randomObject(r.g);
            if (isInk(o->type())) return rotated(o, r.g.bounded(2) ? r.u(0, 360) : 0, o->origin);
        }
    }
    static inline std::atomic<int> gone = 0, cut = 0;
    static QString batch(int seed, int count) {
        Rng r(quint32(seed) * 7919 + 13);
        const ink::Geometry g;
        QVector<ObjectPtr> objects;
        for (int done = 0; done < count;) {      // counts only erases that touched something
            if (objects.isEmpty() || objects.size() > 40) objects = {random(r)};
            const qsizetype k = r.g.bounded(int(objects.size()));
            const ObjectPtr o = objects[k];
            const QRectF b = worldBounds(*o);
            const double radius = std::pow(10, r.u(-0.7, 1.8));
            QVector<QPointF> path;
            QPointF p(r.u(b.left(), b.right()), r.u(b.top(), b.bottom()));
            for (int i = 0, n = 1 + r.g.bounded(8); i < n; ++i) {
                path << p;
                if (r.g.bounded(6)) p += QPointF(r.u(-1, 1), r.u(-1, 1)) * r.u(0, 40);      // else: stands still
            }
            const auto left = g.erase(o, path, radius);
            if (!left) { if (r.g.bounded(4) == 0) objects.removeAt(k); continue; }
            ++done;
            if (left->isEmpty()) ++gone; else ++cut;
            double before = area(g.outline(*o, 0.02)), after = 0;
            objects.removeAt(k);
            for (const auto& q : *left) {
                const auto& rings = q->as<FragmentData>()->rings;
                const QString bad = problem(rings);
                if (!bad.isEmpty()) return QStringLiteral("seed %1, erase %2: %3").arg(seed).arg(done).arg(bad);
                if (!b.adjusted(-0.2, -0.2, 0.2, 0.2).contains(worldBounds(*q)) && o->rotation == 0) return QStringLiteral("seed %1, erase %2: outside").arg(seed).arg(done);
                after += area(rings);
                objects << q;
            }
            const auto* f = o->as<FragmentData>();
            if (f && f->rings.size() > 1 && signedArea(f->rings[0]) * signedArea(f->rings[1]) > 0) continue;   // area() needs directions
            if (after > before * 1.002 + 0.1) return QStringLiteral("seed %1, erase %2: grew from %3 to %4").arg(seed).arg(done).arg(before).arg(after);
        }
        return {};
    }
private slots:
    void noCrashAndNoInvalidPolygon() {
        QList<int> seeds;
        for (int i = 0; i < 50; ++i) seeds << SEED * 1000 + i;
        QThreadPool pool;
        pool.setMaxThreadCount(3);
        const auto results = QtConcurrent::blockingMapped<QStringList>(&pool, seeds, [](int s) { return batch(s, 500); });
        for (const auto& s : results) QCOMPARE(s, QString());
        qInfo("%d erases left pieces, %d left nothing", cut.load(), gone.load());
        QVERIFY(cut + gone == 25000 && cut > 15000);
    }
};
WB_TEST_MAIN(T)
#include "random_erase.moc"
