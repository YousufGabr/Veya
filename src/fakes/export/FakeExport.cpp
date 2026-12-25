// Stand-in: PNG only, objects drawn simply.
#include "Services.h"
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
namespace wb {
namespace {
struct Exporter final : IExporter {
    explicit Exporter(Services& s) : m_services(s) {}
    ExportPlan plan(const BoardSnapshot& b, const ExportOptions& o) const override {
        QRectF r;
        for (const auto& x : b.objects) r = r.isNull() ? worldBounds(*x) : r.united(worldBounds(*x));
        if (r.isNull()) return {{}, {}, false, tr("The board is empty.")};
        const double m = std::max(48.0, 0.05 * std::max(r.width(), r.height()));
        r.adjust(-m, -m, m, m);
        const double limit = std::min({16384.0 / r.width(), 16384.0 / r.height(), std::sqrt(1e8 / (r.width() * r.height()))});
        const double s = std::min(o.scale, limit);
        const bool reduced = s < o.scale;
        return {r, QSize(int(r.width() * s), int(r.height() * s)).expandedTo({1, 1}), reduced,
                reduced ? tr("The picture is reduced to fit the largest size.") : QString()};
    }
    void start(BoardSnapshot b, IAssetStore& assets, ExportOptions o) override {
        const ExportPlan p = plan(b, o);
        if (p.area.isEmpty()) { emit failed(p.note); return; }
        if (o.format != ExportFormat::Png) { emit failed(tr("Only PNG is available yet.")); return; }
        QImage i(p.pixels, QImage::Format_ARGB32_Premultiplied);
        i.fill(b.style.background);
        QPainter q(&i);
        q.setRenderHint(QPainter::Antialiasing);
        q.scale(p.pixels.width() / p.area.width(), p.pixels.height() / p.area.height());
        q.translate(-p.area.topLeft());
        for (const auto& x : b.objects) {
            q.save();
            q.setTransform(worldTransform(*x), true);
            if (isInk(x->type())) {
                QPainterPath path;
                for (const auto& r : m_services.ink->outline(*x, 0.1)) { path.addPolygon(r); path.closeSubpath(); }
                const QRgb c = std::visit([](const auto& d) -> QRgb { if constexpr (requires { d.thickness; } || requires { d.rings; }) return d.color; else return 0; }, x->data);
                q.fillPath(path, QColor(c));
            } else if (x->type() == ObjectType::TextBox || x->type() == ObjectType::Note) {
                if (const auto* n = x->as<NoteData>()) q.fillRect(QRectF(-n->size.width() / 2, -n->size.height() / 2, n->size.width(), n->size.height()), QColor(n->fill));
                q.translate(m_services.text->topLeft(*x));
                m_services.text->layout(*x)->drawContents(&q);
            } else m_services.content->paint(q, *x, assets);
            q.restore();
        }
        q.end();
        emit progress(1);
        if (i.save(o.path, "PNG")) emit finished(o.path); else emit failed(tr("The file could not be written: %1").arg(o.path));
    }
    void cancel() override {}
    bool busy() const override { return false; }
    Services& m_services;
};
}  // namespace
void installExport(Services& s) { s.exporter = s.make<Exporter>(s); }
}  // namespace wb
