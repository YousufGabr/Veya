// Helpers for the tests of this module.
#pragma once
#include "TestBoard.h"
#include <cmath>

namespace edittest {
using namespace wb;

inline QVector<QByteArray> state(const Document& d) {
    QVector<QByteArray> v;
    for (const auto& o : d.inOrder()) v << encodeObject(*o);
    return v;
}
inline double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

// Remembers what the module shows on the canvas, and passes it on.
struct SpyCanvas final : ICanvas {
    explicit SpyCanvas(ICanvas& r) : real(r) {}
    QQuickItem* item() override { return real.item(); }
    void setSession(IBoardSession* s) override { real.setSession(s); }
    Viewport view() const override { return real.view(); }
    void setView(Viewport v, bool a) override { real.setView(v, a); }
    void zoomAt(QPointF p, double f) override { real.zoomAt(p, f); }
    void fitContent(bool a) override { real.fitContent(a); }
    QPointF toBoard(QPointF p) const override { return real.toBoard(p); }
    QPointF toScreen(QPointF p) const override { return real.toScreen(p); }
    void setLive(const LiveInk* l) override { real.setLive(l); }
    void setPreview(const QVector<ObjectPtr>& v) override { preview = v; if (forward) real.setPreview(v); }
    void lift(const QSet<ObjectId>& s, const QTransform& t) override { lifted = s; liftedBy = t; real.lift(s, t); }
    void drop() override { lifted.clear(); real.drop(); }
    void setHidden(const QSet<ObjectId>& s) override { hidden = s; real.setHidden(s); }
    void setFaded(const QSet<ObjectId>& s) override { faded = s; real.setFaded(s); }
    void setSelectionFrame(const std::optional<SelectionFrame>& f) override { frame = f; real.setSelectionFrame(f); }
    void setMarquee(const std::optional<QRectF>& r) override { marquee = r; real.setMarquee(r); }
    void setLasso(const QPolygonF& p) override { lasso = p; real.setLasso(p); }
    void setEraserCircle(const std::optional<EraserCircle>& e) override { circle = e; real.setEraserCircle(e); }
    void requestThumbnail(QSize s, std::function<void(QImage)> f) override { real.requestThumbnail(s, std::move(f)); }
    bool clean() const { return preview.isEmpty() && lifted.isEmpty() && hidden.isEmpty() && faded.isEmpty() && !marquee && lasso.isEmpty(); }
    ICanvas& real;
    bool forward = true;       // false: previews are not drawn, to measure only this module
    QVector<ObjectPtr> preview;
    QSet<ObjectId> lifted, hidden, faded;
    QTransform liftedBy;
    std::optional<SelectionFrame> frame;
    std::optional<QRectF> marquee;
    QPolygonF lasso;
    std::optional<EraserCircle> circle;
};

struct EditBoard : wbtest::TestBoard {
    explicit EditBoard(const BoardSnapshot& s = {}, const AssetMap& a = {}) : TestBoard(s, a), spy(*canvas), ctx{*session, spy, selection, *services.settings, services, session->pens().first(), {}} {
        services.edit->setContext(&ctx);
    }
    ~EditBoard() { services.edit->setContext(nullptr); }
    ObjectPtr add(const ObjectPtr& o) { doc().apply({{}, {{nullptr, o}}, {}, {}}); return doc().object(o->id); }
    void send(ITool& t, Phase ph, QPointF board, Qt::KeyboardModifiers m = {}, int clicks = 1, Device d = Device::Mouse) {
        t.event({d, ph, spy.toScreen(board), board, 0.5, false, ph == Phase::Release || ph == Phase::Hover ? Qt::NoButton : Qt::LeftButton, m, clicks, mouseTime += 5000}, ctx);
    }
    void drag(ITool& t, const QList<QPointF>& p, Qt::KeyboardModifiers m = {}) {
        send(t, Phase::Press, p.first(), m);
        for (const auto& q : p) send(t, Phase::Move, q, m);
        send(t, Phase::Release, p.last(), m);
    }
    // Where a handle is on the board. (0, 0) is the rotation handle.
    QPointF handle(int x, int y) const {
        const auto& f = *spy.frame;
        QPointF p(x * f.size.width() / 2, y * f.size.height() / 2);
        if (!x && !y) p = QPointF(0, -f.size.height() / 2 - RotateHandleOffsetPx / spy.view().zoom);
        QTransform t;
        t.rotate(f.rotation);
        return f.center + t.map(p);
    }
    SpyCanvas spy;
    ToolContext ctx;
};
}  // namespace edittest
