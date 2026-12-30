#include "Clip.h"
#include "EditTest.h"
#include "LiveSession.h"
#include <QBuffer>
#include <QCborArray>
#include <QCborMap>
#include <QCryptographicHash>
using namespace edittest;

static QByteArray content(const ObjectPtr& p) {      // everything except what pasting may change
    Object o = *p;
    o.id = QUuid(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11);
    o.z = "a0"; o.origin = {}; o.created = o.modified = 0; o.revision = 1;
    return encodeObject(o);
}

struct Format final : ITextEditing {                 // reports a chosen format
    void setContext(ToolContext*) override {}
    void begin(ObjectId) override {}
    void commit() override {}
    bool active() const override { return false; }
    ObjectId current() const override { return {}; }
    TextRun currentFormat() const override { return format; }
    void applyFormat(const QVariantMap&) override {}
    TextRun format;
};

class T : public QObject {
    Q_OBJECT
    static void put(const QByteArray& own) { auto* m = new QMimeData; m->setData(edit::clipMime(), own); edit::setClipboardData(m); }
private slots:
    void cleanup() { edit::setClipboardData(nullptr); }
    void betweenBoards() {
        AssetMap a;
        const auto all = wbtest::oneOfEach(a);
        const auto from = std::make_unique<EditBoard>(all, a);
        EditBoard to;
        from->services.edit->selectAll();
        from->services.edit->copy();
        QCOMPARE(from->doc().canUndo(), false);
        to.add(wbtest::emoji({0, 0}));
        to.services.edit->paste(QPointF(1000, -500));
        const auto x = from->doc().inOrder(), y = to.doc().inOrder().mid(1);
        QCOMPARE(y.size(), x.size());
        QSet<ObjectId> ids;
        for (qsizetype i = 0; i < x.size(); ++i) {
            QCOMPARE(content(x[i]), content(y[i]));
            QVERIFY(x[i]->id != y[i]->id);
            QCOMPARE_LT(dist(y[i]->origin - y[0]->origin, x[i]->origin - x[0]->origin), 1e-6);
            ids.insert(y[i]->id);
            for (const auto& h : {x[i]->as<ImageData>() ? x[i]->as<ImageData>()->asset : AssetHash(), x[i]->as<PdfPageData>() ? x[i]->as<PdfPageData>()->asset : AssetHash()}) {
                if (h.isEmpty()) continue;
                QVERIFY(!to.session->assets().get(h).isEmpty());
                QCOMPARE(to.session->assets().get(h), from->session->assets().get(h));
                QCOMPARE(to.session->assets().mime(h), from->session->assets().mime(h));
            }
        }
        QCOMPARE(to.selection.ids(), ids);
        QCOMPARE_LT(dist(to.spy.frame->center, {1000, -500}), 1e-6);
        to.doc().undo();
        QCOMPARE(to.doc().count(), 1);
        to.spy.setView({{77, 88}, 1}, false);
        to.services.edit->paste({});
        QCOMPARE_LT(dist(to.spy.frame->center, {77, 88}), 1e-6);
    }
    // A live room stores photos without their metadata, so the same picture gets another hash there.
    void intoLiveRoom() {
        struct Stripping final : ILiveAssetStore {
            AssetHash put(const QByteArray& d, const QString& m) override {
                const QByteArray clean = d.startsWith("clean ") ? d : "clean " + d;
                const AssetHash h = QCryptographicHash::hash(clean, QCryptographicHash::Sha256);
                files.insert(h, {clean, m});
                return h;
            }
            QByteArray get(const AssetHash& h) const override { return files.value(h).first; }
            QString mime(const AssetHash& h) const override { return files.value(h).second; }
            void registerRemoteAssets(const QVector<ShareAssetMeta>&) override {}
            void fetchAllMissing(std::function<void(CloudError)>) override {}
            AssetMap allLoadedAssets() const override { return files; }
            QVector<ShareAssetMeta> takeNewlyAddedMetas() override { return {}; }
            AssetMap files;
        };
        AssetMap a;
        EditBoard b({}, a);
        for (const auto& o : {wbtest::image({}, a, {300, 200}), wbtest::pdfPage({500, 0}, a)}) b.add(o);
        for (auto it = a.cbegin(); it != a.cend(); ++it) b.session->assets().put(it->first, it->second);
        b.services.edit->selectAll();
        b.services.edit->copy();

        LiveSession live(std::make_shared<Stripping>(), nullptr);
        LiveWelcomeMsg w;
        w.userId = w.hostUserId = QStringLiteral("user_alice");
        live.applyServerMessage(w);
        ToolContext ctx{live, b.spy, b.selection, *b.services.settings, b.services, b.session->pens().first(), {}};
        b.services.edit->setContext(&ctx);
        b.services.edit->paste(QPointF(0, 0));
        const auto pasted = live.document().inOrder();
        b.services.edit->setContext(&b.ctx);
        QCOMPARE(pasted.size(), 2);
        for (const auto& o : pasted) {
            const auto* i = o->as<ImageData>();
            const AssetHash h = i ? i->asset : o->as<PdfPageData>()->asset;
            QVERIFY(!a.contains(h));
            QVERIFY(live.assets().get(h).startsWith("clean "));
        }
    }
    void survivesClosingTheApp() {                   // the picture is still wanted when the services have gone
        AssetMap a;
        { EditBoard b(wbtest::oneOfEach(a), a); b.services.edit->selectAll(); b.services.edit->copy(); }
        const auto* d = edit::clipboardData();
        QVERIFY(d && d->hasImage());
        QVERIFY(!qvariant_cast<QImage>(d->imageData()).isNull());
        QVERIFY(d->text().contains(QStringLiteral("Hello")));
        EditBoard c;
        c.services.edit->paste({});
        QCOMPARE(c.doc().count(), wbtest::oneOfEach(a).objects.size());
    }
    void picture() {
        EditBoard b;
        b.doc().apply({{}, {}, std::make_pair(BoardStyle(), BoardStyle{0xffeeeeff}), {}});
        b.add(wbtest::shape(ShapeKind::Polygon, {0, 0}, {100, 60}, 4, 0xffff0000));
        b.add(wbtest::note({200, 0}, QStringLiteral("Note text")));
        b.services.edit->selectAll();
        b.services.edit->copy();
        const QImage i = qvariant_cast<QImage>(edit::clipboardData()->imageData());
        QVERIFY(i.width() > 600);
        i.save(QStringLiteral("p06-clipboard.png"));
        QCOMPARE(i.pixelColor(2, 2), QColor(0xffeeeeff));
        QVERIFY(!edit::clipboardData()->text().isEmpty());
        b.selection.set({b.doc().inOrder()[0]->id});
        b.services.edit->copy();
        QVERIFY(!edit::clipboardData()->hasText());  // only if text is selected
    }
    void otherContent() {
        EditBoard b;
        auto* m = new QMimeData;
        m->setText(QStringLiteral("First line\r\nSecond \u0645\u0631\u062d\u0628\u0627\n\n"));
        edit::setClipboardData(m);
        b.services.edit->paste(QPointF(10, 20));
        QCOMPARE(b.doc().count(), 1);
        auto o = b.doc().inOrder().last();
        QCOMPARE(o->as<TextBoxData>()->runs[0].text, QStringLiteral("First line\nSecond \u0645\u0631\u062d\u0628\u0627"));
        QVERIFY(o->as<TextBoxData>()->autoWidth && o->as<TextBoxData>()->height > 40 && o->as<TextBoxData>()->width > 80);
        QCOMPARE(o->origin, QPointF(10, 20));
        m = new QMimeData;
        m->setText(QString(5000, u'x').replace(50, 1, QStringLiteral(" ")));
        edit::setClipboardData(m);
        b.services.edit->paste(QPointF(10, 20));
        o = b.doc().inOrder().last();
        QVERIFY(!o->as<TextBoxData>()->autoWidth && o->as<TextBoxData>()->width == 600.f);

        QImage i(30, 20, QImage::Format_RGB32);
        i.fill(Qt::green);
        m = new QMimeData;
        m->setImageData(i);
        m->setText(QStringLiteral("not wanted"));    // the image comes first
        edit::setClipboardData(m);
        const auto count = b.doc().count();
        b.services.edit->paste(QPointF(5, 6));
        QTRY_COMPARE(b.doc().count(), count + 1);    // pictures are read in the background
        o = b.doc().inOrder().last();
        QVERIFY(o->as<ImageData>());
        QCOMPARE(b.selection.ids(), QSet<ObjectId>{o->id});

        const QString file = b.modules.dir.filePath(QStringLiteral("a.png"));
        QVERIFY(i.save(file));
        m = new QMimeData;
        m->setUrls({QUrl::fromLocalFile(file)});
        edit::setClipboardData(m);
        const int n = b.doc().count();
        b.services.edit->paste(QPointF(5, 6));
        QTRY_COMPARE(b.doc().count(), n + 1);
        edit::setClipboardData(nullptr);
        b.services.edit->paste({});
        QCOMPARE(b.doc().count(), n + 1);
    }
    void pastedTextFormat() {
        EditBoard b;
        Format editing;
        ITextEditing* const usual = std::exchange(b.services.textEditing, &editing);
        const auto paste = [&](const TextRun& f) {
            editing.format = f;
            auto* m = new QMimeData;
            m->setText(QStringLiteral("abc"));
            edit::setClipboardData(m);
            b.services.edit->paste({});
            return b.doc().inOrder().last()->as<TextBoxData>()->runs[0];
        };
        const QString arial = QStringLiteral("Arial"), segoe = QStringLiteral("Segoe UI"), abc = QStringLiteral("abc");
        // A uniform format is used as it is. Mixed values are empty or 0 and get the defaults, one by one.
        const TextRun full = paste({{}, arial, 32, true, false, false, 0xffff0000});
        const TextRun size = paste({{}, arial, 0, true, false, false, 0xffff0000});
        const TextRun color = paste({{}, arial, 32, false, false, false, 0});
        const TextRun family = paste({{}, {}, 32, false, true, false, 0xffff0000});
        const TextRun all = paste({{}, {}, 0, false, false, false, 0});
        b.doc().apply({{}, {}, std::make_pair(BoardStyle(), BoardStyle{0xff101010}), {}});
        const TextRun dark = paste({{}, arial, 32, false, false, false, 0});
        for (const auto& o : b.doc().inOrder()) QVERIFY(decodeObject(encodeObject(*o)));
        b.services.textEditing = usual;
        QCOMPARE(full, (TextRun{abc, arial, 32, true, false, false, 0xffff0000}));
        QCOMPARE(size, (TextRun{abc, arial, 20, true, false, false, 0xffff0000}));
        QCOMPARE(color, (TextRun{abc, arial, 32, false, false, false, 0xff1f1f1f}));
        QCOMPARE(family, (TextRun{abc, segoe, 32, false, true, false, 0xffff0000}));
        QCOMPARE(all, (TextRun{abc, segoe, 20, false, false, false, 0xff1f1f1f}));
        QCOMPARE(dark.color, 0xffffffff);
    }
    void damagedDataIsRejected() {
        AssetMap a;
        EditBoard b;
        QRandomGenerator r(1);
        QVector<ObjectPtr> some;
        for (int i = 0; i < 12; ++i) some << wbtest::randomObject(r, &a);
        const QByteArray good = edit::encodeClip({some, a});
        QVERIFY(edit::decodeClip(good));
        int accepted = 0;
        for (int i = 0; i < 6000; ++i) {
            QByteArray d = good;
            if (i % 3 == 0) d.truncate(r.bounded(int(d.size())));
            else for (int k = 0, n = 1 + r.bounded(8); k < n; ++k) d[r.bounded(int(d.size()))] = char(r.bounded(256));
            if (i % 5 == 0) d.insert(r.bounded(int(d.size() + 1)), QByteArray(r.bounded(20), char(r.bounded(256))));
            if (i % 20) { if (const auto c = edit::decodeClip(d)) { ++accepted; for (const auto& o : c.value->objects) QVERIFY(decodeObject(encodeObject(*o))); } continue; }
            put(d);
            const int before = b.doc().count();
            b.services.edit->paste({});
            if (b.doc().count() != before) { ++accepted; for (const auto& o : b.doc().inOrder()) QVERIFY(decodeObject(encodeObject(*o))); b.doc().undo(); }
        }
        qInfo("changed but still valid: %d of 6000", accepted);    // e.g. another digit in a coordinate

        const auto rejected = [&](const QByteArray& d) { put(d); const int n = b.doc().count(); b.services.edit->paste({}); return b.doc().count() == n && !edit::decodeClip(d); };
        const auto map = [&] { return QCborValue::fromCbor(good).toMap(); };
        QVERIFY(rejected({}));
        QVERIFY(rejected("hello"));
        QVERIFY(rejected(QByteArray(100'000, '\x9f')));        // deeply nested
        QVERIFY(rejected(QByteArray::fromHex("5bffffffffffffff00")));  // claims to be enormous
        QVERIFY(rejected(good + 'x'));
        auto m = map(); m[0] = 2; QVERIFY(rejected(QCborValue(m).toCbor()));
        m = map(); m[1] = QCborArray(); QVERIFY(rejected(QCborValue(m).toCbor()));
        const auto withFile = [&](const QByteArray& hash, const QString& mime, const QByteArray& data) {
            auto x = map(); auto files = x[2].toMap(); files[QCborValue(hash)] = QCborArray{mime, data}; x[2] = files; return QCborValue(x).toCbor();
        };
        const QByteArray h = QCryptographicHash::hash("data", QCryptographicHash::Sha256);
        QVERIFY(edit::decodeClip(withFile(h, QStringLiteral("image/png"), "data")));
        QVERIFY(rejected(withFile(h, QStringLiteral("image/png"), "other data")));     // wrong hash
        QVERIFY(rejected(withFile(h, QStringLiteral("text/html"), "data")));
        const auto pdf = wbtest::pdfPage({0, 0}, a);
        const QByteArray pdfHash = pdf->as<PdfPageData>()->asset;
        QVERIFY(rejected(edit::encodeClip({{pdf}, {{pdfHash, {a.value(pdfHash).first, QStringLiteral("image/png")}}}})));
        QCOMPARE(b.doc().count(), 0);
        // A picture without its file is left out, the rest is kept.
        put(edit::encodeClip({{pdf, wbtest::emoji({0, 0})}, {}}));
        EditBoard fresh;
        fresh.services.edit->paste({});
        QCOMPARE(fresh.doc().count(), 1);
        QVERIFY(fresh.doc().inOrder()[0]->as<EmojiData>());
    }
};
WB_TEST_MAIN(T)
#include "test_clipboard.moc"
