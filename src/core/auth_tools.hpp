#pragma once

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

namespace core {

// ---------------------------------------------------------------------------
// OAuth 1.0 (RFC 5849) request signing
// ---------------------------------------------------------------------------
struct OAuth1Params {
    QString consumerKey;
    QString consumerSecret;
    QString token;
    QString tokenSecret;
    QString signatureMethod = QStringLiteral("HMAC-SHA256"); // HMAC-SHA256 | HMAC-SHA1 | PLAINTEXT
    QString addTo = QStringLiteral("header");                // header | query
    QString realm;
    QString callbackUrl;
    QString verifier;
    QString version = QStringLiteral("1.0");
    // Optional explicit overrides (auto-generated when empty; useful for deterministic tests)
    QString timestamp;
    QString nonce;
};

struct OAuth1Result {
    QString authorizationHeader;              // Set when addTo == "header"
    QList<QPair<QString, QString>> queryParams; // Set when addTo == "query"
    QString signature;
    QString signatureBaseString;
    QString timestamp;
    QString nonce;
};

// RFC 3986 / 5849 percent encoding (uppercase hex, only unreserved chars stay raw)
QString oauth1PercentEncode(const QString& input);

OAuth1Result signOAuth1(
    const QString& httpMethod,
    const QString& url,
    const QList<QPair<QString, QString>>& bodyFormParams,
    const OAuth1Params& cfg);

// ---------------------------------------------------------------------------
// JWT Builder / Decoder / Verifier (HS256, HS384, HS512, none)
// ---------------------------------------------------------------------------
struct JwtDecoded {
    bool validFormat = false;
    QString error;
    QString headerJson;
    QString payloadJson;
    QString algorithm;
    QString type;
    QString signatureB64;
    // Standard claim summary
    QString issuer;
    QString subject;
    QString audience;
    QString jwtId;
    bool hasExp = false;
    qint64 exp = 0;
    bool hasIat = false;
    qint64 iat = 0;
    bool hasNbf = false;
    qint64 nbf = 0;
    bool isExpired = false;
    bool isNotYetValid = false;
};

struct JwtVerifyResult {
    bool signatureValid = false;
    bool timeValid = true;
    QString statusText;
};

QString base64UrlEncode(const QByteArray& raw);
QByteArray base64UrlDecode(const QString& b64url);

// Decodes a JWT string (ignores "Bearer " prefix if pasted).
JwtDecoded decodeJwt(const QString& token);

// Creates a signed JWT using HS256 / HS384 / HS512 or unsigned "none".
// Returns empty string and sets *errorOut on invalid JSON or unsupported algorithm.
QString encodeJwt(
    const QString& algorithm,
    const QString& payloadJson,
    const QString& secret,
    const QString& extraHeaderJson = {},
    QString* errorOut = nullptr);

// Verifies an HS256/HS384/HS512 JWT signature (constant-time) and exp/nbf claims.
JwtVerifyResult verifyJwt(const QString& token, const QString& secret, qint64 nowEpoch = 0);

} // namespace core
