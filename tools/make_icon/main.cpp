// Turns an SVG into a Windows icon with several sizes. Usage: make_icon in.svg out.ico
#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc != 3) return 2;
    QSvgRenderer svg(QString::fromLocal8Bit(argv[1]));
    if (!svg.isValid()) return 1;
    const int sizes[] = {16, 24, 32, 48, 64, 128, 256};
    QList<QByteArray> pictures;
    for (int s : sizes) {
        QImage i(s, s, QImage::Format_ARGB32);
        i.fill(Qt::transparent);
        QPainter p(&i);
        p.setRenderHint(QPainter::Antialiasing);
        svg.render(&p);
        p.end();
        QByteArray b;
        QBuffer f(&b);
        i.save(&f, "PNG");
        pictures << b;
    }
    QFile out(QString::fromLocal8Bit(argv[2]));
    if (!out.open(QIODevice::WriteOnly)) return 1;
    QDataStream d(&out);
    d.setByteOrder(QDataStream::LittleEndian);
    d << quint16(0) << quint16(1) << quint16(pictures.size());
    quint32 offset = quint32(6 + 16 * pictures.size());
    for (qsizetype i = 0; i < pictures.size(); ++i) {
        const quint8 s = sizes[i] == 256 ? 0 : quint8(sizes[i]);
        d << s << s << quint8(0) << quint8(0) << quint16(1) << quint16(32) << quint32(pictures[i].size()) << offset;
        offset += quint32(pictures[i].size());
    }
    for (const auto& p : pictures) d.writeRawData(p.constData(), int(p.size()));
    return 0;
}
