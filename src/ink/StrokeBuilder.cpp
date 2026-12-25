#include "StrokeBuilder.h"
#include "InkTuning.h"

namespace wb::ink {
using namespace tuning;
namespace {
double ramp(double lo, double hi, double v) {
    const double t = std::clamp((v - lo) / (hi - lo), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}
double length(QPointF p) { return std::hypot(p.x(), p.y()); }
double share(double cutoff, double dt) { return 1 - 1 / (1 + 2 * M_PI * cutoff * dt); }   // low-pass weight
}  // namespace

void StrokeBuilder::begin(const PenProfile& pen, double zoom) {
    cancel();
    m_zoom = std::isfinite(zoom) && zoom > 0 ? zoom : 1;
    m_live.stroke = {pen.texture, pen.color, pen.thickness, {}};
    m_taper = pen.texture == Texture::Ink ? std::min(InkTaper * pen.thickness * m_zoom, InkTaperMaxPx) : 0;
    m_active = true;
}

void StrokeBuilder::cancel() {
    m_live = {};
    m_active = false;
    m_nodes.clear(); m_smooth.clear(); m_waiting.clear(); m_recent.clear();
    m_bent = 0;
    m_along = m_time = m_taper = 0;
    m_raw = m_filtered = m_speed = {};
}

void StrokeBuilder::add(const RawSample& s) {
    if (!m_active || !std::isfinite(s.pos.x()) || !std::isfinite(s.pos.y())) return;
    const double pressure = s.hasPressure && std::isfinite(s.pressure) ? std::clamp(s.pressure, 0.0, 1.0) : 0.5;
    const auto inked = [&](double p) {   // "Ink" gets thinner when fast
        if (m_live.stroke.texture != Texture::Ink) return p;
        return p * (1 - InkSpeedEffect * ramp(InkSpeedLow, InkSpeedHigh, length(m_speed)));
    };
    if (m_nodes.empty()) {
        m_live.origin = s.pos;
        m_lastUs = s.timeUs;
        m_pressure = pressure;
        m_nodes.push_back({0, 0, inked(pressure), 0});
        m_recent.push_back(m_nodes.front());
        rebuild(false);
        return;
    }
    const QPointF raw = (s.pos - m_live.origin) * m_zoom;
    double dt = double(s.timeUs - m_lastUs) * 1e-6;
    m_lastUs = s.timeUs;
    if (dt <= 0) dt = 0.005;             // events without usable times: assume 200 per second
    dt = std::clamp(dt, 0.0005, 0.1);
    m_time += dt;

    // One Euro filter: the faster the pen, the higher the cutoff frequency.
    const QPointF speed = (raw - m_raw) / dt;
    m_speed = m_recent.size() == 1 ? speed : m_speed + (speed - m_speed) * share(FilterSpeedCutoff, dt);
    m_filtered += (raw - m_filtered) * share(FilterMinCutoff + FilterBeta * length(m_speed), dt);
    m_pressure += (pressure - m_pressure) * (1 - std::exp(-dt / PressureSmoothing));
    m_raw = raw;
    if (m_recent.size() >= 64) m_recent.erase(m_recent.begin(), m_recent.begin() + 32);
    m_recent.push_back({raw.x(), raw.y(), 0, m_time});

    Node& last = m_nodes.back();
    if (std::hypot(m_filtered.x() - last.x, m_filtered.y() - last.y) < MinStep)
        last.pressure = std::max(last.pressure, inked(m_pressure));      // pressing harder on one spot widens it
    else
        m_nodes.push_back({m_filtered.x(), m_filtered.y(), inked(m_pressure), m_time});
    rebuild(true);
}

// Averages a point with its neighbours, by the same number and weight on both sides. Straight and evenly
// drawn parts therefore stay in place, and the ends of the line do not move.
StrokeBuilder::Smooth StrokeBuilder::smooth(const std::vector<Node>& n, qsizetype i) const {
    const auto at = [&](qsizetype k) -> const Node& {
        const qsizetype own = qsizetype(m_nodes.size());
        return k < own ? m_nodes[k] : n[k - own];
    };
    const qsizetype count = qsizetype(m_nodes.size() + n.size());
    const Node& c = at(i);
    const int most = int(std::min<qsizetype>({i, count - 1 - i, SmoothMaxNeighbours}));
    double ww = 1, wx = c.x, wy = c.y, wp = c.pressure, nw = 1, nx = c.x, ny = c.y;
    int k = 1;
    for (; k <= most; ++k) {
        const Node &a = at(i - k), &b = at(i + k);
        const double t = std::max(c.time - a.time, b.time - c.time);
        const double d = std::max(std::hypot(a.x - c.x, a.y - c.y), std::hypot(b.x - c.x, b.y - c.y));
        const double u = std::min(t / SmoothWideTime, d / SmoothWidePx);
        if (u > 2.6) break;
        const double v = std::min(t / SmoothNarrowTime, d / SmoothNarrowPx);
        const double w = std::exp(-0.5 * u * u), m = std::exp(-0.5 * v * v);
        ww += 2 * w; wx += w * (a.x + b.x); wy += w * (a.y + b.y); wp += w * (a.pressure + b.pressure);
        nw += 2 * m; nx += m * (a.x + b.x); ny += m * (a.y + b.y);
    }
    wx /= ww; wy /= ww; nx /= nw; ny /= nw;
    const double f = ramp(SmoothSmall, SmoothLarge, std::hypot(wx - nx, wy - ny));
    return {{wx + (nx - wx) * f, wy + (ny - wy) * f, wp / ww}, k};
}

// Adds the curve pieces first to last - 1. line[k] is point number offset + k.
void StrokeBuilder::bend(const std::vector<Pt>& line, qsizetype offset, qsizetype first, qsizetype last, double along,
                         std::vector<Curved>& out) const {
    const qsizetype n = offset + qsizetype(line.size());
    const auto p = [&](qsizetype k) { return k < offset || k >= n ? nullptr : &line[k - offset]; };
    for (qsizetype i = first; i < last; ++i) {
        const Segment s = segment(p(i - 1), *p(i), *p(i + 1), p(i + 2));
        int c = pieces(s, CurveError);
        if (m_taper > 0) c = std::max(c, int(std::min(64.0, std::ceil(dist(s.a, s.b) * 4 / std::max(m_taper, 1.0)))));
        Pt before = s.a;
        for (int k = 1; k <= c; ++k) {
            const Pt q = k == c ? s.b : at(s, double(k) / c);
            along += dist(before, q);
            out.push_back({q, along});
            before = q;
        }
    }
}

double StrokeBuilder::taper(double along, double total) const {
    if (m_taper <= 0) return 1;
    const double len = std::min(m_taper, total * InkTaperShare);
    if (len <= 0) return 1;
    const double t = std::clamp(std::min(along, total - along) / len, 0.0, 1.0);
    const double strength = std::min(1.0, total * InkTaperShare / m_taper);        // dots and dashes keep their width
    return 1 - strength * (1 - std::sin(t * M_PI / 2));
}

InkPoint StrokeBuilder::stored(const Curved& c, double total) const {
    return {float(c.p.x / m_zoom), float(c.p.y / m_zoom), float(std::clamp(c.p.pressure * taper(c.along, total), 0.0, 1.0))};
}

bool StrokeBuilder::predictedMove(QPointF& move) const {
    if (PredictTime <= 0 || m_recent.size() < 4) return false;
    const auto n = m_recent.size();
    size_t b = n - 1, a = n - 1;
    while (b > 0 && m_recent[n - 1].time - m_recent[b].time < 0.012) --b;
    a = b;
    while (a > 0 && m_recent[b].time - m_recent[a].time < 0.018) --a;
    if (a == b) return false;
    const auto speed = [&](const Node& p, const Node& q) { return QPointF(q.x - p.x, q.y - p.y) / std::max(q.time - p.time, 1e-4); };
    const QPointF now = speed(m_recent[b], m_recent[n - 1]), before = speed(m_recent[a], m_recent[b]);
    const double s = length(now), e = length(before);
    if (s < PredictMinSpeed || s < e * PredictSlowing) return false;
    if (e > 1e-6 && QPointF::dotProduct(now, before) < PredictTurn * s * e) return false;
    move = now / s * std::min(s * PredictTime, PredictMaxPx);
    return true;
}

void StrokeBuilder::rebuild(bool predict) {
    // 1. Points whose neighbourhood is complete get their final position. The last node can still change.
    m_tail.clear();
    const qsizetype own = qsizetype(m_nodes.size());
    while (qsizetype(m_smooth.size()) < own) {
        const qsizetype i = qsizetype(m_smooth.size());
        // The first points have few neighbours before them; they still wait until those behind are known.
        const Smooth s = smooth(m_tail, i);
        if (i + s.reach > own - 2) break;
        m_smooth.push_back(s.p);
    }
    const qsizetype done = qsizetype(m_smooth.size());

    // 2. The rest ends at the real pen position and, while drawing, a little ahead of it.
    const Node last = m_nodes.back();
    const QPointF gap = m_raw - QPointF(last.x, last.y);
    const QPointF tip = QPointF(last.x, last.y) + gap * ramp(TipNear, TipFar, length(gap));
    if (length(tip - QPointF(last.x, last.y)) > 0.05) m_tail.push_back({tip.x(), tip.y(), last.pressure, m_time + 1e-4});
    const qsizetype from = std::max<qsizetype>(0, std::min(m_bent, done) - 1);
    m_line.assign(m_smooth.begin() + from, m_smooth.end());
    for (qsizetype i = done; i < own + qsizetype(m_tail.size()); ++i) m_line.push_back(smooth(m_tail, i).p);
    const qsizetype real = from + qsizetype(m_line.size());

    // 3. Curve pieces between final points are final too.
    if (m_bent == 0 && m_waiting.empty() && m_live.stablePoints == 0 && done > 0)
        m_waiting.push_back({m_smooth.front(), 0});
    if (done - 2 > m_bent) {
        const size_t old = m_waiting.size();
        bend(m_line, from, m_bent, done - 2, m_along, m_waiting);
        if (m_waiting.size() > old) m_along = m_waiting.back().along;
        m_bent = done - 2;
    }
    m_curve.clear();
    if (m_bent == 0 && done == 0) m_curve.push_back({m_line.front(), 0});
    bend(m_line, from, m_bent, real - 1, m_along, m_curve);
    const size_t realPoints = m_curve.size();
    QPointF move;
    if (predict && predictedMove(move)) {
        const Pt end = m_line.back();
        for (double f : {0.5, 1.0}) m_line.push_back({end.x + move.x() * f, end.y + move.y() * f, end.pressure});
        bend(m_line, from, real - 1, real + 1, m_curve.empty() ? m_along : m_curve.back().along, m_curve);
    }
    const double total = m_curve.empty() ? m_along : m_curve.back().along;

    // 4. Store. Everything before stablePoints is never touched again.
    auto& pts = m_live.stroke.points;
    pts.resize(m_live.stablePoints);
    size_t ready = 0;
    if (m_taper <= 0) ready = m_waiting.size();
    else if (m_along * InkTaperShare >= m_taper)
        while (ready < m_waiting.size() && m_along - m_waiting[ready].along >= m_taper) ++ready;
    for (size_t i = 0; i < ready; ++i) pts << stored(m_waiting[i], total);
    m_waiting.erase(m_waiting.begin(), m_waiting.begin() + qsizetype(ready));
    m_live.stablePoints = int(pts.size());
    for (const auto& c : m_waiting) pts << stored(c, total);
    for (const auto& c : m_curve) pts << stored(c, total);
    m_live.predictedPoints = int(m_curve.size() - realPoints);
}

ObjectPtr StrokeBuilder::finish() {
    if (!m_active || m_nodes.empty()) { cancel(); return nullptr; }
    rebuild(false);
    Object o;
    o.origin = m_live.origin;
    StrokeData s = m_live.stroke;
    s.points = simplified(s.points, s.texture, s.thickness, SimplifyError / m_zoom, MaxPointGap / m_zoom);
    o.data = std::move(s);
    cancel();
    return recentred(std::move(o));
}

}  // namespace wb::ink
