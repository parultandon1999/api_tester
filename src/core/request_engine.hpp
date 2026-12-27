#pragma once

#include "core/models.hpp"

#include <QList>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <memory>

namespace core {

struct FormField {
    QString key;
    QString value;
    QString type = QStringLiteral("text"); // text | file
    bool enabled = true;
    QString contentType;                   // optional per-part Content-Type override
};

struct RequestData {
    QString method = QStringLiteral("GET");
    QString url;
    QMap<QString, QString> headers;
    QMap<QString, QString> params;
    QString body;
    QString bodyType = QStringLiteral("none"); // none|json|raw|x-www-form-urlencoded|form-data|graphql|binary
    QList<FormField> formFields;
    QString binaryPath;

    QString authType = QStringLiteral("none"); // none|bearer|basic|digest|api-key|ntlm|aws-sigv4|oauth1|oauth2
    QString authToken;
    QString authUsername;
    QString authPassword;
    QString authKeyName;
    QString authKeyValue;
    QString authKeyIn = QStringLiteral("header");

    // AWS SigV4
    QString awsAccessKey;
    QString awsSecretKey;
    QString awsRegion = QStringLiteral("us-east-1");
    QString awsService = QStringLiteral("execute-api");
    QString awsSessionToken;

    // OAuth 1.0
    QString oauth1ConsumerKey;
    QString oauth1ConsumerSecret;
    QString oauth1Token;
    QString oauth1TokenSecret;
    QString oauth1SigMethod = QStringLiteral("HMAC-SHA256");
    QString oauth1AddTo = QStringLiteral("header");
    QString oauth1Realm;

    // OAuth 2.0 (resolved token request helper)
    QString oauthAuthUrl;
    QString oauthTokenUrl;
    QString oauthClientId;
    QString oauthClientSecret;
    QString oauthScope;
    QString oauthGrantType = QStringLiteral("client_credentials");

    double timeout = 30.0;
    bool followRedirects = true;
    bool verifySsl = true;
    bool http2 = true;
    bool http3 = false;
    QString proxy;
    int maxRetries = 0;
    bool sendCookies = true;
    bool streamSse = false;

    // Client certificates (mTLS)
    QString clientCertPath;
    QString clientKeyPath;
    QString clientKeyPassphrase;
    QString caCertPath;
    QMap<QString, QString> cookies;
    qint64 maxBodyBytes = 25LL * 1024 * 1024;

    QString graphqlQuery;
    QString graphqlVariables;

    QString preRequestScript;
    QString testScript;

    QString name;
    QString requestId;

    QString contentType() const;
};

struct ResponseData {
    QString requestId;
    int statusCode = 0;
    QString reason;
    QMap<QString, QString> headers;
    QList<QPair<QString, QString>> rawHeaders; // preserves duplicates like Set-Cookie
    QString body;
    QByteArray bodyBytes;
    double elapsedMs = 0.0;
    qint64 sizeBytes = 0;
    QString error;
    QString url;
    QString httpVersion;
    QMap<QString, QString> cookies;
    bool isBinary = false;
    QString contentType;
    bool cancelled = false;
    bool truncated = false;
    bool isSse = false;
    QStringList redirects;
    int attempts = 1;

    // Exact libcurl timing breakdown (milliseconds)
    double dnsMs = 0.0;
    double connectMs = 0.0;
    double tlsMs = 0.0;
    double ttfbMs = 0.0;
    double downloadMs = 0.0;

    // Script results
    QList<QPair<QString, bool>> testResults; // ordered!
    QMap<QString, QString> testDetails;
    QStringList scriptLogs;
    QString visualizerHtml;

    // Echo of what was actually sent
    QMap<QString, QString> sentHeaders;
    QString sentUrl;
    QString sentBody;

    bool ok() const { return error.isEmpty() && statusCode >= 200 && statusCode < 400; }
    QString sizeLabel() const;
};

class RequestEngine : public QObject {
    Q_OBJECT
public:
    explicit RequestEngine(QObject* parent = nullptr, int maxThreads = 16);
    ~RequestEngine() override;

    QString send(const RequestData& request);
    ResponseData sendBlocking(const RequestData& request);
    void cancel(const QString& requestId);
    void cancelAll();

    // OAuth 2.0 helper: synchronously fetch an access token (called on worker thread or via QtConcurrent)
    QPair<QString, QString> fetchOAuth2Token(
        const QString& tokenUrl,
        const QString& clientId,
        const QString& clientSecret,
        const QString& scope,
        const QString& grantType,
        const QString& username,
        const QString& password,
        bool verifySsl,
        const QString& proxy);

    // Exchange an authorization code with PKCE code_verifier
    QPair<QString, QString> exchangeOAuth2AuthCode(
        const QString& tokenUrl,
        const QString& clientId,
        const QString& clientSecret,
        const QString& code,
        const QString& redirectUri,
        const QString& codeVerifier,
        bool verifySsl,
        const QString& proxy);

    // Global Cookie Manager API
    QList<CookieItem> cookies() const;
    void setCookies(const QList<CookieItem>& cookies);
    void upsertCookie(const CookieItem& cookie);
    void removeCookie(const QString& domain, const QString& name);
    void clearCookies();

    void shutdown();

signals:
    void started(const QString& requestId);
    void progress(const QString& requestId, qint64 bytesSoFar);
    void streamChunk(const QString& requestId, const QString& chunk);
    void finished(const QString& requestId, const core::ResponseData& response);

private:
    ResponseData executeInternal(
        const QString& requestId,
        const RequestData& req,
        std::shared_ptr<std::atomic_bool> cancelFlag,
        bool emitSignals);

    ResponseData doCurlRequest(
        const QString& requestId,
        const RequestData& req,
        QMap<QString, QString> headers,
        const QString& fullUrl,
        const QByteArray& bodyBytes,
        bool hasMultipart,
        const QString& cookieHeader,
        std::shared_ptr<std::atomic_bool> cancelFlag,
        bool emitSignals);

    QString buildCookieHeader(const QString& urlStr, const QMap<QString, QString>& extraCookies) const;
    void storeSetCookies(const QString& urlStr, const QList<QPair<QString, QString>>& rawHeaders);

    QThreadPool m_pool;
    mutable QMutex m_cancelMutex;
    QMap<QString, std::shared_ptr<std::atomic_bool>> m_cancels;

    mutable QMutex m_cookieMutex;
    QList<CookieItem> m_cookies;
};

} // namespace core

Q_DECLARE_METATYPE(core::ResponseData)
