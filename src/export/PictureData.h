// Removes what a picture file says beyond the picture: place, time, camera, comments, previews.
#pragma once
#include <QByteArray>

namespace wb::exporting {
// `format` as QImageReader names it: "jpeg", "png" or "webp". The pixels stay exactly the same, and so does the color
// profile. Empty if the file is not built as expected; the caller then has to write the picture anew.
QByteArray withoutHiddenData(const QByteArray& file, const QByteArray& format);
}
