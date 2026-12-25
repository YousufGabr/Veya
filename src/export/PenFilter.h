// Works around a fault in Qt's PDF engine: QSvgRenderer turns lines off with a pen whose brush is empty, which
// means "no line" everywhere else, but the PDF engine draws a line in the fill color. Emojis came out bolder.
#pragma once
#include <QPainter>
#include <functional>

namespace wb::exporting {

// draw gets a painter that passes everything on to target, with such pens replaced by Qt::NoPen.
// It also leaves out text in a completely transparent color, which Qt would still draw if the font has colors.
void withoutEmptyPens(QPainter& target, const std::function<void(QPainter&)>& draw);

}  // namespace wb::exporting
