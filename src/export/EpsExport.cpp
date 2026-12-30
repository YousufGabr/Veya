// EPS: own writer, because Qt has none. Everything is a filled outline, letters too, so no program needs the fonts.
// PostScript knows no transparency, so what is transparent on the board is worked out here:
// - a highlighter is clipped to its outline, and everything below is drawn again inside it in the resulting colors;
// - a note's shadow on the plain background becomes rings of solid colors;
// - the rest (a shadow over other things, pictures and the few emojis with transparent parts) becomes a picture of
//   that place, showing also what is below.
#include "BoardPainter.h"
#include <QBuffer>
#include <QPaintEngine>
#include <cmath>

namespace wb::exporting {
namespace {

constexpr double Tolerance = 0.02;                    // board units
constexpr double SoftScale = 300 / UnitsPerInch;      // pixels per unit for shadows and highlighters ...
constexpr double SharpScale = 8;                      // ... and for things with sharp edges
constexpr double MaxPicturePixels = 1.6e7;
constexpr int MaxRepeats = 3000;                      // objects drawn again for one highlighter; with more it becomes a picture

QTransform square(const QRectF& r) { return {r.width(), 0, 0, r.height(), r.x(), r.y()}; }   // from 0 to 1 in both directions

// What a highlighter does to the colors below it: darken or lighten up to a limit. Two of them do it one after the other.
struct Tint {
    bool lighten = false;
    QRgb limit = 0xffffffff;
    explicit Tint(bool dark) : lighten(dark), limit(dark ? 0xff000000 : 0xffffffff) {}
    QRgb operator()(QRgb c) const {
        const auto one = [this](int a, int b) { return lighten ? std::max(a, b) : std::min(a, b); };
        return qRgb(one(qRed(c), qRed(limit)), one(qGreen(c), qGreen(limit)), one(qBlue(c), qBlue(limit)));
    }
    Tint with(QRgb marker) const { Tint t = *this; t.limit = (*this)(marker); return t; }
    bool none() const { return limit == Tint(lighten).limit; }
    bool operator==(const Tint&) const = default;
};

// Collects what a QPainter draws.
struct Shape { QPainterPath path; QRgb color = 0; QImage image; QTransform place; };   // image: fills the square, moved by place
class Recorder final : public QPaintDevice {
public:
    QVector<Shape> shapes;
    bool solid = true;                                // false: something cannot be written as solid colors and pictures
    QPaintEngine* paintEngine() const override { return &m_engine; }
protected:
    int metric(PaintDeviceMetric m) const override {
        switch (m) {
        case PdmWidth: case PdmHeight: return 1 << 20;
        case PdmWidthMM: case PdmHeightMM: return int((1 << 20) * 25.4 / UnitsPerInch);
        case PdmNumColors: return 1 << 24;
        case PdmDepth: return 32;
        case PdmDpiX: case PdmDpiY: case PdmPhysicalDpiX: case PdmPhysicalDpiY: return int(UnitsPerInch);
        case PdmDevicePixelRatio: return 1;
        case PdmDevicePixelRatioScaled: return int(devicePixelRatioFScale());
        default: return QPaintDevice::metric(m);
        }
    }
private:
    class Engine final : public QPaintEngine {
    public:
        explicit Engine(Recorder& r) : QPaintEngine(AllFeatures), m_to(r) {}
        bool begin(QPaintDevice*) override { return true; }
        bool end() override { return true; }
        Type type() const override { return User; }
        void updateState(const QPaintEngineState&) override {}      // asked for when needed
        void drawPath(const QPainterPath& p) override {
            fill(p, painter()->brush());
            stroke(p);
        }
        void drawPolygon(const QPointF* points, int n, PolygonDrawMode mode) override {
            QPainterPath p;
            for (int i = 0; i < n; ++i) if (i) p.lineTo(points[i]); else p.moveTo(points[i]);
            if (mode != PolylineMode) {
                p.closeSubpath();
                p.setFillRule(mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);
                fill(p, painter()->brush());
            }
            stroke(p);
        }
        void drawPixmap(const QRectF& r, const QPixmap& p, const QRectF& from) override { drawImage(r, p.toImage(), from, {}); }
        void drawTiledPixmap(const QRectF&, const QPixmap&, const QPointF&) override { m_to.solid = false; }
        void drawImage(const QRectF& r, const QImage& i, const QRectF& from, Qt::ImageConversionFlags) override {
            const QImage part = from == QRectF(i.rect()) ? i : i.copy(from.toAlignedRect());
            QPainterPath all;
            all.addRect(r);
            if (!plain() || clipped(all) != all || (part.hasAlphaChannel() && !opaque(part))) { m_to.solid = false; return; }
            m_to.shapes << Shape{{}, 0, part, square(r) * painter()->transform()};
        }
        void drawTextItem(const QPointF& at, const QTextItem& t) override {
            if (painter()->pen().color().alpha()) QPaintEngine::drawTextItem(at, t);     // fills the letters' outlines
        }
    private:
        static bool opaque(const QImage& i) {
            const QImage a = i.convertToFormat(QImage::Format_Alpha8);
            for (int y = 0; y < a.height(); ++y) {
                const uchar* line = a.constScanLine(y);
                if (std::any_of(line, line + a.width(), [](uchar v) { return v != 255; })) return false;
            }
            return true;
        }
        bool plain() const { return painter()->opacity() >= 1 && painter()->compositionMode() == QPainter::CompositionMode_SourceOver; }
        QPainterPath clipped(const QPainterPath& p) const {
            if (!painter()->hasClipping()) return p;
            const QPainterPath clip = painter()->clipPath();
            return clip.contains(p.boundingRect()) ? p : p.intersected(clip);
        }
        void fill(const QPainterPath& p, const QBrush& b) {
            if (b.style() == Qt::NoBrush || b.color().alpha() == 0) return;
            if (b.style() != Qt::SolidPattern || b.color().alpha() != 255 || !plain()) { m_to.solid = false; return; }
            const QPainterPath path = clipped(p);
            if (!path.isEmpty()) m_to.shapes << Shape{painter()->transform().map(path), b.color().rgb(), {}, {}};
        }
        void stroke(const QPainterPath& p) {
            const QPen pen = painter()->pen();
            if (pen.style() == Qt::NoPen || pen.brush().style() == Qt::NoBrush) return;
            const double scale = std::sqrt(std::abs(painter()->transform().determinant()));
            if (scale <= 0) return;
            QPainterPathStroker s(pen);
            if (pen.widthF() <= 0 || pen.isCosmetic()) s.setWidth(std::max(pen.widthF(), 1.0) / scale);
            s.setCurveThreshold(Tolerance / scale);
            fill(s.createStroke(p), pen.brush());
        }
        Recorder& m_to;
    };
    mutable Engine m_engine{*this};
};

// ---- PostScript

QByteArray color(QRgb c) { return num(qRed(c) / 255.0) + ' ' + num(qGreen(c) / 255.0) + ' ' + num(qBlue(c) / 255.0) + " C\n"; }

// Hundredths of a unit, relative to the point before, as in the SVG file.
QByteArray pathData(const QPainterPath& path) {
    QByteArray d;
    d.reserve(path.elementCount() * 12);
    qsizetype line = 0;
    qint64 x = 0, y = 0;
    const auto word = [&](const QByteArray& w) {
        d += w;
        if (d.size() - line > 100) { d += '\n'; line = d.size(); } else d += ' ';      // long lines are not allowed
    };
    const auto hundredths = [&](qint64 v) { word(num(double(v) / 100, 2)); };
    for (int i = 0; i < path.elementCount(); ++i) {
        const auto e = path.elementAt(i);
        const qint64 ex = qRound64(e.x * 100), ey = qRound64(e.y * 100);
        if (e.isMoveTo()) {
            if (i) word("h");
            hundredths(ex); hundredths(ey);
            word("m");
        } else if (e.isCurveTo() && i + 2 < path.elementCount()) {
            for (int k = 0; k < 3; ++k) {
                const auto q = path.elementAt(i + k);
                hundredths(qRound64(q.x * 100) - x); hundredths(qRound64(q.y * 100) - y);
            }
            word("c");
            i += 2;
            x = qRound64(path.elementAt(i).x * 100); y = qRound64(path.elementAt(i).y * 100);
            continue;
        } else {
            if (ex == x && ey == y) continue;
            hundredths(ex - x); hundredths(ey - y);
            word("l");
        }
        x = ex; y = ey;
    }
    return d + "h ";
}
const char* rule(const QPainterPath& p, const char* oddEven, const char* winding) { return p.fillRule() == Qt::OddEvenFill ? oddEven : winding; }
QByteArray filled(const QPainterPath& p, QRgb c) { return color(c) + pathData(p) + rule(p, "f\n", "F\n"); }

QByteArray ascii85(const QByteArray& in) {
    QByteArray out;
    out.reserve(in.size() * 13 / 10 + 16);
    qsizetype line = 0;
    const auto put = [&](char c) {
        if (out.size() - line >= 100) { out += '\n'; line = out.size(); }
        if (out.size() == line && c == '%') out += ' ';           // not to be taken for a comment about the document
        out += c;
    };
    for (qsizetype i = 0; i < in.size(); i += 4) {
        const int n = int(std::min<qsizetype>(4, in.size() - i));
        quint32 v = 0;
        for (int k = 0; k < 4; ++k) v = v << 8 | (k < n ? uchar(in[i + k]) : 0);
        if (v == 0 && n == 4) { put('z'); continue; }
        char c[5];
        for (int k = 4; k >= 0; --k) { c[k] = char('!' + v % 85); v /= 85; }
        for (int k = 0; k <= n; ++k) put(c[k]);
    }
    return out + "\n~>\n";
}

QByteArray pictureData(const QImage& i, const QTransform& t, bool photo) {
    QByteArray data;
    if (photo) {
        QBuffer b(&data);
        b.open(QIODevice::WriteOnly);
        i.save(&b, "JPG", 95);
    } else {
        QByteArray raw;
        raw.reserve(qsizetype(i.width()) * 3 * i.height());
        for (int y = 0; y < i.height(); ++y) raw.append(reinterpret_cast<const char*>(i.constScanLine(y)), qsizetype(i.width()) * 3);
        data = qCompress(raw).mid(4);                 // Qt puts the length in front
    }
    return "q [" + num(t.m11()) + ' ' + num(t.m12()) + ' ' + num(t.m21()) + ' ' + num(t.m22()) + ' ' + num(t.dx()) + ' ' + num(t.dy()) + "] concat "
        + QByteArray::number(i.width()) + ' ' + QByteArray::number(i.height()) + (photo ? " J\n" : " I\n") + ascii85(data) + "Q\n";
}

const char Prolog[] = R"(%%BeginProlog
/WhiteboardDict 30 dict def
WhiteboardDict begin
/q {gsave} bind def
/Q {grestore} bind def
/C {setrgbcolor} bind def
/m {moveto} bind def
/l {rlineto} bind def
/c {rcurveto} bind def
/h {closepath} bind def
/f {eofill} bind def
/F {fill} bind def
/w {eoclip newpath} bind def
/W {clip newpath} bind def
/P {/B exch def /A exch def /DeviceRGB setcolorspace
  << /ImageType 1 /Width X /Height Y /ImageMatrix [X 0 0 Y 0 0] /BitsPerComponent 8 /Decode [0 1 0 1 0 1]
     /Interpolate true /DataSource B >> image
  A status {A flushfile} if} bind def
/I {/Y exch def /X exch def currentfile /ASCII85Decode filter dup /FlateDecode filter P} bind def
/J {/Y exch def /X exch def currentfile /ASCII85Decode filter dup /DCTDecode filter P} bind def
end
%%EndProlog
)";

// ---- the board. Positions are in units from the top left of the exported area; y points down.

class Writer {
public:
    Writer(Job& job, QIODevice& out)
        : m_job(job), m_out(out), m_painter(job.services, job.assets, job.board, Tolerance), m_pixels(job.services, job.assets, job.board, Tolerance),
          m_style(job.board.style), m_dark(isDark(m_style.background)), m_area(QPointF(), job.plan.area.size()),
          m_toArea(QTransform::fromTranslate(-job.plan.area.left(), -job.plan.area.top())),
          m_pattern(job.options.pattern && m_style.pattern != Pattern::None && m_style.spacing > 0) {
        m_painter.setVectorEmoji(job.textEmoji, job.emojiSvg);
        for (const auto& o : job.board.objects) m_bounds << m_toArea.mapRect(drawnBounds(*o));
    }

    void run() {
        const double scale = std::min(72 / UnitsPerInch, MaxPdfPoints / std::max(m_area.width(), m_area.height()));
        const double w = m_area.width() * scale, h = m_area.height() * scale;
        QByteArray head = "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 " + QByteArray::number(int(std::ceil(w))) + ' ' + QByteArray::number(int(std::ceil(h)))
            + "\n%%HiResBoundingBox: 0 0 " + num(w) + ' ' + num(h) + '\n';
        const QString title = m_job.board.title.left(100);              // these lines can only hold ASCII
        if (!title.isEmpty() && std::all_of(title.begin(), title.end(), [](QChar c) { return c >= u' ' && c <= u'~'; })) {
            QByteArray t = title.toLatin1();
            t.replace('\\', "\\\\").replace('(', "\\(").replace(')', "\\)");
            head += "%%Title: (" + t + ")\n";
        }
        m_out.write(head + "%%LanguageLevel: 3\n%%DocumentData: Clean7Bit\n%%Pages: 1\n%%EndComments\n" + Prolog + "%%Page: 1 1\nWhiteboardDict begin\nq\n"
                    + "0 " + num(h) + " translate " + num(scale, 6) + ' ' + num(-scale, 6) + " scale\n");
        m_out.write(background(Tint(m_dark), m_area, nullptr));
        inOrder<QByteArray>(m_job, m_job.board.objects.size(), 0, 0.99, [&](qsizetype i) { return whole(i); },
                            [&](qsizetype, const QByteArray& d) { m_out.write(d); });
        m_out.write("Q\nend\nshowpage\n%%Trailer\n%%EOF\n");
    }

private:
    const Object& at(qsizetype i) const { return *m_job.board.objects[i]; }
    static QPainterPath box(const QRectF& r) { QPainterPath p; p.addRect(r); return p; }

    // area: only this part is needed. shape: the outline to fill with the color, otherwise the whole area.
    QByteArray background(const Tint& tint, const QRectF& area, const QPainterPath* shape) const {
        QByteArray out = filled(shape ? *shape : box(area), tint(m_style.background));
        if (shape) out += "q " + pathData(*shape) + rule(*shape, "w\n", "W\n");
        if (!m_pattern) return out;
        const PatternLook look = patternLook(m_style);
        const double a = look.color.alphaF(), s = m_style.spacing;
        const auto mixed = [&](int below, int above) { return qRound(below + (above - below) * a); };
        const QRgb g = m_style.background, c = look.color.rgb();
        out += color(tint(qRgb(mixed(qRed(g), qRed(c)), mixed(qGreen(g), qGreen(c)), mixed(qBlue(g), qBlue(c)))));
        const QPointF zero = m_toArea.map(QPointF());                   // multiples from the board's origin
        const double left = zero.x() + std::ceil((area.left() - zero.x()) / s - 1) * s, top = zero.y() + std::ceil((area.top() - zero.y()) / s - 1) * s;
        // Loops in PostScript, so a large board needs few bytes.
        const QByteArray rows = num(top, 4) + ' ' + num(s, 4) + ' ' + num(area.bottom() + s), columns = num(left, 4) + ' ' + num(s, 4) + ' ' + num(area.right() + s);
        const QByteArray x0 = num(area.left()), x1 = num(area.right()), y0 = num(area.top()), y1 = num(area.bottom());
        out += "q " + pathData(box(area)) + "W\n";
        if (m_style.pattern == Pattern::Dots)
            return out + rows + " {/Y exch def\n" + columns + " {Y " + num(look.dotRadius) + " 0 360 arc F} for} for\nQ\n";
        out += num(look.lineWidth) + " setlinewidth 0 setlinecap newpath\n" + rows + " {dup " + x0 + " exch m " + x1 + " exch lineto} for\n";
        if (m_style.pattern == Pattern::Grid) out += columns + " {dup " + y0 + " m " + y1 + " lineto} for\n";
        return out + "stroke\nQ\n";                                     // one path for all, so crossings are not darker
    }

    // An object as it lies on the board, with what it does to things below it.
    QByteArray whole(qsizetype i) const {
        int repeats = MaxRepeats;
        QByteArray out = object(i, Tint(m_dark), m_area, repeats);
        if (repeats >= 0) return out;
        const QPainterPath shape = inkPath(i);
        return "q " + pathData(shape) + rule(shape, "w\n", "W\n") + place(i, localBounds(at(i)), SoftScale, Tint(m_dark), m_area) + "Q\n";
    }

    QPainterPath inkPath(qsizetype i) const { return (worldTransform(at(i)) * m_toArea).map(m_painter.inkPath(at(i))); }

    QByteArray object(qsizetype i, const Tint& tint, const QRectF& visible, int& repeats) const {
        const Object& o = at(i);
        if (m_job.cancelled || !touch(m_bounds[i], visible)) return {};
        if (const auto look = inkLook(o)) {
            if (look->texture != Texture::Highlighter) {
                const QPainterPath path = inkPath(i);
                return path.isEmpty() ? QByteArray() : filled(path, tint(look->color));
            }
            const Tint inside = tint.with(highlighterOn(look->color, m_dark));
            if (inside == tint) return {};                              // for example the same color a second time
            const QPainterPath path = inkPath(i);
            const QRectF part = path.boundingRect() & visible;
            if (path.isEmpty() || part.isEmpty()) return {};
            QByteArray out = background(inside, part, &path);
            for (qsizetype k = 0; k < i; ++k) {
                if (!touch(m_bounds[k], part)) continue;
                if (--repeats < 0) return {};
                out += object(k, inside, part, repeats);
                if (repeats < 0) return {};
            }
            return out + "Q\n";
        }

        QByteArray out;
        if (const auto* n = o.as<NoteData>()) out = shadow(i, *n, tint, visible);
        Recorder r;
        {
            QPainter p(&r);
            p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
            p.setTransform(m_toArea);
            m_painter.draw(p, o, {}, false, false);
        }
        if (!r.solid) {
            double scale = SharpScale;
            const QRectF b = localBounds(o);
            if (const auto* d = o.as<ImageData>(); d && b.width() > 0) scale = std::max(scale, d->pixels.width() / b.width());
            return out + place(i, b, scale, tint, visible);
        }
        const auto* d = o.as<ImageData>();
        const bool photo = d && m_job.assets.mime(d->asset) == QLatin1String("image/jpeg");      // other pictures must not get JPG's smudges
        for (const auto& s : std::as_const(r.shapes)) {
            if (!s.image.isNull()) out += picture(s.image, s.place, photo, tint, visible);
            else if (touch(s.path.boundingRect(), visible)) out += filled(s.path, tint(s.color));
        }
        return out;
    }

    QByteArray shadow(qsizetype i, const NoteData& n, const Tint& tint, const QRectF& visible) const {
        const QTransform t = worldTransform(at(i)) * m_toArea;
        const auto steps = shadowOf(n);
        const auto ring = [&](const ShadowStep& s) { QPainterPath p; p.addRoundedRect(s.rect, s.radius, s.radius); return t.map(p); };
        bool alone = !m_pattern;
        const QRectF paper = paperRect(n), edge = t.mapRect(steps.first().rect);
        for (qsizetype k = 0; k < i && alone; ++k)                      // what the paper covers does not matter
            alone = !touch(m_bounds[k], edge) || paper.contains(t.inverted().mapRect(m_bounds[k]));
        QByteArray out;
        if (!alone) {
            const QPainterPath all = ring(steps.first());
            return "q " + pathData(all) + rule(all, "w\n", "W\n") + place(i, steps.first().rect, SoftScale, tint, visible) + "Q\n";
        }
        const QRgb g = m_style.background;
        double light = 1;
        for (const auto& s : steps) {
            light *= 1 - shadowStepOpacity();
            out += filled(ring(s), tint(qRgb(qRound(qRed(g) * light), qRound(qGreen(g) * light), qRound(qBlue(g) * light))));
        }
        return out;
    }

    // A picture of a place on the board, given in the coordinates of object i, with this object and everything below it.
    QByteArray place(qsizetype i, QRectF r, double scale, const Tint& tint, const QRectF& visible) const {
        const QTransform t = worldTransform(at(i));
        r &= (t * m_toArea).inverted().mapRect(visible);
        if (r.isEmpty()) return {};
        scale = std::min(scale, std::sqrt(MaxPicturePixels / (r.width() * r.height())));
        QImage image((r.size() * scale).toSize().expandedTo({1, 1}), QImage::Format_RGBX8888);      // see RasterExport.cpp
        if (image.isNull()) return {};
        QPainter p(&image);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        const QTransform view = t.inverted() * square(r).inverted() * QTransform::fromScale(image.width(), image.height());
        p.setTransform(view);
        const QRectF part = view.inverted().mapRect(QRectF(image.rect()));
        m_pixels.background(p, part, m_job.options.pattern);
        for (qsizetype k = 0; k <= i && !m_job.cancelled; ++k)
            if (touch(m_bounds[k], m_toArea.mapRect(part))) m_pixels.draw(p, at(k), true);
        p.end();
        return picture(image, square(r) * t * m_toArea, false, tint, visible);
    }

    // t: from the square to the area.
    static QByteArray picture(QImage i, QTransform t, bool photo, const Tint& tint, const QRectF& visible) {
        const QRectF needed = t.inverted().mapRect(visible);
        const QRect part = QRectF(needed.x() * i.width(), needed.y() * i.height(), needed.width() * i.width(), needed.height() * i.height()).toAlignedRect() & i.rect();
        if (part.isEmpty()) return {};
        if (part != i.rect()) {
            t = square(QRectF(part.x() / double(i.width()), part.y() / double(i.height()), part.width() / double(i.width()), part.height() / double(i.height()))) * t;
            i = i.copy(part);
        }
        i = i.convertToFormat(QImage::Format_RGB888);
        if (i.isNull()) return {};
        if (!tint.none())
            for (int y = 0; y < i.height(); ++y) {
                uchar* p = i.scanLine(y);
                for (int x = 0; x < i.width(); ++x, p += 3) { const QRgb c = tint(qRgb(p[0], p[1], p[2])); p[0] = uchar(qRed(c)); p[1] = uchar(qGreen(c)); p[2] = uchar(qBlue(c)); }
            }
        return pictureData(i, t, photo);
    }

    static bool touch(const QRectF& a, const QRectF& b) {               // QRectF::intersects is false for flat rectangles
        return a.left() <= b.right() && a.right() >= b.left() && a.top() <= b.bottom() && a.bottom() >= b.top();
    }

    Job& m_job;
    QIODevice& m_out;
    BoardPainter m_painter, m_pixels;                 // for outlines and for pictures
    BoardStyle m_style;
    bool m_dark;
    QRectF m_area;
    QTransform m_toArea;                              // from the board
    bool m_pattern;
    QVector<QRectF> m_bounds;                         // of every object, in the area
};

}  // namespace

QString writeEps(Job& job, QIODevice& file) {
    Output out(job, file);
    Writer(job, out).run();
    return {};
}

}  // namespace wb::exporting
