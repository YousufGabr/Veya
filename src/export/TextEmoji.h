// Emojis typed inside text. Windows draws them with a color font, which a PDF cannot hold;
// there the vector emoji of the same code is drawn in their place.
#pragma once
#include "Services.h"
#include <QColor>
#include <QHash>
#include <QPainterPath>
#include <QTextDocument>

namespace wb::exporting {

using EmojiTable = QHash<QString, QString>;    // characters -> code known to IContentSource

// Main thread. Looks up every emoji in the board's texts.
EmojiTable findTextEmoji(const QVector<ObjectPtr>&, const IContentSource&);

struct PlacedEmoji {       // in the document's coordinates
    QString code;          // empty if there is no vector emoji: then the glyphs' outline in the text's color
    QRectF box;
    QPainterPath outline;
    QColor color;
};
// Makes everything drawn with a color font invisible and returns what to draw instead.
QVector<PlacedEmoji> takeEmoji(QTextDocument&, const EmojiTable&);

}  // namespace wb::exporting
