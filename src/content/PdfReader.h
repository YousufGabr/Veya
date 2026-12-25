// All use of PDFium for board content. Safe to call from any thread: the work is done on PdfiumThread.
#pragma once
#include "Model.h"
#include "PdfiumThread.h"
#include <QImage>
#include <functional>
#include <memory>

namespace wb::content {

enum class PdfProblem { None, Password, Damaged, Unsupported };
struct PdfInfo {
    PdfProblem problem = PdfProblem::None;
    int pages = 0;
};
struct PdfPages {
    PdfProblem problem = PdfProblem::None;
    QByteArray data;           // what to store: the original, or an unlocked copy if it needed a password
    QVector<QSizeF> sizes;     // board units, one per wanted page; rotated pages as they are shown
};
QFuture<PdfInfo> pdfInfo(QByteArray data, QByteArray password);
QFuture<PdfPages> pdfPages(QByteArray data, QByteArray password, QVector<int> pages);

// Draws pages. Keeps the last few files open.
class PdfReader {
public:
    PdfReader();
    ~PdfReader();
    // "part" is the shown part of the page as fractions, possibly reaching over the edge (transparent there).
    // "load" delivers the file if it is not open. A null picture means the page cannot be read.
    // "done" is called on the PDFium thread.
    void draw(const AssetHash&, int page, QRectF part, QSize pixels, std::function<QByteArray()> load, std::function<void(QImage)> done);
    // Waits. "sizeFor" chooses the pixels, given the page's size in points.
    QImage drawNow(const AssetHash&, int page, QRectF part, std::function<QSize(QSizeF)> sizeFor, std::function<QByteArray()> load);
    void closeAll();           // returns at once
private:
    struct Private;
    std::shared_ptr<Private> d;
};

}  // namespace wb::content
