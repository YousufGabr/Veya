#include "TextModel.h"
#include <QFontDatabase>
#include <QMimeData>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>

namespace wb {
namespace {

// The exact values of a run, because a font may round the size and use another family.
enum Property { FamilyProperty = QTextFormat::UserProperty + 0x5742, SizeProperty };

const QString BaseFamily = QStringLiteral("Segoe UI");
constexpr double NoteMargin = 0.06;            // of width and height, so that resizing keeps line breaks
constexpr double TabStop = 80;
constexpr int ScaleSteps = 30;                 // from 1 down to MinNoteScale

QFont fontOf(const TextRun& r, double unit) {
    QFont f;
    const QString family = r.family.isEmpty() ? BaseFamily : r.family;
    f.setFamilies(family == BaseFamily ? QStringList{family} : QStringList{family, BaseFamily});
    f.setPixelSize(std::max(1, qRound(std::min(double(r.size), 10000.0) * unit)));
    f.setBold(r.bold);
    f.setItalic(r.italic);
    f.setUnderline(r.underline);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

// Returns the unit of the document.
double prepare(QTextDocument& d, const Object& o) {
    const auto* runs = runsOf(o);
    const double unit = runs ? fontUnit(*runs) : 1;
    d.setUndoRedoEnabled(false);
    d.setDocumentMargin(0);
    d.setUseDesignMetrics(true);               // widths do not depend on the zoom
    QTextOption option;
    const auto* t = o.as<TextBoxData>();
    option.setWrapMode(t && t->autoWidth ? QTextOption::NoWrap : QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setTabStopDistance(TabStop * unit);
    d.setDefaultTextOption(option);
    if (runs) write(d, *runs, o.as<NoteData>() != nullptr, defaultRun(), unit);
    return unit;
}

bool rightToLeft(const QVector<TextRun>& runs) {
    for (const auto& r : runs) for (const QChar c : r.text) switch (c.direction()) {
        case QChar::DirL: return false;
        case QChar::DirR: case QChar::DirAL: return true;
        default: break;
    }
    return false;
}

double luminance(QRgb c) { return (qRed(c) * 0.299 + qGreen(c) * 0.587 + qBlue(c) * 0.114) / 255; }

// Qt ignores style sheets written as comments, as Word does, and any after "<!--StartFragment-->".
QString withoutComments(const QString& html) {
    QString out;
    out.reserve(html.size());
    bool style = false;
    for (qsizetype i = 0; i < html.size();) {
        const QStringView rest = QStringView(html).mid(i);
        if (rest.startsWith(u"<!--")) {
            if (style) { i += 4; continue; }   // keep the rules, drop only the marks
            const qsizetype end = html.indexOf(u"-->", i + 4);
            if (end < 0) break;
            i = end + 3;
        } else if (style && rest.startsWith(u"-->")) i += 3;
        else if (rest.startsWith(u"<![")) {    // "<![if !supportLists]>"
            const qsizetype end = html.indexOf(u'>', i);
            if (end < 0) break;
            i = end + 1;
        } else {
            if (rest.startsWith(u"<style", Qt::CaseInsensitive)) style = true;
            else if (rest.startsWith(u"</style", Qt::CaseInsensitive)) style = false;
            out += html[i++];
        }
    }
    return out;
}

struct ClosedDocument final : QTextDocument {  // never loads pictures or styles from anywhere
    QVariant loadResource(int, const QUrl&) override { return {}; }
};

}  // namespace

TextRun defaultRun() { return {{}, BaseFamily, 20, false, false, false, 0xff1f1f1f}; }

const QVector<TextRun>* runsOf(const Object& o) {
    if (const auto* t = o.as<TextBoxData>()) return &t->runs;
    if (const auto* n = o.as<NoteData>()) return &n->runs;
    return nullptr;
}
QVector<TextRun>* runsOf(Object& o) { return const_cast<QVector<TextRun>*>(runsOf(std::as_const(o))); }
bool isText(ObjectType t) { return t == ObjectType::TextBox || t == ObjectType::Note; }

QVector<TextRun> tidied(const QVector<TextRun>& runs) {
    QVector<TextRun> out;
    for (const TextRun& r : runs) {
        TextRun n = r;
        n.text.clear();
        n.text.reserve(r.text.size());
        for (qsizetype i = 0; i < r.text.size(); ++i) {
            const char16_t c = r.text[i].unicode();
            if (c == u'\r') { if (i + 1 == r.text.size() || r.text[i + 1] != u'\n') n.text += u'\n'; }
            else if (c == 0x2028 || c == 0x2029) n.text += u'\n';
            else if ((c < 0x20 && c != u'\n' && c != u'\t') || c == 0x7f) continue;
            else if (c == 0xfffc || (c >= 0xfdd0 && c <= 0xfdef)) continue;   // used by Qt for objects and frames
            else n.text += QChar(c);
        }
        if (n.text.isEmpty()) continue;
        if (!out.isEmpty()) {
            TextRun last = out.last();
            last.text = n.text;
            if (last == n) { out.last().text += n.text; continue; }
        }
        out << n;
    }
    return out;
}

QString plainText(const QVector<TextRun>& runs) {
    QString s;
    for (const auto& r : runs) s += r.text;
    return s;
}
bool isBlank(const QVector<TextRun>& runs) {
    return std::all_of(runs.begin(), runs.end(), [](const TextRun& r) {
        return std::all_of(r.text.begin(), r.text.end(), [](QChar c) { return c.isSpace(); });
    });
}

double fontUnit(const QVector<TextRun>& runs) {
    bool whole = true;
    float smallest = 64;
    for (const auto& r : runs) { whole = whole && r.size == std::floor(r.size) && r.size >= 1; smallest = std::min(smallest, r.size); }
    // Rounding changes a size by 0.8 % at most, down to size 4. More would make emojis coarse on the graphics card.
    double unit = 1;
    while (!whole && unit < 16 && smallest * unit < 64) unit *= 2;
    return unit;
}

QTextCharFormat formatOf(const TextRun& r, double unit) {
    QTextCharFormat f;
    f.setFont(fontOf(r, unit));
    f.setForeground(QColor::fromRgba(r.color));
    f.setProperty(FamilyProperty, r.family);
    f.setProperty(SizeProperty, r.size);
    return f;
}

TextRun runOf(const QTextCharFormat& f, const TextRun& otherwise) {
    TextRun r = otherwise;
    r.text.clear();
    if (!f.hasProperty(SizeProperty)) return r;
    r.family = f.property(FamilyProperty).toString();
    r.size = f.property(SizeProperty).toFloat();
    r.bold = f.fontWeight() > QFont::Medium;
    r.italic = f.fontItalic();
    r.underline = f.fontUnderline();
    r.color = f.foreground().color().rgba();
    return r;
}

void insertRuns(QTextCursor& c, const QVector<TextRun>& runs, double unit) {
    const QTextBlockFormat block = c.blockFormat();
    for (const auto& r : runs) {
        const QTextCharFormat f = formatOf(r, unit);
        for (qsizetype from = 0;;) {
            const qsizetype to = r.text.indexOf(u'\n', from);
            const QStringView part = QStringView(r.text).mid(from, to < 0 ? -1 : to - from);
            if (!part.isEmpty()) c.insertText(part.toString(), f);
            if (to < 0) break;
            c.insertBlock(block, f);           // the break has the format of its run
            from = to + 1;
        }
    }
}

void write(QTextDocument& d, const QVector<TextRun>& given, bool centred, const TextRun& empty, double unit) {
    const QVector<TextRun> runs = tidied(given);
    d.clear();
    QTextCursor c(&d);
    c.beginEditBlock();
    QTextBlockFormat block;
    block.setAlignment(centred ? Qt::AlignHCenter : Qt::AlignLeft);   // "left" is right in right-to-left lines
    c.setBlockFormat(block);
    c.setBlockCharFormat(formatOf(runs.isEmpty() ? empty : runs.first(), unit));
    insertRuns(c, runs, unit);
    c.endEditBlock();
}

void eachPiece(const QTextDocument& d, int from, int to, const std::function<void(int, int, const QTextCharFormat&)>& f) {
    for (QTextBlock b = d.findBlock(from); b.isValid() && b.position() < to; b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment t = it.fragment();
            const int a = std::max(from, t.position()), z = std::min(to, t.position() + t.length());
            if (a < z) f(a, z - a, t.charFormat());
        }
        const int end = b.position() + b.length() - 1;
        if (b.next().isValid() && end >= from && end < to) f(end, 1, b.next().charFormat());
    }
}

QVector<TextRun> read(const QTextDocument& d) {
    QVector<TextRun> out;
    for (QTextBlock b = d.begin(); b.isValid(); b = b.next()) {
        if (b != d.begin()) { TextRun r = runOf(b.charFormat()); r.text = u'\n'; out << r; }
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            TextRun r = runOf(it.fragment().charFormat());
            r.text = it.fragment().text();
            out << r;
        }
    }
    return tidied(out);
}

TextRun changed(TextRun r, const QVariantMap& m) {
    const auto has = [&](const char* key, QVariant& v) { v = m.value(QLatin1String(key)); return v.isValid(); };
    QVariant v;
    if (has("family", v)) r.family = v.toString().left(256);
    if (has("size", v) && v.toFloat() > 0) r.size = std::round(std::clamp(v.toFloat(), 1.0f, 10000.0f));
    if (has("bold", v)) r.bold = v.toBool();
    if (has("italic", v)) r.italic = v.toBool();
    if (has("underline", v)) r.underline = v.toBool();
    if (has("color", v)) r.color = (v.typeId() == QMetaType::QColor ? v.value<QColor>().rgb() : v.toUInt()) | 0xff000000;
    return r;
}

TextRun common(const QVector<TextRun>& runs) {
    if (runs.isEmpty()) return defaultRun();
    TextRun c = runs.first();
    c.text.clear();
    for (const auto& r : runs) {
        if (r.family != c.family) c.family.clear();
        if (r.size != c.size) c.size = 0;
        if (r.color != c.color) c.color = 0;
        c.bold = c.bold && r.bold;
        c.italic = c.italic && r.italic;
        c.underline = c.underline && r.underline;
    }
    return c;
}

QVector<TextRun> runsFromHtml(const QString& html, const TextRun& base, QRgb paper) {
    ClosedDocument d;
    d.setUndoRedoEnabled(false);
    d.setDefaultFont(fontOf(base, 1));
    d.setHtml(withoutComments(html));
    QVector<TextRun> out;
    qsizetype left = MaxPaste;
    const auto add = [&](const QString& text, const TextRun& format) {
        TextRun r = format;
        r.text = text.left(left);
        r.text.replace(QChar::Nbsp, u' ');
        left -= r.text.size();
        out << r;
    };
    const auto format = [&](const QTextCharFormat& f) {
        TextRun r = base;
        r.text.clear();
        const QStringList families = f.fontFamilies().toStringList();
        for (const QString& name : families)
            if (QFontDatabase::hasFamily(name)) { r.family = name; break; }
        const QFont font = f.font();
        const double size = std::round(font.pixelSize() > 0 ? font.pixelSize() : font.pointSizeF() * 96 / 72);
        // Only sizes the text asks for; the default font of the document is already "base".
        if (size > 0 && std::abs(size - base.size) > 0.5) r.size = float(std::clamp(size, 4.0, 1000.0));
        r.bold = f.hasProperty(QTextFormat::FontWeight) ? font.weight() > QFont::Medium : base.bold;
        r.italic = f.hasProperty(QTextFormat::FontItalic) ? font.italic() : base.italic;
        r.underline = base.underline;
        if (f.isAnchor()) return r;            // a link loses its underline and color
        if (f.hasProperty(QTextFormat::TextUnderlineStyle)) r.underline = f.underlineStyle() != QTextCharFormat::NoUnderline;
        if (f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground().style() == Qt::SolidPattern) {
            const QColor c = f.foreground().color();
            if (c.alpha() > 127 && std::abs(luminance(c.rgb()) - luminance(paper)) > 0.2) r.color = c.rgb() | 0xff000000;
        }
        return r;
    };
    QTextTableCell lastCell;
    for (QTextBlock b = d.begin(); b.isValid() && left > 0; b = b.next()) {
        QTextTableCell cell;
        if (QTextTable* table = QTextCursor(b).currentTable()) cell = table->cellAt(b.position());
        // Qt puts an empty line after every table.
        if (!cell.isValid() && lastCell.isValid() && b.length() == 1) { lastCell = {}; continue; }
        if (!out.isEmpty()) {
            const bool sameRow = cell.isValid() && lastCell.isValid() && cell != lastCell && cell.row() == lastCell.row();
            add(sameRow ? QStringLiteral("\t") : QStringLiteral("\n"), format(b.charFormat()));
        }
        lastCell = cell;
        if (const QTextList* list = b.textList(); list && !b.text().isEmpty())
            add((list->format().style() < QTextListFormat::ListDecimal ? list->itemText(b) : QStringLiteral("•")) + u' ', format(b.begin().atEnd() ? b.charFormat() : b.begin().fragment().charFormat()));
        for (auto it = b.begin(); !it.atEnd() && left > 0; ++it) {
            const QTextCharFormat f = it.fragment().charFormat();
            if (!f.isImageFormat()) add(it.fragment().text(), format(f));
        }
    }
    out = tidied(out);
    const auto isBreak = [](QChar c) { return c == u'\n'; };
    while (!out.isEmpty() && isBreak(out.first().text.front())) { out.first().text.remove(0, 1); if (out.first().text.isEmpty()) out.removeFirst(); }
    while (!out.isEmpty() && isBreak(out.last().text.back())) { out.last().text.chop(1); if (out.last().text.isEmpty()) out.removeLast(); }
    return out;
}

QVector<TextRun> runsFromMime(const QMimeData& m, const TextRun& base, QRgb paper) {
    if (m.hasHtml()) {
        const QString html = m.html();
        if (html.size() < 4'000'000) if (auto runs = runsFromHtml(html, base, paper); !runs.isEmpty()) return runs;
    }
    TextRun r = base;
    r.text = m.text().left(MaxPaste);
    return tidied({r});
}

// ---- layout

double TextLayout::noteScale(const Object& o) const {
    const auto* n = o.as<NoteData>();
    return n ? noteFit(*n).scale : 1;
}

double TextLayout::textWidth(const Object& o) const {
    if (const auto* t = o.as<TextBoxData>()) return t->width;
    if (const auto* n = o.as<NoteData>()) return n->size.width() * (1 - 2 * NoteMargin) / noteFit(*n).scale;
    return -1;
}

std::shared_ptr<QTextDocument> TextLayout::layout(const Object& o) const {
    auto d = std::make_shared<QTextDocument>();
    const double unit = prepare(*d, o);
    d->setTextWidth(textWidth(o) * unit);
    return d;
}

QPointF TextLayout::topLeft(const Object& o) const {
    if (const auto* t = o.as<TextBoxData>()) return {-t->width / 2.0, -t->height / 2.0};
    const auto* n = o.as<NoteData>();
    if (!n) return {};
    const NoteFit f = noteFit(*n);
    return {-n->size.width() * (0.5 - NoteMargin), -f.height * f.scale / 2};
}

double TextLayout::textScale(const Object& o) const {
    const auto* runs = runsOf(o);
    return runs ? noteScale(o) / fontUnit(*runs) : 1;
}

TextLayout::NoteFit TextLayout::noteFit(const NoteData& n) const {
    {
        const QMutexLocker lock(&m_mutex);
        for (const auto& f : std::as_const(m_recent)) if (f.size == n.size && f.runs == n.runs) return f;
    }
    NoteFit f{n.size, n.runs, 1, 0};
    Object o;
    o.data = n;
    QTextDocument d;
    const double unit = prepare(d, o);
    const double w = std::max(0.1, n.size.width() * (1 - 2 * NoteMargin)), h = std::max(0.1, n.size.height() * (1 - 2 * NoteMargin));
    const auto fits = [&](double scale) {
        d.setTextWidth(w / scale * unit);
        f.scale = scale;
        f.height = d.size().height() / unit;
        return f.height * scale <= h + 0.01 && d.idealWidth() / unit * scale <= w + 0.5;
    };
    if (!fits(1)) {
        const auto at = [](int step) { return 1 - step * (1 - MinNoteScale) / ScaleSteps; };
        int bad = 0, good = ScaleSteps + 1;    // "good" is the largest known scale that fits
        while (good - bad > 1) { const int m = (good + bad) / 2; (fits(at(m)) ? good : bad) = m; }
        if (good <= ScaleSteps) fits(at(good));
        // The note is too small, for example after resizing: shrink further rather than run over the edge.
        else for (double s = MinNoteScale; !fits(s) && s > 0.001; s *= 0.9) {}
    }
    const QMutexLocker lock(&m_mutex);
    if (m_recent.size() < 64) m_recent << f;
    else m_recent[m_next++ % 64] = f;
    return f;
}

Object TextLayout::fitted(Object o, double noteHeight) const {
    QSizeF before, after;
    double side = 0;                           // which edge stays: -1 left, 0 middle, 1 right
    QTextDocument d;
    if (auto* t = std::get_if<TextBoxData>(&o.data)) {
        before = {t->width, t->height};
        const double unit = prepare(d, o);
        if (t->autoWidth) {
            d.setTextWidth(-1);
            t->width = float(std::max(2.0, std::ceil(d.idealWidth() / unit) + 1));
            side = rightToLeft(t->runs) ? 1 : -1;
        }
        d.setTextWidth(t->width * unit);
        t->height = float(d.size().height() / unit);
        after = {t->width, t->height};
    } else if (auto* n = std::get_if<NoteData>(&o.data)) {
        before = n->size;
        n->size.setHeight(noteHeight);
        if (noteFit(*n).scale < MinNoteScale - 1e-9) {
            const double unit = prepare(d, o);
            d.setTextWidth(n->size.width() * (1 - 2 * NoteMargin) / MinNoteScale * unit);
            n->size.setHeight(std::max(noteHeight, std::ceil(d.size().height() / unit * MinNoteScale / (1 - 2 * NoteMargin))));
        }
        after = n->size;
    } else return o;
    const QPointF move(-side * (after.width() - before.width()) / 2, (after.height() - before.height()) / 2);
    QTransform turn;
    turn.rotate(o.rotation);
    o.origin += turn.map(move);
    return o;
}

}  // namespace wb
