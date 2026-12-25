// PNG and JPG: horizontal strips of one picture, drawn on several threads, then encoded.
#include "BoardPainter.h"
#include <QImage>
#include <QImageWriter>
#include <cmath>
#include <mutex>

namespace wb::exporting {
namespace {

constexpr double MaxTilePixels = 4e7;

struct Item {
    std::once_flag once;
    QVector<QPolygonF> ink;               // not a QPainterPath: drawing one from several threads is not safe
    QImage tile;                          // an image or PDF page, already in the picture's pixels
    QPoint tileAt;
    std::atomic<int> stripsLeft{0};
};

}  // namespace

QString writeRaster(Job& job, QIODevice& file) {
    const QRectF area = job.plan.area;
    const QSize size = job.plan.pixels;
    QTransform toPixels;
    toPixels.scale(size.width() / area.width(), size.height() / area.height());
    toPixels.translate(-area.left(), -area.top());

    // Not a format with blue first: there, Qt smooths text with colored edges, made for LCD screens.
    QImage picture(size, QImage::Format_RGBX8888);
    if (picture.isNull()) return Text::tr("There is not enough memory for a picture of this size. Choose a smaller scale.");
    const double perMeter = UnitsPerInch / 0.0254 * size.width() / area.width();
    picture.setDotsPerMeterX(qRound(perMeter));
    picture.setDotsPerMeterY(qRound(perMeter));

    const auto& objects = job.board.objects;
    const int threads = job.pool.maxThreadCount();
    const int stripHeight = std::clamp(size.height() / (threads * 4) + 1, 64, 1024);
    const int strips = (size.height() + stripHeight - 1) / stripHeight;
    std::vector<std::vector<qsizetype>> content(static_cast<size_t>(strips));
    std::vector<Item> items(static_cast<size_t>(objects.size()));
    for (qsizetype i = 0; i < objects.size(); ++i) {
        const QRectF r = toPixels.mapRect(drawnBounds(*objects[i])).adjusted(-2, -2, 2, 2);
        const int a = std::clamp(int(std::floor(r.top())) / stripHeight, 0, strips - 1);
        const int b = std::clamp(int(std::floor(r.bottom())) / stripHeight, 0, strips - 1);
        for (int s = a; s <= b; ++s) content[size_t(s)].push_back(i);
        items[size_t(i)].stripsLeft = b - a + 1;
    }

    const BoardPainter painter(job.services, job.assets, job.board, 0.1 * area.width() / size.width());
    uchar* const bits = picture.bits();
    const qsizetype line = picture.bytesPerLine();
    std::atomic<int> done{0};
    parallel(job, strips, [&](qsizetype s) {
        const int top = int(s) * stripHeight, height = std::min(stripHeight, size.height() - top);
        QImage strip(bits + top * line, size.width(), height, line, picture.format());
        QPainter p(&strip);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        const QTransform view = toPixels * QTransform::fromTranslate(0, -top);
        p.setTransform(view);
        painter.background(p, view.inverted().mapRect(QRectF(0, 0, size.width(), height)), job.options.pattern);
        for (const qsizetype i : content[size_t(s)]) {
            if (job.cancelled) return;
            const Object& o = *objects[i];
            Item& item = items[size_t(i)];
            std::call_once(item.once, [&] {
                item.ink = painter.inkRings(o);
                if (item.stripsLeft < 2 || (o.type() != ObjectType::Image && o.type() != ObjectType::PdfPage)) return;
                // Decode large pictures once, not once per strip.
                const QRect r = toPixels.mapRect(drawnBounds(o)).toAlignedRect().adjusted(-1, -1, 1, 1) & picture.rect();
                if (r.isEmpty() || double(r.width()) * r.height() > MaxTilePixels) return;
                QImage tile(r.size(), QImage::Format_RGBA8888_Premultiplied);
                if (tile.isNull()) return;
                tile.fill(Qt::transparent);
                QPainter q(&tile);
                q.setRenderHints(p.renderHints());
                q.setTransform(toPixels * QTransform::fromTranslate(-r.x(), -r.y()));
                painter.draw(q, o, {}, true);
                q.end();
                item.tile = std::move(tile);
                item.tileAt = r.topLeft();
            });
            if (item.tile.isNull()) {
                const QRectF visible = item.ink.isEmpty() ? QRectF() : (worldTransform(o) * view).inverted().mapRect(QRectF(-2, -2, size.width() + 4, height + 4));
                painter.draw(p, o, BoardPainter::pathOf(item.ink, visible), true);
            }
            else {
                p.setTransform({});
                p.drawImage(item.tileAt - QPoint(0, top), item.tile);
                p.setTransform(view);
            }
            if (--item.stripsLeft == 0) { item.ink = {}; item.tile = {}; }
        }
        p.end();
        job.fraction = 0.7 * ++done / strips;
    });
    if (job.cancelled) return {};

    // The encoder does not say how far it is, so the size of the file so far has to serve as an estimate.
    const double expected = double(size.width()) * size.height() * 0.15;
    Output out(job, file, [&](qint64 bytes) { job.fraction = 0.7 + 0.29 * (1 - std::exp(-double(bytes) / expected)); });
    QImageWriter writer(&out, job.options.format == ExportFormat::Jpg ? "jpg" : "png");
    if (job.options.format == ExportFormat::Jpg) writer.setQuality(92);
    return writer.write(picture) || job.cancelled ? QString() : writer.errorString();
}

}  // namespace wb::exporting
