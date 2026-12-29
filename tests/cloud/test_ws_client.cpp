#include "TestMain.h"
#include "WsClient.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtEndian>

using namespace wb;

namespace {

template <class Fn>
bool waitUntil(Fn&& pred, int timeoutMs = 4000) {
    QElapsedTimer t;
    t.start();
    while (!pred() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return pred();
}

QByteArray buildServerFrame(quint8 opcode, const QByteArray& payload, bool fin = true) {
    QByteArray out;
    out.append(char((fin ? 0x80u : 0x00u) | (opcode & 0x0Fu)));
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

struct ParsedClientFrame {
    bool fin = false;
    quint8 opcode = 0;
    bool masked = false;
    QByteArray payload;
};

bool tryTakeClientFrame(QByteArray& buf, ParsedClientFrame& out) {
    if (buf.size() < 2) return false;
    const quint8 b0 = quint8(buf[0]);
    const quint8 b1 = quint8(buf[1]);
    out.fin = (b0 & 0x80u) != 0;
    out.opcode = b0 & 0x0Fu;
    out.masked = (b1 & 0x80u) != 0;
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
    const qsizetype maskBytes = out.masked ? 4 : 0;
    if (buf.size() < pos + maskBytes + qsizetype(len)) return false;
    QByteArray mask = out.masked ? buf.mid(pos, 4) : QByteArray();
    QByteArray payload = buf.mid(pos + maskBytes, qsizetype(len));
    if (out.masked) {
        for (qsizetype i = 0; i < payload.size(); ++i) {
            payload[i] = char(quint8(payload[i]) ^ quint8(mask[i & 3]));
        }
    }
    out.payload = payload;
    buf.remove(0, pos + maskBytes + qsizetype(len));
    return true;
}

class MockWsServer : public QObject {
    Q_OBJECT
public:
    explicit MockWsServer(QObject* parent = nullptr) : QObject(parent) {
        connect(&server, &QTcpServer::newConnection, this, &MockWsServer::onConnect);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    }

    QUrl url(const QString& path = QStringLiteral("/ws")) const {
        return QUrl(QStringLiteral("ws://127.0.0.1:%1%2").arg(server.serverPort()).arg(path));
    }

    QTcpServer server;
    QTcpSocket* clientSock = nullptr;
    QByteArray recvBuf;
    QByteArray lastAuthHeader;
    QVector<ParsedClientFrame> receivedFrames;
    int rejectStatus = 0;
    bool upgraded = false;

private slots:
    void onConnect() {
        clientSock = server.nextPendingConnection();
        upgraded = false;
        recvBuf.clear();
        connect(clientSock, &QTcpSocket::readyRead, this, &MockWsServer::onData);
    }

    void onData() {
        recvBuf.append(clientSock->readAll());
        if (!upgraded) {
            const qsizetype end = recvBuf.indexOf("\r\n\r\n");
            if (end < 0) return;
            const QByteArray hdrs = recvBuf.left(end);
            recvBuf.remove(0, end + 4);
            QByteArray wsKey;
            for (const QByteArray& line : hdrs.split('\n')) {
                const QByteArray t = line.trimmed();
                const qsizetype c = t.indexOf(':');
                if (c <= 0) continue;
                const QByteArray k = t.left(c).trimmed().toLower();
                const QByteArray v = t.mid(c + 1).trimmed();
                if (k == "sec-websocket-key") wsKey = v;
                if (k == "authorization") lastAuthHeader = v;
            }
            if (rejectStatus != 0) {
                clientSock->write(QByteArray("HTTP/1.1 ") + QByteArray::number(rejectStatus)
                                  + " Rejected\r\nContent-Length: 4\r\n\r\nnope");
                clientSock->flush();
                clientSock->disconnectFromHost();
                return;
            }
            const QByteArray accept =
                QCryptographicHash::hash(wsKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1)
                    .toBase64();
            clientSock->write("HTTP/1.1 101 Switching Protocols\r\n"
                              "Upgrade: websocket\r\n"
                              "Connection: Upgrade\r\n"
                              "Sec-WebSocket-Accept: " + accept + "\r\n\r\n");
            clientSock->flush();
            upgraded = true;
        }
        ParsedClientFrame f;
        while (tryTakeClientFrame(recvBuf, f)) {
            receivedFrames.append(f);
        }
    }
};

}  // namespace

class WsClientTest : public QObject {
    Q_OBJECT
private slots:
    void handshakeMaskingFragmentationPingAndCloseCode() {
        MockWsServer srv;
        WsClient ws;

        QSignalSpy connectedSpy(&ws, &WsClient::connected);
        QSignalSpy binSpy(&ws, &WsClient::binaryMessageReceived);
        QSignalSpy closedSpy(&ws, &WsClient::closed);

        ws.connectToUrl(srv.url(), {{QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer tok_123")}});
        QVERIFY(waitUntil([&] { return connectedSpy.count() == 1; }));
        QCOMPARE(srv.lastAuthHeader, QByteArray("Bearer tok_123"));

        // 1. Client -> Server large (>125 bytes) masked binary payload
        const QByteArray bigPayload(512, 'Z');
        QVERIFY(ws.sendBinary(bigPayload));
        QVERIFY(waitUntil([&] { return srv.receivedFrames.size() == 1; }));
        QVERIFY(srv.receivedFrames[0].masked);
        QCOMPARE(srv.receivedFrames[0].opcode, quint8(0x2));
        QCOMPARE(srv.receivedFrames[0].payload, bigPayload);

        // 2. Server -> Client fragmented binary message (3 frames)
        srv.clientSock->write(buildServerFrame(0x2, QByteArray("part1-"), false));
        srv.clientSock->write(buildServerFrame(0x0, QByteArray("part2-"), false));
        srv.clientSock->write(buildServerFrame(0x0, QByteArray("part3"), true));
        srv.clientSock->flush();
        QVERIFY(waitUntil([&] { return binSpy.count() == 1; }));
        QCOMPARE(binSpy[0][0].toByteArray(), QByteArray("part1-part2-part3"));

        // 3. Server Ping -> Client auto-replies with masked Pong echoing payload
        srv.clientSock->write(buildServerFrame(0x9, QByteArray("hello-ping"), true));
        srv.clientSock->flush();
        QVERIFY(waitUntil([&] { return srv.receivedFrames.size() == 2; }));
        QVERIFY(srv.receivedFrames[1].masked);
        QCOMPARE(srv.receivedFrames[1].opcode, quint8(0xA));
        QCOMPARE(srv.receivedFrames[1].payload, QByteArray("hello-ping"));

        // 4. Server custom close code (4003) + UTF-8 reason
        QByteArray closePayload(2, Qt::Uninitialized);
        qToBigEndian<quint16>(4003, closePayload.data());
        closePayload.append("Kicked");
        srv.clientSock->write(buildServerFrame(0x8, closePayload, true));
        srv.clientSock->flush();
        QVERIFY(waitUntil([&] { return closedSpy.count() == 1; }));
        QCOMPARE(closedSpy[0][0].toInt(), 4003);
        QCOMPARE(closedSpy[0][1].toString(), QStringLiteral("Kicked"));
    }

    void httpRejectionEmitsHttpRejected() {
        MockWsServer srv;
        srv.rejectStatus = 401;

        WsClient ws;
        QSignalSpy rejSpy(&ws, &WsClient::httpRejected);
        ws.connectToUrl(srv.url());
        QVERIFY(waitUntil([&] { return rejSpy.count() == 1; }));
        QCOMPARE(rejSpy[0][0].toInt(), 401);
    }
};

WB_TEST_MAIN(WsClientTest)
#include "test_ws_client.moc"
