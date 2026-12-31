#include "CanvasItem.h"
#include "Thumbnail.h"
#include <QPainterPath>
#include <QTextDocument>
#include <QTextOption>
#include <QtQml>
#include <algorithm>
#include <cmath>
#include <windows.h>

namespace wb {
using namespace render;
Services* Canvas::services = nullptr;

namespace {
constexpr qint64 MeshLimit = 256ll << 20;
constexpr int NewTextsPerFrame = 24;
constexpr double SmallestText = 4;                      // device pixels. Below, texts are bars
constexpr double LargestFieldText = 90;                 // above, letters are drawn as curves
constexpr double LassoDashPx = 5, LassoGapPx = 4;
const QRgb Accent = qRgb(0x23, 0x8f, 0x9c);   // the teal of the interface, a little deeper for white boards

bool touches(const QRectF& a, const QRectF& b) { return a.left() <= b.right() && a.right() >= b.left() && a.top() <= b.bottom() && a.bottom() >= b.top(); }
bool animationsAllowed() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on;
}
double sizeFactor(const QTransform& t) { return std::sqrt(std::abs(t.determinant())); }
QPolygonF box(QRectF r) { return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}; }
QPolygonF circle(QPointF c, double r) {
    QPolygonF p;
    const int n = std::clamp(int(r * 3), 24, 160);
    for (int i = 0; i < n; ++i) p << c + QPointF(std::cos(i * 2 * M_PI / n), std::sin(i * 2 * M_PI / n)) * r;
    return p;
}
QRectF grown(QRectF r, double m) { return r.adjusted(-m, -m, m, m); }
}  // namespace

Canvas::Canvas(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 3, 2, 6));
    m_thumbnailPool.setMaxThreadCount(1);
    m_thumbnailPool.setThreadPriority(QThread::LowPriority);
    if (services && services->content)
        connect(services->content, &IContentSource::ready, this, [this](ObjectId id) { if (m_pictures.ready(id)) refresh(); }, Qt::QueuedConnection);
}
Canvas::~Canvas() {
    *m_cancelThumbnails = true;
    m_pool.waitForDone();
    m_thumbnailPool.waitForDone();
}

void Canvas::refresh() { polish(); update(); }

// ---- board ----

void Canvas::setSession(IBoardSession* s) {
    stopAnimation();
    if (m_session) {
        m_session->document().disconnect(this);
        m_session->disconnect(this);
    }
    *m_cancelThumbnails = true;
    m_thumbnailPool.waitForDone();                      // it may still read the board's pictures
    m_cancelThumbnails = std::make_shared<std::atomic<bool>>(false);
    m_session = s;
    ++m_generation;
    m_wanted = m_shown = m_target = {};
    m_live.reset(); m_liveEnded = false; m_ghosts.clear();
    m_remoteLives.clear();
    m_localPreviewObjs.clear(); m_remotePreviewObjs.clear();
    m_localLiftIds.clear(); m_localLift = {}; m_remoteLifts.clear();
    m_pictures.clear();
    m_frame.reset(); m_marquee.reset(); m_lasso.clear(); m_eraser.reset();
    m_frameMesh.reset(); m_marqueeMesh.reset(); m_lassoMesh.reset(); m_eraserMesh.reset(); m_badgeMesh.reset(); m_badge.reset();
    if (s) {
        m_view = s->viewport();
        m_view.zoom = std::clamp(m_view.zoom, MinZoom, MaxZoom);
        connect(&s->document(), &Document::changed, this, &Canvas::documentChanged);
        connect(&s->document(), &Document::reset, this, &Canvas::loadAll);
        if (auto* live = dynamic_cast<ILiveSession*>(s)) {
            connect(live, &ILiveSession::assetLoaded, this, [this](const AssetHash& hash) {
                if (!m_session) return;
                services->content->assetChanged(hash);
                bool touched = false;
                for (const auto& o : m_session->document().inOrder()) {
                    const auto* img = o->as<ImageData>();
                    const auto* pdf = o->as<PdfPageData>();
                    if ((img && img->asset == hash) || (pdf && pdf->asset == hash)) {
                        m_pictures.ready(o->id);
                        touched = true;
                    }
                }
                if (touched) refresh();
            });
            connect(live, &ILiveSession::remoteLiveInkChanged, this, [this](const QString& userId, const std::optional<LiveInk>& ink) {
                if (!ink || ink->stroke.points.isEmpty()) {
                    if (const auto ended = m_remoteLives.take(userId)) {
                        // Stays until the finished stroke is on the screen, as with the user's own ink.
                        if (m_shown.serial != m_wanted.serial) m_ghosts.push_back({ended, m_wanted.serial});
                        refresh();
                    }
                    return;
                }
                auto& ls = m_remoteLives[userId];
                if (!ls || !ls->accepts(*ink)) {
                    ls = std::make_shared<LiveStroke>(m_grave);
                }
                ls->update(*ink);
                refresh();
            });
            connect(live, &ILiveSession::remotePreviewChanged, this, [this](const QString& userId, const QVector<ObjectPtr>& objects) {
                if (objects.isEmpty()) {
                    if (!m_remotePreviewObjs.remove(userId)) return;
                } else {
                    m_remotePreviewObjs.insert(userId, objects);
                }
                rebuildPreviewSlots();
            });
            connect(live, &ILiveSession::remoteLiftChanged, this, [this](const QString& userId, const QSet<ObjectId>& ids, const QTransform& transform) {
                if (ids.isEmpty()) {
                    if (!m_remoteLifts.remove(userId)) return;
                } else {
                    m_remoteLifts.insert(userId, {ids, transform});
                }
                rebuildLifted();
            });
        }
        loadAll();
    }
    emit viewChanged();
    refresh();
}
void Canvas::loadAll() {
    m_wanted.serial = ++m_lastChange;
    m_wanted.slots_.clear();
    divide(m_session->document().inOrder(), m_wanted.serial, false, m_wanted.slots_);
    m_shown.slots_ = m_wanted.slots_;                   // there is no old state to keep, so parts appear as soon as they are ready
    m_shown.serial = m_wanted.serial;
    refresh();
}
void Canvas::documentChanged(const Command& c) {
    if (c.changes.isEmpty()) { refresh(); return; }
    m_wanted.serial = ++m_lastChange;
    edit(m_wanted.slots_, c.changes, m_wanted.serial);
    refresh();
}

// ---- view ----

double Canvas::scale() const { return m_view.zoom * (window() ? window()->effectiveDevicePixelRatio() : 1.0); }
QTransform Canvas::boardToItem() const {
    return QTransform(m_view.zoom, 0, 0, m_view.zoom, width() / 2 - m_view.center.x() * m_view.zoom, height() / 2 - m_view.center.y() * m_view.zoom);
}
QPointF Canvas::toBoard(QPointF p) const { return m_view.center + (p - QPointF(width(), height()) / 2) / m_view.zoom; }
QPointF Canvas::toScreen(QPointF p) const { return (p - m_view.center) * m_view.zoom + QPointF(width(), height()) / 2; }
QRectF Canvas::seen(double margin) const {
    const QSizeF s = size() / m_view.zoom * (1 + 2 * margin);
    return {m_view.center.x() - s.width() / 2, m_view.center.y() - s.height() / 2, s.width(), s.height()};
}
void Canvas::applyView(Viewport v) {
    if (v.center == m_view.center && v.zoom == m_view.zoom) return;
    m_view = v;
    emit viewChanged();
    refresh();
}
void Canvas::stopAnimation() { if (m_animation) m_animation->stop(); }
void Canvas::setView(Viewport v, bool animate) {
    stopAnimation();
    v.zoom = std::isfinite(v.zoom) ? std::clamp(v.zoom, MinZoom, MaxZoom) : 1;
    if (!std::isfinite(v.center.x()) || !std::isfinite(v.center.y())) v.center = m_view.center;
    if (m_session) m_session->setViewport(v);
    if (!animate || !window() || !window()->isExposed() || !animationsAllowed()) { applyView(v); return; }
    if (!m_animation) {
        m_animation = new QVariantAnimation(this);
        m_animation->setDuration(150);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
        m_animation->setStartValue(0.0);
        m_animation->setEndValue(1.0);
    }
    m_animation->disconnect(this);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this, from = m_view, v](const QVariant& at) {
        const double t = at.toDouble();
        if (t >= 1) { applyView(v); return; }
        // The zoom changes evenly to the eye, and the point that has the same place before and after stays still.
        const double zoom = from.zoom * std::pow(v.zoom / from.zoom, t);
        const double way = std::abs(v.zoom / from.zoom - 1) < 1e-6 ? t : (1 / from.zoom - 1 / zoom) / (1 / from.zoom - 1 / v.zoom);
        applyView({from.center + (v.center - from.center) * way, zoom});
    });
    m_animation->start();
}
void Canvas::zoomAt(QPointF screen, double factor) {
    if (!(factor > 0)) return;
    const QPointF fixed = toBoard(screen);
    Viewport v = m_view;
    v.zoom = std::clamp(v.zoom * factor, MinZoom, MaxZoom);
    v.center = fixed - (screen - QPointF(width(), height()) / 2) / v.zoom;
    setView(v, false);
}
void Canvas::fitContent(bool animate) {
    const QRectF r = m_session ? m_session->document().contentBounds() : QRectF();
    if ((r.width() <= 0 && r.height() <= 0) || width() <= 0) { setView({}, animate); return; }
    setView({r.center(), std::min({1.0, width() / (r.width() + 96), height() / (r.height() + 96)})}, animate);
}
void Canvas::geometryChange(const QRectF& a, const QRectF& b) {
    QQuickItem::geometryChange(a, b);
    if (a.size() != b.size()) { emit viewChanged(); refresh(); }
}
void Canvas::itemChange(ItemChange c, const ItemChangeData& data) {
    QQuickItem::itemChange(c, data);
    if (c == ItemDevicePixelRatioHasChanged || (c == ItemSceneChange && data.window) || (c == ItemVisibleHasChanged && data.boolValue)) refresh();
}

// ---- tools ----

void Canvas::setLive(const LiveInk* l) {
    if (!l || l->stroke.points.isEmpty()) {
        if (!m_live) return;
        m_liveEnded = true;                             // decided in updatePolish, when the document is up to date
        if (auto* live = dynamic_cast<ILiveSession*>(m_session)) live->clearLiveInk();
    } else {
        if (!m_live || m_liveEnded || !m_live->accepts(*l)) {
            if (m_live && m_liveEnded) m_ghosts.push_back({m_live, m_wanted.serial});
            m_live = std::make_shared<LiveStroke>(m_grave);
            m_liveEnded = false;
        }
        m_live->update(*l);
        if (auto* live = dynamic_cast<ILiveSession*>(m_session)) live->sendLiveInk(*l);
    }
    refresh();
}
void Canvas::rebuildPreviewSlots() {
    QVector<ObjectPtr> merged;
    QSet<ObjectId> seen;
    const auto addUnique = [&](const QVector<ObjectPtr>& list) {
        for (const auto& o : list) {
            if (!o || seen.contains(o->id)) continue;
            seen.insert(o->id);
            merged << o;
        }
    };
    addUnique(m_localPreviewObjs);
    for (const auto& list : std::as_const(m_remotePreviewObjs)) {
        addUnique(list);
    }
    Changes& c = m_wanted.changes;
    if (merged.isEmpty() && c.preview.isEmpty()) return;
    c.serial = ++m_lastChange;
    c.preview.clear(); c.previewSlots.clear();
    std::stable_sort(merged.begin(), merged.end(), [](const ObjectPtr& a, const ObjectPtr& b) {
        return a->z.isEmpty() || b->z.isEmpty() ? !a->z.isEmpty() && b->z.isEmpty() : before(a, b);
    });
    c.previewOrder = merged;
    divide(merged, c.serial, false, c.previewSlots);
    for (const auto& s : c.previewSlots) for (qsizetype i = 0; i < s->objects.size(); ++i) {
        c.preview.insert(s->objects[i]->id, {s, int(i)});
    }
    refresh();
}
void Canvas::rebuildLifted() {
    QHash<ObjectId, QTransform> merged;
    for (const auto& pair : std::as_const(m_remoteLifts)) {
        for (const ObjectId& id : pair.first) {
            merged.insert(id, pair.second);
        }
    }
    for (const ObjectId& id : std::as_const(m_localLiftIds)) {
        merged.insert(id, m_localLift);
    }
    Changes& c = m_wanted.changes;
    if (merged == c.lifted) return;
    c.lifted = std::move(merged);
    c.serial = ++m_lastChange;
    refresh();
}
void Canvas::setPreview(const QVector<ObjectPtr>& v) {
    if (v.isEmpty() && m_localPreviewObjs.isEmpty()) return;
    m_localPreviewObjs = v;
    rebuildPreviewSlots();
    if (auto* live = dynamic_cast<ILiveSession*>(m_session)) live->sendLivePreview(v);
}
void Canvas::lift(const QSet<ObjectId>& ids, const QTransform& t) {
    if (ids == m_localLiftIds && (t == m_localLift || ids.isEmpty())) return;
    m_localLiftIds = ids;
    m_localLift = t;
    rebuildLifted();
    if (auto* live = dynamic_cast<ILiveSession*>(m_session)) live->sendLiveLift(ids, t);
}
void Canvas::drop() { lift({}, {}); }
void Canvas::setHidden(const QSet<ObjectId>& v) {
    if (v == m_wanted.changes.hidden) return;
    m_wanted.changes.hidden = v; m_wanted.changes.serial = ++m_lastChange;
    refresh();
}
void Canvas::setFaded(const QSet<ObjectId>& v) {
    if (v == m_wanted.changes.faded) return;
    m_wanted.changes.faded = v; m_wanted.changes.serial = ++m_lastChange;
    refresh();
}
void Canvas::setSelectionFrame(const std::optional<SelectionFrame>& f) {
    if (!f && !m_frame) return;
    if (f && m_frame && f->center == m_frame->center && f->size == m_frame->size && f->rotation == m_frame->rotation
        && f->handles == m_frame->handles && f->badge == m_frame->badge && f->line == m_frame->line) return;
    if (!f || !m_frame || f->badge != m_frame->badge) { m_badge.reset(); m_badgeMesh.reset(); }
    if (!f || !m_frame || f->size != m_frame->size || f->handles != m_frame->handles || f->line != m_frame->line) m_frameMesh.reset();
    m_frame = f;
    refresh();
}
void Canvas::setMarquee(const std::optional<QRectF>& r) {
    if (r == m_marquee) return;
    m_marquee = r;
    m_marqueeMesh.reset();
    refresh();
}
void Canvas::setLasso(const QPolygonF& p) {
    if (p == m_lasso) return;
    m_lasso = p;
    m_lassoMesh.reset();
    refresh();
}
void Canvas::setEraserCircle(const std::optional<EraserCircle>& e) {
    if (!e && !m_eraser) return;
    if (e && m_eraser && e->screen == m_eraser->screen && e->radiusPx == m_eraser->radiusPx) return;
    if (!e || !m_eraser || e->radiusPx != m_eraser->radiusPx) m_eraserMesh.reset();
    m_eraser = e;
    refresh();
}
void Canvas::requestThumbnail(QSize max, std::function<void(QImage)> done) {
    const auto objects = m_session ? m_session->document().inOrder() : QVector<ObjectPtr>();
    const BoardStyle style = m_session ? m_session->document().style() : BoardStyle();
    IAssetStore* assets = m_session ? &m_session->assets() : nullptr;
    m_thumbnailPool.start([this, objects, style, assets, max, done = std::move(done), cancel = m_cancelThumbnails, generation = m_generation]() mutable {
        QImage i = thumbnail(objects, style, max, *services, assets, *cancel);
        QMetaObject::invokeMethod(this, [this, i = std::move(i), done = std::move(done), generation] { if (generation == m_generation && done) done(i); }, Qt::QueuedConnection);
    });
}

// ---- building ----

bool Canvas::settled() const {
    return !m_committing && !m_filling && m_shown.serial == m_wanted.serial && m_shown.changes.serial == m_wanted.changes.serial && m_ghosts.empty();
}
qint64 Canvas::meshBytes() const { qint64 b = 0; for (const auto& s : m_shown.slots_) b += s->bytes(); return b; }

QRectF Canvas::boundsOf(const Slot& s, const Changes& c) const {
    if (c.lifted.isEmpty()) return s.bounds;
    QRectF r = s.bounds;
    for (const auto& o : s.objects) {
        if (const auto it = c.lifted.constFind(o->id); it != c.lifted.constEnd()) {
            r = r.united(it.value().mapRect(s.bounds));
        }
    }
    return r;
}
void Canvas::takeOver(const State& s) {
    if (s.serial > m_shown.serial) { m_shown.slots_ = s.slots_; m_shown.serial = s.serial; }
    if (s.changes.serial > m_shown.changes.serial) m_shown.changes = s.changes;
}

void Canvas::start(std::vector<Task> list, bool commit) {
    (commit ? m_committing : m_filling) = true;
    if (commit) m_target = m_wanted;
    auto tasks = std::make_shared<std::vector<Task>>(std::move(list));
    runTasks(m_pool, tasks, *services, m_grave, [this, t = tasks, commit, generation = m_generation]() mutable {
        // The tasks move along, because texts must be deleted on the main thread.
        QMetaObject::invokeMethod(this, [this, t = std::move(t), commit, generation] {
            (commit ? m_committing : m_filling) = false;
            for (auto& task : *t) attach(task);
            if (commit && generation == m_generation) takeOver(m_target);
            if (commit) m_target = {};
            refresh();
        }, Qt::QueuedConnection);
    });
}

void Canvas::updatePolish() {
    if (!window() || width() <= 0 || height() <= 0) return;
    ++m_round;
    const int lod = lodFor(scale());
    const QRectF area = seen();
    if (m_live && m_liveEnded) { m_ghosts.push_back({std::move(m_live), m_wanted.serial}); m_live.reset(); m_liveEnded = false; }

    if (m_shown.serial != m_wanted.serial || m_shown.changes.serial != m_wanted.changes.serial) {
        std::vector<Task> must;
        int texts = 0, weight = 0;
        bool onlyPreview = true;
        if (m_shown.serial != m_wanted.serial)
            for (const auto& s : m_wanted.slots_)
                if (s->serial > m_shown.serial && !s->any() && touches(boundsOf(*s, m_wanted.changes), area)) { must.push_back({s, lod}); onlyPreview = false; }
        for (const auto& s : m_wanted.changes.previewSlots)
            if (!s->any() && touches(boundsOf(*s, m_wanted.changes), area)) { must.push_back({s, lod}); if (s->kind == Slot::Ink) weight += s->weight; else ++texts; }
        if (onlyPreview && weight < 4000 && texts < 3) {  // small enough to do at once
            for (auto& t : must) { build(t, *services, m_grave); attach(t); }
            must.clear();
        }
        if (must.empty()) takeOver(m_wanted);
        else if (!m_committing) start(std::move(must), true);
    }
    std::erase_if(m_ghosts, [this](const Ghost& g) { return m_shown.serial >= g.until; });

    if (!m_filling) {                                   // what is visible, and then what lies close by
        std::vector<Task> fill;
        const QRectF close = seen(0.4);
        const size_t most = lod == 0 ? 64 : 24;
        for (int pass = 0; pass < 3 && fill.size() < most; ++pass)
            for (const auto& s : m_shown.slots_) {
                if (s->has(lod)) continue;
                const QRectF b = boundsOf(*s, m_shown.changes);
                const bool visible = touches(b, area);
                const int its = visible ? (s->any() ? 1 : 0) : (touches(b, close) && !s->any() ? 2 : 3);
                if (its != pass) continue;
                fill.push_back({s, lod});
                if (fill.size() >= most) break;
            }
        if (!fill.empty()) start(std::move(fill), false);
    }
    const double tolerance = lodTolerance(lod);
    for (const auto& g : m_ghosts) g.live->refresh(*services->ink, tolerance);
    for (const auto& ls : std::as_const(m_remoteLives)) ls->refresh(*services->ink, tolerance);
    if (m_live) m_live->refresh(*services->ink, tolerance);
    compose(area, lod);
    limitMemory();
    update();
}

void Canvas::limitMemory() {
    qint64 total = 0;
    for (const auto& s : m_shown.slots_) total += s->bytes();
    if (total <= MeshLimit) return;
    Slots old;
    for (const auto& s : m_shown.slots_) if (s->lastUsed != m_round && s->bytes() > 0) old.push_back(s);
    std::sort(old.begin(), old.end(), [](const SlotPtr& a, const SlotPtr& b) { return a->lastUsed < b->lastUsed; });
    for (const auto& s : old) {
        if (total <= MeshLimit * 9 / 10) break;
        total -= s->bytes();
        for (auto& m : s->mesh) m.reset();
        s->text.reset();
    }
}

// ---- drawing ----

void Canvas::compose(const QRectF& area, int lod) {
    Frame f;
    const double ratio = window()->effectiveDevicePixelRatio(), zoomed = scale();
    const BoardStyle style = m_session ? m_session->document().style() : BoardStyle();
    const bool dark = isDark(style.background);
    const Changes& changes = m_shown.changes;
    const bool plain = changes.none();
    const QTransform view = boardToItem();
    const auto liftOf = [&](const ObjectId& id) -> const QTransform* {
        const auto it = changes.lifted.constFind(id);
        return it != changes.lifted.constEnd() ? &it.value() : nullptr;
    };

    {   // paper
        Draw draw;
        draw.kind = Draw::Paper;
        const double spacing = std::max(1.0, double(style.spacing));
        const double distance = spacing * zoomed, logical = spacing * m_view.zoom;
        const double strength = std::clamp((logical - 6) / 8, 0.0, 1.0);
        const auto offset = [&](double half, double centre) { return float(std::fmod((half - centre * m_view.zoom) * ratio, distance)); };
        const float pattern = strength > 0 ? float(style.pattern) : 0;
        const float dot = float(std::max(m_view.zoom, 0.9) * ratio), line = float(std::max(1, qRound(ratio)));
        const float alpha = float(strength * patternOpacity(style)), light = dark ? alpha : 0.f;
        const float a[4] = {float(1 / ratio), pattern, style.pattern == Pattern::Dots ? dot : line, float(distance)};
        const float b[4] = {qRed(style.background) / 255.f, qGreen(style.background) / 255.f, qBlue(style.background) / 255.f, 1};
        const float c[4] = {light, light, light, alpha};
        const float e[4] = {float(width() * ratio), float(height() * ratio), offset(width() / 2, m_view.center.x()), offset(height() / 2, m_view.center.y())};
        memcpy(draw.a, a, 16); memcpy(draw.b, b, 16); memcpy(draw.c, c, 16); memcpy(draw.d, e, 16);
        f.draws().push_back(std::move(draw));
    }

    const float grain = float(1 - std::clamp((1 / zoomed - 0.7) / 1.3, 0.0, 1.0));
    const auto triangles = [&](const MeshPtr& mesh, int part, quint32 first, quint32 count, QPointF origin, const QTransform* liftTx, float opacity) {
        if (count == 0) return;
        const float liftFactor = float(liftTx ? std::max(sizeFactor(*liftTx), 1e-6) : 1.0);
        Draw draw;
        draw.mesh = mesh; draw.part = part; draw.first = first; draw.count = count;
        QTransform t = QTransform::fromTranslate(origin.x(), origin.y());
        if (liftTx) t *= *liftTx;
        draw.matrix = QMatrix4x4(t * view);
        draw.lighten = dark;
        draw.a[0] = float(1 / zoomed) / liftFactor;
        draw.a[1] = opacity;
        draw.a[2] = mesh->parts[size_t(part)].pipe == Pipe::Marker ? (dark ? 2.f : 1.f) : 0.f;
        draw.a[3] = grain;
        f.draws().push_back(std::move(draw));
    };
    const auto whole = [&](const MeshPtr& mesh, QPointF origin, const QTransform* liftTx, float opacity) {
        if (mesh) for (size_t p = 0; p < mesh->parts.size(); ++p) triangles(mesh, int(p), 0, mesh->parts[p].indexCount, origin, liftTx, opacity);
    };
    const auto meshOf = [&](const Slot& s) -> const MeshPtr& {
        if (s.mesh[lod]) return s.mesh[lod];
        if (lod != 1 && s.mesh[1]) return s.mesh[1];
        return s.mesh[0] ? s.mesh[0] : s.mesh[2];
    };
    const auto worldOf = [&](const Object& o, const QTransform* liftTx) { QTransform t = worldTransform(o); return liftTx ? t * (*liftTx) : t; };

    // Pictures first, because drawing needs the answers.
    QVector<Pictures::Wanted> wanted;
    const auto want = [&](const ObjectPtr& o) {
        if (changes.hidden.contains(o->id)) return;
        const QTransform* liftTx = liftOf(o->id);
        const double liftFactor = liftTx ? std::max(sizeFactor(*liftTx), 1e-6) : 1.0;
        wanted << Pictures::Wanted{o, zoomed * liftFactor, worldOf(*o, liftTx).inverted().mapRect(area)};
    };
    for (const auto& s : m_shown.slots_)
        if (s->kind == Slot::Picture && !changes.preview.contains(s->objects[0]->id) && touches(boundsOf(*s, changes), area)) want(s->objects[0]);
    for (const auto& s : changes.previewSlots) if (s->kind == Slot::Picture && touches(boundsOf(*s, changes), area)) want(s->objects[0]);
    if (m_session) m_pictures.refresh(wanted, *services->content, m_session->assets());

    QSet<quint64> keys;
    int newTexts = 0;
    bool waiting = false;
    const auto single = [&](Slot& s, const QTransform* liftTx, float opacity) {   // texts, notes and pictures
        const Object& o = *s.objects[0];
        const double liftFactor = liftTx ? std::max(sizeFactor(*liftTx), 1e-6) : 1.0;
        if (s.kind == Slot::Picture) {
            const QRectF r = localBounds(o);
            const auto have = m_pictures.shown(o.id);
            const auto image = [&](const TexturePtr& t, const QRectF& at) {
                if (!t || at.isEmpty()) return;
                Draw draw;
                draw.kind = Draw::Image;
                draw.texture = t;
                draw.matrix = QMatrix4x4(worldOf(o, liftTx) * view);
                draw.a[0] = float(1 / zoomed) / float(liftFactor); draw.a[1] = opacity;
                draw.b[0] = float(at.x()); draw.b[1] = float(at.y()); draw.b[2] = float(at.width()); draw.b[3] = float(at.height());
                draw.c[2] = draw.c[3] = 1;
                f.draws().push_back(std::move(draw));
            };
            image(have.whole, r);
            image(have.region, have.regionRect);
            return;
        }
        whole(s.mesh[0], s.origin, liftTx, opacity);
        if (!s.text || !s.text->document || s.text->largest <= 0 || !s.text->bars) return;
        const double size = s.text->largest * zoomed * liftFactor;
        const bool curves = size > LargestFieldText;
        const quint64 key = s.text->bars->id * 2 + (curves ? 1 : 0);
        bool small = size < SmallestText;
        if (!small && !m_textKeys.contains(key) && ++newTexts > NewTextsPerFrame) { small = true; waiting = true; }
        if (small) { whole(s.text->bars, s.origin, liftTx, opacity); return; }
        TextDraw t;
        t.key = key;
        t.document = s.text->document;
        t.curves = curves;
        t.opacity = opacity;
        t.matrix = QMatrix4x4(QTransform::fromScale(s.text->scale, s.text->scale) * QTransform::fromTranslate(s.text->topLeft.x(), s.text->topLeft.y()) * worldOf(o, liftTx) * view);
        keys.insert(key);
        f.add(std::move(t));
    };

    // Neighbouring objects in the same state are drawn together.
    struct Run { MeshPtr mesh; int part = 0; quint32 first = 0, count = 0; QPointF origin; const QTransform* liftTx = nullptr; float opacity = 1; } run;
    const auto flush = [&] { if (run.count) triangles(run.mesh, run.part, run.first, run.count, run.origin, run.liftTx, run.opacity); run = {}; };
    const auto one = [&](Slot& s, qsizetype i, const QTransform* liftTx, float opacity) {
        if (s.kind != Slot::Ink) { flush(); single(s, liftTx, opacity); return; }
        const MeshPtr& m = meshOf(s);
        if (!m || i >= qsizetype(m->ranges.size())) return;
        const Mesh::Range r = m->ranges[size_t(i)];
        if (r.part < 0 || r.count == 0) return;
        const bool sameLift = (run.liftTx == liftTx) || (run.liftTx && liftTx && *run.liftTx == *liftTx);
        if (run.count && run.mesh == m && run.part == r.part && run.first + run.count == r.first && sameLift && run.opacity == opacity) { run.count += r.count; return; }
        flush();
        run = {m, r.part, r.first, r.count, s.origin, liftTx, opacity};
    };
    // Preview objects have a place in the order like all others, also if their ids are new.
    QSet<ObjectId> placed;
    qsizetype next = 0;
    const auto preview = [&](const ObjectId& id) {
        if (changes.hidden.contains(id)) return;
        const auto p = changes.preview.value(id);
        if (p.first) one(*p.first, p.second, liftOf(id), changes.faded.contains(id) ? 0.3f : 1.f);
    };
    const auto previewsBelow = [&](const ObjectPtr& o) {
        for (; next < changes.previewOrder.size() && !changes.previewOrder[next]->z.isEmpty() && before(changes.previewOrder[next], o); ++next) preview(changes.previewOrder[next]->id);
    };
    for (const auto& s : m_shown.slots_) {
        if (!touches(boundsOf(*s, changes), area)) continue;
        s->lastUsed = m_round;
        if (plain) {
            if (s->kind == Slot::Ink) whole(meshOf(*s), s->origin, nullptr, 1); else single(*s, nullptr, 1);
            continue;
        }
        for (qsizetype i = 0; i < s->objects.size(); ++i) {
            const ObjectId id = s->objects[i]->id;
            previewsBelow(s->objects[i]);
            const auto p = changes.preview.constFind(id);
            if (p != changes.preview.constEnd()) {      // replaced: here if the preview does not say where, otherwise at its own place
                if (p->first->objects[p->second]->z.isEmpty()) { placed.insert(id); preview(id); }
                continue;
            }
            if (!changes.hidden.contains(id)) one(*s, i, liftOf(id), changes.faded.contains(id) ? 0.3f : 1.f);
        }
    }
    for (; next < changes.previewOrder.size(); ++next) if (!placed.contains(changes.previewOrder[next]->id)) preview(changes.previewOrder[next]->id);
    flush();
    const auto live = [&](const LiveStroke& l) {
        for (const auto& m : l.pieces()) whole(m, l.origin(), nullptr, 1);
        whole(l.tail(), l.origin(), nullptr, 1);
    };
    for (const auto& g : m_ghosts) live(*g.live);
    for (const auto& ls : std::as_const(m_remoteLives)) live(*ls);
    if (m_live) live(*m_live);
    composeOverlay(f);
    if (m_badgeKey) keys.insert(m_badgeKey);
    m_textKeys = std::move(keys);
    m_next = std::move(f);
    if (waiting) QMetaObject::invokeMethod(this, &Canvas::refresh, Qt::QueuedConnection);
}

void Canvas::composeOverlay(Frame& f) {
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto add = [&](const MeshPtr& mesh, const QTransform& t) {
        for (size_t p = 0; mesh && p < mesh->parts.size(); ++p) {
            Draw draw;
            draw.mesh = mesh; draw.part = int(p); draw.count = mesh->parts[p].indexCount;
            draw.matrix = QMatrix4x4(t);
            draw.a[0] = float(1 / ratio); draw.a[1] = 1;
            f.draws().push_back(std::move(draw));
        }
    };
    const auto ring = [](MeshBuilder& b, const QPolygonF& out, const QPolygonF& in, QRgb c, double wide) { b.area({out, in}, Pipe::Solid, c, {}, wide / 2); };
    m_badgeKey = 0;
    if (m_marquee) {
        const QRectF exact = QRectF(toScreen(m_marquee->topLeft()), toScreen(m_marquee->bottomRight())).normalized();
        const QPointF from(std::round(exact.left()), std::round(exact.top())), to(std::round(exact.right()) + 1, std::round(exact.bottom()) + 1);
        const QRectF r(from, to);                       // whole pixels, for a sharp line
        MeshBuilder b;
        const bool open = r.width() > 2.5 && r.height() > 2.5;
        if (open) b.rect(r, qRgba(0x23, 0x8f, 0x9c, 30));
        ring(b, box(r), open ? box(grown(r, -1)) : QPolygonF(), Accent, 1);
        m_marqueeMesh = b.finish(m_grave);
        add(m_marqueeMesh, {});
    }
    if (m_lasso.size() > 2) {
        QPolygonF p;
        for (const QPointF q : std::as_const(m_lasso)) p << toScreen(q);
        MeshBuilder b;
        // A free line may cross itself; what it goes around twice still counts as inside.
        QPainterPath path;
        path.addPolygon(p);
        path.closeSubpath();
        path.setFillRule(Qt::WindingFill);
        QVector<QPolygonF> rings;
        for (QPolygonF r : path.simplified().toSubpathPolygons()) {
            if (r.size() > 1 && r.isClosed()) r.removeLast();
            if (r.size() > 2) rings << r;
        }
        b.area(rings, Pipe::Solid, qRgba(0x23, 0x8f, 0x9c, 45), {}, 100);
        // Dashes along the line, counted from its beginning, so that they stand still while it grows.
        double along = 0;
        for (qsizetype i = 0; i < p.size(); ++i) {
            const QPointF from = p[i], step = p[(i + 1) % p.size()] - from;
            const double l = std::hypot(step.x(), step.y());
            if (l < 1e-6) continue;
            const QPointF u = step / l, side(-u.y() * 0.75, u.x() * 0.75);
            for (double at = -std::fmod(along, LassoDashPx + LassoGapPx); at < l; at += LassoDashPx + LassoGapPx) {
                const double t0 = std::max(at, 0.0), t1 = std::min(at + LassoDashPx, l);
                if (t1 - t0 < 0.01) continue;
                const QPointF s = from + u * t0, e = from + u * t1;
                b.area({QPolygonF{s - side, e - side, e + side, s + side}}, Pipe::Solid, Accent, {}, 0.75);
            }
            along += l;
        }
        m_lassoMesh = b.finish(m_grave);
        add(m_lassoMesh, {});
    }
    if (m_frame) {
        const QSizeF s = m_frame->size * m_view.zoom;
        const QRectF r(-s.width() / 2, -s.height() / 2, s.width(), s.height());
        if (!m_frameMesh || m_frameZoom != m_view.zoom) {
            m_frameZoom = m_view.zoom;
            MeshBuilder b;
            const QRectF in = grown(r, -0.75);
            if (!m_frame->line) ring(b, box(grown(r, 0.75)), in.width() > 0 && in.height() > 0 ? box(in) : QPolygonF(), Accent, 1.5);
            if (m_frame->handles) {
                const double h = HandleSizePx / 2;
                b.rect({-0.5, r.top() - RotateHandleOffsetPx + h, 1, RotateHandleOffsetPx - h}, Accent);
                const auto handle = [&](const QPolygonF& out, const QPolygonF& inner) { b.area({out}, Pipe::Solid, Accent, {}, h); b.area({inner}, Pipe::Solid, 0xffffffff, {}, h); };
                if (m_frame->line) for (const double x : {r.left(), r.right()}) handle(circle({x, 0}, h + 0.5), circle({x, 0}, h - 1));
                else for (double x : {r.left(), 0.0, r.right()}) for (double y : {r.top(), 0.0, r.bottom()}) {
                    if (x == 0.0 && y == 0.0) continue;
                    const QRectF q(x - h, y - h, 2 * h, 2 * h);
                    handle(box(q), box(grown(q, -1.5)));
                }
                const QPointF c(0, r.top() - RotateHandleOffsetPx);
                handle(circle(c, h), circle(c, h - 1.5));
            }
            m_frameMesh = b.finish(m_grave);
        }
        const QPointF at = toScreen(m_frame->center);
        const QTransform t = QTransform().rotate(m_frame->rotation) * QTransform::fromTranslate(at.x(), at.y());
        add(m_frameMesh, t);
        if (!m_frame->badge.isEmpty()) {
            if (!m_badge) {
                m_badge = std::make_shared<QTextDocument>();
                m_badge->setDocumentMargin(0);
                QFont font(QStringLiteral("Segoe UI"));
                font.setPixelSize(12);
                m_badge->setDefaultFont(font);
                m_badge->setPlainText(m_frame->badge);
                QTextCursor cursor(m_badge.get());
                cursor.select(QTextCursor::Document);
                QTextCharFormat format;
                format.setForeground(Qt::white);
                cursor.mergeCharFormat(format);
                m_badge->setTextWidth(-1);
                const QRectF pill = grown({QPointF(), m_badge->size()}, 0).adjusted(-8, -3, 8, 3);
                QPolygonF p;
                const double k = pill.height() / 2;
                for (int i = 0; i <= 16; ++i) p << pill.topRight() + QPointF(-k, k) + QPointF(std::sin(i * M_PI / 16), -std::cos(i * M_PI / 16)) * k;
                for (int i = 0; i <= 16; ++i) p << pill.topLeft() + QPointF(k, k) + QPointF(-std::sin(i * M_PI / 16), std::cos(i * M_PI / 16)) * k;
                MeshBuilder b;
                b.area({p}, Pipe::Solid, Accent, {}, k);
                m_badgeMesh = b.finish(m_grave);
            }
            const QSizeF size = m_badge->size();
            const QRectF around = t.mapRect(r);
            QPointF p(around.center().x() - size.width() / 2, around.bottom() + 18);   // below the frame, inside the view
            p.setX(std::clamp(p.x(), 12.0, std::max(12.0, width() - size.width() - 12)));
            p.setY(std::clamp(p.y(), 8.0, std::max(8.0, height() - size.height() - 8)));
            p = QPointF(std::round(p.x()), std::round(p.y()));
            add(m_badgeMesh, QTransform::fromTranslate(p.x(), p.y()));
            TextDraw text;
            text.key = m_badgeKey = m_badgeMesh->id * 2;
            text.document = m_badge;
            text.matrix = QMatrix4x4(QTransform::fromTranslate(p.x(), p.y()));
            f.add(std::move(text));
        }
    }
    if (m_eraser) {
        if (!m_eraserMesh) {
            const double r = m_eraser->radiusPx;
            MeshBuilder b;
            b.area({circle({}, r)}, Pipe::Solid, qRgba(255, 255, 255, 90), {}, r);
            ring(b, circle({}, r + 1), circle({}, r), qRgba(255, 255, 255, 200), 1);
            ring(b, circle({}, r), circle({}, std::max(0.1, r - 1)), qRgb(70, 70, 70), 1);
            m_eraserMesh = b.finish(m_grave);
        }
        add(m_eraserMesh, QTransform::fromTranslate(m_eraser->screen.x(), m_eraser->screen.y()));
    }
}

// The main thread waits here.
QSGNode* Canvas::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    auto* root = static_cast<Root*>(old);
    if (!root) {
        root = new Root(window(), m_grave);
        forgetUploads();
    }
    if (m_next) root->apply(std::move(*m_next), window(), boundingRect());
    m_next.reset();
    return root;
}
void Canvas::forgetUploads() {                          // a new scene graph starts without our meshes
    bool some = false;
    const auto forget = [&](MeshPtr& m) { if (m && m->uploaded) { m.reset(); some = true; } };
    const auto forgetAll = [&](const Slots& list) {
        for (const auto& s : list) {
            for (auto& m : s->mesh) forget(m);
            if (s->text && s->text->bars && s->text->bars->uploaded) { s->text.reset(); some = true; }
        }
    };
    for (const State* s : {&m_shown, &m_wanted, &m_target}) { forgetAll(s->slots_); forgetAll(s->changes.previewSlots); }
    for (MeshPtr* m : {&m_frameMesh, &m_marqueeMesh, &m_lassoMesh, &m_eraserMesh, &m_badgeMesh}) forget(*m);
    if (!m_badgeMesh) m_badge.reset();
    if (m_live) m_live->lost();
    for (const auto& ls : std::as_const(m_remoteLives)) ls->lost();
    for (const auto& g : m_ghosts) g.live->lost();
    m_pictures.lost();
    m_textKeys.clear();
    if (some || !m_next) QMetaObject::invokeMethod(this, &Canvas::refresh, Qt::QueuedConnection);
}

void installRender(Services& s) {
    Canvas::services = &s;
    qmlRegisterType<Canvas>("Whiteboard.Canvas", 1, 0, "WhiteboardCanvas");
}
}  // namespace wb
