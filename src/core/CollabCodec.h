// Binary CBOR wire codec for Live Rooms, mirroring server/src/collab/protocol.ts.
#pragma once
#include "Cloud.h"
#include <variant>

namespace wb {

inline constexpr int LiveCloseUnauthorized = 4001;
inline constexpr int LiveCloseForbidden = 4003;
inline constexpr int LiveCloseNotFound = 4004;
inline constexpr int LiveCloseRoomFull = 4008;
inline constexpr int LiveCloseReplaced = 4009;
inline constexpr int LiveCloseRateLimited = 4029;

inline constexpr qsizetype MaxLiveWsMsgBytes = 512 * 1024;
inline constexpr qsizetype MaxLiveChangesPerOp = 2000;
inline constexpr qsizetype MaxLiveAssetsPerOp = 200;
inline constexpr qsizetype MaxLiveStyleBytes = 1024;
inline constexpr qsizetype MaxLiveTitleChars = 120;
inline constexpr qsizetype MaxLiveObjectCborBytes = 256 * 1024;
inline constexpr qsizetype MaxLiveInkBytes = 60'000;
inline constexpr qsizetype MaxLiveCursorPathPoints = 32;
inline constexpr qsizetype MaxLiveCursorPathBytes = MaxLiveCursorPathPoints * 16;
inline constexpr qsizetype MaxLivePreviewObjects = 50;
inline constexpr qsizetype MaxLivePreviewTotalBytes = 131'072;
inline constexpr qsizetype MaxLivePreviewIds = 500;
inline constexpr qsizetype MaxLiveBannedUsers = 1000;

// ---- Server -> Client decoded message types ----

struct LiveWelcomeMsg {
    QString code;
    QString sessionId;
    QString userId;
    QString hostUserId;
    QRgb color = 0xff2563eb;
    qint64 seq = 0;
    QString title;
    QByteArray styleCbor;
    bool readOnly = true;
    bool locked = false;
    QVector<LivePeer> peers;
    QVector<LiveLockState> locks;
    QVector<ShareAssetMeta> assets;
    bool catchUp = false;
    QVector<LiveObjectBlob> objects;
    QVector<LiveOp> ops;
};

struct LiveAckMsg {
    QString clientOpId;
    qint64 seq = 0;
};

struct LiveOpMsg {
    LiveOp op;
};

struct LiveCursorMsg {
    LiveCursor cursor;
};

struct LiveInkMsg {
    LiveInkChunk chunk;
};

struct LivePreviewMsg {
    LivePreviewUpdate preview;
};

struct LivePresenceMsg {
    bool joined = false;
    LivePeer peer;
};

struct LiveLockStateMsg {
    LiveLockState lock;
};

struct LiveRoomSettingsMsg {
    bool readOnly = true;
    bool locked = false;
    QString title;
};

struct LiveUserAccessMsg {
    QString userId;
    LiveAccess access = LiveAccess::Room;
};

struct LiveBanListMsg {        // only the host gets it
    QVector<LiveBannedUser> users;
};

struct LiveRoomEndedMsg {
    QString reason;  // "host_ended" | "expired"
    qint64 assetGraceUntil = 0;
};

struct LiveAssetReadyMsg {
    ShareAssetMeta asset;
};

struct LiveErrorMsg {
    QString code;
    QString message;
    QString clientOpId;
};

struct LivePongMsg {
    qint64 ts = 0;
};

using LiveServerMsg = std::variant<
    LiveWelcomeMsg,
    LiveAckMsg,
    LiveOpMsg,
    LiveCursorMsg,
    LiveInkMsg,
    LivePreviewMsg,
    LivePresenceMsg,
    LiveLockStateMsg,
    LiveRoomSettingsMsg,
    LiveUserAccessMsg,
    LiveBanListMsg,
    LiveRoomEndedMsg,
    LiveAssetReadyMsg,
    LiveErrorMsg,
    LivePongMsg>;

enum class LiveHostAction : quint8 {
    SetReadOnly,
    SetLocked,
    KickUser,
    BanUser,
    UnbanUser,
    SetUserReadOnly,
    EndRoom
};

// Client -> Server encoders
QByteArray encodeLiveHello(const QString& clientVersion,
                           std::optional<qint64> sinceSeq = std::nullopt,
                           const QString& deviceName = {});
QByteArray encodeLiveOp(const LiveOp& op);
QByteArray encodeLiveCursor(QPointF boardPos, ToolId tool, const QVector<QPointF>& path = {});
QByteArray encodeLiveInk(const LiveInkChunk& chunk);
QByteArray encodeLivePreview(const LivePreviewUpdate& preview);
QByteArray encodeLiveLockAcquire(ObjectId id);
QByteArray encodeLiveLockRelease(ObjectId id);
QByteArray encodeLiveHostControl(LiveHostAction action,
                                 std::optional<bool> value = std::nullopt,
                                 const QString& userId = {});
QByteArray encodeLivePing(qint64 ts);

// Server -> Client encoder (useful for fakes and tests) and hostile-input decoder
QByteArray encodeLiveServerMessage(const LiveServerMsg& msg);
Result<LiveServerMsg> decodeLiveServerMessage(const QByteArray& bytes,
                                              qsizetype maxBytes = MaxLiveWsMsgBytes);

// Helpers converting between Document Command and LiveOp wire deltas
LiveOp commandToLiveOp(const Command& delta,
                       const QString& clientOpId,
                       const std::optional<QString>& title = std::nullopt,
                       const QVector<ShareAssetMeta>& addedAssets = {});
Result<Command> liveOpToCommand(const LiveOp& op);

}  // namespace wb
