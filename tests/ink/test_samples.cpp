// Example pictures for the user to look at. Written to tests/ink/samples only with WB_UPDATE_REFERENCES set.
#include "InkTest.h"
using namespace inktest;

class T : public QObject {
    Q_OBJECT
    ink::Geometry g;
    static void save(const QImage& i, const char* name) {
        const QString dir = qEnvironmentVariableIsSet("WB_UPDATE_REFERENCES") ? QStringLiteral(SAMPLES) : QDir::tempPath();
        QVERIFY(i.save(dir + QLatin1Char('/') + QLatin1String(name)));
        if (!qEnvironmentVariableIsSet("WB_UPDATE_REFERENCES")) QFile::remove(dir + QLatin1Char('/') + QLatin1String(name));
    }
    static QImage paper(int w, int h, double zoom) { QImage i(int(w * zoom), int(h * zoom), QImage::Format_RGB32); i.fill(0xffffffff); return i; }
    static void label(QPainter& p, QPointF at, const QString& s) { p.setPen(QColor(110, 110, 110)); p.setFont(QFont(QStringLiteral("Segoe UI"), 8)); p.drawText(at, s); }
    static ObjectPtr centred(const ObjectPtr& o, QPointF at) { return moved(o, at - o->origin); }
    static constexpr const char* Names[] = {"Normal pen", "Ink", "Pencil", "Highlighter"};
    static ObjectPtr marker(float w, double pressure, QRgb c) {
        ink::StrokeBuilder b;
        b.begin(pen(Texture::Highlighter, w, c), 1);
        for (int i = 0; i <= 120; ++i) b.add({{i * 2.0, 6 * std::sin(i * 0.03)}, pressure, true, i * 5000});
        return b.finish();
    }
private slots:
    void textures() {
        QImage img = paper(1000, 560, 2);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(2, 2);
        const double pressure[] = {0.15, 0.5, 0.9};
        const char* words[] = {"light", "middle", "strong"};
        const QRgb colors[] = {0xff1a1a1a, 0xff1040a0, 0xff303030, 0xffffe600};
        for (int t = 0; t < 4; ++t) {
            label(p, {12, 30 + t * 135.0}, QLatin1String(Names[t]));
            for (int k = 0; k < 3; ++k) {
                const QPointF at(110 + k * 300, 70 + t * 135.0);
                label(p, at + QPointF(0, -46), QLatin1String(words[k]));
                if (t == 3) paint(p, g, *centred(written(Texture::Pen, 3, 1.5, 1, 0.5, 0xff1a1a1a), at + QPointF(120, 10)));
                const float w = t == 3 ? 24 : t == 2 ? 7 : 5;
                auto o = t == 3 ? marker(w, pressure[k], colors[t]) : written(Texture(t), w, 1.5, 1, pressure[k], colors[t]);
                paint(p, g, *centred(o, at + QPointF(120, 10)));
            }
        }
        p.end();
        save(img, "textures.png");
    }
    void pressureWithinALine() {
        QImage img = paper(700, 330, 2);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(2, 2);
        for (int t = 0; t < 4; ++t) {
            ink::StrokeBuilder b;
            b.begin(pen(Texture(t), 14, t == 3 ? 0xffffe600 : 0xff1a1a1a), 1);
            for (int i = 0; i <= 300; ++i) b.add({{120 + i * 1.8, 45 + t * 80 + 14 * std::sin(i * 0.04)}, i / 300.0, true, i * 8000});
            label(p, {12, 50 + t * 80.0}, QLatin1String(Names[t]));
            paint(p, g, *b.finish());
        }
        p.end();
        save(img, "pressure-from-light-to-strong.png");
    }
    void erasing() {
        QImage img = paper(700, 420, 2);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(2, 2);
        const auto wipe = [&](const ObjectPtr& o, const QVector<QPointF>& path, double r) {
            const auto left = g.erase(o, path, r);
            QVERIFY(left);
            static const QRgb colors[] = {0xffc02020, 0xff2060c0, 0xff108040, 0xffc08000, 0xff8030a0, 0xff208090};
            int k = 0;
            for (const auto& q : *left) paint(p, g, *recolored(q, colors[k++ % 6]));
        };
        label(p, {12, 20}, QStringLiteral("Each color is one separate piece"));
        wipe(centred(written(Texture::Pen, 7, 1.8), {180, 80}), {{60, 60}, {140, 95}, {330, 70}}, 7);
        wipe(rotated(wbtest::stroke({380, 80}, {660, 80}, Texture::Highlighter, 60), 8, {520, 80}), {{430, 70}, {480, 90}, {500, 70}}, 9);
        wipe(rotated(wbtest::shape(ShapeKind::Polygon, {120, 270}, {150, 110}, 9), 20, {120, 270}), {{20, 280}, {220, 250}}, 14);
        wipe(wbtest::shape(ShapeKind::Ellipse, {350, 270}, {160, 120}, 9), {{350, 180}, {340, 360}}, 12);
        wipe(wbtest::shape(ShapeKind::Line, {570, 270}, {180, 90}, 10), {{560, 200}, {575, 340}}, 12);
        p.end();
        save(img, "erasing.png");
    }
    void details() {      // sharp turns and shapes, 6 times enlarged
        QImage img = paper(210, 110, 6);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(6, 6);
        StrokeData z{Texture::Pen, 0xff1a1a1a, 6, {{0, 0, 0.4f}, {30, 25, 0.6f}, {4, 30, 0.5f}, {38, 34, 0.8f}, {10, 36, 0.3f}, {12, 60, 0.5f}}};
        Object o; o.origin = {10, 15}; o.data = z;
        paint(p, g, o);
        paint(p, g, *centred(written(Texture::Ink, 4, 0.45, 1, 0.6), {75, 35}));
        paint(p, g, *centred(written(Texture::Pencil, 4, 0.45, 1, 0.5), {75, 82}));
        paint(p, g, *wbtest::shape(ShapeKind::Polygon, {135, 30}, {40, 30}, 4, 0xffc02020));
        paint(p, g, *wbtest::shape(ShapeKind::Line, {135, 80}, {50, 20}, 3, 0xff108040));
        paint(p, g, *wbtest::shape(ShapeKind::Ellipse, {185, 30}, {34, 40}, 3, 0xff1040a0));
        StrokeData dot{Texture::Pencil, 0xff303030, 14, {{0, 0, 0.5f}}};
        o.origin = {185, 80}; o.data = dot;
        paint(p, g, o);
        p.end();
        save(img, "details.png");
    }
};
WB_TEST_MAIN(T)
#include "test_samples.moc"
