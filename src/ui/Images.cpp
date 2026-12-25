#include "Images.h"
#include "BoardsModel.h"
#include "Grain.h"
#include <QFile>
#include <QPainter>
#include <QPainterPath>
#include <QQmlEngine>
#include <QSvgRenderer>

namespace wb {
namespace {
// "image://wbicon/<name>/<rrggbb>": the icon with currentColor replaced.
class Icons final : public QQuickImageProvider {
public:
    Icons() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override {
        const QString name = id.section(u'/', 0, 0), color = id.section(u'/', 1, 1);
        QFile f(QStringLiteral(":/wb/ui/icons/%1.svg").arg(name));
        if (!f.open(QIODevice::ReadOnly)) { qWarning("No icon named %s", qPrintable(name)); return {}; }
        QSvgRenderer r(f.readAll().replace("currentColor", '#' + color.toLatin1()));
        QSize s = requested;
        if (s.width() <= 0 || s.height() <= 0) s = r.defaultSize();
        if (size) *size = s;
        QImage i(s, QImage::Format_ARGB32_Premultiplied);
        i.fill(Qt::transparent);
        QPainter p(&i);
        p.setRenderHint(QPainter::Antialiasing);
        r.render(&p, QRectF(QPointF(), r.viewBoxF().size().scaled(s, Qt::KeepAspectRatio)));
        return i;
    }
};
class Thumbs final : public QQuickImageProvider {
public:
    Thumbs() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        const QImage i = Thumbnails::instance().get(id.section(u'/', 0, 0));
        if (size) *size = i.size();
        return i;
    }
};
}  // namespace

void addImageProviders(QQmlEngine* e) {
    e->addImageProvider(QStringLiteral("wbicon"), new Icons);
    e->addImageProvider(QStringLiteral("wbthumb"), new Thumbs);
}

Services* PenPreview::services = nullptr;

PenPreview::PenPreview(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &PenPreview::changed, this, [this] { update(); });
}

void PenPreview::paint(QPainter* p) {
    const double w = width(), h = height(), thick = std::min(m_thickness, h * 0.8);
    const double margin = 14 + thick / 2, rise = std::max(0.0, std::min(h * 0.28, (h - thick) / 2 - 4));
    StrokeData s;
    s.texture = Texture(m_texture);
    s.color = m_color.rgb();
    s.thickness = float(thick);
    constexpr int N = 60;
    for (int i = 0; i <= N; ++i) {
        const double t = double(i) / N;
        const double pressure = s.texture == Texture::Highlighter ? 0.5 : 0.25 + 0.5 * std::sin(t * M_PI);
        s.points << InkPoint{float(margin + t * (w - 2 * margin) - w / 2), float(-std::sin(t * 2 * M_PI) * rise), float(pressure)};
    }
    Object o;
    o.data = s;
    QPainterPath path;
    for (const auto& r : services->ink->outline(o, 0.1)) { path.addPolygon(r); path.closeSubpath(); }
    if (s.texture == Texture::Highlighter) {          // over a line of writing, to show that it stays readable
        p->setPen(QPen(QColor(0x5b, 0x64, 0x70), 2, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(margin + 10, h / 2), QPointF(w - margin - 10, h / 2));
        p->setCompositionMode(QPainter::CompositionMode_Darken);
    }
    if (s.texture != Texture::Pencil) {
        p->translate(w / 2, h / 2);
        p->fillPath(path, QColor(s.color));
        return;
    }
    const double dpr = p->device()->devicePixelRatio() * p->transform().m11();
    QImage i(QSize(int(std::ceil(w * dpr)), int(std::ceil(h * dpr))), QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    {
        QPainter q(&i);
        q.setRenderHint(QPainter::Antialiasing);
        q.scale(dpr, dpr);
        q.translate(w / 2, h / 2);
        q.fillPath(path, QColor(s.color));
    }
    for (int y = 0; y < i.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(i.scanLine(y));
        for (int x = 0; x < i.width(); ++x) {
            if (!qAlpha(line[x])) continue;
            const float g = grain({x / dpr - w / 2, y / dpr - h / 2}, 0.5f);
            line[x] = qRgba(int(qRed(line[x]) * g), int(qGreen(line[x]) * g), int(qBlue(line[x]) * g), int(qAlpha(line[x]) * g));
        }
    }
    p->drawImage(QRectF(0, 0, i.width() / dpr, i.height() / dpr), i);
}
}  // namespace wb
