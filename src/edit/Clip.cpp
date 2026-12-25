#include "Clip.h"
#include "EditGeometry.h"
#include <QCborArray>
#include <QCborMap>
#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QTextDocument>
#include <algorithm>
#include <cmath>

namespace wb::edit {
namespace {

constexpr int Version = 1;
constexpr qsizetype MaxClip = 512 * 1024 * 1024, MaxObjects = 200'000, MaxAssets = 10'000;
constexpr double MaxSide = 4096;
const QString ImageMime = QStringLiteral("application/x-qt-image"), TextMime = QStringLiteral("text/plain");

AssetHash assetOf(const Object& o) {
    if (const auto* i = o.as<ImageData>()) return i->asset;
    if (const auto* p = o.as<PdfPageData>()) return p->asset;
    return {};
}
bool suits(const Object& o, const QString& mime) {
    return o.type() == ObjectType::PdfPage ? mime == u"application/pdf" : mime.startsWith(u"image/");
}

class Memory final : public IAssetStore {     // the copied files, independent of the board
public:
    explicit Memory(AssetMap m) : m_map(std::move(m)) {}
    AssetHash put(const QByteArray& data, const QString& mime) override {
        const AssetHash h = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        const QMutexLocker lock(&m_mutex);
        m_map.insert(h, {data, mime});
        return h;
    }
    QByteArray get(const AssetHash& h) const override { const QMutexLocker l(&m_mutex); return m_map.value(h).first; }
    QString mime(const AssetHash& h) const override { const QMutexLocker l(&m_mutex); return m_map.value(h).second; }
private:
    mutable QMutex m_mutex;
    AssetMap m_map;
};

const QVector<TextRun>* runsOf(const Object& o) {
    if (const auto* t = o.as<TextBoxData>()) return &t->runs;
    if (const auto* n = o.as<NoteData>()) return &n->runs;
    return nullptr;
}

void drawInk(QPainter& p, const Object& o, bool dark, const IInkGeometry& ink) {
    QRgb color = 0;
    Texture texture = Texture::Pen;
    std::visit([&](const auto& d) { if constexpr (requires { d.texture; }) { color = d.color; texture = d.texture; } }, o.data);
    QPainterPath path;
    for (const auto& r : texture == Texture::Pencil ? ink.grainOutline(o, 100'000) : ink.outline(o, 0.1)) {
        path.addPolygon(r);
        path.closeSubpath();
    }
    if (texture == Texture::Highlighter) p.setCompositionMode(dark ? QPainter::CompositionMode_Lighten : QPainter::CompositionMode_Darken);
    p.fillPath(path, QColor(texture == Texture::Highlighter ? highlighterOn(color, dark) : color));
}

std::unique_ptr<QMimeData>& testClipboard() {
    static std::unique_ptr<QMimeData> data;
    return data;
}
bool usesTestClipboard() { return QStandardPaths::isTestModeEnabled() && !qEnvironmentVariableIsSet("WB_SYSTEM_CLIPBOARD"); }

}  // namespace

QByteArray encodeClip(const Clip& c) {
    QCborArray objects;
    QCborMap assets;
    for (const auto& o : c.objects) objects << encodeObject(*o);
    for (auto it = c.assets.cbegin(); it != c.assets.cend(); ++it) assets[QCborValue(it.key())] = QCborArray{it->second, it->first};
    return QCborValue(QCborMap{{0, Version}, {1, objects}, {2, assets}}).toCbor();
}

Result<Clip> decodeClip(const QByteArray& bytes) {
    const auto bad = [](const char* what) { return Result<Clip>{std::nullopt, QStringLiteral("Damaged clipboard data: %1").arg(QLatin1String(what))}; };
    if (bytes.isEmpty() || bytes.size() > MaxClip) return bad("size");
    QCborParserError e;
    const QCborValue v = QCborValue::fromCbor(bytes, &e);
    if (e.error != QCborError::NoError || e.offset != bytes.size() || !v.isMap()) return bad("format");
    const QCborMap m = v.toMap();
    if (m[0] != QCborValue(Version)) return bad("version");
    if (!m[1].isArray() || !m[2].isMap()) return bad("content");
    const QCborArray objects = m[1].toArray();
    const QCborMap assets = m[2].toMap();
    if (objects.isEmpty() || objects.size() > MaxObjects || assets.size() > MaxAssets) return bad("count");
    Clip c;
    for (auto it = assets.cbegin(); it != assets.cend(); ++it) {
        const QCborArray a = it.value().toArray();
        if (!it.key().isByteArray() || a.size() != 2 || !a[0].isString() || !a[1].isByteArray()) return bad("file");
        const QByteArray hash = it.key().toByteArray(), data = a[1].toByteArray();
        const QString mime = a[0].toString();
        if (mime.size() > 64 || (!mime.startsWith(u"image/") && mime != u"application/pdf")) return bad("file type");
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256) != hash) return bad("file content");
        c.assets.insert(hash, {data, mime});
    }
    c.objects.reserve(objects.size());
    for (const QCborValue& x : objects) {
        if (!x.isByteArray()) return bad("object");
        const auto o = decodeObject(x.toByteArray());
        if (!o) return {std::nullopt, o.error};
        const AssetHash h = assetOf(**o.value);
        if (const auto it = c.assets.constFind(h); it != c.assets.constEnd() && !suits(**o.value, it->second)) return bad("file type");
        c.objects << *o.value;
    }
    return {c, {}};
}

QString clipText(const QVector<ObjectPtr>& objects) {
    QVector<ObjectPtr> texts;
    for (const auto& o : objects) if (runsOf(*o)) texts << o;
    std::stable_sort(texts.begin(), texts.end(), [](const auto& a, const auto& b) {
        const QPointF p = worldBounds(*a).topLeft(), q = worldBounds(*b).topLeft();
        return p.y() != q.y() ? p.y() < q.y() : p.x() < q.x();
    });
    QStringList out;
    for (const auto& o : std::as_const(texts)) {
        QString t;
        for (const auto& r : *runsOf(*o)) t += r.text;
        if (!t.isEmpty()) out << t;
    }
    return out.join(u'\n');
}

QImage drawClip(const Clip& c, QRgb background, Services& s) {
    if (c.objects.isEmpty()) return {};
    QRectF area = worldBounds(*c.objects.first());
    for (const auto& o : c.objects) area |= worldBounds(*o);
    const QRectF r = area.adjusted(-16, -16, 16, 16);
    const double scale = std::min(2.0, MaxSide / std::max(r.width(), r.height()));
    QImage image(QSize(qCeil(r.width() * scale), qCeil(r.height() * scale)).expandedTo({1, 1}), QImage::Format_RGB32);
    if (image.isNull()) return {};
    image.fill(background | 0xff000000);
    Memory store(c.assets);
    {
        QPainter p(&image);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.scale(scale, scale);
        p.translate(-r.topLeft());
        for (const auto& o : c.objects) {
            p.save();
            p.setTransform(worldTransform(*o), true);
            if (isInk(o->type())) {
                drawInk(p, *o, isDark(background), *s.ink);
            } else if (runsOf(*o)) {
                if (const auto* n = o->as<NoteData>()) p.fillRect(localBounds(*o), QColor(n->fill));
                p.translate(s.text->topLeft(*o));
                p.scale(s.text->textScale(*o), s.text->textScale(*o));
                s.text->layout(*o)->drawContents(&p);
            } else {
                s.content->paint(p, *o, store);
            }
            p.restore();
        }
    }
    s.content->release(store);
    return image;
}

// ---- ClipData

ClipData::ClipData(Clip c, QRgb background, Services& s) : m_clip(std::move(c)), m_services(&s), m_background(background) {
    setData(clipMime(), encodeClip(m_clip));
    if (const QString t = clipText(m_clip.objects); !t.isEmpty()) setText(t);
}
void ClipData::draw() const {
    if (!m_services) return;
    Services& s = *std::exchange(m_services, nullptr);
    m_image = drawClip(m_clip, m_background, s);
    m_clip = {};
}
void ClipData::finish() { draw(); }
QStringList ClipData::formats() const { return QMimeData::formats() << ImageMime; }
bool ClipData::hasFormat(const QString& f) const { return f == ImageMime || QMimeData::hasFormat(f); }
QVariant ClipData::retrieveData(const QString& mime, QMetaType type) const {
    if (mime != ImageMime) return QMimeData::retrieveData(mime, type);
    draw();
    return m_image;
}

const QMimeData* clipboardData() {
    return usesTestClipboard() ? testClipboard().get() : QGuiApplication::clipboard()->mimeData();
}
void setClipboardData(QMimeData* d) {
    if (usesTestClipboard()) testClipboard().reset(d); else QGuiApplication::clipboard()->setMimeData(d);
}

}  // namespace wb::edit
