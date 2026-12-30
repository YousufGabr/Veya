#include "Reading.h"
#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSemaphore>
#include <QSet>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtEndian>

namespace wb::content {
namespace {
struct Tr { Q_DECLARE_TR_FUNCTIONS(wb::content) };

// Large pictures are decoded one after the other, so that several at once cannot use up the memory.
QSemaphore& pixelBudget() { static QSemaphore s(int(MaxPixels / 1'000'000) + 1); return s; }
struct Budget {
    explicit Budget(QSize s) : n(std::clamp(int(qint64(s.width()) * s.height() / 1'000'000), 0, int(MaxPixels / 1'000'000)) + 1) { pixelBudget().acquire(n); }
    ~Budget() { pixelBudget().release(n); }
    int n;
};

const char* qtName(Format f) {
    switch (f) {
    case Format::Png: return "png";
    case Format::Jpeg: return "jpeg";
    case Format::Bmp: return "bmp";
    case Format::Gif: return "gif";
    case Format::WebP: return "webp";
    default: return "";
    }
}

// The first element of the file. Skips the prolog, which may be long in files from drawing programs.
bool startsWithSvg(const QByteArray& d) {
    QXmlStreamReader x(d);
    while (!x.atEnd())
        if (x.readNext() == QXmlStreamReader::StartElement) return x.name() == u"svg";
    return false;
}

// The first picture of a GIF file is there to its end.
bool gifComplete(const QByteArray& d) {
    const auto u = [&](qsizetype i) { return i < d.size() ? quint8(d[i]) : 0; };
    qsizetype p = 13;
    if (u(10) & 0x80) p += 3 << ((u(10) & 7) + 1);
    const auto skipBlocks = [&] {
        while (p < d.size()) { const int n = u(p); p += n + 1; if (!n) return p <= d.size(); }
        return false;
    };
    while (p < d.size()) {
        const int kind = u(p);
        if (kind == 0x21) { p += 2; if (!skipBlocks()) return false; }
        else if (kind == 0x2c) {
            const int flags = u(p + 9);
            p += 10;
            if (flags & 0x80) p += 3 << ((flags & 7) + 1);
            ++p;
            return skipBlocks();
        } else return false;
    }
    return false;
}

// Decoders fill the missing part of a cut-off file with grey and report success, so look at the file itself.
bool complete(Format f, const QByteArray& d) {
    switch (f) {
    case Format::Png: return d.lastIndexOf("IEND") > 0;
    case Format::Jpeg: {
        // Embedded previews have an end mark too, but they lie before the last start of picture data.
        const auto scan = d.lastIndexOf("\xff\xda");
        return scan > 0 && d.indexOf("\xff\xd9", scan) > 0;
    }
    case Format::Gif: return gifComplete(d);
    case Format::Bmp: {
        if (d.size() < 54) return false;
        const auto* p = reinterpret_cast<const uchar*>(d.constData());
        const quint32 offset = qFromLittleEndian<quint32>(p + 10), header = qFromLittleEndian<quint32>(p + 14);
        if (header < 40) return true;
        const qint64 w = std::abs(qint64(qFromLittleEndian<qint32>(p + 18))), h = std::abs(qint64(qFromLittleEndian<qint32>(p + 22)));
        const int bits = qFromLittleEndian<quint16>(p + 28), packing = qFromLittleEndian<quint32>(p + 30);
        if (packing == 1 || packing == 2) return true;       // run-length: the decoder checks it
        return qint64(offset) + (w * bits + 31) / 32 * 4 * h <= d.size();
    }
    default: return true;
    }
}

QImage read(const QByteArray& d, Format f, QSize pixels, QString* error = nullptr) {
    QBuffer b;
    b.setData(d);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b, qtName(f));
    r.setAutoDetectImageFormat(false);
    r.setAutoTransform(true);
    const QSize own = r.size();
    if (own.isEmpty() || qint64(own.width()) * own.height() > MaxPixels) return {};
    const Budget budget(own);
    const bool turned = r.transformation() & QImageIOHandler::TransformationRotate90;
    const QSize wanted = turned ? pixels.transposed() : pixels;
    if (!wanted.isEmpty() && (wanted.width() < own.width() || wanted.height() < own.height())) r.setScaledSize(wanted);
    QImage i = r.read();
    if (i.isNull()) { if (error) *error = r.errorString(); return {}; }
    const QImage::Format target = i.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32;
    const QColorSpace space = i.colorSpace();
    if (space.isValid() && space != QColorSpace(QColorSpace::SRgb)) {
        const QImage c = i.convertedToColorSpace(QColorSpace::SRgb, target);
        if (!c.isNull()) i = c;
    }
    i.setColorSpace({});
    if (i.format() != target) i.convertTo(target);
    if (!pixels.isEmpty() && i.size() != pixels) i = i.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Comments in the file would otherwise be written into exported files. A copy of the pixels has none.
    if (!i.textKeys().isEmpty()) i = QImage(i.constBits(), i.width(), i.height(), i.bytesPerLine(), i.format()).copy();
    return i;
}

QSvgRenderer* load(QSvgRenderer& r, const QByteArray& safe) {
    r.setOptions(QtSvg::DisableAnimations);
    r.setAnimationEnabled(false);
    return !safe.isEmpty() && r.load(safe) ? &r : nullptr;
}

// Only pictures inside the file, and only plain ones: an SVG inside could link to files again.
bool safePicture(QStringView href) {
    if (!href.startsWith(u"data:", Qt::CaseInsensitive)) return false;
    const auto comma = href.indexOf(u',');
    if (comma < 0 || !href.first(comma).contains(u"base64", Qt::CaseInsensitive)) return false;
    const QByteArray d = QByteArray::fromBase64(href.sliced(comma + 1).toLatin1());
    const Format f = formatOf(d);
    if (f == Format::Unknown || f == Format::Svg || f == Format::Pdf) return false;
    const QSize s = pixelSize(d);
    return !s.isEmpty() && qint64(s.width()) * s.height() <= MaxPixels;
}
bool safeStyle(QStringView v) {
    if (v.contains(u"@import", Qt::CaseInsensitive) || v.contains(u'\\')) return false;
    for (qsizetype i = 0; (i = v.indexOf(u"url", i, Qt::CaseInsensitive)) >= 0; i += 3) {
        qsizetype k = i + 3;
        while (k < v.size() && v[k].isSpace()) ++k;
        if (k >= v.size() || v[k] != u'(') continue;
        ++k;
        while (k < v.size() && (v[k].isSpace() || v[k] == u'"' || v[k] == u'\'')) ++k;
        if (k >= v.size() || v[k] != u'#') return false;
    }
    return true;
}

// How many elements have to be drawn, copies of copies included. Small files can ask for billions.
class DrawingCost {
public:
    void open(const QString& id) {
        const int at = m_open.isEmpty() ? 0 : m_open.last();
        m_parts[at].own += 1;
        if (id.isEmpty()) { m_open << at; return; }
        m_parts.append(Part());
        const int n = int(m_parts.size()) - 1;
        m_parts[at].inner << n;
        if (!m_ids.contains(id)) m_ids.insert(id, n);
        m_open << n;
    }
    void refer(const QString& id) { m_parts[m_open.last()].uses << id; }
    void close() { m_open.removeLast(); }
    double total() { return total(0); }
private:
    struct Part { double own = 0, sum = -1; bool busy = false; QList<int> inner; QStringList uses; };
    double total(int n) {
        if (m_parts[n].sum >= 0) return m_parts[n].sum;
        if (m_parts[n].busy) return 1e18;                   // refers to itself
        m_parts[n].busy = true;
        double sum = m_parts[n].own;
        for (int k : std::as_const(m_parts[n].inner)) sum += total(k);
        for (const QString& id : std::as_const(m_parts[n].uses)) if (const auto it = m_ids.constFind(id); it != m_ids.cend()) sum += total(*it);
        return m_parts[n].sum = sum;
    }
    QList<Part> m_parts{Part()};
    QHash<QString, int> m_ids;
    QList<int> m_open;
};
constexpr double MaxDrawn = 500'000;
}  // namespace

Format formatOf(const QByteArray& d) {
    if (d.startsWith("\x89PNG\r\n\x1a\n")) return Format::Png;
    if (d.startsWith("\xff\xd8\xff")) return Format::Jpeg;
    if (d.startsWith("GIF87a") || d.startsWith("GIF89a")) return Format::Gif;
    if (d.startsWith("BM") && d.size() > 26) return Format::Bmp;
    if (d.startsWith("RIFF") && d.mid(8, 4) == "WEBP") return Format::WebP;
    if (d.first(std::min<qsizetype>(1024, d.size())).contains("%PDF-")) return Format::Pdf;
    return d.contains("svg") && startsWithSvg(d) ? Format::Svg : Format::Unknown;
}

QString mimeOf(Format f) {
    switch (f) {
    case Format::Png: return QStringLiteral("image/png");
    case Format::Jpeg: return QStringLiteral("image/jpeg");
    case Format::Bmp: return QStringLiteral("image/bmp");
    case Format::Gif: return QStringLiteral("image/gif");
    case Format::WebP: return QStringLiteral("image/webp");
    case Format::Svg: return QStringLiteral("image/svg+xml");
    case Format::Pdf: return QStringLiteral("application/pdf");
    default: return {};
    }
}

QSize pixelSize(const QByteArray& d) {
    const Format f = formatOf(d);
    if (f == Format::Unknown || f == Format::Svg || f == Format::Pdf) return {};
    QBuffer b;
    b.setData(d);
    b.open(QIODevice::ReadOnly);
    QImageReader r(&b, qtName(f));
    r.setAutoDetectImageFormat(false);
    const QSize s = r.size();
    return r.transformation() & QImageIOHandler::TransformationRotate90 ? s.transposed() : s;
}

Result<ImageInfo> inspect(const QByteArray& d) {
    const auto bad = [](const QString& s) { return Result<ImageInfo>{{}, s}; };
    if (d.isEmpty()) return bad(Tr::tr("The file is empty."));
    if (d.size() > MaxFileBytes) return bad(Tr::tr("The file is larger than 100 MB."));
    const Format f = formatOf(d);
    if (f == Format::Unknown || f == Format::Pdf) return bad(Tr::tr("This kind of file is not supported."));
    if (f == Format::Svg) {
        QSvgRenderer r;
        if (!load(r, safeSvg(d))) return bad(Tr::tr("The file is damaged."));
        QSizeF s = r.viewBoxF().size();
        if (const QSize own = r.defaultSize(); !own.isEmpty()) s = QSizeF(own);
        if (!(s.width() > 0 && s.height() > 0 && s.width() < 1e6 && s.height() < 1e6)) return bad(Tr::tr("The file is damaged."));
        QImage trial(64, 64, QImage::Format_ARGB32_Premultiplied);
        trial.fill(Qt::transparent);
        QPainter p(&trial);
        r.render(&p, QRectF(0, 0, 64, 64));
        return {ImageInfo{f, s.toSize().expandedTo({1, 1}), s}, {}};
    }
    if (f == Format::WebP && !QImageReader::supportedImageFormats().contains("webp"))
        return bad(Tr::tr("WebP pictures are not supported."));
    const QSize s = pixelSize(d);
    if (s.isEmpty()) return bad(Tr::tr("The file is damaged."));
    if (qint64(s.width()) * s.height() > MaxPixels) return bad(Tr::tr("The picture has more than 200 megapixels."));
    if (!complete(f, d) || read(d, f, s.scaled(256, 256, Qt::KeepAspectRatio).expandedTo({1, 1}).boundedTo(s)).isNull())
        return bad(Tr::tr("The file is damaged."));
    return {ImageInfo{f, s, QSizeF(s)}, {}};
}

QImage decode(const QByteArray& d, QSize pixels) {
    const Format f = formatOf(d);
    if (f == Format::Unknown || f == Format::Pdf || pixels.isEmpty()) return {};
    if (f == Format::Svg) {
        QImage i(pixels, QImage::Format_ARGB32_Premultiplied);
        i.fill(Qt::transparent);
        QPainter p(&i);
        p.setRenderHint(QPainter::Antialiasing);
        return paintSvg(p, safeSvg(d), QRectF(QPointF(), QSizeF(pixels))) ? i : QImage();
    }
    return read(d, f, pixels);
}

QByteArray safeSvg(const QByteArray& in) {
    static const QSet<QStringView> dropped{u"script", u"foreignObject", u"animate", u"animateTransform", u"animateMotion",
        u"animateColor", u"set", u"mpath", u"handler", u"listener", u"video", u"audio", u"iframe", u"discard", u"feImage"};
    static const QString Svg = QStringLiteral("http://www.w3.org/2000/svg");
    QByteArray out;
    QXmlStreamReader x(in);
    QXmlStreamWriter w(&out);
    bool root = false;
    int depth = 0;
    DrawingCost cost;
    w.writeStartDocument();
    while (!x.atEnd()) {
        switch (x.readNext()) {
        case QXmlStreamReader::StartElement: {
            if (!root && x.name() != u"svg") return {};
            root = true;
            const bool picture = x.name() == u"image";
            const auto attributes = x.attributes();
            bool keep = !dropped.contains(x.name()) && depth < 500
                        && (x.namespaceUri().isEmpty() || x.namespaceUri() == Svg);
            QList<std::pair<QString, QString>> good;
            for (const auto& a : attributes) {
                const QStringView v = a.value();
                if (a.name() == u"href") {
                    if (picture ? safePicture(v) : v.trimmed().startsWith(u'#')) good.append({QStringLiteral("xlink:href"), v.toString()});
                    else if (picture || x.name() == u"use") keep = false;
                } else if (a.name().startsWith(u"on", Qt::CaseInsensitive) || !safeStyle(v)) {
                } else if (a.namespaceUri().isEmpty()) good.append({a.name().toString(), v.toString()});
                else if (a.prefix() == u"xml") good.append({a.qualifiedName().toString(), v.toString()});
            }
            if (!keep) { x.skipCurrentElement(); break; }
            if (x.name() == u"style") {
                const QString css = x.readElementText(QXmlStreamReader::SkipChildElements);
                if (safeStyle(css)) w.writeTextElement(QStringLiteral("style"), css);
                break;
            }
            w.writeStartElement(x.name().toString());
            if (!depth) {
                w.writeAttribute(QStringLiteral("xmlns"), Svg);
                w.writeAttribute(QStringLiteral("xmlns:xlink"), QStringLiteral("http://www.w3.org/1999/xlink"));
            }
            cost.open(attributes.value(u"id").toString());
            for (const auto& [name, value] : good) {
                w.writeAttribute(name, value);
                static const QRegularExpression link(QStringLiteral("url\\s*\\(\\s*[\"']?#([^)\"']+)"), QRegularExpression::CaseInsensitiveOption);
                if (name == u"xlink:href" && !picture) cost.refer(value.trimmed().sliced(1));
                else if (value.contains(u'#')) for (const auto& m : link.globalMatch(value)) cost.refer(m.captured(1).trimmed());
            }
            ++depth;
            break;
        }
        case QXmlStreamReader::EndElement: w.writeEndElement(); cost.close(); --depth; break;
        case QXmlStreamReader::Characters: if (root) w.writeCharacters(x.text().toString()); break;
        default: break;
        }
    }
    if (x.hasError() || !root || cost.total() > MaxDrawn) return {};
    w.writeEndDocument();
    return out;
}

bool paintSvg(QPainter& p, const QByteArray& safe, const QRectF& target, Qt::AspectRatioMode mode) {
    QSvgRenderer r;
    if (!load(r, safe)) return false;
    r.setAspectRatioMode(mode);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    r.render(&p, target);
    p.restore();
    return true;
}

void paintPlaceholder(QPainter& p, const QRectF& r, bool loading) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const double s = std::min(r.width(), r.height());
    p.setPen(QPen(QColor(0xb0, 0xb4, 0xba), s * 0.03));
    p.setBrush(QColor(0xe9, 0xeb, 0xee));
    p.drawRoundedRect(r.adjusted(s * .04, s * .04, -s * .04, -s * .04), s * .12, s * .12);
    if (loading) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x9a, 0xa0, 0xa8));
        for (int i = -1; i <= 1; ++i) p.drawEllipse(r.center() + QPointF(i * s * .16, 0), s * .045, s * .045);
        p.restore();
        return;
    }
    // A question mark as a line, so that no font is needed.
    QPainterPath q;
    q.moveTo(-.13, -.12);
    q.cubicTo(-.13, -.30, .15, -.30, .15, -.12);
    q.cubicTo(.15, 0, 0, 0, 0, .11);
    p.translate(r.center());
    p.scale(s, s);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0x80, 0x86, 0x8e), .055, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(q);
    p.drawPoint(QPointF(0, .23));
    p.restore();
}

}  // namespace wb::content
