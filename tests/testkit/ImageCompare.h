// Compares pictures with a tolerance for antialiasing differences.
#pragma once
#include <QImage>
#include <QString>

namespace wbtest {
struct Difference {
    double mean = 0;          // average difference per channel, 0 to 255
    double changed = 0;       // share of pixels that differ by more than the tolerance, 0 to 1
    QImage picture;           // differences in red
};
Difference compare(const QImage& a, const QImage& b, int tolerance = 32);
// Compares with a stored picture. Creates it if it is missing or WB_UPDATE_REFERENCES is set (then look at it!).
// On failure, writes <name>-actual.png and <name>-difference.png to the working folder. Returns an error text or "".
QString matchesReference(const QImage& actual, const QString& file, double allowedShare = 0.002, int tolerance = 40);
}  // namespace wbtest
