#include "WsClient.h"
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QtEndian>

namespace wb {
namespace {

constexpr char WsGuid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
constexpr qsizetype MaxHandshakeBytes = 16 * 1024;

QByteArray randomBytes(qsizetype count) {
    QByteArray out(count, Qt::Uninitialized);
    auto* rng = QRandomGenerator::system();
    qsizetype i = 0;
    while (i < count) {
        const quint32 r = rng->generate();
        for (int b = 0; b < 4 && i < count; ++b, ++i) {
            out[i] = char((r >> (b * 8)) & 0xFFu);
        }
    }
    return out;
}

}  // namespace

WsClient::WsClient(QObject* parent)
    : QObject(parent)
    , m_socket(new QSslSocket(this)) {
    m_handshakeTimer.setSingleShot(true);
    connect(&m_handshakeTimer, &QTimer::timeout, this, [this] {
        failAndClose(QStringLiteral("WebSocket handshake timed out."), 1006);
    });

    connect(m_socket, &QAbstractSocket::connected, this, [this] {
        if (m_state == State::Connecting && m_url.scheme() == QLatin1String("ws")) {
            sendHandshake();
        }
    });
    connect(m_socket, &QSslSocket::encrypted, this, [this] {
        if (m_state == State::Connecting && m_url.scheme() == QLatin1String("wss")) {
            sendHandshake();
        }
    });
    connect(m_socket, &QIODevice::readyRead, this, &WsClient::onReadyRead);
    connect(m_socket, &QAbstractSocket::disconnected, this, [this] {
        m_handshakeTimer.stop();
        if (!m_closeEmitted && m_state != State::Closed) {
            finishClosed(1006, QStringLiteral("Connection closed."));
        }
    });
    connect(m_socket, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (m_state == State::Closed || m_closeEmitted) return;
        const QString err = m_socket->errorString();
        if (m_state == State::Closing && m_socket->error() == QAbstractSocket::RemoteHostClosedError) {
            return;
        }
        failAndClose(err.isEmpty() ? QStringLiteral("WebSocket network error.") : err, 1006);
    });
    connect(m_socket, &QSslSocket::sslErrors, this, [this](const QList<QSslError>& errors) {
        if (m_state == State::Closed || m_closeEmitted) return;
        const QString msg = errors.isEmpty() ? QStringLiteral("TLS handshake error.") : errors.first().errorString();
        failAndClose(msg, 1006);
    });
}

WsClient::~WsClient() {
    m_handshakeTimer.stop();
    m_socket->disconnect(this);
    m_socket->abort();
}

void WsClient::connectToUrl(const QUrl& url, const QMap<QByteArray, QByteArray>& extraHeaders) {
    abort();
    m_url = url;
    m_extraHeaders = extraHeaders;
    m_buffer.clear();
    m_fragBuffer.clear();
    m_fragOpcode = 0;
    m_closeEmitted = false;

    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("ws") && scheme != QLatin1String("wss")) {
        failAndClose(QStringLiteral("Unsupported WebSocket URL scheme."), 1006);
        return;
    }

    const bool tls = (scheme == QLatin1String("wss"));
    const quint16 port = quint16(url.port(tls ? 443 : 80));
    m_state = State::Connecting;
    m_handshakeTimer.start(m_handshakeTimeoutMs);

    if (tls) {
        m_socket->connectToHostEncrypted(url.host(), port);
    } else {
        m_socket->connectToHost(url.host(), port);
    }
}

void WsClient::sendHandshake() {
    m_state = State::Handshaking;

    const QByteArray key = randomBytes(16).toBase64();
    m_expectedAccept = QCryptographicHash::hash(key + QByteArray(WsGuid), QCryptographicHash::Sha1).toBase64();

    QByteArray path = m_url.path(QUrl::FullyEncoded).toUtf8();
    if (path.isEmpty()) path = "/";
    if (m_url.hasQuery()) {
        path.append('?');
        path.append(m_url.query(QUrl::FullyEncoded).toUtf8());
    }

    const bool tls = (m_url.scheme().toLower() == QLatin1String("wss"));
    const int defaultPort = tls ? 443 : 80;
    QByteArray hostHeader = m_url.host().toUtf8();
    if (m_url.port(defaultPort) != defaultPort) {
        hostHeader.append(':');
        hostHeader.append(QByteArray::number(m_url.port()));
    }

    QByteArray req;
    req.reserve(512);
    req.append("GET ").append(path).append(" HTTP/1.1\r\n");
    req.append("Host: ").append(hostHeader).append("\r\n");
    req.append("Upgrade: websocket\r\n");
    req.append("Connection: Upgrade\r\n");
    req.append("Sec-WebSocket-Key: ").append(key).append("\r\n");
    req.append("Sec-WebSocket-Version: 13\r\n");
    for (auto it = m_extraHeaders.constBegin(); it != m_extraHeaders.constEnd(); ++it) {
        req.append(it.key()).append(": ").append(it.value()).append("\r\n");
    }
    req.append("\r\n");

    m_socket->write(req);
    m_socket->flush();
}

bool WsClient::sendBinary(const QByteArray& payload) {
    if (m_state != State::Open) return false;
    return sendFrame(0x2, payload);
}

bool WsClient::sendText(const QString& text) {
    if (m_state != State::Open) return false;
    return sendFrame(0x1, text.toUtf8());
}

bool WsClient::sendPing(const QByteArray& payload) {
    if (m_state != State::Open || payload.size() > 125) return false;
    return sendFrame(0x9, payload);
}

void WsClient::close(quint16 code, const QString& reason) {
    if (m_state == State::Closed) return;
    if (m_state == State::Open) {
        m_state = State::Closing;
        QByteArray body;
        body.resize(2);
        qToBigEndian<quint16>(code, body.data());
        QByteArray reasonUtf8 = reason.toUtf8();
        if (reasonUtf8.size() > 123) reasonUtf8.truncate(123);
        body.append(reasonUtf8);
        sendFrame(0x8, body);
        m_socket->flush();
        m_socket->disconnectFromHost();
        return;
    }
    abort();
}

void WsClient::abort() {
    m_handshakeTimer.stop();
    m_state = State::Closed;
    m_closeEmitted = true;
    m_buffer.clear();
    m_fragBuffer.clear();
    m_fragOpcode = 0;
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
}

void WsClient::onReadyRead() {
    m_buffer.append(m_socket->readAll());
    if (m_state == State::Handshaking) {
        processHandshake();
    }
    if (m_state == State::Open || m_state == State::Closing) {
        processFrames();
    }
}

void WsClient::processHandshake() {
    const qsizetype headerEnd = m_buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (m_buffer.size() > MaxHandshakeBytes) {
            failAndClose(QStringLiteral("WebSocket handshake response too large."), 1002);
        }
        return;
    }

    m_handshakeTimer.stop();
    const QByteArray headerBlock = m_buffer.left(headerEnd);
    m_buffer.remove(0, headerEnd + 4);

    const QList<QByteArray> lines = headerBlock.split('\n');
    if (lines.isEmpty()) {
        failAndClose(QStringLiteral("Empty WebSocket handshake response."), 1002);
        return;
    }

    const QByteArray statusLine = lines.first().trimmed();
    const QList<QByteArray> parts = statusLine.split(' ');
    bool okStatus = false;
    const int statusCode = parts.size() >= 2 ? parts[1].toInt(&okStatus) : 0;
    if (!okStatus) {
        failAndClose(QStringLiteral("Invalid HTTP status line during WebSocket upgrade."), 1002);
        return;
    }

    QMap<QByteArray, QByteArray> headers;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines[i].trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon > 0) {
            headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
        }
    }

    if (statusCode != 101) {
        const QByteArray body = m_buffer;
        m_buffer.clear();
        m_state = State::Closed;
        m_closeEmitted = true;
        m_socket->abort();
        emit httpRejected(statusCode, body);
        return;
    }

    if (headers.value("upgrade").toLower() != "websocket"
        || !headers.value("connection").toLower().contains("upgrade")
        || headers.value("sec-websocket-accept") != m_expectedAccept) {
        failAndClose(QStringLiteral("Invalid WebSocket upgrade headers."), 1002);
        return;
    }

    m_state = State::Open;
    m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);  // small updates must not wait for each other
    emit connected();
}

void WsClient::processFrames() {
    while (m_state == State::Open || m_state == State::Closing) {
        if (m_buffer.size() < 2) return;

        const quint8 b0 = quint8(m_buffer[0]);
        const quint8 b1 = quint8(m_buffer[1]);
        const bool fin = (b0 & 0x80u) != 0;
        const quint8 rsv = b0 & 0x70u;
        const quint8 opcode = b0 & 0x0Fu;
        const bool masked = (b1 & 0x80u) != 0;
        quint64 payloadLen = b1 & 0x7Fu;

        if (rsv != 0) {
            failAndClose(QStringLiteral("Unexpected WebSocket RSV bits."), 1002);
            return;
        }
        if (masked) {
            failAndClose(QStringLiteral("Server WebSocket frame must not be masked."), 1002);
            return;
        }

        qsizetype headerLen = 2;
        if (payloadLen == 126) {
            if (m_buffer.size() < 4) return;
            payloadLen = qFromBigEndian<quint16>(m_buffer.constData() + 2);
            headerLen = 4;
        } else if (payloadLen == 127) {
            if (m_buffer.size() < 10) return;
            payloadLen = qFromBigEndian<quint64>(m_buffer.constData() + 2);
            headerLen = 10;
        }

        if (payloadLen > quint64(m_maxMessageBytes)) {
            failAndClose(QStringLiteral("WebSocket message exceeds maximum allowed size."), 1009);
            return;
        }

        const qsizetype totalLen = headerLen + qsizetype(payloadLen);
        if (m_buffer.size() < totalLen) return;

        const QByteArray payload = m_buffer.mid(headerLen, qsizetype(payloadLen));
        m_buffer.remove(0, totalLen);

        // Control frames (0x8..0xF) must not be fragmented and have payload <= 125
        if (opcode >= 0x8) {
            if (!fin || payload.size() > 125) {
                failAndClose(QStringLiteral("Invalid WebSocket control frame."), 1002);
                return;
            }
            if (opcode == 0x8) {
                int closeCode = 1005;
                QString reason;
                if (payload.size() >= 2) {
                    closeCode = qFromBigEndian<quint16>(payload.constData());
                    reason = QString::fromUtf8(payload.mid(2));
                }
                if (m_state == State::Open) {
                    m_state = State::Closing;
                    sendFrame(0x8, payload.left(2));
                    m_socket->flush();
                }
                m_handshakeTimer.stop();
                m_state = State::Closed;
                m_closeEmitted = true;
                m_socket->disconnectFromHost();
                emit closed(closeCode, reason);
                return;
            }
            if (opcode == 0x9) {
                // Ping -> reply immediately with Pong echoing payload
                if (m_state == State::Open) {
                    sendFrame(0xA, payload);
                    m_socket->flush();
                }
                continue;
            }
            if (opcode == 0xA) {
                emit pongReceived(payload);
                continue;
            }
            failAndClose(QStringLiteral("Unknown WebSocket control opcode."), 1002);
            return;
        }

        // Data frames
        if (opcode == 0x1 || opcode == 0x2) {
            if (m_fragOpcode != 0) {
                failAndClose(QStringLiteral("Unexpected data frame during fragmented message."), 1002);
                return;
            }
            if (fin) {
                if (opcode == 0x2) emit binaryMessageReceived(payload);
                else emit textMessageReceived(QString::fromUtf8(payload));
            } else {
                m_fragOpcode = opcode;
                m_fragBuffer = payload;
            }
        } else if (opcode == 0x0) {
            if (m_fragOpcode == 0) {
                failAndClose(QStringLiteral("Unexpected continuation frame."), 1002);
                return;
            }
            if (m_fragBuffer.size() + payload.size() > m_maxMessageBytes) {
                failAndClose(QStringLiteral("Fragmented WebSocket message too large."), 1009);
                return;
            }
            m_fragBuffer.append(payload);
            if (fin) {
                const quint8 op = m_fragOpcode;
                const QByteArray full = std::exchange(m_fragBuffer, {});
                m_fragOpcode = 0;
                if (op == 0x2) emit binaryMessageReceived(full);
                else emit textMessageReceived(QString::fromUtf8(full));
            }
        } else {
            failAndClose(QStringLiteral("Unknown WebSocket data opcode."), 1002);
            return;
        }
    }
}

bool WsClient::sendFrame(quint8 opcode, const QByteArray& payload) {
    if (m_socket->state() != QAbstractSocket::ConnectedState) return false;

    const quint64 len = quint64(payload.size());
    QByteArray frame;
    frame.reserve(14 + payload.size());
    frame.append(char(0x80u | (opcode & 0x0Fu)));

    if (len < 126) {
        frame.append(char(0x80u | quint8(len)));
    } else if (len <= 0xFFFFu) {
        frame.append(char(0x80u | 126u));
        char ext[2];
        qToBigEndian<quint16>(quint16(len), ext);
        frame.append(ext, 2);
    } else {
        frame.append(char(0x80u | 127u));
        char ext[8];
        qToBigEndian<quint64>(len, ext);
        frame.append(ext, 8);
    }

    const QByteArray mask = randomBytes(4);
    frame.append(mask);

    const qsizetype offset = frame.size();
    frame.resize(offset + payload.size());
    for (qsizetype i = 0; i < payload.size(); ++i) {
        frame[offset + i] = char(quint8(payload[i]) ^ quint8(mask[i & 3]));
    }

    return m_socket->write(frame) == frame.size();
}

void WsClient::failAndClose(const QString& message, int closeCode) {
    m_handshakeTimer.stop();
    if (m_closeEmitted) return;
    m_state = State::Closed;
    m_closeEmitted = true;
    m_socket->abort();
    emit errorOccurred(message);
    emit closed(closeCode, message);
}

void WsClient::finishClosed(int code, const QString& reason) {
    m_handshakeTimer.stop();
    if (m_closeEmitted) return;
    m_state = State::Closed;
    m_closeEmitted = true;
    emit closed(code, reason);
}

}  // namespace wb
