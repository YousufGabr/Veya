#include "BoardFactory.h"
#include "CollabCodec.h"
#include "LiveAssetStore.h"
#include "LiveClient.h"
#include "LiveSession.h"
#include "Services.h"
#include "TestMain.h"
#include <QCborMap>
#include <QCborValue>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QImage>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtEndian>

using namespace wb;

namespace {

template <class Fn>
bool waitUntil(Fn&& pred, int timeoutMs = 5000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return pred();
}

QByteArray makeServerWsFrame(quint8 opcode, const QByteArray& payload) {
    QByteArray out;
    out.append(char(0x80u | (opcode & 0x0Fu)));
    const quint64 len = quint64(payload.size());
    if (len < 126) {
        out.append(char(len));
    } else if (len <= 0xFFFFu) {
        out.append(char(126));
        char ext[2];
        qToBigEndian<quint16>(quint16(len), ext);
        out.append(ext, 2);
    } else {
        out.append(char(127));
        char ext[8];
        qToBigEndian<quint64>(len, ext);
        out.append(ext, 8);
    }
    out.append(payload);
    return out;
}

bool takeClientWsFrame(QByteArray& buf, quint8& opcode, QByteArray& payload) {
    if (buf.size() < 2) return false;
    const quint8 b0 = quint8(buf[0]);
    const quint8 b1 = quint8(buf[1]);
    opcode = b0 & 0x0Fu;
    const bool masked = (b1 & 0x80u) != 0;
    quint64 len = b1 & 0x7Fu;
    qsizetype pos = 2;
    if (len == 126) {
        if (buf.size() < 4) return false;
        len = qFromBigEndian<quint16>(buf.constData() + 2);
        pos = 4;
    } else if (len == 127) {
        if (buf.size() < 10) return false;
        len = qFromBigEndian<quint64>(buf.constData() + 2);
        pos = 10;
    }
    const qsizetype maskLen = masked ? 4 : 0;
    if (buf.size() < pos + maskLen + qsizetype(len)) return false;
    QByteArray mask = masked ? buf.mid(pos, 4) : QByteArray();
    payload = buf.mid(pos + maskLen, qsizetype(len));
    if (masked) {
        for (qsizetype i = 0; i < payload.size(); ++i) {
            payload[i] = char(quint8(payload[i]) ^ quint8(mask[i & 3]));
        }
    }
    buf.remove(0, pos + maskLen + qsizetype(len));
    return true;
}

class MockLiveRoomServer : public QObject {
    Q_OBJECT
public:
    explicit MockLiveRoomServer(QObject* parent = nullptr) : QObject(parent) {
        connect(&server, &QTcpServer::newConnection, this, &MockLiveRoomServer::onConn);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    }

    QUrl wsUrl() const {
        return QUrl(QStringLiteral("ws://127.0.0.1:%1/v1/live/rooms/ABCD-2345/ws").arg(server.serverPort()));
    }

    void sendServerMsg(const LiveServerMsg& msg) {
        if (!sock || sock->state() != QAbstractSocket::ConnectedState) return;
        sock->write(makeServerWsFrame(0x2, encodeLiveServerMessage(msg)));
        sock->flush();
    }

    void sendClose(quint16 code, const QString& reason) {
        if (!sock || sock->state() != QAbstractSocket::ConnectedState) return;
        QByteArray p(2, Qt::Uninitialized);
        qToBigEndian<quint16>(code, p.data());
        p.append(reason.toUtf8());
        sock->write(makeServerWsFrame(0x8, p));
        sock->flush();
    }

    void dropAbruptly() {
        if (sock) sock->abort();
    }

    QTcpServer server;
    QTcpSocket* sock = nullptr;
    QByteArray buf;
    bool upgraded = false;
    int connectCount = 0;
    bool rejectFirstWith4001 = false;
    QString lastRequestPath;
    QByteArray lastAuth;
    QVector<QCborMap> receivedClientMsgs;
    int receivedPingFrames = 0;
    qint64 seq = 0;
    LiveWelcomeMsg welcomeTemplate;

private slots:
    void onConn() {
        sock = server.nextPendingConnection();
        upgraded = false;
        buf.clear();
        ++connectCount;
        connect(sock, &QTcpSocket::readyRead, this, &MockLiveRoomServer::onRead);
    }

    void onRead() {
        buf.append(sock->readAll());
        if (!upgraded) {
            const qsizetype end = buf.indexOf("\r\n\r\n");
            if (end < 0) return;
            const QByteArray hdrs = buf.left(end);
            buf.remove(0, end + 4);
            const QList<QByteArray> lines = hdrs.split('\n');
            if (!lines.isEmpty()) {
                const QList<QByteArray> parts = lines.first().trimmed().split(' ');
                if (parts.size() >= 2) lastRequestPath = QString::fromUtf8(parts[1]);
            }
            QByteArray wsKey;
            for (const QByteArray& line : lines.mid(1)) {
                const qsizetype c = line.indexOf(':');
                if (c <= 0) continue;
                const QByteArray k = line.left(c).trimmed().toLower();
                const QByteArray v = line.mid(c + 1).trimmed();
                if (k == "sec-websocket-key") wsKey = v;
                if (k == "authorization") lastAuth = v;
            }
            const QByteArray accept =
                QCryptographicHash::hash(wsKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1)
                    .toBase64();
            sock->write("HTTP/1.1 101 Switching Protocols\r\n"
                        "Upgrade: websocket\r\n"
                        "Connection: Upgrade\r\n"
                        "Sec-WebSocket-Accept: " + accept + "\r\n\r\n");
            sock->flush();
            upgraded = true;

            if (rejectFirstWith4001 && connectCount == 1) {
                sendClose(LiveCloseUnauthorized, QStringLiteral("Expired token"));
                return;
            }
            LiveWelcomeMsg w = welcomeTemplate;
            w.seq = seq;
            w.catchUp = lastRequestPath.contains(QLatin1String("sinceSeq="));
            sendServerMsg(w);
        }

        quint8 opcode = 0;
        QByteArray payload;
        while (takeClientWsFrame(buf, opcode, payload)) {
            if (opcode == 0x9) {
                ++receivedPingFrames;
                sock->write(makeServerWsFrame(0xA, payload));
                sock->flush();
            } else if (opcode == 0x2) {
                const QCborValue v = QCborValue::fromCbor(payload);
                if (v.isMap()) {
                    const QCborMap m = v.toMap();
                    receivedClientMsgs.append(m);
                    if (m.value(QLatin1String("t")).toString() == QLatin1String("op")) {
                        ++seq;
                        sendServerMsg(LiveAckMsg{m.value(QLatin1String("clientOpId")).toString(), seq});
                    }
                }
            }
        }
    }
};

}  // namespace

class LiveClientTest : public QObject {
    Q_OBJECT
private slots:
    void syncOpsAuth4001RefreshReconnectAndRoomEnded() {
        MockLiveRoomServer srv;
        srv.rejectFirstWith4001 = true;
        srv.welcomeTemplate.code = QStringLiteral("ABCD-2345");
        srv.welcomeTemplate.sessionId = QStringLiteral("s_1");
        srv.welcomeTemplate.userId = QStringLiteral("user_alice");
        srv.welcomeTemplate.hostUserId = QStringLiteral("user_alice");
        srv.welcomeTemplate.title = QStringLiteral("Live Math");
        srv.welcomeTemplate.readOnly = false;
        srv.welcomeTemplate.locked = false;

        int forceRefreshCount = 0;
        auto tokenProvider = [&](bool forceRefresh, std::function<void(QString, CloudError)> cb) {
            if (forceRefresh) ++forceRefreshCount;
            cb(forceRefresh ? QStringLiteral("fresh_tok") : QStringLiteral("stale_tok"), {});
        };

        // Lazy asset store with 1 remote asset
        const QByteArray fakePng("\x89PNG\r\n\x1a\nfake-image-bytes", 24);
        const AssetHash assetHash = QCryptographicHash::hash(fakePng, QCryptographicHash::Sha256);
        srv.welcomeTemplate.assets = {ShareAssetMeta{assetHash, QStringLiteral("image/png"), fakePng.size()}};

        int downloadCalls = 0;
        auto assetStore = std::make_shared<LiveAssetStore>(
            [](AssetHash, QByteArray, QString, std::function<void(CloudError)> done) {
                if (done) done({});
            },
            [&](ShareAssetMeta meta, std::function<void(QByteArray, CloudError)> done) {
                ++downloadCalls;
                QCOMPARE(meta.hash, assetHash);
                if (done) done(fakePng, {});
            });

        auto client = std::make_shared<LiveClient>(srv.wsUrl(), QStringLiteral("ABCD-2345"), tokenProvider);
        client->setBaseReconnectMs(40);
        client->setPingIntervalMs(60'000);

        LiveWelcomeMsg gotWelcome;
        CloudError gotErr;
        bool done = false;
        client->connectInitial([&](LiveWelcomeMsg w, CloudError e) {
            gotWelcome = std::move(w);
            gotErr = std::move(e);
            done = true;
        });

        // 4001 on first attempt triggers forceRefresh and succeeds on second attempt!
        QVERIFY(waitUntil([&] { return done; }));
        QVERIFY(!gotErr);
        QCOMPARE(forceRefreshCount, 1);
        QCOMPARE(srv.lastAuth, QByteArray("Bearer fresh_tok"));

        auto session = std::make_shared<LiveSession>(assetStore, client);
        session->applyServerMessage(gotWelcome);
        QCOMPARE(session->title(), QStringLiteral("Live Math"));
        QVERIFY(session->isHost());
        QVERIFY(!session->readOnly());

        // 1. Local apply sends op -> server acks -> outbox drains
        const auto obj = wbtest::emoji({10, 20});
        session->document().apply({QStringLiteral("add"), {{nullptr, obj}}, {}, {}});
        QVERIFY(waitUntil([&] { return client->pendingOutboxCount() == 0 && srv.seq == 1; }));
        QVERIFY(session->canLiveUndo());

        // 2. Remote peer op applies without touching local undo stack
        const auto peerObj = wbtest::emoji({300, 400});
        LiveOp remoteOp;
        srv.seq = 2;
        remoteOp.seq = 2;
        remoteOp.userId = QStringLiteral("user_bob");
        remoteOp.changes = {LiveChangeBlob{peerObj->id, encodeObject(*peerObj)}};
        srv.sendServerMsg(LiveOpMsg{remoteOp});
        QVERIFY(waitUntil([&] { return session->document().object(peerObj->id) != nullptr; }));

        // Local liveUndo removes only Alice's object, keeping Bob's object intact
        session->liveUndo();
        QVERIFY(!session->document().object(obj->id));
        QVERIFY(session->document().object(peerObj->id) != nullptr);
        QVERIFY(waitUntil([&] { return srv.seq == 3; }));

        // 3. Abrupt disconnect triggers reconnect with ?sinceSeq=3
        srv.dropAbruptly();
        QVERIFY(waitUntil([&] { return srv.connectCount == 3 && srv.lastRequestPath.contains(QLatin1String("sinceSeq=3")); }));

        // 4. Lazy remote asset fetchAllMissing succeeds (needed before Copy to My Boards / Export)
        bool assetsFetched = false;
        CloudError fetchErr;
        session->ensureAllAssetsLoaded([&](CloudError e) {
            fetchErr = e;
            assetsFetched = true;
        });
        QVERIFY(waitUntil([&] { return assetsFetched; }));
        QVERIFY(!fetchErr);
        QCOMPARE(downloadCalls, 1);
        QCOMPARE(session->assets().get(assetHash), fakePng);

        // 5. Protocol ping (opcode 0x9, free at edge) instead of app-level CBOR ping
        const int cborMsgsBeforePing = srv.receivedClientMsgs.size();
        client->setPingIntervalMs(40);
        QVERIFY(waitUntil([&] { return srv.receivedPingFrames >= 1; }));
        QCOMPARE(srv.receivedClientMsgs.size(), cborMsgsBeforePing);
        client->setPingIntervalMs(60'000);

        // 6. Zoom-scaled cursor deadzone and live_ink / live_preview transmission
        client->setCursorThrottleMs(0);
        client->setZoomHint(0.5);  // 4 screen px = 8 board units
        const int msgsBeforeCursor = srv.receivedClientMsgs.size();
        client->sendCursor(QPointF(100, 100), ToolId::Draw);
        client->sendCursor(QPointF(105, 100), ToolId::Draw);  // only 5 board units (< 8) -> suppressed
        QVERIFY(waitUntil([&] { return srv.receivedClientMsgs.size() >= msgsBeforeCursor + 1; }));
        QTest::qWait(40);
        QCOMPARE(srv.receivedClientMsgs.size(), msgsBeforeCursor + 1);

        LiveInkChunk inkChunk;
        inkChunk.reset = true;
        inkChunk.origin = QPointF(1, 2);
        inkChunk.points = {InkPoint{0.f, 0.f, 0.5f}};
        client->sendLiveInk(inkChunk);
        LivePreviewUpdate prevUpd;
        prevUpd.kind = LivePreviewKind::Clear;
        client->sendLivePreview(prevUpd);
        QVERIFY(waitUntil([&] { return srv.receivedClientMsgs.size() >= msgsBeforeCursor + 3; }));
        QCOMPARE(srv.receivedClientMsgs.at(msgsBeforeCursor + 1).value(QLatin1String("t")).toString(),
                 QStringLiteral("live_ink"));
        QCOMPARE(srv.receivedClientMsgs.at(msgsBeforeCursor + 2).value(QLatin1String("t")).toString(),
                 QStringLiteral("live_preview"));

        // 6b. At 100 ms throttle, intermediate cursor points are buffered into 1 message with packed "path"
        client->setCursorThrottleMs(100);
        client->setZoomHint(1.0);
        QTest::qWait(120);
        const int beforeBatch = srv.receivedClientMsgs.size();
        // First call flushes immediately (sets 100 ms timer); next 3 moves buffer into 1 single batched frame
        client->sendCursor(QPointF(0, 0), ToolId::Draw);
        client->sendCursor(QPointF(20, 0), ToolId::Draw);
        client->sendCursor(QPointF(40, 0), ToolId::Draw);
        client->sendCursor(QPointF(40, 40), ToolId::Draw);
        QVERIFY(waitUntil([&] { return srv.receivedClientMsgs.size() >= beforeBatch + 2; }, 500));
        QTest::qWait(30);
        QCOMPARE(srv.receivedClientMsgs.size(), beforeBatch + 2);
        const QCborMap batchedCursor = srv.receivedClientMsgs.at(beforeBatch + 1);
        QCOMPARE(batchedCursor.value(QLatin1String("t")).toString(), QStringLiteral("cursor"));
        QCOMPARE(batchedCursor.value(QLatin1String("path")).toByteArray().size(), 3 * 16);

        // 7. Host ends room -> session becomes ended & local read-only, keeping document intact
        QSignalSpy endedSpy(session.get(), &ILiveSession::roomEnded);
        srv.sendServerMsg(LiveRoomEndedMsg{QStringLiteral("host_ended"), 1234567890});
        QVERIFY(waitUntil([&] { return endedSpy.count() == 1; }));
        QVERIFY(session->isEnded());
        QVERIFY(session->readOnly());
        QVERIFY(session->document().object(peerObj->id) != nullptr);
    }

    // Pictures are announced before they are uploaded, and connections fail.
    void assetsArriveInAnyOrder() {
        const QByteArray png("\x89PNG\r\n\x1a\nanother-image", 21);
        const ShareAssetMeta meta{QCryptographicHash::hash(png, QCryptographicHash::Sha256), QStringLiteral("image/png"), png.size()};
        const CloudError notFound{CloudErrorCode::NotFound, QStringLiteral("not yet")};
        using Done = std::function<void(QByteArray, CloudError)>;
        const auto store = [](QVector<Done>& asked) {
            auto s = std::make_unique<LiveAssetStore>(LiveAssetStore::UploadFn{}, [&asked](ShareAssetMeta, Done d) { asked.append(std::move(d)); });
            s->setRetryBaseMs(20);
            return s;
        };
        {   // "ready" while the download that came too early is still running
            QVector<Done> asked;
            const auto s = store(asked);
            s->setRetryBaseMs(60'000);
            QSignalSpy ready(s.get(), &ILiveAssetStore::assetReady);
            s->registerRemoteAssets({meta});
            QVERIFY(s->get(meta.hash).isEmpty());
            QVERIFY(s->pending(meta.hash));
            QVERIFY(waitUntil([&] { return asked.size() == 1; }));
            s->onRemoteAssetCommitted(meta);
            QCOMPARE(asked.size(), 1);
            asked[0]({}, notFound);
            QVERIFY(waitUntil([&] { return asked.size() == 2; }));
            asked[1](png, {});
            QCOMPARE(ready.count(), 1);
            QCOMPARE(s->get(meta.hash), png);
            QVERIFY(!s->pending(meta.hash));
        }
        {   // tried again without being asked, until it is given up. News starts it again.
            QVector<Done> asked;
            const auto s = store(asked);
            s->setRetryBaseMs(1);
            QSignalSpy ready(s.get(), &ILiveAssetStore::assetReady);
            s->registerRemoteAssets({meta});
            s->get(meta.hash);
            for (int i = 0; s->pending(meta.hash); ++i) {
                QVERIFY(i < 20);
                QVERIFY(waitUntil([&] { return asked.size() == i + 1; }));
                asked[i]({}, notFound);
            }
            QVERIFY(asked.size() > 3);
            QCOMPARE(ready.count(), 1);                     // so that it is shown as missing
            const auto tries = asked.size();
            QTest::qWait(50);
            QCOMPARE(asked.size(), tries);
            s->registerRemoteAssets({meta});                // as after a reconnect
            QCOMPARE(asked.size(), tries + 1);
            asked.last()(png, {});
            QCOMPARE(s->get(meta.hash), png);
        }
        {   // asked for before it was known at all
            QVector<Done> asked;
            const auto s = store(asked);
            s->get(meta.hash);
            QTest::qWait(20);
            QCOMPARE(asked.size(), 0);
            s->registerRemoteAssets({meta});
            QCOMPARE(asked.size(), 1);
        }
        {   // uploads
            int uploads = 0;
            CloudError answer{CloudErrorCode::Offline, QStringLiteral("no connection")};
            LiveAssetStore s([&](AssetHash, QByteArray, QString, std::function<void(CloudError)> done) { ++uploads; done(answer); }, {});
            s.setRetryBaseMs(1);
            QSignalSpy failed(&s, &ILiveAssetStore::assetUploadFailed);
            s.put(png, QStringLiteral("image/png"));
            QVERIFY(waitUntil([&] { return uploads >= 9; }));   // no limit without a connection
            QCOMPARE(failed.count(), 0);
            answer = {};
            const int before = uploads;
            QVERIFY(waitUntil([&] { return uploads == before + 1; }));
            QTest::qWait(30);
            QCOMPARE(uploads, before + 1);
            answer = {CloudErrorCode::TooLarge, QStringLiteral("too large")};
            s.put(png + "x", QStringLiteral("image/png"));
            QVERIFY(waitUntil([&] { return failed.count() == 1; }));
            QCOMPARE(uploads, before + 2);
        }
    }
};

WB_TEST_MAIN(LiveClientTest)
#include "test_live_client.moc"
