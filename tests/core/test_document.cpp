#include "BoardFactory.h"
#include "Document.h"
#include "TestMain.h"
#include <QElapsedTimer>
#include <QSignalSpy>
using namespace wb;

static QVector<QByteArray> state(const Document& d) {
    QVector<QByteArray> v;
    for (const auto& o : d.inOrder()) v << encodeObject(*o);
    v << encodeStyle(d.style());
    return v;
}
class DocumentTest : public QObject {
    Q_OBJECT
private slots:
    void randomEditsUndoExactly() {
        QRandomGenerator g(11);
        AssetMap assets;
        Document d;
        d.load(wbtest::oneOfEach(assets));
        QVector<QVector<QByteArray>> history{state(d)};
        for (int i = 0; i < 400; ++i) {
            Command c;
            const auto all = d.inOrder();
            for (int k = 0, n = 1 + g.bounded(i % 10 == 0 ? 60 : 4); k < n; ++k) {
                const auto o = all.isEmpty() ? nullptr : all[g.bounded(int(all.size()))];
                const int what = g.bounded(4);
                if (what == 0 || !o) c.changes << Change{nullptr, wbtest::randomObject(g)};
                else if (what == 1) c.changes << Change{o, nullptr};
                else if (what == 2) c.changes << Change{o, moved(o, {g.bounded(500) - 250.0, 10})};
                else { Object n2 = *o; n2.z = d.zBottom(); c.changes << Change{o, std::make_shared<const Object>(n2)}; }
            }
            if (g.bounded(10) == 0) c.style = {d.style(), BoardStyle{0xff000000 | g.generate(), Pattern::Dots, 20}};
            d.apply(c);
            if (state(d) != history.last()) history << state(d);
        }
        for (qsizetype i = history.size() - 2; i >= 0; --i) { d.undo(); QCOMPARE(state(d), history[i]); }
        QVERIFY(!d.canUndo());
        for (qsizetype i = 1; i < history.size(); ++i) { d.redo(); QCOMPARE(state(d), history[i]); }
        QVERIFY(!d.canRedo());
    }
    void queryMatchesSlowSearch() {
        QRandomGenerator g(2);
        Document d;
        Command c;
        for (int i = 0; i < 500; ++i) c.changes << Change{nullptr, wbtest::randomObject(g)};
        c.changes << Change{nullptr, wbtest::shape(ShapeKind::Ellipse, {0, 0}, {90000, 90000})};
        c.changes << Change{nullptr, wbtest::shape(ShapeKind::Line, {300, 300}, {4000, 0})};
        d.apply(c);
        for (int i = 0; i < 300; ++i) {
            const QRectF r(g.bounded(12000) - 6000, g.bounded(12000) - 6000, g.bounded(i % 7 ? 900 : 90000), g.bounded(900));
            QVector<ObjectPtr> slow;
            for (const auto& o : d.inOrder()) {
                const QRectF b = worldBounds(*o);
                if (b.left() <= r.right() && b.right() >= r.left() && b.top() <= r.bottom() && b.bottom() >= r.top()) slow << o;
            }
            QCOMPARE(d.query(r), slow);
        }
    }
    void orderKeys() {
        QByteArray z;
        for (int i = 0; i < 20000; ++i) { const auto n = Document::zBetween(z, {}); QVERIFY(n > z); z = n; }
        QVERIFY(z.size() <= 5);
        QByteArray lo = "a0", hi = "a1";
        QRandomGenerator g(4);
        for (int i = 0; i < 300; ++i) { const auto m = Document::zBetween(lo, hi); QVERIFY(m > lo && m < hi); (g.bounded(2) ? lo : hi) = m; }
        z = "a0";
        for (int i = 0; i < 5000; ++i) { const auto n = Document::zBetween({}, z); QVERIFY(!n.isEmpty() && n < z); z = n; }
        QVERIFY(Document::zBetween("???", {}) > QByteArray("???"));
        QVERIFY(!Document::zBetween("a5", "a5").isEmpty());
    }
    void applyStampsAndMerges() {
        Document d;
        QSignalSpy spy(&d, &Document::changed);
        d.apply({});
        QCOMPARE(spy.count(), 0);
        const auto o = wbtest::emoji({0, 0});
        d.apply({QStringLiteral("add"), {{nullptr, o}}, {}, {}});
        const auto stored = d.object(o->id);
        QVERIFY(!stored->z.isEmpty() && stored->created > 0 && stored->revision == 1);
        for (int i = 0; i < 5; ++i) d.apply({QStringLiteral("nudge"), {{nullptr, moved(d.object(o->id), {1, 0})}}, {}, QStringLiteral("n1")});
        QCOMPARE(d.object(o->id)->origin, QPointF(5, 0));
        QCOMPARE(d.object(o->id)->revision, 6u);
        d.undo();
        QCOMPARE(d.object(o->id), stored);
        d.undo();
        QCOMPARE(d.count(), 0);
        QVERIFY(!d.canUndo());
    }
    void historyIsLimited() {
        Document d;
        for (int i = 0; i < 600; ++i) d.apply({{}, {{nullptr, wbtest::emoji({double(i), 0})}}, {}, {}});
        int n = 0;
        while (d.canUndo()) { d.undo(); ++n; }
        QCOMPARE(n, 500);
    }
    void largeBoards() {
        Document d;
        d.load(wbtest::handwriting(10000));
        QCOMPARE(d.count(), 10000);
        QElapsedTimer t; t.start();
        for (int i = 0; i < 1000; ++i) d.apply({{}, {{nullptr, wbtest::emoji({double(i), 0})}}, {}, {}});
        qInfo() << "1000 additions:" << t.elapsed() << "ms";
        QVERIFY(t.elapsed() < 2000);
        t.restart();
        for (int i = 0; i < 1000; ++i) QVERIFY(!d.query(QRectF(i * 5, 0, 1920, 1080)).isEmpty());
        qInfo() << "1000 queries:" << t.elapsed() << "ms";
    }
};
WB_TEST_MAIN(DocumentTest)
#include "test_document.moc"
