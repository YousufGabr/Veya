// Icons, board thumbnails and the pen preview.
#pragma once
#include "Services.h"
#include <QColor>
#include <QQuickPaintedItem>

class QQmlEngine;

namespace wb {
void addImageProviders(QQmlEngine*);  // "wbicon" and "wbthumb"

// A sample stroke drawn with the real ink geometry.
class PenPreview : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(int texture MEMBER m_texture NOTIFY changed)
    Q_PROPERTY(double thickness MEMBER m_thickness NOTIFY changed)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed)
public:
    explicit PenPreview(QQuickItem* parent = nullptr);
    static Services* services;
    void paint(QPainter*) override;
signals:
    void changed();
private:
    int m_texture = 0;
    double m_thickness = 3;
    QColor m_color = Qt::black;
};
}  // namespace wb
