#include "BoardFactory.h"
#include "ClerkAuth.h"
#include "CloudService.h"
#include "CredentialStore.h"
#include "ExifStrip.h"
#include "LinkStore.h"
#include "Services.h"
#include "ShareCodec.h"
#include "TestMain.h"
#include "TransferManager.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <algorithm>
#include <cstring>

using namespace wb;

namespace {

// Helper to wait for an async callback with a timeout.
template <class Fn>
bool waitUntil(Fn&& pred, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!pred() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return pred();
}

// Compute IEEE CRC32 for constructing valid synthetic PNG chunks in tests.
quint32 pngCrc32(const char* data, qsizetype len) {
    quint32 crc = 0xFFFFFFFFu;
    for (qsizetype i = 0; i < len; ++i) {
        crc ^= static_cast<unsigned char>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1u) ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

QByteArray makePngChunk(const char type[4], const QByteArray& payload) {
    QByteArray chunk;
    const quint32 len = static_cast<quint32>(payload.size());
    chunk.append(static_cast<char>((len >> 24) & 0xFF));
    chunk.append(static_cast<char>((len >> 16) & 0xFF));
    chunk.append(static_cast<char>((len >> 8) & 0xFF));
    chunk.append(static_cast<char>(len & 0xFF));
    chunk.append(type, 4);
    chunk.append(payload);
    const quint32 crc = pngCrc32(chunk.constData() + 4, 4 + payload.size());
    chunk.append(static_cast<char>((crc >> 24) & 0xFF));
    chunk.append(static_cast<char>((crc >> 16) & 0xFF));
    chunk.append(static_cast<char>((crc >> 8) & 0xFF));
    chunk.append(static_cast<char>(crc & 0xFF));
    return chunk;
}

QByteArray injectJpegSegment(const QByteArray& jpeg, unsigned char marker, const QByteArray& payload) {
    // Insert right after SOI (FF D8)
    QByteArray out = jpeg.left(2);
    const quint16 segLen = static_cast<quint16>(payload.size() + 2);
    out.append(static_cast<char>(0xFF));
    out.append(static_cast<char>(marker));
    out.append(static_cast<char>((segLen >> 8) & 0xFF));
    out.append(static_cast<char>(segLen & 0xFF));
    out.append(payload);
    out.append(jpeg.mid(2));
    return out;
}

QByteArray injectPngChunksBeforeIend(const QByteArray& png, const QByteArray& extraChunks) {
    // Standard PNG ends with 12-byte IEND chunk (00 00 00 00 'I' 'E' 'N' 'D' AE 42 60 82)
    const qsizetype iendPos = png.lastIndexOf("IEND") - 4;
    if (iendPos < 8) return png;
    return png.left(iendPos) + extraChunks + png.mid(iendPos);
}

// Local mock HTTP/1.1 server implementing Clerk /oauth/token + Whiteboard /v1/* + presigned S3 PUT/GET.
class MockCloudServer : public QObject {
    Q_OBJECT
public:
    struct HttpReq {
        QByteArray method;
        QString path;
        QUrlQuery query;
        QHash<QByteArray, QByteArray> headers;  // lowercase header keys
        QByteArray body;
    };

    struct StoredObject {
        QByteArray data;
        QByteArray contentType;
        qint64 contentLength = 0;
    };

    struct MockGroup {
        QString id;
        QString name;
        QString ownerId;
        qint64 createdAt = 1000;
        qint64 updatedAt = 1000;
        QHash<QString, QString> members;  // uid -> role
    };

    struct MockInvite {
        QString code;
        QString groupId;
        qint64 expiresAt = 9999999999999LL;
        int maxUses = 0;
        int usedCount = 0;
        bool revoked = false;
    };

    struct MockBoard {
        QString id;
        QString groupId;
        QString ownerId;
        QString sourceBoardId;
        QString title;
        int version = 1;
        QString manifestKey;
        QString thumbnailKey;
        qint64 sizeBytes = 0;
        qint64 createdAt = 1000;
        qint64 updatedAt = 1000;
        QVector<QJsonObject> assets;  // {hash, mime, size}
        QVector<QPair<QString, qint64>> likes;  // (uid, likedAt)
    };

    explicit MockCloudServer(QObject* parent = nullptr) : QObject(parent) {
        connect(&m_server, &QTcpServer::newConnection, this, &MockCloudServer::onNewConnection);
    }

    ~MockCloudServer() override {
        for (auto& s : m_stalledSockets) {
            if (s) s->close();
        }
        m_server.close();
    }

    bool start() {
        return m_server.listen(QHostAddress::LocalHost, 0);
    }

    QString baseUrl() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
    }

    // Counters and fault injection knobs
    int totalRequests = 0;
    int refreshRequests = 0;
    int s3PutRequests = 0;
    int s3AssetPutRequests = 0;
    int s3GetRequests = 0;

    QString validAccessToken = QStringLiteral("tok_access_1");
    QString validRefreshToken = QStringLiteral("tok_refresh_1");
    QString expectedAuthCode = QStringLiteral("code_ok_123");
    QString expectedChallenge;
    int refreshDelayMs = 0;
    bool stallNextS3Get = false;
    bool stallNextS3Put = false;
    QString corruptAssetHashHex;
    bool corruptManifestDownload = false;

    QString currentUserId = QStringLiteral("usr_alice");
    QString currentDisplayName = QStringLiteral("Alice");
    QString currentEmail = QStringLiteral("alice@example.com");

    QHash<QString, StoredObject> s3Objects;
    QHash<QString, QJsonObject> verifiedAssets;  // hash -> {hash, mime, size}
    QHash<QString, MockGroup> groups;
    QHash<QString, MockInvite> invites;
    QHash<QString, MockBoard> boards;
    QVector<QPointer<QTcpSocket>> m_stalledSockets;

    int nextGroupId = 1;
    int nextBoardId = 1;
    int nextRefreshSeq = 2;
    qint64 clockMs = 1700000000000LL;

private:
    struct ConnState {
        QByteArray buf;
        bool headersParsed = false;
        qsizetype headerEnd = -1;
        qsizetype contentLength = 0;
        bool handled = false;
    };

    void onNewConnection() {
        while (m_server.hasPendingConnections()) {
            QTcpSocket* sock = m_server.nextPendingConnection();
            auto st = std::make_shared<ConnState>();
            connect(sock, &QTcpSocket::readyRead, this, [this, sock, st]() {
                if (st->handled) return;
                st->buf.append(sock->readAll());
                if (!st->headersParsed) {
                    st->headerEnd = st->buf.indexOf("\r\n\r\n");
                    if (st->headerEnd < 0) return;
                    st->headersParsed = true;
                    const QByteArray hdrBlock = st->buf.left(st->headerEnd);
                    const QList<QByteArray> lines = hdrBlock.split('\n');
                    for (int i = 1; i < lines.size(); ++i) {
                        const QByteArray line = lines[i].trimmed();
                        const qsizetype colon = line.indexOf(':');
                        if (colon > 0) {
                            const QByteArray key = line.left(colon).trimmed().toLower();
                            const QByteArray val = line.mid(colon + 1).trimmed();
                            if (key == "content-length") {
                                st->contentLength = val.toLongLong();
                            }
                        }
                    }
                }
                const qsizetype bodyStart = st->headerEnd + 4;
                if (st->buf.size() - bodyStart < st->contentLength) {
                    return;
                }
                st->handled = true;
                HttpReq req = parseReq(st->buf.left(st->headerEnd), st->buf.mid(bodyStart, st->contentLength));
                handleRequest(sock, req);
            });
            connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
        }
    }

    static HttpReq parseReq(const QByteArray& hdrBlock, const QByteArray& body) {
        HttpReq r;
        r.body = body;
        const QList<QByteArray> lines = hdrBlock.split('\n');
        if (!lines.isEmpty()) {
            const QList<QByteArray> parts = lines[0].trimmed().split(' ');
            if (parts.size() >= 2) {
                r.method = parts[0];
                const QUrl u(QStringLiteral("http://127.0.0.1") + QString::fromUtf8(parts[1]));
                r.path = u.path();
                r.query = QUrlQuery(u);
            }
        }
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines[i].trimmed();
            const qsizetype colon = line.indexOf(':');
            if (colon > 0) {
                r.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
            }
        }
        return r;
    }

    static void sendResponse(QTcpSocket* sock, int status, const QByteArray& contentType, const QByteArray& body) {
        if (!sock || sock->state() != QAbstractSocket::ConnectedState) return;
        QByteArray resp;
        resp.append("HTTP/1.1 ");
        resp.append(QByteArray::number(status));
        resp.append(" OK\r\n");
        if (!contentType.isEmpty()) {
            resp.append("Content-Type: ");
            resp.append(contentType);
            resp.append("\r\n");
        }
        resp.append("Content-Length: ");
        resp.append(QByteArray::number(body.size()));
        resp.append("\r\nConnection: close\r\n\r\n");
        resp.append(body);
        sock->write(resp);
        sock->flush();
        sock->disconnectFromHost();
    }

    static void sendJson(QTcpSocket* sock, int status, const QJsonObject& obj) {
        sendResponse(sock, status, QByteArrayLiteral("application/json"),
                     QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }

    static void sendErr(QTcpSocket* sock, int status, const QString& code, const QString& msg) {
        QJsonObject e;
        e.insert(QLatin1String("code"), code);
        e.insert(QLatin1String("message"), msg);
        QJsonObject root;
        root.insert(QLatin1String("error"), e);
        sendJson(sock, status, root);
    }

    QJsonObject userDto() const {
        return QJsonObject{
            {QLatin1String("id"), currentUserId},
            {QLatin1String("displayName"), currentDisplayName},
            {QLatin1String("email"), currentEmail},
            {QLatin1String("avatarUrl"), QStringLiteral("https://example.com/avatar.png")},
            {QLatin1String("storageUsedBytes"), 0},
            {QLatin1String("storageLimitBytes"), 500LL * 1024 * 1024},
            {QLatin1String("maxBoardBytes"), 25LL * 1024 * 1024},
            {QLatin1String("maxAssetBytes"), 15LL * 1024 * 1024},
            {QLatin1String("createdAt"), clockMs},
            {QLatin1String("updatedAt"), clockMs},
        };
    }

    QJsonObject groupDto(const MockGroup& g) const {
        int boardCount = 0;
        for (const auto& b : boards) {
            if (b.groupId == g.id) ++boardCount;
        }
        return QJsonObject{
            {QLatin1String("id"), g.id},
            {QLatin1String("name"), g.name},
            {QLatin1String("ownerId"), g.ownerId},
            {QLatin1String("myRole"), g.members.value(currentUserId, QStringLiteral("member"))},
            {QLatin1String("memberCount"), static_cast<int>(g.members.size())},
            {QLatin1String("boardCount"), boardCount},
            {QLatin1String("createdAt"), g.createdAt},
            {QLatin1String("updatedAt"), g.updatedAt},
        };
    }

    QJsonObject boardDto(const MockBoard& b) const {
        bool liked = false;
        for (const auto& pair : b.likes) {
            if (pair.first == currentUserId) {
                liked = true;
                break;
            }
        }
        QJsonValue thumbVal = QJsonValue::Null;
        if (!b.thumbnailKey.isEmpty()) {
            thumbVal = baseUrl() + QStringLiteral("/s3/") + b.thumbnailKey;
        }
        return QJsonObject{
            {QLatin1String("id"), b.id},
            {QLatin1String("groupId"), b.groupId},
            {QLatin1String("ownerId"), b.ownerId},
            {QLatin1String("ownerName"), currentDisplayName},
            {QLatin1String("ownerAvatarUrl"), QStringLiteral("https://example.com/avatar.png")},
            {QLatin1String("sourceBoardId"), b.sourceBoardId},
            {QLatin1String("title"), b.title},
            {QLatin1String("version"), b.version},
            {QLatin1String("sizeBytes"), b.sizeBytes},
            {QLatin1String("likeCount"), static_cast<int>(b.likes.size())},
            {QLatin1String("likedByMe"), liked},
            {QLatin1String("thumbnailUrl"), thumbVal},
            {QLatin1String("createdAt"), b.createdAt},
            {QLatin1String("updatedAt"), b.updatedAt},
        };
    }

    void handleRequest(QTcpSocket* sock, const HttpReq& req) {
        ++totalRequests;

        // 1. Clerk OAuth token endpoint
        if (req.method == "POST" && req.path == QLatin1String("/oauth/token")) {
            const QUrlQuery form(QString::fromUtf8(req.body));
            const QString grant = form.queryItemValue(QStringLiteral("grant_type"), QUrl::FullyDecoded);
            if (grant == QLatin1String("authorization_code")) {
                const QString code = form.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
                const QString verifier = form.queryItemValue(QStringLiteral("code_verifier"), QUrl::FullyDecoded);
                if (code != expectedAuthCode) {
                    sendJson(sock, 400, QJsonObject{{QLatin1String("error"), QStringLiteral("invalid_grant")}});
                    return;
                }
                if (!expectedChallenge.isEmpty() && PkcePair::computeChallenge(verifier) != expectedChallenge) {
                    sendJson(sock, 400, QJsonObject{{QLatin1String("error"), QStringLiteral("invalid_grant")},
                                                    {QLatin1String("error_description"), QStringLiteral("PKCE verifier mismatch")}});
                    return;
                }
                sendJson(sock, 200, QJsonObject{
                    {QLatin1String("access_token"), validAccessToken},
                    {QLatin1String("refresh_token"), validRefreshToken},
                    {QLatin1String("expires_in"), 3600},
                });
                return;
            }
            if (grant == QLatin1String("refresh_token")) {
                ++refreshRequests;
                const QString rt = form.queryItemValue(QStringLiteral("refresh_token"), QUrl::FullyDecoded);
                auto respond = [this, sock = QPointer<QTcpSocket>(sock), rt]() {
                    if (!sock) return;
                    if (rt != validRefreshToken) {
                        sendJson(sock, 401, QJsonObject{{QLatin1String("error"), QStringLiteral("invalid_grant")}});
                        return;
                    }
                    const int seq = nextRefreshSeq++;
                    validAccessToken = QStringLiteral("tok_access_%1").arg(seq);
                    validRefreshToken = QStringLiteral("tok_refresh_%1").arg(seq);
                    sendJson(sock, 200, QJsonObject{
                        {QLatin1String("access_token"), validAccessToken},
                        {QLatin1String("refresh_token"), validRefreshToken},
                        {QLatin1String("expires_in"), 3600},
                    });
                };
                if (refreshDelayMs > 0) {
                    QTimer::singleShot(refreshDelayMs, this, respond);
                } else {
                    respond();
                }
                return;
            }
            sendJson(sock, 400, QJsonObject{{QLatin1String("error"), QStringLiteral("unsupported_grant_type")}});
            return;
        }

        // 2. Presigned S3 endpoints (/s3/<key>)
        if (req.path.startsWith(QLatin1String("/s3/"))) {
            const QString key = req.path.mid(4);
            if (req.method == "PUT") {
                ++s3PutRequests;
                if (key.startsWith(QLatin1String("assets/"))) {
                    ++s3AssetPutRequests;
                }
                if (stallNextS3Put) {
                    stallNextS3Put = false;
                    m_stalledSockets.append(sock);
                    return;  // Hold socket open until client cancels
                }
                // Enforce Content-Type & Content-Length headers like Backblaze B2 SigV4!
                if (!req.headers.contains("content-type") || !req.headers.contains("content-length")) {
                    sendResponse(sock, 403, QByteArrayLiteral("text/plain"), QByteArrayLiteral("Missing signed headers"));
                    return;
                }
                s3Objects.insert(key, {req.body, req.headers.value("content-type"), req.headers.value("content-length").toLongLong()});
                sendResponse(sock, 200, QByteArrayLiteral("text/plain"), {});
                return;
            }
            if (req.method == "GET") {
                ++s3GetRequests;
                if (stallNextS3Get) {
                    stallNextS3Get = false;
                    m_stalledSockets.append(sock);
                    return;
                }
                if (!s3Objects.contains(key)) {
                    sendResponse(sock, 404, QByteArrayLiteral("text/plain"), QByteArrayLiteral("NoSuchKey"));
                    return;
                }
                QByteArray data = s3Objects.value(key).data;
                if (corruptManifestDownload && key.endsWith(QLatin1String(".wbshare"))) {
                    data = QByteArrayLiteral("CORRUPTED_MANIFEST_BYTES");
                } else if (!corruptAssetHashHex.isEmpty() && key == QStringLiteral("assets/") + corruptAssetHashHex) {
                    data = QByteArrayLiteral("TAMPERED_ASSET_BYTES");
                }
                sendResponse(sock, 200, s3Objects.value(key).contentType, data);
                return;
            }
        }

        // 3. Public health check
        if (req.method == "GET" && req.path == QLatin1String("/v1/health")) {
            sendJson(sock, 200, QJsonObject{{QLatin1String("ok"), true}, {QLatin1String("version"), QStringLiteral("1.0.0")}});
            return;
        }

        // 4. Protected /v1/* auth check
        const QByteArray authHdr = req.headers.value("authorization");
        const QByteArray expectedAuth = QByteArrayLiteral("Bearer ") + validAccessToken.toUtf8();
        if (authHdr != expectedAuth) {
            sendErr(sock, 401, QStringLiteral("unauthorized"), QStringLiteral("Token expired or invalid"));
            return;
        }

        const QJsonObject bodyJson = req.body.isEmpty() ? QJsonObject{} : QJsonDocument::fromJson(req.body).object();

        // /v1/me
        if (req.path == QLatin1String("/v1/me")) {
            if (req.method == "GET") {
                sendJson(sock, 200, QJsonObject{{QLatin1String("user"), userDto()}});
                return;
            }
            if (req.method == "PATCH") {
                currentDisplayName = bodyJson.value(QLatin1String("displayName")).toString();
                sendJson(sock, 200, QJsonObject{{QLatin1String("user"), userDto()}});
                return;
            }
            if (req.method == "DELETE") {
                groups.clear();
                boards.clear();
                invites.clear();
                sendResponse(sock, 204, {}, {});
                return;
            }
        }

        // /v1/groups
        if (req.path == QLatin1String("/v1/groups")) {
            if (req.method == "GET") {
                QJsonArray arr;
                for (const auto& g : groups) arr.append(groupDto(g));
                sendJson(sock, 200, QJsonObject{{QLatin1String("groups"), arr}});
                return;
            }
            if (req.method == "POST") {
                MockGroup g;
                g.id = QStringLiteral("grp_%1").arg(nextGroupId++);
                g.name = bodyJson.value(QLatin1String("name")).toString();
                g.ownerId = currentUserId;
                g.createdAt = g.updatedAt = ++clockMs;
                g.members.insert(currentUserId, QStringLiteral("owner"));
                groups.insert(g.id, g);
                sendJson(sock, 201, QJsonObject{{QLatin1String("group"), groupDto(g)}});
                return;
            }
        }

        // /v1/invites/:code/join
        const QStringList segs = req.path.split(u'/', Qt::SkipEmptyParts);
        if (segs.size() == 4 && segs[0] == QLatin1String("v1") && segs[1] == QLatin1String("invites")
            && segs[3] == QLatin1String("join") && req.method == "POST") {
            const QString code = segs[2].toUpper();
            if (!invites.contains(code) || invites[code].revoked) {
                sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Invite not found"));
                return;
            }
            auto& inv = invites[code];
            auto& g = groups[inv.groupId];
            const bool already = g.members.contains(currentUserId);
            if (!already) {
                g.members.insert(currentUserId, QStringLiteral("member"));
                ++inv.usedCount;
            }
            sendJson(sock, 200, QJsonObject{
                {QLatin1String("group"), groupDto(g)},
                {QLatin1String("alreadyMember"), already},
            });
            return;
        }

        // /v1/groups/:gid...
        if (segs.size() >= 3 && segs[0] == QLatin1String("v1") && segs[1] == QLatin1String("groups")) {
            const QString gid = segs[2];
            if (!groups.contains(gid)) {
                sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Group not found"));
                return;
            }
            auto& g = groups[gid];

            if (segs.size() == 3) {
                if (req.method == "GET") {
                    sendJson(sock, 200, QJsonObject{{QLatin1String("group"), groupDto(g)}});
                    return;
                }
                if (req.method == "PATCH") {
                    g.name = bodyJson.value(QLatin1String("name")).toString();
                    g.updatedAt = ++clockMs;
                    sendJson(sock, 200, QJsonObject{{QLatin1String("group"), groupDto(g)}});
                    return;
                }
                if (req.method == "DELETE") {
                    groups.remove(gid);
                    sendResponse(sock, 204, {}, {});
                    return;
                }
            }

            // /v1/groups/:gid/leave
            if (segs.size() == 4 && segs[3] == QLatin1String("leave") && req.method == "POST") {
                if (g.ownerId == currentUserId) {
                    sendErr(sock, 409, QStringLiteral("conflict"), QStringLiteral("Owner cannot leave"));
                    return;
                }
                g.members.remove(currentUserId);
                sendResponse(sock, 204, {}, {});
                return;
            }

            // /v1/groups/:gid/members
            if (segs.size() == 4 && segs[3] == QLatin1String("members") && req.method == "GET") {
                QJsonArray arr;
                for (auto it = g.members.constBegin(); it != g.members.constEnd(); ++it) {
                    arr.append(QJsonObject{
                        {QLatin1String("userId"), it.key()},
                        {QLatin1String("displayName"), it.key() == currentUserId ? currentDisplayName : it.key()},
                        {QLatin1String("avatarUrl"), QStringLiteral("")},
                        {QLatin1String("role"), it.value()},
                        {QLatin1String("joinedAt"), g.createdAt},
                    });
                }
                sendJson(sock, 200, QJsonObject{{QLatin1String("members"), arr}});
                return;
            }

            // /v1/groups/:gid/members/:uid
            if (segs.size() == 5 && segs[3] == QLatin1String("members")) {
                const QString uid = segs[4];
                if (req.method == "PATCH") {
                    g.members.insert(uid, bodyJson.value(QLatin1String("role")).toString());
                    sendJson(sock, 200, QJsonObject{{QLatin1String("member"), QJsonObject{
                        {QLatin1String("userId"), uid},
                        {QLatin1String("displayName"), uid},
                        {QLatin1String("avatarUrl"), QStringLiteral("")},
                        {QLatin1String("role"), g.members.value(uid)},
                        {QLatin1String("joinedAt"), g.createdAt},
                    }}});
                    return;
                }
                if (req.method == "DELETE") {
                    g.members.remove(uid);
                    sendResponse(sock, 204, {}, {});
                    return;
                }
            }

            // /v1/groups/:gid/invites
            if (segs.size() == 4 && segs[3] == QLatin1String("invites")) {
                if (req.method == "GET") {
                    QJsonArray arr;
                    for (const auto& inv : invites) {
                        if (inv.groupId == gid && !inv.revoked) {
                            arr.append(QJsonObject{
                                {QLatin1String("code"), inv.code},
                                {QLatin1String("groupId"), inv.groupId},
                                {QLatin1String("joinUrl"), QStringLiteral("whiteboard://join/") + inv.code},
                                {QLatin1String("expiresAt"), inv.expiresAt},
                                {QLatin1String("maxUses"), inv.maxUses},
                                {QLatin1String("usedCount"), inv.usedCount},
                            });
                        }
                    }
                    sendJson(sock, 200, QJsonObject{{QLatin1String("invites"), arr}});
                    return;
                }
                if (req.method == "POST") {
                    MockInvite inv;
                    inv.code = QStringLiteral("ABCD-%1").arg(1000 + invites.size());
                    inv.groupId = gid;
                    inv.expiresAt = clockMs + bodyJson.value(QLatin1String("expiresInHours")).toInt(168) * 3600LL * 1000LL;
                    inv.maxUses = bodyJson.value(QLatin1String("maxUses")).toInt(0);
                    invites.insert(inv.code, inv);
                    sendJson(sock, 201, QJsonObject{{QLatin1String("invite"), QJsonObject{
                        {QLatin1String("code"), inv.code},
                        {QLatin1String("groupId"), inv.groupId},
                        {QLatin1String("joinUrl"), QStringLiteral("whiteboard://join/") + inv.code},
                        {QLatin1String("expiresAt"), inv.expiresAt},
                        {QLatin1String("maxUses"), inv.maxUses},
                        {QLatin1String("usedCount"), inv.usedCount},
                    }}});
                    return;
                }
            }

            // /v1/groups/:gid/invites/:code
            if (segs.size() == 5 && segs[3] == QLatin1String("invites") && req.method == "DELETE") {
                const QString code = segs[4].toUpper();
                if (invites.contains(code)) invites[code].revoked = true;
                sendResponse(sock, 204, {}, {});
                return;
            }

            // /v1/groups/:gid/boards
            if (segs.size() == 4 && segs[3] == QLatin1String("boards") && req.method == "GET") {
                const QString sort = req.query.queryItemValue(QStringLiteral("sort"));
                const QString q = req.query.queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded).trimmed();
                QVector<MockBoard> list;
                for (const auto& b : boards) {
                    if (b.groupId != gid) continue;
                    if (!q.isEmpty() && !b.title.contains(q, Qt::CaseInsensitive)) continue;
                    list.append(b);
                }
                std::sort(list.begin(), list.end(), [&](const MockBoard& a, const MockBoard& b) {
                    if (sort == QLatin1String("likes")) {
                        if (a.likes.size() != b.likes.size()) return a.likes.size() > b.likes.size();
                        return a.updatedAt > b.updatedAt;
                    }
                    if (sort == QLatin1String("name")) {
                        return QString::compare(a.title, b.title, Qt::CaseInsensitive) < 0;
                    }
                    return a.updatedAt > b.updatedAt;
                });
                QJsonArray arr;
                for (const auto& b : list) arr.append(boardDto(b));
                sendJson(sock, 200, QJsonObject{{QLatin1String("boards"), arr}});
                return;
            }

            // /v1/groups/:gid/boards/prepare
            if (segs.size() == 5 && segs[3] == QLatin1String("boards") && segs[4] == QLatin1String("prepare")
                && req.method == "POST") {
                QString sharedBoardId = bodyJson.value(QLatin1String("sharedBoardId")).toString();
                int version = 1;
                if (!sharedBoardId.isEmpty()) {
                    if (!boards.contains(sharedBoardId)) {
                        sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Board not found"));
                        return;
                    }
                    version = boards[sharedBoardId].version + 1;
                } else {
                    sharedBoardId = QStringLiteral("sbd_%1").arg(nextBoardId++);
                }

                const qint64 manifestSize = bodyJson.value(QLatin1String("manifestSize")).toInteger();
                const qint64 thumbSize = bodyJson.value(QLatin1String("thumbnailSize")).toInteger();
                const QString manifestKey = QStringLiteral("boards/%1/v%2.wbshare").arg(sharedBoardId).arg(version);
                const QString thumbKey = QStringLiteral("boards/%1/v%2.png").arg(sharedBoardId).arg(version);

                QJsonObject manifestSlot{
                    {QLatin1String("key"), manifestKey},
                    {QLatin1String("url"), baseUrl() + QStringLiteral("/s3/") + manifestKey},
                    {QLatin1String("contentType"), QStringLiteral("application/octet-stream")},
                    {QLatin1String("contentLength"), manifestSize},
                };
                QJsonValue thumbSlot = QJsonValue::Null;
                if (thumbSize > 0) {
                    thumbSlot = QJsonObject{
                        {QLatin1String("key"), thumbKey},
                        {QLatin1String("url"), baseUrl() + QStringLiteral("/s3/") + thumbKey},
                        {QLatin1String("contentType"), QStringLiteral("image/png")},
                        {QLatin1String("contentLength"), thumbSize},
                    };
                }

                QJsonArray assetUploads;
                QJsonArray existingHashes;
                for (const QJsonValue& v : bodyJson.value(QLatin1String("assets")).toArray()) {
                    const QJsonObject a = v.toObject();
                    const QString hash = a.value(QLatin1String("hash")).toString();
                    const QString mime = a.value(QLatin1String("mime")).toString();
                    const qint64 sz = a.value(QLatin1String("size")).toInteger();
                    if (verifiedAssets.contains(hash)) {
                        existingHashes.append(hash);
                    } else {
                        const QString key = QStringLiteral("assets/") + hash;
                        assetUploads.append(QJsonObject{
                            {QLatin1String("hash"), hash},
                            {QLatin1String("key"), key},
                            {QLatin1String("url"), baseUrl() + QStringLiteral("/s3/") + key},
                            {QLatin1String("contentType"), mime},
                            {QLatin1String("contentLength"), sz},
                        });
                    }
                }

                sendJson(sock, 200, QJsonObject{
                    {QLatin1String("sharedBoardId"), sharedBoardId},
                    {QLatin1String("version"), version},
                    {QLatin1String("expiresIn"), 600},
                    {QLatin1String("manifestUpload"), manifestSlot},
                    {QLatin1String("thumbnailUpload"), thumbSlot},
                    {QLatin1String("assetUploads"), assetUploads},
                    {QLatin1String("existingAssetHashes"), existingHashes},
                });
                return;
            }

            // /v1/groups/:gid/boards/commit
            if (segs.size() == 5 && segs[3] == QLatin1String("boards") && segs[4] == QLatin1String("commit")
                && req.method == "POST") {
                const QString bid = bodyJson.value(QLatin1String("sharedBoardId")).toString();
                const QString manifestKey = bodyJson.value(QLatin1String("manifestKey")).toString();
                if (!s3Objects.contains(manifestKey)) {
                    sendErr(sock, 400, QStringLiteral("invalid_data"), QStringLiteral("Manifest not uploaded"));
                    return;
                }
                const bool isUpdate = boards.contains(bid);
                MockBoard b = isUpdate ? boards[bid] : MockBoard{};
                b.id = bid;
                b.groupId = gid;
                b.ownerId = currentUserId;
                b.sourceBoardId = bodyJson.value(QLatin1String("sourceBoardId")).toString();
                b.title = bodyJson.value(QLatin1String("title")).toString();
                b.version = bodyJson.value(QLatin1String("version")).toInt(1);
                b.manifestKey = manifestKey;
                b.thumbnailKey = bodyJson.value(QLatin1String("thumbnailKey")).toString();
                b.updatedAt = ++clockMs;
                if (!isUpdate) b.createdAt = b.updatedAt;
                b.assets.clear();
                qint64 total = bodyJson.value(QLatin1String("manifestSize")).toInteger()
                             + bodyJson.value(QLatin1String("thumbnailSize")).toInteger();
                for (const QJsonValue& v : bodyJson.value(QLatin1String("assets")).toArray()) {
                    const QJsonObject a = v.toObject();
                    const QString hash = a.value(QLatin1String("hash")).toString();
                    if (!s3Objects.contains(QStringLiteral("assets/") + hash)) {
                        sendErr(sock, 400, QStringLiteral("invalid_data"), QStringLiteral("Missing asset in S3"));
                        return;
                    }
                    verifiedAssets.insert(hash, a);
                    b.assets.append(a);
                    total += a.value(QLatin1String("size")).toInteger();
                }
                b.sizeBytes = total;
                boards.insert(bid, b);
                sendJson(sock, isUpdate ? 200 : 201, QJsonObject{{QLatin1String("board"), boardDto(b)}});
                return;
            }

            // /v1/groups/:gid/boards/:bid
            if (segs.size() == 5 && segs[3] == QLatin1String("boards") && req.method == "DELETE") {
                boards.remove(segs[4]);
                sendResponse(sock, 204, {}, {});
                return;
            }

            // /v1/groups/:gid/boards/:bid/download
            if (segs.size() == 6 && segs[3] == QLatin1String("boards") && segs[5] == QLatin1String("download")
                && req.method == "GET") {
                const QString bid = segs[4];
                if (!boards.contains(bid)) {
                    sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Board not found"));
                    return;
                }
                const MockBoard& b = boards[bid];
                QJsonArray assetUrls;
                for (const QJsonObject& a : b.assets) {
                    const QString hash = a.value(QLatin1String("hash")).toString();
                    assetUrls.append(QJsonObject{
                        {QLatin1String("hash"), hash},
                        {QLatin1String("mime"), a.value(QLatin1String("mime")).toString()},
                        {QLatin1String("size"), a.value(QLatin1String("size")).toInteger()},
                        {QLatin1String("url"), baseUrl() + QStringLiteral("/s3/assets/") + hash},
                    });
                }
                QJsonValue thumbVal = b.thumbnailKey.isEmpty()
                    ? QJsonValue(QJsonValue::Null)
                    : QJsonValue(baseUrl() + QStringLiteral("/s3/") + b.thumbnailKey);
                sendJson(sock, 200, QJsonObject{
                    {QLatin1String("board"), boardDto(b)},
                    {QLatin1String("manifestUrl"), baseUrl() + QStringLiteral("/s3/") + b.manifestKey},
                    {QLatin1String("thumbnailUrl"), thumbVal},
                    {QLatin1String("expiresIn"), 600},
                    {QLatin1String("assets"), assetUrls},
                });
                return;
            }

            // /v1/groups/:gid/boards/:bid/like
            if (segs.size() == 6 && segs[3] == QLatin1String("boards") && segs[5] == QLatin1String("like")) {
                const QString bid = segs[4];
                if (!boards.contains(bid)) {
                    sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Board not found"));
                    return;
                }
                MockBoard& b = boards[bid];
                if (req.method == "PUT") {
                    bool exists = false;
                    for (const auto& pair : b.likes) {
                        if (pair.first == currentUserId) exists = true;
                    }
                    if (!exists) {
                        b.likes.append({currentUserId, ++clockMs});
                    }
                    sendJson(sock, 200, QJsonObject{
                        {QLatin1String("liked"), true},
                        {QLatin1String("likeCount"), static_cast<int>(b.likes.size())},
                    });
                    return;
                }
                if (req.method == "DELETE") {
                    b.likes.erase(std::remove_if(b.likes.begin(), b.likes.end(),
                                                 [&](const auto& p) { return p.first == currentUserId; }),
                                  b.likes.end());
                    sendJson(sock, 200, QJsonObject{
                        {QLatin1String("liked"), false},
                        {QLatin1String("likeCount"), static_cast<int>(b.likes.size())},
                    });
                    return;
                }
            }

            // /v1/groups/:gid/boards/:bid/likes
            if (segs.size() == 6 && segs[3] == QLatin1String("boards") && segs[5] == QLatin1String("likes")
                && req.method == "GET") {
                const QString bid = segs[4];
                if (!boards.contains(bid)) {
                    sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Board not found"));
                    return;
                }
                auto likesCopy = boards[bid].likes;
                std::sort(likesCopy.begin(), likesCopy.end(), [](const auto& a, const auto& b) {
                    return a.second > b.second;
                });
                QJsonArray arr;
                for (const auto& p : likesCopy) {
                    arr.append(QJsonObject{
                        {QLatin1String("userId"), p.first},
                        {QLatin1String("displayName"), p.first == currentUserId ? currentDisplayName : p.first},
                        {QLatin1String("avatarUrl"), QStringLiteral("")},
                        {QLatin1String("likedAt"), p.second},
                    });
                }
                sendJson(sock, 200, QJsonObject{
                    {QLatin1String("likers"), arr},
                    {QLatin1String("nextCursor"), QJsonValue::Null},
                });
                return;
            }
        }

        sendErr(sock, 404, QStringLiteral("not_found"), QStringLiteral("Route not found: ") + req.path);
    }

    QTcpServer m_server;
};

// Helper to send a raw HTTP GET to the loopback OAuth callback listener without blocking the Qt event loop.
QByteArray sendLoopbackGet(quint16 port, const QString& targetPathAndQuery) {
    QTcpSocket sock;
    QByteArray resp;
    bool finished = false;
    const QByteArray req = QByteArrayLiteral("GET ") + targetPathAndQuery.toUtf8()
                         + QByteArrayLiteral(" HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");

    QObject::connect(&sock, &QTcpSocket::connected, &sock, [&]() {
        sock.write(req);
        sock.flush();
    });
    QObject::connect(&sock, &QTcpSocket::readyRead, &sock, [&]() {
        resp.append(sock.readAll());
    });
    QObject::connect(&sock, &QTcpSocket::disconnected, &sock, [&]() {
        resp.append(sock.readAll());
        finished = true;
    });
    QObject::connect(&sock, &QAbstractSocket::errorOccurred, &sock, [&](QAbstractSocket::SocketError err) {
        if (err == QAbstractSocket::RemoteHostClosedError) {
            resp.append(sock.readAll());
        }
        finished = true;
    });

    sock.connectToHost(QHostAddress::LocalHost, port);
    waitUntil([&]() { return finished; }, 5000);
    return resp;
}

CloudConfig makeTestConfig(const MockCloudServer& srv, const QTemporaryDir& tmpDir) {
    CloudConfig cfg;
    cfg.apiBaseUrl = srv.baseUrl();
    cfg.clerk.issuer = srv.baseUrl();
    cfg.clerk.clientId = QStringLiteral("client_test_id");
    cfg.linkStorePath = tmpDir.filePath(QStringLiteral("cloud-links.json"));
    cfg.cacheDir = tmpDir.filePath(QStringLiteral("cache"));
    cfg.portableOverride = true;  // keep OAuth test tokens in memory unless testing CredentialStore directly
    return cfg;
}

// Helper to perform full real PKCE sign-in against MockCloudServer.
bool signInViaLoopback(CloudService& svc, MockCloudServer& srv) {
    QUrl capturedAuthUrl;
    svc.auth()->setBrowserOpener([&](const QUrl& u) {
        capturedAuthUrl = u;
        return true;
    });

    QSignalSpy succeeded(svc.auth(), &ClerkAuth::signInSucceeded);
    svc.signIn();
    if (!capturedAuthUrl.isValid()) return false;

    const QUrlQuery q(capturedAuthUrl);
    srv.expectedChallenge = q.queryItemValue(QStringLiteral("code_challenge"), QUrl::FullyDecoded);
    const QString state = q.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    const QUrl redirectUri(q.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));

    const QByteArray resp = sendLoopbackGet(
        static_cast<quint16>(redirectUri.port()),
        QStringLiteral("/callback?code=%1&state=%2").arg(srv.expectedAuthCode, state));
    if (!resp.startsWith("HTTP/1.1 200")) return false;

    if (!waitUntil([&]() { return succeeded.count() == 1 && svc.currentUser().has_value(); })) {
        return false;
    }
    return svc.signedIn();
}

}  // namespace

class CloudClientTest : public QObject {
    Q_OBJECT

private slots:
    void unconfiguredAndZeroStartupTraffic() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        // 1. Unconfigured service
        CloudConfig emptyCfg;
        emptyCfg.linkStorePath = tmp.filePath(QStringLiteral("empty-links.json"));
        emptyCfg.cacheDir = tmp.filePath(QStringLiteral("empty-cache"));
        emptyCfg.portableOverride = true;
        CloudService unconfigured(emptyCfg);
        QVERIFY(!unconfigured.configured());
        QVERIFY(!unconfigured.signedIn());
        QVERIFY(!unconfigured.currentUser().has_value());

        CloudError err;
        bool done = false;
        unconfigured.listGroups([&](QVector<CloudGroup>, CloudError e) {
            err = e;
            done = true;
        });
        QVERIFY(done);
        QCOMPARE(err.code, CloudErrorCode::Offline);

        // 2. Configured service makes ZERO network calls on construction/startup
        MockCloudServer srv;
        QVERIFY(srv.start());
        CloudService configured(makeTestConfig(srv, tmp));
        QVERIFY(configured.configured());
        QVERIFY(!configured.signedIn());
        QTest::qWait(50);
        QCOMPARE(srv.totalRequests, 0);

        // Signed-out call fails locally with Unauthorized and makes zero network requests
        done = false;
        configured.listGroups([&](QVector<CloudGroup>, CloudError e) {
            err = e;
            done = true;
        });
        QVERIFY(done);
        QCOMPARE(err.code, CloudErrorCode::Unauthorized);
        QCOMPARE(srv.totalRequests, 0);
    }

    void pkceLoopbackStateMismatchAndCancel() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        MockCloudServer srv;
        QVERIFY(srv.start());

        // Verify PKCE S256 math
        const PkcePair pkce = PkcePair::generate();
        QCOMPARE(pkce.verifier.size(), 43);  // 32 random bytes base64url without padding
        QVERIFY(!pkce.verifier.contains(u'='));
        QVERIFY(!pkce.challenge.contains(u'='));
        QCOMPARE(pkce.challenge, PkcePair::computeChallenge(pkce.verifier));

        CloudService svc(makeTestConfig(srv, tmp));
        QUrl capturedUrl;
        svc.auth()->setBrowserOpener([&](const QUrl& u) {
            capturedUrl = u;
            return true;
        });

        // 1. Cancel sign-in cleanly closes loopback server and forwards to ICloudService::signInFailed
        QSignalSpy cancelledSpy(svc.auth(), &ClerkAuth::signInCancelled);
        QSignalSpy svcFailedSpy(&svc, &ICloudService::signInFailed);
        svc.signIn();
        QVERIFY(svc.auth()->isSigningIn());
        QVERIFY(capturedUrl.isValid());
        const QUrlQuery q1(capturedUrl);
        QCOMPARE(q1.queryItemValue(QStringLiteral("code_challenge_method")), QStringLiteral("S256"));
        QCOMPARE(q1.queryItemValue(QStringLiteral("response_type")), QStringLiteral("code"));
        const QUrl redir1(q1.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));
        QCOMPARE(redir1.host(), QStringLiteral("127.0.0.1"));
        QCOMPARE(redir1.path(), QStringLiteral("/callback"));
        QVERIFY(redir1.port() > 0);

        svc.cancelSignIn();
        QCOMPARE(cancelledSpy.count(), 1);
        QCOMPARE(svcFailedSpy.count(), 1);
        QVERIFY(!svc.auth()->isSigningIn());
        QVERIFY(!svc.signedIn());

        // 2. State mismatch is rejected with 400 and signInFailed(Unauthorized)
        QSignalSpy failedSpy(svc.auth(), &ClerkAuth::signInFailed);
        svcFailedSpy.clear();
        capturedUrl = {};
        svc.signIn();
        QVERIFY(capturedUrl.isValid());
        const QUrlQuery q2(capturedUrl);
        const QUrl redir2(q2.queryItemValue(QStringLiteral("redirect_uri"), QUrl::FullyDecoded));

        // Send /favicon.ico first to prove non-callback requests don't abort the listener
        const QByteArray favResp = sendLoopbackGet(static_cast<quint16>(redir2.port()), QStringLiteral("/favicon.ico"));
        QVERIFY(favResp.startsWith("HTTP/1.1 404"));
        QVERIFY(svc.auth()->isSigningIn());

        const QByteArray badResp = sendLoopbackGet(
            static_cast<quint16>(redir2.port()),
            QStringLiteral("/callback?code=code_ok_123&state=WRONG_STATE"));
        QVERIFY(badResp.startsWith("HTTP/1.1 400"));
        QVERIFY(waitUntil([&]() { return failedSpy.count() == 1 && svcFailedSpy.count() == 1; }));
        QVERIFY(!svc.signedIn());

        // 3. Valid loopback callback completes PKCE exchange and loads user profile
        QVERIFY(signInViaLoopback(svc, srv));
        QVERIFY(svc.signedIn());
        QVERIFY(svc.currentUser().has_value());
        QCOMPARE(svc.currentUser()->displayName, QStringLiteral("Alice"));
        QCOMPARE(svc.credentialStore()->readToken(), std::optional<QString>(srv.validRefreshToken));

        // 4. Restarting with a stored session immediately restores cached profile with zero network requests
        const int requestsBeforeRestart = srv.totalRequests;
        CloudConfig restartCfg = makeTestConfig(srv, tmp);
        restartCfg.portableOverride = false;
        restartCfg.credentialTarget = QStringLiteral("Whiteboard_Test_ProfileCache_") +
                                      QUuid::createUuid().toString(QUuid::Id128);
        {
            CredentialStore seedStore(restartCfg.credentialTarget, false);
            QVERIFY(seedStore.writeToken(srv.validRefreshToken));
            CloudService restarted(restartCfg);
            QVERIFY(restarted.signedIn());
            QVERIFY(restarted.currentUser().has_value());
            QCOMPARE(restarted.currentUser()->displayName, QStringLiteral("Alice"));
            QCOMPARE(srv.totalRequests, requestsBeforeRestart);

            restarted.signOut();
            QVERIFY(!restarted.signedIn());
            QVERIFY(!restarted.currentUser().has_value());
            QVERIFY(!QFile::exists(QFileInfo(restarted.linkStore()->filePath()).dir().filePath(QStringLiteral("cloud-profile.json"))));
            QVERIFY(!seedStore.readToken().has_value());
        }
    }

    void singleFlight401RefreshRetry() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        MockCloudServer srv;
        QVERIFY(srv.start());

        CloudService svc(makeTestConfig(srv, tmp));
        QVERIFY(signInViaLoopback(svc, srv));

        // Expire the server-side expected access token so both concurrent calls hit 401.
        srv.validAccessToken = QStringLiteral("tok_server_already_rotated");
        srv.refreshDelayMs = 80;
        srv.refreshRequests = 0;

        bool done1 = false, done2 = false;
        CloudError err1, err2;
        svc.listGroups([&](QVector<CloudGroup>, CloudError e) { err1 = e; done1 = true; });
        svc.refreshProfile([&](CloudError e) { err2 = e; done2 = true; });

        QVERIFY(waitUntil([&]() { return done1 && done2; }));
        QVERIFY2(!err1, qPrintable(err1.message));
        QVERIFY2(!err2, qPrintable(err2.message));

        // CRITICAL: 2 concurrent 401s must trigger ONLY 1 refresh_token request!
        QCOMPARE(srv.refreshRequests, 1);
        // Rotated refresh token must be saved back to CredentialStore.
        QCOMPARE(svc.credentialStore()->readToken(), std::optional<QString>(srv.validRefreshToken));
    }

    void exifStrippingJpegAndPng() {
        // 1. JPEG with injected APP1 (EXIF/GPS) + COM comment
        QImage img(24, 16, QImage::Format_RGB32);
        img.fill(QColor(40, 120, 210));
        QByteArray rawJpeg;
        {
            QBuffer buf(&rawJpeg);
            QVERIFY(buf.open(QIODevice::WriteOnly));
            QVERIFY(img.save(&buf, "JPEG", 90));
        }
        const QByteArray exifPayload = QByteArrayLiteral("Exif\0\0MM\0*GPS_LAT_37_7749_SECRET");
        const QByteArray comPayload = QByteArrayLiteral("PRIVATE_CAMERA_COMMENT");
        QByteArray jpegWithMeta = injectJpegSegment(rawJpeg, 0xE1, exifPayload);
        jpegWithMeta = injectJpegSegment(jpegWithMeta, 0xFE, comPayload);
        QVERIFY(jpegWithMeta.contains("GPS_LAT_37_7749_SECRET"));
        QVERIFY(jpegWithMeta.contains("PRIVATE_CAMERA_COMMENT"));

        const QByteArray strippedJpeg = stripAssetMetadata(jpegWithMeta, QStringLiteral("image/jpeg"));
        QVERIFY(!strippedJpeg.contains("GPS_LAT_37_7749_SECRET"));
        QVERIFY(!strippedJpeg.contains("PRIVATE_CAMERA_COMMENT"));
        QVERIFY(strippedJpeg.startsWith("\xFF\xD8\xFF"));
        const QImage decodedJpeg = QImage::fromData(strippedJpeg, "JPEG");
        QVERIFY(!decodedJpeg.isNull());
        QCOMPARE(decodedJpeg.size(), QSize(24, 16));

        // 2. PNG with injected tEXt + eXIf chunks
        QByteArray rawPng;
        {
            QBuffer buf(&rawPng);
            QVERIFY(buf.open(QIODevice::WriteOnly));
            QVERIFY(img.save(&buf, "PNG"));
        }
        const QByteArray textChunk = makePngChunk("tEXt", QByteArrayLiteral("Author\0SecretAuthorName"));
        const QByteArray exifChunk = makePngChunk("eXIf", QByteArrayLiteral("MM\0*GPS_PNG_SECRET"));
        const QByteArray pngWithMeta = injectPngChunksBeforeIend(rawPng, textChunk + exifChunk);
        QVERIFY(pngWithMeta.contains("SecretAuthorName"));
        QVERIFY(pngWithMeta.contains("GPS_PNG_SECRET"));

        const QByteArray strippedPng = stripAssetMetadata(pngWithMeta, QStringLiteral("image/png"));
        QVERIFY(!strippedPng.contains("SecretAuthorName"));
        QVERIFY(!strippedPng.contains("GPS_PNG_SECRET"));
        QVERIFY(!strippedPng.contains("tEXt"));
        QVERIFY(!strippedPng.contains("eXIf"));
        const QImage decodedPng = QImage::fromData(strippedPng, "PNG");
        QVERIFY(!decodedPng.isNull());
        QCOMPARE(decodedPng.size(), QSize(24, 16));
        QCOMPARE(decodedPng.pixelColor(5, 5), QColor(40, 120, 210));

        // 3. SVG & PDF are returned untouched
        const QByteArray pdf = QByteArrayLiteral("%PDF-1.4\n%%EOF\n");
        QCOMPARE(stripAssetMetadata(pdf, QStringLiteral("application/pdf")), pdf);
        const QByteArray svg = QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\"></svg>");
        QCOMPARE(stripAssetMetadata(svg, QStringLiteral("image/svg+xml")), svg);

        // 4. prepareUploadPayload remaps ImageData::asset hash without mutating original snapshot/assets
        const AssetHash origHash = QCryptographicHash::hash(jpegWithMeta, QCryptographicHash::Sha256);
        AssetMap origAssets;
        origAssets.insert(origHash, {jpegWithMeta, QStringLiteral("image/jpeg")});
        BoardSnapshot origSnap;
        origSnap.title = QStringLiteral("Photo Board");
        Object obj;
        obj.id = newId();
        obj.data = ImageData{origHash, QSizeF(24, 16), QSize(24, 16)};
        origSnap.objects.append(std::make_shared<Object>(obj));

        BoardSnapshot upSnap;
        AssetMap upAssets;
        prepareUploadPayload(origSnap, origAssets, upSnap, upAssets);
        const AssetHash newHash = QCryptographicHash::hash(strippedJpeg, QCryptographicHash::Sha256);
        QVERIFY(newHash != origHash);
        QCOMPARE(upSnap.objects[0]->as<ImageData>()->asset, newHash);
        QVERIFY(upAssets.contains(newHash));
        QVERIFY(!upAssets.value(newHash).first.contains("GPS_LAT_37_7749_SECRET"));
        // Original snapshot/assets untouched
        QCOMPARE(origSnap.objects[0]->as<ImageData>()->asset, origHash);
        QVERIFY(origAssets.contains(origHash));
    }

    void shareDedupMultiGroupUpdatePreviewCacheAndCopy() {
        wbtest::Modules m;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        MockCloudServer srv;
        QVERIFY(srv.start());

        CloudService svc(makeTestConfig(srv, tmp));
        QVERIFY(signInViaLoopback(svc, srv));

        // Create two groups
        CloudGroup g1, g2;
        CloudError err;
        bool done = false;
        svc.createGroup(QStringLiteral("Design"), [&](CloudGroup g, CloudError e) { g1 = g; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));

        done = false;
        svc.createGroup(QStringLiteral("Engineering"), [&](CloudGroup g, CloudError e) { g2 = g; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));

        // Build board with all object types + EXIF-laden JPEG asset
        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.boardId = newId();
        snap.title = QStringLiteral("Architecture Review");
        snap.pens = m.services.settings->penPresets().first().pens;
        snap.modified = 1000;

        QImage photo(16, 16, QImage::Format_RGB32);
        photo.fill(Qt::red);
        QByteArray rawJpeg;
        {
            QBuffer buf(&rawJpeg);
            QVERIFY(buf.open(QIODevice::WriteOnly));
            QVERIFY(photo.save(&buf, "JPEG", 90));
        }
        const QByteArray exifJpeg = injectJpegSegment(rawJpeg, 0xE1, QByteArrayLiteral("Exif\0\0GPS_SECRET_999"));
        const AssetHash jpegHash = QCryptographicHash::hash(exifJpeg, QCryptographicHash::Sha256);
        assets.insert(jpegHash, {exifJpeg, QStringLiteral("image/jpeg")});
        Object imgObj;
        imgObj.id = newId();
        imgObj.data = ImageData{jpegHash, QSizeF(16, 16), QSize(16, 16)};
        snap.objects.append(std::make_shared<Object>(imgObj));

        QImage thumb(32, 24, QImage::Format_ARGB32);
        thumb.fill(Qt::blue);

        // 1. Share to Group 1
        QSignalSpy linksSpy(&svc, &ICloudService::linksChanged);
        double lastProgress = 0.0;
        SharedBoard sb1;
        done = false;
        svc.shareBoard(g1.id, snap, assets, thumb,
                       [&](double p) { lastProgress = p; },
                       [&](SharedBoard b, CloudError e) { sb1 = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));
        QCOMPARE(sb1.version, 1);
        QCOMPARE(lastProgress, 1.0);
        QVERIFY(srv.s3AssetPutRequests >= 1);
        QCOMPARE(linksSpy.count(), 1);
        QCOMPARE(svc.linksForBoard(snap.boardId).size(), 1);

        // Verify uploaded JPEG in mock S3 has NO EXIF/GPS metadata!
        for (auto it = srv.s3Objects.constBegin(); it != srv.s3Objects.constEnd(); ++it) {
            if (it.key().startsWith(QLatin1String("assets/"))) {
                QVERIFY(!it->data.contains("GPS_SECRET_999"));
            }
        }

        // Verify LinkStore persisted cloud-links.json on disk
        LinkStore reloadedLinks(tmp.filePath(QStringLiteral("cloud-links.json")));
        QCOMPARE(reloadedLinks.linksForBoard(snap.boardId).size(), 1);
        QCOMPARE(reloadedLinks.linksForBoard(snap.boardId).first().sharedBoardId, sb1.id);

        // 2. Multi-group share to Group 2 -> existing assets must be deduplicated (0 new asset PUTs!)
        const int assetPutsBefore = srv.s3AssetPutRequests;
        SharedBoard sb2;
        done = false;
        svc.shareBoard(g2.id, snap, assets, thumb, nullptr,
                       [&](SharedBoard b, CloudError e) { sb2 = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));
        QCOMPARE(srv.s3AssetPutRequests, assetPutsBefore);  // Dedup skipped ALL existing assets!
        QCOMPARE(svc.linksForBoard(snap.boardId).size(), 2);

        // 3. Update shared board in Group 1 to version 2
        snap.title = QStringLiteral("Architecture Review v2");
        snap.modified = 2500;
        const BoardShareLink link1 = svc.linksForBoard(snap.boardId).first();
        SharedBoard updated;
        done = false;
        svc.updateSharedBoard(link1, snap, assets, thumb, nullptr,
                              [&](SharedBoard b, CloudError e) { updated = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));
        QCOMPARE(updated.version, 2);
        QCOMPARE(updated.title, QStringLiteral("Architecture Review v2"));
        QCOMPARE(svc.linksForBoard(snap.boardId).first().version, 2);
        QCOMPARE(svc.linksForBoard(snap.boardId).first().uploadedModified, 2500);
        const QByteArray expectedHash = shareContentHash(snap);
        const BoardShareLink reloadedLink = LinkStore(tmp.filePath(QStringLiteral("cloud-links.json"))).linksForBoard(snap.boardId).first();
        QCOMPARE(reloadedLink.uploadedTitle, snap.title);
        QCOMPARE(reloadedLink.uploadedHash, expectedHash);
        QCOMPARE(expectedHash.size(), 32);
        QVERIFY(!reloadedLink.isOutdated(999999, QStringLiteral("Different"), expectedHash));
        QVERIFY(reloadedLink.isOutdated(2500, snap.title, QByteArray(32, '\x01')));
        QVERIFY(!svc.linksForBoard(snap.boardId).first().isOutdated(2500, snap.title));
        QVERIFY(svc.linksForBoard(snap.boardId).first().isOutdated(2501, snap.title));
        QVERIFY(svc.linksForBoard(snap.boardId).first().isOutdated(2500, QStringLiteral("Another")));

        // 4. openPreview -> downloads & verifies manifest + assets -> read-only PreviewSession
        std::shared_ptr<IBoardSession> preview1;
        SharedBoard meta1;
        done = false;
        svc.openPreview(g1.id, sb1.id, nullptr,
                        [&](std::shared_ptr<IBoardSession> s, SharedBoard b, CloudError e) {
                            preview1 = std::move(s);
                            meta1 = b;
                            err = e;
                            done = true;
                        });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));
        QVERIFY(preview1 != nullptr);
        QVERIFY(preview1->readOnly());
        QCOMPARE(preview1->title(), QStringLiteral("Architecture Review v2"));
        QCOMPARE(preview1->document().count(), snap.objects.size());
        QCOMPARE(meta1.version, 2);

        // 5. Second openPreview hits local LRU disk cache -> ZERO S3 GET requests!
        const int getsAfterFirstPreview = srv.s3GetRequests;
        std::shared_ptr<IBoardSession> preview2;
        done = false;
        svc.openPreview(g1.id, sb1.id, nullptr,
                        [&](std::shared_ptr<IBoardSession> s, SharedBoard, CloudError e) {
                            preview2 = std::move(s);
                            err = e;
                            done = true;
                        });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));
        QVERIFY(preview2 != nullptr);
        QCOMPARE(srv.s3GetRequests, getsAfterFirstPreview);  // 100% cache hit!

        // 6. copyToLocal creates an independent local board in IBoardLibrary
        const QVector<PenProfile> mine{{newId(), QStringLiteral("My own pen"), Texture::Ink, 7, 0xff107c41}};
        m.services.settings->setPenPresets(m.services.settings->penPresets() << PenPreset{newId(), QStringLiteral("Mine"), mine});
        m.services.settings->setDefaultPenPreset(m.services.settings->penPresets().last().id);
        QVERIFY(snap.pens != mine);
        QUuid copiedId;
        done = false;
        svc.copyToLocal(g1.id, sb1.id, *m.services.library, nullptr,
                        [&](QUuid id, CloudError e) { copiedId = id; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY2(!err, qPrintable(err.message));
        QVERIFY(!copiedId.isNull());
        QVERIFY(copiedId != snap.boardId);

        const OpenResult opened = m.services.library->open(copiedId);
        QVERIFY(opened.session != nullptr);
        QVERIFY(!opened.session->readOnly());
        QCOMPARE(opened.session->title(), QStringLiteral("Architecture Review v2"));
        QCOMPARE(opened.session->document().count(), snap.objects.size());
        QCOMPARE(opened.session->document().style(), snap.style);        // of the original
        QCOMPARE(opened.session->pens(), mine);                          // of this user

        // Verify copyToLocal persisted the shared board's PNG thumbnail in IBoardLibrary
        const QVector<BoardInfo> localBoards = m.services.library->boards();
        const auto foundInfo = std::find_if(localBoards.begin(), localBoards.end(),
                                            [&](const BoardInfo& bi) { return bi.id == copiedId; });
        QVERIFY(foundInfo != localBoards.end());
        QVERIFY(!foundInfo->thumbnail.isEmpty());
        const QImage copiedThumb = QImage::fromData(foundInfo->thumbnail, "PNG");
        QVERIFY(!copiedThumb.isNull());
        QCOMPARE(copiedThumb.size(), QSize(32, 24));
        QCOMPARE(copiedThumb.pixelColor(10, 10), QColor(Qt::blue));

        // 7. Somebody else deletes the copy in Group 1: its link goes with the next full list, not with a search.
        const auto list = [&](const QString& gid, const QString& search) {
            done = false;
            svc.listBoards(gid, BoardSort::Updated, search, [&](QVector<SharedBoard>, CloudError e) { err = e; done = true; });
            return waitUntil([&]() { return done; });
        };
        QVERIFY(list(g1.id, {}));
        QCOMPARE(svc.linksForBoard(snap.boardId).size(), 2);
        srv.boards.remove(sb1.id);
        QVERIFY(list(g1.id, QStringLiteral("something")));
        QCOMPARE(svc.linksForBoard(snap.boardId).size(), 2);
        linksSpy.clear();
        QVERIFY(list(g1.id, {}));
        QCOMPARE(linksSpy.count(), 1);
        QCOMPARE(svc.linksForBoard(snap.boardId).size(), 1);
        QCOMPARE(svc.linksForBoard(snap.boardId).first().sharedBoardId, sb2.id);
    }

    void integrityMismatchCorruptedBundleAndCancellation() {
        wbtest::Modules m;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        MockCloudServer srv;
        QVERIFY(srv.start());

        CloudService svc(makeTestConfig(srv, tmp));
        QVERIFY(signInViaLoopback(svc, srv));

        CloudGroup g;
        CloudError err;
        bool done = false;
        svc.createGroup(QStringLiteral("Security"), [&](CloudGroup grp, CloudError e) { g = grp; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        AssetMap assets;
        BoardSnapshot snap = wbtest::oneOfEach(assets);
        snap.boardId = newId();
        snap.title = QStringLiteral("Integrity Board");
        snap.pens = m.services.settings->penPresets().first().pens;

        SharedBoard sb;
        done = false;
        svc.shareBoard(g.id, snap, assets, {}, nullptr,
                       [&](SharedBoard b, CloudError e) { sb = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        // 1. SHA-256 asset tampering rejected with InvalidData
        svc.transfers()->clearCache();
        QVERIFY(!srv.boards[sb.id].assets.isEmpty());
        srv.corruptAssetHashHex = srv.boards[sb.id].assets.first().value(QLatin1String("hash")).toString();

        done = false;
        svc.openPreview(g.id, sb.id, nullptr,
                        [&](std::shared_ptr<IBoardSession>, SharedBoard, CloudError e) { err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QCOMPARE(err.code, CloudErrorCode::InvalidData);
        srv.corruptAssetHashHex.clear();

        // 2. Corrupted .wbshare bundle rejected with InvalidData
        svc.transfers()->clearCache();
        srv.corruptManifestDownload = true;
        done = false;
        svc.copyToLocal(g.id, sb.id, *m.services.library, nullptr,
                        [&](QUuid, CloudError e) { err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QCOMPARE(err.code, CloudErrorCode::InvalidData);
        srv.corruptManifestDownload = false;

        // 3. Transfer cancellation during S3 GET returns Cancelled cleanly
        svc.transfers()->clearCache();
        srv.stallNextS3Get = true;
        const int getsBefore = srv.s3GetRequests;
        done = false;
        err = {};
        svc.openPreview(g.id, sb.id, nullptr,
                        [&](std::shared_ptr<IBoardSession>, SharedBoard, CloudError e) { err = e; done = true; });
        QVERIFY(waitUntil([&]() { return srv.s3GetRequests > getsBefore; }));
        svc.cancelTransfer();
        QVERIFY(waitUntil([&]() { return done; }));
        QCOMPARE(err.code, CloudErrorCode::Cancelled);
    }

    void likesLikersSortAndAccountDelete() {
        wbtest::Modules m;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        MockCloudServer srv;
        QVERIFY(srv.start());

        CloudService svc(makeTestConfig(srv, tmp));
        QVERIFY(signInViaLoopback(svc, srv));

        // Health check
        bool healthOk = false;
        bool done = false;
        CloudError err;
        svc.checkHealth([&](bool ok, QString, CloudError e) { healthOk = ok; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && healthOk);

        // Create group + invite + rename
        CloudGroup g;
        done = false;
        svc.createGroup(QStringLiteral("Math"), [&](CloudGroup grp, CloudError e) { g = grp; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        GroupInvite inv;
        done = false;
        svc.createInvite(g.id, 24, 5, [&](GroupInvite i, CloudError e) { inv = i; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && !inv.code.isEmpty());

        done = false;
        svc.joinByInvite(inv.joinUrl, [&](CloudGroup joined, CloudError e) { QVERIFY(joined.id == g.id); err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        // Share 2 boards
        auto makeSnap = [&](const QString& title) {
            BoardSnapshot s;
            s.boardId = newId();
            s.title = title;
            s.pens = m.services.settings->penPresets().first().pens;
            return s;
        };
        SharedBoard bA, bB;
        const BoardSnapshot sA = makeSnap(QStringLiteral("Alpha"));
        const BoardSnapshot sB = makeSnap(QStringLiteral("Beta"));
        done = false;
        svc.shareBoard(g.id, sA, {}, {}, nullptr, [&](SharedBoard b, CloudError e) { bA = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);
        done = false;
        svc.shareBoard(g.id, sB, {}, {}, nullptr, [&](SharedBoard b, CloudError e) { bB = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        // Like Beta atomically (idempotent)
        bool liked = false;
        int likeCount = 0;
        done = false;
        svc.setBoardLiked(g.id, bB.id, true, [&](bool l, int c, CloudError e) { liked = l; likeCount = c; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && liked && likeCount == 1);

        done = false;
        svc.setBoardLiked(g.id, bB.id, true, [&](bool l, int c, CloudError e) { liked = l; likeCount = c; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && liked && likeCount == 1);

        // listLikers returns Alice
        QVector<BoardLiker> likers;
        done = false;
        svc.listLikers(g.id, bB.id, [&](QVector<BoardLiker> l, CloudError e) { likers = l; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);
        QCOMPARE(likers.size(), 1);
        QCOMPARE(likers.first().displayName, QStringLiteral("Alice"));

        // listBoards(BoardSort::Likes) puts Beta first
        QVector<SharedBoard> sorted;
        done = false;
        svc.listBoards(g.id, BoardSort::Likes, {}, [&](QVector<SharedBoard> list, CloudError e) { sorted = list; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);
        QCOMPARE(sorted.size(), 2);
        QCOMPARE(sorted[0].id, bB.id);
        QCOMPARE(sorted[0].likeCount, 1);
        QVERIFY(sorted[0].likedByMe);

        // Unlike Beta
        done = false;
        svc.setBoardLiked(g.id, bB.id, false, [&](bool l, int c, CloudError e) { liked = l; likeCount = c; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && !liked && likeCount == 0);

        // Delete account clears credentials and LinkStore
        QCOMPARE(svc.linksForBoard(sA.boardId).size(), 1);
        done = false;
        svc.deleteAccount([&](CloudError e) { err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);
        QVERIFY(!svc.signedIn());
        QVERIFY(!svc.credentialStore()->readToken().has_value());
        QVERIFY(svc.linksForBoard(sA.boardId).isEmpty());
    }

    void windowsCredentialManagerAndPortableGuard() {
        const QString uniqueTarget = QStringLiteral("Whiteboard_Test_%1")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));

        // 1. Portable mode keeps tokens in memory only and never touches Windows Credential Manager.
        {
            CredentialStore portable(uniqueTarget, true);
            QVERIFY(portable.isPortable());
            QVERIFY(!portable.readToken().has_value());
            QVERIFY(portable.writeToken(QStringLiteral("portable_secret_token")));
            QCOMPARE(portable.readToken(), std::optional<QString>(QStringLiteral("portable_secret_token")));

            // Non-portable reader on the same target must NOT see anything in Windows Credential Manager!
            CredentialStore winProbe(uniqueTarget, false);
            QVERIFY(!winProbe.readToken().has_value());

            QVERIFY(portable.deleteToken());
            QVERIFY(!portable.readToken().has_value());
        }

        // 2. Real Windows Credential Manager write / read / overwrite / delete round-trip.
        CredentialStore winStore(uniqueTarget, false);
        struct CleanupGuard {
            CredentialStore* s;
            ~CleanupGuard() { s->deleteToken(); }
        } cleanup{&winStore};

        QVERIFY(!winStore.isPortable());
        QVERIFY(!winStore.readToken().has_value());
        QVERIFY(winStore.writeToken(QStringLiteral("refresh_tok_v1_abc123")));
        QCOMPARE(winStore.readToken(), std::optional<QString>(QStringLiteral("refresh_tok_v1_abc123")));

        // Overwrite with rotated token
        QVERIFY(winStore.writeToken(QStringLiteral("refresh_tok_v2_xyz789")));
        QCOMPARE(winStore.readToken(), std::optional<QString>(QStringLiteral("refresh_tok_v2_xyz789")));

        // Delete and verify gone
        QVERIFY(winStore.deleteToken());
        QVERIFY(!winStore.readToken().has_value());
        // Second delete is idempotent
        QVERIFY(winStore.deleteToken());
    }

    void copyProvenancePersistenceAndReplace() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString linksPath = tmp.filePath(QStringLiteral("cloud-links.json"));
        const QUuid localA = newId();
        const QUuid localB = newId();

        // 1. LinkStore persists copiedBoardId across reload and cleans up on removeBySharedBoardId/clear
        {
            LinkStore store(linksPath);
            store.setCopiedBoardId(QStringLiteral("shared:sb_1"), localA);
            store.setCopiedBoardId(QStringLiteral("live:ABCD-2345"), localB);
            QCOMPARE(store.copiedBoardId(QStringLiteral("shared:sb_1")), localA);
            QCOMPARE(store.copiedBoardId(QStringLiteral("live:ABCD-2345")), localB);
        }
        {
            LinkStore reloaded(linksPath);
            QCOMPARE(reloaded.copiedBoardId(QStringLiteral("shared:sb_1")), localA);
            QCOMPARE(reloaded.copiedBoardId(QStringLiteral("live:ABCD-2345")), localB);
            reloaded.removeBySharedBoardId(QStringLiteral("sb_1"));
            QVERIFY(reloaded.copiedBoardId(QStringLiteral("shared:sb_1")).isNull());
            QCOMPARE(reloaded.copiedBoardId(QStringLiteral("live:ABCD-2345")), localB);
            reloaded.clear();
            QVERIFY(reloaded.copiedBoardId(QStringLiteral("live:ABCD-2345")).isNull());
        }

        // 2. CloudService::copyToLocal records provenance, replaces in place, or creates another copy
        wbtest::Modules m;
        MockCloudServer srv;
        QVERIFY(srv.start());
        CloudService svc(makeTestConfig(srv, tmp));
        QVERIFY(signInViaLoopback(svc, srv));

        CloudGroup g;
        CloudError err;
        bool done = false;
        svc.createGroup(QStringLiteral("Design"), [&](CloudGroup grp, CloudError e) { g = grp; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        BoardSnapshot s1;
        s1.boardId = newId();
        s1.title = QStringLiteral("Version One");
        s1.pens = m.services.settings->penPresets().first().pens;
        s1.objects = {wbtest::note({10, 20}, QStringLiteral("First"))};

        SharedBoard sb;
        done = false;
        svc.shareBoard(g.id, s1, {}, {}, nullptr, [&](SharedBoard b, CloudError e) { sb = b; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        QUuid copy1;
        done = false;
        svc.copyToLocal(g.id, sb.id, *m.services.library, nullptr,
                        [&](QUuid id, CloudError e) { copy1 = id; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && !copy1.isNull());
        QCOMPARE(svc.copiedLocalBoardId(QStringLiteral("shared:%1").arg(sb.id)), copy1);
        QCOMPARE(m.services.library->boards().size(), 1);

        // Update shared board and replace copy1 in place
        BoardSnapshot s2 = s1;
        s2.title = QStringLiteral("Version Two");
        s2.objects.append(wbtest::note({100, 120}, QStringLiteral("Second")));
        const auto links = svc.linksForBoard(s1.boardId);
        QVERIFY(!links.isEmpty());
        done = false;
        svc.updateSharedBoard(links.first(), s2, {}, {}, nullptr,
                              [&](SharedBoard, CloudError e) { err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);

        QUuid replacedId;
        done = false;
        svc.copyToLocal(g.id, sb.id, *m.services.library, nullptr,
                        [&](QUuid id, CloudError e) { replacedId = id; err = e; done = true; },
                        copy1);
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err);
        QCOMPARE(replacedId, copy1);
        QCOMPARE(m.services.library->boards().size(), 1);
        {
            const auto opened = m.services.library->open(copy1);
            QVERIFY(opened.session != nullptr);
            QCOMPARE(opened.session->title(), QStringLiteral("Version Two"));
            QCOMPARE(opened.session->document().count(), 2);
        }

        // Create another copy
        QUuid copy2;
        done = false;
        svc.copyToLocal(g.id, sb.id, *m.services.library, nullptr,
                        [&](QUuid id, CloudError e) { copy2 = id; err = e; done = true; });
        QVERIFY(waitUntil([&]() { return done; }));
        QVERIFY(!err && !copy2.isNull() && copy2 != copy1);
        QCOMPARE(m.services.library->boards().size(), 2);
        QCOMPARE(svc.copiedLocalBoardId(QStringLiteral("shared:%1").arg(sb.id)), copy2);
    }
};

WB_TEST_MAIN(CloudClientTest)
#include "test_cloud_client.moc"
