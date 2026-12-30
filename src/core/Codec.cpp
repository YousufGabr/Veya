// CBOR encoding. The decoder treats its input as hostile: every count and number is checked before use.
#include "Model.h"
#include <QCborArray>
#include <QCborValue>
#include <QtEndian>
#include <cmath>
#include <cstring>

namespace wb {
namespace {

enum Key { KType, KId, KZ, KX, KY, KRotation, KCreated, KModified, KRevision, KData };
enum DataKey { DTexture, DColor, DThickness, DPoints, DKind, DVertices, DHeadStart, DHeadEnd, DRings, DGrainX,
               DGrainY, DWidth, DHeight, DRuns, DFill, DCode, DSize, DAsset, DPixelW, DPixelH, DPage, DAutoWidth,
               DGrainPressure, DLineStyle };
enum RunKey { RText, RFamily, RSize, RFlags, RColor };
constexpr int UnknownData = -1;   // where Object::unknown keeps unknown keys of the data map

constexpr qsizetype MaxInput = 256 * 1024 * 1024, MaxPoints = 2'000'000, MaxRings = 100'000, MaxRuns = 100'000,
                    MaxText = 1'000'000, MaxKey = 256;
constexpr double MaxLocal = 1e7, MaxOrigin = 1e12;

struct Bad { const char* what; };   // thrown and caught inside this file only

double num(const QCborValue& v, double lo, double hi, const char* what) {
    const double d = v.isInteger() ? double(v.toInteger()) : v.isDouble() ? v.toDouble() : NAN;
    if (!std::isfinite(d) || d < lo || d > hi) throw Bad{what};
    return d;
}
qint64 integer(const QCborValue& v, qint64 lo, qint64 hi, const char* what) {
    if (!v.isInteger() || v.toInteger() < lo || v.toInteger() > hi) throw Bad{what};
    return v.toInteger();
}
QString text(const QCborValue& v, qsizetype max, const char* what) {
    if (!v.isString()) throw Bad{what};
    QString s = v.toString();
    if (s.size() > max) throw Bad{what};
    return s;
}
QRgb color(const QCborValue& v) { return QRgb(integer(v, 0, 0xffffffffLL, "color")) | 0xff000000; }

template <class T> QByteArray packed(const T* p, qsizetype n) {   // little endian
    QByteArray b(n * qsizetype(sizeof(T)), Qt::Uninitialized);
    qToLittleEndian<T>(p, n, b.data());
    return b;
}
template <class T> QVector<T> unpacked(const QCborValue& v, qsizetype group, qsizetype maxGroups, const char* what) {
    if (!v.isByteArray()) throw Bad{what};
    const QByteArray b = v.toByteArray();
    const qsizetype unit = group * qsizetype(sizeof(T));
    if (b.size() % unit || b.size() / unit > maxGroups) throw Bad{what};
    QVector<T> out(b.size() / qsizetype(sizeof(T)));
    qFromLittleEndian<T>(b.constData(), out.size(), out.data());
    for (T x : out) if (!std::isfinite(x) || std::abs(double(x)) > MaxLocal) throw Bad{what};
    return out;
}

QByteArray points(const QVector<QPointF>& v) {
    QVector<double> d; d.reserve(v.size() * 2);
    for (const auto& p : v) d << p.x() << p.y();
    return packed(d.constData(), d.size());
}
QVector<QPointF> toPoints(const QCborValue& v, qsizetype max, const char* what) {
    const auto d = unpacked<double>(v, 2, max, what);
    QVector<QPointF> out; out.reserve(d.size() / 2);
    for (qsizetype i = 0; i < d.size(); i += 2) out << QPointF(d[i], d[i + 1]);
    return out;
}

QCborArray runs(const QVector<TextRun>& v) {
    QCborArray a;
    for (const auto& r : v)
        a << QCborMap{{RText, r.text}, {RFamily, r.family}, {RSize, double(r.size)},
                      {RFlags, int(r.bold) | int(r.italic) << 1 | int(r.underline) << 2}, {RColor, qint64(r.color)}};
    return a;
}
QVector<TextRun> toRuns(const QCborValue& v) {
    if (!v.isArray()) throw Bad{"text"};
    const QCborArray a = v.toArray();
    if (a.size() > MaxRuns) throw Bad{"text"};
    QVector<TextRun> out;
    qsizetype left = MaxText;
    for (const QCborValue& x : a) {
        if (!x.isMap()) throw Bad{"text"};
        const QCborMap m = x.toMap();
        TextRun r;
        r.text = text(m[RText], left, "text"); left -= r.text.size();
        r.family = text(m[RFamily], 256, "font");
        r.size = float(num(m[RSize], 0.01, 10000, "font size"));
        const qint64 f = integer(m[RFlags], 0, 255, "text style");
        r.bold = f & 1; r.italic = f & 2; r.underline = f & 4;
        r.color = color(m[RColor]);
        out << r;
    }
    return out;
}
AssetHash asset(const QCborValue& v) {
    if (!v.isByteArray() || v.toByteArray().size() != 32) throw Bad{"asset"};
    return v.toByteArray();
}
Texture texture(const QCborValue& v) { return Texture(integer(v, 0, 3, "texture")); }
float thickness(const QCborValue& v) { return float(num(v, 0.001, 10000, "thickness")); }
double size(const QCborValue& v) { return num(v, 0, MaxLocal, "size"); }
QPointF grainOffset(const QCborMap& m) { return {num(m[DGrainX], -MaxLocal, MaxLocal, "grain"), num(m[DGrainY], -MaxLocal, MaxLocal, "grain")}; }

bool validKey(const QByteArray& z) {
    if (z.size() > MaxKey) return false;
    for (char c : z) if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) return false;
    return true;
}

QCborMap encodeData(const Object& o) {
    QCborMap m;
    if (const auto* s = o.as<StrokeData>()) {
        QVector<float> f; f.reserve(s->points.size() * 3);
        for (const auto& p : s->points) f << p.x << p.y << p.pressure;
        m = {{DTexture, int(s->texture)}, {DColor, qint64(s->color)}, {DThickness, double(s->thickness)},
             {DPoints, packed(f.constData(), f.size())}};
        if (!s->grainOffset.isNull()) { m[DGrainX] = s->grainOffset.x(); m[DGrainY] = s->grainOffset.y(); }
    } else if (const auto* h = o.as<ShapeData>()) {
        m = {{DTexture, int(h->texture)}, {DColor, qint64(h->color)}, {DThickness, double(h->thickness)},
             {DKind, int(h->kind)}, {DVertices, points(h->vertices)}, {DHeadStart, h->headStart}, {DHeadEnd, h->headEnd}};
        if (h->style != LineStyle::Solid) m[DLineStyle] = int(h->style);
    } else if (const auto* f = o.as<FragmentData>()) {
        QCborArray a;
        for (const auto& r : f->rings) a << points(r);
        m = {{DTexture, int(f->texture)}, {DColor, qint64(f->color)}, {DRings, a},
             {DGrainX, f->grainOffset.x()}, {DGrainY, f->grainOffset.y()},
             {DGrainPressure, double(f->grainPressure)}};
    } else if (const auto* t = o.as<TextBoxData>()) {
        m = {{DWidth, double(t->width)}, {DHeight, double(t->height)}, {DRuns, runs(t->runs)}, {DAutoWidth, t->autoWidth}};
    } else if (const auto* n = o.as<NoteData>()) {
        m = {{DWidth, n->size.width()}, {DHeight, n->size.height()}, {DFill, qint64(n->fill)}, {DRuns, runs(n->runs)}};
    } else if (const auto* e = o.as<EmojiData>()) {
        m = {{DCode, e->code}, {DSize, double(e->size)}};
    } else if (const auto* i = o.as<ImageData>()) {
        m = {{DAsset, i->asset}, {DWidth, i->size.width()}, {DHeight, i->size.height()},
             {DPixelW, i->pixels.width()}, {DPixelH, i->pixels.height()}};
    } else if (const auto* p = o.as<PdfPageData>()) {
        m = {{DAsset, p->asset}, {DPage, p->page}, {DWidth, p->size.width()}, {DHeight, p->size.height()}};
    }
    return m;
}

void decodeData(ObjectType type, const QCborMap& m, Object& o) {
    switch (type) {
    case ObjectType::Stroke: {
        StrokeData s{texture(m[DTexture]), color(m[DColor]), thickness(m[DThickness]), {}, {}};
        if (m.contains(int(DGrainX))) s.grainOffset = grainOffset(m);
        const auto f = unpacked<float>(m[DPoints], 3, MaxPoints, "points");
        if (f.isEmpty()) throw Bad{"points"};
        s.points.reserve(f.size() / 3);
        for (qsizetype i = 0; i < f.size(); i += 3) {
            if (f[i + 2] < 0 || f[i + 2] > 1) throw Bad{"pressure"};
            s.points << InkPoint{f[i], f[i + 1], f[i + 2]};
        }
        o.data = std::move(s); break;
    }
    case ObjectType::Shape: {
        ShapeData s;
        s.kind = ShapeKind(integer(m[DKind], 0, 2, "shape"));
        s.vertices = toPoints(m[DVertices], 10000, "shape");
        const auto n = s.vertices.size();
        if (s.kind == ShapeKind::Line ? n != 2 : s.kind == ShapeKind::Ellipse ? n != 1 : n < 3) throw Bad{"shape"};
        if (s.kind == ShapeKind::Ellipse && (s.vertices[0].x() < 0 || s.vertices[0].y() < 0)) throw Bad{"shape"};
        s.headStart = m[DHeadStart].toBool(); s.headEnd = m[DHeadEnd].toBool();
        s.texture = texture(m[DTexture]); s.color = color(m[DColor]); s.thickness = thickness(m[DThickness]);
        if (m.contains(int(DLineStyle))) s.style = LineStyle(integer(m[DLineStyle], 0, 2, "line style"));
        o.data = std::move(s); break;
    }
    case ObjectType::InkFragment: {
        FragmentData f;
        f.texture = texture(m[DTexture]); f.color = color(m[DColor]);
        f.grainOffset = grainOffset(m);
        if (m.contains(int(DGrainPressure))) f.grainPressure = float(num(m[DGrainPressure], 0, 1, "grain"));
        if (!m[DRings].isArray()) throw Bad{"rings"};
        const QCborArray a = m[DRings].toArray();
        if (a.isEmpty() || a.size() > MaxRings) throw Bad{"rings"};
        qsizetype left = MaxPoints;
        for (const QCborValue& v : a) {
            const auto p = toPoints(v, left, "rings");
            if (p.size() < 3) throw Bad{"rings"};
            left -= p.size();
            f.rings << QPolygonF(p);
        }
        o.data = std::move(f); break;
    }
    case ObjectType::TextBox:
        o.data = TextBoxData{float(size(m[DWidth])), float(size(m[DHeight])), toRuns(m[DRuns]), m[DAutoWidth].toBool()};
        break;
    case ObjectType::Note:
        o.data = NoteData{{size(m[DWidth]), size(m[DHeight])}, color(m[DFill]), toRuns(m[DRuns])};
        break;
    case ObjectType::Emoji: {
        const QString code = text(m[DCode], 64, "emoji");
        if (code.isEmpty()) throw Bad{"emoji"};
        for (QChar c : code)
            if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || c == u'-')) throw Bad{"emoji"};
        o.data = EmojiData{code, float(size(m[DSize]))};
        break;
    }
    case ObjectType::Image:
        o.data = ImageData{asset(m[DAsset]), {size(m[DWidth]), size(m[DHeight])},
                           {int(integer(m[DPixelW], 0, 1'000'000, "pixels")), int(integer(m[DPixelH], 0, 1'000'000, "pixels"))}};
        break;
    case ObjectType::PdfPage:
        o.data = PdfPageData{asset(m[DAsset]), int(integer(m[DPage], 0, 1'000'000, "page")),
                             {size(m[DWidth]), size(m[DHeight])}};
        break;
    }
}

int knownDataKeys(ObjectType) { return DLineStyle; }

QCborMap parseMap(const QByteArray& b) {
    if (b.size() > MaxInput) throw Bad{"size"};
    QCborParserError e;
    const QCborValue v = QCborValue::fromCbor(b, &e);
    if (e.error != QCborError::NoError || !v.isMap() || e.offset != b.size()) throw Bad{"format"};
    return v.toMap();
}

template <class T, class F> Result<T> guarded(const char* what, F f) {
    try { return {f(), {}}; }
    catch (const Bad& b) { return {std::nullopt, QStringLiteral("Damaged %1: %2").arg(QLatin1String(what), QLatin1String(b.what))}; }
}

}  // namespace

QByteArray encodeObject(const Object& o) {
    QCborMap data = encodeData(o), m;
    for (auto it = o.unknown.constBegin(); it != o.unknown.constEnd(); ++it)
        if (it.key() != QCborValue(UnknownData)) m.insert(it.key(), it.value());
    const QCborMap extra = o.unknown.value(UnknownData).toMap();
    for (auto it = extra.constBegin(); it != extra.constEnd(); ++it) data.insert(it.key(), it.value());
    m[KType] = int(o.type());
    m[KId] = o.id.toRfc4122();
    m[KZ] = o.z;
    m[KX] = o.origin.x();
    m[KY] = o.origin.y();
    m[KRotation] = o.rotation;
    m[KCreated] = o.created;
    m[KModified] = o.modified;
    m[KRevision] = qint64(o.revision);
    m[KData] = data;
    return QCborValue(m).toCbor();
}

Result<ObjectPtr> decodeObject(const QByteArray& bytes) {
    return guarded<ObjectPtr>("object", [&]() -> ObjectPtr {
        const QCborMap m = parseMap(bytes);
        Object o;
        const auto type = ObjectType(integer(m[KType], 1, 8, "type"));
        const QByteArray id = m[KId].toByteArray();
        if (id.size() != 16) throw Bad{"id"};
        o.id = QUuid::fromRfc4122(id);
        if (o.id.isNull()) throw Bad{"id"};
        if (!m[KZ].isByteArray() || !validKey(m[KZ].toByteArray())) throw Bad{"order"};
        o.z = m[KZ].toByteArray();
        o.origin = {num(m[KX], -MaxOrigin, MaxOrigin, "position"), num(m[KY], -MaxOrigin, MaxOrigin, "position")};
        o.rotation = num(m[KRotation], -360, 360, "rotation");
        o.created = integer(m[KCreated], 0, 1LL << 53, "time");
        o.modified = integer(m[KModified], 0, 1LL << 53, "time");
        o.revision = quint32(integer(m[KRevision], 0, 0xffffffffLL, "revision"));
        if (!m[KData].isMap()) throw Bad{"data"};
        const QCborMap data = m[KData].toMap();
        decodeData(type, data, o);
        for (auto it = m.constBegin(); it != m.constEnd(); ++it)
            if (!it.key().isInteger() || it.key().toInteger() < 0 || it.key().toInteger() > KData)
                o.unknown.insert(it.key(), it.value());
        QCborMap extra;
        for (auto it = data.constBegin(); it != data.constEnd(); ++it)
            if (!it.key().isInteger() || it.key().toInteger() < 0 || it.key().toInteger() > knownDataKeys(type))
                extra.insert(it.key(), it.value());
        o.unknown.remove(UnknownData);
        if (!extra.isEmpty()) o.unknown.insert(UnknownData, extra);
        return std::make_shared<const Object>(std::move(o));
    });
}

QByteArray encodeStyle(const BoardStyle& s) {
    QCborMap m{{0, qint64(s.background)}, {1, int(s.pattern)}, {2, double(s.spacing)}};
    if (s.opacity > 0) m[3] = double(s.opacity);   // left out if automatic: the bytes, and hashes of them, stay as they were
    return QCborValue(m).toCbor();
}
Result<BoardStyle> decodeStyle(const QByteArray& b) {
    return guarded<BoardStyle>("board style", [&] {
        const QCborMap m = parseMap(b);
        return BoardStyle{color(m[0]), Pattern(integer(m[1], 0, 3, "pattern")), float(num(m[2], 4, 1000, "spacing")),
                          m.contains(3) ? float(num(m[3], 0, 1, "opacity")) : 0.f};
    });
}
QByteArray encodePens(const QVector<PenProfile>& v) {
    QCborArray a;
    for (const auto& p : v)
        a << QCborMap{{0, p.id.toRfc4122()}, {1, p.name}, {2, int(p.texture)}, {3, double(p.thickness)}, {4, qint64(p.color)}};
    return QCborValue(QCborMap{{0, a}}).toCbor();
}
Result<QVector<PenProfile>> decodePens(const QByteArray& b) {
    return guarded<QVector<PenProfile>>("pens", [&] {
        const QCborMap top = parseMap(b);
        const QCborArray a = top[0].toArray();
        if (a.isEmpty() || a.size() > MaxPens) throw Bad{"count"};
        QVector<PenProfile> out;
        for (const QCborValue& v : a) {
            const QCborMap m = v.toMap();
            const QByteArray id = m[0].toByteArray();
            if (id.size() != 16) throw Bad{"id"};
            out << PenProfile{QUuid::fromRfc4122(id), text(m[1], 200, "name"), texture(m[2]), thickness(m[3]), color(m[4])};
        }
        return out;
    });
}

}  // namespace wb
