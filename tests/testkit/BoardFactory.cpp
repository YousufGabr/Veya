#include "BoardFactory.h"
#include "Document.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QImage>
#include <cmath>

using namespace wb;
namespace wbtest {
static ObjectPtr at(QPointF c, decltype(Object::data) d) { Object o; o.origin = c; o.data = std::move(d); return makeObject(std::move(o)); }

ObjectPtr stroke(QPointF a, QPointF b, Texture t, float w, QRgb c) {
    StrokeData s{t, c, w, {}};
    const int n = 24;
    for (int i = 0; i <= n; ++i) {
        const double f = double(i) / n;
        const QPointF p = (b - a) * (f - 0.5);
        s.points << InkPoint{float(p.x()), float(p.y()), float(0.3 + 0.4 * std::sin(f * 3.14159))};
    }
    return at((a + b) / 2, s);
}
ObjectPtr shape(ShapeKind k, QPointF c, QSizeF z, float w, QRgb color) {
    ShapeData s;
    s.kind = k; s.color = color; s.thickness = w;
    const double x = z.width() / 2, y = z.height() / 2;
    if (k == ShapeKind::Line) { s.vertices = {{-x, -y}, {x, y}}; s.headEnd = true; }
    else if (k == ShapeKind::Ellipse) s.vertices = {{x, y}};
    else s.vertices = {{-x, -y}, {x, -y}, {x, y}, {-x, y}};
    return at(c, s);
}
ObjectPtr textBox(QPointF c, const QString& t, float size) {
    return at(c, TextBoxData{float(t.size()) * size * 0.6f + 10, size * 1.4f, {TextRun{t, QStringLiteral("Segoe UI"), size, false, false, false, 0xff202020}}, false});
}
ObjectPtr note(QPointF c, const QString& t) {
    return at(c, NoteData{{200, 200}, 0xfffff2a8, {TextRun{t, QStringLiteral("Segoe UI"), 20, true, false, false, 0xff202020}}});
}
ObjectPtr emoji(QPointF c, const QString& code) { return at(c, EmojiData{code, 64}); }
static AssetHash store(AssetMap& m, const QByteArray& d, const QString& mime) {
    const auto h = QCryptographicHash::hash(d, QCryptographicHash::Sha256);
    m.insert(h, {d, mime});
    return h;
}
ObjectPtr image(QPointF c, AssetMap& m, QSize px, QRgb color) {
    QImage i(px, QImage::Format_RGB32);
    i.fill(color);
    for (int k = 0; k < std::min(px.width(), px.height()); ++k) i.setPixel(k, k, 0xffffffff);
    QByteArray b;
    QBuffer f(&b);
    i.save(&f, "PNG");
    return at(c, ImageData{store(m, b, QStringLiteral("image/png")), px, px});
}
QByteArray samplePdf(int pages) {
    QByteArray out = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    const auto obj = [&](const QByteArray& body) {
        offsets << out.size();
        out += QByteArray::number(offsets.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    QByteArray kids;
    for (int i = 0; i < pages; ++i) kids += QByteArray::number(4 + 2 * i) + " 0 R ";
    obj("<</Type/Catalog/Pages 2 0 R>>");
    obj("<</Type/Pages/Count " + QByteArray::number(pages) + "/Kids[" + kids + "]>>");
    obj("<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>");
    for (int i = 0; i < pages; ++i) {
        obj("<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Resources<</Font<</F1 3 0 R>>>>/Contents "
            + QByteArray::number(5 + 2 * i) + " 0 R>>");
        const QByteArray s = "0.2 0.4 0.8 rg 60 60 200 100 re f 0 g BT /F1 48 Tf 80 600 Td (Sample " + QByteArray::number(i + 1) + ") Tj ET";
        obj("<</Length " + QByteArray::number(s.size()) + ">>stream\n" + s + "\nendstream");
    }
    const auto xref = out.size();
    out += "xref\n0 " + QByteArray::number(offsets.size() + 1) + "\n0000000000 65535 f \n";
    for (auto o : offsets) out += QByteArray::number(o).rightJustified(10, '0') + " 00000 n \n";
    out += "trailer<</Size " + QByteArray::number(offsets.size() + 1) + "/Root 1 0 R>>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    return out;
}
ObjectPtr pdfPage(QPointF c, AssetMap& m) {
    return at(c, PdfPageData{store(m, samplePdf(), QStringLiteral("application/pdf")), 0, {595 * 96 / 72.0, 842 * 96 / 72.0}});
}

ObjectPtr randomObject(QRandomGenerator& r, AssetMap* assets) {
    const auto u = [&](double lo, double hi) { return lo + r.generateDouble() * (hi - lo); };
    const QPointF c(u(-5000, 5000), u(-5000, 5000));
    const QRgb color = 0xff000000 | (r.generate() & 0xffffff);
    ObjectPtr o;
    switch (r.bounded(assets ? 8 : 6)) {
    case 0: {
        StrokeData s{Texture(r.bounded(4)), color, float(u(1, 30)), {}};
        if (s.texture == Texture::Pencil) s.grainOffset = {u(-500, 500), u(-500, 500)};
        double x = 0, y = 0;
        for (int i = 0, n = 1 + r.bounded(60); i < n; ++i) { x += u(-15, 20); y += u(-15, 15); s.points << InkPoint{float(x), float(y), float(u(0, 1))}; }
        Object q; q.origin = c; q.data = s; o = recentred(std::move(q)); break;
    }
    case 1: o = shape(ShapeKind(r.bounded(3)), c, {u(5, 400), u(5, 400)}, float(u(1, 20)), color); break;
    case 2: {
        FragmentData f;
        const double w = u(5, 100), h = u(5, 100);
        f.rings = {QPolygonF{{-w, -h}, {w, -h}, {w, h}, {-w, h}}, QPolygonF{{-w / 2, -h / 2}, {w / 2, -h / 2}, {0, h / 2}}};
        f.color = color; f.texture = Texture(r.bounded(4)); f.grainOffset = {u(-50, 50), u(-50, 50)}; f.grainPressure = float(u(0, 1));
        o = at(c, f); break;
    }
    case 3: o = textBox(c, QStringLiteral("Text %1 \u0645\u0631\u062d\u0628\u0627").arg(r.bounded(1000)), float(u(8, 60))); break;
    case 4: o = note(c, QStringLiteral("Note\n%1").arg(r.bounded(1000))); break;
    case 5: o = emoji(c, QStringLiteral("1f60%1").arg(r.bounded(10))); break;
    case 6: o = image(c, *assets, {8 + r.bounded(60), 8 + r.bounded(60)}, color); break;
    default: o = pdfPage(c, *assets); break;
    }
    return r.bounded(3) ? o : rotated(o, u(0, 360), c);
}

BoardSnapshot oneOfEach(AssetMap& m) {
    BoardSnapshot b;
    b.boardId = newId();
    b.title = QStringLiteral("One of each");
    QVector<ObjectPtr> v;
    int row = 0;
    for (Texture t : {Texture::Pen, Texture::Ink, Texture::Pencil, Texture::Highlighter})
        v << stroke({0, 40.0 * row}, {300, 40.0 * row++ + 20}, t, t == Texture::Highlighter ? 20.f : 6.f, t == Texture::Highlighter ? 0xffffe600 : 0xff1040a0);
    v << shape(ShapeKind::Line, {450, 40}, {200, 80}) << shape(ShapeKind::Polygon, {450, 160}, {160, 90}, 5, 0xffc02020)
      << shape(ShapeKind::Ellipse, {650, 100}, {140, 90}, 4, 0xff108040);
    FragmentData f;
    f.rings = {QPolygonF{{-40, -30}, {40, -30}, {40, 30}, {-40, 30}}, QPolygonF{{-15, -10}, {15, -10}, {0, 12}}};
    f.color = 0xff8030a0;
    v << at({800, 100}, f) << textBox({150, 260}, QStringLiteral("Hello \u0645\u0631\u062d\u0628\u0627")) << note({450, 380}, QStringLiteral("A sticky note"))
      << emoji({650, 300}) << image({800, 300}, m) << pdfPage({1400, 400}, m);
    for (int i = 0; i < 3; ++i) v << rotated(v[4 + i * 2], 30, v[4 + i * 2]->origin + QPointF(0, 500));
    QByteArray z;
    for (auto& o : v) {
        Object q = *o;
        q.id = newId(); q.z = z = Document::zBetween(z, {}); q.created = q.modified = 1766620800000; q.revision = 1;
        o = makeObject(std::move(q));
    }
    b.objects = v;
    return b;
}

BoardSnapshot handwriting(int strokes, quint32 seed) {
    QRandomGenerator r(seed);
    const auto u = [&](double lo, double hi) { return lo + r.generateDouble() * (hi - lo); };
    BoardSnapshot b;
    b.boardId = newId();
    b.title = QStringLiteral("Handwriting");
    b.objects.reserve(strokes);
    QByteArray z;
    const int perRow = std::max(1, int(std::sqrt(strokes * 4.0)));
    for (int i = 0; i < strokes; ++i) {
        StrokeData s{Texture::Pen, 0xff202020, 3, {}};
        const double w = u(0.15, 0.5), h = u(8, 18), slope = u(-1, 1);
        for (int k = 0; k < 40; ++k)
            s.points << InkPoint{float(k * 0.8), float(std::sin(k * w) * h + k * slope * 0.2), float(0.5 + 0.3 * std::sin(k * 0.3))};
        Object o;
        o.origin = {(i % perRow) * 42.0, (i / perRow) * 60.0};
        o.z = z = Document::zBetween(z, {});
        o.created = o.modified = 1766620800000; o.revision = 1;
        o.data = std::move(s);
        b.objects << recentred(std::move(o));
    }
    return b;
}
bool same(const Object& a, const Object& b) { return encodeObject(a) == encodeObject(b); }
}  // namespace wbtest
