// Runs, documents and sizes of text. Everything here works on any thread.
#pragma once
#include "Text.h"
#include <QMutex>
#include <QTextCharFormat>

class QMimeData;

namespace wb {

inline constexpr double MinNoteScale = 0.4;    // below this the note grows instead
inline constexpr qsizetype MaxPaste = 100'000; // characters

TextRun defaultRun();
const QVector<TextRun>* runsOf(const Object&);
QVector<TextRun>* runsOf(Object&);
bool isText(ObjectType);

// Joins neighbours with the same format, removes empty runs, makes every line break '\n'
// and drops characters that a text cannot show.
QVector<TextRun> tidied(const QVector<TextRun>&);
QString plainText(const QVector<TextRun>&);
bool isBlank(const QVector<TextRun>&);

// Qt draws fonts only in whole pixel sizes. A document with other sizes, which resizing produces, is
// therefore laid out this many times larger, and textScale makes up for it.
double fontUnit(const QVector<TextRun>&);
QTextCharFormat formatOf(const TextRun&, double unit = 1);
TextRun runOf(const QTextCharFormat&, const TextRun& otherwise = defaultRun());  // without the text
// Replaces the content. "empty" is the format of text typed into an empty document.
void write(QTextDocument&, const QVector<TextRun>&, bool centred, const TextRun& empty, double unit = 1);
void insertRuns(QTextCursor&, const QVector<TextRun>&, double unit = 1);
QVector<TextRun> read(const QTextDocument&);
// Calls f(position, length, format) for the pieces of [from, to), line breaks included.
void eachPiece(const QTextDocument&, int from, int to, const std::function<void(int, int, const QTextCharFormat&)>& f);

// The keys of ITextEditing::applyFormat.
TextRun changed(TextRun, const QVariantMap&);
// One run that describes all: what differs is empty (family), 0 (size, color) or false.
TextRun common(const QVector<TextRun>&);

// Clipboard content reduced to runs. Text without own formatting gets "base"; colors that
// could not be read on "paper" are replaced too.
QVector<TextRun> runsFromMime(const QMimeData&, const TextRun& base, QRgb paper);
QVector<TextRun> runsFromHtml(const QString& html, const TextRun& base, QRgb paper);

class TextLayout final : public ITextLayout {
public:
    std::shared_ptr<QTextDocument> layout(const Object&) const override;  // all fonts have whole pixel sizes
    QPointF topLeft(const Object&) const override;
    double textScale(const Object&) const override;

    double noteScale(const Object&) const;     // 1 for text boxes
    // Width of the text at its own size, before textScale.
    double textWidth(const Object&) const;
    // The object with the size its text needs. Its top edge stays in place, also when rotated.
    // Text boxes get their height, and their width if it is automatic. Notes get "noteHeight",
    // or more if the text needs more even at the smallest scale.
    Object fitted(Object, double noteHeight) const;

private:
    struct NoteFit { QSizeF size; QVector<TextRun> runs; double scale = 1, height = 0; };
    NoteFit noteFit(const NoteData&) const;
    mutable QMutex m_mutex;
    mutable QVector<NoteFit> m_recent;         // renderers ask three times for the same note
    mutable qsizetype m_next = 0;
};

}  // namespace wb
