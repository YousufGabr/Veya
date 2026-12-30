// Implemented by module "export" (P10).
#pragma once
#include "Storage.h"

namespace wb {

enum class ExportFormat { Png, Jpg, Svg, Pdf, Eps };
struct ExportOptions {
    ExportFormat format = ExportFormat::Png;
    QString path;
    double scale = 2;          // PNG and JPG
    bool pattern = false;
};
struct ExportPlan {
    QRectF area;               // board; empty = nothing to export
    QSize pixels;              // PNG and JPG
    bool reduced = false;
    QString note;
};

class IExporter : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual ExportPlan plan(const BoardSnapshot&, const ExportOptions&) const = 0;
    virtual void start(BoardSnapshot, IAssetStore&, ExportOptions) = 0;  // the store must outlive the export
    virtual void cancel() = 0;                   // returns when the export has stopped; no signal, unless it had just finished
    virtual bool busy() const = 0;
signals:
    void progress(double fraction);
    void finished(QString path);
    void failed(QString message);
};

}  // namespace wb
