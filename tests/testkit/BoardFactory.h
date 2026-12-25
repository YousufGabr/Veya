// Reproducible boards and objects for tests.
#pragma once
#include "Model.h"
#include "Storage.h"
#include <QRandomGenerator>

namespace wbtest {
wb::ObjectPtr stroke(QPointF from, QPointF to, wb::Texture = wb::Texture::Pen, float thickness = 3, QRgb = 0xff000000);
wb::ObjectPtr shape(wb::ShapeKind, QPointF center, QSizeF size, float thickness = 3, QRgb = 0xff000000);
wb::ObjectPtr textBox(QPointF center, const QString&, float size = 20);
wb::ObjectPtr note(QPointF center, const QString&);
wb::ObjectPtr emoji(QPointF center, const QString& code = QStringLiteral("1f600"));
wb::ObjectPtr image(QPointF center, wb::AssetMap&, QSize pixels = {64, 48}, QRgb = 0xff3080c0);
wb::ObjectPtr pdfPage(QPointF center, wb::AssetMap&);   // one A4 page with the word "Sample"
wb::ObjectPtr randomObject(QRandomGenerator&, wb::AssetMap* = nullptr);  // any type; pictures only with assets
QByteArray samplePdf(int pages = 1);
wb::BoardSnapshot oneOfEach(wb::AssetMap&);              // every object type, textures, some rotated
wb::BoardSnapshot handwriting(int strokes, quint32 seed = 1);  // spread over a large area
bool same(const wb::Object&, const wb::Object&);         // everything equal
}  // namespace wbtest
