#include "ClerkAuth.h"
#include "Branding.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QUrlQuery>
#include <array>
#include <utility>

namespace wb {
namespace {

constexpr qint64 TokenSkewMs = 30'000;
constexpr qsizetype MaxCallbackHttpBytes = 16 * 1024;

QString trimTrailingSlash(QString s) {
    s = s.trimmed();
    while (s.endsWith(u'/')) {
        s.chop(1);
    }
    return s;
}

QByteArray randomBytes(qsizetype count) {
    QByteArray out(count, Qt::Uninitialized);
    auto* rng = QRandomGenerator::system();
    qsizetype i = 0;
    while (i < count) {
        const quint32 r = rng->generate();
        for (int b = 0; b < 4 && i < count; ++b, ++i) {
            out[i] = static_cast<char>((r >> (b * 8)) & 0xFFu);
        }
    }
    return out;
}

QString toBase64Url(const QByteArray& raw) {
    return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

bool constantTimeEquals(const QString& a, const QString& b) {
    const QByteArray ba = a.toUtf8();
    const QByteArray bb = b.toUtf8();
    if (ba.size() != bb.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < ba.size(); ++i) {
        diff |= static_cast<unsigned char>(ba[i] ^ bb[i]);
    }
    return diff == 0;
}

QString buildConfirmationPage(const QString& title, const QString& detail) {
    return QStringLiteral(
               "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>%1</title>"
               "<style>body{font-family:system-ui,-apple-system,Segoe UI,sans-serif;display:flex;"
               "align-items:center;justify-content:center;min-height:100vh;margin:0;background:#f7f8fa;color:#1b1f24;}"
               ".card{background:#fff;padding:32px 40px;border-radius:12px;box-shadow:0 4px 24px rgba(0,0,0,.08);"
               "max-width:420px;text-align:center;}h1{font-size:20px;margin:0 0 12px;}p{color:#57606a;margin:0;line-height:1.5;}</style>"
               "</head><body><div class=\"card\"><h1>%1</h1><p>%2</p></div></body></html>")
        .arg(title.toHtmlEscaped(), detail.toHtmlEscaped());
}

}  // namespace

ClerkConfig ClerkConfig::fromEnvironment() {
    ClerkConfig cfg;
    const QString envIssuer = qEnvironmentVariable("WB_CLERK_ISSUER");
    const QString envClient = qEnvironmentVariable("WB_CLERK_CLIENT_ID");
    cfg.issuer = trimTrailingSlash(envIssuer.isEmpty() ? QStringLiteral(WB_CLERK_ISSUER) : envIssuer);
    cfg.clientId = (envClient.isEmpty() ? QStringLiteral(WB_CLERK_CLIENT_ID) : envClient).trimmed();
    return cfg;
}

QString ClerkConfig::resolvedAuthorizeUrl() const {
    if (!authorizeEndpoint.isEmpty()) return authorizeEndpoint;
    return trimTrailingSlash(issuer) + QStringLiteral("/oauth/authorize");
}

QString ClerkConfig::resolvedTokenUrl() const {
    if (!tokenEndpoint.isEmpty()) return tokenEndpoint;
    return trimTrailingSlash(issuer) + QStringLiteral("/oauth/token");
}

QString PkcePair::computeChallenge(const QString& verifier) {
    const QByteArray digest = QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256);
    return toBase64Url(digest);
}

PkcePair PkcePair::generate() {
    PkcePair pair;
    pair.verifier = toBase64Url(randomBytes(32));
    pair.challenge = computeChallenge(pair.verifier);
    pair.state = toBase64Url(randomBytes(24));
    return pair;
}

ClerkAuth::ClerkAuth(QNetworkAccessManager* nam, CredentialStore* credentials,
                     ClerkConfig config, QObject* parent)
    : QObject(parent)
    , m_nam(nam)
    , m_credentials(credentials)
    , m_config(std::move(config))
    , m_openBrowser([](const QUrl& url) { return QDesktopServices::openUrl(url); }) {
    m_timeoutTimer.setSingleShot(true);
    connect(&m_timeoutTimer, &QTimer::timeout, this, [this]() {
        if (!m_signingIn) return;
        cleanupLoopback();
        m_signingIn = false;
        emit signInFailed({CloudErrorCode::Cancelled, QStringLiteral("Sign-in timed out. Please try again.")});
    });

    // Local-only read of any stored refresh token; zero network calls on startup.
    if (m_credentials != nullptr && m_config.isValid()) {
        if (const auto stored = m_credentials->readToken(); stored && !stored->isEmpty()) {
            m_refreshToken = *stored;
        }
    }
}

ClerkAuth::~ClerkAuth() {
    cleanupLoopback();
    if (m_exchangeReply) {
        m_exchangeReply->abort();
    }
    if (m_refreshReply) {
        m_refreshReply->abort();
    }
}

bool ClerkAuth::hasSession() const {
    return !m_accessToken.isEmpty() || !m_refreshToken.isEmpty();
}

void ClerkAuth::setBrowserOpener(BrowserOpener opener) {
    m_openBrowser = opener ? std::move(opener) : [](const QUrl& url) { return QDesktopServices::openUrl(url); };
}

void ClerkAuth::cleanupLoopback() {
    m_timeoutTimer.stop();
    if (m_server != nullptr) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
    m_pendingPkce = {};
    m_pendingRedirectUri.clear();
}

void ClerkAuth::startSignIn() {
    if (!m_config.isValid()) {
        emit signInFailed({CloudErrorCode::Offline, QStringLiteral("Cloud authentication is not configured.")});
        return;
    }

    // Cancel any previous attempt silently before starting a new one.
    cleanupLoopback();
    if (m_exchangeReply) {
        m_exchangeReply->disconnect(this);
        m_exchangeReply->abort();
        m_exchangeReply->deleteLater();
        m_exchangeReply = nullptr;
    }

    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        const QString err = m_server->errorString();
        cleanupLoopback();
        m_signingIn = false;
        emit signInFailed({CloudErrorCode::ServerError,
                           QStringLiteral("Failed to start local sign-in listener: %1").arg(err)});
        return;
    }
    connect(m_server, &QTcpServer::newConnection, this, &ClerkAuth::handleNewConnection);

    m_pendingPkce = PkcePair::generate();
    m_pendingRedirectUri = QStringLiteral("http://127.0.0.1:%1/callback").arg(m_server->serverPort());
    m_signingIn = true;

    QUrl authUrl(m_config.resolvedAuthorizeUrl());
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), m_config.clientId);
    query.addQueryItem(QStringLiteral("redirect_uri"), m_pendingRedirectUri);
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("scope"), QStringLiteral("profile email offline_access"));
    query.addQueryItem(QStringLiteral("code_challenge"), m_pendingPkce.challenge);
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    query.addQueryItem(QStringLiteral("state"), m_pendingPkce.state);
    authUrl.setQuery(query);

    m_timeoutTimer.start(m_config.loopbackTimeoutMs);

    if (!m_openBrowser || !m_openBrowser(authUrl)) {
        cleanupLoopback();
        m_signingIn = false;
        emit signInFailed({CloudErrorCode::ServerError, QStringLiteral("Failed to open browser for sign-in.")});
    }
}

void ClerkAuth::cancelSignIn() {
    if (!m_signingIn) return;
    cleanupLoopback();
    if (m_exchangeReply) {
        m_exchangeReply->disconnect(this);
        m_exchangeReply->abort();
        m_exchangeReply->deleteLater();
        m_exchangeReply = nullptr;
    }
    m_signingIn = false;
    emit signInCancelled();
}

void ClerkAuth::signOut() {
    const bool hadSession = hasSession();
    cancelSignIn();
    if (m_refreshReply) {
        m_refreshReply->disconnect(this);
        m_refreshReply->abort();
        m_refreshReply->deleteLater();
        m_refreshReply = nullptr;
    }
    m_accessToken.clear();
    m_accessTokenExpiresAtMs = 0;
    m_refreshToken.clear();
    if (m_credentials != nullptr) {
        m_credentials->deleteToken();
    }
    if (!m_refreshWaiters.empty()) {
        finishRefresh({}, {CloudErrorCode::Unauthorized, QStringLiteral("Signed out.")});
    }
    if (hadSession) {
        emit authStateChanged();
    }
}

void ClerkAuth::handleNewConnection() {
    while (m_server != nullptr && m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        if (!socket) continue;

        auto buffer = std::make_shared<QByteArray>();
        auto handled = std::make_shared<bool>(false);

        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled]() {
            if (*handled) return;
            buffer->append(socket->read(MaxCallbackHttpBytes - buffer->size()));
            const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
            if (headerEnd >= 0 || buffer->size() >= MaxCallbackHttpBytes) {
                *handled = true;
                processCallbackRequest(socket, *buffer);
            }
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void ClerkAuth::sendHtmlResponse(QTcpSocket* socket, int statusCode, const QByteArray& statusText,
                                 const QString& bodyHtml) {
    const QByteArray body = bodyHtml.toUtf8();
    QByteArray resp;
    resp.append("HTTP/1.1 ");
    resp.append(QByteArray::number(statusCode));
    resp.append(' ');
    resp.append(statusText);
    resp.append("\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: ");
    resp.append(QByteArray::number(body.size()));
    resp.append("\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    resp.append(body);
    socket->write(resp);
    socket->flush();
    socket->disconnectFromHost();
}

void ClerkAuth::processCallbackRequest(QTcpSocket* socket, const QByteArray& rawRequest) {
    const qsizetype lineEnd = rawRequest.indexOf("\r\n");
    const QByteArray requestLine = lineEnd >= 0 ? rawRequest.left(lineEnd) : rawRequest;
    const QList<QByteArray> parts = requestLine.split(' ');
    if (parts.size() < 2 || parts[0] != "GET") {
        sendHtmlResponse(socket, 405, QByteArrayLiteral("Method Not Allowed"),
                         buildConfirmationPage(QStringLiteral("Invalid Request"),
                                               QStringLiteral("Only GET requests are accepted.")));
        return;
    }

    const QUrl reqUrl(QStringLiteral("http://127.0.0.1") + QString::fromUtf8(parts[1]));
    if (reqUrl.path() != QLatin1String("/callback")) {
        // Ignore browser auxiliary requests such as /favicon.ico while keeping the listener alive.
        sendHtmlResponse(socket, 404, QByteArrayLiteral("Not Found"),
                         buildConfirmationPage(QStringLiteral("Not Found"), QStringLiteral("Waiting for sign-in.")));
        return;
    }

    const QUrlQuery query(reqUrl);
    const QString errorParam = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    const QString errorDesc = query.queryItemValue(QStringLiteral("error_description"), QUrl::FullyDecoded);
    const QString state = query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded);
    const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);

    const QString expectedState = m_pendingPkce.state;
    const QString verifier = m_pendingPkce.verifier;
    const QString redirectUri = m_pendingRedirectUri;

    cleanupLoopback();

    if (!errorParam.isEmpty()) {
        m_signingIn = false;
        const QString msg = errorDesc.isEmpty() ? errorParam : errorDesc;
        sendHtmlResponse(socket, 400, QByteArrayLiteral("Bad Request"),
                         buildConfirmationPage(QStringLiteral("Sign-in Cancelled"), msg));
        emit signInFailed({CloudErrorCode::Unauthorized, msg});
        return;
    }

    if (expectedState.isEmpty() || !constantTimeEquals(state, expectedState)) {
        m_signingIn = false;
        sendHtmlResponse(socket, 400, QByteArrayLiteral("Bad Request"),
                         buildConfirmationPage(QStringLiteral("Sign-in Failed"),
                                               QStringLiteral("Security state verification failed. Please retry from Whiteboard.")));
        emit signInFailed({CloudErrorCode::Unauthorized, QStringLiteral("OAuth state mismatch.")});
        return;
    }

    if (code.isEmpty()) {
        m_signingIn = false;
        sendHtmlResponse(socket, 400, QByteArrayLiteral("Bad Request"),
                         buildConfirmationPage(QStringLiteral("Sign-in Failed"),
                                               QStringLiteral("Authorization code was missing from the callback.")));
        emit signInFailed({CloudErrorCode::Unauthorized, QStringLiteral("Missing OAuth authorization code.")});
        return;
    }

    sendHtmlResponse(socket, 200, QByteArrayLiteral("OK"),
                     buildConfirmationPage(QStringLiteral("Signed in to Whiteboard"),
                                           QStringLiteral("Authentication succeeded. You can close this window and return to the app.")));

    exchangeAuthorizationCode(code, redirectUri, verifier);
}

void ClerkAuth::exchangeAuthorizationCode(const QString& code, const QString& redirectUri, const QString& verifier) {
    QNetworkRequest req(QUrl(m_config.resolvedTokenUrl()));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
    req.setTransferTimeout(30'000);

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("client_id"), m_config.clientId);
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    form.addQueryItem(QStringLiteral("code_verifier"), verifier);

    const QByteArray payload = form.query(QUrl::FullyEncoded).toUtf8();
    QNetworkReply* reply = m_nam->post(req, payload);
    m_exchangeReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_exchangeReply == reply) {
            m_exchangeReply = nullptr;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        reply->deleteLater();

        if (!m_signingIn) {
            return;  // Cancelled while in flight
        }
        m_signingIn = false;

        if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
            emit signInFailed(mapTokenError(reply, status, body));
            return;
        }

        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        const QString access = obj.value(QStringLiteral("access_token")).toString();
        const QString refresh = obj.value(QStringLiteral("refresh_token")).toString();
        const qint64 expiresIn = static_cast<qint64>(obj.value(QStringLiteral("expires_in")).toDouble(300));

        if (access.isEmpty()) {
            emit signInFailed({CloudErrorCode::InvalidData, QStringLiteral("Token response missing access_token.")});
            return;
        }

        m_accessToken = access;
        m_accessTokenExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + qMax<qint64>(60, expiresIn) * 1000LL;
        if (!refresh.isEmpty()) {
            m_refreshToken = refresh;
            if (m_credentials != nullptr) {
                m_credentials->writeToken(refresh);
            }
        }

        emit authStateChanged();
        emit signInSucceeded();
    });
}

void ClerkAuth::ensureAccessToken(bool forceRefresh, TokenCallback cb) {
    if (!cb) return;
    if (!m_config.isValid()) {
        cb({}, {CloudErrorCode::Offline, QStringLiteral("Cloud authentication is not configured.")});
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!forceRefresh && !m_accessToken.isEmpty() && now < m_accessTokenExpiresAtMs - TokenSkewMs) {
        cb(m_accessToken, {});
        return;
    }

    if (m_refreshToken.isEmpty()) {
        cb({}, {CloudErrorCode::Unauthorized, QStringLiteral("Sign in required.")});
        return;
    }

    m_refreshWaiters.push_back(std::move(cb));
    if (m_refreshReply != nullptr) {
        // Single-flight deduplication: piggyback on the in-flight refresh call.
        return;
    }

    QNetworkRequest req(QUrl(m_config.resolvedTokenUrl()));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
    req.setTransferTimeout(30'000);

    QUrlQuery form;
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    form.addQueryItem(QStringLiteral("client_id"), m_config.clientId);
    form.addQueryItem(QStringLiteral("refresh_token"), m_refreshToken);

    const QByteArray payload = form.query(QUrl::FullyEncoded).toUtf8();
    QNetworkReply* reply = m_nam->post(req, payload);
    m_refreshReply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_refreshReply == reply) {
            m_refreshReply = nullptr;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QNetworkReply::NetworkError netErr = reply->error();
        const CloudError mappedErr = mapTokenError(reply, status, body);
        reply->deleteLater();

        if (netErr == QNetworkReply::NoError && status >= 200 && status < 300) {
            const QJsonObject obj = QJsonDocument::fromJson(body).object();
            const QString access = obj.value(QStringLiteral("access_token")).toString();
            const QString rotatedRefresh = obj.value(QStringLiteral("refresh_token")).toString();
            const qint64 expiresIn = static_cast<qint64>(obj.value(QStringLiteral("expires_in")).toDouble(300));
            if (access.isEmpty()) {
                finishRefresh({}, {CloudErrorCode::InvalidData, QStringLiteral("Refresh response missing access_token.")});
                return;
            }
            m_accessToken = access;
            m_accessTokenExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + qMax<qint64>(60, expiresIn) * 1000LL;
            if (!rotatedRefresh.isEmpty()) {
                m_refreshToken = rotatedRefresh;
                if (m_credentials != nullptr) {
                    m_credentials->writeToken(rotatedRefresh);
                }
            }
            finishRefresh(m_accessToken, {});
            return;
        }

        // Permanent auth rejection (e.g. revoked/expired refresh token): clear stored credentials.
        if (status == 400 || status == 401) {
            const bool had = hasSession();
            m_accessToken.clear();
            m_accessTokenExpiresAtMs = 0;
            m_refreshToken.clear();
            if (m_credentials != nullptr) {
                m_credentials->deleteToken();
            }
            if (had) {
                emit authStateChanged();
            }
            finishRefresh({}, {CloudErrorCode::Unauthorized,
                               mappedErr.message.isEmpty() ? QStringLiteral("Session expired. Please sign in again.")
                                                           : mappedErr.message});
            return;
        }

        // Transient network / server failure: preserve stored refresh token.
        finishRefresh({}, mappedErr);
    });
}

void ClerkAuth::finishRefresh(const QString& token, const CloudError& error) {
    auto waiters = std::exchange(m_refreshWaiters, {});
    for (auto& cb : waiters) {
        if (cb) cb(token, error);
    }
}

CloudError ClerkAuth::mapTokenError(QNetworkReply* reply, int httpStatus, const QByteArray& body) {
    if (reply->error() == QNetworkReply::OperationCanceledError) {
        return {CloudErrorCode::Cancelled, QStringLiteral("Authentication cancelled.")};
    }
    if (httpStatus == 0) {
        const QString errStr = reply->errorString().trimmed();
        return {CloudErrorCode::Offline,
                errStr.isEmpty() ? QStringLiteral("Unable to reach authentication server.")
                                 : QStringLiteral("Unable to reach authentication server: %1").arg(errStr)};
    }
    QString msg;
    const QJsonObject obj = QJsonDocument::fromJson(body).object();
    msg = obj.value(QStringLiteral("error_description")).toString();
    if (msg.isEmpty()) {
        msg = obj.value(QStringLiteral("error")).toString();
    }
    if (httpStatus == 400 || httpStatus == 401) {
        return {CloudErrorCode::Unauthorized, msg.isEmpty() ? QStringLiteral("Authentication failed.") : msg};
    }
    if (httpStatus == 429) {
        return {CloudErrorCode::RateLimited, msg.isEmpty() ? QStringLiteral("Too many authentication attempts.") : msg};
    }
    return {CloudErrorCode::ServerError, msg.isEmpty() ? QStringLiteral("Authentication service error.") : msg};
}

}  // namespace wb
