// Self-contained RFC 6455 WebSocket client over QSslSocket (Schannel TLS for wss://, plain TCP for ws://).
#pragma once
#include <QByteArray>
#include <QMap>
#include <QObject>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>

namespace wb {

class WsClient : public QObject {
    Q_OBJECT
public:
    enum class State : quint8 { Closed, Connecting, Handshaking, Open, Closing };

    explicit WsClient(QObject* parent = nullptr);
    ~WsClient() override;

    State state() const { return m_state; }
    bool isOpen() const { return m_state == State::Open; }
    void setMaxMessageBytes(qsizetype maxBytes) { m_maxMessageBytes = maxBytes; }
    void setHandshakeTimeoutMs(int ms) { m_handshakeTimeoutMs = ms; }

    void connectToUrl(const QUrl& url, const QMap<QByteArray, QByteArray>& extraHeaders = {});
    bool sendBinary(const QByteArray& payload);
    bool sendText(const QString& text);
    bool sendPing(const QByteArray& payload = {});
    void close(quint16 code = 1000, const QString& reason = {});
    void abort();

signals:
    void connected();
    void binaryMessageReceived(const QByteArray& payload);
    void textMessageReceived(const QString& text);
    void pongReceived(const QByteArray& payload);
    void httpRejected(int statusCode, const QByteArray& body);
    void closed(int code, const QString& reason);
    void errorOccurred(const QString& message);

private:
    void sendHandshake();
    void onReadyRead();
    void processHandshake();
    void processFrames();
    bool sendFrame(quint8 opcode, const QByteArray& payload);
    void failAndClose(const QString& message, int closeCode = 1006);
    void finishClosed(int code, const QString& reason);

    QSslSocket* m_socket = nullptr;
    QTimer m_handshakeTimer;
    State m_state = State::Closed;
    QUrl m_url;
    QMap<QByteArray, QByteArray> m_extraHeaders;
    QByteArray m_expectedAccept;
    QByteArray m_buffer;
    QByteArray m_fragBuffer;
    quint8 m_fragOpcode = 0;
    qsizetype m_maxMessageBytes = 512 * 1024;
    int m_handshakeTimeoutMs = 15'000;
    bool m_closeEmitted = false;
};

}  // namespace wb
