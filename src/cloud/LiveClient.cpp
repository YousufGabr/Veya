#include "LiveClient.h"
#include <QDateTime>
#include <QPointer>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

namespace wb {
namespace {

constexpr double MinCursorDeltaPx = 4.0;
constexpr int MaxReconnectMs = 15'000;
constexpr qsizetype MaxOutboxOps = 500;

}  // namespace

LiveClient::LiveClient(QUrl wsBaseUrl, QString roomCode, TokenProvider tokenProvider, QObject* parent)
    : ILiveTransport(parent)
    , m_wsBaseUrl(std::move(wsBaseUrl))
    , m_roomCode(std::move(roomCode))
    , m_tokenProvider(std::move(tokenProvider))
    , m_ws(new WsClient(this)) {
    m_ws->setMaxMessageBytes(MaxLiveWsMsgBytes);

    connect(m_ws, &WsClient::connected, this, &LiveClient::onWsConnected);
    connect(m_ws, &WsClient::binaryMessageReceived, this, &LiveClient::onWsBinaryMessage);
    connect(m_ws, &WsClient::httpRejected, this, &LiveClient::onWsHttpRejected);
    connect(m_ws, &WsClient::closed, this, &LiveClient::onWsClosed);

    m_cursorFlushTimer.setSingleShot(true);
    connect(&m_cursorFlushTimer, &QTimer::timeout, this, &LiveClient::flushPendingCursor);

    connect(&m_pingTimer, &QTimer::timeout, this, [this] {
        if (m_ws && m_ws->isOpen()) {
            // Use RFC 6455 control ping so Cloudflare answers at the edge with 0 DO wakeups / 0 requests.
            m_ws->sendPing();
        }
    });

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this] {
        if (!m_disconnectedByUser && !m_roomEnded) {
            startConnect(false);
        }
    });
}

LiveClient::~LiveClient() {
    m_disconnectedByUser = true;
    m_pingTimer.stop();
    m_reconnectTimer.stop();
    m_cursorFlushTimer.stop();
    if (m_ws) {
        m_ws->disconnect(this);
        m_ws->abort();
    }
}

void LiveClient::connectInitial(std::function<void(LiveWelcomeMsg, CloudError)> cb) {
    m_initialCb = std::move(cb);
    m_disconnectedByUser = false;
    m_roomEnded = false;
    m_retriedAuth = false;
    startConnect(false);
}

void LiveClient::startConnect(bool forceTokenRefresh) {
    if (m_disconnectedByUser || m_roomEnded) return;
    emit connectionStateChanged(m_welcomedOnce ? LiveConnectionState::Reconnecting
                                               : LiveConnectionState::Connecting);

    if (!m_tokenProvider) {
        finishInitialFailure({CloudErrorCode::Unauthorized, QStringLiteral("Sign-in required.")});
        return;
    }

    const QPointer<LiveClient> self(this);
    m_tokenProvider(forceTokenRefresh, [self](QString token, CloudError err) {
        if (!self || self->m_disconnectedByUser || self->m_roomEnded) return;
        if (err || token.isEmpty()) {
            if (!self->m_welcomedOnce) {
                self->finishInitialFailure(err ? err
                                               : CloudError{CloudErrorCode::Unauthorized,
                                                            QStringLiteral("Sign-in required.")});
            } else {
                self->scheduleReconnect();
            }
            return;
        }

        QUrl url = self->m_wsBaseUrl;
        if (self->m_welcomedOnce) {
            QUrlQuery q(url);
            q.removeAllQueryItems(QStringLiteral("sinceSeq"));
            q.addQueryItem(QStringLiteral("sinceSeq"), QString::number(self->m_lastSeq));
            url.setQuery(q);
        }

        QMap<QByteArray, QByteArray> headers;
        headers.insert(QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + token.toUtf8());
        self->m_ws->connectToUrl(url, headers);
    });
}

void LiveClient::onWsConnected() {
    m_retriedAuth = false;
    m_reconnectAttempt = 0;
    m_pingTimer.start(m_pingIntervalMs);
}

void LiveClient::onWsBinaryMessage(const QByteArray& payload) {
    const auto decoded = decodeLiveServerMessage(payload);
    if (!decoded) return;

    const LiveServerMsg& msg = *decoded.value;
    if (const auto* w = std::get_if<LiveWelcomeMsg>(&msg)) {
        m_lastSeq = w->seq;
        if (!m_welcomedOnce) {
            m_welcomedOnce = true;
            auto cb = std::exchange(m_initialCb, {});
            if (cb) cb(*w, {});
        } else {
            emit serverMessageReceived(msg);
        }
        emit connectionStateChanged(LiveConnectionState::Connected);
        flushOutbox();
        return;
    }

    if (const auto* ack = std::get_if<LiveAckMsg>(&msg)) {
        if (ack->seq > m_lastSeq) m_lastSeq = ack->seq;
        m_outbox.removeIf([&](const LiveOp& o) { return o.clientOpId == ack->clientOpId; });
    } else if (const auto* op = std::get_if<LiveOpMsg>(&msg)) {
        if (op->op.seq > m_lastSeq) m_lastSeq = op->op.seq;
    } else if (const auto* err = std::get_if<LiveErrorMsg>(&msg)) {
        if (!err->clientOpId.isEmpty()) {
            m_outbox.removeIf([&](const LiveOp& o) { return o.clientOpId == err->clientOpId; });
        }
    } else if (std::holds_alternative<LiveRoomEndedMsg>(msg)) {
        m_roomEnded = true;
        m_pingTimer.stop();
        m_reconnectTimer.stop();
        m_outbox.clear();
    }

    emit serverMessageReceived(msg);
}

void LiveClient::onWsHttpRejected(int statusCode, const QByteArray&) {
    m_pingTimer.stop();
    if (statusCode == 401 && !m_retriedAuth) {
        m_retriedAuth = true;
        startConnect(true);
        return;
    }

    CloudError err;
    if (statusCode == 401) {
        err = {CloudErrorCode::Unauthorized, QStringLiteral("Your sign-in session expired.")};
    } else if (statusCode == 403) {
        err = {CloudErrorCode::Forbidden, QStringLiteral("Access to this live room was denied.")};
    } else if (statusCode == 404) {
        err = {CloudErrorCode::NotFound, QStringLiteral("Live room not found.")};
    } else if (statusCode == 429) {
        err = {CloudErrorCode::RateLimited, QStringLiteral("Too many attempts. Please wait a moment.")};
    } else {
        err = {CloudErrorCode::ServerError, QStringLiteral("Could not join live room (HTTP %1).").arg(statusCode)};
    }

    if (!m_welcomedOnce) {
        finishInitialFailure(err);
    } else if (statusCode == 403 || statusCode == 404) {
        emit closedWithError(statusCode == 403 ? LiveCloseForbidden : LiveCloseNotFound, err.message);
    } else {
        scheduleReconnect();
    }
}

void LiveClient::onWsClosed(int code, const QString& reason) {
    m_pingTimer.stop();
    if (m_disconnectedByUser || m_roomEnded) return;

    if (code == LiveCloseUnauthorized && !m_retriedAuth) {
        m_retriedAuth = true;
        startConnect(true);
        return;
    }

    const bool fatalCode = (code == LiveCloseForbidden || code == LiveCloseNotFound
                            || code == LiveCloseRoomFull || code == LiveCloseReplaced);
    if (!m_welcomedOnce) {
        finishInitialFailure(mapCloseCodeError(code, reason));
        return;
    }

    if (fatalCode) {
        m_disconnectedByUser = true;
        emit closedWithError(code, mapCloseCodeError(code, reason).message);
        return;
    }

    if (code == LiveCloseRateLimited) {
        emit closedWithError(code, QStringLiteral("Rate limit or daily room quota reached. Reconnecting shortly…"));
    }
    scheduleReconnect();
}

void LiveClient::sendOp(const LiveOp& op) {
    if (m_disconnectedByUser || m_roomEnded) return;
    if (m_outbox.size() >= MaxOutboxOps) m_outbox.removeFirst();
    m_outbox.append(op);
    if (m_ws && m_ws->isOpen()) {
        m_ws->sendBinary(encodeLiveOp(op));
    }
}

void LiveClient::setZoomHint(double zoom) {
    if (std::isfinite(zoom) && zoom > 0.0) {
        m_zoomHint = std::clamp(zoom, MinZoom, MaxZoom);
    }
}

void LiveClient::sendCursor(QPointF boardPos, ToolId tool) {
    if (m_disconnectedByUser || m_roomEnded || !m_ws || !m_ws->isOpen()) return;
    const bool hasRef = !m_pendingCursorPath.isEmpty() || m_hasSentCursor;
    const ToolId refTool = m_hasPendingCursor ? m_pendingCursorTool : m_lastSentCursorTool;
    const QPointF refPos = !m_pendingCursorPath.isEmpty() ? m_pendingCursorPath.last() : m_lastSentCursorPos;
    if (hasRef && tool == refTool) {
        const double dx = boardPos.x() - refPos.x();
        const double dy = boardPos.y() - refPos.y();
        const double minDeltaBoard = MinCursorDeltaPx / m_zoomHint;
        if (std::hypot(dx, dy) < minDeltaBoard) return;
    }

    m_pendingCursorPath.append(boardPos);
    if (m_pendingCursorPath.size() > MaxLiveCursorPathPoints) {
        QVector<QPointF> compacted;
        compacted.reserve(MaxLiveCursorPathPoints);
        const qsizetype lastIdx = m_pendingCursorPath.size() - 1;
        for (qsizetype i = 0; i < MaxLiveCursorPathPoints; ++i) {
            const qsizetype src = (i * lastIdx) / (MaxLiveCursorPathPoints - 1);
            compacted.append(m_pendingCursorPath[src]);
        }
        m_pendingCursorPath = std::move(compacted);
    }

    m_pendingCursorPos = boardPos;
    m_pendingCursorTool = tool;
    m_hasPendingCursor = true;

    if (!m_cursorElapsed.isValid() || m_cursorElapsed.elapsed() >= m_cursorThrottleMs) {
        flushPendingCursor();
    } else if (!m_cursorFlushTimer.isActive()) {
        const int waitMs = std::max(1, m_cursorThrottleMs - int(m_cursorElapsed.elapsed()));
        m_cursorFlushTimer.start(waitMs);
    }
}

void LiveClient::sendLiveInk(const LiveInkChunk& chunk) {
    if (m_disconnectedByUser || m_roomEnded || !m_ws || !m_ws->isOpen()) return;
    if (!chunk.done) {                      // the others take the pointer from the end of the ink
        m_hasPendingCursor = false;
        m_pendingCursorPath.clear();
        m_cursorFlushTimer.stop();
        m_cursorElapsed.restart();
    }
    m_ws->sendBinary(encodeLiveInk(chunk));
}

void LiveClient::sendLivePreview(const LivePreviewUpdate& preview) {
    if (m_disconnectedByUser || m_roomEnded || !m_ws || !m_ws->isOpen()) return;
    m_ws->sendBinary(encodeLivePreview(preview));
}

void LiveClient::flushPendingCursor() {
    if (!m_hasPendingCursor || !m_ws || !m_ws->isOpen() || m_disconnectedByUser || m_roomEnded) {
        m_hasPendingCursor = false;
        m_pendingCursorPath.clear();
        return;
    }
    const QVector<QPointF> path = std::exchange(m_pendingCursorPath, {});
    m_hasPendingCursor = false;
    m_lastSentCursorPos = m_pendingCursorPos;
    m_lastSentCursorTool = m_pendingCursorTool;
    m_hasSentCursor = true;
    m_cursorElapsed.restart();
    m_ws->sendBinary(encodeLiveCursor(m_pendingCursorPos, m_pendingCursorTool, path));
}

void LiveClient::sendLockAcquire(ObjectId id) {
    if (m_ws && m_ws->isOpen() && !m_disconnectedByUser && !m_roomEnded) {
        m_ws->sendBinary(encodeLiveLockAcquire(id));
    }
}

void LiveClient::sendLockRelease(ObjectId id) {
    if (m_ws && m_ws->isOpen() && !m_disconnectedByUser && !m_roomEnded) {
        m_ws->sendBinary(encodeLiveLockRelease(id));
    }
}

void LiveClient::sendHostControl(LiveHostAction action, std::optional<bool> value, const QString& userId) {
    if (m_ws && m_ws->isOpen() && !m_disconnectedByUser && !m_roomEnded) {
        m_ws->sendBinary(encodeLiveHostControl(action, value, userId));
    }
}

void LiveClient::disconnectTransport() {
    m_disconnectedByUser = true;
    m_pingTimer.stop();
    m_reconnectTimer.stop();
    m_cursorFlushTimer.stop();
    m_hasPendingCursor = false;
    m_pendingCursorPath.clear();
    if (m_ws) {
        m_ws->close(1000, QStringLiteral("Left room"));
    }
}

void LiveClient::flushOutbox() {
    if (!m_ws || !m_ws->isOpen()) return;
    for (const LiveOp& op : std::as_const(m_outbox)) {
        m_ws->sendBinary(encodeLiveOp(op));
    }
}

void LiveClient::scheduleReconnect() {
    if (m_disconnectedByUser || m_roomEnded) return;
    emit connectionStateChanged(LiveConnectionState::Reconnecting);
    const int shift = std::min(m_reconnectAttempt, 5);
    const int delay = std::min(MaxReconnectMs, m_baseReconnectMs * (1 << shift));
    ++m_reconnectAttempt;
    m_reconnectTimer.start(delay);
}

void LiveClient::finishInitialFailure(const CloudError& err) {
    m_disconnectedByUser = true;
    m_pingTimer.stop();
    m_reconnectTimer.stop();
    auto cb = std::exchange(m_initialCb, {});
    if (cb) cb({}, err);
}

CloudError LiveClient::mapCloseCodeError(int code, const QString& reason) {
    switch (code) {
    case LiveCloseUnauthorized:
        return {CloudErrorCode::Unauthorized, QStringLiteral("Your sign-in session expired.")};
    case LiveCloseForbidden:
        return {CloudErrorCode::Forbidden,
                reason.isEmpty() ? QStringLiteral("You do not have access to this live room.") : reason};
    case LiveCloseNotFound:
        return {CloudErrorCode::NotFound,
                reason.isEmpty() ? QStringLiteral("Live room not found or has ended.") : reason};
    case LiveCloseRoomFull:
        return {CloudErrorCode::QuotaExceeded, QStringLiteral("This live room is full. Try again later.")};
    case LiveCloseReplaced:
        return {CloudErrorCode::Conflict, QStringLiteral("Opened this live room on another device.")};
    case LiveCloseRateLimited:
        return {CloudErrorCode::RateLimited, QStringLiteral("Rate limit or daily room quota reached.")};
    default:
        return {CloudErrorCode::Offline,
                reason.isEmpty() ? QStringLiteral("Could not connect to the live room.") : reason};
    }
}

}  // namespace wb
