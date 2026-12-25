// Triangles for ink, areas and simple boxes. Built on any thread, uploaded once, then freed on the processor's side.
#pragma once
#include "Ink.h"
#include <QByteArray>
#include <QMutex>
#include <QVector>
#include <atomic>
#include <memory>
#include <vector>

namespace wb::render {

enum class Pipe : quint8 { Solid, Pencil, Marker };   // Marker = highlighter, darkens or lightens

// Names of things deleted on the main or a worker thread whose graphics memory the render thread still has to free.
class Graveyard {
public:
    void bury(quint64 id) { const QMutexLocker l(&m_mutex); m_ids << id; }
    QVector<quint64> take() { const QMutexLocker l(&m_mutex); return std::exchange(m_ids, {}); }
private:
    QMutex m_mutex;
    QVector<quint64> m_ids;
};
quint64 nextResourceId();

struct Mesh {
    struct Part { Pipe pipe; quint32 vertexOffset, firstIndex, indexCount; };   // vertexOffset in bytes
    struct Range { int part = -1; quint32 first = 0, count = 0; };              // of one object, first within the part
    explicit Mesh(std::shared_ptr<Graveyard> g) : id(nextResourceId()), grave(std::move(g)) {}
    ~Mesh() { if (grave) grave->bury(id); }
    Mesh(const Mesh&) = delete;
    const quint64 id;
    std::shared_ptr<Graveyard> grave;
    QByteArray vertices, indices;      // emptied by the render thread after the upload
    bool shortIndices = true;
    std::vector<Part> parts;
    std::vector<Range> ranges;         // one for each object given to the builder
    qint64 bytes = 0;
    std::atomic<bool> uploaded{false};
};
using MeshPtr = std::shared_ptr<Mesh>;

// Shadow of a sticky note. The export draws the same. The paper moved down by Down; outside of it the opacity
// falls evenly from Dark to 0 at the distance Blur, with round corners.
inline constexpr double ShadowDown = 3, ShadowBlur = 8, ShadowDark = 0.22;

struct Vertex {                        // 24 bytes
    float x, y;
    qfloat16 padX, padY, half, side;
    quint8 r, g, b, a, pressure, flags, unused[2];
};
struct PencilVertex : Vertex {         // 36 bytes
    float grainX, grainY;
    qfloat16 cosine, sine;
};
static_assert(sizeof(Vertex) == 24 && sizeof(PencilVertex) == 36);

// Where an object lies relative to the origin of its mesh.
struct Placement {
    double c = 1, s = 0, x = 0, y = 0;
    static Placement of(const Object&, QPointF meshOrigin);
    QPointF map(QPointF p) const { return {p.x() * c - p.y() * s + x, p.x() * s + p.y() * c + y}; }
    QPointF turn(QPointF p) const { return {p.x() * c - p.y() * s, p.x() * s + p.y() * c}; }
};

class MeshBuilder {
public:
    explicit MeshBuilder(double tolerance = 0.05) : m_tolerance(tolerance) {}
    void ribbon(const Ribbon&, const StrokeData&, const Placement&, QPointF grainOffset = {},
                bool startCap = true, bool endCap = true);
    // Rings filled odd-even, in local coordinates. half: about half the width of narrow areas, for fading far away.
    void area(const QVector<QPolygonF>&, Pipe, QRgb, const Placement&, double half, QPointF grainOffset = {}, double pressure = 0.5);
    void rect(const QRectF&, QRgb, const Placement& = {});
    void shadow(const QRectF& paper, const Placement&);     // the soft shadow of a sticky note
    void object(const Object&, const IInkGeometry&, QPointF meshOrigin);
    void endObject();                  // closes the range of one object
    MeshPtr finish(const std::shared_ptr<Graveyard>&);
private:
    struct Open { Pipe pipe; std::vector<Vertex> v; std::vector<PencilVertex> p; std::vector<quint32> i; };
    Open& open(Pipe);
    quint32 put(QPointF at, QPointF pad, double half, double side, int flags, double pressure);
    void triangle(quint32 a, quint32 b, quint32 c) { m_now->i.insert(m_now->i.end(), {a, b, c}); }
    void simplify(QVector<RibbonPoint>&) const;
    double m_tolerance;
    std::vector<Open> m_parts;
    std::vector<Mesh::Range> m_ranges;
    Open* m_now = nullptr;
    int m_rangePart = -1;
    size_t m_rangeFirst = 0;
    QRgb m_color = 0;
    Placement m_place;
    QPointF m_grain;
};

Pipe pipeOf(Texture);
// Groups rings into areas: each starts with an outer ring, followed by its holes.
QVector<QVector<QPolygonF>> nested(const QVector<QPolygonF>&);

}  // namespace wb::render
