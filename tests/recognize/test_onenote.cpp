// The same drawings, once in OneNote (version 16.0.20625, with a simulated pen) and once here. onenote.json has
// the drawn points and what OneNote made of them; "after" is where the pen was moved while still held down.
#include "RecognizeGeometry.h"
#include "ShapeFit.h"
#include "ShapeRecognizer.h"
#include <QFile>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTest>
using namespace wb;
using namespace wb::geo;
using fit::Kind;

// OneNote's own mistakes and limits, where doing something else is better on purpose
static const QHash<QString, QString> different{
    {"2 star 6", "six points become five"}, {"2 plus outline", "a plus becomes a star"}, {"2 octagon", "becomes a hexagon"},
    {"10 heptagon", "becomes a hexagon"}, {"2 spiral", "a spiral becomes a circle"}, {"8 half disc", "becomes an ellipse"}, {"2 double arrow", "not known to OneNote"},
    {"8 arrow barb order", "not known to OneNote"}, {"8 arrow head first", "not known to OneNote"}, {"10 star fat", "not known to OneNote"},
    {"5 arrow 20/8", "too small for OneNote"}, {"5 arrow 40/12", "too small for OneNote"}, {"5 circle r4", "too small for OneNote"},
    {"5 circle r7", "too small for OneNote"}, {"5 square r4", "too small for OneNote"}, {"5 line 12px", "too small for OneNote"},
    {"8 trap light", "a trapezoid becomes a square"}, {"8 trap one side", "a trapezoid becomes a square"}, {"9 trap 16", "a trapezoid becomes a square"}};

static QPointF point(const QJsonValue& v) { return {v[0].toDouble(), v[1].toDouble()}; }
static Points points(const QJsonValue& v) { Points p; for (const auto& q : v.toArray()) p << point(q); return p; }
static QString kindName(Kind k) {
    static const char* n[] = {"ink", "line", "arrow", "arrow", "circle", "ellipse", "triangle", "four", "four", "four", "four",
                              "pentagon", "hexagon", "star", "heart"};
    return QLatin1StringView(n[int(k)]);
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

class T : public QObject {
    Q_OBJECT
private slots:
    void sameAsOneNote() {
        QFile f(QFINDTESTDATA("onenote.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto all = QJsonDocument::fromJson(f.readAll()).array();
        QVERIFY(all.size() > 200);
        const ShapeRecognizer recognizer;
        QImage sheet(18 * 105, (int(all.size()) / 18 + 1) * 105, QImage::Format_RGB32);
        sheet.fill(Qt::white);
        QPainter p(&sheet);
        p.setRenderHint(QPainter::Antialiasing);
        int n = 0, wrong = 0, far = 0, compared = 0;
        QVector<double> offs;
        for (const auto& v : all) {
            const QString name = QString::number(v[u"batch"].toInt()) + u' ' + v[u"name"].toString(), kind = v[u"kind"].toString();
            const Points drawn = points(v[u"drawn"]);
            auto r = recognizer.recognize(drawn, {}, 0, {});
            const QString mine = r ? kindName(fit::best(drawn, 0, {}).kind) : QStringLiteral("ink");
            if (r && v[u"after"].isArray()) r = recognizer.adjust(*r, drawn.last(), point(v[u"after"]), false);
            Points theirs = points(v[u"corners"]);
            if (v[u"radii"].isArray())
                for (int i = 0; i < 120; ++i)
                    theirs << point(v[u"centre"]) + turned({v[u"radii"][0].toDouble() * std::cos(i * .05236), v[u"radii"][1].toDouble() * std::sin(i * .05236)}, v[u"angle"].toDouble());
            const QPointF m = QPolygonF(drawn).boundingRect().center();
            const double s = std::min(1.0, 85 / std::max(1.0, diagonal(drawn) * .75));
            p.save();
            p.translate(n % 18 * 105 + 52, n / 18 * 105 + 52); p.scale(s, s); p.translate(-m);
            const auto pen = [&](QColor c, double w) { QPen q(c, w); q.setCosmetic(true); p.setPen(q); };
            pen(Qt::lightGray, 1); p.drawPolyline(QPolygonF(drawn));
            pen(QColor(0, 120, 255), 2.5); if (kind == u"line" || kind == u"arrow" || kind == u"heart") p.drawPolyline(QPolygonF(theirs)); else p.drawPolygon(QPolygonF(theirs));
            pen(Qt::red, 1); if (r) { if (r->shape.kind == ShapeKind::Line) p.drawPolyline(QPolygonF(outline(*r))); else p.drawPolygon(QPolygonF(outline(*r))); }
            p.restore();
            ++n;
            if (different.contains(name)) continue;
            const bool round = (mine == u"circle" || mine == u"ellipse") && (kind == u"circle" || kind == u"ellipse");
            if (mine != kind && !round) { ++wrong; qInfo("%-28s here %-9s OneNote %s", qPrintable(name), qPrintable(mine), qPrintable(kind)); continue; }
            if (!r) continue;
            // Every corner of OneNote's shape against this one
            const Points o = outline(*r);
            double off = 0;
            for (const auto& q : theirs) off = std::max(off, outlineDistance(q, o, r->shape.kind != ShapeKind::Line));
            off /= diagonal(theirs);
            offs << off;
            ++compared;
            if (off > .06) { ++far; qInfo("%-28s %-9s corners %.3f of the size away", qPrintable(name), qPrintable(mine), off); }
        }
        p.end();
        if (const QString dir = qEnvironmentVariable("WB_SHEETS"); !dir.isEmpty()) sheet.save(dir + QStringLiteral("/onenote.png"));
        std::sort(offs.begin(), offs.end());
        qInfo("%d drawings: %d of another kind, %d of %d placed differently, median %.3f", n, wrong, far, compared, offs[offs.size() / 2]);
        QVERIFY(wrong <= .03 * n);
        QVERIFY(far <= .06 * n);
    }
};
QTEST_GUILESS_MAIN(T)
#include "test_onenote.moc"
