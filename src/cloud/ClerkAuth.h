// OAuth 2.0 Authorization Code + PKCE (S256) loopback authentication and single-flight token refresh for Clerk.
#pragma once
#include "Cloud.h"
#include "CredentialStore.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <vector>

namespace wb {

struct ClerkConfig {
    QString issuer;
    QString clientId;
    QString authorizeEndpoint;  // optional override; defaults to <issuer>/oauth/authorize
    QString tokenEndpoint;      // optional override; defaults to <issuer>/oauth/token
    int loopbackTimeoutMs = 5 * 60 * 1000;

    static ClerkConfig fromEnvironment();
    bool isValid() const { return !issuer.isEmpty() && !clientId.isEmpty(); }
    QString resolvedAuthorizeUrl() const;
    QString resolvedTokenUrl() const;
};

struct PkcePair {
    QString verifier;
    QString challenge;
    QString state;

    static PkcePair generate();
    static QString computeChallenge(const QString& verifier);
};

class ClerkAuth : public QObject {
    Q_OBJECT
public:
    using BrowserOpener = std::function<bool(const QUrl&)>;
    using TokenCallback = std::function<void(QString accessToken, CloudError error)>;

    explicit ClerkAuth(QNetworkAccessManager* nam, CredentialStore* credentials,
                       ClerkConfig config = ClerkConfig::fromEnvironment(),
                       QObject* parent = nullptr);
    ~ClerkAuth() override;

    bool isConfigured() const { return m_config.isValid(); }
    bool hasSession() const;
    bool isSigningIn() const { return m_signingIn; }
    QString accessToken() const { return m_accessToken; }

    // Override browser launcher in tests so unit tests never open a real system browser.
    void setBrowserOpener(BrowserOpener opener);

    void startSignIn();
    void cancelSignIn();
    void signOut();

    // Ensures a valid access token. Concurrent callers while a refresh is in flight share a single HTTP refresh call.
    void ensureAccessToken(bool forceRefresh, TokenCallback cb);

signals:
    void authStateChanged();
    void signInSucceeded();
    void signInFailed(wb::CloudError error);
    void signInCancelled();

private:
    void cleanupLoopback();
    void handleNewConnection();
    void processCallbackRequest(QTcpSocket* socket, const QByteArray& rawRequest);
    void sendHtmlResponse(QTcpSocket* socket, int statusCode, const QByteArray& statusText, const QString& bodyHtml);
    void exchangeAuthorizationCode(const QString& code, const QString& redirectUri, const QString& verifier);
    void finishRefresh(const QString& token, const CloudError& error);
    static CloudError mapTokenError(QNetworkReply* reply, int httpStatus, const QByteArray& body);

    QNetworkAccessManager* m_nam = nullptr;
    CredentialStore* m_credentials = nullptr;
    ClerkConfig m_config;
    BrowserOpener m_openBrowser;

    QString m_accessToken;
    qint64 m_accessTokenExpiresAtMs = 0;
    QString m_refreshToken;

    bool m_signingIn = false;
    PkcePair m_pendingPkce;
    QString m_pendingRedirectUri;
    QTcpServer* m_server = nullptr;
    QTimer m_timeoutTimer;
    QPointer<QNetworkReply> m_exchangeReply;

    QPointer<QNetworkReply> m_refreshReply;
    std::vector<TokenCallback> m_refreshWaiters;
};

}  // namespace wb
