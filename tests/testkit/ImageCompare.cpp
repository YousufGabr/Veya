#include "ImageCompare.h"
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <cstdlib>

namespace wbtest {
Difference compare(const QImage& x, const QImage& y, int tolerance) {
    if (x.size() != y.size() || x.isNull()) return {255, 1, {}};
    const QImage a = x.convertToFormat(QImage::Format_ARGB32), b = y.convertToFormat(QImage::Format_ARGB32);
    Difference d;
    d.picture = QImage(a.size(), QImage::Format_ARGB32);
    double sum = 0;
    qint64 bad = 0;
    for (int j = 0; j < a.height(); ++j) {
        const auto *p = reinterpret_cast<const QRgb*>(a.constScanLine(j)), *q = reinterpret_cast<const QRgb*>(b.constScanLine(j));
        auto* o = reinterpret_cast<QRgb*>(d.picture.scanLine(j));
        for (int i = 0; i < a.width(); ++i) {
            const int r = std::abs(qRed(p[i]) - qRed(q[i])), g = std::abs(qGreen(p[i]) - qGreen(q[i])), l = std::abs(qBlue(p[i]) - qBlue(q[i]));
            const int m = std::max({r, g, l});
            sum += (r + g + l) / 3.0;
            bad += m > tolerance;
            o[i] = m > tolerance ? 0xffff0000 : qRgb(255 - m, 255 - m, 255 - m);
        }
    }
    const double n = double(a.width()) * a.height();
    d.mean = sum / n;
    d.changed = double(bad) / n;
    return d;
}
QString matchesReference(const QImage& actual, const QString& file, double allowed, int tolerance) {
    if (!QFileInfo::exists(file) || qEnvironmentVariableIsSet("WB_UPDATE_REFERENCES")) {
        QDir().mkpath(QFileInfo(file).path());
        return actual.save(file) ? QString() : QStringLiteral("cannot write ") + file;
    }
    const Difference d = compare(actual, QImage(file), tolerance);
    if (d.changed <= allowed) return {};
    const QString base = QFileInfo(file).completeBaseName();
    actual.save(base + QStringLiteral("-actual.png"));
    d.picture.save(base + QStringLiteral("-difference.png"));
    return QStringLiteral("%1: %2 % of the pixels differ").arg(base).arg(d.changed * 100, 0, 'f', 2);
}
}  // namespace wbtest
