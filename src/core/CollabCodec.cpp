#include "CollabCodec.h"
#include "ShareCodec.h"
#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QtEndian>
#include <cmath>
#include <cstdint>
#include <type_traits>

namespace wb {
namespace {

constexpr double MaxLiveCoord = 1e9;
constexpr qsizetype MaxWelcomeObjects = 200'000;
constexpr qsizetype MaxWelcomeOps = 10'000;
constexpr qsizetype MaxWelcomePeers = 500;
constexpr qsizetype MaxWelcomeLocks = 10'000;

struct Bad {
    const char* what;
};

QString strField(const QCborMap& m, const char* key, qsizetype maxLen, bool allowEmpty = false) {
    const QCborValue v = m.value(QLatin1String(key));
    if (!v.isString()) throw Bad{key};
    const QString s = v.toString();
    if ((!allowEmpty && s.isEmpty()) || s.size() > maxLen) throw Bad{key};
    return s;
}

bool boolField(const QCborMap& m, const char* key) {
    const QCborValue v = m.value(QLatin1String(key));
    if (!v.isBool()) throw Bad{key};
    return v.toBool();
}

qint64 intField(const QCborMap& m, const char* key, qint64 lo, qint64 hi) {
    const QCborValue v = m.value(QLatin1String(key));
    if (!v.isInteger()) throw Bad{key};
    const qint64 n = v.toInteger();
    if (n < lo || n > hi) throw Bad{key};
    return n;
}

double finiteField(const QCborMap& m, const char* key, double lo, double hi) {
    const QCborValue v = m.value(QLatin1String(key));
    const double d = v.isInteger() ? double(v.toInteger()) : v.isDouble() ? v.toDouble() : NAN;
    if (!std::isfinite(d) || d < lo || d > hi) throw Bad{key};
    return d;
}

QByteArray bytesField(const QCborMap& m, const char* key, qsizetype maxLen, bool allowEmpty = true) {
    const QCborValue v = m.value(QLatin1String(key));
    if (!v.isByteArray()) throw Bad{key};
    const QByteArray b = v.toByteArray();
    if ((!allowEmpty && b.isEmpty()) || b.size() > maxLen) throw Bad{key};
    return b;
}

ObjectId uuidFromString(const QString& s, const char* what) {
    const QUuid u = QUuid::fromString(s);
    if (u.isNull()) throw Bad{what};
    return u;
}

QString uuidToWire(ObjectId id) {
    return id.toString(QUuid::WithoutBraces);
}

AssetHash hexToAssetHash(const QString& hex) {
    if (hex.size() != 64) throw Bad{"asset.hash"};
    for (QChar ch : hex) {
        const ushort u = ch.unicode();
        const bool ok = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f');
        if (!ok) throw Bad{"asset.hash"};
    }
    const QByteArray raw = QByteArray::fromHex(hex.toLatin1());
    if (raw.size() != 32) throw Bad{"asset.hash"};
    return raw;
}

QCborArray encodeAssetMetaList(const QVector<ShareAssetMeta>& list) {
    QCborArray arr;
    for (const auto& a : list) {
        QCborMap item;
        item.insert(QStringLiteral("hash"), QString::fromLatin1(a.hash.toHex()));
        item.insert(QStringLiteral("mime"), a.mime);
        item.insert(QStringLiteral("size"), a.size);
        arr.append(item);
    }
    return arr;
}

QVector<ShareAssetMeta> decodeAssetMetaList(const QCborValue& v, qsizetype maxCount) {
    if (!v.isArray()) throw Bad{"assets"};
    const QCborArray arr = v.toArray();
    if (arr.size() > maxCount) throw Bad{"assets"};
    QVector<ShareAssetMeta> out;
    out.reserve(arr.size());
    for (const QCborValue& entry : arr) {
        if (!entry.isMap()) throw Bad{"asset"};
        const QCborMap m = entry.toMap();
        ShareAssetMeta meta;
        meta.hash = hexToAssetHash(strField(m, "hash", 64));
        meta.mime = strField(m, "mime", 128);
        if (!isAllowedShareMime(meta.mime)) throw Bad{"asset.mime"};
        meta.size = intField(m, "size", 1, MaxShareAssetBytes);
        out.append(std::move(meta));
    }
    return out;
}

QCborArray encodeChangesList(const QVector<LiveChangeBlob>& changes) {
    QCborArray arr;
    for (const auto& ch : changes) {
        QCborMap item;
        item.insert(QStringLiteral("id"), uuidToWire(ch.id));
        if (ch.cbor.has_value()) {
            item.insert(QStringLiteral("cbor"), *ch.cbor);
        } else {
            item.insert(QStringLiteral("cbor"), QCborValue(QCborValue::Null));
        }
        arr.append(item);
    }
    return arr;
}

QVector<LiveChangeBlob> decodeChangesList(const QCborValue& v) {
    if (!v.isArray()) throw Bad{"changes"};
    const QCborArray arr = v.toArray();
    if (arr.size() > MaxLiveChangesPerOp) throw Bad{"changes"};
    QVector<LiveChangeBlob> out;
    out.reserve(arr.size());
    for (const QCborValue& entry : arr) {
        if (!entry.isMap()) throw Bad{"change"};
        const QCborMap m = entry.toMap();
        LiveChangeBlob ch;
        ch.id = uuidFromString(strField(m, "id", 64), "change.id");
        const QCborValue cv = m.value(QLatin1String("cbor"));
        if (cv.isNull() || cv.isUndefined()) {
            ch.cbor = std::nullopt;
        } else if (cv.isByteArray()) {
            const QByteArray b = cv.toByteArray();
            if (b.isEmpty() || b.size() > MaxLiveObjectCborBytes) throw Bad{"change.cbor"};
            ch.cbor = b;
        } else {
            throw Bad{"change.cbor"};
        }
        out.append(std::move(ch));
    }
    return out;
}

QString accessToWire(LiveAccess a) {
    switch (a) {
        case LiveAccess::Edit: return QStringLiteral("edit");
        case LiveAccess::View: return QStringLiteral("view");
        case LiveAccess::Room: break;
    }
    return QStringLiteral("room");
}
LiveAccess accessFromWire(const QString& s) {
    if (s == QLatin1String("edit")) return LiveAccess::Edit;
    if (s == QLatin1String("view")) return LiveAccess::View;
    if (s == QLatin1String("room")) return LiveAccess::Room;
    throw Bad{"access"};
}

QCborMap encodePeerMap(const LivePeer& p) {
    QCborMap m;
    m.insert(QStringLiteral("userId"), p.userId);
    m.insert(QStringLiteral("displayName"), p.displayName);
    m.insert(QStringLiteral("avatarUrl"), p.avatarUrl.toString());
    m.insert(QStringLiteral("color"), qint64(quint32(p.color)));
    m.insert(QStringLiteral("isHost"), p.isHost);
    if (p.access != LiveAccess::Room) m.insert(QStringLiteral("access"), accessToWire(p.access));
    return m;
}

LivePeer decodePeerMap(const QCborValue& v) {
    if (!v.isMap()) throw Bad{"peer"};
    const QCborMap m = v.toMap();
    LivePeer p;
    p.userId = strField(m, "userId", 128);
    p.displayName = strField(m, "displayName", 128, true);
    p.avatarUrl = QUrl(strField(m, "avatarUrl", 2048, true));
    p.color = QRgb(quint32(intField(m, "color", 0, 0xffffffffLL))) | 0xff000000u;
    p.isHost = boolField(m, "isHost");
    if (m.contains(QLatin1String("access"))) p.access = accessFromWire(strField(m, "access", 16));
    return p;
}

QCborMap encodeLockMap(const LiveLockState& l, bool includeGranted) {
    QCborMap m;
    m.insert(QStringLiteral("objectId"), uuidToWire(l.objectId));
    m.insert(QStringLiteral("ownerUserId"), l.ownerUserId);
    m.insert(QStringLiteral("ownerName"), l.ownerName);
    if (includeGranted) m.insert(QStringLiteral("granted"), l.granted);
    m.insert(QStringLiteral("expiresAt"), l.expiresAt);
    return m;
}

LiveLockState decodeLockMap(const QCborValue& v, bool requireGranted) {
    if (!v.isMap()) throw Bad{"lock"};
    const QCborMap m = v.toMap();
    LiveLockState l;
    l.objectId = uuidFromString(strField(m, "objectId", 64), "lock.objectId");
    l.ownerUserId = strField(m, "ownerUserId", 128, true);
    l.ownerName = strField(m, "ownerName", 128, true);
    l.granted = requireGranted ? boolField(m, "granted") : !l.ownerUserId.isEmpty();
    l.expiresAt = intField(m, "expiresAt", 0, INT64_MAX);
    return l;
}

LiveOp decodeOpMap(const QCborMap& m) {
    LiveOp op;
    op.seq = intField(m, "seq", 0, INT64_MAX);
    op.userId = strField(m, "userId", 128);
    op.changes = decodeChangesList(m.value(QLatin1String("changes")));
    if (m.contains(QLatin1String("style")) && !m.value(QLatin1String("style")).isUndefined()) {
        op.styleCbor = bytesField(m, "style", MaxLiveStyleBytes, false);
    }
    if (m.contains(QLatin1String("title")) && !m.value(QLatin1String("title")).isUndefined()) {
        op.title = strField(m, "title", MaxLiveTitleChars);
    }
    if (m.contains(QLatin1String("addedAssets")) && !m.value(QLatin1String("addedAssets")).isUndefined()) {
        op.addedAssets = decodeAssetMetaList(m.value(QLatin1String("addedAssets")), MaxLiveAssetsPerOp);
    }
    return op;
}

QCborMap encodeOpFields(const LiveOp& op) {
    QCborMap m;
    m.insert(QStringLiteral("seq"), op.seq);
    m.insert(QStringLiteral("userId"), op.userId);
    m.insert(QStringLiteral("changes"), encodeChangesList(op.changes));
    if (op.styleCbor.has_value()) m.insert(QStringLiteral("style"), *op.styleCbor);
    if (op.title.has_value()) m.insert(QStringLiteral("title"), *op.title);
    if (!op.addedAssets.isEmpty()) m.insert(QStringLiteral("addedAssets"), encodeAssetMetaList(op.addedAssets));
    return m;
}

QCborMap encodeLiveInkFields(const LiveInkChunk& c) {
    QCborMap m;
    if (c.done) {
        m.insert(QStringLiteral("done"), true);
        return m;
    }
    if (c.reset) m.insert(QStringLiteral("reset"), true);
    if (c.from >= 0) m.insert(QStringLiteral("from"), c.from);
    // In every chunk, for those who join during the stroke.
    m.insert(QStringLiteral("origin"), QCborArray{c.origin.x(), c.origin.y()});
    m.insert(QStringLiteral("texture"), int(c.texture));
    m.insert(QStringLiteral("color"), qint64(quint32(c.color)));
    m.insert(QStringLiteral("thickness"), double(c.thickness));
    QByteArray pts(c.points.size() * 12, Qt::Uninitialized);
    char* dst = pts.data();
    for (const InkPoint& p : c.points) {
        qToLittleEndian<float>(p.x, dst);
        qToLittleEndian<float>(p.y, dst + 4);
        qToLittleEndian<float>(p.pressure, dst + 8);
        dst += 12;
    }
    m.insert(QStringLiteral("points"), pts);
    if (c.stablePoints > 0) {
        m.insert(QStringLiteral("stablePoints"), c.stablePoints);
    }
    return m;
}

LiveInkChunk decodeLiveInkFields(const QCborMap& m) {
    LiveInkChunk c;
    c.userId = strField(m, "userId", 128);
    if (m.value(QLatin1String("done")).isBool() && m.value(QLatin1String("done")).toBool()) {
        c.done = true;
        return c;
    }
    const QByteArray pts = bytesField(m, "points", MaxLiveInkBytes, false);
    if (pts.size() % 12 != 0) throw Bad{"points"};
    const qsizetype count = pts.size() / 12;
    c.points.reserve(count);
    const char* src = pts.constData();
    for (qsizetype i = 0; i < count; ++i) {
        const float x = qFromLittleEndian<float>(src);
        const float y = qFromLittleEndian<float>(src + 4);
        const float pressure = qFromLittleEndian<float>(src + 8);
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(pressure)
            || std::abs(double(x)) > MaxLiveCoord || std::abs(double(y)) > MaxLiveCoord) {
            throw Bad{"points"};
        }
        c.points.append(InkPoint{x, y, pressure});
        src += 12;
    }
    if (m.contains(QLatin1String("reset")) && !m.value(QLatin1String("reset")).isUndefined()) {
        c.reset = boolField(m, "reset");
    }
    if (m.contains(QLatin1String("from")) && !m.value(QLatin1String("from")).isUndefined()) {
        c.from = int(intField(m, "from", 0, INT32_MAX));
    }
    if (m.contains(QLatin1String("origin")) && !m.value(QLatin1String("origin")).isUndefined()) {
        const QCborValue ov = m.value(QLatin1String("origin"));
        if (!ov.isArray()) throw Bad{"origin"};
        const QCborArray oa = ov.toArray();
        if (oa.size() != 2) throw Bad{"origin"};
        const auto readCoord = [](const QCborValue& v) {
            const double d = v.isInteger() ? double(v.toInteger()) : v.isDouble() ? v.toDouble() : NAN;
            if (!std::isfinite(d) || std::abs(d) > MaxLiveCoord) throw Bad{"origin"};
            return d;
        };
        c.origin = QPointF(readCoord(oa[0]), readCoord(oa[1]));
    }
    if (m.contains(QLatin1String("texture")) && !m.value(QLatin1String("texture")).isUndefined()) {
        c.texture = Texture(intField(m, "texture", 0, 3));
    }
    if (m.contains(QLatin1String("color")) && !m.value(QLatin1String("color")).isUndefined()) {
        c.color = QRgb(quint32(intField(m, "color", 0, 0xffffffffLL))) | 0xff000000u;
    }
    if (m.contains(QLatin1String("thickness")) && !m.value(QLatin1String("thickness")).isUndefined()) {
        c.thickness = float(finiteField(m, "thickness", 0.1, 500.0));
    }
    if (m.contains(QLatin1String("stablePoints")) && !m.value(QLatin1String("stablePoints")).isUndefined()) {
        c.stablePoints = int(intField(m, "stablePoints", 0, INT32_MAX));
    }
    return c;
}

QCborMap encodeLivePreviewFields(const LivePreviewUpdate& p) {
    QCborMap m;
    if (p.kind == LivePreviewKind::Clear) {
        m.insert(QStringLiteral("kind"), QStringLiteral("clear"));
        return m;
    }
    if (p.kind == LivePreviewKind::Objects) {
        m.insert(QStringLiteral("kind"), QStringLiteral("objects"));
        QCborArray arr;
        for (const auto& b : p.objectCbors) arr.append(b);
        m.insert(QStringLiteral("objects"), arr);
        return m;
    }
    m.insert(QStringLiteral("kind"), QStringLiteral("lift"));
    QCborArray ids;
    for (const auto& id : p.ids) ids.append(uuidToWire(id));
    m.insert(QStringLiteral("ids"), ids);
    const QTransform& t = p.transform;
    m.insert(QStringLiteral("matrix"), QCborArray{t.m11(), t.m12(), t.m21(), t.m22(), t.dx(), t.dy()});
    return m;
}

LivePreviewUpdate decodeLivePreviewFields(const QCborMap& m) {
    LivePreviewUpdate p;
    p.userId = strField(m, "userId", 128);
    const QString kind = strField(m, "kind", 16);
    if (kind == QLatin1String("clear")) {
        p.kind = LivePreviewKind::Clear;
        return p;
    }
    if (kind == QLatin1String("objects")) {
        p.kind = LivePreviewKind::Objects;
        const QCborValue ov = m.value(QLatin1String("objects"));
        if (!ov.isArray()) throw Bad{"objects"};
        const QCborArray arr = ov.toArray();
        if (arr.isEmpty() || arr.size() > MaxLivePreviewObjects) throw Bad{"objects"};
        qsizetype total = 0;
        p.objectCbors.reserve(arr.size());
        for (const QCborValue& item : arr) {
            if (!item.isByteArray()) throw Bad{"objects[]"};
            const QByteArray b = item.toByteArray();
            if (b.isEmpty() || b.size() > MaxLiveObjectCborBytes) throw Bad{"objects[]"};
            total += b.size();
            if (total > MaxLivePreviewTotalBytes) throw Bad{"objects"};
            p.objectCbors.append(b);
        }
        return p;
    }
    if (kind == QLatin1String("lift")) {
        p.kind = LivePreviewKind::Lift;
        const QCborValue iv = m.value(QLatin1String("ids"));
        if (!iv.isArray()) throw Bad{"ids"};
        const QCborArray arr = iv.toArray();
        if (arr.isEmpty() || arr.size() > MaxLivePreviewIds) throw Bad{"ids"};
        p.ids.reserve(arr.size());
        for (const QCborValue& item : arr) {
            if (!item.isString()) throw Bad{"ids[]"};
            p.ids.append(uuidFromString(item.toString(), "ids[]"));
        }
        const QCborValue mv = m.value(QLatin1String("matrix"));
        if (!mv.isArray()) throw Bad{"matrix"};
        const QCborArray ma = mv.toArray();
        if (ma.size() != 6) throw Bad{"matrix"};
        double vals[6];
        for (int i = 0; i < 6; ++i) {
            const double d = ma[i].isInteger() ? double(ma[i].toInteger())
                           : ma[i].isDouble() ? ma[i].toDouble() : NAN;
            if (!std::isfinite(d) || std::abs(d) > MaxLiveCoord) throw Bad{"matrix"};
            vals[i] = d;
        }
        p.transform = QTransform(vals[0], vals[1], vals[2], vals[3], vals[4], vals[5]);
        return p;
    }
    throw Bad{"kind"};
}

}  // namespace

QByteArray encodeLiveHello(const QString& clientVersion,
                           std::optional<qint64> sinceSeq,
                           const QString& deviceName) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("hello"));
    m.insert(QStringLiteral("clientVersion"), clientVersion);
    if (sinceSeq.has_value()) m.insert(QStringLiteral("sinceSeq"), *sinceSeq);
    if (!deviceName.isEmpty()) m.insert(QStringLiteral("deviceName"), deviceName);
    return QCborValue(m).toCbor();
}

QByteArray encodeLiveOp(const LiveOp& op) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("op"));
    m.insert(QStringLiteral("clientOpId"), op.clientOpId);
    m.insert(QStringLiteral("changes"), encodeChangesList(op.changes));
    if (op.styleCbor.has_value()) m.insert(QStringLiteral("style"), *op.styleCbor);
    if (op.title.has_value()) m.insert(QStringLiteral("title"), *op.title);
    if (!op.addedAssets.isEmpty()) m.insert(QStringLiteral("addedAssets"), encodeAssetMetaList(op.addedAssets));
    return QCborValue(m).toCbor();
}

QByteArray encodeCursorPath(const QVector<QPointF>& path) {
    const qsizetype n = std::min(path.size(), MaxLiveCursorPathPoints);
    QByteArray out(n * 16, Qt::Uninitialized);
    char* dst = out.data();
    for (qsizetype i = 0; i < n; ++i) {
        qToLittleEndian<double>(path[i].x(), dst);
        qToLittleEndian<double>(path[i].y(), dst + 8);
        dst += 16;
    }
    return out;
}

QVector<QPointF> decodeCursorPath(const QByteArray& bytes) {
    if (bytes.isEmpty() || bytes.size() % 16 != 0 || bytes.size() > MaxLiveCursorPathBytes) {
        throw Bad{"path"};
    }
    const qsizetype count = bytes.size() / 16;
    QVector<QPointF> out;
    out.reserve(count);
    const char* src = bytes.constData();
    for (qsizetype i = 0; i < count; ++i) {
        const double x = qFromLittleEndian<double>(src);
        const double y = qFromLittleEndian<double>(src + 8);
        if (!std::isfinite(x) || !std::isfinite(y)
            || std::abs(x) > MaxLiveCoord || std::abs(y) > MaxLiveCoord) {
            throw Bad{"path"};
        }
        out.append(QPointF(x, y));
        src += 16;
    }
    return out;
}

QByteArray encodeLiveCursor(QPointF boardPos, ToolId tool, const QVector<QPointF>& path) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("cursor"));
    m.insert(QStringLiteral("x"), boardPos.x());
    m.insert(QStringLiteral("y"), boardPos.y());
    m.insert(QStringLiteral("tool"), int(tool));
    if (path.size() >= 2) {
        m.insert(QStringLiteral("path"), encodeCursorPath(path));
    }
    return QCborValue(m).toCbor();
}

QByteArray encodeLiveInk(const LiveInkChunk& chunk) {
    QCborMap m = encodeLiveInkFields(chunk);
    m.insert(QStringLiteral("t"), QStringLiteral("live_ink"));
    return QCborValue(m).toCbor();
}

QByteArray encodeLivePreview(const LivePreviewUpdate& preview) {
    QCborMap m = encodeLivePreviewFields(preview);
    m.insert(QStringLiteral("t"), QStringLiteral("live_preview"));
    return QCborValue(m).toCbor();
}

QByteArray encodeLiveLockAcquire(ObjectId id) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("lock_acquire"));
    m.insert(QStringLiteral("objectId"), uuidToWire(id));
    return QCborValue(m).toCbor();
}

QByteArray encodeLiveLockRelease(ObjectId id) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("lock_release"));
    m.insert(QStringLiteral("objectId"), uuidToWire(id));
    return QCborValue(m).toCbor();
}

QByteArray encodeLiveHostControl(LiveHostAction action,
                                 std::optional<bool> value,
                                 const QString& userId) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("host_control"));
    switch (action) {
        case LiveHostAction::SetReadOnly:
            m.insert(QStringLiteral("action"), QStringLiteral("set_read_only"));
            m.insert(QStringLiteral("value"), value.value_or(true));
            break;
        case LiveHostAction::SetLocked:
            m.insert(QStringLiteral("action"), QStringLiteral("set_locked"));
            m.insert(QStringLiteral("value"), value.value_or(false));
            break;
        case LiveHostAction::KickUser:
            m.insert(QStringLiteral("action"), QStringLiteral("kick_user"));
            m.insert(QStringLiteral("userId"), userId);
            break;
        case LiveHostAction::BanUser:
            m.insert(QStringLiteral("action"), QStringLiteral("ban_user"));
            m.insert(QStringLiteral("userId"), userId);
            break;
        case LiveHostAction::UnbanUser:
            m.insert(QStringLiteral("action"), QStringLiteral("unban_user"));
            m.insert(QStringLiteral("userId"), userId);
            break;
        case LiveHostAction::SetUserReadOnly:
            m.insert(QStringLiteral("action"), QStringLiteral("set_user_read_only"));
            m.insert(QStringLiteral("userId"), userId);
            m.insert(QStringLiteral("value"), value.value_or(true));
            break;
        case LiveHostAction::EndRoom:
            m.insert(QStringLiteral("action"), QStringLiteral("end_room"));
            break;
    }
    return QCborValue(m).toCbor();
}

QByteArray encodeLivePing(qint64 ts) {
    QCborMap m;
    m.insert(QStringLiteral("t"), QStringLiteral("ping"));
    m.insert(QStringLiteral("ts"), ts);
    return QCborValue(m).toCbor();
}

QByteArray encodeLiveServerMessage(const LiveServerMsg& msg) {
    return std::visit([](const auto& v) -> QByteArray {
        using T = std::decay_t<decltype(v)>;
        QCborMap m;
        if constexpr (std::is_same_v<T, LiveWelcomeMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("welcome"));
            m.insert(QStringLiteral("code"), v.code);
            m.insert(QStringLiteral("sessionId"), v.sessionId);
            m.insert(QStringLiteral("userId"), v.userId);
            m.insert(QStringLiteral("hostUserId"), v.hostUserId);
            m.insert(QStringLiteral("color"), qint64(quint32(v.color)));
            m.insert(QStringLiteral("seq"), v.seq);
            m.insert(QStringLiteral("title"), v.title);
            m.insert(QStringLiteral("style"), v.styleCbor);
            m.insert(QStringLiteral("readOnly"), v.readOnly);
            m.insert(QStringLiteral("locked"), v.locked);
            QCborArray peers;
            for (const auto& p : v.peers) peers.append(encodePeerMap(p));
            m.insert(QStringLiteral("peers"), peers);
            QCborArray locks;
            for (const auto& l : v.locks) locks.append(encodeLockMap(l, false));
            m.insert(QStringLiteral("locks"), locks);
            m.insert(QStringLiteral("assets"), encodeAssetMetaList(v.assets));
            m.insert(QStringLiteral("catchUp"), v.catchUp);
            if (v.catchUp) {
                QCborArray ops;
                for (const auto& op : v.ops) ops.append(encodeOpFields(op));
                m.insert(QStringLiteral("ops"), ops);
            } else {
                QCborArray objs;
                for (const auto& o : v.objects) {
                    QCborMap om;
                    om.insert(QStringLiteral("id"), uuidToWire(o.id));
                    om.insert(QStringLiteral("cbor"), o.cbor);
                    objs.append(om);
                }
                m.insert(QStringLiteral("objects"), objs);
            }
        } else if constexpr (std::is_same_v<T, LiveAckMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("ack"));
            m.insert(QStringLiteral("clientOpId"), v.clientOpId);
            m.insert(QStringLiteral("seq"), v.seq);
        } else if constexpr (std::is_same_v<T, LiveOpMsg>) {
            m = encodeOpFields(v.op);
            m.insert(QStringLiteral("t"), QStringLiteral("op"));
        } else if constexpr (std::is_same_v<T, LiveCursorMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("cursor"));
            m.insert(QStringLiteral("userId"), v.cursor.userId);
            m.insert(QStringLiteral("x"), v.cursor.boardPos.x());
            m.insert(QStringLiteral("y"), v.cursor.boardPos.y());
            m.insert(QStringLiteral("tool"), int(v.cursor.tool));
            if (v.cursor.path.size() >= 2) {
                m.insert(QStringLiteral("path"), encodeCursorPath(v.cursor.path));
            }
        } else if constexpr (std::is_same_v<T, LiveInkMsg>) {
            m = encodeLiveInkFields(v.chunk);
            m.insert(QStringLiteral("t"), QStringLiteral("live_ink"));
            m.insert(QStringLiteral("userId"), v.chunk.userId);
        } else if constexpr (std::is_same_v<T, LivePreviewMsg>) {
            m = encodeLivePreviewFields(v.preview);
            m.insert(QStringLiteral("t"), QStringLiteral("live_preview"));
            m.insert(QStringLiteral("userId"), v.preview.userId);
        } else if constexpr (std::is_same_v<T, LivePresenceMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("presence"));
            m.insert(QStringLiteral("event"), v.joined ? QStringLiteral("joined") : QStringLiteral("left"));
            m.insert(QStringLiteral("peer"), encodePeerMap(v.peer));
        } else if constexpr (std::is_same_v<T, LiveLockStateMsg>) {
            m = encodeLockMap(v.lock, true);
            m.insert(QStringLiteral("t"), QStringLiteral("lock_state"));
        } else if constexpr (std::is_same_v<T, LiveRoomSettingsMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("room_settings"));
            m.insert(QStringLiteral("readOnly"), v.readOnly);
            m.insert(QStringLiteral("locked"), v.locked);
            m.insert(QStringLiteral("title"), v.title);
        } else if constexpr (std::is_same_v<T, LiveUserAccessMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("user_access"));
            m.insert(QStringLiteral("userId"), v.userId);
            m.insert(QStringLiteral("access"), accessToWire(v.access));
        } else if constexpr (std::is_same_v<T, LiveBanListMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("ban_list"));
            QCborArray users;
            for (const auto& u : v.users) {
                QCborMap um;
                um.insert(QStringLiteral("userId"), u.userId);
                um.insert(QStringLiteral("displayName"), u.displayName);
                users.append(um);
            }
            m.insert(QStringLiteral("users"), users);
        } else if constexpr (std::is_same_v<T, LiveRoomEndedMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("room_ended"));
            m.insert(QStringLiteral("reason"), v.reason);
            m.insert(QStringLiteral("assetGraceUntil"), v.assetGraceUntil);
        } else if constexpr (std::is_same_v<T, LiveAssetReadyMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("asset_ready"));
            QCborMap am;
            am.insert(QStringLiteral("hash"), QString::fromLatin1(v.asset.hash.toHex()));
            am.insert(QStringLiteral("mime"), v.asset.mime);
            am.insert(QStringLiteral("size"), v.asset.size);
            m.insert(QStringLiteral("asset"), am);
        } else if constexpr (std::is_same_v<T, LiveErrorMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("error"));
            m.insert(QStringLiteral("code"), v.code);
            m.insert(QStringLiteral("message"), v.message);
            if (!v.clientOpId.isEmpty()) m.insert(QStringLiteral("clientOpId"), v.clientOpId);
        } else if constexpr (std::is_same_v<T, LivePongMsg>) {
            m.insert(QStringLiteral("t"), QStringLiteral("pong"));
            m.insert(QStringLiteral("ts"), v.ts);
        }
        return QCborValue(m).toCbor();
    }, msg);
}

Result<LiveServerMsg> decodeLiveServerMessage(const QByteArray& bytes, qsizetype maxBytes) {
    if (bytes.isEmpty() || bytes.size() > maxBytes) {
        return {std::nullopt, QStringLiteral("Invalid live frame size.")};
    }
    QCborParserError err{};
    const QCborValue root = QCborValue::fromCbor(bytes, &err);
    if (err.error != QCborError::NoError || !root.isMap()) {
        return {std::nullopt, QStringLiteral("Malformed CBOR live frame.")};
    }

    try {
        const QCborMap m = root.toMap();
        const QString t = strField(m, "t", 32);

        if (t == QLatin1String("welcome")) {
            LiveWelcomeMsg w;
            w.code = strField(m, "code", 32);
            w.sessionId = strField(m, "sessionId", 64);
            w.userId = strField(m, "userId", 128);
            w.hostUserId = strField(m, "hostUserId", 128);
            w.color = QRgb(quint32(intField(m, "color", 0, 0xffffffffLL))) | 0xff000000u;
            w.seq = intField(m, "seq", 0, INT64_MAX);
            w.title = strField(m, "title", MaxLiveTitleChars, true);
            w.styleCbor = bytesField(m, "style", MaxLiveStyleBytes, true);
            w.readOnly = boolField(m, "readOnly");
            w.locked = boolField(m, "locked");

            const QCborValue peersVal = m.value(QLatin1String("peers"));
            if (!peersVal.isArray()) throw Bad{"peers"};
            const QCborArray peersArr = peersVal.toArray();
            if (peersArr.size() > MaxWelcomePeers) throw Bad{"peers"};
            w.peers.reserve(peersArr.size());
            for (const QCborValue& pv : peersArr) w.peers.append(decodePeerMap(pv));

            const QCborValue locksVal = m.value(QLatin1String("locks"));
            if (!locksVal.isArray()) throw Bad{"locks"};
            const QCborArray locksArr = locksVal.toArray();
            if (locksArr.size() > MaxWelcomeLocks) throw Bad{"locks"};
            w.locks.reserve(locksArr.size());
            for (const QCborValue& lv : locksArr) w.locks.append(decodeLockMap(lv, false));

            w.assets = decodeAssetMetaList(m.value(QLatin1String("assets")), MaxShareAssets);
            w.catchUp = boolField(m, "catchUp");

            if (w.catchUp) {
                const QCborValue opsVal = m.value(QLatin1String("ops"));
                if (!opsVal.isArray()) throw Bad{"ops"};
                const QCborArray opsArr = opsVal.toArray();
                if (opsArr.size() > MaxWelcomeOps) throw Bad{"ops"};
                w.ops.reserve(opsArr.size());
                for (const QCborValue& ov : opsArr) {
                    if (!ov.isMap()) throw Bad{"op"};
                    w.ops.append(decodeOpMap(ov.toMap()));
                }
            } else {
                const QCborValue objsVal = m.value(QLatin1String("objects"));
                if (!objsVal.isArray()) throw Bad{"objects"};
                const QCborArray objsArr = objsVal.toArray();
                if (objsArr.size() > MaxWelcomeObjects) throw Bad{"objects"};
                w.objects.reserve(objsArr.size());
                for (const QCborValue& ov : objsArr) {
                    if (!ov.isMap()) throw Bad{"object"};
                    const QCborMap om = ov.toMap();
                    LiveObjectBlob blob;
                    blob.id = uuidFromString(strField(om, "id", 64), "object.id");
                    blob.cbor = bytesField(om, "cbor", MaxLiveObjectCborBytes, false);
                    w.objects.append(std::move(blob));
                }
            }
            return {LiveServerMsg{std::move(w)}, {}};
        }

        if (t == QLatin1String("ack")) {
            LiveAckMsg a;
            a.clientOpId = strField(m, "clientOpId", 64);
            a.seq = intField(m, "seq", 0, INT64_MAX);
            return {LiveServerMsg{std::move(a)}, {}};
        }

        if (t == QLatin1String("op")) {
            return {LiveServerMsg{LiveOpMsg{decodeOpMap(m)}}, {}};
        }

        if (t == QLatin1String("cursor")) {
            LiveCursorMsg c;
            c.cursor.userId = strField(m, "userId", 128);
            c.cursor.boardPos = QPointF(
                finiteField(m, "x", -MaxLiveCoord, MaxLiveCoord),
                finiteField(m, "y", -MaxLiveCoord, MaxLiveCoord));
            const qint64 tool = intField(m, "tool", 0, int(ToolId::Arrow));
            c.cursor.tool = ToolId(tool);
            if (m.contains(QLatin1String("path")) && !m.value(QLatin1String("path")).isUndefined()) {
                c.cursor.path = decodeCursorPath(bytesField(m, "path", MaxLiveCursorPathBytes, false));
            }
            return {LiveServerMsg{std::move(c)}, {}};
        }

        if (t == QLatin1String("live_ink")) {
            return {LiveServerMsg{LiveInkMsg{decodeLiveInkFields(m)}}, {}};
        }

        if (t == QLatin1String("live_preview")) {
            return {LiveServerMsg{LivePreviewMsg{decodeLivePreviewFields(m)}}, {}};
        }

        if (t == QLatin1String("presence")) {
            LivePresenceMsg p;
            const QString ev = strField(m, "event", 16);
            if (ev == QLatin1String("joined")) p.joined = true;
            else if (ev == QLatin1String("left")) p.joined = false;
            else throw Bad{"event"};
            p.peer = decodePeerMap(m.value(QLatin1String("peer")));
            return {LiveServerMsg{std::move(p)}, {}};
        }

        if (t == QLatin1String("lock_state")) {
            return {LiveServerMsg{LiveLockStateMsg{decodeLockMap(root, true)}}, {}};
        }

        if (t == QLatin1String("room_settings")) {
            LiveRoomSettingsMsg s;
            s.readOnly = boolField(m, "readOnly");
            s.locked = boolField(m, "locked");
            s.title = strField(m, "title", MaxLiveTitleChars, true);
            return {LiveServerMsg{std::move(s)}, {}};
        }

        if (t == QLatin1String("user_access"))
            return {LiveServerMsg{LiveUserAccessMsg{strField(m, "userId", 128), accessFromWire(strField(m, "access", 16))}}, {}};

        if (t == QLatin1String("ban_list")) {
            const QCborValue uv = m.value(QLatin1String("users"));
            if (!uv.isArray()) throw Bad{"users"};
            const QCborArray arr = uv.toArray();
            if (arr.size() > MaxLiveBannedUsers) throw Bad{"users"};
            LiveBanListMsg b;
            b.users.reserve(arr.size());
            for (const QCborValue& item : arr) {
                if (!item.isMap()) throw Bad{"users[]"};
                const QCborMap um = item.toMap();
                b.users.append({strField(um, "userId", 128), strField(um, "displayName", 128, true)});
            }
            return {LiveServerMsg{std::move(b)}, {}};
        }

        if (t == QLatin1String("room_ended")) {
            LiveRoomEndedMsg e;
            e.reason = strField(m, "reason", 32);
            e.assetGraceUntil = intField(m, "assetGraceUntil", 0, INT64_MAX);
            return {LiveServerMsg{std::move(e)}, {}};
        }

        if (t == QLatin1String("asset_ready")) {
            const QCborValue av = m.value(QLatin1String("asset"));
            const auto list = decodeAssetMetaList(QCborArray{av}, 1);
            if (list.isEmpty()) throw Bad{"asset"};
            return {LiveServerMsg{LiveAssetReadyMsg{list.first()}}, {}};
        }

        if (t == QLatin1String("error")) {
            LiveErrorMsg e;
            e.code = strField(m, "code", 64);
            e.message = strField(m, "message", 512, true);
            if (m.contains(QLatin1String("clientOpId")) && !m.value(QLatin1String("clientOpId")).isUndefined()) {
                e.clientOpId = strField(m, "clientOpId", 64, true);
            }
            return {LiveServerMsg{std::move(e)}, {}};
        }

        if (t == QLatin1String("pong")) {
            LivePongMsg p;
            p.ts = intField(m, "ts", 0, INT64_MAX);
            return {LiveServerMsg{p}, {}};
        }

        return {std::nullopt, QStringLiteral("Unknown live message type: %1").arg(t)};
    } catch (const Bad& b) {
        return {std::nullopt, QStringLiteral("Invalid field in live frame: %1").arg(QLatin1String(b.what))};
    }
}

LiveOp commandToLiveOp(const Command& delta,
                       const QString& clientOpId,
                       const std::optional<QString>& title,
                       const QVector<ShareAssetMeta>& addedAssets) {
    LiveOp op;
    op.clientOpId = clientOpId;
    op.changes.reserve(delta.changes.size());
    for (const Change& ch : delta.changes) {
        const ObjectId id = ch.after ? ch.after->id : ch.before ? ch.before->id : ObjectId();
        if (id.isNull()) continue;
        LiveChangeBlob blob;
        blob.id = id;
        if (ch.after) blob.cbor = encodeObject(*ch.after);
        op.changes.append(std::move(blob));
    }
    if (delta.style.has_value()) {
        op.styleCbor = encodeStyle(delta.style->second);
    }
    op.title = title;
    op.addedAssets = addedAssets;
    return op;
}

Result<Command> liveOpToCommand(const LiveOp& op) {
    Command cmd;
    cmd.changes.reserve(op.changes.size());
    for (const LiveChangeBlob& ch : op.changes) {
        if (ch.id.isNull()) {
            return {std::nullopt, QStringLiteral("Live op contains null object id.")};
        }
        if (!ch.cbor.has_value()) {
            Object stub;
            stub.id = ch.id;
            cmd.changes.append(Change{std::make_shared<const Object>(std::move(stub)), nullptr});
        } else {
            const auto decoded = decodeObject(*ch.cbor);
            if (!decoded) {
                return {std::nullopt, QStringLiteral("Failed to decode live object: %1").arg(decoded.error)};
            }
            if ((*decoded.value)->id != ch.id) {
                return {std::nullopt, QStringLiteral("Live change id mismatch.")};
            }
            cmd.changes.append(Change{nullptr, *decoded.value});
        }
    }
    if (op.styleCbor.has_value()) {
        const auto decodedStyle = decodeStyle(*op.styleCbor);
        if (!decodedStyle) {
            return {std::nullopt, QStringLiteral("Failed to decode live style: %1").arg(decodedStyle.error)};
        }
        cmd.style = std::make_pair(BoardStyle{}, *decodedStyle.value);
    }
    return {std::move(cmd), {}};
}

}  // namespace wb
