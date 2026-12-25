// Files and a canvas without a window for the tests of this module.
#pragma once
#include "BoardFactory.h"
#include "ContentImport.h"
#include "ContentSource.h"
#include "TestMain.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QQuickItem>
#include <QSignalSpy>
#include <QtEndian>

namespace samples {
using namespace wb;

struct Canvas final : ICanvas {
    QQuickItem area;
    Viewport v;
    QVector<ObjectPtr> preview;
    Canvas() { area.setSize({1000, 800}); }
    QQuickItem* item() override { return &area; }
    void setSession(IBoardSession*) override {}
    Viewport view() const override { return v; }
    void setView(Viewport n, bool) override { v = n; }
    void zoomAt(QPointF, double) override {}
    void fitContent(bool) override {}
    QPointF toBoard(QPointF p) const override { return v.center + (p - QPointF(500, 400)) / v.zoom; }
    QPointF toScreen(QPointF p) const override { return (p - v.center) * v.zoom + QPointF(500, 400); }
    void setLive(const LiveInk*) override {}
    void setPreview(const QVector<ObjectPtr>& p) override { preview = p; }
    void lift(const QSet<ObjectId>&, const QTransform&) override {}
    void drop() override {}
    void setHidden(const QSet<ObjectId>&) override {}
    void setFaded(const QSet<ObjectId>&) override {}
    void setSelectionFrame(const std::optional<SelectionFrame>&) override {}
    void setMarquee(const std::optional<QRectF>&) override {}
    void setLasso(const QPolygonF&) override {}
    void setEraserCircle(const std::optional<EraserCircle>&) override {}
    void requestThumbnail(QSize, std::function<void(QImage)>) override {}
};

struct Board {                 // an open board without a window
    wbtest::Modules modules;
    Canvas canvas;
    Selection selection;
    std::shared_ptr<IBoardSession> session;
    std::unique_ptr<ToolContext> context;
    QTemporaryDir files;
    QSignalSpy added, failed, choice;
    explicit Board(const BoardSnapshot& s = {}, const AssetMap& a = {})
        : session(modules.board(s, a)), added(modules.services.import, &IContentImport::added),
          failed(modules.services.import, &IContentImport::failed), choice(modules.services.import, &IContentImport::pdfNeedsChoice) {
        context.reset(new ToolContext{*session, canvas, selection, *modules.services.settings, modules.services, session->pens().first(), {}});
        import().setContext(context.get());
    }
    ~Board() { import().setContext(nullptr); source().release(session->assets()); }
    IContentImport& import() { return *modules.services.import; }
    content::ContentSource& source() { return static_cast<content::ContentSource&>(*modules.services.content); }
    Document& doc() { return session->document(); }
    IAssetStore& assets() { return session->assets(); }
    QString file(const QString& name, const QByteArray& data) {
        QFile f(files.filePath(name));
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) qFatal("cannot write");
        return f.fileName();
    }
};

inline QByteArray encoded(const QImage& i, const char* format, int quality = -1) {
    QByteArray d;
    QBuffer b(&d);
    b.open(QIODevice::WriteOnly);
    if (!i.save(&b, format, quality)) qFatal("cannot encode");
    return d;
}
// Colors change over the whole picture, so that it does not compress to nothing. Top left red, top right green.
inline QImage photo(QSize s, int seed = 0) {
    QImage i(s, QImage::Format_RGB32);
    for (int y = 0; y < s.height(); ++y) {
        auto* l = reinterpret_cast<QRgb*>(i.scanLine(y));
        for (int x = 0; x < s.width(); ++x) l[x] = qRgb((x * 3 + seed * 37) & 255, (y * 2 + seed * 11) & 255, ((x ^ y) + seed) & 255);
    }
    QPainter p(&i);
    p.fillRect(0, 0, s.width() / 4, s.height() / 4, Qt::red);
    p.fillRect(s.width() - s.width() / 4, 0, s.width() / 4, s.height() / 4, Qt::green);
    return i;
}
// Adds the note cameras use for pictures taken with the camera turned (6 = turn 90 degrees clockwise to see it upright).
inline QByteArray withRotation(const QByteArray& jpeg, char orientation) {
    QByteArray exif("Exif\0\0II*\0\x08\0\0\0\x01\0\x12\x01\x03\0\x01\0\0\0", 28 - 4);
    exif += QByteArray(1, orientation) + QByteArray(3, 0) + QByteArray(4, 0);
    QByteArray head("\xff\xe1", 2);
    head += char((exif.size() + 2) >> 8);
    head += char((exif.size() + 2) & 255);
    return jpeg.first(2) + head + exif + jpeg.sliced(2);
}

struct Page { double w = 595, h = 842; int rotate = 0; QByteArray text = "Sample"; };
inline QByteArray rc4(const QByteArray& key, QByteArray d) {
    uchar s[256];
    for (int i = 0; i < 256; ++i) s[i] = uchar(i);
    for (int i = 0, j = 0; i < 256; ++i) { j = (j + s[i] + uchar(key[i % key.size()])) & 255; std::swap(s[i], s[j]); }
    int i = 0, j = 0;
    for (char& c : d) { i = (i + 1) & 255; j = (j + s[i]) & 255; std::swap(s[i], s[j]); c = char(uchar(c) ^ s[(s[i] + s[j]) & 255]); }
    return d;
}
// Small PDFs, with the standard 40 bit protection if there is a password.
inline QByteArray pdf(const QList<Page>& pages, const QByteArray& password = {}) {
    const auto md5 = [](const QByteArray& d) { return QCryptographicHash::hash(d, QCryptographicHash::Md5); };
    static const QByteArray Pad = QByteArray::fromHex("28bf4e5e4e758a4164004e56fffa01082e2e00b6d0683e802f0ca9fe6453697a");
    const QByteArray id = md5("id"), user = (password + Pad).first(32), owner = rc4(md5(("owner" + Pad).first(32)).first(5), user);
    const QByteArray key = md5(user + owner + QByteArray::fromHex("fcffffff") + id).first(5);
    QByteArray out = "%PDF-1.4\n", kids;
    QList<qsizetype> at;
    const auto obj = [&](const QByteArray& body) { at << out.size(); out += QByteArray::number(at.size()) + " 0 obj\n" + body + "\nendobj\n"; };
    const auto num = [](double v) { return QByteArray::number(v, 'f', 2); };
    for (int i = 0; i < pages.size(); ++i) kids += QByteArray::number(4 + 2 * i) + " 0 R ";
    obj("<</Type/Catalog/Pages 2 0 R>>");
    obj("<</Type/Pages/Count " + QByteArray::number(pages.size()) + "/Kids[" + kids + "]>>");
    obj("<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>");
    for (int i = 0; i < pages.size(); ++i) {
        const Page& p = pages[i];
        const int n = 5 + 2 * i;
        obj("<</Type/Page/Parent 2 0 R/Rotate " + QByteArray::number(p.rotate) + "/MediaBox[0 0 " + num(p.w) + ' ' + num(p.h)
            + "]/Resources<</Font<</F1 3 0 R>>>>/Contents " + QByteArray::number(n) + " 0 R>>");
        // A red square at the top left of the unrotated page
        QByteArray s = "1 0 0 rg 0 " + num(p.h * 0.75) + ' ' + num(p.w * 0.25) + ' ' + num(p.h * 0.25) + " re f 0 g BT /F1 24 Tf 40 "
                       + num(p.h * 0.5) + " Td (" + p.text + ") Tj ET";
        if (!password.isEmpty()) s = rc4(md5(key + char(n & 255) + char(n >> 8) + QByteArray(3, 0)).first(10), s);
        obj("<</Length " + QByteArray::number(s.size()) + ">>stream\n" + s + "\nendstream");
    }
    QByteArray extra;
    if (!password.isEmpty()) {
        obj("<</Filter/Standard/V 1/R 2/P -4/O<" + owner.toHex() + ">/U<" + rc4(key, Pad).toHex() + ">>>");
        extra = "/Encrypt " + QByteArray::number(at.size()) + " 0 R/ID[<" + id.toHex() + "><" + id.toHex() + ">]";
    }
    const auto xref = out.size();
    out += "xref\n0 " + QByteArray::number(at.size() + 1) + "\n0000000000 65535 f \n";
    for (auto o : at) out += QByteArray::number(o).rightJustified(10, '0') + " 00000 n \n";
    return out + "trailer<</Size " + QByteArray::number(at.size() + 1) + "/Root 1 0 R" + extra + ">>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
}

inline QImage painted(IContentSource& s, const Object& o, IAssetStore& a, QSize px) {
    QImage i(px, QImage::Format_ARGB32_Premultiplied);
    i.fill(Qt::transparent);
    QPainter p(&i);
    const QRectF r = localBounds(o);
    p.scale(px.width() / r.width(), px.height() / r.height());
    p.translate(-r.topLeft());
    s.paint(p, o, a);
    return i;
}
// Asks again after each ready(id) until the answer stops improving.
inline QImage finalPicture(IContentSource& s, const Object& o, IAssetStore& a, QSize px, QRectF region = {}, int timeout = 20000) {
    QSignalSpy ready(&s, &IContentSource::ready);
    QImage i = s.picture(o, px, region, a);
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < timeout) {
        const auto n = ready.count();
        if (!ready.wait(ready.isEmpty() ? timeout : 150) && ready.count() == n) break;
        i = s.picture(o, px, region, a);
    }
    return i;
}
}  // namespace samples
