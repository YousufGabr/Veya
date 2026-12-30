// Reads picture files: which format, how large, complete or not, and the pixels. Everything here is thread-safe.
#pragma once
#include "Model.h"
#include <QImage>

class QPainter;

namespace wb::content {

inline constexpr qint64 MaxFileBytes = 100ll * 1024 * 1024;
inline constexpr qint64 MaxPixels = 200'000'000;
inline constexpr qint64 MaxAllocationMb = 1700;      // 200 megapixels with 16 bits per channel

enum class Format { Unknown, Png, Jpeg, Bmp, Gif, WebP, Svg, Pdf };
Format formatOf(const QByteArray& data);
QString mimeOf(Format);

struct ImageInfo {
    Format format = Format::Unknown;
    QSize pixels;              // upright, after the rotation stored in photos. SVG: natural size, rounded
    QSizeF size;               // natural size in board units
};
Result<ImageInfo> inspect(const QByteArray& data);   // checks limits and damage; decodes the picture once

// The upright picture with these pixels, sRGB. Null if it cannot be read.
QImage decode(const QByteArray& data, QSize pixels);
QSize pixelSize(const QByteArray& data);             // upright; empty if unknown

// Without scripts, animations and links to anything outside the file. Empty if it is not an SVG file.
QByteArray safeSvg(const QByteArray& data);
bool paintSvg(QPainter&, const QByteArray& safe, const QRectF& target, Qt::AspectRatioMode = Qt::IgnoreAspectRatio);
void paintPlaceholder(QPainter&, const QRectF& target, bool loading = false);  // a question mark, or three dots

}  // namespace wb::content
