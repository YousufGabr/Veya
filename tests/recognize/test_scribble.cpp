// Measures scribble to erase with generated drawings. WB_TUNING=1: use the tuning seeds. WB_SHEETS=folder: write pictures.
#include "BoardFactory.h"
#include "Document.h"
#include "Drawings.h"
#include "RecognizeGeometry.h"
#include "ScribbleDetector.h"
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QTest>
using namespace wb;
using namespace wbtest;

static quint32 seed(quint32 n) { return (qEnvironmentVariableIsSet("WB_TUNING") ? TuningSeed : MeasuringSeed) + 500 + n; }
static ObjectPtr add(Document& d, Object o) {
    const auto p = makeObject(std::move(o));
    d.apply({{}, {{nullptr, p}}, {}, {}});
    return d.object(p->id);
}
static std::optional<QVector<ObjectId>> scribble(Document& d, const QVector<QPointF>& path, Texture t = Texture::Pen, ScribbleSensitivity s = ScribbleSensitivity::Normal) {
    return ScribbleDetector().detect(*add(d, strokeObject(path, t)), d, s);
}
struct Sheet {
    QImage image{1600, 1200, QImage::Format_RGB32};
    int n = 0;
    Sheet() { image.fill(Qt::white); }
    void add(const QVector<QPointF>& drawn, const QVector<QPointF>& below) {
        if (n >= 130) return;
        const QRectF b = QPolygonF(drawn + below).boundingRect();
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(n % 13 * 123 + 61, n / 13 * 120 + 60);
        ++n;
        const double s = 95 / std::max({b.width(), b.height(), 1.0});
        p.scale(s, s);
        p.translate(-b.center());
        QPen q(Qt::red, 1.6); q.setCosmetic(true); p.setPen(q); p.drawPolyline(QPolygonF(below));
        q.setColor(Qt::black); q.setWidthF(1); p.setPen(q); p.drawPolyline(QPolygonF(drawn));
    }
    void save(const QString& f) const {
        if (const QString dir = qEnvironmentVariable("WB_SHEETS"); !dir.isEmpty()) image.save(dir + u'/' + f + QStringLiteral(".png"));
    }
};

class T : public QObject {
    Q_OBJECT
private slots:
    void erases() {
        static const char* names[] = {"handwritten word", "line", "drawn shape", "recognized shape", "text box", "note", "emoji"};
        int all = 0, found = 0;
        Sheet missed, sheet;
        for (int k = 0; k < 7; ++k) {
            QRandomGenerator r(seed(quint32(k)));
            int ok = 0;
            constexpr int each = 200;
            for (int i = 0; i < each; ++i) {
                Document d;
                ObjectPtr o;
                QVector<QPointF> below;
                const QPointF at(uniform(r, -500, 500), uniform(r, -500, 500));
                const auto drawn = [&](const QVector<QPointF>& p) { below = p; return add(d, strokeObject(p)); };
                switch (k) {
                case 0: o = drawn(drawNegative(i % 2 ? Negative::LatinWord : Negative::ArabicWord, r).points); break;
                case 1: o = drawn(drawShape(Truth::Line, r).points); break;
                case 2: o = drawn(drawShape(Truth(int(Truth::Circle) + r.bounded(9)), r).points); break;
                case 3: o = add(d, *shape(ShapeKind(r.bounded(3)), at, {uniform(r, 30, 400), uniform(r, 30, 300)})); break;
                case 4: o = add(d, *textBox(at, QStringLiteral("Some words"), float(uniform(r, 10, 50)))); break;
                case 5: o = add(d, *note(at, QStringLiteral("Note"))); break;
                default: o = add(d, *emoji(at)); break;
                }
                const QRectF b = worldBounds(*o);
                double angle = chanceAngle(r, b);
                // A single line is crossed out across its direction.
                if (k == 1) angle = geo::degrees(std::atan2(below.last().y() - below.first().y(), below.last().x() - below.first().x())) + uniform(r, 40, 140);
                const auto s = drawScribble(b, angle, r);
                const auto hit = scribble(d, s);
                if (hit) QCOMPARE(*hit, QVector<ObjectId>{o->id});
                ok += hit.has_value();
                if (!hit) missed.add(s, below);
                if (i < 18) sheet.add(s, below);
            }
            all += each; found += ok;
            qInfo("%-22s %5.1f %% erased", names[k], 100.0 * ok / each);
        }
        qInfo("scribbles: %.2f %% of %d", 100.0 * found / all, all);
        sheet.save(QStringLiteral("scribbles"));
        missed.save(QStringLiteral("scribbles-missed"));
        QVERIFY(found >= .95 * all);
    }
    void leavesWritingAndShading() {
        Sheet sheet, bad;
        int groupAll[2] = {}, groupWrong[2] = {};
        for (int k = 0; k < int(Negative::Count); ++k) {
            QRandomGenerator r(seed(50 + quint32(k)));
            int wrong = 0;
            constexpr int each = 500;
            for (int i = 0; i < each; ++i) {
                Document d;
                const auto n = drawNegative(Negative(k), r);
                add(d, strokeObject(n.below));
                const bool hit = scribble(d, n.points).has_value();
                wrong += hit;
                if (hit) bad.add(n.points, n.below);
                if (i < 14) sheet.add(n.points, n.below);
            }
            const int g = k >= int(Negative::Underline);
            groupAll[g] += each; groupWrong[g] += wrong;
            qInfo("%-22s %5.1f %% taken for erasing", wbtest::name(Negative(k)), 100.0 * wrong / each);
        }
        sheet.save(QStringLiteral("negatives"));
        bad.save(QStringLiteral("negatives-wrong"));
        qInfo("writing: %.2f %% of %d; underlining and shading: %.2f %% of %d", 100.0 * groupWrong[0] / groupAll[0], groupAll[0],
              100.0 * groupWrong[1] / groupAll[1], groupAll[1]);
        for (int g = 0; g < 2; ++g) QVERIFY(groupWrong[g] <= .01 * groupAll[g]);
    }
    // Quick scribbles of a few strokes, thorough ones, and what must stay, at every sensitivity.
    void sensitivity() {
        constexpr ScribbleSensitivity levels[]{ScribbleSensitivity::Low, ScribbleSensitivity::Normal, ScribbleSensitivity::High};
        constexpr int each = 300;
        double quick[3] = {}, thorough[3] = {}, writing[3] = {}, shading[3] = {};
        for (int l = 0; l < 3; ++l) {
            QRandomGenerator r(seed(120));
            for (int i = 0; i < each; ++i) {
                Document d;
                const auto word = drawNegative(i % 2 ? Negative::LatinWord : Negative::ArabicWord, r).points;
                const QRectF b = worldBounds(*add(d, strokeObject(word)));
                thorough[l] += scribble(d, drawScribble(b, chanceAngle(r, b), r), Texture::Pen, levels[l]).has_value();
                Document e;
                add(e, strokeObject(word));
                const int sweeps = 5 + r.bounded(2);
                QVector<QPointF> path;                     // along the word, a little wider than it
                for (int k = 0; k <= sweeps; ++k)
                    path << b.center() + QPointF((k % 2 ? .55 : -.55) * b.width() * uniform(r, .9, 1.1), (k / double(sweeps) - .5) * b.height());
                quick[l] += scribble(e, byHand(geo::resampled(path, 24 * sweeps), std::hypot(b.width(), b.height()), .005, .01, r, false), Texture::Pen, levels[l]).has_value();
            }
            for (int k = 0; k < int(Negative::Count); ++k) for (int i = 0; i < each; ++i) {
                Document d;
                const auto n = drawNegative(Negative(k), r);
                add(d, strokeObject(n.below));
                (k < int(Negative::Underline) ? writing : shading)[l] += scribble(d, n.points, Texture::Pen, levels[l]).has_value();
            }
            quick[l] /= each; thorough[l] /= each; writing[l] /= 4 * each; shading[l] /= (int(Negative::Count) - 4) * each;
            qInfo("%s: quick %.1f %%, thorough %.1f %% erased; writing %.2f %%, underlining and shading %.2f %% taken for erasing",
                  l == 0 ? "low" : l == 1 ? "normal" : "high", 100 * quick[l], 100 * thorough[l], 100 * writing[l], 100 * shading[l]);
        }
        QVERIFY(quick[2] > .85 && quick[2] > quick[1] + .2 && quick[1] >= quick[0]);
        QVERIFY(thorough[0] > .85 && thorough[1] > .95 && thorough[2] > .95);
        QVERIFY(writing[0] <= .001 && writing[1] <= .01 && writing[2] <= .02);
        QVERIFY(shading[0] <= shading[1] && shading[1] <= .01 && shading[2] <= .05);
    }
    void sparesPicturesAndPages() {
        QRandomGenerator r(seed(90));
        for (int i = 0; i < 300; ++i) {
            Document d;
            AssetMap assets;
            const auto picture = add(d, *image({0, 0}, assets, {200, 120}));
            const auto page = i % 2 ? add(d, *pdfPage({0, 0}, assets)) : picture;
            const auto word = i % 3 ? add(d, *stroke({-60, 0}, {60, 5})) : nullptr;
            const auto hit = scribble(d, drawScribble(i % 5 ? worldBounds(*picture) : worldBounds(*page), uniform(r, 0, 180), r));
            if (!word) QVERIFY(!hit);
            if (hit) QCOMPARE(*hit, QVector<ObjectId>{word->id});
        }
    }
    void details() {
        QRandomGenerator r(seed(91));
        Document d;
        const auto a = add(d, *stroke({-60, 0}, {60, 0})), far = add(d, *stroke({300, 0}, {400, 0}));
        const auto partly = add(d, *stroke({0, 0}, {400, 0}));
        const auto turnedNote = add(d, *rotated(note({0, 1000}, QStringLiteral("x")), 45, {0, 1000}));
        const auto path = drawScribble({-70, -40, 140, 80}, 10, r);
        QVERIFY(!scribble(d, path, Texture::Highlighter));
        const auto hit = scribble(d, path);
        QVERIFY(hit);
        // The highlighter line itself is older ink in the same place.
        QVERIFY(hit->contains(a->id) && !hit->contains(far->id) && !hit->contains(partly->id));
        QVERIFY(!scribble(d, drawScribble({5000, 5000, 100, 50}, 0, r)));                    // nothing there
        const auto n = scribble(d, drawScribble(worldBounds(*turnedNote), 0, r));
        QVERIFY(n && n->contains(turnedNote->id));
        // Newer objects stay
        const auto s = add(d, strokeObject(drawScribble({-70, 1940, 140, 80}, 0, r)));
        add(d, *stroke({-50, 1980}, {50, 1980}));
        QVERIFY(!ScribbleDetector().detect(*s, d));
        QVERIFY(!ScribbleDetector().detect(*note({0, 0}, {}), d));                          // not a stroke
        QVERIFY(!ScribbleDetector().detect(strokeObject({{1, 1}}), d));
    }
private:
    static double chanceAngle(QRandomGenerator& r, const QRectF& b) {
        // Along the longer side, across it, or anything between
        const double along = b.width() >= b.height() ? 0 : 90;
        return r.generateDouble() < .6 ? along + uniform(r, -20, 20) : uniform(r, 0, 180);
    }
};
QTEST_GUILESS_MAIN(T)
#include "test_scribble.moc"
