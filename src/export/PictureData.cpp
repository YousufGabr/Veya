#include "PictureData.h"
#include <QByteArrayView>
#include <QtEndian>
#include <array>

namespace wb::exporting {
namespace {

QByteArray jpeg(const QByteArray& f) {
    const auto at = [&](qsizetype i) { return uchar(f[i]); };
    if (f.size() < 4 || at(0) != 0xff || at(1) != 0xd8) return {};
    QByteArray out = f.left(2);
    qsizetype i = 2;
    while (i + 4 <= f.size()) {
        if (at(i) != 0xff) return {};
        if (at(i + 1) == 0xff) { ++i; continue; }                          // filling
        const uchar kind = at(i + 1);
        if (kind == 0xd9) return out + f.mid(i, 2);                        // anything behind the end is left out
        if (kind == 0x01 || (kind >= 0xd0 && kind <= 0xd7)) { out += f.mid(i, 2); i += 2; continue; }
        const qsizetype length = 2 + qFromBigEndian<quint16>(f.constData() + i + 2);
        if (length < 4 || i + length > f.size()) return {};
        const bool app = kind >= 0xe0 && kind <= 0xef;
        const QByteArrayView body = QByteArrayView(f).sliced(i + 4, length - 4);
        const bool needed = kind == 0xe0 || (kind == 0xe2 && body.startsWith("ICC_PROFILE")) || (kind == 0xee && body.startsWith("Adobe"));
        if (kind != 0xfe && (!app || needed)) out += f.mid(i, length);
        i += length;
        if (kind != 0xda) continue;
        const qsizetype data = i;                                          // compressed pixels, up to the next real marker
        while (i + 1 < f.size() && (at(i) != 0xff || at(i + 1) == 0 || (at(i + 1) >= 0xd0 && at(i + 1) <= 0xd7))) ++i;
        if (i + 1 >= f.size()) return out + f.mid(data);                   // no end marker: readers accept that
        out += f.mid(data, i - data);
    }
    return {};
}

QByteArray png(const QByteArray& f) {
    if (!f.startsWith("\x89PNG\r\n\x1a\n")) return {};
    static constexpr std::array<QByteArrayView, 12> Needed{"IHDR", "PLTE", "IDAT", "IEND", "tRNS", "cHRM", "gAMA", "iCCP", "sBIT", "sRGB", "cICP", "pHYs"};
    QByteArray out = f.left(8);
    for (qsizetype i = 8; i + 12 <= f.size();) {
        const qsizetype length = qsizetype(qFromBigEndian<quint32>(f.constData() + i)) + 12;
        if (length > f.size() - i) return {};
        const QByteArrayView name = QByteArrayView(f).sliced(i + 4, 4);
        if (std::find(Needed.begin(), Needed.end(), name) != Needed.end()) out += f.mid(i, length);
        i += length;
        if (name == "IEND") return out;
    }
    return {};
}

QByteArray webp(const QByteArray& f) {
    if (f.size() < 12 || !f.startsWith("RIFF") || f.mid(8, 4) != "WEBP") return {};
    QByteArray out = f.left(12);
    const qsizetype end = qsizetype(qFromLittleEndian<quint32>(f.constData() + 4)) + 8;
    if (end > f.size()) return {};
    for (qsizetype i = 12; i + 8 <= end;) {
        const qsizetype size = qFromLittleEndian<quint32>(f.constData() + i + 4), length = 8 + size + (size & 1);
        if (size > end - i - 8) return {};
        const QByteArray name = f.mid(i, 4);
        if (name == "VP8X" || name == "VP8 " || name == "VP8L" || name == "ALPH" || name == "ICCP" || name == "ANIM" || name == "ANMF") {
            out += f.mid(i, length);
            if (name == "VP8X" && size >= 1) out[out.size() - length + 8] = char(uchar(f[i + 8]) & ~0x0c);   // no EXIF, no XMP
        }
        i += length;
    }
    qToLittleEndian<quint32>(quint32(out.size() - 8), out.data() + 4);
    return out;
}

}  // namespace

QByteArray withoutHiddenData(const QByteArray& file, const QByteArray& format) {
    if (format == "jpeg") return jpeg(file);
    if (format == "png") return png(file);
    if (format == "webp") return webp(file);
    return {};
}

}  // namespace wb::exporting
