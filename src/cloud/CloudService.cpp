#include "CloudService.h"
#include "Branding.h"
#include "CollabCodec.h"
#include "ExifStrip.h"
#include "LiveAssetStore.h"
#include "LiveClient.h"
#include "LiveSession.h"
#include "PreviewSession.h"
#include "ShareCodec.h"
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QSaveFile>
#include <algorithm>

namespace wb {
namespace {

QString trimTrailingSlash(QString s) {
    s = s.trimmed();
    while (s.endsWith(u'/')) {
        s.chop(1);
    }
    return s;
}

QByteArray encodePng(const QImage& img) {
    if (img.isNull()) return {};
    QByteArray out;
    QBuffer buf(&out);
    if (!buf.open(QIODevice::WriteOnly)) return {};
    if (!img.save(&buf, "PNG")) return {};
    return out;
}

GroupRole parseRole(const QString& s) {
    if (s == QLatin1String("owner")) return GroupRole::Owner;
    if (s == QLatin1String("admin")) return GroupRole::Admin;
    return GroupRole::Member;
}

QString roleToApiString(GroupRole r) {
    switch (r) {
    case GroupRole::Admin: return QStringLiteral("admin");
    case GroupRole::Member: return QStringLiteral("member");
    case GroupRole::Owner: return QStringLiteral("owner");
    }
    return QStringLiteral("member");
}

QString sortToApiString(BoardSort sort) {
    switch (sort) {
    case BoardSort::Likes: return QStringLiteral("likes");
    case BoardSort::Name: return QStringLiteral("name");
    case BoardSort::Updated: return QStringLiteral("updated");
    }
    return QStringLiteral("updated");
}

qint64 jsonInt64(const QJsonObject& obj, QLatin1String key, qint64 fallback = 0) {
    const QJsonValue v = obj.value(key);
    if (v.isUndefined() || v.isNull()) return fallback;
    return v.toInteger(fallback);
}

CloudUser parseUser(const QJsonObject& o) {
    CloudUser u;
    u.id = o.value(QLatin1String("id")).toString();
    u.displayName = o.value(QLatin1String("displayName")).toString();
    u.email = o.value(QLatin1String("email")).toString();
    u.avatarUrl = QUrl(o.value(QLatin1String("avatarUrl")).toString());
    u.storageUsedBytes = jsonInt64(o, QLatin1String("storageUsedBytes"));
    u.storageLimitBytes = jsonInt64(o, QLatin1String("storageLimitBytes"));
    u.maxBoardBytes = jsonInt64(o, QLatin1String("maxBoardBytes"));
    return u;
}

CloudGroup parseGroup(const QJsonObject& o) {
    CloudGroup g;
    g.id = o.value(QLatin1String("id")).toString();
    g.name = o.value(QLatin1String("name")).toString();
    g.ownerId = o.value(QLatin1String("ownerId")).toString();
    g.myRole = parseRole(o.value(QLatin1String("myRole")).toString());
    g.memberCount = o.value(QLatin1String("memberCount")).toInt();
    g.boardCount = o.value(QLatin1String("boardCount")).toInt();
    g.createdAt = jsonInt64(o, QLatin1String("createdAt"));
    g.updatedAt = jsonInt64(o, QLatin1String("updatedAt"));
    return g;
}

GroupMember parseMember(const QJsonObject& o) {
    GroupMember m;
    m.userId = o.value(QLatin1String("userId")).toString();
    m.displayName = o.value(QLatin1String("displayName")).toString();
    m.avatarUrl = QUrl(o.value(QLatin1String("avatarUrl")).toString());
    m.role = parseRole(o.value(QLatin1String("role")).toString());
    m.joinedAt = jsonInt64(o, QLatin1String("joinedAt"));
    return m;
}

GroupInvite parseInvite(const QJsonObject& o) {
    GroupInvite inv;
    inv.code = o.value(QLatin1String("code")).toString();
    inv.groupId = o.value(QLatin1String("groupId")).toString();
    inv.joinUrl = o.value(QLatin1String("joinUrl")).toString();
    inv.expiresAt = jsonInt64(o, QLatin1String("expiresAt"));
    inv.maxUses = o.value(QLatin1String("maxUses")).toInt();
    inv.usedCount = o.value(QLatin1String("usedCount")).toInt();
    return inv;
}

SharedBoard parseSharedBoard(const QJsonObject& o) {
    SharedBoard b;
    b.id = o.value(QLatin1String("id")).toString();
    b.groupId = o.value(QLatin1String("groupId")).toString();
    b.ownerId = o.value(QLatin1String("ownerId")).toString();
    b.ownerName = o.value(QLatin1String("ownerName")).toString();
    b.sourceBoardId = o.value(QLatin1String("sourceBoardId")).toString();
    b.title = o.value(QLatin1String("title")).toString();
    b.ownerAvatarUrl = QUrl(o.value(QLatin1String("ownerAvatarUrl")).toString());
    const QJsonValue thumbVal = o.value(QLatin1String("thumbnailUrl"));
    if (thumbVal.isString() && !thumbVal.toString().isEmpty()) {
        b.thumbnailUrl = QUrl(thumbVal.toString());
    }
    b.version = o.value(QLatin1String("version")).toInt(1);
    b.likeCount = o.value(QLatin1String("likeCount")).toInt();
    b.sizeBytes = jsonInt64(o, QLatin1String("sizeBytes"));
    b.createdAt = jsonInt64(o, QLatin1String("createdAt"));
    b.updatedAt = jsonInt64(o, QLatin1String("updatedAt"));
    b.likedByMe = o.value(QLatin1String("likedByMe")).toBool();
    return b;
}

BoardLiker parseLiker(const QJsonObject& o) {
    BoardLiker l;
    l.userId = o.value(QLatin1String("userId")).toString();
    l.displayName = o.value(QLatin1String("displayName")).toString();
    l.avatarUrl = QUrl(o.value(QLatin1String("avatarUrl")).toString());
    l.likedAt = jsonInt64(o, QLatin1String("likedAt"));
    return l;
}

CloudErrorCode parseServerErrorCode(const QString& code) {
    if (code == QLatin1String("unauthorized")) return CloudErrorCode::Unauthorized;
    if (code == QLatin1String("forbidden")) return CloudErrorCode::Forbidden;
    if (code == QLatin1String("not_found")) return CloudErrorCode::NotFound;
    if (code == QLatin1String("conflict")) return CloudErrorCode::Conflict;
    if (code == QLatin1String("quota_exceeded")) return CloudErrorCode::QuotaExceeded;
    if (code == QLatin1String("too_large")) return CloudErrorCode::TooLarge;
    if (code == QLatin1String("invalid_data")) return CloudErrorCode::InvalidData;
    if (code == QLatin1String("rate_limited")) return CloudErrorCode::RateLimited;
    if (code == QLatin1String("server_error")) return CloudErrorCode::ServerError;
    return CloudErrorCode::None;
}

}  // namespace

CloudConfig CloudConfig::fromEnvironment() {
    CloudConfig cfg;
    const QString envApi = qEnvironmentVariable("WB_API_URL");
    cfg.apiBaseUrl = trimTrailingSlash(envApi.isEmpty() ? QStringLiteral(WB_CLOUD_API_URL) : envApi);
    cfg.clerk = ClerkConfig::fromEnvironment();
    cfg.linkStorePath = qEnvironmentVariable("WB_CLOUD_LINKS_PATH");
    return cfg;
}

CloudService::CloudService(CloudConfig config, QObject* parent)
    : ICloudService(parent)
    , m_config(std::move(config))
    , m_nam(new QNetworkAccessManager(this))
    , m_credentials(std::make_unique<CredentialStore>(m_config.credentialTarget, m_config.portableOverride))
    , m_auth(std::make_unique<ClerkAuth>(m_nam, m_credentials.get(), m_config.clerk, this))
    , m_links(std::make_unique<LinkStore>(m_config.linkStorePath))
    , m_transfers(std::make_unique<TransferManager>(m_nam, m_config.cacheDir, m_config.cacheLimitBytes, this)) {
    // Zero network calls on construction/startup.
    if (m_auth->hasSession()) {
        loadCachedProfile();
    }
    connect(m_auth.get(), &ClerkAuth::authStateChanged, this, [this]() {
        if (!m_auth->hasSession()) {
            m_currentUser.reset();
            clearCachedProfile();
        }
        emit authChanged();
    });
    connect(m_auth.get(), &ClerkAuth::signInSucceeded, this, [this]() {
        refreshProfile(nullptr);
    });
    connect(m_auth.get(), &ClerkAuth::signInFailed, this, [this](CloudError err) {
        emit signInFailed(std::move(err));
    });
    connect(m_auth.get(), &ClerkAuth::signInCancelled, this, [this]() {
        emit signInFailed({CloudErrorCode::Cancelled, QStringLiteral("Sign-in cancelled.")});
    });
}

CloudService::~CloudService() {
    for (auto& r : m_transferApiReplies) {
        if (r) {
            r->disconnect(this);
            r->abort();
            r->deleteLater();
        }
    }
    m_transferApiReplies.clear();
}

bool CloudService::configured() const {
    return m_config.isConfigured();
}

bool CloudService::signedIn() const {
    return m_config.isConfigured() && m_auth->hasSession();
}

std::optional<CloudUser> CloudService::currentUser() const {
    return m_currentUser;
}

void CloudService::signIn() {
    if (!configured()) return;
    m_auth->startSignIn();
}

void CloudService::cancelSignIn() {
    m_auth->cancelSignIn();
}

void CloudService::signOut() {
    m_currentUser.reset();
    clearCachedProfile();
    m_auth->signOut();
}

QString CloudService::profileCachePath() const {
    return QFileInfo(m_links->filePath()).dir().filePath(QStringLiteral("cloud-profile.json"));
}

void CloudService::loadCachedProfile() {
    QFile file(profileCachePath());
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return;
    CloudUser u = parseUser(doc.object());
    if (!u.id.isEmpty() || !u.displayName.isEmpty()) {
        m_currentUser = std::move(u);
    }
}

void CloudService::saveCachedProfile() const {
    if (!m_currentUser.has_value()) return;
    const QString path = profileCachePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject obj;
    obj.insert(QLatin1String("id"), m_currentUser->id);
    obj.insert(QLatin1String("displayName"), m_currentUser->displayName);
    obj.insert(QLatin1String("email"), m_currentUser->email);
    obj.insert(QLatin1String("avatarUrl"), m_currentUser->avatarUrl.toString());
    obj.insert(QLatin1String("storageUsedBytes"), m_currentUser->storageUsedBytes);
    obj.insert(QLatin1String("storageLimitBytes"), m_currentUser->storageLimitBytes);
    obj.insert(QLatin1String("maxBoardBytes"), m_currentUser->maxBoardBytes);

    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) return;
    const QByteArray json = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (out.write(json) != json.size()) {
        out.cancelWriting();
        return;
    }
    out.commit();
}

void CloudService::clearCachedProfile() const {
    const QString path = profileCachePath();
    if (QFile::exists(path)) {
        QFile::remove(path);
    }
}

QString CloudService::encodeSegment(const QString& raw) {
    return QString::fromLatin1(QUrl::toPercentEncoding(raw));
}

QString CloudService::cleanInviteCode(const QString& raw) {
    QString code = raw.trimmed();
    static const QString prefix = QStringLiteral("whiteboard://join/");
    if (code.startsWith(prefix, Qt::CaseInsensitive)) {
        code = code.mid(prefix.size()).trimmed();
    }
    return code;
}

CloudError CloudService::mapApiError(QNetworkReply* reply, int httpStatus, const QByteArray& body) {
    if (reply->error() == QNetworkReply::OperationCanceledError) {
        return {CloudErrorCode::Cancelled, QStringLiteral("Request cancelled.")};
    }
    if (httpStatus == 0) {
        return {CloudErrorCode::Offline, QStringLiteral("Unable to reach Whiteboard cloud service.")};
    }

    CloudErrorCode code = CloudErrorCode::None;
    QString message;

    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject()) {
        const QJsonObject errObj = doc.object().value(QLatin1String("error")).toObject();
        if (!errObj.isEmpty()) {
            code = parseServerErrorCode(errObj.value(QLatin1String("code")).toString());
            message = errObj.value(QLatin1String("message")).toString();
        }
    }

    if (code == CloudErrorCode::None) {
        switch (httpStatus) {
        case 400: code = CloudErrorCode::InvalidData; break;
        case 401: code = CloudErrorCode::Unauthorized; break;
        case 403: code = CloudErrorCode::Forbidden; break;
        case 404: code = CloudErrorCode::NotFound; break;
        case 409: code = CloudErrorCode::Conflict; break;
        case 413: code = CloudErrorCode::TooLarge; break;
        case 429: code = CloudErrorCode::RateLimited; break;
        default: code = CloudErrorCode::ServerError; break;
        }
    }

    if (message.isEmpty()) {
        message = QStringLiteral("Cloud request failed (HTTP %1).").arg(httpStatus);
    }
    return {code, message};
}

void CloudService::sendApiJson(const QByteArray& method, const QString& path,
                               const QUrlQuery& query, std::optional<QJsonObject> body,
                               JsonCallback cb, bool trackAsTransfer) {
    if (!configured()) {
        if (cb) cb({}, 0, {CloudErrorCode::Offline, QStringLiteral("Online features are not configured.")});
        return;
    }
    if (!signedIn()) {
        if (cb) cb({}, 0, {CloudErrorCode::Unauthorized, QStringLiteral("Sign in required.")});
        return;
    }

    m_auth->ensureAccessToken(false, [this, method, path, query, body = std::move(body),
                                      cb = std::move(cb), trackAsTransfer](QString token, CloudError err) mutable {
        if (err) {
            if (cb) cb({}, 0, err);
            return;
        }
        sendApiJsonWithToken(method, path, query, std::move(body), token, false, std::move(cb), trackAsTransfer);
    });
}

void CloudService::sendApiJsonWithToken(const QByteArray& method, const QString& path,
                                        const QUrlQuery& query, std::optional<QJsonObject> body,
                                        const QString& token, bool alreadyRetried,
                                        JsonCallback cb, bool trackAsTransfer) {
    QUrl url(m_config.apiBaseUrl + path);
    if (!query.isEmpty()) {
        url.setQuery(query);
    }

    QNetworkRequest req(url);
    req.setRawHeader(QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + token.toUtf8());
    req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
    req.setTransferTimeout(30'000);

    QByteArray payload;
    if (body.has_value()) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        payload = QJsonDocument(*body).toJson(QJsonDocument::Compact);
    }

    QNetworkReply* reply = payload.isEmpty()
        ? m_nam->sendCustomRequest(req, method)
        : m_nam->sendCustomRequest(req, method, payload);

    if (trackAsTransfer) {
        m_transferApiReplies.append(reply);
    }

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, method, path, query, body = std::move(body),
             alreadyRetried, cb = std::move(cb), trackAsTransfer]() mutable {
                if (trackAsTransfer) {
                    m_transferApiReplies.removeAll(reply);
                }
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray raw = reply->readAll();
                const QNetworkReply::NetworkError netErr = reply->error();
                const CloudError mappedErr = mapApiError(reply, status, raw);
                reply->deleteLater();

                // Automatic single-flight 401 refresh + single retry.
                if (status == 401 && !alreadyRetried) {
                    m_auth->ensureAccessToken(
                        true, [this, method, path, query, body = std::move(body),
                               cb = std::move(cb), trackAsTransfer](QString refreshedToken, CloudError refreshErr) mutable {
                            if (refreshErr) {
                                if (cb) cb({}, 401, refreshErr);
                                return;
                            }
                            sendApiJsonWithToken(method, path, query, std::move(body),
                                                 refreshedToken, true, std::move(cb), trackAsTransfer);
                        });
                    return;
                }

                if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
                    if (cb) cb({}, status, mappedErr);
                    return;
                }

                if (status == 204 || raw.trimmed().isEmpty()) {
                    if (cb) cb({}, status, {});
                    return;
                }

                QJsonParseError parseErr{};
                const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseErr);
                if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
                    if (cb) cb({}, status, {CloudErrorCode::InvalidData, QStringLiteral("Invalid JSON response from server.")});
                    return;
                }
                if (cb) cb(doc.object(), status, {});
            });
}

void CloudService::checkHealth(std::function<void(bool, QString, CloudError)> cb) {
    if (!configured()) {
        if (cb) cb(false, {}, {CloudErrorCode::Offline, QStringLiteral("Online features are not configured.")});
        return;
    }
    QNetworkRequest req(QUrl(m_config.apiBaseUrl + QStringLiteral("/v1/health")));
    req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
    req.setTransferTimeout(15'000);
    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const CloudError mapped = mapApiError(reply, status, raw);
        reply->deleteLater();
        if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
            if (cb) cb(false, {}, mapped);
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        if (cb) cb(obj.value(QLatin1String("ok")).toBool(), obj.value(QLatin1String("version")).toString(), {});
    });
}

void CloudService::refreshProfile(std::function<void(CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("GET"), QStringLiteral("/v1/me"), {}, std::nullopt,
                [this, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb(err);
                        return;
                    }
                    const QJsonObject userObj = obj.value(QLatin1String("user")).toObject();
                    if (userObj.isEmpty()) {
                        if (cb) cb({CloudErrorCode::InvalidData, QStringLiteral("Malformed user profile response.")});
                        return;
                    }
                    m_currentUser = parseUser(userObj);
                    saveCachedProfile();
                    emit authChanged();
                    if (cb) cb({});
                });
}

void CloudService::updateDisplayName(const QString& name, std::function<void(CloudError)> cb) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 80) {
        if (cb) cb({CloudErrorCode::InvalidData, QStringLiteral("Display name must be 1 to 80 characters.")});
        return;
    }
    QJsonObject body;
    body.insert(QLatin1String("displayName"), trimmed);
    sendApiJson(QByteArrayLiteral("PATCH"), QStringLiteral("/v1/me"), {}, body,
                [this, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb(err);
                        return;
                    }
                    const QJsonObject userObj = obj.value(QLatin1String("user")).toObject();
                    if (!userObj.isEmpty()) {
                        m_currentUser = parseUser(userObj);
                        saveCachedProfile();
                        emit authChanged();
                    }
                    if (cb) cb({});
                });
}

void CloudService::deleteAccount(std::function<void(CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("DELETE"), QStringLiteral("/v1/me"), {}, std::nullopt,
                [this, cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (err) {
                        if (cb) cb(err);
                        return;
                    }
                    m_currentUser.reset();
                    clearCachedProfile();
                    m_groupNames.clear();
                    m_transfers->cancelAll();
                    m_transfers->clearCache();
                    const QVector<QUuid> cleared = m_links->clear();
                    m_auth->signOut();
                    for (const QUuid& id : cleared) {
                        emit linksChanged(id);
                    }
                    if (cb) cb({});
                });
}

void CloudService::listGroups(std::function<void(QVector<CloudGroup>, CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("GET"), QStringLiteral("/v1/groups"), {}, std::nullopt,
                [this, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    QVector<CloudGroup> out;
                    const QJsonArray arr = obj.value(QLatin1String("groups")).toArray();
                    out.reserve(arr.size());
                    for (const QJsonValue& v : arr) {
                        if (!v.isObject()) continue;
                        CloudGroup g = parseGroup(v.toObject());
                        if (!g.id.isEmpty()) {
                            m_groupNames.insert(g.id, g.name);
                        }
                        out.append(std::move(g));
                    }
                    if (cb) cb(std::move(out), {});
                });
}

void CloudService::getGroup(const QString& gid, std::function<void(CloudGroup, CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("GET"), QStringLiteral("/v1/groups/") + encodeSegment(gid), {}, std::nullopt,
                [this, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    CloudGroup g = parseGroup(obj.value(QLatin1String("group")).toObject());
                    if (!g.id.isEmpty()) m_groupNames.insert(g.id, g.name);
                    if (cb) cb(std::move(g), {});
                });
}

void CloudService::createGroup(const QString& name, std::function<void(CloudGroup, CloudError)> cb) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 80) {
        if (cb) cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Group name must be 1 to 80 characters.")});
        return;
    }
    QJsonObject body;
    body.insert(QLatin1String("name"), trimmed);
    sendApiJson(QByteArrayLiteral("POST"), QStringLiteral("/v1/groups"), {}, body,
                [this, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    CloudGroup g = parseGroup(obj.value(QLatin1String("group")).toObject());
                    if (!g.id.isEmpty()) m_groupNames.insert(g.id, g.name);
                    if (cb) cb(std::move(g), {});
                });
}

void CloudService::renameGroup(const QString& gid, const QString& name, std::function<void(CloudError)> cb) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 80) {
        if (cb) cb({CloudErrorCode::InvalidData, QStringLiteral("Group name must be 1 to 80 characters.")});
        return;
    }
    QJsonObject body;
    body.insert(QLatin1String("name"), trimmed);
    sendApiJson(QByteArrayLiteral("PATCH"), QStringLiteral("/v1/groups/") + encodeSegment(gid), {}, body,
                [this, gid, trimmed, cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (!err) {
                        m_groupNames.insert(gid, trimmed);
                    }
                    if (cb) cb(err);
                });
}

void CloudService::deleteGroup(const QString& gid, std::function<void(CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("DELETE"), QStringLiteral("/v1/groups/") + encodeSegment(gid), {}, std::nullopt,
                [this, gid, cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (!err) {
                        m_groupNames.remove(gid);
                        const QVector<QUuid> affected = m_links->removeByGroupId(gid);
                        for (const QUuid& id : affected) {
                            emit linksChanged(id);
                        }
                    }
                    if (cb) cb(err);
                });
}

void CloudService::listMembers(const QString& gid, std::function<void(QVector<GroupMember>, CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("GET"),
                QStringLiteral("/v1/groups/%1/members").arg(encodeSegment(gid)),
                {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    QVector<GroupMember> out;
                    const QJsonArray arr = obj.value(QLatin1String("members")).toArray();
                    out.reserve(arr.size());
                    for (const QJsonValue& v : arr) {
                        if (v.isObject()) out.append(parseMember(v.toObject()));
                    }
                    if (cb) cb(std::move(out), {});
                });
}

void CloudService::setMemberRole(const QString& gid, const QString& uid, GroupRole role,
                                 std::function<void(CloudError)> cb) {
    if (role == GroupRole::Owner) {
        if (cb) cb({CloudErrorCode::InvalidData, QStringLiteral("Cannot assign owner role directly.")});
        return;
    }
    QJsonObject body;
    body.insert(QLatin1String("role"), roleToApiString(role));
    sendApiJson(QByteArrayLiteral("PATCH"),
                QStringLiteral("/v1/groups/%1/members/%2").arg(encodeSegment(gid), encodeSegment(uid)),
                {}, body,
                [cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (cb) cb(err);
                });
}

void CloudService::removeMember(const QString& gid, const QString& uid, std::function<void(CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("DELETE"),
                QStringLiteral("/v1/groups/%1/members/%2").arg(encodeSegment(gid), encodeSegment(uid)),
                {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (cb) cb(err);
                });
}

void CloudService::leaveGroup(const QString& gid, std::function<void(CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("POST"),
                QStringLiteral("/v1/groups/%1/leave").arg(encodeSegment(gid)),
                {}, std::nullopt,
                [this, gid, cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (!err) {
                        m_groupNames.remove(gid);
                        const QVector<QUuid> affected = m_links->removeByGroupId(gid);
                        for (const QUuid& id : affected) {
                            emit linksChanged(id);
                        }
                    }
                    if (cb) cb(err);
                });
}

void CloudService::listInvites(const QString& gid, std::function<void(QVector<GroupInvite>, CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("GET"),
                QStringLiteral("/v1/groups/%1/invites").arg(encodeSegment(gid)),
                {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    QVector<GroupInvite> out;
                    const QJsonArray arr = obj.value(QLatin1String("invites")).toArray();
                    out.reserve(arr.size());
                    for (const QJsonValue& v : arr) {
                        if (v.isObject()) out.append(parseInvite(v.toObject()));
                    }
                    if (cb) cb(std::move(out), {});
                });
}

void CloudService::createInvite(const QString& gid, int expiresInHours, int maxUses,
                                std::function<void(GroupInvite, CloudError)> cb) {
    if (expiresInHours < 1 || expiresInHours > 720 || maxUses < 0 || maxUses > 1000) {
        if (cb) cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Invalid invite parameters.")});
        return;
    }
    QJsonObject body;
    body.insert(QLatin1String("expiresInHours"), expiresInHours);
    body.insert(QLatin1String("maxUses"), maxUses);
    sendApiJson(QByteArrayLiteral("POST"),
                QStringLiteral("/v1/groups/%1/invites").arg(encodeSegment(gid)),
                {}, body,
                [cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    if (cb) cb(parseInvite(obj.value(QLatin1String("invite")).toObject()), {});
                });
}

void CloudService::revokeInvite(const QString& gid, const QString& code, std::function<void(CloudError)> cb) {
    const QString cleaned = cleanInviteCode(code);
    sendApiJson(QByteArrayLiteral("DELETE"),
                QStringLiteral("/v1/groups/%1/invites/%2").arg(encodeSegment(gid), encodeSegment(cleaned)),
                {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (cb) cb(err);
                });
}

void CloudService::joinByInvite(const QString& code, std::function<void(CloudGroup, CloudError)> cb) {
    const QString cleaned = cleanInviteCode(code);
    if (cleaned.isEmpty()) {
        if (cb) cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Invite code is empty.")});
        return;
    }
    sendApiJson(QByteArrayLiteral("POST"),
                QStringLiteral("/v1/invites/%1/join").arg(encodeSegment(cleaned)),
                {}, std::nullopt,
                [this, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    CloudGroup g = parseGroup(obj.value(QLatin1String("group")).toObject());
                    if (!g.id.isEmpty()) m_groupNames.insert(g.id, g.name);
                    if (cb) cb(std::move(g), {});
                });
}

void CloudService::listBoards(const QString& gid, BoardSort sort, const QString& search,
                              std::function<void(QVector<SharedBoard>, CloudError)> cb) {
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("sort"), sortToApiString(sort));
    const QString q = search.trimmed();
    if (!q.isEmpty()) {
        query.addQueryItem(QStringLiteral("q"), q);
    }
    // Copies that somebody else has deleted are missing in a full list. Their links must go, or the board
    // could not be shared to the group again. One shared while the answer is on its way is not among these.
    const QSet<QString> linked = q.isEmpty() ? m_links->sharedBoardsOfGroup(gid) : QSet<QString>();
    sendApiJson(QByteArrayLiteral("GET"),
                QStringLiteral("/v1/groups/%1/boards").arg(encodeSegment(gid)),
                query, std::nullopt,
                [this, linked, cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    QVector<SharedBoard> out;
                    const QJsonArray arr = obj.value(QLatin1String("boards")).toArray();
                    out.reserve(arr.size());
                    for (const QJsonValue& v : arr) {
                        if (v.isObject()) out.append(parseSharedBoard(v.toObject()));
                    }
                    if (obj.value(QLatin1String("boards")).isArray()) {
                        QSet<QString> gone = linked;
                        for (const SharedBoard& b : out) gone.remove(b.id);
                        for (const QString& bid : gone) {
                            for (const QUuid& id : m_links->removeBySharedBoardId(bid)) emit linksChanged(id);
                        }
                    }
                    if (cb) cb(std::move(out), {});
                });
}

void CloudService::shareBoard(const QString& gid, const BoardSnapshot& snap, const AssetMap& assets,
                              const QImage& thumb, std::function<void(double)> progress,
                              std::function<void(SharedBoard, CloudError)> cb) {
    uploadBoardImpl(gid, {}, m_groupNames.value(gid), snap.boardId, snap, assets, thumb,
                    std::move(progress), std::move(cb));
}

void CloudService::updateSharedBoard(const BoardShareLink& link, const BoardSnapshot& snap,
                                     const AssetMap& assets, const QImage& thumb,
                                     std::function<void(double)> progress,
                                     std::function<void(SharedBoard, CloudError)> cb) {
    const QUuid localId = link.localBoardId.isNull() ? snap.boardId : link.localBoardId;
    const QString gName = !link.groupName.isEmpty() ? link.groupName : m_groupNames.value(link.groupId);
    uploadBoardImpl(link.groupId, link.sharedBoardId, gName, localId, snap, assets, thumb,
                    std::move(progress), std::move(cb));
}

void CloudService::uploadBoardImpl(const QString& gid, const QString& existingSharedBoardId,
                                   const QString& groupNameHint, QUuid localBoardId,
                                   const BoardSnapshot& snap, const AssetMap& assets, const QImage& thumb,
                                   std::function<void(double)> progress,
                                   std::function<void(SharedBoard, CloudError)> cb) {
    if (!configured()) {
        if (cb) cb({}, {CloudErrorCode::Offline, QStringLiteral("Online features are not configured.")});
        return;
    }
    if (!signedIn()) {
        if (cb) cb({}, {CloudErrorCode::Unauthorized, QStringLiteral("Sign in required.")});
        return;
    }

    const QString trimmedTitle = snap.title.trimmed();
    if (trimmedTitle.isEmpty() || trimmedTitle.size() > MaxShareTitleChars) {
        if (cb) cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Board title must be 1 to 120 characters.")});
        return;
    }

    // 1. Strip EXIF/metadata from upload copies without mutating local assets or snapshot.
    BoardSnapshot uploadSnap;
    AssetMap uploadAssets;
    prepareUploadPayload(snap, assets, uploadSnap, uploadAssets);
    uploadSnap.title = trimmedTitle;

    // 2. Encode .wbshare manifest bundle and optional PNG thumbnail.
    const auto encoded = encodeShareBundle(uploadSnap, uploadAssets);
    if (!encoded) {
        if (cb) cb({}, {CloudErrorCode::InvalidData, encoded.error});
        return;
    }
    QByteArray bundleBytes = *encoded.value;
    QByteArray thumbBytes = encodePng(thumb);

    const QString sourceBoardId = localBoardId.isNull()
        ? newId().toString(QUuid::WithoutBraces)
        : localBoardId.toString(QUuid::WithoutBraces);

    QJsonArray assetsJson;
    QVector<AssetHash> sortedHashes = uploadAssets.keys();
    std::sort(sortedHashes.begin(), sortedHashes.end());
    for (const AssetHash& hash : sortedHashes) {
        const auto& pair = uploadAssets.value(hash);
        QJsonObject entry;
        entry.insert(QLatin1String("hash"), QString::fromLatin1(hash.toHex()));
        entry.insert(QLatin1String("mime"), pair.second);
        entry.insert(QLatin1String("size"), static_cast<qint64>(pair.first.size()));
        assetsJson.append(entry);
    }

    QJsonObject prepBody;
    if (!existingSharedBoardId.isEmpty()) {
        prepBody.insert(QLatin1String("sharedBoardId"), existingSharedBoardId);
    }
    prepBody.insert(QLatin1String("sourceBoardId"), sourceBoardId);
    prepBody.insert(QLatin1String("title"), trimmedTitle);
    prepBody.insert(QLatin1String("manifestSize"), static_cast<qint64>(bundleBytes.size()));
    prepBody.insert(QLatin1String("thumbnailSize"), static_cast<qint64>(thumbBytes.size()));
    prepBody.insert(QLatin1String("assets"), assetsJson);

    if (progress) progress(0.05);

    struct UploadCtx {
        QString gid;
        QString groupName;
        QUuid localBoardId;
        qint64 uploadedModified = 0;
        QString uploadedTitle;
        QByteArray uploadedHash;
        QString sourceBoardId;
        QString title;
        QByteArray bundleBytes;
        QByteArray thumbBytes;
        AssetMap uploadAssets;
        QJsonArray assetsJson;
        std::function<void(double)> progress;
        std::function<void(SharedBoard, CloudError)> cb;
    };
    const QByteArray uploadedHash = shareContentHash(snap);
    auto ctx = std::make_shared<UploadCtx>(UploadCtx{
        gid,
        groupNameHint,
        localBoardId,
        snap.modified,
        snap.title,
        uploadedHash,
        sourceBoardId,
        trimmedTitle,
        std::move(bundleBytes),
        std::move(thumbBytes),
        std::move(uploadAssets),
        std::move(assetsJson),
        std::move(progress),
        std::move(cb),
    });

    // 3. Call POST /v1/groups/:gid/boards/prepare
    sendApiJson(
        QByteArrayLiteral("POST"),
        QStringLiteral("/v1/groups/%1/boards/prepare").arg(encodeSegment(gid)),
        {},
        prepBody,
        [this, ctx](QJsonObject prepResp, int, CloudError err) {
            if (err) {
                if (ctx->cb) ctx->cb({}, err);
                return;
            }

            const QString sharedBoardId = prepResp.value(QLatin1String("sharedBoardId")).toString();
            const int version = prepResp.value(QLatin1String("version")).toInt(1);
            const QJsonObject manifestSlot = prepResp.value(QLatin1String("manifestUpload")).toObject();
            const QJsonValue thumbSlotVal = prepResp.value(QLatin1String("thumbnailUpload"));
            const QJsonArray assetSlots = prepResp.value(QLatin1String("assetUploads")).toArray();

            const QString manifestKey = manifestSlot.value(QLatin1String("key")).toString();
            const QUrl manifestUrl(manifestSlot.value(QLatin1String("url")).toString());
            const QString manifestType = manifestSlot.value(QLatin1String("contentType")).toString(
                QStringLiteral("application/octet-stream"));

            if (sharedBoardId.isEmpty() || manifestKey.isEmpty() || !manifestUrl.isValid()) {
                if (ctx->cb) ctx->cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Invalid upload preparation response.")});
                return;
            }

            QVector<TransferManager::UploadItem> items;
            items.append({manifestUrl, ctx->bundleBytes, manifestType});

            QString thumbKey;
            if (thumbSlotVal.isObject() && !ctx->thumbBytes.isEmpty()) {
                const QJsonObject thumbSlot = thumbSlotVal.toObject();
                thumbKey = thumbSlot.value(QLatin1String("key")).toString();
                const QUrl thumbUrl(thumbSlot.value(QLatin1String("url")).toString());
                const QString thumbType = thumbSlot.value(QLatin1String("contentType")).toString(QStringLiteral("image/png"));
                if (!thumbUrl.isValid() || thumbKey.isEmpty()) {
                    if (ctx->cb) ctx->cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Invalid thumbnail upload slot.")});
                    return;
                }
                items.append({thumbUrl, ctx->thumbBytes, thumbType});
            }

            // Upload only non-deduplicated assets returned in assetUploads.
            for (const QJsonValue& v : assetSlots) {
                if (!v.isObject()) continue;
                const QJsonObject slot = v.toObject();
                const AssetHash hash = QByteArray::fromHex(slot.value(QLatin1String("hash")).toString().toLatin1());
                const QUrl assetUrl(slot.value(QLatin1String("url")).toString());
                const auto aIt = ctx->uploadAssets.constFind(hash);
                if (aIt == ctx->uploadAssets.constEnd() || !assetUrl.isValid()) {
                    if (ctx->cb) ctx->cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Unexpected asset upload slot.")});
                    return;
                }
                const QString cType = slot.value(QLatin1String("contentType")).toString(aIt->second);
                items.append({assetUrl, aIt->first, cType});
            }

            // 4. Parallel presigned PUTs
            m_transfers->uploadBatch(
                std::move(items),
                [ctx](double p) {
                    if (ctx->progress) ctx->progress(0.05 + 0.85 * qBound(0.0, p, 1.0));
                },
                [this, ctx, sharedBoardId, version, manifestKey, thumbKey](CloudError uploadErr) {
                    if (uploadErr) {
                        if (ctx->cb) ctx->cb({}, uploadErr);
                        return;
                    }

                    // 5. Commit upload
                    QJsonObject commitBody;
                    commitBody.insert(QLatin1String("sharedBoardId"), sharedBoardId);
                    commitBody.insert(QLatin1String("sourceBoardId"), ctx->sourceBoardId);
                    commitBody.insert(QLatin1String("title"), ctx->title);
                    commitBody.insert(QLatin1String("version"), version);
                    commitBody.insert(QLatin1String("manifestKey"), manifestKey);
                    commitBody.insert(QLatin1String("manifestSize"), static_cast<qint64>(ctx->bundleBytes.size()));
                    if (!thumbKey.isEmpty() && !ctx->thumbBytes.isEmpty()) {
                        commitBody.insert(QLatin1String("thumbnailKey"), thumbKey);
                        commitBody.insert(QLatin1String("thumbnailSize"), static_cast<qint64>(ctx->thumbBytes.size()));
                    } else {
                        commitBody.insert(QLatin1String("thumbnailKey"), QJsonValue::Null);
                        commitBody.insert(QLatin1String("thumbnailSize"), 0);
                    }
                    commitBody.insert(QLatin1String("assets"), ctx->assetsJson);

                    sendApiJson(
                        QByteArrayLiteral("POST"),
                        QStringLiteral("/v1/groups/%1/boards/commit").arg(encodeSegment(ctx->gid)),
                        {},
                        commitBody,
                        [this, ctx](QJsonObject commitResp, int, CloudError commitErr) {
                            if (commitErr) {
                                if (ctx->cb) ctx->cb({}, commitErr);
                                return;
                            }
                            const SharedBoard board = parseSharedBoard(commitResp.value(QLatin1String("board")).toObject());
                            if (!ctx->localBoardId.isNull() && !board.id.isEmpty()) {
                                const QString gName = !ctx->groupName.isEmpty()
                                    ? ctx->groupName
                                    : m_groupNames.value(ctx->gid);
                                m_links->upsert(BoardShareLink{
                                    ctx->localBoardId,
                                    ctx->gid,
                                    gName,
                                    board.id,
                                    board.version,
                                    ctx->uploadedModified,
                                    ctx->uploadedTitle,
                                    ctx->uploadedHash,
                                });
                                emit linksChanged(ctx->localBoardId);
                            }
                            if (ctx->progress) ctx->progress(1.0);
                            if (ctx->cb) ctx->cb(board, {});
                        },
                        true);
                });
        },
        true);
}

void CloudService::cancelTransfer() {
    auto apiReplies = std::exchange(m_transferApiReplies, {});
    for (auto& r : apiReplies) {
        if (r) {
            r->abort();
        }
    }
    m_transfers->cancelAll();
}

void CloudService::openPreview(const QString& gid, const QString& bid,
                               std::function<void(double)> progress,
                               std::function<void(std::shared_ptr<IBoardSession>, SharedBoard, CloudError)> cb) {
    if (progress) progress(0.05);
    sendApiJson(
        QByteArrayLiteral("GET"),
        QStringLiteral("/v1/groups/%1/boards/%2/download").arg(encodeSegment(gid), encodeSegment(bid)),
        {},
        std::nullopt,
        [this, progress = std::move(progress), cb = std::move(cb)](QJsonObject resp, int, CloudError err) mutable {
            if (err) {
                if (cb) cb(nullptr, {}, err);
                return;
            }

            const SharedBoard board = parseSharedBoard(resp.value(QLatin1String("board")).toObject());
            const QUrl manifestUrl(resp.value(QLatin1String("manifestUrl")).toString());
            if (board.id.isEmpty() || !manifestUrl.isValid()) {
                if (cb) cb(nullptr, {}, {CloudErrorCode::InvalidData, QStringLiteral("Malformed download metadata.")});
                return;
            }

            QVector<TransferManager::DownloadAssetSpec> specs;
            const QJsonArray assetsArr = resp.value(QLatin1String("assets")).toArray();
            specs.reserve(assetsArr.size());
            for (const QJsonValue& v : assetsArr) {
                if (!v.isObject()) continue;
                const QJsonObject a = v.toObject();
                const AssetHash hash = QByteArray::fromHex(a.value(QLatin1String("hash")).toString().toLatin1());
                const QUrl url(a.value(QLatin1String("url")).toString());
                if (hash.size() != 32 || !url.isValid()) {
                    if (cb) cb(nullptr, {}, {CloudErrorCode::InvalidData, QStringLiteral("Malformed asset download entry.")});
                    return;
                }
                specs.append({
                    hash,
                    a.value(QLatin1String("mime")).toString(),
                    jsonInt64(a, QLatin1String("size")),
                    url,
                });
            }

            m_transfers->downloadBoard(
                board.id,
                board.version,
                manifestUrl,
                std::move(specs),
                [progress](double p) {
                    if (progress) progress(0.05 + 0.95 * qBound(0.0, p, 1.0));
                },
                [board, cb = std::move(cb)](BoardSnapshot snap, AssetMap verifiedAssets, CloudError dlErr) {
                    if (dlErr) {
                        if (cb) cb(nullptr, {}, dlErr);
                        return;
                    }
                    snap.boardId = newId();
                    auto session = std::make_shared<PreviewSession>(snap, verifiedAssets);
                    if (cb) cb(std::move(session), board, {});
                });
        },
        true);
}

void CloudService::copyToLocal(const QString& gid, const QString& bid, IBoardLibrary& library,
                               std::function<void(double)> progress,
                               std::function<void(QUuid, CloudError)> cb,
                               QUuid replaceLocalId) {
    QPointer<IBoardLibrary> libPtr(&library);
    if (progress) progress(0.05);
    sendApiJson(
        QByteArrayLiteral("GET"),
        QStringLiteral("/v1/groups/%1/boards/%2/download").arg(encodeSegment(gid), encodeSegment(bid)),
        {},
        std::nullopt,
        [this, bid, replaceLocalId, libPtr, progress = std::move(progress), cb = std::move(cb)](QJsonObject resp, int, CloudError err) mutable {
            if (err) {
                if (cb) cb({}, err);
                return;
            }

            const SharedBoard board = parseSharedBoard(resp.value(QLatin1String("board")).toObject());
            const QUrl manifestUrl(resp.value(QLatin1String("manifestUrl")).toString());
            QUrl thumbUrl(resp.value(QLatin1String("thumbnailUrl")).toString());
            if (!thumbUrl.isValid()) {
                thumbUrl = board.thumbnailUrl;
            }
            if (board.id.isEmpty() || !manifestUrl.isValid()) {
                if (cb) cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Malformed download metadata.")});
                return;
            }

            QVector<TransferManager::DownloadAssetSpec> specs;
            const QJsonArray assetsArr = resp.value(QLatin1String("assets")).toArray();
            specs.reserve(assetsArr.size());
            for (const QJsonValue& v : assetsArr) {
                if (!v.isObject()) continue;
                const QJsonObject a = v.toObject();
                const AssetHash hash = QByteArray::fromHex(a.value(QLatin1String("hash")).toString().toLatin1());
                const QUrl url(a.value(QLatin1String("url")).toString());
                if (hash.size() != 32 || !url.isValid()) {
                    if (cb) cb({}, {CloudErrorCode::InvalidData, QStringLiteral("Malformed asset download entry.")});
                    return;
                }
                specs.append({
                    hash,
                    a.value(QLatin1String("mime")).toString(),
                    jsonInt64(a, QLatin1String("size")),
                    url,
                });
            }

            QPointer<CloudService> self(this);
            m_transfers->downloadBoard(
                board.id,
                board.version,
                manifestUrl,
                std::move(specs),
                [progress](double p) {
                    if (progress) progress(0.05 + 0.90 * qBound(0.0, p, 1.0));
                },
                [self, bid, replaceLocalId, libPtr, thumbUrl, progress, cb = std::move(cb)](BoardSnapshot snap, AssetMap verifiedAssets, CloudError dlErr) mutable {
                    if (dlErr) {
                        if (cb) cb({}, dlErr);
                        return;
                    }
                    if (!libPtr) {
                        if (cb) cb({}, {CloudErrorCode::Cancelled, QStringLiteral("Board library is no longer available.")});
                        return;
                    }
                    snap.boardId = replaceLocalId;     // null -> IBoardLibrary::add assigns a fresh independent local UUIDv7
                    snap.pens.clear();                 // the library then takes the default pens of this user
                    const qint64 now = QDateTime::currentMSecsSinceEpoch();
                    snap.created = now;
                    snap.modified = now;

                    auto finishAdd = [self, bid, replaceLocalId, libPtr, snap = std::move(snap), verifiedAssets = std::move(verifiedAssets), progress, cb](const QByteArray& thumbBytes) mutable {
                        if (!libPtr) {
                            if (cb) cb({}, {CloudErrorCode::Cancelled, QStringLiteral("Board library is no longer available.")});
                            return;
                        }
                        const auto saved = replaceLocalId.isNull()
                            ? libPtr->add(snap, verifiedAssets, thumbBytes)
                            : libPtr->replace(replaceLocalId, snap, verifiedAssets, thumbBytes);
                        if (!saved) {
                            if (cb) cb({}, {CloudErrorCode::ServerError, saved.error});
                            return;
                        }
                        if (self) {
                            self->recordCopiedLocalBoard(QStringLiteral("shared:%1").arg(bid), *saved.value);
                        }
                        if (progress) progress(1.0);
                        if (cb) cb(*saved.value, {});
                    };

                    if (!self || !thumbUrl.isValid()) {
                        finishAdd({});
                        return;
                    }

                    QNetworkRequest req(thumbUrl);
                    req.setTransferTimeout(15'000);
                    QNetworkReply* reply = self->m_nam->get(req);
                    self->m_transferApiReplies.append(reply);
                    QObject::connect(reply, &QNetworkReply::finished, self,
                                     [self, reply, finishAdd = std::move(finishAdd), cb]() mutable {
                                         if (self) {
                                             self->m_transferApiReplies.removeAll(reply);
                                         }
                                         const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                                         const QNetworkReply::NetworkError netErr = reply->error();
                                         const QByteArray raw = reply->read(5 * 1024 * 1024 + 1);
                                         reply->deleteLater();
                                         if (netErr == QNetworkReply::OperationCanceledError) {
                                             if (cb) cb({}, {CloudErrorCode::Cancelled, QStringLiteral("Transfer cancelled.")});
                                             return;
                                         }
                                         if (netErr == QNetworkReply::NoError && status >= 200 && status < 300
                                             && raw.size() <= 5 * 1024 * 1024
                                             && !QImage::fromData(raw, "PNG").isNull()) {
                                             finishAdd(raw);
                                         } else {
                                             finishAdd({});
                                         }
                                     });
                });
        },
        true);
}

void CloudService::deleteSharedBoard(const QString& gid, const QString& bid, std::function<void(CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("DELETE"),
                QStringLiteral("/v1/groups/%1/boards/%2").arg(encodeSegment(gid), encodeSegment(bid)),
                {}, std::nullopt,
                [this, bid, cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (!err) {
                        const QVector<QUuid> affected = m_links->removeBySharedBoardId(bid);
                        for (const QUuid& id : affected) {
                            emit linksChanged(id);
                        }
                    }
                    if (cb) cb(err);
                });
}

QUuid CloudService::copiedLocalBoardId(const QString& sourceKey) const {
    return m_links->copiedBoardId(sourceKey);
}

void CloudService::recordCopiedLocalBoard(const QString& sourceKey, QUuid localBoardId) {
    m_links->setCopiedBoardId(sourceKey, localBoardId);
}

QVector<BoardShareLink> CloudService::linksForBoard(QUuid localBoardId) const {
    return m_links->linksForBoard(localBoardId);
}

void CloudService::setBoardLiked(const QString& gid, const QString& bid, bool liked,
                                 std::function<void(bool, int, CloudError)> cb) {
    const QByteArray method = liked ? QByteArrayLiteral("PUT") : QByteArrayLiteral("DELETE");
    sendApiJson(method,
                QStringLiteral("/v1/groups/%1/boards/%2/like").arg(encodeSegment(gid), encodeSegment(bid)),
                {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb(false, 0, err);
                        return;
                    }
                    const bool resLiked = obj.value(QLatin1String("liked")).toBool();
                    const int likeCount = obj.value(QLatin1String("likeCount")).toInt();
                    if (cb) cb(resLiked, likeCount, {});
                });
}

void CloudService::listLikers(const QString& gid, const QString& bid,
                              std::function<void(QVector<BoardLiker>, CloudError)> cb) {
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("50"));
    sendApiJson(QByteArrayLiteral("GET"),
                QStringLiteral("/v1/groups/%1/boards/%2/likes").arg(encodeSegment(gid), encodeSegment(bid)),
                query, std::nullopt,
                [cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    QVector<BoardLiker> out;
                    const QJsonArray arr = obj.value(QLatin1String("likers")).toArray();
                    out.reserve(arr.size());
                    for (const QJsonValue& v : arr) {
                        if (v.isObject()) out.append(parseLiker(v.toObject()));
                    }
                    if (cb) cb(std::move(out), {});
                });
}

// ---- Live Collaboration Rooms ----

QUrl CloudService::liveWsUrlFor(const QString& roomCode) const {
    QUrl url(m_config.apiBaseUrl);
    if (url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0) {
        url.setScheme(QStringLiteral("wss"));
    } else if (url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0) {
        url.setScheme(QStringLiteral("ws"));
    }
    QString basePath = url.path();
    while (basePath.endsWith(u'/')) basePath.chop(1);
    url.setPath(basePath + QStringLiteral("/v1/live/rooms/%1/ws").arg(encodeSegment(roomCode)));
    return url;
}

void CloudService::listActiveLiveRooms(std::function<void(QVector<LiveActiveRoom>, CloudError)> cb) {
    sendApiJson(QByteArrayLiteral("GET"), QStringLiteral("/v1/live/rooms"), {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject obj, int, CloudError err) {
                    if (err) {
                        if (cb) cb({}, err);
                        return;
                    }
                    QVector<LiveActiveRoom> out;
                    const QJsonArray arr = obj.value(QLatin1String("rooms")).toArray();
                    out.reserve(arr.size());
                    for (const QJsonValue& v : arr) {
                        if (!v.isObject()) continue;
                        const QJsonObject o = v.toObject();
                        LiveActiveRoom r;
                        r.code = o.value(QLatin1String("code")).toString();
                        r.title = o.value(QLatin1String("title")).toString();
                        r.readOnly = o.value(QLatin1String("readOnly")).toBool(true);
                        r.createdAt = jsonInt64(o, QLatin1String("createdAt"));
                        r.expiresAt = jsonInt64(o, QLatin1String("expiresAt"));
                        if (!r.code.isEmpty()) out.append(std::move(r));
                    }
                    if (cb) cb(std::move(out), {});
                });
}

void CloudService::createLiveRoom(const QString& title, const BoardStyle& style, bool readOnly,
                                  std::optional<BoardSnapshot> seedBoard, AssetMap seedAssets,
                                  std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) {
    const QString cleanTitle = title.trimmed().isEmpty()
        ? QStringLiteral("Live Room")
        : title.trimmed().left(MaxLiveTitleChars);
    const bool hasSeed = seedBoard.has_value();

    BoardSnapshot cleanSnap;
    AssetMap cleanAssets;
    BoardStyle initialStyle = style;
    if (hasSeed) {
        prepareUploadPayload(*seedBoard, seedAssets, cleanSnap, cleanAssets);
        initialStyle = cleanSnap.style;
    }

    QJsonObject reqBody;
    reqBody.insert(QStringLiteral("title"), cleanTitle);
    reqBody.insert(QStringLiteral("styleB64"), QString::fromLatin1(encodeStyle(initialStyle).toBase64()));
    reqBody.insert(QStringLiteral("readOnly"), readOnly);
    reqBody.insert(QStringLiteral("seeded"), hasSeed);

    const QPointer<CloudService> self(this);
    sendApiJson(
        QByteArrayLiteral("POST"), QStringLiteral("/v1/live/rooms"), {}, reqBody,
        [self, cleanTitle, hasSeed, cleanSnap = std::move(cleanSnap), cleanAssets = std::move(cleanAssets),
         cb = std::move(cb)](QJsonObject obj, int, CloudError err) mutable {
            if (!self) return;
            if (err) {
                if (cb) cb(nullptr, err);
                return;
            }
            const QString code = obj.value(QLatin1String("code")).toString();
            if (code.isEmpty()) {
                if (cb) cb(nullptr, {CloudErrorCode::ServerError, QStringLiteral("Server did not return a room code.")});
                return;
            }
            if (!hasSeed) {
                self->connectLiveRoom(code, {}, std::move(cb));
                return;
            }

            // Upload all seed assets (EXIF already stripped), then POST /seed, then connect WS
            auto finishSeed = [self, code, cleanTitle, cleanSnap, cleanAssets, cb]() mutable {
                QJsonObject seedBody;
                seedBody.insert(QStringLiteral("title"), cleanTitle);
                seedBody.insert(QStringLiteral("styleB64"),
                                QString::fromLatin1(encodeStyle(cleanSnap.style).toBase64()));

                QJsonArray objsArr;
                for (const auto& o : cleanSnap.objects) {
                    if (!o) continue;
                    QJsonObject om;
                    om.insert(QStringLiteral("id"), o->id.toString(QUuid::WithoutBraces));
                    om.insert(QStringLiteral("cborB64"), QString::fromLatin1(encodeObject(*o).toBase64()));
                    objsArr.append(om);
                }
                seedBody.insert(QStringLiteral("objects"), objsArr);

                QJsonArray assetsArr;
                for (auto it = cleanAssets.constBegin(); it != cleanAssets.constEnd(); ++it) {
                    QJsonObject am;
                    am.insert(QStringLiteral("hash"), QString::fromLatin1(it.key().toHex()));
                    am.insert(QStringLiteral("mime"), it->second);
                    am.insert(QStringLiteral("size"), qint64(it->first.size()));
                    assetsArr.append(am);
                }
                seedBody.insert(QStringLiteral("assets"), assetsArr);

                self->sendApiJson(
                    QByteArrayLiteral("POST"),
                    QStringLiteral("/v1/live/rooms/%1/seed").arg(encodeSegment(code)),
                    {}, seedBody,
                    [self, code, cleanAssets, cb](QJsonObject, int, CloudError seedErr) mutable {
                        if (!self) return;
                        if (seedErr) {
                            if (cb) cb(nullptr, seedErr);
                            return;
                        }
                        self->connectLiveRoom(code, std::move(cleanAssets), std::move(cb));
                    },
                    true);
            };

            if (cleanAssets.isEmpty()) {
                finishSeed();
                return;
            }

            struct UploadState {
                int remaining = 0;
                CloudError firstError;
                std::function<void()> onDone;
                std::function<void(CloudError)> onFail;
            };
            auto st = std::make_shared<UploadState>();
            st->remaining = int(cleanAssets.size());
            st->onDone = std::move(finishSeed);
            st->onFail = [cb](CloudError e) { if (cb) cb(nullptr, e); };

            for (auto it = cleanAssets.constBegin(); it != cleanAssets.constEnd(); ++it) {
                self->uploadLiveAsset(code, it.key(), it->first, it->second, [st](CloudError upErr) {
                    if (upErr && !st->firstError) st->firstError = upErr;
                    if (--st->remaining == 0) {
                        if (st->firstError) {
                            if (st->onFail) st->onFail(st->firstError);
                        } else if (st->onDone) {
                            st->onDone();
                        }
                    }
                });
            }
        },
        true);
}

void CloudService::joinLiveRoom(const QString& rawCode,
                                std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) {
    const QString code = cleanInviteCode(rawCode);
    if (code.isEmpty()) {
        if (cb) cb(nullptr, {CloudErrorCode::InvalidData, QStringLiteral("Please enter a valid 8-character room code.")});
        return;
    }
    connectLiveRoom(code, {}, std::move(cb));
}

void CloudService::endLiveRoom(const QString& rawCode, std::function<void(CloudError)> cb) {
    const QString code = cleanInviteCode(rawCode);
    if (code.isEmpty()) {
        if (cb) cb({CloudErrorCode::InvalidData, QStringLiteral("Invalid room code.")});
        return;
    }
    sendApiJson(QByteArrayLiteral("DELETE"),
                QStringLiteral("/v1/live/rooms/%1").arg(encodeSegment(code)),
                {}, std::nullopt,
                [cb = std::move(cb)](QJsonObject, int, CloudError err) {
                    if (cb) cb(err);
                });
}

void CloudService::uploadLiveAsset(const QString& roomCode, const AssetHash& hash,
                                   const QByteArray& data, const QString& mime,
                                   std::function<void(CloudError)> cb) {
    QJsonObject prepBody;
    prepBody.insert(QStringLiteral("hash"), QString::fromLatin1(hash.toHex()));
    prepBody.insert(QStringLiteral("mime"), mime);
    prepBody.insert(QStringLiteral("size"), qint64(data.size()));

    const QPointer<CloudService> self(this);
    sendApiJson(
        QByteArrayLiteral("POST"),
        QStringLiteral("/v1/live/rooms/%1/assets/prepare").arg(encodeSegment(roomCode)),
        {}, prepBody,
        [self, roomCode, hash, data, mime, prepBody, cb = std::move(cb)](QJsonObject obj, int, CloudError err) mutable {
            if (!self) return;
            if (err) {
                if (cb) cb(err);
                return;
            }
            if (obj.value(QLatin1String("alreadyUploaded")).toBool()) {
                if (cb) cb({});
                return;
            }
            const QUrl uploadUrl(obj.value(QLatin1String("uploadUrl")).toString());
            if (!uploadUrl.isValid()) {
                if (cb) cb({CloudErrorCode::ServerError, QStringLiteral("Server did not return an asset upload URL.")});
                return;
            }
            TransferManager::UploadItem item{uploadUrl, data, mime};
            self->m_transfers->uploadBatch(
                {item}, {},
                [self, roomCode, prepBody, cb = std::move(cb)](CloudError putErr) mutable {
                    if (!self) return;
                    if (putErr) {
                        if (cb) cb(putErr);
                        return;
                    }
                    self->sendApiJson(
                        QByteArrayLiteral("POST"),
                        QStringLiteral("/v1/live/rooms/%1/assets/commit").arg(encodeSegment(roomCode)),
                        {}, prepBody,
                        [cb = std::move(cb)](QJsonObject, int, CloudError commitErr) {
                            if (cb) cb(commitErr);
                        });
                });
        });
}

void CloudService::downloadLiveAsset(const QString& roomCode, const ShareAssetMeta& meta,
                                     std::function<void(QByteArray, CloudError)> cb) {
    const QString hashHex = QString::fromLatin1(meta.hash.toHex());
    const QPointer<CloudService> self(this);
    sendApiJson(
        QByteArrayLiteral("GET"),
        QStringLiteral("/v1/live/rooms/%1/assets/%2").arg(encodeSegment(roomCode), hashHex),
        {}, std::nullopt,
        [self, meta, cb = std::move(cb)](QJsonObject obj, int, CloudError err) mutable {
            if (!self) return;
            if (err) {
                if (cb) cb({}, err);
                return;
            }
            const QUrl downloadUrl(obj.value(QLatin1String("downloadUrl")).toString());
            if (!downloadUrl.isValid()) {
                if (cb) cb({}, {CloudErrorCode::ServerError, QStringLiteral("Invalid asset download URL.")});
                return;
            }
            self->m_transfers->fetchAsset(meta.hash, meta.mime, meta.size, downloadUrl, std::move(cb));
        });
}

void CloudService::connectLiveRoom(const QString& roomCode, AssetMap initialAssets,
                                   std::function<void(std::shared_ptr<ILiveSession>, CloudError)> cb) {
    if (!configured()) {
        if (cb) cb(nullptr, {CloudErrorCode::Offline, QStringLiteral("Cloud service is not configured.")});
        return;
    }
    if (!signedIn()) {
        if (cb) cb(nullptr, {CloudErrorCode::Unauthorized, QStringLiteral("Please sign in to join a live room.")});
        return;
    }

    const QPointer<CloudService> self(this);
    auto tokenProvider = [self](bool forceRefresh, std::function<void(QString, CloudError)> tcb) {
        if (!self || !self->m_auth) {
            if (tcb) tcb({}, {CloudErrorCode::Unauthorized, QStringLiteral("Cloud service unavailable.")});
            return;
        }
        self->m_auth->ensureAccessToken(forceRefresh, std::move(tcb));
    };

    auto assetStore = std::make_shared<LiveAssetStore>(
        [self, roomCode](AssetHash hash, QByteArray data, QString mime, std::function<void(CloudError)> done) {
            if (!self) {
                if (done) done({CloudErrorCode::Offline, QStringLiteral("Cloud service unavailable.")});
                return;
            }
            self->uploadLiveAsset(roomCode, hash, data, mime, std::move(done));
        },
        [self, roomCode](ShareAssetMeta meta, std::function<void(QByteArray, CloudError)> done) {
            if (!self) {
                if (done) done({}, {CloudErrorCode::Offline, QStringLiteral("Cloud service unavailable.")});
                return;
            }
            self->downloadLiveAsset(roomCode, meta, std::move(done));
        },
        std::move(initialAssets));

    auto client = std::make_shared<LiveClient>(liveWsUrlFor(roomCode), roomCode, std::move(tokenProvider));
    auto* rawClient = client.get();

    rawClient->connectInitial(
        [client, assetStore = std::move(assetStore), cb = std::move(cb)](LiveWelcomeMsg welcome, CloudError err) mutable {
            if (err) {
                if (cb) cb(nullptr, err);
                return;
            }
            auto session = std::make_shared<LiveSession>(std::move(assetStore), std::move(client));
            session->applyServerMessage(welcome);
            if (cb) cb(std::move(session), {});
        });
}

}  // namespace wb
