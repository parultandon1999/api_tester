#include "core/request_engine.hpp"
#include "core/auth_tools.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QRunnable>
#include <QSet>
#include <QStringConverter>
#include <QThread>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

#include <curl/curl.h>

#include <algorithm>
#include <mutex>

namespace core {

namespace {

std::once_flag g_curlInitFlag;

void ensureCurlInit() {
    std::call_once(g_curlInitFlag, []() {
        curl_global_init(CURL_GLOBAL_ALL);
    });
}

const QSet<QString> kBodylessMethods = {
    QStringLiteral("GET"),
    QStringLiteral("HEAD"),
    QStringLiteral("OPTIONS"),
    QStringLiteral("TRACE"),
};

bool looksBinary(const QString& contentType, const QByteArray& data) {
    QString ct = contentType.toLower().section(QLatin1Char(';'), 0, 0).trimmed();
    if (ct.startsWith(QLatin1String("text/")) ||
        ct == QLatin1String("application/json") ||
        ct == QLatin1String("application/xml") ||
        ct == QLatin1String("application/javascript") ||
        ct == QLatin1String("text/event-stream") ||
        ct.endsWith(QLatin1String("+json")) ||
        ct.endsWith(QLatin1String("+xml"))) {
        return false;
    }
    const int scan = std::min<int>(data.size(), 4096);
    for (int i = 0; i < scan; ++i) {
        if (data.at(i) == '\0') return true;
    }
    return false;
}

QString reasonPhraseForCode(int code) {
    switch (code) {
    case 100: return QStringLiteral("Continue");
    case 101: return QStringLiteral("Switching Protocols");
    case 200: return QStringLiteral("OK");
    case 201: return QStringLiteral("Created");
    case 202: return QStringLiteral("Accepted");
    case 204: return QStringLiteral("No Content");
    case 206: return QStringLiteral("Partial Content");
    case 301: return QStringLiteral("Moved Permanently");
    case 302: return QStringLiteral("Found");
    case 304: return QStringLiteral("Not Modified");
    case 307: return QStringLiteral("Temporary Redirect");
    case 308: return QStringLiteral("Permanent Redirect");
    case 400: return QStringLiteral("Bad Request");
    case 401: return QStringLiteral("Unauthorized");
    case 403: return QStringLiteral("Forbidden");
    case 404: return QStringLiteral("Not Found");
    case 405: return QStringLiteral("Method Not Allowed");
    case 408: return QStringLiteral("Request Timeout");
    case 409: return QStringLiteral("Conflict");
    case 413: return QStringLiteral("Payload Too Large");
    case 415: return QStringLiteral("Unsupported Media Type");
    case 422: return QStringLiteral("Unprocessable Entity");
    case 429: return QStringLiteral("Too Many Requests");
    case 500: return QStringLiteral("Internal Server Error");
    case 502: return QStringLiteral("Bad Gateway");
    case 503: return QStringLiteral("Service Unavailable");
    case 504: return QStringLiteral("Gateway Timeout");
    default: return {};
    }
}

bool hasHeaderCI(const QMap<QString, QString>& headers, const QString& name) {
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        if (it.key().compare(name, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

QString appendQueryParams(const QString& rawUrl, const QMap<QString, QString>& params) {
    if (params.isEmpty()) return rawUrl;
    QUrl url(rawUrl);
    QUrlQuery query(url);
    for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
        if (query.hasQueryItem(it.key())) query.removeAllQueryItems(it.key());
        query.addQueryItem(it.key(), it.value());
    }
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

QString decodeBody(const QByteArray& data, const QString& contentType) {
    QString ct = contentType.toLower();
    if (ct.contains(QLatin1String("charset="))) {
        QString cs = ct.section(QLatin1String("charset="), 1).section(QLatin1Char(';'), 0, 0).trimmed();
        cs.remove(QLatin1Char('"')).remove(QLatin1Char('\''));
        auto dec = QStringDecoder(cs.toUtf8().constData());
        if (dec.isValid()) {
            return dec.decode(data);
        }
    }
    return QString::fromUtf8(data);
}

struct WriteContext {
    QByteArray buffer;
    qint64 maxBytes = 25LL * 1024 * 1024;
    qint64 totalReceived = 0;
    bool truncated = false;
    bool streamSse = false;
    bool emitSignals = false;
    QString requestId;
    RequestEngine* engine = nullptr;
    std::shared_ptr<std::atomic_bool> cancelFlag;
    qint64 lastProgressEmit = 0;
};

struct HeaderContext {
    QString statusLine;
    QList<QPair<QString, QString>> headers;
    QStringList redirects;
    QString currentLocation;
    int currentCode = 0;
    bool isNewBlock = false;
};

size_t headerCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    const size_t total = size * nmemb;
    auto* ctx = static_cast<HeaderContext*>(userdata);
    QString line = QString::fromLatin1(ptr, static_cast<qsizetype>(total)).trimmed();

    if (line.startsWith(QLatin1String("HTTP/"))) {
        if (!ctx->currentLocation.isEmpty() && ctx->currentCode >= 300 && ctx->currentCode < 400) {
            ctx->redirects.append(ctx->currentLocation);
        }
        ctx->statusLine = line;
        ctx->headers.clear();
        ctx->currentLocation.clear();
        ctx->currentCode = 0;
        const auto parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) ctx->currentCode = parts[1].toInt();
        ctx->isNewBlock = true;
    } else if (!line.isEmpty()) {
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            const QString key = line.left(colon).trimmed();
            const QString val = line.mid(colon + 1).trimmed();
            ctx->headers.append({key, val});
            if (key.compare(QLatin1String("Location"), Qt::CaseInsensitive) == 0) {
                ctx->currentLocation = val;
            }
        }
    }
    return total;
}

size_t writeCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    const size_t total = size * nmemb;
    auto* ctx = static_cast<WriteContext*>(userdata);

    if (ctx->cancelFlag && ctx->cancelFlag->load()) {
        return 0; // abort transfer cleanly
    }

    ctx->totalReceived += static_cast<qint64>(total);

    const qint64 remaining = ctx->maxBytes - ctx->buffer.size();
    if (remaining > 0) {
        const qint64 toCopy = std::min<qint64>(remaining, static_cast<qint64>(total));
        ctx->buffer.append(ptr, static_cast<qsizetype>(toCopy));
        if (ctx->streamSse && ctx->emitSignals && ctx->engine) {
            emit ctx->engine->streamChunk(ctx->requestId, QString::fromUtf8(ptr, static_cast<qsizetype>(toCopy)));
        }
    }
    if (ctx->buffer.size() >= ctx->maxBytes && static_cast<qint64>(total) > remaining) {
        ctx->truncated = true;
        return 0; // stop downloading past cap
    }

    if (ctx->emitSignals && ctx->engine) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - ctx->lastProgressEmit >= 80) {
            ctx->lastProgressEmit = now;
            emit ctx->engine->progress(ctx->requestId, ctx->totalReceived);
        }
    }
    return total;
}

int progressCallback(void* clientp, curl_off_t /*dltotal*/, curl_off_t /*dlnow*/,
                     curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
    auto* cancel = static_cast<std::atomic_bool*>(clientp);
    return (cancel && cancel->load()) ? 1 : 0;
}

class CurlWorker : public QRunnable {
public:
    CurlWorker(std::function<void()> fn) : m_fn(std::move(fn)) {
        setAutoDelete(true);
    }
    void run() override { m_fn(); }

private:
    std::function<void()> m_fn;
};

} // namespace

// ---------------------------------------------------------------------------
// RequestData / ResponseData helpers
// ---------------------------------------------------------------------------
QString RequestData::contentType() const {
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        if (it.key().compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) {
            return it.value();
        }
    }
    return {};
}

QString ResponseData::sizeLabel() const {
    const double n = static_cast<double>(sizeBytes);
    if (n < 1024.0) return QStringLiteral("%1 B").arg(sizeBytes);
    if (n < 1024.0 * 1024.0) return QStringLiteral("%1 KB").arg(n / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(n / (1024.0 * 1024.0), 0, 'f', 2);
}

// ---------------------------------------------------------------------------
// RequestEngine
// ---------------------------------------------------------------------------
RequestEngine::RequestEngine(QObject* parent, int maxThreads)
    : QObject(parent) {
    ensureCurlInit();
    qRegisterMetaType<core::ResponseData>("core::ResponseData");
    m_pool.setMaxThreadCount(maxThreads);
}

RequestEngine::~RequestEngine() {
    shutdown();
}

QString RequestEngine::send(const RequestData& request) {
    const QString requestId = QUuid::createUuid().toString(QUuid::Id128);
    auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    {
        QMutexLocker lock(&m_cancelMutex);
        m_cancels.insert(requestId, cancelFlag);
    }

    emit started(requestId);
    m_pool.start(new CurlWorker([this, requestId, request, cancelFlag]() {
        ResponseData resp = executeInternal(requestId, request, cancelFlag, true);
        {
            QMutexLocker lock(&m_cancelMutex);
            m_cancels.remove(requestId);
        }
        emit finished(requestId, resp);
    }));
    return requestId;
}

ResponseData RequestEngine::sendBlocking(const RequestData& request) {
    const QString requestId = QUuid::createUuid().toString(QUuid::Id128);
    auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    return executeInternal(requestId, request, cancelFlag, false);
}

void RequestEngine::cancel(const QString& requestId) {
    QMutexLocker lock(&m_cancelMutex);
    auto it = m_cancels.find(requestId);
    if (it != m_cancels.end() && *it) {
        (*it)->store(true);
    }
}

void RequestEngine::cancelAll() {
    QMutexLocker lock(&m_cancelMutex);
    for (auto& flag : m_cancels) {
        if (flag) flag->store(true);
    }
}

QList<CookieItem> RequestEngine::cookies() const {
    QMutexLocker lock(&m_cookieMutex);
    return m_cookies;
}

void RequestEngine::setCookies(const QList<CookieItem>& cookies) {
    QMutexLocker lock(&m_cookieMutex);
    m_cookies = cookies;
}

void RequestEngine::upsertCookie(const CookieItem& cookie) {
    QMutexLocker lock(&m_cookieMutex);
    for (auto& c : m_cookies) {
        if (c.domain.compare(cookie.domain, Qt::CaseInsensitive) == 0 &&
            c.name == cookie.name && c.path == cookie.path) {
            c = cookie;
            return;
        }
    }
    m_cookies.append(cookie);
}

void RequestEngine::removeCookie(const QString& domain, const QString& name) {
    QMutexLocker lock(&m_cookieMutex);
    m_cookies.erase(std::remove_if(m_cookies.begin(), m_cookies.end(), [&](const CookieItem& c) {
        return c.domain.compare(domain, Qt::CaseInsensitive) == 0 && c.name == name;
    }), m_cookies.end());
}

void RequestEngine::clearCookies() {
    QMutexLocker lock(&m_cookieMutex);
    m_cookies.clear();
}

void RequestEngine::shutdown() {
    cancelAll();
    m_pool.waitForDone(3000);
}

QString RequestEngine::buildCookieHeader(const QString& urlStr,
                                         const QMap<QString, QString>& extraCookies) const {
    QUrl url(urlStr);
    const QString host = url.host().toLower();
    const QString path = url.path().isEmpty() ? QStringLiteral("/") : url.path();
    const bool isHttps = url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0;
    const qint64 now = QDateTime::currentSecsSinceEpoch();

    QMap<QString, QString> merged;
    {
        QMutexLocker lock(&m_cookieMutex);
        for (const auto& c : m_cookies) {
            if (c.expires > 0 && c.expires < now) continue;
            if (c.secure && !isHttps) continue;
            const QString dom = c.domain.toLower();
            const bool domainMatch = dom.isEmpty() ||
                host == dom ||
                (dom.startsWith(QLatin1Char('.')) && (host.endsWith(dom) || host == dom.mid(1))) ||
                host.endsWith(QLatin1Char('.') + dom);
            if (!domainMatch) continue;
            if (!c.path.isEmpty() && !path.startsWith(c.path)) continue;
            merged.insert(c.name, c.value);
        }
    }
    for (auto it = extraCookies.constBegin(); it != extraCookies.constEnd(); ++it) {
        merged.insert(it.key(), it.value());
    }
    QStringList parts;
    for (auto it = merged.constBegin(); it != merged.constEnd(); ++it) {
        parts.append(it.key() + QLatin1Char('=') + it.value());
    }
    return parts.join(QStringLiteral("; "));
}

void RequestEngine::storeSetCookies(const QString& urlStr,
                                    const QList<QPair<QString, QString>>& rawHeaders) {
    QUrl url(urlStr);
    const QString defaultDomain = url.host().toLower();
    for (const auto& [k, v] : rawHeaders) {
        if (k.compare(QLatin1String("Set-Cookie"), Qt::CaseInsensitive) != 0) continue;
        const QStringList segments = v.split(QLatin1Char(';'));
        if (segments.isEmpty()) continue;
        const int eq = segments[0].indexOf(QLatin1Char('='));
        if (eq <= 0) continue;

        CookieItem item;
        item.name = segments[0].left(eq).trimmed();
        item.value = segments[0].mid(eq + 1).trimmed();
        item.domain = defaultDomain;
        item.path = QStringLiteral("/");

        bool hasMaxAge = false;
        for (int i = 1; i < segments.size(); ++i) {
            const QString seg = segments[i].trimmed();
            const int se = seg.indexOf(QLatin1Char('='));
            const QString attr = (se >= 0 ? seg.left(se) : seg).trimmed().toLower();
            const QString aval = (se >= 0 ? seg.mid(se + 1) : QString()).trimmed();
            if (attr == QLatin1String("domain") && !aval.isEmpty()) {
                item.domain = aval.toLower();
            } else if (attr == QLatin1String("path") && !aval.isEmpty()) {
                item.path = aval;
            } else if (attr == QLatin1String("secure")) {
                item.secure = true;
            } else if (attr == QLatin1String("httponly")) {
                item.httpOnly = true;
            } else if (attr == QLatin1String("max-age")) {
                bool ok = false;
                qint64 secs = aval.toLongLong(&ok);
                if (ok) {
                    hasMaxAge = true;
                    item.expires = (secs <= 0) ? 1 : QDateTime::currentSecsSinceEpoch() + secs;
                }
            } else if (attr == QLatin1String("expires") && !hasMaxAge && !aval.isEmpty()) {
                // RFC 6265: Max-Age takes precedence over Expires; curl_getdate parses
                // RFC 1123, RFC 850, RFC 1036, and ANSI C asctime() date formats.
                const QByteArray dateUtf8 = aval.toUtf8();
                const time_t parsed = curl_getdate(dateUtf8.constData(), nullptr);
                if (parsed > 0) {
                    const qint64 now = QDateTime::currentSecsSinceEpoch();
                    item.expires = (static_cast<qint64>(parsed) <= now) ? 1 : static_cast<qint64>(parsed);
                }
            }
        }
        if (item.expires == 1) {
            removeCookie(item.domain, item.name);
        } else {
            upsertCookie(item);
        }
    }
}

QPair<QString, QString> RequestEngine::fetchOAuth2Token(
    const QString& tokenUrl,
    const QString& clientId,
    const QString& clientSecret,
    const QString& scope,
    const QString& grantType,
    const QString& username,
    const QString& password,
    bool verifySsl,
    const QString& proxy) {
    RequestData tokenReq;
    tokenReq.method = QStringLiteral("POST");
    tokenReq.url = tokenUrl.trimmed();
    tokenReq.bodyType = QStringLiteral("x-www-form-urlencoded");
    tokenReq.verifySsl = verifySsl;
    tokenReq.proxy = proxy;
    tokenReq.timeout = 20.0;
    tokenReq.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    tokenReq.formFields.append({QStringLiteral("grant_type"), grantType.isEmpty() ? QStringLiteral("client_credentials") : grantType, QStringLiteral("text"), true});
    if (!clientId.isEmpty()) tokenReq.formFields.append({QStringLiteral("client_id"), clientId, QStringLiteral("text"), true});
    if (!clientSecret.isEmpty()) tokenReq.formFields.append({QStringLiteral("client_secret"), clientSecret, QStringLiteral("text"), true});
    if (!scope.isEmpty()) tokenReq.formFields.append({QStringLiteral("scope"), scope, QStringLiteral("text"), true});
    if (grantType == QLatin1String("password")) {
        tokenReq.formFields.append({QStringLiteral("username"), username, QStringLiteral("text"), true});
        tokenReq.formFields.append({QStringLiteral("password"), password, QStringLiteral("text"), true});
    }

    ResponseData resp = sendBlocking(tokenReq);
    if (!resp.error.isEmpty()) return {{}, resp.error};
    if (resp.statusCode >= 400) {
        return {{}, QStringLiteral("HTTP %1: %2").arg(resp.statusCode).arg(resp.body.left(300))};
    }
    try {
        OrderedJson j = OrderedJson::parse(resp.body.toStdString());
        QString token = jStr(j, "access_token");
        if (token.isEmpty()) token = jStr(j, "id_token");
        if (token.isEmpty()) return {{}, QStringLiteral("Response did not contain access_token.")};
        return {token, {}};
    } catch (...) {
        return {{}, QStringLiteral("Could not parse token JSON response.")};
    }
}

QPair<QString, QString> RequestEngine::exchangeOAuth2AuthCode(
    const QString& tokenUrl,
    const QString& clientId,
    const QString& clientSecret,
    const QString& code,
    const QString& redirectUri,
    const QString& codeVerifier,
    bool verifySsl,
    const QString& proxy) {
    RequestData tokenReq;
    tokenReq.method = QStringLiteral("POST");
    tokenReq.url = tokenUrl.trimmed();
    tokenReq.bodyType = QStringLiteral("x-www-form-urlencoded");
    tokenReq.verifySsl = verifySsl;
    tokenReq.proxy = proxy;
    tokenReq.timeout = 20.0;
    tokenReq.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    tokenReq.formFields.append({QStringLiteral("grant_type"), QStringLiteral("authorization_code"), QStringLiteral("text"), true});
    tokenReq.formFields.append({QStringLiteral("code"), code, QStringLiteral("text"), true});
    tokenReq.formFields.append({QStringLiteral("redirect_uri"), redirectUri, QStringLiteral("text"), true});
    tokenReq.formFields.append({QStringLiteral("code_verifier"), codeVerifier, QStringLiteral("text"), true});
    if (!clientId.isEmpty()) tokenReq.formFields.append({QStringLiteral("client_id"), clientId, QStringLiteral("text"), true});
    if (!clientSecret.isEmpty()) tokenReq.formFields.append({QStringLiteral("client_secret"), clientSecret, QStringLiteral("text"), true});

    ResponseData resp = sendBlocking(tokenReq);
    if (!resp.error.isEmpty()) return {{}, resp.error};
    if (resp.statusCode >= 400) {
        return {{}, QStringLiteral("HTTP %1: %2").arg(resp.statusCode).arg(resp.body.left(300))};
    }
    try {
        OrderedJson j = OrderedJson::parse(resp.body.toStdString());
        QString token = jStr(j, "access_token");
        if (token.isEmpty()) token = jStr(j, "id_token");
        if (token.isEmpty()) return {{}, QStringLiteral("Response did not contain access_token.")};
        return {token, {}};
    } catch (...) {
        return {{}, QStringLiteral("Could not parse token JSON response.")};
    }
}

ResponseData RequestEngine::executeInternal(
    const QString& requestId,
    const RequestData& req,
    std::shared_ptr<std::atomic_bool> cancelFlag,
    bool emitSignals) {
    QElapsedTimer totalTimer;
    totalTimer.start();

    ResponseData out;
    out.requestId = requestId;

    if (req.url.trimmed().isEmpty()) {
        out.error = QStringLiteral("No URL provided");
        return out;
    }

    QMap<QString, QString> headers = req.headers;
    QMap<QString, QString> params = req.params;

    // Auth header / param injection
    if (req.authType == QLatin1String("bearer") && !req.authToken.isEmpty()) {
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer ") + req.authToken);
    } else if (req.authType == QLatin1String("api-key") && !req.authKeyName.isEmpty()) {
        if (req.authKeyIn == QLatin1String("header")) {
            headers.insert(req.authKeyName, req.authKeyValue);
        } else {
            params.insert(req.authKeyName, req.authKeyValue);
        }
    } else if (req.authType == QLatin1String("oauth1") && !req.oauth1ConsumerKey.isEmpty()) {
        OAuth1Params cfg;
        cfg.consumerKey = req.oauth1ConsumerKey;
        cfg.consumerSecret = req.oauth1ConsumerSecret;
        cfg.token = req.oauth1Token;
        cfg.tokenSecret = req.oauth1TokenSecret;
        cfg.signatureMethod = req.oauth1SigMethod;
        cfg.addTo = req.oauth1AddTo;
        cfg.realm = req.oauth1Realm;

        QList<QPair<QString, QString>> formParams;
        if (req.bodyType == QLatin1String("x-www-form-urlencoded")) {
            for (const auto& f : req.formFields) {
                if (f.enabled && !f.key.isEmpty()) formParams.append({f.key, f.value});
            }
        }
        const QString urlWithParams = appendQueryParams(req.url.trimmed(), params);
        const OAuth1Result signedReq = signOAuth1(req.method, urlWithParams, formParams, cfg);
        if (cfg.addTo.compare(QLatin1String("query"), Qt::CaseInsensitive) == 0) {
            for (const auto& [k, v] : signedReq.queryParams) params.insert(k, v);
        } else {
            headers.insert(QStringLiteral("Authorization"), signedReq.authorizationHeader);
        }
    }

    // Build body
    QByteArray bodyBytes;
    bool hasMultipart = false;
    const QString bt = req.bodyType;

    if (bt == QLatin1String("graphql")) {
        OrderedJson payload{{"query", (req.graphqlQuery.isEmpty() ? req.body : req.graphqlQuery).toStdString()}};
        if (!req.graphqlVariables.trimmed().isEmpty()) {
            try {
                payload["variables"] = OrderedJson::parse(req.graphqlVariables.toStdString());
            } catch (const std::exception& e) {
                out.error = QStringLiteral("GraphQL variables are not valid JSON: %1").arg(QString::fromUtf8(e.what()));
                return out;
            }
        }
        bodyBytes = QByteArray::fromStdString(payload.dump());
        if (!hasHeaderCI(headers, QStringLiteral("Content-Type"))) {
            headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
        }
    } else if (bt == QLatin1String("json") && !req.body.trimmed().isEmpty()) {
        bodyBytes = req.body.toUtf8();
        if (!hasHeaderCI(headers, QStringLiteral("Content-Type"))) {
            headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
        }
    } else if (bt == QLatin1String("raw") && !req.body.isEmpty()) {
        bodyBytes = req.body.toUtf8();
        if (!hasHeaderCI(headers, QStringLiteral("Content-Type"))) {
            headers.insert(QStringLiteral("Content-Type"), QStringLiteral("text/plain; charset=utf-8"));
        }
    } else if (bt == QLatin1String("x-www-form-urlencoded")) {
        QUrlQuery form;
        bool any = false;
        for (const auto& f : req.formFields) {
            if (f.enabled && !f.key.isEmpty()) {
                form.addQueryItem(f.key, f.value);
                any = true;
            }
        }
        if (!any && !req.body.trimmed().isEmpty()) {
            bodyBytes = req.body.toUtf8();
        } else {
            bodyBytes = form.toString(QUrl::FullyEncoded).toUtf8();
        }
        if (!hasHeaderCI(headers, QStringLiteral("Content-Type"))) {
            headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/x-www-form-urlencoded"));
        }
    } else if (bt == QLatin1String("form-data")) {
        hasMultipart = true;
    } else if (bt == QLatin1String("binary") && !req.binaryPath.trimmed().isEmpty()) {
        QFile f(req.binaryPath);
        if (!f.open(QIODevice::ReadOnly)) {
            out.error = QStringLiteral("Binary body file not found: %1").arg(req.binaryPath);
            return out;
        }
        bodyBytes = f.readAll();
        if (!hasHeaderCI(headers, QStringLiteral("Content-Type"))) {
            QMimeDatabase db;
            headers.insert(QStringLiteral("Content-Type"), db.mimeTypeForFile(req.binaryPath).name());
        }
    }

    if (req.streamSse && !hasHeaderCI(headers, QStringLiteral("Accept"))) {
        headers.insert(QStringLiteral("Accept"), QStringLiteral("text/event-stream"));
    }

    const QString fullUrl = appendQueryParams(req.url.trimmed(), params);
    const QString cookieHeader = req.sendCookies ? buildCookieHeader(fullUrl, req.cookies) : QString();

    const int maxAttempts = 1 + std::max(0, req.maxRetries);
    for (int attempt = 1; attempt <= maxAttempts; ++attempt) {
        if (cancelFlag && cancelFlag->load()) {
            out.cancelled = true;
            out.error = QStringLiteral("Cancelled by user");
            out.elapsedMs = static_cast<double>(totalTimer.elapsed());
            return out;
        }
        out = doCurlRequest(requestId, req, headers, fullUrl, bodyBytes, hasMultipart, cookieHeader, cancelFlag, emitSignals);
        out.attempts = attempt;
        if (out.cancelled || out.error.isEmpty() || out.statusCode > 0) {
            break;
        }
        if (attempt < maxAttempts) {
            const int delayMs = std::min(2000, 250 * (1 << (attempt - 1)));
            QThread::msleep(static_cast<unsigned long>(delayMs));
        }
    }

    out.elapsedMs = static_cast<double>(totalTimer.nsecsElapsed()) / 1e6;
    out.sentUrl = fullUrl;
    out.sentHeaders = headers;
    out.sentBody = hasMultipart ? QStringLiteral("[multipart form-data]") : QString::fromUtf8(bodyBytes);
    return out;
}

ResponseData RequestEngine::doCurlRequest(
    const QString& requestId,
    const RequestData& req,
    QMap<QString, QString> headers,
    const QString& fullUrl,
    const QByteArray& bodyBytes,
    bool hasMultipart,
    const QString& cookieHeader,
    std::shared_ptr<std::atomic_bool> cancelFlag,
    bool emitSignals) {
    ResponseData out;
    out.requestId = requestId;

    CURL* curl = curl_easy_init();
    if (!curl) {
        out.error = QStringLiteral("Failed to initialize libcurl handle");
        return out;
    }

    const QByteArray urlUtf8 = fullUrl.toUtf8();
    const QByteArray methodUtf8 = req.method.toUpper().toUtf8();
    curl_easy_setopt(curl, CURLOPT_URL, urlUtf8.constData());
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, methodUtf8.constData());

    if (req.method.compare(QLatin1String("HEAD"), Qt::CaseInsensitive) == 0) {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    }

    // Timeouts
    const long timeoutMs = std::max(1000L, static_cast<long>(req.timeout * 1000.0));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeoutMs);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, std::min(timeoutMs, 15000L));

    // Redirects, TLS, HTTP/2, Compression
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, req.followRedirects ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 20L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, req.verifySsl ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, req.verifySsl ? 2L : 0L);

    // Client Certificates (mTLS: .pem / .crt / .key / .pfx / .p12) & custom CA bundle
    QByteArray certUtf8, certTypeUtf8, keyUtf8, passUtf8, caUtf8;
    if (!req.clientCertPath.trimmed().isEmpty()) {
        certUtf8 = req.clientCertPath.trimmed().toUtf8();
        curl_easy_setopt(curl, CURLOPT_SSLCERT, certUtf8.constData());
        const QString lower = req.clientCertPath.toLower();
        certTypeUtf8 = (lower.endsWith(QLatin1String(".pfx")) || lower.endsWith(QLatin1String(".p12")))
            ? QByteArray("P12") : QByteArray("PEM");
        curl_easy_setopt(curl, CURLOPT_SSLCERTTYPE, certTypeUtf8.constData());
    }
    if (!req.clientKeyPath.trimmed().isEmpty()) {
        keyUtf8 = req.clientKeyPath.trimmed().toUtf8();
        curl_easy_setopt(curl, CURLOPT_SSLKEY, keyUtf8.constData());
    }
    if (!req.clientKeyPassphrase.isEmpty()) {
        passUtf8 = req.clientKeyPassphrase.toUtf8();
        curl_easy_setopt(curl, CURLOPT_KEYPASSWD, passUtf8.constData());
    }
    if (!req.caCertPath.trimmed().isEmpty()) {
        caUtf8 = req.caCertPath.trimmed().toUtf8();
        curl_easy_setopt(curl, CURLOPT_CAINFO, caUtf8.constData());
    }
    const long httpVersionOpt = req.http3 ? CURL_HTTP_VERSION_3
                                          : (req.http2 ? CURL_HTTP_VERSION_2TLS : CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, httpVersionOpt);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, ""); // auto gzip/deflate/br/zstd

    // Proxy
    QByteArray proxyUtf8;
    if (!req.proxy.trimmed().isEmpty()) {
        proxyUtf8 = req.proxy.trimmed().toUtf8();
        curl_easy_setopt(curl, CURLOPT_PROXY, proxyUtf8.constData());
    }

    // Cookies
    QByteArray cookieUtf8;
    if (!cookieHeader.isEmpty()) {
        cookieUtf8 = cookieHeader.toUtf8();
        curl_easy_setopt(curl, CURLOPT_COOKIE, cookieUtf8.constData());
    }

    // Auth modes handled directly by libcurl
    QByteArray userpwdUtf8;
    QByteArray awsSigUtf8;
    if (req.authType == QLatin1String("basic")) {
        curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_BASIC);
        userpwdUtf8 = (req.authUsername + QLatin1Char(':') + req.authPassword).toUtf8();
        curl_easy_setopt(curl, CURLOPT_USERPWD, userpwdUtf8.constData());
    } else if (req.authType == QLatin1String("digest")) {
        curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_DIGEST);
        userpwdUtf8 = (req.authUsername + QLatin1Char(':') + req.authPassword).toUtf8();
        curl_easy_setopt(curl, CURLOPT_USERPWD, userpwdUtf8.constData());
    } else if (req.authType == QLatin1String("ntlm")) {
        curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_NTLM);
        userpwdUtf8 = (req.authUsername + QLatin1Char(':') + req.authPassword).toUtf8();
        curl_easy_setopt(curl, CURLOPT_USERPWD, userpwdUtf8.constData());
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        const QString provider = QStringLiteral("aws:amz:%1:%2")
            .arg(req.awsRegion.isEmpty() ? QStringLiteral("us-east-1") : req.awsRegion,
                 req.awsService.isEmpty() ? QStringLiteral("execute-api") : req.awsService);
        awsSigUtf8 = provider.toUtf8();
        curl_easy_setopt(curl, CURLOPT_AWS_SIGV4, awsSigUtf8.constData());
        userpwdUtf8 = (req.awsAccessKey + QLatin1Char(':') + req.awsSecretKey).toUtf8();
        curl_easy_setopt(curl, CURLOPT_USERPWD, userpwdUtf8.constData());
        if (!req.awsSessionToken.isEmpty()) {
            headers.insert(QStringLiteral("X-Amz-Security-Token"), req.awsSessionToken);
        }
    }

    // Body / multipart
    curl_mime* mime = nullptr;
    if (hasMultipart) {
        mime = curl_mime_init(curl);
        QMimeDatabase db;
        for (const auto& f : req.formFields) {
            if (!f.enabled || f.key.isEmpty()) continue;
            curl_mimepart* part = curl_mime_addpart(mime);
            const QByteArray k = f.key.toUtf8();
            curl_mime_name(part, k.constData());
            if (f.type == QLatin1String("file")) {
                const QString path = f.value;
                if (!QFileInfo::exists(path)) {
                    curl_mime_free(mime);
                    curl_easy_cleanup(curl);
                    out.error = QStringLiteral("Form file not found: %1").arg(path);
                    return out;
                }
                const QByteArray p = path.toUtf8();
                const QString mimeType = !f.contentType.trimmed().isEmpty()
                    ? f.contentType.trimmed()
                    : db.mimeTypeForFile(path).name();
                const QByteArray m = mimeType.toUtf8();
                curl_mime_filedata(part, p.constData());
                curl_mime_type(part, m.constData());
            } else {
                const QByteArray v = f.value.toUtf8();
                curl_mime_data(part, v.constData(), static_cast<size_t>(v.size()));
                if (!f.contentType.trimmed().isEmpty()) {
                    const QByteArray m = f.contentType.trimmed().toUtf8();
                    curl_mime_type(part, m.constData());
                }
            }
        }
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
    } else if (!bodyBytes.isEmpty() && !kBodylessMethods.contains(req.method.toUpper())) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, bodyBytes.constData());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(bodyBytes.size()));
    } else if (!bodyBytes.isEmpty()) {
        // Explicit body on GET/etc. if user typed one
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, bodyBytes.constData());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(bodyBytes.size()));
    }

    // Headers
    struct curl_slist* headerList = nullptr;
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        if (it.key().trimmed().isEmpty()) continue;
        // Skip manual Content-Type on multipart so libcurl sets the boundary
        if (hasMultipart && it.key().compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) {
            continue;
        }
        const QByteArray line = (it.key().trimmed() + QStringLiteral(": ") + it.value()).toUtf8();
        headerList = curl_slist_append(headerList, line.constData());
    }
    if (headerList) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headerList);

    // Callbacks
    HeaderContext hctx;
    WriteContext wctx;
    wctx.maxBytes = req.maxBodyBytes > 0 ? req.maxBodyBytes : (25LL * 1024 * 1024);
    wctx.streamSse = req.streamSse;
    wctx.emitSignals = emitSignals;
    wctx.requestId = requestId;
    wctx.engine = this;
    wctx.cancelFlag = cancelFlag;

    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, headerCallback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &hctx);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &wctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressCallback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, cancelFlag.get());

    char errBuf[CURL_ERROR_SIZE] = {};
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errBuf);

    const CURLcode res = curl_easy_perform(curl);

    // Collect metadata & exact timings
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    char* effUrl = nullptr;
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effUrl);
    long httpVer = 0;
    curl_easy_getinfo(curl, CURLINFO_HTTP_VERSION, &httpVer);

    double tDns = 0, tConn = 0, tApp = 0, tStart = 0, tTotal = 0;
    curl_easy_getinfo(curl, CURLINFO_NAMELOOKUP_TIME, &tDns);
    curl_easy_getinfo(curl, CURLINFO_CONNECT_TIME, &tConn);
    curl_easy_getinfo(curl, CURLINFO_APPCONNECT_TIME, &tApp);
    curl_easy_getinfo(curl, CURLINFO_STARTTRANSFER_TIME, &tStart);
    curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &tTotal);

    out.statusCode = static_cast<int>(httpCode);
    out.url = effUrl ? QString::fromUtf8(effUrl) : fullUrl;
    out.redirects = hctx.redirects;

    switch (httpVer) {
    case CURL_HTTP_VERSION_1_0: out.httpVersion = QStringLiteral("HTTP/1.0"); break;
    case CURL_HTTP_VERSION_1_1: out.httpVersion = QStringLiteral("HTTP/1.1"); break;
    case CURL_HTTP_VERSION_2_0: out.httpVersion = QStringLiteral("HTTP/2"); break;
    case CURL_HTTP_VERSION_3:   out.httpVersion = QStringLiteral("HTTP/3"); break;
    default: break;
    }

    // Parse status reason from status line
    if (!hctx.statusLine.isEmpty()) {
        const auto parts = hctx.statusLine.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 3) {
            out.reason = parts.mid(2).join(QLatin1Char(' '));
        }
    }
    if (out.reason.isEmpty()) out.reason = reasonPhraseForCode(out.statusCode);

    out.rawHeaders = hctx.headers;
    for (const auto& [k, v] : hctx.headers) {
        if (out.headers.contains(k)) {
            out.headers[k] = out.headers[k] + QStringLiteral(", ") + v;
        } else {
            out.headers.insert(k, v);
        }
        if (k.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) {
            out.contentType = v;
        }
    }

    // Extract cookies from Set-Cookie
    for (const auto& [k, v] : hctx.headers) {
        if (k.compare(QLatin1String("Set-Cookie"), Qt::CaseInsensitive) != 0) continue;
        const QString first = v.section(QLatin1Char(';'), 0, 0);
        const int eq = first.indexOf(QLatin1Char('='));
        if (eq > 0) out.cookies.insert(first.left(eq).trimmed(), first.mid(eq + 1).trimmed());
    }
    if (req.sendCookies && !hctx.headers.isEmpty()) {
        storeSetCookies(out.url, hctx.headers);
    }

    // Timing breakdown in ms
    out.dnsMs = std::max(0.0, tDns * 1000.0);
    out.connectMs = std::max(0.0, (tConn - tDns) * 1000.0);
    out.tlsMs = tApp > 0 ? std::max(0.0, (tApp - tConn) * 1000.0) : 0.0;
    const double beforeTtfb = (tApp > 0 ? tApp : tConn);
    out.ttfbMs = std::max(0.0, (tStart - beforeTtfb) * 1000.0);
    out.downloadMs = std::max(0.0, (tTotal - tStart) * 1000.0);

    out.bodyBytes = wctx.buffer;
    out.sizeBytes = wctx.buffer.size();
    out.truncated = wctx.truncated;
    out.isSse = req.streamSse || out.contentType.contains(QLatin1String("text/event-stream"), Qt::CaseInsensitive);
    out.isBinary = looksBinary(out.contentType, out.bodyBytes);

    if (out.isBinary) {
        out.body = QStringLiteral("[Binary content — %1 — %2]")
                       .arg(out.sizeLabel(), out.contentType.isEmpty() ? QStringLiteral("unknown type") : out.contentType);
    } else {
        out.body = decodeBody(out.bodyBytes, out.contentType);
        if (out.truncated) {
            out.body += QStringLiteral("\n\n… truncated at %1 (raise the cap in Settings)").arg(out.sizeLabel());
        }
    }

    if (cancelFlag && cancelFlag->load()) {
        out.cancelled = true;
        out.error = QStringLiteral("Cancelled by user");
    } else if (res != CURLE_OK && !wctx.truncated) {
        const QString detail = errBuf[0] ? QString::fromUtf8(errBuf) : QString::fromUtf8(curl_easy_strerror(res));
        out.error = QStringLiteral("cURL error (%1): %2").arg(static_cast<int>(res)).arg(detail);
    }

    if (mime) curl_mime_free(mime);
    if (headerList) curl_slist_free_all(headerList);
    curl_easy_cleanup(curl);
    return out;
}

} // namespace core
