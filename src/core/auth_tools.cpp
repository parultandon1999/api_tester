#include "core/auth_tools.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace core {

namespace {

bool constantTimeEqual(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

QString generateNonce() {
    QByteArray bytes(16, Qt::Uninitialized);
    for (int i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<char>(QRandomGenerator::global()->bounded(256));
    }
    return QString::fromLatin1(bytes.toHex());
}

QString normalizeBaseUrl(const QUrl& url) {
    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    const int port = url.port();
    QString out = scheme + QStringLiteral("://") + host;
    const bool defaultPort = (port == -1) ||
                             (scheme == QLatin1String("http") && port == 80) ||
                             (scheme == QLatin1String("https") && port == 443);
    if (!defaultPort) out += QLatin1Char(':') + QString::number(port);
    out += url.path().isEmpty() ? QStringLiteral("/") : url.path();
    return out;
}

QByteArray signHmac(const QString& alg, const QByteArray& data, const QByteArray& key) {
    if (alg == QLatin1String("HS256") || alg == QLatin1String("HMAC-SHA256")) {
        return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha256);
    }
    if (alg == QLatin1String("HS384")) {
        return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha384);
    }
    if (alg == QLatin1String("HS512")) {
        return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha512);
    }
    if (alg == QLatin1String("HMAC-SHA1")) {
        return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha1);
    }
    return {};
}

} // namespace

// ---------------------------------------------------------------------------
// OAuth 1.0 (RFC 5849)
// ---------------------------------------------------------------------------
QString oauth1PercentEncode(const QString& input) {
    const QByteArray utf8 = input.toUtf8();
    QByteArray out;
    out.reserve(utf8.size() * 2);
    static const char kHex[] = "0123456789ABCDEF";
    for (unsigned char c : utf8) {
        const bool unreserved = (c >= 'A' && c <= 'Z') ||
                                (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') ||
                                c == '-' || c == '.' || c == '_' || c == '~';
        if (unreserved) {
            out.append(static_cast<char>(c));
        } else {
            out.append('%');
            out.append(kHex[(c >> 4) & 0x0F]);
            out.append(kHex[c & 0x0F]);
        }
    }
    return QString::fromLatin1(out);
}

OAuth1Result signOAuth1(
    const QString& httpMethod,
    const QString& urlStr,
    const QList<QPair<QString, QString>>& bodyFormParams,
    const OAuth1Params& cfg) {
    OAuth1Result res;
    res.timestamp = cfg.timestamp.isEmpty()
        ? QString::number(QDateTime::currentSecsSinceEpoch())
        : cfg.timestamp;
    res.nonce = cfg.nonce.isEmpty() ? generateNonce() : cfg.nonce;

    const QString sigMethod = cfg.signatureMethod.isEmpty()
        ? QStringLiteral("HMAC-SHA256")
        : cfg.signatureMethod.toUpper();

    // Collect OAuth protocol parameters
    QList<QPair<QString, QString>> oauthParams;
    oauthParams.append({QStringLiteral("oauth_consumer_key"), cfg.consumerKey});
    oauthParams.append({QStringLiteral("oauth_nonce"), res.nonce});
    oauthParams.append({QStringLiteral("oauth_signature_method"), sigMethod});
    oauthParams.append({QStringLiteral("oauth_timestamp"), res.timestamp});
    if (!cfg.token.isEmpty()) oauthParams.append({QStringLiteral("oauth_token"), cfg.token});
    if (!cfg.callbackUrl.isEmpty()) oauthParams.append({QStringLiteral("oauth_callback"), cfg.callbackUrl});
    if (!cfg.verifier.isEmpty()) oauthParams.append({QStringLiteral("oauth_verifier"), cfg.verifier});
    if (!cfg.version.isEmpty()) oauthParams.append({QStringLiteral("oauth_version"), cfg.version});

    // Gather all parameters for normalization (query + form body + oauth_*)
    const QUrl url(urlStr);
    QList<QPair<QString, QString>> encodedParams;
    const QUrlQuery q(url);
    for (const auto& [k, v] : q.queryItems(QUrl::FullyDecoded)) {
        encodedParams.append({oauth1PercentEncode(k), oauth1PercentEncode(v)});
    }
    for (const auto& [k, v] : bodyFormParams) {
        encodedParams.append({oauth1PercentEncode(k), oauth1PercentEncode(v)});
    }
    for (const auto& [k, v] : oauthParams) {
        encodedParams.append({oauth1PercentEncode(k), oauth1PercentEncode(v)});
    }

    // RFC 5849 §3.4.1.3.2: sort by encoded key, then encoded value
    std::sort(encodedParams.begin(), encodedParams.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first < b.first;
        return a.second < b.second;
    });

    QStringList normParts;
    normParts.reserve(encodedParams.size());
    for (const auto& [k, v] : encodedParams) {
        normParts.append(k + QLatin1Char('=') + v);
    }
    const QString normParams = normParts.join(QLatin1Char('&'));

    const QString baseUrl = normalizeBaseUrl(url);
    res.signatureBaseString = oauth1PercentEncode(httpMethod.toUpper()) + QLatin1Char('&') +
                              oauth1PercentEncode(baseUrl) + QLatin1Char('&') +
                              oauth1PercentEncode(normParams);

    const QString signingKey = oauth1PercentEncode(cfg.consumerSecret) + QLatin1Char('&') +
                               oauth1PercentEncode(cfg.tokenSecret);

    if (sigMethod == QLatin1String("PLAINTEXT")) {
        res.signature = signingKey;
    } else {
        const QByteArray digest = signHmac(sigMethod, res.signatureBaseString.toUtf8(), signingKey.toUtf8());
        res.signature = QString::fromLatin1(digest.toBase64());
    }

    oauthParams.append({QStringLiteral("oauth_signature"), res.signature});
    if (cfg.addTo.compare(QLatin1String("query"), Qt::CaseInsensitive) == 0) {
        res.queryParams = oauthParams;
    } else {
        QStringList hdrParts;
        if (!cfg.realm.isEmpty()) {
            hdrParts.append(QStringLiteral("realm=\"%1\"").arg(oauth1PercentEncode(cfg.realm)));
        }
        std::sort(oauthParams.begin(), oauthParams.end(), [](const auto& a, const auto& b) {
            return a.first < b.first;
        });
        for (const auto& [k, v] : oauthParams) {
            hdrParts.append(QStringLiteral("%1=\"%2\"").arg(oauth1PercentEncode(k), oauth1PercentEncode(v)));
        }
        res.authorizationHeader = QStringLiteral("OAuth ") + hdrParts.join(QStringLiteral(", "));
    }
    return res;
}

// ---------------------------------------------------------------------------
// JWT Builder / Decoder / Verifier
// ---------------------------------------------------------------------------
QString base64UrlEncode(const QByteArray& raw) {
    QByteArray b64 = raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QString::fromLatin1(b64);
}

QByteArray base64UrlDecode(const QString& b64url) {
    return QByteArray::fromBase64(b64url.toLatin1(), QByteArray::Base64UrlEncoding);
}

JwtDecoded decodeJwt(const QString& rawToken) {
    JwtDecoded d;
    QString t = rawToken.trimmed();
    if (t.startsWith(QLatin1String("Bearer "), Qt::CaseInsensitive)) {
        t = t.mid(7).trimmed();
    }
    const QStringList parts = t.split(QLatin1Char('.'));
    if (parts.size() != 3) {
        d.error = QStringLiteral("JWT must have 3 dot-separated parts (header.payload.signature).");
        return d;
    }

    const QByteArray hdrBytes = base64UrlDecode(parts[0]);
    const QByteArray payBytes = base64UrlDecode(parts[1]);
    QJsonParseError hErr, pErr;
    const QJsonDocument hdrDoc = QJsonDocument::fromJson(hdrBytes, &hErr);
    const QJsonDocument payDoc = QJsonDocument::fromJson(payBytes, &pErr);
    if (hErr.error != QJsonParseError::NoError || !hdrDoc.isObject()) {
        d.error = QStringLiteral("Invalid JWT header JSON: %1").arg(hErr.errorString());
        return d;
    }
    if (pErr.error != QJsonParseError::NoError || !payDoc.isObject()) {
        d.error = QStringLiteral("Invalid JWT payload JSON: %1").arg(pErr.errorString());
        return d;
    }

    d.validFormat = true;
    d.headerJson = QString::fromUtf8(hdrDoc.toJson(QJsonDocument::Indented)).trimmed();
    d.payloadJson = QString::fromUtf8(payDoc.toJson(QJsonDocument::Indented)).trimmed();
    d.signatureB64 = parts[2];

    const QJsonObject hdr = hdrDoc.object();
    d.algorithm = hdr.value(QStringLiteral("alg")).toString();
    d.type = hdr.value(QStringLiteral("typ")).toString();

    const QJsonObject pay = payDoc.object();
    d.issuer = pay.value(QStringLiteral("iss")).toString();
    d.subject = pay.value(QStringLiteral("sub")).toString();
    if (pay.value(QStringLiteral("aud")).isArray()) {
        d.audience = QString::fromUtf8(QJsonDocument(pay.value(QStringLiteral("aud")).toArray()).toJson(QJsonDocument::Compact));
    } else {
        d.audience = pay.value(QStringLiteral("aud")).toString();
    }
    d.jwtId = pay.value(QStringLiteral("jti")).toString();

    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (pay.contains(QStringLiteral("exp")) && pay.value(QStringLiteral("exp")).isDouble()) {
        d.hasExp = true;
        d.exp = static_cast<qint64>(pay.value(QStringLiteral("exp")).toDouble());
        d.isExpired = now >= d.exp;
    }
    if (pay.contains(QStringLiteral("iat")) && pay.value(QStringLiteral("iat")).isDouble()) {
        d.hasIat = true;
        d.iat = static_cast<qint64>(pay.value(QStringLiteral("iat")).toDouble());
    }
    if (pay.contains(QStringLiteral("nbf")) && pay.value(QStringLiteral("nbf")).isDouble()) {
        d.hasNbf = true;
        d.nbf = static_cast<qint64>(pay.value(QStringLiteral("nbf")).toDouble());
        d.isNotYetValid = now < d.nbf;
    }
    return d;
}

QString encodeJwt(
    const QString& algorithm,
    const QString& payloadJson,
    const QString& secret,
    const QString& extraHeaderJson,
    QString* errorOut) {
    const QString alg = algorithm.trimmed().toUpper();
    if (alg != QLatin1String("HS256") && alg != QLatin1String("HS384") &&
        alg != QLatin1String("HS512") && alg != QLatin1String("NONE")) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported algorithm: %1 (use HS256, HS384, HS512, or none).").arg(algorithm);
        return {};
    }

    QJsonObject hdr;
    if (!extraHeaderJson.trimmed().isEmpty()) {
        QJsonParseError hErr;
        const QJsonDocument hd = QJsonDocument::fromJson(extraHeaderJson.toUtf8(), &hErr);
        if (hErr.error != QJsonParseError::NoError || !hd.isObject()) {
            if (errorOut) *errorOut = QStringLiteral("Invalid header JSON: %1").arg(hErr.errorString());
            return {};
        }
        hdr = hd.object();
    }
    hdr.insert(QStringLiteral("alg"), alg == QLatin1String("NONE") ? QStringLiteral("none") : alg);
    if (!hdr.contains(QStringLiteral("typ"))) hdr.insert(QStringLiteral("typ"), QStringLiteral("JWT"));

    QJsonParseError pErr;
    const QJsonDocument pd = QJsonDocument::fromJson(payloadJson.toUtf8(), &pErr);
    if (pErr.error != QJsonParseError::NoError || !pd.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid payload JSON: %1").arg(pErr.errorString());
        return {};
    }

    const QString headerB64 = base64UrlEncode(QJsonDocument(hdr).toJson(QJsonDocument::Compact));
    const QString payloadB64 = base64UrlEncode(QJsonDocument(pd.object()).toJson(QJsonDocument::Compact));
    const QString signingInput = headerB64 + QLatin1Char('.') + payloadB64;

    if (alg == QLatin1String("NONE")) {
        return signingInput + QLatin1Char('.');
    }
    const QByteArray sig = signHmac(alg, signingInput.toUtf8(), secret.toUtf8());
    return signingInput + QLatin1Char('.') + base64UrlEncode(sig);
}

JwtVerifyResult verifyJwt(const QString& rawToken, const QString& secret, qint64 nowEpoch) {
    JwtVerifyResult vr;
    const JwtDecoded d = decodeJwt(rawToken);
    if (!d.validFormat) {
        vr.statusText = d.error;
        vr.timeValid = false;
        return vr;
    }

    QString t = rawToken.trimmed();
    if (t.startsWith(QLatin1String("Bearer "), Qt::CaseInsensitive)) t = t.mid(7).trimmed();
    const QStringList parts = t.split(QLatin1Char('.'));
    const QString signingInput = parts[0] + QLatin1Char('.') + parts[1];
    const QString alg = d.algorithm.toUpper();

    const qint64 now = nowEpoch > 0 ? nowEpoch : QDateTime::currentSecsSinceEpoch();
    QStringList timeNotes;
    if (d.hasExp && now >= d.exp) { vr.timeValid = false; timeNotes << QStringLiteral("expired"); }
    if (d.hasNbf && now < d.nbf) { vr.timeValid = false; timeNotes << QStringLiteral("not yet valid"); }

    if (alg == QLatin1String("NONE")) {
        vr.signatureValid = parts[2].isEmpty();
        vr.statusText = vr.signatureValid
            ? QStringLiteral("Unsigned token (alg: none)")
            : QStringLiteral("Invalid unsigned token");
    } else if (alg == QLatin1String("HS256") || alg == QLatin1String("HS384") || alg == QLatin1String("HS512")) {
        const QByteArray expected = signHmac(alg, signingInput.toUtf8(), secret.toUtf8());
        const QByteArray actual = base64UrlDecode(parts[2]);
        vr.signatureValid = constantTimeEqual(expected, actual);
        vr.statusText = vr.signatureValid
            ? QStringLiteral("Signature valid (%1)").arg(alg)
            : QStringLiteral("Invalid signature (%1)").arg(alg);
    } else {
        vr.signatureValid = false;
        vr.statusText = QStringLiteral("Algorithm %1 verification requires an asymmetric public key.").arg(d.algorithm);
    }

    if (!timeNotes.isEmpty()) vr.statusText += QStringLiteral(" · ") + timeNotes.join(QStringLiteral(", "));
    return vr;
}

} // namespace core
