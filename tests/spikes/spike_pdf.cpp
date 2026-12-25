// Does PDFium keep the blend mode for a whole embedded page, and does the page stay vector?
#include "BoardFactory.h"
#include "TestMain.h"
#include <QBuffer>
#include <QPainter>
#include <QPdfWriter>
#include <fpdf_edit.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>
#include <fpdf_text.h>
#include <fpdfview.h>
struct Out : FPDF_FILEWRITE { QByteArray data; };
class T : public QObject {
    Q_OBJECT
private slots:
    void compose() {
        QByteArray layers;
        {
            QBuffer b(&layers);
            b.open(QIODevice::WriteOnly);
            QPdfWriter w(&b);
            w.setResolution(72);
            w.setPageLayout(QPageLayout(QPageSize(QSizeF(300, 200), QPageSize::Point), QPageLayout::Portrait, {}));
            QPainter p(&w);
            p.fillRect(QRectF(100, 0, 40, 200), Qt::black);
            w.newPage();
            p.fillRect(QRectF(0, 50, 300, 60), QColor(255, 230, 0));
            p.fillRect(QRectF(0, 80, 300, 60), QColor(255, 230, 0));
        }
        const QByteArray original = wbtest::samplePdf();
        const QByteArray result = wb::PdfiumThread::instance().run([&] {
            FPDF_DOCUMENT src = FPDF_LoadMemDocument64(layers.constData(), size_t(layers.size()), nullptr);
            FPDF_DOCUMENT ext = FPDF_LoadMemDocument64(original.constData(), size_t(original.size()), nullptr);
            FPDF_DOCUMENT out = FPDF_CreateNewDocument();
            FPDF_PAGE page = FPDFPage_New(out, 0, 300, 200);
            const auto place = [&](FPDF_DOCUMENT d, int n, const char* blend, FS_MATRIX m) {
                FPDF_XOBJECT x = FPDF_NewXObjectFromPage(out, d, n);
                FPDF_PAGEOBJECT o = FPDF_NewFormObjectFromXObject(x);
                FPDFPageObj_TransformF(o, &m);
                if (blend) FPDFPageObj_SetBlendMode(o, blend);
                FPDFPage_InsertObject(page, o);
                FPDF_CloseXObject(x);
            };
            place(src, 0, nullptr, {1, 0, 0, 1, 0, 0});
            place(ext, 0, nullptr, {0.2f, 0, 0, 0.2f, 170, 10});
            place(src, 1, "Darken", {1, 0, 0, 1, 0, 0});
            FPDFPage_GenerateContent(page);
            FPDF_ClosePage(page);
            Out f;
            f.version = 1;
            f.WriteBlock = [](FPDF_FILEWRITE* self, const void* d, unsigned long n) {
                static_cast<Out*>(self)->data.append(static_cast<const char*>(d), qsizetype(n)); return 1; };
            FPDF_SaveAsCopy(out, &f, 0);
            FPDF_CloseDocument(out); FPDF_CloseDocument(ext); FPDF_CloseDocument(src);
            return f.data;
        }).result();
        QFile file(QStringLiteral("spike.pdf"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(result);
        int images = -1; QString text;
        const QImage i = wb::PdfiumThread::instance().run([&] {
            FPDF_DOCUMENT d = FPDF_LoadMemDocument64(result.constData(), size_t(result.size()), nullptr);
            FPDF_PAGE p = FPDF_LoadPage(d, 0);
            QImage q(600, 400, QImage::Format_RGB32);
            q.fill(Qt::white);
            FPDF_BITMAP b = FPDFBitmap_CreateEx(600, 400, FPDFBitmap_BGRx, q.bits(), int(q.bytesPerLine()));
            FPDF_RenderPageBitmap(b, p, 0, 0, 600, 400, 0, 0);
            FPDFBitmap_Destroy(b);
            std::function<int(FPDF_PAGEOBJECT)> count = [&](FPDF_PAGEOBJECT o) {
                if (FPDFPageObj_GetType(o) == FPDF_PAGEOBJ_IMAGE) return 1;
                int n = 0;
                if (FPDFPageObj_GetType(o) == FPDF_PAGEOBJ_FORM)
                    for (int k = 0; k < FPDFFormObj_CountObjects(o); ++k) n += count(FPDFFormObj_GetObject(o, unsigned(k)));
                return n;
            };
            images = 0;
            for (int k = 0; k < FPDFPage_CountObjects(p); ++k) images += count(FPDFPage_GetObject(p, k));
            FPDF_TEXTPAGE t = FPDFText_LoadPage(p);
            QVector<ushort> buf(FPDFText_CountChars(t) + 1);
            FPDFText_GetText(t, 0, int(buf.size()) - 1, buf.data());
            text = QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.constData()));
            FPDFText_ClosePage(t); FPDF_ClosePage(p); FPDF_CloseDocument(d);
            return q;
        }).result();
        i.save(QStringLiteral("spike-pdf.png"));
        qInfo() << "text" << text << "images" << images << "size" << result.size();
        QCOMPARE(i.pixelColor(240, 160), QColor(Qt::black));          // highlighter over black stays black
        QCOMPARE(i.pixelColor(40, 120), QColor(255, 230, 0));
        QCOMPARE(i.pixelColor(40, 200), QColor(255, 230, 0));         // overlap does not darken
        QCOMPARE(images, 0);
        QVERIFY(text.contains(QStringLiteral("Sample 1")));
    }
};
WB_TEST_MAIN(T)
#include "spike_pdf.moc"
