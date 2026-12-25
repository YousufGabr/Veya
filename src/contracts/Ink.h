// Implemented by module "ink" (P02).
#pragma once
#include "Model.h"
#include <QVector2D>

namespace wb {

struct RawSample {
    QPointF pos;               // board position
    double pressure = 0.5;     // 0 to 1
    bool hasPressure = false;
    qint64 timeUs = 0;
};
struct RibbonPoint {
    QPointF center;
    QVector2D normal;          // unit length
    float halfWidth = 0;
    float pressure = 0.5f;
};
struct Ribbon {
    QVector<RibbonPoint> points;
    bool roundCaps = true;
};
struct LiveInk {
    QPointF origin;            // stroke points are relative to this
    StrokeData stroke;         // the last predictedPoints points are a guess and are not stored
    int predictedPoints = 0;
    int stablePoints = 0;      // points before this index never change again
};

class IStrokeBuilder {
public:
    virtual ~IStrokeBuilder() = default;
    virtual void begin(const PenProfile&, double zoom) = 0;
    virtual void add(const RawSample&) = 0;
    virtual const LiveInk& live() const = 0;
    virtual ObjectPtr finish() = 0;      // z is empty. nullptr if nothing was added
    virtual void cancel() = 0;
};

class IInkGeometry {           // thread-safe; geometry in the object's local coordinates
public:
    virtual ~IInkGeometry() = default;
    virtual Ribbon ribbon(const StrokeData&, double tolerance) const = 0;
    virtual QVector<QPolygonF> outline(const Object&, double tolerance) const = 0;  // odd-even fill
    virtual QVector<QPolygonF> grainOutline(const Object&, qsizetype maxPoints) const = 0;
    virtual bool hit(const Object&, QPointF world, double tolerance) const = 0;
    // nullopt: untouched or not ink. Empty list: nothing left. Pieces have new ids and the same z.
    virtual std::optional<QVector<ObjectPtr>> erase(const ObjectPtr&, const QVector<QPointF>& worldPath,
                                                    double radius) const = 0;
};

}  // namespace wb
