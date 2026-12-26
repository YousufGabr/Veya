// .wbshare format: 8-byte magic "WBSHARE1" + 1-byte version (0x01) + RFC 1950 zlib-compressed CBOR map.
// Decoder treats all inputs as hostile: bounded streaming inflate (<= 32 MiB), strict CBOR and asset checks.
#include "ShareCodec.h"
#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QCryptographicHash>
#include <QSet>
#include <QtZlib/zlib.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wb {
namespace {

constexpr char ShareMagic[] = "WBSHARE1";
constexpr qsizetype HeaderSize = ShareMagicSize + 1;
constexpr double MaxCoord = 1e12;

enum BundleKey {
    BFormatVersion = 0,
    BTitle = 1,
    BStyle = 2,
    BPens = 3,
    BView = 4,
    BObjects = 5,
    BAssets = 6
};

enum ViewKey { VX = 0, VY = 1, VZoom = 2 };
enum AssetKey { AHash = 0, AMime = 1, ASize = 2 };

struct Bad {
    const char* what;
};

double finiteNum(const QCborValue& v, double lo, double hi, const char* what) {
    const double d = v.isInteger() ? double(v.toInteger()) : v.isDouble() ? v.toDouble() : NAN;
    if (!std::isfinite(d) || d < lo || d > hi) throw Bad{what};
    return d;
}

qint64 intRange(const QCborValue& v, qint64 lo, qint64 hi, const char* what) {
    if (!v.isInteger() || v.toInteger() < lo || v.toInteger() > hi) throw Bad{what};
    return v.toInteger();
}

bool hasMagicBytes(const QByteArray& data, const QString& mime) {
    if (mime == QLatin1String("image/png")) {
        static constexpr unsigned char png[] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
        return data.size() >= qsizetype(sizeof(png))
            && std::memcmp(data.constData(), png, sizeof(png)) == 0;
    }
    if (mime == QLatin1String("image/jpeg")) {
        static constexpr unsigned char jpg[] = {0xFF, 0xD8, 0xFF};
        return data.size() >= qsizetype(sizeof(jpg))
            && std::memcmp(data.constData(), jpg, sizeof(jpg)) == 0;
    }
    if (mime == QLatin1String("image/webp")) {
        return data.size() >= 12
            && std::memcmp(data.constData(), "RIFF", 4) == 0
            && std::memcmp(data.constData() + 8, "WEBP", 4) == 0;
    }
    if (mime == QLatin1String("image/bmp")) {
        return data.size() >= 2 && data[0] == 'B' && data[1] == 'M';
    }
    if (mime == QLatin1String("image/gif")) {
        return data.size() >= 6
            && (std::memcmp(data.constData(), "GIF87a", 6) == 0
                || std::memcmp(data.constData(), "GIF89a", 6) == 0);
    }
    if (mime == QLatin1String("application/pdf")) {
        return data.size() >= 5 && std::memcmp(data.constData(), "%PDF-", 5) == 0;
    }
    if (mime == QLatin1String("image/svg+xml")) {
        QByteArray view = data;
        if (view.startsWith("\xEF\xBB\xBF")) view = view.mid(3);
        const QByteArray lower = view.trimmed().toLower();
        const bool startsSvg = lower.startsWith("<svg") || lower.startsWith("<?xml");
        if (!startsSvg || !lower.contains("<svg")) return false;
        if (lower.contains("<script")) return false;
        return true;
    }
    return false;
}

bool zlibCompress(const QByteArray& input, QByteArray& output, QString& error) {
    z_stream zs{};
    if (deflateInit(&zs, Z_DEFAULT_COMPRESSION) != Z_OK) {
        error = QStringLiteral("Failed to initialize share compressor.");
        return false;
    }
    struct Guard {
        z_stream* s;
        ~Guard() { deflateEnd(s); }
    } guard{&zs};

    const uLong bound = deflateBound(&zs, uLong(input.size()));
    output.resize(qsizetype(bound));
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
    zs.avail_in = uInt(input.size());
    zs.next_out = reinterpret_cast<Bytef*>(output.data());
    zs.avail_out = uInt(output.size());

    const int rc = deflate(&zs, Z_FINISH);
    if (rc != Z_STREAM_END) {
        error = QStringLiteral("Failed to compress share bundle.");
        return false;
    }
    output.resize(qsizetype(zs.total_out));
    return true;
}

bool zlibInflateBounded(const char* data, qsizetype size, qsizetype maxOut, QByteArray& output, QString& error) {
    if (size <= 0) {
        error = QStringLiteral("Share bundle is truncated.");
        return false;
    }
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) {
        error = QStringLiteral("Failed to initialize share decompressor.");
        return false;
    }
    struct Guard {
        z_stream* s;
        ~Guard() { inflateEnd(s); }
    } guard{&zs};

    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data));
    zs.avail_in = uInt(size);

    output.clear();
    QByteArray chunk(64 * 1024, Qt::Uninitialized);
    for (;;) {
        zs.next_out = reinterpret_cast<Bytef*>(chunk.data());
        zs.avail_out = uInt(chunk.size());
        const int rc = inflate(&zs, Z_NO_FLUSH);
        const qsizetype produced = qsizetype(chunk.size()) - qsizetype(zs.avail_out);
        if (produced > 0) {
            if (produced > maxOut - output.size()) {
                error = QStringLiteral("Share bundle exceeds maximum uncompressed size.");
                return false;
            }
            output.append(chunk.constData(), produced);
        }
        if (rc == Z_STREAM_END) {
            if (zs.avail_in != 0) {
                error = QStringLiteral("Share bundle contains trailing data.");
                return false;
            }
            return true;
        }
        if (rc != Z_OK) {
            error = QStringLiteral("Share bundle compression stream is corrupted.");
            return false;
        }
        if (produced == 0 && zs.avail_in == 0) {
            error = QStringLiteral("Share bundle is truncated.");
            return false;
        }
    }
}

}  // namespace

bool isAllowedShareMime(const QString& mime) {
    return mime == QLatin1String("image/png")
        || mime == QLatin1String("image/jpeg")
        || mime == QLatin1String("image/webp")
        || mime == QLatin1String("image/bmp")
        || mime == QLatin1String("image/gif")
        || mime == QLatin1String("image/svg+xml")
        || mime == QLatin1String("application/pdf");
}

bool verifyAssetBytes(const QByteArray& data, const AssetHash& expectedHash, const QString& mime, qint64 maxBytes) {
    if (expectedHash.size() != 32 || maxBytes < 0) return false;
    if (data.isEmpty() || data.size() > maxBytes) return false;
    if (!isAllowedShareMime(mime)) return false;
    if (!hasMagicBytes(data, mime)) return false;
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256) == expectedHash;
}

Result<QByteArray> encodeShareBundle(const BoardSnapshot& snapshot, const AssetMap& assets) {
    if (snapshot.title.size() > MaxShareTitleChars) {
        return {std::nullopt, QStringLiteral("Board title exceeds maximum length of %1 characters.").arg(MaxShareTitleChars)};
    }
    if (snapshot.pens.isEmpty() || snapshot.pens.size() > MaxPens) {
        return {std::nullopt, QStringLiteral("Board pens count must be between 1 and %1.").arg(MaxPens)};
    }
    if (!std::isfinite(snapshot.view.center.x()) || !std::isfinite(snapshot.view.center.y())
        || std::abs(snapshot.view.center.x()) > MaxCoord || std::abs(snapshot.view.center.y()) > MaxCoord
        || !std::isfinite(snapshot.view.zoom) || snapshot.view.zoom < MinZoom || snapshot.view.zoom > MaxZoom) {
        return {std::nullopt, QStringLiteral("Board viewport is out of range.")};
    }
    if (snapshot.objects.size() > MaxShareObjects) {
        return {std::nullopt, QStringLiteral("Board has too many objects to share.")};
    }
    if (assets.size() > MaxShareAssets) {
        return {std::nullopt, QStringLiteral("Board has too many assets to share.")};
    }

    QCborArray encodedObjects;
    for (const auto& obj : snapshot.objects) {
        if (!obj) return {std::nullopt, QStringLiteral("Board contains a null object.")};
        encodedObjects.append(encodeObject(*obj));
    }

    QVector<AssetHash> sortedHashes = assets.keys();
    std::sort(sortedHashes.begin(), sortedHashes.end());
    QCborArray assetArray;
    for (const auto& hash : sortedHashes) {
        const auto& pair = assets.value(hash);
        if (!verifyAssetBytes(pair.first, hash, pair.second)) {
            return {std::nullopt, QStringLiteral("Board contains an invalid or corrupted asset.")};
        }
        assetArray.append(QCborMap{
            {AHash, hash},
            {AMime, pair.second},
            {ASize, qint64(pair.first.size())},
        });
    }

    const QCborMap viewMap{
        {VX, snapshot.view.center.x()},
        {VY, snapshot.view.center.y()},
        {VZoom, snapshot.view.zoom},
    };

    const QCborMap root{
        {BFormatVersion, int(ShareFormatVersion)},
        {BTitle, snapshot.title},
        {BStyle, encodeStyle(snapshot.style)},
        {BPens, encodePens(snapshot.pens)},
        {BView, viewMap},
        {BObjects, encodedObjects},
        {BAssets, assetArray},
    };

    const QByteArray cbor = QCborValue(root).toCbor();
    if (cbor.size() > MaxShareUncompressedBytes) {
        return {std::nullopt, QStringLiteral("Share bundle exceeds maximum uncompressed size.")};
    }

    QByteArray compressed;
    QString err;
    if (!zlibCompress(cbor, compressed, err)) {
        return {std::nullopt, err};
    }

    QByteArray out;
    out.reserve(HeaderSize + compressed.size());
    out.append(ShareMagic, ShareMagicSize);
    out.append(char(ShareFormatVersion));
    out.append(compressed);
    return {out, {}};
}

Result<ShareBundle> decodeShareBundle(const QByteArray& bytes) {
    if (bytes.size() <= HeaderSize) {
        return {std::nullopt, QStringLiteral("Share bundle is truncated.")};
    }
    if (std::memcmp(bytes.constData(), ShareMagic, ShareMagicSize) != 0) {
        return {std::nullopt, QStringLiteral("Invalid share bundle header.")};
    }
    if (static_cast<quint8>(bytes[ShareMagicSize]) != ShareFormatVersion) {
        return {std::nullopt, QStringLiteral("Unsupported share bundle version.")};
    }

    QByteArray uncompressed;
    QString inflateErr;
    if (!zlibInflateBounded(bytes.constData() + HeaderSize, bytes.size() - HeaderSize,
                            MaxShareUncompressedBytes, uncompressed, inflateErr)) {
        return {std::nullopt, inflateErr};
    }

    try {
        QCborParserError parseError;
        const QCborValue rootVal = QCborValue::fromCbor(uncompressed, &parseError);
        if (parseError.error != QCborError::NoError || !rootVal.isMap()
            || parseError.offset != uncompressed.size()) {
            throw Bad{"invalid CBOR"};
        }
        const QCborMap root = rootVal.toMap();

        if (intRange(root.value(BFormatVersion), ShareFormatVersion, ShareFormatVersion, "formatVersion") != ShareFormatVersion) {
            throw Bad{"unsupported formatVersion"};
        }

        const QCborValue titleVal = root.value(BTitle);
        if (!titleVal.isString()) throw Bad{"title"};
        const QString title = titleVal.toString();
        if (title.size() > MaxShareTitleChars) throw Bad{"title too long"};

        const QCborValue styleVal = root.value(BStyle);
        if (!styleVal.isByteArray()) throw Bad{"style"};
        const auto style = decodeStyle(styleVal.toByteArray());
        if (!style) return {std::nullopt, style.error};

        const QCborValue pensVal = root.value(BPens);
        if (!pensVal.isByteArray()) throw Bad{"pens"};
        const auto pens = decodePens(pensVal.toByteArray());
        if (!pens) return {std::nullopt, pens.error};

        const QCborValue viewVal = root.value(BView);
        if (!viewVal.isMap()) throw Bad{"view"};
        const QCborMap viewMap = viewVal.toMap();
        const Viewport view{
            {finiteNum(viewMap.value(VX), -MaxCoord, MaxCoord, "view x"),
             finiteNum(viewMap.value(VY), -MaxCoord, MaxCoord, "view y")},
            finiteNum(viewMap.value(VZoom), MinZoom, MaxZoom, "view zoom")
        };

        const QCborValue objsVal = root.value(BObjects);
        if (!objsVal.isArray()) throw Bad{"objects"};
        const QCborArray objsArr = objsVal.toArray();
        if (objsArr.size() > MaxShareObjects) throw Bad{"too many objects"};
        QVector<ObjectPtr> objects;
        objects.reserve(objsArr.size());
        for (const QCborValue& item : objsArr) {
            if (!item.isByteArray()) throw Bad{"object entry"};
            const auto decoded = decodeObject(item.toByteArray());
            if (!decoded) return {std::nullopt, decoded.error};
            objects.append(*decoded.value);
        }

        const QCborValue assetsVal = root.value(BAssets);
        if (!assetsVal.isArray()) throw Bad{"assets"};
        const QCborArray assetsArr = assetsVal.toArray();
        if (assetsArr.size() > MaxShareAssets) throw Bad{"too many assets"};
        QVector<ShareAssetMeta> assets;
        assets.reserve(assetsArr.size());
        QSet<AssetHash> seen;
        for (const QCborValue& item : assetsArr) {
            if (!item.isMap()) throw Bad{"asset entry"};
            const QCborMap m = item.toMap();
            const QCborValue hashVal = m.value(AHash);
            if (!hashVal.isByteArray() || hashVal.toByteArray().size() != 32) throw Bad{"asset hash"};
            const AssetHash hash = hashVal.toByteArray();
            if (seen.contains(hash)) throw Bad{"duplicate asset hash"};
            seen.insert(hash);
            const QCborValue mimeVal = m.value(AMime);
            if (!mimeVal.isString()) throw Bad{"asset mime"};
            const QString mime = mimeVal.toString();
            if (!isAllowedShareMime(mime)) throw Bad{"disallowed asset mime"};
            const qint64 assetSize = intRange(m.value(ASize), 1, MaxShareAssetBytes, "asset size");
            assets.append(ShareAssetMeta{hash, mime, assetSize});
        }

        ShareBundle bundle;
        bundle.snapshot.title = title;
        bundle.snapshot.style = *style.value;
        bundle.snapshot.pens = *pens.value;
        bundle.snapshot.view = view;
        bundle.snapshot.objects = std::move(objects);
        bundle.assets = std::move(assets);
        return {std::move(bundle), {}};
    } catch (const Bad& b) {
        return {std::nullopt, QStringLiteral("Damaged share bundle: %1").arg(QLatin1String(b.what))};
    }
}

QByteArray objectContentHash(const Object& o) {
    Object canonical = o;
    canonical.created = 0;
    canonical.modified = 0;
    canonical.revision = 0;
    return QCryptographicHash::hash(encodeObject(canonical), QCryptographicHash::Sha256);
}

QByteArray boardContentHash(const QString& title, const BoardStyle& style, const QByteArray& objectsXor) {
    static constexpr char nul = '\0';
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(QByteArrayLiteral("WBHASH1"));
    h.addData(title.trimmed().toUtf8());
    h.addData(QByteArrayView(&nul, 1));
    h.addData(encodeStyle(style));
    h.addData(objectsXor);
    return h.result();
}

QByteArray shareContentHash(const BoardSnapshot& snap) {
    QByteArray objectsXor(32, '\0');
    for (const auto& obj : snap.objects) {
        if (!obj) continue;
        const QByteArray oh = objectContentHash(*obj);
        for (qsizetype i = 0; i < 32 && i < oh.size(); ++i) {
            objectsXor[i] = char(objectsXor[i] ^ oh[i]);
        }
    }
    return boardContentHash(snap.title, snap.style, objectsXor);
}

}  // namespace wb
