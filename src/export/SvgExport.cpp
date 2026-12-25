// SVG: own writer, because Qt's knows neither blending nor real text with formats.
#include "BoardPainter.h"
#include "PictureData.h"
#include "SvgCleaner.h"
#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QGlyphRun>
#include <QImageReader>
#include <QRawFont>
#include <QTextBlock>
#include <QTextLayout>
#include <cmath>

namespace wb::exporting {
namespace {

constexpr double Tolerance = 0.02;                    // board units
constexpr double PdfPageScale = 300 / UnitsPerInch;   // pixels per unit
constexpr double MaxPictureSide = 10000;

QByteArray num(double v, int decimals = 3) {
    QByteArray s = QByteArray::number(v, 'f', decimals);
    if (s.contains('.')) {
        while (s.endsWith('0')) s.chop(1);
        if (s.endsWith('.')) s.chop(1);
    }
    return s == "-0" ? QByteArray("0") : s;
}
QByteArray color(QRgb c) { return QColor(c).name().toLatin1(); }

QByteArray escaped(const QString& s) {
    QString clean;
    clean.reserve(s.size());
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s[i];
        if (c.isHighSurrogate() && i + 1 < s.size() && s[i + 1].isLowSurrogate()) { clean += c; clean += s[++i]; }
        else if (c.isSurrogate() || c.unicode() >= 0xfffe) clean += QChar::ReplacementCharacter;
        else if (c.unicode() < 0x20 || c == QChar::LineSeparator || c == QChar::ParagraphSeparator) clean += u' ';
        else clean += c;
    }
    return clean.toHtmlEscaped().toUtf8();
}

// Hundredths of a unit as whole numbers, relative to the point before: short, and errors do not add up.
QByteArray pathData(const QPainterPath& path) {
    QByteArray d;
    d.reserve(path.elementCount() * 9);
    const auto hundredths = [&d](qint64 v) {
        if (v < 0) { d += '-'; v = -v; } else if (!d.isEmpty() && d.back() >= '0' && d.back() <= '9') d += ' ';
        const int f = int(v % 100);
        if (v >= 100 || f == 0) d += QByteArray::number(v / 100);
        if (f) { d += '.'; d += char('0' + f / 10); if (f % 10) d += char('0' + f % 10); }
    };
    qint64 x = 0, y = 0;
    bool line = false;
    for (int i = 0; i < path.elementCount(); ++i) {
        const auto e = path.elementAt(i);
        const qint64 ex = qRound64(e.x * 100), ey = qRound64(e.y * 100);
        if (e.isMoveTo()) {
            if (i) d += 'z';
            d += 'M';
            hundredths(ex);
            hundredths(ey);
            line = false;
        } else {
            if (ex == x && ey == y) continue;
            if (!line) d += 'l';
            line = true;
            hundredths(ex - x);
            hundredths(ey - y);
        }
        x = ex; y = ey;
    }
    if (path.elementCount()) d += 'z';
    return d;
}

QByteArray dataUrl(const QByteArray& mime, const QByteArray& data) { return "data:" + mime + ";base64," + data.toBase64(); }
QByteArray encoded(const QImage& i, const char* format, int quality = -1) {
    QByteArray b;
    QBuffer f(&b);
    f.open(QIODevice::WriteOnly);
    i.save(&f, format, quality);
    return b;
}

// The picture as other programs can show it: if possible the original pixels, but without hidden data such as the
// place where a photo was taken. Whoever shares a drawing does not expect to share that.
QByteArray imageUrl(const QByteArray& data, const QString& mime) {
    if (mime.contains(QLatin1String("svg"))) {
        const CleanSvg svg = cleanSvg(data, {}, true);
        return svg.ok ? dataUrl("image/svg+xml", svg.content) : QByteArray();
    }
    QBuffer f;
    f.setData(data);
    f.open(QIODevice::ReadOnly);
    QImageReader reader(&f);
    reader.setAutoTransform(true);
    const QByteArray format = reader.format();
    if (reader.transformation() == QImageIOHandler::TransformationNone)
        if (const QByteArray plain = withoutHiddenData(data, format); !plain.isEmpty()) return dataUrl("image/" + format, plain);
    QImage i = reader.read();                    // turned photos, BMP, and GIF without its movement
    if (i.isNull()) return {};
    if (!i.textKeys().isEmpty()) i = QImage(i.constBits(), i.width(), i.height(), i.bytesPerLine(), i.format()).copy();   // without comments
    return format == "jpeg" ? dataUrl("image/jpeg", encoded(i, "JPG", 95)) : dataUrl("image/png", encoded(i, "PNG"));
}

struct Definition { QByteArray id; ObjectPtr object; };
enum class Kind { Emoji, Picture };

QString definitionKey(const Object& o) {
    if (const auto* e = o.as<EmojiData>()) return QStringLiteral("emoji ") + e->code;
    if (const auto* i = o.as<ImageData>()) return QStringLiteral("image ") + QString::fromLatin1(i->asset.toHex());
    if (const auto* p = o.as<PdfPageData>())
        return QStringLiteral("page %1 %2 %3 %4").arg(QString::fromLatin1(p->asset.toHex())).arg(p->page).arg(p->size.width()).arg(p->size.height());
    return {};
}
QSizeF pictureSize(const Object& o) { return localBounds(o).size(); }

class Writer {
public:
    Writer(Job& job, QIODevice& out) : m_job(job), m_out(out), m_painter(job.services, job.assets, job.board, Tolerance) {}

    void run() {
        const QRectF& a = m_job.plan.area;
        const BoardStyle& style = m_job.board.style;
        const QByteArray w = num(a.width()), h = num(a.height());
        m_out.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\""
                    + w + "\" height=\"" + h + "\" viewBox=\"0 0 " + w + ' ' + h + "\">\n");
        if (!m_job.board.title.isEmpty()) m_out.write("<title>" + escaped(m_job.board.title) + "</title>\n");
        const QByteArray full = "<rect width=\"" + w + "\" height=\"" + h + "\" fill=\"";
        m_out.write(full + color(style.background) + "\"/>\n");
        if (m_job.options.pattern && style.pattern != Pattern::None && style.spacing > 0) {
            m_out.write(pattern(style, a.topLeft()));
            m_out.write(full + "url(#pattern)\"/>\n");
        }

        QVector<Definition> definitions;
        for (const auto& o : m_job.board.objects) {
            const QString key = definitionKey(*o);
            if (key.isEmpty() || m_ids.contains(key)) continue;
            m_ids.insert(key, "d" + QByteArray::number(m_ids.size() + 1));
            definitions << Definition{m_ids.value(key), o};
        }
        if (!definitions.isEmpty()) {
            m_out.write("<defs>\n");
            inOrder<QByteArray>(m_job, definitions.size(), 0, 0.4, [&](qsizetype i) { return define(definitions[i]); },
                                [&](qsizetype, const QByteArray& d) { m_out.write(d); });
            m_out.write("</defs>\n");
        }
        inOrder<QByteArray>(m_job, m_job.board.objects.size(), definitions.isEmpty() ? 0 : 0.4, 0.99,
                            [&](qsizetype i) { return object(*m_job.board.objects[i]); },
                            [&](qsizetype, const QByteArray& d) { m_out.write(d); });
        m_out.write("</svg>\n");
    }

private:
    static QByteArray pattern(const BoardStyle& s, QPointF corner) {
        const PatternLook look = patternLook(s);
        const QByteArray d = num(s.spacing), half = num(s.spacing / 2.0);
        const QByteArray alpha = num(look.color.alphaF());
        // The tile is moved by half, so that nothing lies on its edge.
        QByteArray t = "<defs><pattern id=\"pattern\" patternUnits=\"userSpaceOnUse\" width=\"" + d + "\" height=\"" + d + "\" x=\""
            + num(-corner.x() - s.spacing / 2.0) + "\" y=\"" + num(-corner.y() - s.spacing / 2.0) + "\">";
        if (s.pattern == Pattern::Dots)
            t += "<circle cx=\"" + half + "\" cy=\"" + half + "\" r=\"" + num(look.dotRadius) + "\" fill=\"" + color(look.color.rgb()) + "\" fill-opacity=\"" + alpha + "\"/>";
        else
            t += "<path d=\"M0 " + half + 'H' + d + (s.pattern == Pattern::Grid ? 'M' + half + " 0V" + d : QByteArray()) + "\" fill=\"none\" stroke=\""
                + color(look.color.rgb()) + "\" stroke-opacity=\"" + alpha + "\" stroke-width=\"" + num(look.lineWidth) + "\"/>";
        return t + "</pattern></defs>\n";
    }

    // An object drawn by the content module, as a picture.
    QByteArray drawn(const Object& o, double scale) const {
        const QSizeF s = pictureSize(o);
        scale = std::min(scale, MaxPictureSide / std::max(s.width(), s.height()));
        QImage i((s * scale).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
        if (i.isNull()) return {};
        i.fill(Qt::transparent);
        QPainter p(&i);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        p.scale(i.width() / s.width(), i.height() / s.height());
        p.translate(s.width() / 2, s.height() / 2);
        m_job.services.content->paint(p, o, m_job.assets);
        p.end();
        return dataUrl("image/png", encoded(i, "PNG"));
    }

    // Everything defined here fills the square from 0 to 1.
    QByteArray define(const Definition& d) const {
        const Object& o = *d.object;
        if (const auto* e = o.as<EmojiData>()) {
            const CleanSvg svg = cleanSvg(m_job.emojiSvg.value(e->code), QString::fromLatin1(d.id) + u'-', false);
            if (svg.ok) {
                const QRectF& v = svg.viewBox;
                // In proportion and in the middle: a few files are not square.
                return "<g id=\"" + d.id + "\" transform=\"translate(.5 .5)scale(" + num(1 / std::max(v.width(), v.height()), 8) + ")translate("
                    + num(-v.center().x()) + ' ' + num(-v.center().y()) + ")\">" + svg.content + "</g>\n";
            }
        }
        QByteArray url;
        if (const auto* i = o.as<ImageData>()) url = imageUrl(m_job.assets.get(i->asset), m_job.assets.mime(i->asset));
        if (url.isEmpty()) url = drawn(o, o.type() == ObjectType::PdfPage ? PdfPageScale : 4);
        // 1000 instead of 1, because some programs choose the resolution by the size given here.
        return "<image id=\"" + d.id + "\" transform=\"scale(.001)\" width=\"1000\" height=\"1000\" preserveAspectRatio=\"none\" xlink:href=\"" + url + "\"/>\n";
    }

    QByteArray object(const Object& o) const {
        const QPointF at = o.origin - m_job.plan.area.topLeft();
        const QByteArray place = "translate(" + num(at.x()) + ' ' + num(at.y()) + ')' + (o.rotation != 0 ? "rotate(" + num(o.rotation) + ')' : QByteArray());
        if (const auto look = inkLook(o)) {
            const QPainterPath path = m_painter.inkPath(o);
            if (path.isEmpty()) return {};
            QByteArray blend;
            if (look->texture == Texture::Highlighter) blend = isDark(m_job.board.style.background) ? " style=\"mix-blend-mode:lighten\"" : " style=\"mix-blend-mode:darken\"";
            return "<path transform=\"" + place + "\" fill=\"" + color(look->texture == Texture::Highlighter ? highlighterOn(look->color, isDark(m_job.board.style.background)) : look->color) + "\" fill-rule=\"evenodd\"" + blend + " d=\"" + pathData(path) + "\"/>\n";
        }
        if (o.type() == ObjectType::TextBox || o.type() == ObjectType::Note) return text(o, place);
        const QSizeF s = pictureSize(o);
        return "<use xlink:href=\"#" + m_ids.value(definitionKey(o)) + "\" transform=\"" + place + "scale(" + num(s.width()) + ' ' + num(s.height()) + ")translate(-.5 -.5)\"/>\n";
    }

    QByteArray text(const Object& o, const QByteArray& place) const {
        QByteArray out = "<g transform=\"" + place + "\">";
        if (const auto* n = o.as<NoteData>()) {
            const QByteArray shade = "\" fill-opacity=\"" + num(shadowStepOpacity(), 5) + "\"/>";
            for (const auto& s : shadowOf(*n))
                out += "<rect x=\"" + num(s.rect.x()) + "\" y=\"" + num(s.rect.y()) + "\" width=\"" + num(s.rect.width()) + "\" height=\"" + num(s.rect.height())
                    + "\" rx=\"" + num(s.radius) + shade;
            const QRectF r = paperRect(*n);
            out += "<rect x=\"" + num(r.x()) + "\" y=\"" + num(r.y()) + "\" width=\"" + num(r.width()) + "\" height=\"" + num(r.height()) + "\" fill=\"" + color(n->fill) + "\"/>";
        }
        const auto doc = m_job.services.text->layout(o);
        if (!doc) return out + "</g>\n";
        const QPointF corner = m_job.services.text->topLeft(o);
        out += "<g transform=\"translate(" + num(corner.x()) + ' ' + num(corner.y()) + ")scale(" + num(m_job.services.text->textScale(o), 6) + ")\">";
        doc->documentLayout()->documentSize();
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            const QPointF at = doc->documentLayout()->blockBoundingRect(b).topLeft();
            for (int k = 0; k < b.layout()->lineCount(); ++k) out += textLine(b, b.layout()->lineAt(k), at);
        }
        return out + "</g></g>\n";
    }

    // Every piece of one format and direction gets its own position, so a line stays in place
    // even if the program showing the file measures text differently.
    static QByteArray textLine(const QTextBlock& b, const QTextLine& line, QPointF at) {
        struct Piece { int from, to; double left, right, baseline; bool rtl; QRawFont font; QTextCharFormat format; };
        QVector<Piece> pieces;
        const QString all = b.text();
        const int lineFrom = line.textStart();
        int lineTo = lineFrom + line.textLength();
        if (lineTo < b.length() - 1)                              // where a line was wrapped, its last space is not underlined
            while (lineTo > lineFrom && all[lineTo - 1] == u' ') --lineTo;
        for (auto i = b.begin(); !i.atEnd(); ++i) {
            const int start = i.fragment().position() - b.position();
            int from = std::max(start, lineFrom);
            const int to = std::min(start + i.fragment().length(), lineTo);
            while (from < to) {
                int end = from;                                   // tabs have no agreed width: leave them out
                while (end < to && all[end] != u'\t' && all[end] != QChar::LineSeparator) ++end;
                if (end > from) {
                    QVector<Piece> part;
                    const auto runs = line.glyphRuns(from, end - from, QTextLayout::RetrieveGlyphIndexes | QTextLayout::RetrieveGlyphPositions | QTextLayout::RetrieveStringIndexes);
                    for (const auto& run : runs) {
                        const auto places = run.positions();
                        const auto index = run.stringIndexes();
                        const auto widths = run.rawFont().advancesForGlyphIndexes(run.glyphIndexes());
                        if (places.isEmpty() || index.isEmpty()) continue;
                        Piece p{int(*std::min_element(index.begin(), index.end())), 0, 1e9, -1e9, places[0].y(), run.isRightToLeft(), run.rawFont(), i.fragment().charFormat()};
                        for (qsizetype g = 0; g < places.size(); ++g) {
                            p.left = std::min(p.left, places[g].x());
                            p.right = std::max(p.right, places[g].x() + widths[g].x());
                        }
                        part << p;
                    }
                    std::sort(part.begin(), part.end(), [](const Piece& x, const Piece& y) { return x.from < y.from; });
                    for (qsizetype n = 0; n < part.size(); ++n) part[n].to = n + 1 < part.size() ? part[n + 1].from : end;
                    if (!part.isEmpty()) part[0].from = from;
                    pieces += part;
                }
                from = end + 1;
            }
        }
        QByteArray out;
        bool open = false;
        for (const auto& p : std::as_const(pieces)) {
            const QString s = all.mid(p.from, p.to - p.from);
            if (s.trimmed().isEmpty() && !p.format.fontUnderline()) continue;
            // Right-to-left pieces need their own element, because the direction belongs to <text>.
            if (open && p.rtl) { out += "</text>"; open = false; }
            if (!open) out += p.rtl ? "<text xml:space=\"preserve\" direction=\"rtl\">" : "<text xml:space=\"preserve\">";
            open = true;
            QStringList families = p.format.fontFamilies().toStringList();
            families << p.font.familyName();
            families.removeDuplicates();
            QByteArray names;
            for (QString f : std::as_const(families)) names += '\'' + escaped(f.remove(u'\'').remove(u'\\')) + "',";
            out += "<tspan x=\"" + num(at.x() + (p.rtl ? p.right : p.left)) + "\" y=\"" + num(at.y() + p.baseline) + "\" font-family=\"" + names
                + "sans-serif\" font-size=\"" + num(p.font.pixelSize()) + '"';
            const QFont font = p.format.font();
            if (font.weight() != QFont::Normal) out += " font-weight=\"" + QByteArray::number(int(font.weight())) + '"';
            if (font.italic()) out += " font-style=\"italic\"";
            if (font.underline()) out += " text-decoration=\"underline\"";
            if (s.size() > 1) out += " textLength=\"" + num(p.right - p.left) + "\" lengthAdjust=\"spacingAndGlyphs\"";
            out += " fill=\"" + color(p.format.foreground().color().rgb()) + "\">" + escaped(s) + "</tspan>";
            if (p.rtl) { out += "</text>"; open = false; }
        }
        return open ? out + "</text>" : out;
    }

    Job& m_job;
    QIODevice& m_out;
    BoardPainter m_painter;
    QHash<QString, QByteArray> m_ids;
};

}  // namespace

QString writeSvg(Job& job, QIODevice& file) {
    Output out(job, file);
    Writer(job, out).run();
    return {};
}

}  // namespace wb::exporting
