#include "BoardFactory.h"
#include "PreviewSession.h"
#include "ShareCodec.h"
#include "TestMain.h"
#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QCryptographicHash>
#include <QtZlib/zlib.h>
#include <cmath>
#include <limits>
using namespace wb;

namespace {

QByteArray zlibPack(const QByteArray& raw, int level = Z_DEFAULT_COMPRESSION) {
    z_stream zs{};
    if (deflateInit(&zs, level) != Z_OK) return {};
    QByteArray out(qsizetype(deflateBound(&zs, uLong(raw.size()))), Qt::Uninitialized);
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(raw.constData()));
    zs.avail_in = uInt(raw.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = uInt(out.size());
    const int rc = deflate(&zs, Z_FINISH);
    const qsizetype size = qsizetype(zs.total_out);
    deflateEnd(&zs);
    if (rc != Z_STREAM_END) return {};
    out.resize(size);
    return out;
}

QByteArray wrapBundle(const QByteArray& cborPayload, const QByteArray& magic = QByteArrayLiteral("WBSHARE1"),
                      quint8 version = ShareFormatVersion) {
    QByteArray out = magic;
    out.append(char(version));
    out.append(zlibPack(cborPayload));
    return out;
}

QCborMap validRootMap() {
    const PenProfile pen{newId(), QStringLiteral("Pen"), Texture::Pen, 3.f, 0xff000000};
    return QCborMap{
        {0, int(ShareFormatVersion)},
        {1, QStringLiteral("Sample")},
        {2, encodeStyle(BoardStyle{0xffffffff, Pattern::Dots, 32.f})},
        {3, encodePens({pen})},
        {4, QCborMap{{0, 0.0}, {1, 0.0}, {2, 1.0}}},
        {5, QCborArray{}},
        {6, QCborArray{}},
    };
}

}  // namespace

class ShareCodecTest : public QObject {
    Q_OBJECT
private slots:
    void roundTripAllObjectTypes() {
        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.title = QStringLiteral("Geometry & PDF Notes");
        snap.style = BoardStyle{0xff1e2430, Pattern::Grid, 40.f};
        snap.pens = {
            {newId(), QStringLiteral("Fine"), Texture::Pen, 2.5f, 0xffffffff},
            {newId(), QStringLiteral("Highlight"), Texture::Highlighter, 18.f, 0xffffe600},
        };
        snap.view = Viewport{{123.5, -456.25}, 1.75};

        const auto encoded = encodeShareBundle(snap, assets);
        QVERIFY2(encoded, qPrintable(encoded.error));
        QVERIFY(encoded.value->startsWith("WBSHARE1"));
        QCOMPARE(quint8((*encoded.value)[8]), ShareFormatVersion);

        const auto decoded = decodeShareBundle(*encoded.value);
        QVERIFY2(decoded, qPrintable(decoded.error));
        QCOMPARE(decoded.value->snapshot.title, snap.title);
        QCOMPARE(decoded.value->snapshot.style, snap.style);
        QCOMPARE(decoded.value->snapshot.pens, snap.pens);
        QCOMPARE(decoded.value->snapshot.view.center, snap.view.center);
        QCOMPARE(decoded.value->snapshot.view.zoom, snap.view.zoom);
        QCOMPARE(decoded.value->snapshot.objects.size(), snap.objects.size());
        for (qsizetype i = 0; i < snap.objects.size(); ++i) {
            QVERIFY(wbtest::same(*decoded.value->snapshot.objects[i], *snap.objects[i]));
        }
        QCOMPARE(decoded.value->assets.size(), assets.size());
        for (const auto& meta : decoded.value->assets) {
            QVERIFY(assets.contains(meta.hash));
            const auto& pair = assets.value(meta.hash);
            QCOMPARE(meta.mime, pair.second);
            QCOMPARE(meta.size, qint64(pair.first.size()));
            QVERIFY(verifyAssetBytes(pair.first, meta.hash, meta.mime));
        }
    }

    void roundTripAllAllowedMimes() {
        const QVector<QPair<QString, QByteArray>> samples = {
            {QStringLiteral("image/png"), QByteArray::fromHex("89504e470d0a1a0a0000000d49484452")},
            {QStringLiteral("image/jpeg"), QByteArray::fromHex("ffd8ffe000104a4649460001")},
            {QStringLiteral("image/webp"), QByteArrayLiteral("RIFF\x10\x00\x00\x00WEBPVP8 ")},
            {QStringLiteral("image/bmp"), QByteArrayLiteral("BM\x36\x00\x00\x00")},
            {QStringLiteral("image/gif"), QByteArrayLiteral("GIF89a\x01\x00\x01\x00")},
            {QStringLiteral("image/svg+xml"), QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\"></svg>")},
            {QStringLiteral("application/pdf"), QByteArrayLiteral("%PDF-1.7\n%%EOF\n")},
        };
        for (const auto& [mime, data] : samples) {
            const AssetHash hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
            QVERIFY2(isAllowedShareMime(mime), qPrintable(mime));
            QVERIFY2(verifyAssetBytes(data, hash, mime), qPrintable(mime));
        }
    }

    void hostileHeadersAndTruncation() {
        QVERIFY(!decodeShareBundle({}));
        QVERIFY(!decodeShareBundle(QByteArrayLiteral("WBSHARE1")));
        QVERIFY(!decodeShareBundle(QByteArrayLiteral("WBSHARE1\x01")));
        QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(validRootMap()).toCbor(), QByteArrayLiteral("WBSHARE2"))));
        QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(validRootMap()).toCbor(), QByteArrayLiteral("WBSHARE1"), 2)));

        QByteArray valid = wrapBundle(QCborValue(validRootMap()).toCbor());
        QVERIFY(decodeShareBundle(valid));

        // Truncated zlib stream
        QByteArray truncated = valid.left(valid.size() - 5);
        QVERIFY(!decodeShareBundle(truncated));

        // Trailing bytes after valid zlib stream
        QByteArray trailing = valid;
        trailing.append('\x00');
        QVERIFY(!decodeShareBundle(trailing));
    }

    void zipBombRejected() {
        // 33 MiB of zeros compresses to ~34 KiB; decoder MUST stop at 32 MiB without expanding further.
        const QByteArray huge(33 * 1024 * 1024, '\0');
        const QByteArray compressed = zlibPack(huge, Z_BEST_SPEED);
        QVERIFY(!compressed.isEmpty());
        QVERIFY(compressed.size() < 256 * 1024);

        QByteArray bundle = QByteArrayLiteral("WBSHARE1");
        bundle.append(char(ShareFormatVersion));
        bundle.append(compressed);

        const auto res = decodeShareBundle(bundle);
        QVERIFY(!res);
        QVERIFY(res.error.contains(QLatin1String("maximum uncompressed size"), Qt::CaseInsensitive));
    }

    void craftedCborRejected() {
        // Invalid CBOR
        QVERIFY(!decodeShareBundle(wrapBundle(QByteArrayLiteral("\xff\xff\xff"))));

        // Non-map root
        QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(QCborArray{1, 2, 3}).toCbor())));

        // Wrong formatVersion
        {
            QCborMap m = validRootMap();
            m[0] = 2;
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Title > 120 chars
        {
            QCborMap m = validRootMap();
            m[1] = QString(MaxShareTitleChars + 1, u'a');
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Empty pens
        {
            QCborMap m = validRootMap();
            m[3] = encodePens({});
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // NaN coordinate in view
        {
            QCborMap m = validRootMap();
            m[4] = QCborMap{{0, std::numeric_limits<double>::quiet_NaN()}, {1, 0.0}, {2, 1.0}};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Out-of-range zoom
        {
            QCborMap m = validRootMap();
            m[4] = QCborMap{{0, 0.0}, {1, 0.0}, {2, 99.0}};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // NaN coordinate inside object payload
        {
            QCborMap obj = QCborValue::fromCbor(encodeObject(*wbtest::emoji({1, 2}))).toMap();
            obj[3] = std::numeric_limits<double>::quiet_NaN();
            QCborMap m = validRootMap();
            m[5] = QCborArray{QCborValue(obj).toCbor()};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Non-bytes object entry
        {
            QCborMap m = validRootMap();
            m[5] = QCborArray{QStringLiteral("bad")};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Disallowed MIME
        {
            const AssetHash h = QCryptographicHash::hash("x", QCryptographicHash::Sha256);
            QCborMap m = validRootMap();
            m[6] = QCborArray{QCborMap{{0, h}, {1, QStringLiteral("text/html")}, {2, 1}}};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Duplicate asset hash
        {
            const AssetHash h = QCryptographicHash::hash("x", QCryptographicHash::Sha256);
            QCborMap m = validRootMap();
            const QCborMap a{{0, h}, {1, QStringLiteral("image/png")}, {2, 16}};
            m[6] = QCborArray{a, a};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
        // Asset size > 15 MiB
        {
            const AssetHash h = QCryptographicHash::hash("x", QCryptographicHash::Sha256);
            QCborMap m = validRootMap();
            m[6] = QCborArray{QCborMap{{0, h}, {1, QStringLiteral("image/png")}, {2, MaxShareAssetBytes + 1}}};
            QVERIFY(!decodeShareBundle(wrapBundle(QCborValue(m).toCbor())));
        }
    }

    void assetVerificationRejectsBadInputs() {
        const QByteArray png = QByteArray::fromHex("89504e470d0a1a0a0000000d49484452");
        const AssetHash pngHash = QCryptographicHash::hash(png, QCryptographicHash::Sha256);
        const QByteArray wrongHash(32, '\x42');

        QVERIFY(!verifyAssetBytes(png, wrongHash, QStringLiteral("image/png")));
        QVERIFY(!verifyAssetBytes({}, QCryptographicHash::hash({}, QCryptographicHash::Sha256), QStringLiteral("image/png")));
        QVERIFY(!verifyAssetBytes(png, pngHash, QStringLiteral("image/png"), png.size() - 1));
        QVERIFY(!verifyAssetBytes(png, pngHash, QStringLiteral("application/pdf")));
        QVERIFY(!verifyAssetBytes(png, pngHash, QStringLiteral("image/jpeg")));

        const QByteArray fakePdf = QByteArrayLiteral("NOT_A_PDF");
        QVERIFY(!verifyAssetBytes(fakePdf, QCryptographicHash::hash(fakePdf, QCryptographicHash::Sha256),
                                  QStringLiteral("application/pdf")));

        const QByteArray xssSvg = QByteArrayLiteral("<svg><script>alert(1)</script></svg>");
        QVERIFY(!verifyAssetBytes(xssSvg, QCryptographicHash::hash(xssSvg, QCryptographicHash::Sha256),
                                  QStringLiteral("image/svg+xml")));

        const QByteArray html = QByteArrayLiteral("<html></html>");
        QVERIFY(!verifyAssetBytes(html, QCryptographicHash::hash(html, QCryptographicHash::Sha256),
                                  QStringLiteral("text/html")));
    }

    void encodeRejectsBadInputs() {
        BoardSnapshot s;
        s.title = QString(MaxShareTitleChars + 1, u'z');
        s.pens = {{newId(), QStringLiteral("Pen"), Texture::Pen, 3.f, 0xff000000}};
        QVERIFY(!encodeShareBundle(s, {}));

        s.title = QStringLiteral("Ok");
        s.pens.clear();
        QVERIFY(!encodeShareBundle(s, {}));

        s.pens = {{newId(), QStringLiteral("Pen"), Texture::Pen, 3.f, 0xff000000}};
        s.view.zoom = 50.0;
        QVERIFY(!encodeShareBundle(s, {}));

        s.view.zoom = 1.0;
        AssetMap badAssets;
        badAssets.insert(QByteArray(32, '\x11'), {QByteArrayLiteral("bad"), QStringLiteral("image/png")});
        QVERIFY(!encodeShareBundle(s, badAssets));
    }

    void previewSessionIsReadOnly() {
        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.boardId = newId();
        snap.title = QStringLiteral("Preview Me");
        snap.pens = {{newId(), QStringLiteral("Pen"), Texture::Pen, 3.f, 0xff000000}};
        snap.view = Viewport{{10, 20}, 1.5};

        PreviewSession session(snap, assets);
        QCOMPARE(session.boardId(), snap.boardId);
        QVERIFY(session.readOnly());
        QCOMPARE(session.title(), QStringLiteral("Preview Me"));
        QCOMPARE(session.pens(), snap.pens);
        QCOMPARE(session.saveState(), SaveState::Saved);
        QVERIFY(session.saveError().isEmpty());
        QVERIFY(session.flush(100));
        QVERIFY(!session.saveCopyTo(QStringLiteral("ignored.wboard")));
        QCOMPARE(session.document().count(), snap.objects.size());

        // setPens & setThumbnail are ignored in read-only preview.
        session.setPens({{newId(), QStringLiteral("Other"), Texture::Ink, 5.f, 0xffff0000}});
        QCOMPARE(session.pens(), snap.pens);
        QImage img(4, 4, QImage::Format_ARGB32);
        img.fill(Qt::red);
        session.setThumbnail(img);

        // Viewport updates stay allowed for pan/zoom, clamped to [MinZoom, MaxZoom].
        session.setViewport({{50, 60}, 999.0});
        QCOMPARE(session.viewport().center, QPointF(50, 60));
        QCOMPARE(session.viewport().zoom, MaxZoom);

        // Assets are accessible and thread-safe.
        for (auto it = assets.constBegin(); it != assets.constEnd(); ++it) {
            QCOMPARE(session.assets().get(it.key()), it->first);
            QCOMPARE(session.assets().mime(it.key()), it->second);
        }
    }

    void contentHashInvariantsAndUndoCancellation() {
        const auto xorInto = [](QByteArray& acc, const QByteArray& h) {
            for (qsizetype i = 0; i < 32; ++i) acc[i] = char(acc[i] ^ h[i]);
        };

        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.title = QStringLiteral("Hash Board");
        snap.style = BoardStyle{0xffffffff, Pattern::Dots, 32.f};
        const QByteArray baseHash = shareContentHash(snap);
        QCOMPARE(baseHash.size(), 32);

        // Timestamps, revision counters, and object ordering do not affect the hash.
        BoardSnapshot restamped = snap;
        restamped.created += 9999;
        restamped.modified += 9999;
        std::reverse(restamped.objects.begin(), restamped.objects.end());
        if (!restamped.objects.isEmpty()) {
            Object copy = *restamped.objects.first();
            copy.created += 500;
            copy.modified += 1000;
            copy.revision += 7;
            restamped.objects[0] = std::make_shared<const Object>(std::move(copy));
        }
        QCOMPARE(shareContentHash(restamped), baseHash);

        // Title changes & trimming.
        BoardSnapshot trimmed = snap;
        trimmed.title = QStringLiteral("  Hash Board  ");
        QCOMPARE(shareContentHash(trimmed), baseHash);

        BoardSnapshot renamed = snap;
        renamed.title = QStringLiteral("Renamed Board");
        QVERIFY(shareContentHash(renamed) != baseHash);

        // Style changes.
        BoardSnapshot restyled = snap;
        restyled.style.pattern = Pattern::Grid;
        QVERIFY(shareContentHash(restyled) != baseHash);

        // Incremental XOR matches full shareContentHash across add+undo, edit+undo, and rename+rename-back.
        Document doc;
        doc.load(snap);
        QByteArray acc(32, '\0');
        for (const auto& o : doc.inOrder()) {
            if (o) xorInto(acc, objectContentHash(*o));
        }
        QString liveTitle = snap.title;
        connect(&doc, &Document::changed, this, [&](const Command& c) {
            for (const Change& ch : c.changes) {
                if (ch.before) xorInto(acc, objectContentHash(*ch.before));
                if (ch.after) xorInto(acc, objectContentHash(*ch.after));
            }
        });
        const auto currentHash = [&] { return boardContentHash(liveTitle, doc.style(), acc); };
        QCOMPARE(currentHash(), baseHash);

        // Add object -> hash changes -> undo -> hash returns to baseHash.
        ObjectPtr addedObj = wbtest::emoji({42, 24});
        doc.apply(Command{QStringLiteral("Add"), {Change{nullptr, addedObj}}, std::nullopt, {}});
        QVERIFY(currentHash() != baseHash);
        doc.undo();
        QCOMPARE(currentHash(), baseHash);

        // Redo -> changes again -> undo -> matches baseHash again.
        doc.redo();
        QVERIFY(currentHash() != baseHash);
        doc.undo();
        QCOMPARE(currentHash(), baseHash);

        // Edit existing object -> hash changes -> undo -> hash returns to baseHash.
        const ObjectPtr target = doc.inOrder().first();
        Object moved = *target;
        moved.origin += QPointF(15, -10);
        doc.apply(Command{QStringLiteral("Move"), {Change{target, std::make_shared<const Object>(std::move(moved))}}, std::nullopt, {}});
        QVERIFY(currentHash() != baseHash);
        doc.undo();
        QCOMPARE(currentHash(), baseHash);

        // Style change -> hash changes -> undo -> hash returns to baseHash.
        doc.apply(Command{QStringLiteral("Style"), {}, std::make_pair(doc.style(), BoardStyle{0xff101010, Pattern::Lines, 24.f}), {}});
        QVERIFY(currentHash() != baseHash);
        doc.undo();
        QCOMPARE(currentHash(), baseHash);

        // Rename -> changes -> rename back -> matches baseHash.
        liveTitle = QStringLiteral("Temp Title");
        QVERIFY(currentHash() != baseHash);
        liveTitle = snap.title;
        QCOMPARE(currentHash(), baseHash);
    }
};

WB_TEST_MAIN(ShareCodecTest)
#include "test_share_codec.moc"
