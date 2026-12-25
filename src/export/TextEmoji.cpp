#include "TextEmoji.h"
#include <QAbstractTextDocumentLayout>
#include <QGlyphRun>
#include <QRawFont>
#include <QTextBlock>
#include <QTextBoundaryFinder>
#include <QTextCursor>
#include <QTextLayout>
#include <functional>

namespace wb::exporting {
namespace {

bool mayBeEmoji(char32_t c) {
    return c >= 0x1f000 || c == 0xfe0f || c == 0x20e3 || (c >= 0x203c && c <= 0x2bff) || c == 0x3030 || c == 0x303d
        || c == 0x3297 || c == 0x3299 || c == 0xa9 || c == 0xae;
}

void eachCluster(const QString& text, const std::function<void(qsizetype, const QString&)>& f) {
    bool any = false;
    for (const QChar c : text) any = any || c.isSurrogate() || mayBeEmoji(c.unicode());
    if (!any) return;
    QTextBoundaryFinder b(QTextBoundaryFinder::Grapheme, text);
    for (qsizetype a = 0, e = b.toNextBoundary(); e > a; a = e, e = b.toNextBoundary()) {
        const QString s = text.mid(a, e - a);
        const auto u = s.toUcs4();
        if (std::any_of(u.begin(), u.end(), [](auto c) { return mayBeEmoji(char32_t(c)); })) f(a, s);
    }
}

QString codeOf(const QString& cluster, bool selectors, bool skin) {
    QStringList out;
    for (const auto c : cluster.toUcs4()) {
        if ((!selectors && c == 0xfe0f) || (!skin && c >= 0x1f3fb && c <= 0x1f3ff)) continue;
        out << QString::number(c, 16).rightJustified(4, u'0');
    }
    return out.join(u'-');
}

QString knownCode(const QString& cluster, const IContentSource& content) {
    for (const bool skin : {true, false}) for (const bool selectors : {true, false}) {
        const QString code = codeOf(cluster, selectors, skin);
        if (code.isEmpty()) continue;
        if (!content.emojiSvg(code).isEmpty()) return code;
        const QString more = code + QStringLiteral("-fe0f");
        if (!content.emojiSvg(more).isEmpty()) return more;
    }
    return {};
}

}  // namespace

EmojiTable findTextEmoji(const QVector<ObjectPtr>& objects, const IContentSource& content) {
    EmojiTable table;
    QSet<QString> unknown;
    const auto look = [&](const QVector<TextRun>& runs) {
        for (const auto& r : runs) eachCluster(r.text, [&](qsizetype, const QString& s) {
            if (table.contains(s) || unknown.contains(s)) return;
            const QString code = knownCode(s, content);
            if (code.isEmpty()) unknown.insert(s); else table.insert(s, code);
        });
    };
    for (const auto& o : objects) {
        if (const auto* t = o->as<TextBoxData>()) look(t->runs);
        else if (const auto* n = o->as<NoteData>()) look(n->runs);
    }
    return table;
}

QVector<PlacedEmoji> takeEmoji(QTextDocument& doc, const EmojiTable& table) {
    QVector<PlacedEmoji> out;
    QVector<QPair<int, int>> hide;
    doc.documentLayout()->documentSize();   // finishes the layout
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        const QPointF at = doc.documentLayout()->blockBoundingRect(b).topLeft();
        eachCluster(b.text(), [&](qsizetype pos, const QString& s) {
            const QTextLine line = b.layout()->lineForTextPosition(int(pos));
            if (!line.isValid()) return;
            QRectF box;
            QPainterPath outline;
            const auto runs = line.glyphRuns(int(pos), int(s.size()), QTextLayout::RetrieveGlyphIndexes | QTextLayout::RetrieveGlyphPositions);
            for (const auto& run : runs) {
                const QRawFont font = run.rawFont();
                if (!font.familyName().contains(QLatin1String("Emoji"), Qt::CaseInsensitive)) return;
                const auto glyphs = run.glyphIndexes();
                const auto places = run.positions();
                const auto widths = font.advancesForGlyphIndexes(glyphs);
                for (qsizetype i = 0; i < glyphs.size(); ++i) {
                    outline.addPath(font.pathForGlyph(glyphs[i]).translated(places[i] + at));
                    if (widths[i].x() <= 0) continue;
                    // The usual place of an emoji: a square a little lower than the capital letters.
                    const double em = font.pixelSize(), side = std::min(widths[i].x(), em * 1.2);
                    box |= QRectF(places[i].x() + (widths[i].x() - side) / 2, places[i].y() - em * 0.36 - side / 2, side, side);
                }
            }
            if (box.isEmpty()) return;
            const double side = std::min(box.width(), box.height());
            QTextCursor c(&doc);
            c.setPosition(b.position() + int(pos) + 1);
            out << PlacedEmoji{table.value(s), QRectF(box.center() - QPointF(side, side) / 2, QSizeF(side, side)).translated(at),
                               outline, c.charFormat().foreground().color()};
            hide << qMakePair(b.position() + int(pos), int(s.size()));
        });
    }
    QTextCharFormat invisible;
    invisible.setForeground(QColor(0, 0, 0, 0));
    for (const auto& [pos, length] : hide) {
        QTextCursor c(&doc);
        c.setPosition(pos);
        c.setPosition(pos + length, QTextCursor::KeepAnchor);
        c.mergeCharFormat(invisible);
    }
    return out;
}

}  // namespace wb::exporting
