// WebSocket room transport bridging WsClient, Clerk token refresh, outbox dedup, cursor throttling, and reconnects.
#pragma once
#include "LiveSession.h"
#include "WsClient.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>

namespace wb {

class LiveClient final : public ILiveTransport {
    Q_OBJECT
public:
    using TokenProvider = std::function<void(bool forceRefresh, std::function<void(QString token, CloudError)>)>;

    explicit LiveClient(QUrl wsBaseUrl, QString roomCode, TokenProvider tokenProvider, QObject* parent = nullptr);
    ~LiveClient() override;

    void setCursorThrottleMs(int ms) { m_cursorThrottleMs = ms; }
    void setPingIntervalMs(int ms) { m_pingIntervalMs = ms; if (m_pingTimer.isActive()) m_pingTimer.start(ms); }
    void setBaseReconnectMs(int ms) { m_baseReconnectMs = ms; }

    // Connects to the room and invokes cb once the initial welcome frame arrives (or fails with CloudError).
    void connectInitial(std::function<void(LiveWelcomeMsg, CloudError)> cb);

    // ILiveTransport
    void sendOp(const LiveOp& op) override;
    void sendCursor(QPointF boardPos, ToolId tool) override;
    void sendLiveInk(const LiveInkChunk& chunk) override;
    void sendLivePreview(const LivePreviewUpdate& preview) override;
    void setZoomHint(double zoom) override;
    void sendLockAcquire(ObjectId id) override;
    void sendLockRelease(ObjectId id) override;
    void sendHostControl(LiveHostAction action, std::optional<bool> value = std::nullopt,
                         const QString& userId = {}) override;
    void disconnectTransport() override;

    qint64 lastSeq() const { return m_lastSeq; }
    qsizetype pendingOutboxCount() const { return m_outbox.size(); }

private:
    void startConnect(bool forceTokenRefresh);
    void onWsConnected();
    void onWsBinaryMessage(const QByteArray& payload);
    void onWsHttpRejected(int statusCode, const QByteArray& body);
    void onWsClosed(int code, const QString& reason);
    void flushOutbox();
    void flushPendingCursor();
    void scheduleReconnect();
    void finishInitialFailure(const CloudError& err);
    static CloudError mapCloseCodeError(int code, const QString& reason);

    QUrl m_wsBaseUrl;
    QString m_roomCode;
    TokenProvider m_tokenProvider;
    WsClient* m_ws = nullptr;

    std::function<void(LiveWelcomeMsg, CloudError)> m_initialCb;
    bool m_welcomedOnce = false;
    bool m_disconnectedByUser = false;
    bool m_roomEnded = false;
    bool m_retriedAuth = false;
    qint64 m_lastSeq = 0;

    QVector<LiveOp> m_outbox;

    // Cursor throttling (~100 ms with full path and > 4 screen px movement)
    int m_cursorThrottleMs = 100;
    double m_zoomHint = 1.0;
    QElapsedTimer m_cursorElapsed;
    QTimer m_cursorFlushTimer;
    bool m_hasPendingCursor = false;
    QPointF m_pendingCursorPos;
    ToolId m_pendingCursorTool = ToolId::Select;
    QVector<QPointF> m_pendingCursorPath;
    bool m_hasSentCursor = false;
    QPointF m_lastSentCursorPos;
    ToolId m_lastSentCursorTool = ToolId::Select;

    // Ping & reconnect backoff
    int m_pingIntervalMs = 20'000;
    int m_baseReconnectMs = 500;
    int m_reconnectAttempt = 0;
    QTimer m_pingTimer;
    QTimer m_reconnectTimer;
};

}  // namespace wb
