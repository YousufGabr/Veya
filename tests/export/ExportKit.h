// What the export tests need until the real modules exist: real emojis, pictures, PDF pages and pencil grain,
// a board with everything on it, and other programs' view of the exported files.
#pragma once
#include "BoardFactory.h"
#include "BoardPainter.h"
#include "ImageCompare.h"
#include "TestMain.h"
#include <QSignalSpy>

namespace exportkit {
using namespace wb;

class Content final : public IContentSource {         // third_party/emoji, assets, PDFium
public:
    Content();
    QImage picture(const Object&, QSize, QRectF, IAssetStore&) override { return {}; }
    void paint(QPainter&, const Object&, IAssetStore&) override;
    QByteArray emojiSvg(const QString& code) const override;
    void release(IAssetStore&) override {}
    QStringList codes() const { return m_files.keys(); }
private:
    QHash<QString, QString> m_files;
};
class Ink final : public IInkGeometry {               // the module's own outlines, plus grain as rows of small boxes
public:
    explicit Ink(IInkGeometry& i) : m_ink(i) {}
    Ribbon ribbon(const StrokeData& s, double t) const override { return m_ink.ribbon(s, t); }
    QVector<QPolygonF> outline(const Object& o, double t) const override { return m_ink.outline(o, t); }
    QVector<QPolygonF> grainOutline(const Object&, qsizetype maxPoints) const override;
    bool hit(const Object& o, QPointF p, double t) const override { return m_ink.hit(o, p, t); }
    std::optional<QVector<ObjectPtr>> erase(const ObjectPtr& o, const QVector<QPointF>& p, double r) const override { return m_ink.erase(o, p, r); }
private:
    IInkGeometry& m_ink;
};
class Assets final : public IAssetStore {
public:
    AssetMap map;
    AssetHash put(const QByteArray&, const QString&) override;
    QByteArray get(const AssetHash& h) const override { return map.value(h).first; }
    QString mime(const AssetHash& h) const override { return map.value(h).second; }
};

struct Bench : wbtest::Modules {
    Content content;
    std::unique_ptr<Ink> ink;
    Assets assets;
    Bench();
    // Exports and waits. Returns the error text, or nothing.
    QString run(const BoardSnapshot&, ExportOptions, int timeoutMs = 120000);
    QString file(const char* name) const { return dir.filePath(QString::fromLatin1(name)); }
    // The reference: BoardPainter, directly into a picture.
    QImage reference(const BoardSnapshot&, QRectF area, double scale, bool pattern = false);
};

ObjectPtr put(ObjectPtr, double rotation = 0);         // turned, with a fresh id
ObjectPtr text(QPointF center, double width, const QVector<TextRun>&);
BoardSnapshot everything(Assets&, bool dark = false);  // every type, rotated and overlapping, about 1000 x 800 units
QByteArray photo(QSize, int exifOrientation = 0);      // JPG

QImage drawPdf(const QByteArray&, QPointF from, double pixelsPerPoint, QSize pixels);  // PDFium; points from the top left
struct PdfFacts { int pages = 0, images = 0, forms = 0; QSizeF size; QString text; QVector<QSize> imageSizes; };
PdfFacts readPdf(const QByteArray&);
int findInPdf(const QByteArray&, const QString&);      // how often it is found
bool selectInPdf(const QByteArray&, const QString&, QVector<QRectF>* boxes = nullptr);
QImage drawSvg(const QString& path, QSizeF size, double scale);  // Microsoft Edge without a window; null if it is missing
QImage drawEps(const QString& path, QSizeF size, double scale);  // Ghostscript, also the one of MiKTeX; null if it is missing
// A PDF page of 300 x 200 points with filled-in form fields and comments, with and without a prepared appearance.
QByteArray formPdf();
// The page as the canvas shows it: with fields and comments. 2 pixels per point.
QImage canvasView(const QByteArray& pdf);
QByteArray evilSvg();                                  // tries everything an SVG file should not do
QByteArray read(const QString& path);
QString keep(const QString& name);                      // a place for pictures to look at: build/<phase>/export-samples
}  // namespace exportkit
