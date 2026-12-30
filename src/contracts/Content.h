// Implemented by module "content" (P09).
#pragma once
#include "Tools.h"
#include <QImage>
#include <QStringList>

class QPainter;

namespace wb {

class IContentSource : public QObject {  // Emoji, Image, PdfPage. Main thread, except paint()
    Q_OBJECT
public:
    using QObject::QObject;
    // The best picture available now, possibly empty. If a better one is coming, ready(id) follows.
    // localRegion: part of the object to show; empty = all of it.
    virtual QImage picture(const Object&, QSize pixels, QRectF localRegion, IAssetStore&) = 0;
    // Exact, vector if possible, in local coordinates. Thread-safe; may wait for loading.
    virtual void paint(QPainter&, const Object&, IAssetStore&) = 0;
    virtual QByteArray emojiSvg(const QString& code) const = 0;  // empty if unknown
    // The file of a picture has arrived, or is no longer expected: forget what was shown for it.
    virtual void assetChanged(const AssetHash&) {}
    virtual void release(IAssetStore&) = 0;  // returns when nothing uses the store any more
signals:
    void ready(wb::ObjectId id);
};

class IContentImport : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void setContext(ToolContext*) = 0;   // nullptr when the board closes
    virtual void addFiles(const QStringList&, QPointF at) = 0;
    virtual void addImage(const QImage&, QPointF at) = 0;
    virtual void addPdf(const QString& path, QVector<int> pages, const QString& password, QPointF at) = 0;
signals:
    void pdfNeedsChoice(QString path, int pages, bool needsPassword);
    void added(QVector<wb::ObjectId> ids);
    void failed(QString message);
};

}  // namespace wb
