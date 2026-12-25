// Prepares an SVG file from elsewhere for use inside an exported one.
#pragma once
#include <QByteArray>
#include <QRectF>
#include <QString>

namespace wb::exporting {

struct CleanSvg {
    QByteArray content;    // what is inside <svg>, or the whole document
    QRectF viewBox;
    bool ok = false;
};
// Removes scripts, event handlers, foreign content and everything that points outside the file.
// idPrefix is put before all names, so that several files can be in one document.
CleanSvg cleanSvg(const QByteArray&, const QString& idPrefix, bool wholeDocument);
// The same picture for QSvgRenderer in a PDF. It draws transparent groups and filters as pixels, so the transparency
// moves to the shapes inside, and filters are left out. Returns nothing if the file cannot be read.
QByteArray vectorOnly(const QByteArray&);

}  // namespace wb::exporting
