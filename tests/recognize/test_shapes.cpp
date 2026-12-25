// Measures recognition with generated drawings. WB_TUNING=1: use the tuning seeds. WB_SHEETS=folder: write pictures.
#include "Drawings.h"
#include "RecognizeGeometry.h"
#include "ShapeFit.h"
#include "ShapeRecognizer.h"
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QTest>
#include <algorithm>
using namespace wb;
using namespace wb::geo;
using namespace wbtest;
using fit::Kind;

static const PenProfile thePen{{}, {}, Texture::Ink, 7, 0xff445566};
static quint32 seed(quint32 n) { return (qEnvironmentVariableIsSet("WB_TUNING") ? TuningSeed : MeasuringSeed) + n; }

static bool rightKind(Truth t, Kind k) {
    switch (t) {
    case Truth::Line: return k == Kind::Line;
    case Truth::Arrow: case Truth::ArrowSeparateHead: return k == Kind::Arrow;
    case Truth::DoubleArrow: return k == Kind::DoubleArrow;
    case Truth::Circle: return k == Kind::Circle;
    case Truth::Ellipse: return k == Kind::Ellipse;
    case Truth::Triangle: return k == Kind::Triangle;
    // A square standing on its corner and a diamond with equal diagonals are the same shape.
    case Truth::Square: return k == Kind::Square || k == Kind::Diamond;
    case Truth::Rectangle: return k == Kind::Rectangle;
    case Truth::Diamond: return k == Kind::Diamond || k == Kind::Square;
    case Truth::Quad: return k == Kind::Quad || k == Kind::Diamond;     // a kite becomes a diamond, as in OneNote
    case Truth::Pentagon: return k == Kind::Pentagon;
    default: return k == Kind::Hexagon;
    }
}
static Points outline(const RecognizedShape& r) {
    Points p = r.shape.vertices;
    if (r.shape.kind == ShapeKind::Ellipse) {
        const QPointF e = p.first();
        p.clear();
        for (int i = 0; i < 120; ++i) p << QPointF(e.x() * std::cos(i * .05236), e.y() * std::sin(i * .05236));
    }
    for (auto& q : p) q = r.origin + turned(q, r.rotation);
    return p;
}
// Greatest distance between the corners of the two, relative to size: checks the shape itself, not its name.
static double mismatch(const Drawing& d, const RecognizedShape& r) {
    const Points a = outline(r);
    double worst = 0;
    const bool closed = d.truth > Truth::DoubleArrow;
    for (const auto& q : a) worst = std::max(worst, outlineDistance(q, d.ideal, closed));
    for (const auto& q : d.ideal) worst = std::max(worst, outlineDistance(q, a, closed));
    return worst / d.size;
}
static const char* name(Kind k) {
    static const char* n[] = {"nothing", "line", "arrow", "double arrow", "circle", "ellipse", "triangle", "square",
                              "rectangle", "diamond", "quad", "pentagon", "hexagon", "star", "heart"};
    return n[int(k)];
}

struct Sheet {
    QImage image{1600, 1200, QImage::Format_RGB32};
    int n = 0;
    Sheet() { image.fill(Qt::white); }
    void add(const Points& drawn, const std::optional<RecognizedShape>& r, const QVector<QPointF>& below = {}) {
        if (n >= 130) return;
        const int x = n % 13, y = n / 13;
        ++n;
        QPolygonF all(drawn);
        all << QPolygonF(below);
        const QRectF b = all.boundingRect();
        const double s = 95 / std::max({b.width(), b.height(), 1.0});
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(x * 123 + 61, y * 120 + 60);
        p.scale(s, s);
        p.translate(-b.center());
        const auto pen = [&](QColor c, double w) { QPen q(c, w); q.setCosmetic(true); p.setPen(q); };
        pen(QColor(0, 160, 0), 1); p.drawPolyline(QPolygonF(below));
        pen(Qt::black, 1.4); p.drawPolyline(QPolygonF(drawn));
        if (!r) return;
        pen(Qt::red, 1);
        const QPolygonF o(outline(*r));
        if (r->shape.kind == ShapeKind::Line) p.drawPolyline(o); else p.drawPolygon(o);
        for (const auto& h : arrowHeads(r->shape)) { QPolygonF q; for (const auto& v : h) q << r->origin + v; p.drawPolygon(q); }
    }
    void save(const QString& file) const {
        if (const QString dir = qEnvironmentVariable("WB_SHEETS"); !dir.isEmpty()) image.save(dir + u'/' + file + QStringLiteral(".png"));
    }
};

class T : public QObject {
    Q_OBJECT
private slots:
    void shapes() {
        constexpr int each = 300;
        const ShapeRecognizer recognizer;
        Sheet good, bad;
        int all = 0, right = 0, badlyPlaced = 0;
        QVector<double> times;
        for (int t = 0; t < int(Truth::Count); ++t) {
            QRandomGenerator r(seed(quint32(t)));
            int ok = 0;
            QHash<QByteArray, int> wrong;
            QVector<double> off;
            for (int i = 0; i < each; ++i) {
                const Drawing d = drawShape(Truth(t), r);
                const qint64 end = d.previous ? d.previous->endedUs + 1'300'000 : 0;
                const Kind found = fit::best(d.points, end, d.previous).kind;
                // Shortest of three: other programs on this computer interrupt the measurement.
                std::optional<RecognizedShape> s;
                double shortest = INFINITY;
                for (int k = 0; k < 3; ++k) {
                    QElapsedTimer timer;
                    timer.start();
                    s = recognizer.recognize(d.points, thePen, end, d.previous);
                    shortest = std::min(shortest, double(timer.nsecsElapsed()) / 1e6);
                }
                times << shortest;
                QCOMPARE(s.has_value(), found != Kind::None);
                if (s) {
                    QCOMPARE(s->shape.thickness, 7.f);
                    QCOMPARE(s->shape.color, 0xff445566u);
                    QCOMPARE(s->shape.texture, Texture::Ink);
                    QVERIFY(s->rotation >= 0 && s->rotation < 360);
                    QCOMPARE(s->usesPreviousLine, Truth(t) == Truth::ArrowSeparateHead && found == Kind::Arrow);
                }
                if (rightKind(Truth(t), found)) {
                    ++ok;
                    off << mismatch(d, *s);
                    badlyPlaced += off.last() > .12;
                    if (i < 10) good.add(d.points, s);
                } else {
                    ++wrong[name(found)];
                    bad.add(d.points, s);
                }
            }
            all += each; right += ok;
            std::sort(off.begin(), off.end());
            QByteArray w;
            for (auto it = wrong.begin(); it != wrong.end(); ++it) w += " " + it.key() + " " + QByteArray::number(it.value());
            qInfo("%-22s %5.1f %%   corner error median %.3f, 95 %% %.3f  %s", wbtest::name(Truth(t)), 100.0 * ok / each,
                  off.isEmpty() ? 0 : off[off.size() / 2], off.isEmpty() ? 0 : off[off.size() * 95 / 100], w.constData());
        }
        std::sort(times.begin(), times.end());
        qInfo("all: %.2f %% of %d; badly placed %d; time median %.2f ms, longest %.2f ms", 100.0 * right / all, all, badlyPlaced,
              times[times.size() / 2], times.last());
        good.save(QStringLiteral("shapes"));
        bad.save(QStringLiteral("shapes-wrong"));
        QVERIFY(all >= 2000);
        QVERIFY(right >= .95 * all);
        QVERIFY(badlyPlaced <= .02 * all);
        QVERIFY2(times[times.size() * 99 / 100] < 5, "too slow");
    }
    void writingStaysWriting() {
        const ShapeRecognizer recognizer;
        Sheet sheet, bad;
        int all = 0, changed = 0;
        for (const auto k : {Negative::LatinLetter, Negative::LatinWord, Negative::ArabicLetter, Negative::ArabicWord}) {
            QRandomGenerator r(seed(100 + quint32(k)));
            QHash<QString, int> what;
            int c = 0;
            for (int i = 0; i < 1000; ++i) {
                const auto d = drawNegative(k, r);
                const auto s = recognizer.recognize(d.points, thePen, 0, {});
                if (i < 32) sheet.add(d.points, s);
                if (s) { ++c; bad.add(d.points, s); ++what[d.what + QStringLiteral(" as ") + QLatin1StringView(name(fit::best(d.points, 0, {}).kind))]; }
            }
            all += 1000; changed += c;
            QStringList l;
            for (auto it = what.begin(); it != what.end(); ++it) l << QStringLiteral("%1 x%2").arg(it.key()).arg(it.value());
            qInfo("%-22s %5.1f %% turned into a shape  %s", wbtest::name(k), c / 10.0, qPrintable(l.mid(0, 8).join(u", ")));
        }
        QRandomGenerator r(seed(150));
        int c = 0;
        for (int i = 0; i < 500; ++i) c += recognizer.recognize(drawShapeLikeLetter(r).points, thePen, 0, {}).has_value();
        qInfo("writing: %.2f %% of %d. Not included: o, 0, l, alef, dash, which are shapes themselves: %.1f %%", 100.0 * changed / all, all, c / 5.0);
        sheet.save(QStringLiteral("writing"));
        bad.save(QStringLiteral("writing-wrong"));
        QVERIFY(changed <= .01 * all);
    }
    void previousLine() {
        const ShapeRecognizer s;
        const Points head{{75, -20}, {82, -13}, {90, -6}, {100, 0}, {90, 6}, {82, 13}, {75, 20}};
        const PreviousLine line{newId(), {0, 0}, {100, 0}, 1'000'000};
        auto r = s.recognize(head, thePen, 2'200'000, line);
        QVERIFY(r && r->usesPreviousLine && r->shape.headEnd && !r->shape.headStart);
        QCOMPARE(outline(*r), (Points{{0, 0}, {100, 0}}));
        QVERIFY(!s.recognize(head, thePen, 3'100'000, line));             // too late
        QVERIFY(!s.recognize(head, thePen, 900'000, line));               // before the line
        QVERIFY(!s.recognize(head, thePen, 2'000'000, {}));               // no line
        QVERIFY(!s.recognize(head, thePen, 2'000'000, PreviousLine{newId(), {0, 200}, {100, 200}, 1'000'000}));
        r = s.recognize(head, thePen, 2'000'000, PreviousLine{newId(), {100, 0}, {0, 0}, 1'000'000});
        QVERIFY(r && r->shape.headStart && !r->shape.headEnd);
        // Head the wrong way round
        QVERIFY(!s.recognize(head, thePen, 2'000'000, PreviousLine{newId(), {100, 0}, {200, 0}, 1'000'000}));
    }
    void tidying() {
        const ShapeRecognizer s;
        const auto line = [&](double degrees) {
            Points p;
            for (int i = 0; i <= 50; ++i) p << turned({i * 4.0, 0}, degrees);
            return outline(*s.recognize(p, thePen, 0, {}));
        };
        for (const double a : {1.0, 3.5, 45.0, -93.0}) {                  // as in OneNote, exactly from the first to the last point
            QVERIFY(dist(line(a)[0], {0, 0}) < 1e-6);
            QVERIFY(dist(line(a)[1], turned({200, 0}, a)) < 1e-6);
        }
        const auto rectangle = [&](double w, double h, double degrees) {
            Points p;
            const Points c{{0, 0}, {w, 0}, {w, h}, {0, h}, {0, 0}};
            for (int i = 0; i < 4; ++i) for (int k = 0; k < 30; ++k) p << turned(c[i] + (c[i + 1] - c[i]) * k / 30.0, degrees);
            return s.recognize(p, thePen, 0, {});
        };
        auto r = rectangle(200, 100, 30);
        QVERIFY(r);
        QVERIFY(std::abs(r->rotation - 30) < 1);
        QCOMPARE(r->shape.vertices.size(), 4);
        QCOMPARE(r->shape.vertices[0].y(), r->shape.vertices[1].y());     // upright, apart from the rotation
        QVERIFY(std::abs(r->shape.vertices[1].x() - r->shape.vertices[0].x() - 200) < 4);
        r = rectangle(200, 100, 3);
        QCOMPARE(r->rotation, 0.0);
        r = rectangle(200, 188, 0);
        QCOMPARE(r->shape.vertices[2].x(), r->shape.vertices[2].y());     // a square
    }
    void nonsense() {
        const ShapeRecognizer s;
        QVERIFY(!s.recognize({}, thePen, 0, {}));
        QVERIFY(!s.recognize(Points(500, QPointF(3, 3)), thePen, 0, {}));
        QVERIFY(!s.recognize({{NAN, 0}, {INFINITY, 2}, {1, 1}}, thePen, 0, {}));
        QVERIFY(!s.recognize({{0, 0}, {1, 0}, {2, 0}}, thePen, 0, {}));   // too small
        QRandomGenerator r(5);
        for (int i = 0; i < 3000; ++i) {
            Points p;
            for (int k = int(r.bounded(40)); k > 0; --k) p << QPointF(uniform(r, 0, 100), i % 3 ? uniform(r, 0, 100) : 0);
            const auto x = s.recognize(p, thePen, 0, PreviousLine{newId(), {0, 0}, {0, 0}, 0});
            if (x) for (const auto& q : outline(*x)) QVERIFY(std::isfinite(q.x()) && std::isfinite(q.y()));
        }
        // A very long line still takes little time
        Points p;
        for (int i = 0; i < 100000; ++i) p << QPointF(300 * std::cos(i * 6.2831853 / 100000), 300 * std::sin(i * 6.2831853 / 100000));
        QElapsedTimer t;
        t.start();
        const auto x = s.recognize(p, thePen, 0, {});
        qInfo("100,000 points: %.1f ms", double(t.nsecsElapsed()) / 1e6);
        QVERIFY(x && x->shape.kind == ShapeKind::Ellipse);
    }
};
QTEST_GUILESS_MAIN(T)
#include "test_shapes.moc"
