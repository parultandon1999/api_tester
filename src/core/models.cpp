#include "core/models.hpp"
#include "core/secret_vault.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <chrono>

namespace core {

QString newId() {
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

double nowEpochSeconds() {
    using namespace std::chrono;
    return duration_cast<duration<double>>(system_clock::now().time_since_epoch()).count();
}

QString dataDirPath() {
    return QDir::homePath() + QStringLiteral("/.api_tester");
}

// ---------------------------------------------------------------------------
// KeyValue
// ---------------------------------------------------------------------------
OrderedJson KeyValue::toJson() const {
    OrderedJson j{
        {"key", key.toStdString()},
        {"value", value.toStdString()},
        {"enabled", enabled},
        {"description", description.toStdString()},
        {"type", type.toStdString()},
        {"secret", secret},
    };
    if (!contentType.isEmpty()) j["content_type"] = contentType.toStdString();
    return j;
}

KeyValue KeyValue::fromJson(const OrderedJson& j) {
    KeyValue kv;
    if (!j.is_object()) return kv;
    kv.key = jStr(j, "key");
    kv.value = jStr(j, "value");
    kv.enabled = jBool(j, "enabled", true);
    kv.description = jStr(j, "description");
    kv.type = jStr(j, "type", QStringLiteral("text"));
    kv.secret = jBool(j, "secret", false);
    kv.contentType = jStr(j, "content_type");
    return kv;
}

QList<KeyValue> kvFromMap(const QMap<QString, QString>& map) {
    QList<KeyValue> out;
    out.reserve(map.size());
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        out.append({it.key(), it.value(), true, {}, QStringLiteral("text"), false});
    }
    return out;
}

QMap<QString, QString> kvToMap(const QList<KeyValue>& items) {
    QMap<QString, QString> out;
    for (const auto& i : items) {
        if (i.enabled && !i.key.isEmpty()) {
            out.insert(i.key, i.value);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// CookieItem
// ---------------------------------------------------------------------------
OrderedJson CookieItem::toJson() const {
    return OrderedJson{
        {"name", name.toStdString()},
        {"value", value.toStdString()},
        {"domain", domain.toStdString()},
        {"path", path.toStdString()},
        {"secure", secure},
        {"http_only", httpOnly},
        {"expires", expires},
    };
}

CookieItem CookieItem::fromJson(const OrderedJson& j) {
    CookieItem c;
    if (!j.is_object()) return c;
    c.name = jStr(j, "name");
    c.value = jStr(j, "value");
    c.domain = jStr(j, "domain");
    c.path = jStr(j, "path", QStringLiteral("/"));
    c.secure = jBool(j, "secure", false);
    c.httpOnly = jBool(j, "http_only", false);
    if (auto it = j.find("expires"); it != j.end() && it->is_number_integer()) {
        c.expires = it->get<qint64>();
    }
    return c;
}

// ---------------------------------------------------------------------------
// RequestItem
// ---------------------------------------------------------------------------
static OrderedJson kvListToJson(const QList<KeyValue>& list) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& kv : list) arr.push_back(kv.toJson());
    return arr;
}

static QList<KeyValue> kvListFromJson(const OrderedJson& j, const char* key) {
    QList<KeyValue> out;
    auto it = j.find(key);
    if (it != j.end() && it->is_array()) {
        for (const auto& el : *it) {
            out.append(KeyValue::fromJson(el));
        }
    }
    return out;
}

OrderedJson RequestItem::toJson() const {
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"method", method.toStdString()},
        {"url", url.toStdString()},
        {"headers", kvListToJson(headers)},
        {"params", kvListToJson(params)},
        {"form_data", kvListToJson(formData)},
        {"body", body.toStdString()},
        {"body_type", bodyType.toStdString()},
        {"binary_path", binaryPath.toStdString()},
        {"description", description.toStdString()},
        {"graphql_query", graphqlQuery.toStdString()},
        {"graphql_variables", graphqlVariables.toStdString()},
        {"auth_type", authType.toStdString()},
        {"auth_token", authToken.toStdString()},
        {"auth_username", authUsername.toStdString()},
        {"auth_password", authPassword.toStdString()},
        {"auth_key_name", authKeyName.toStdString()},
        {"auth_key_value", authKeyValue.toStdString()},
        {"auth_key_in", authKeyIn.toStdString()},
        {"aws_access_key", awsAccessKey.toStdString()},
        {"aws_secret_key", awsSecretKey.toStdString()},
        {"aws_region", awsRegion.toStdString()},
        {"aws_service", awsService.toStdString()},
        {"aws_session_token", awsSessionToken.toStdString()},
        {"oauth1_consumer_key", oauth1ConsumerKey.toStdString()},
        {"oauth1_consumer_secret", oauth1ConsumerSecret.toStdString()},
        {"oauth1_token", oauth1Token.toStdString()},
        {"oauth1_token_secret", oauth1TokenSecret.toStdString()},
        {"oauth1_sig_method", oauth1SigMethod.toStdString()},
        {"oauth1_add_to", oauth1AddTo.toStdString()},
        {"oauth1_realm", oauth1Realm.toStdString()},
        {"oauth_auth_url", oauthAuthUrl.toStdString()},
        {"oauth_token_url", oauthTokenUrl.toStdString()},
        {"oauth_client_id", oauthClientId.toStdString()},
        {"oauth_client_secret", oauthClientSecret.toStdString()},
        {"oauth_scope", oauthScope.toStdString()},
        {"oauth_grant_type", oauthGrantType.toStdString()},
        {"pre_request", preRequest.toStdString()},
        {"tests", tests.toStdString()},
        {"timeout", timeout},
        {"follow_redirects", followRedirects},
        {"verify_ssl", verifySsl},
        {"http2", http2},
        {"http3", http3},
        {"proxy", proxy.toStdString()},
        {"max_retries", maxRetries},
        {"send_cookies", sendCookies},
        {"stream_sse", streamSse},
        {"client_cert_path", clientCertPath.toStdString()},
        {"client_key_path", clientKeyPath.toStdString()},
        {"client_key_passphrase", clientKeyPassphrase.toStdString()},
        {"ca_cert_path", caCertPath.toStdString()},
        {"created", created},
        {"updated", updated},
    };
}

RequestItem RequestItem::fromJson(const OrderedJson& j) {
    RequestItem r;
    if (!j.is_object()) return r;
    r.id = jStr(j, "id");
    if (r.id.isEmpty()) r.id = newId();
    r.name = jStr(j, "name", QStringLiteral("New Request"));
    r.method = jStr(j, "method", QStringLiteral("GET")).toUpper();
    r.url = jStr(j, "url");
    r.headers = kvListFromJson(j, "headers");
    r.params = kvListFromJson(j, "params");
    r.formData = kvListFromJson(j, "form_data");
    r.body = jStr(j, "body");
    r.bodyType = jStr(j, "body_type", QStringLiteral("none"));
    r.binaryPath = jStr(j, "binary_path");
    r.description = jStr(j, "description");
    r.graphqlQuery = jStr(j, "graphql_query");
    r.graphqlVariables = jStr(j, "graphql_variables");
    r.authType = jStr(j, "auth_type", QStringLiteral("none"));
    r.authToken = jStr(j, "auth_token");
    r.authUsername = jStr(j, "auth_username");
    r.authPassword = jStr(j, "auth_password");
    r.authKeyName = jStr(j, "auth_key_name", QStringLiteral("X-API-Key"));
    r.authKeyValue = jStr(j, "auth_key_value");
    r.authKeyIn = jStr(j, "auth_key_in", QStringLiteral("header"));
    r.awsAccessKey = jStr(j, "aws_access_key");
    r.awsSecretKey = jStr(j, "aws_secret_key");
    r.awsRegion = jStr(j, "aws_region", QStringLiteral("us-east-1"));
    r.awsService = jStr(j, "aws_service", QStringLiteral("execute-api"));
    r.awsSessionToken = jStr(j, "aws_session_token");
    r.oauth1ConsumerKey = jStr(j, "oauth1_consumer_key");
    r.oauth1ConsumerSecret = jStr(j, "oauth1_consumer_secret");
    r.oauth1Token = jStr(j, "oauth1_token");
    r.oauth1TokenSecret = jStr(j, "oauth1_token_secret");
    r.oauth1SigMethod = jStr(j, "oauth1_sig_method", QStringLiteral("HMAC-SHA256"));
    r.oauth1AddTo = jStr(j, "oauth1_add_to", QStringLiteral("header"));
    r.oauth1Realm = jStr(j, "oauth1_realm");
    r.oauthAuthUrl = jStr(j, "oauth_auth_url");
    r.oauthTokenUrl = jStr(j, "oauth_token_url");
    r.oauthClientId = jStr(j, "oauth_client_id");
    r.oauthClientSecret = jStr(j, "oauth_client_secret");
    r.oauthScope = jStr(j, "oauth_scope");
    r.oauthGrantType = jStr(j, "oauth_grant_type", QStringLiteral("client_credentials"));
    r.preRequest = jStr(j, "pre_request");
    r.tests = jStr(j, "tests");
    r.timeout = jDouble(j, "timeout", 30.0);
    r.followRedirects = jBool(j, "follow_redirects", true);
    r.verifySsl = jBool(j, "verify_ssl", true);
    r.http2 = jBool(j, "http2", true);
    r.http3 = jBool(j, "http3", false);
    r.proxy = jStr(j, "proxy");
    r.maxRetries = jInt(j, "max_retries", 0);
    r.sendCookies = jBool(j, "send_cookies", true);
    r.streamSse = jBool(j, "stream_sse", false);
    r.clientCertPath = jStr(j, "client_cert_path");
    r.clientKeyPath = jStr(j, "client_key_path");
    r.clientKeyPassphrase = jStr(j, "client_key_passphrase");
    r.caCertPath = jStr(j, "ca_cert_path");
    r.created = jDouble(j, "created", nowEpochSeconds());
    r.updated = jDouble(j, "updated", nowEpochSeconds());
    return r;
}

RequestItem RequestItem::clone(const QString& newName) const {
    RequestItem c = *this;
    c.id = newId();
    c.name = newName.isEmpty() ? (name + QStringLiteral(" copy")) : newName;
    c.created = c.updated = nowEpochSeconds();
    return c;
}

// ---------------------------------------------------------------------------
// Folder
// ---------------------------------------------------------------------------
OrderedJson Folder::toJson() const {
    OrderedJson reqArr = OrderedJson::array();
    for (const auto& r : requests) reqArr.push_back(r.toJson());
    OrderedJson fldArr = OrderedJson::array();
    for (const auto& f : folders) fldArr.push_back(f.toJson());
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"description", description.toStdString()},
        {"auth_type", authType.toStdString()},
        {"auth_token", authToken.toStdString()},
        {"auth_username", authUsername.toStdString()},
        {"auth_password", authPassword.toStdString()},
        {"auth_key_name", authKeyName.toStdString()},
        {"auth_key_value", authKeyValue.toStdString()},
        {"auth_key_in", authKeyIn.toStdString()},
        {"pre_request", preRequest.toStdString()},
        {"tests", tests.toStdString()},
        {"requests", reqArr},
        {"folders", fldArr},
    };
}

Folder Folder::fromJson(const OrderedJson& j) {
    Folder f;
    if (!j.is_object()) return f;
    f.id = jStr(j, "id");
    if (f.id.isEmpty()) f.id = newId();
    f.name = jStr(j, "name", QStringLiteral("Folder"));
    f.description = jStr(j, "description");
    f.authType = jStr(j, "auth_type", QStringLiteral("inherit"));
    f.authToken = jStr(j, "auth_token");
    f.authUsername = jStr(j, "auth_username");
    f.authPassword = jStr(j, "auth_password");
    f.authKeyName = jStr(j, "auth_key_name", QStringLiteral("X-API-Key"));
    f.authKeyValue = jStr(j, "auth_key_value");
    f.authKeyIn = jStr(j, "auth_key_in", QStringLiteral("header"));
    f.preRequest = jStr(j, "pre_request");
    f.tests = jStr(j, "tests");
    if (auto it = j.find("requests"); it != j.end() && it->is_array()) {
        for (const auto& r : *it) f.requests.append(RequestItem::fromJson(r));
    }
    if (auto it = j.find("folders"); it != j.end() && it->is_array()) {
        for (const auto& sf : *it) f.folders.append(Folder::fromJson(sf));
    }
    return f;
}

void Folder::collectRequests(QList<RequestItem>& out) const {
    for (const auto& r : requests) out.append(r);
    for (const auto& f : folders) f.collectRequests(out);
}

bool Folder::removeRequestById(const QString& reqId) {
    for (int i = 0; i < requests.size(); ++i) {
        if (requests[i].id == reqId) {
            requests.removeAt(i);
            return true;
        }
    }
    for (auto& f : folders) {
        if (f.removeRequestById(reqId)) return true;
    }
    return false;
}

bool Folder::removeFolderById(const QString& folderId) {
    for (int i = 0; i < folders.size(); ++i) {
        if (folders[i].id == folderId) {
            folders.removeAt(i);
            return true;
        }
    }
    for (auto& f : folders) {
        if (f.removeFolderById(folderId)) return true;
    }
    return false;
}

RequestItem* Folder::findRequestById(const QString& reqId) {
    for (auto& r : requests) {
        if (r.id == reqId) return &r;
    }
    for (auto& f : folders) {
        if (auto* found = f.findRequestById(reqId)) return found;
    }
    return nullptr;
}

Folder* Folder::findFolderById(const QString& folderId) {
    if (id == folderId) return this;
    for (auto& f : folders) {
        if (auto* found = f.findFolderById(folderId)) return found;
    }
    return nullptr;
}

int Folder::requestCount() const {
    int count = requests.size();
    for (const auto& f : folders) count += f.requestCount();
    return count;
}

// ---------------------------------------------------------------------------
// Collection
// ---------------------------------------------------------------------------
OrderedJson Collection::toJson() const {
    OrderedJson fldArr = OrderedJson::array();
    for (const auto& f : folders) fldArr.push_back(f.toJson());
    OrderedJson reqArr = OrderedJson::array();
    for (const auto& r : requests) reqArr.push_back(r.toJson());
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"description", description.toStdString()},
        {"auth_type", authType.toStdString()},
        {"auth_token", authToken.toStdString()},
        {"auth_username", authUsername.toStdString()},
        {"auth_password", authPassword.toStdString()},
        {"auth_key_name", authKeyName.toStdString()},
        {"auth_key_value", authKeyValue.toStdString()},
        {"auth_key_in", authKeyIn.toStdString()},
        {"pre_request", preRequest.toStdString()},
        {"tests", tests.toStdString()},
        {"folders", fldArr},
        {"requests", reqArr},
        {"variables", kvListToJson(variables)},
    };
}

Collection Collection::fromJson(const OrderedJson& j) {
    Collection c;
    if (!j.is_object()) return c;
    c.id = jStr(j, "id");
    if (c.id.isEmpty()) c.id = newId();
    c.name = jStr(j, "name", QStringLiteral("Collection"));
    c.description = jStr(j, "description");
    c.authType = jStr(j, "auth_type", QStringLiteral("none"));
    c.authToken = jStr(j, "auth_token");
    c.authUsername = jStr(j, "auth_username");
    c.authPassword = jStr(j, "auth_password");
    c.authKeyName = jStr(j, "auth_key_name", QStringLiteral("X-API-Key"));
    c.authKeyValue = jStr(j, "auth_key_value");
    c.authKeyIn = jStr(j, "auth_key_in", QStringLiteral("header"));
    c.preRequest = jStr(j, "pre_request");
    c.tests = jStr(j, "tests");
    if (auto it = j.find("folders"); it != j.end() && it->is_array()) {
        for (const auto& f : *it) c.folders.append(Folder::fromJson(f));
    }
    if (auto it = j.find("requests"); it != j.end() && it->is_array()) {
        for (const auto& r : *it) c.requests.append(RequestItem::fromJson(r));
    }
    c.variables = kvListFromJson(j, "variables");
    return c;
}

OrderedJson TrashItem::toJson() const {
    return OrderedJson{
        {"id", id.toStdString()},
        {"kind", kind.toStdString()},
        {"name", name.toStdString()},
        {"collection_id", collectionId.toStdString()},
        {"collection_name", collectionName.toStdString()},
        {"deleted_at", deletedAt},
        {"payload", payload},
    };
}

TrashItem TrashItem::fromJson(const OrderedJson& j) {
    TrashItem t;
    if (!j.is_object()) return t;
    t.id = jStr(j, "id", newId());
    t.kind = jStr(j, "kind", QStringLiteral("request"));
    t.name = jStr(j, "name", QStringLiteral("Deleted item"));
    t.collectionId = jStr(j, "collection_id");
    t.collectionName = jStr(j, "collection_name");
    t.deletedAt = jDouble(j, "deleted_at", nowEpochSeconds());
    if (auto it = j.find("payload"); it != j.end()) t.payload = *it;
    return t;
}

void Collection::collectRequests(QList<RequestItem>& out) const {
    for (const auto& r : requests) out.append(r);
    for (const auto& f : folders) f.collectRequests(out);
}

bool Collection::removeRequestById(const QString& reqId) {
    for (int i = 0; i < requests.size(); ++i) {
        if (requests[i].id == reqId) {
            requests.removeAt(i);
            return true;
        }
    }
    for (auto& f : folders) {
        if (f.removeRequestById(reqId)) return true;
    }
    return false;
}

bool Collection::removeFolderById(const QString& folderId) {
    for (int i = 0; i < folders.size(); ++i) {
        if (folders[i].id == folderId) {
            folders.removeAt(i);
            return true;
        }
    }
    for (auto& f : folders) {
        if (f.removeFolderById(folderId)) return true;
    }
    return false;
}

RequestItem* Collection::findRequestById(const QString& reqId) {
    for (auto& r : requests) {
        if (r.id == reqId) return &r;
    }
    for (auto& f : folders) {
        if (auto* found = f.findRequestById(reqId)) return found;
    }
    return nullptr;
}

Folder* Collection::findFolderById(const QString& folderId) {
    for (auto& f : folders) {
        if (auto* found = f.findFolderById(folderId)) return found;
    }
    return nullptr;
}

int Collection::requestCount() const {
    int count = requests.size();
    for (const auto& f : folders) count += f.requestCount();
    return count;
}

InheritedContext resolveInheritedContext(const Collection& col, const QString& reqId) {
    InheritedContext out;
    QList<const Folder*> chain;
    std::function<bool(const QList<Folder>&, const QList<RequestItem>&)> findPath =
        [&](const QList<Folder>& fs, const QList<RequestItem>& rs) -> bool {
            for (const auto& r : rs) {
                if (r.id == reqId) return true;
            }
            for (const auto& f : fs) {
                chain.append(&f);
                if (findPath(f.folders, f.requests)) return true;
                chain.removeLast();
            }
            return false;
        };
    findPath(col.folders, col.requests);

    QStringList preList, testList;
    if (!col.preRequest.trimmed().isEmpty()) preList << col.preRequest;
    if (!col.tests.trimmed().isEmpty()) testList << col.tests;
    for (const auto* f : chain) {
        if (!f->preRequest.trimmed().isEmpty()) preList << f->preRequest;
        if (!f->tests.trimmed().isEmpty()) testList << f->tests;
    }
    out.preRequestChain = preList.join(QStringLiteral("\n;\n"));
    out.testsChain = testList.join(QStringLiteral("\n;\n"));

    for (int i = chain.size() - 1; i >= 0; --i) {
        const auto* f = chain[i];
        if (!f->authType.isEmpty() && f->authType != QLatin1String("inherit")) {
            out.authType = f->authType;
            out.authToken = f->authToken;
            out.authUsername = f->authUsername;
            out.authPassword = f->authPassword;
            out.authKeyName = f->authKeyName;
            out.authKeyValue = f->authKeyValue;
            out.authKeyIn = f->authKeyIn;
            out.authSourceLabel = col.name + QStringLiteral(" / ") + f->name;
            return out;
        }
    }
    if (!col.authType.isEmpty() && col.authType != QLatin1String("inherit") && col.authType != QLatin1String("none")) {
        out.authType = col.authType;
        out.authToken = col.authToken;
        out.authUsername = col.authUsername;
        out.authPassword = col.authPassword;
        out.authKeyName = col.authKeyName;
        out.authKeyValue = col.authKeyValue;
        out.authKeyIn = col.authKeyIn;
        out.authSourceLabel = col.name;
    }
    return out;
}

// ---------------------------------------------------------------------------
// VariableResolver
// ---------------------------------------------------------------------------
static const QStringList kFirstNames = {
    QStringLiteral("Alice"), QStringLiteral("Bob"), QStringLiteral("Carol"),
    QStringLiteral("Dave"), QStringLiteral("Erin"), QStringLiteral("Frank"),
    QStringLiteral("Grace"), QStringLiteral("Heidi"),
};

static const QStringList kLastNames = {
    QStringLiteral("Smith"), QStringLiteral("Jones"), QStringLiteral("Patel"),
    QStringLiteral("Garcia"), QStringLiteral("Chen"), QStringLiteral("Kumar"),
    QStringLiteral("Novak"), QStringLiteral("Silva"),
};

VariableResolver::VariableResolver(
    QMap<QString, QString> environment,
    QMap<QString, QString> collection,
    QMap<QString, QString> globals,
    QMap<QString, QString> runtime,
    int maxDepth)
    : m_globals(std::move(globals))
    , m_collection(std::move(collection))
    , m_environment(std::move(environment))
    , m_runtime(std::move(runtime))
    , m_maxDepth(maxDepth) {}

std::optional<QString> VariableResolver::lookup(const QString& name) const {
    for (const auto* scope : {&m_runtime, &m_environment, &m_collection, &m_globals}) {
        auto it = scope->constFind(name);
        if (it != scope->constEnd()) return it.value();
    }
    return std::nullopt;
}

QMap<QString, QString> VariableResolver::merged() const {
    QMap<QString, QString> out = m_globals;
    for (auto it = m_collection.constBegin(); it != m_collection.constEnd(); ++it)
        out.insert(it.key(), it.value());
    for (auto it = m_environment.constBegin(); it != m_environment.constEnd(); ++it)
        out.insert(it.key(), it.value());
    for (auto it = m_runtime.constBegin(); it != m_runtime.constEnd(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

std::optional<QString> VariableResolver::dynamicValue(const QString& name, const QString& arg) {
    const QString n = name.toLower();
    auto* rng = QRandomGenerator::global();
    if (n == QLatin1String("uuid") || n == QLatin1String("guid") || n == QLatin1String("randomuuid")) {
        return QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    if (n == QLatin1String("timestamp")) {
        return QString::number(QDateTime::currentSecsSinceEpoch());
    }
    if (n == QLatin1String("isotimestamp")) {
        return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    }
    if (n == QLatin1String("epochms") || n == QLatin1String("timestampms")) {
        return QString::number(QDateTime::currentMSecsSinceEpoch());
    }
    if (n == QLatin1String("randomint")) {
        int lo = 0, hi = 1000;
        if (!arg.isEmpty() && arg.contains(QLatin1Char('-'))) {
            const auto parts = arg.split(QLatin1Char('-'));
            bool ok1 = false, ok2 = false;
            const int a = parts[0].toInt(&ok1);
            const int b = parts[1].toInt(&ok2);
            if (ok1 && ok2 && b >= a) {
                lo = a;
                hi = b;
            }
        }
        return QString::number(rng->bounded(lo, hi + 1));
    }
    if (n == QLatin1String("randomstring")) {
        int len = 10;
        bool ok = false;
        if (!arg.isEmpty()) {
            int parsed = arg.toInt(&ok);
            if (ok) len = std::clamp(parsed, 1, 4096);
        }
        static const QString alphabet = QStringLiteral("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
        QString out;
        out.reserve(len);
        for (int i = 0; i < len; ++i) out.append(alphabet[rng->bounded(alphabet.size())]);
        return out;
    }
    if (n == QLatin1String("randomhex")) {
        int len = 16;
        bool ok = false;
        if (!arg.isEmpty()) {
            int parsed = arg.toInt(&ok);
            if (ok) len = std::clamp(parsed, 1, 256);
        }
        static const QString hex = QStringLiteral("0123456789abcdef");
        QString out;
        out.reserve(len);
        for (int i = 0; i < len; ++i) out.append(hex[rng->bounded(16)]);
        return out;
    }
    if (n == QLatin1String("randomfirstname")) {
        return kFirstNames[rng->bounded(kFirstNames.size())];
    }
    if (n == QLatin1String("randomlastname")) {
        return kLastNames[rng->bounded(kLastNames.size())];
    }
    if (n == QLatin1String("randomemail")) {
        return (kFirstNames[rng->bounded(kFirstNames.size())].toLower() + QLatin1Char('.') +
                kLastNames[rng->bounded(kLastNames.size())].toLower() + QStringLiteral("@example.com"));
    }
    if (n == QLatin1String("randomboolean")) {
        return rng->bounded(2) ? QStringLiteral("true") : QStringLiteral("false");
    }
    return std::nullopt;
}

QString VariableResolver::resolve(const QString& text) const {
    if (text.isEmpty() || !text.contains(QStringLiteral("{{"))) return text;

    static const QRegularExpression reDyn(QStringLiteral(R"(\{\{\$(\w+)(?::([^}]*))?\}\})"));
    static const QRegularExpression reVar(QStringLiteral(R"(\{\{\s*([^{}\s][^{}]*?)\s*\}\})"));

    QString out = text;
    for (int depth = 0; depth < m_maxDepth; ++depth) {
        const QString before = out;

        // Dynamic variables
        {
            QString replaced;
            int lastPos = 0;
            auto it = reDyn.globalMatch(out);
            while (it.hasNext()) {
                auto m = it.next();
                replaced.append(QStringView(out).mid(lastPos, m.capturedStart() - lastPos));
                auto dv = dynamicValue(m.captured(1), m.captured(2));
                replaced.append(dv.has_value() ? *dv : m.captured(0));
                lastPos = m.capturedEnd();
            }
            replaced.append(QStringView(out).mid(lastPos));
            out = std::move(replaced);
        }

        // Scoped variables
        {
            QString replaced;
            int lastPos = 0;
            auto it = reVar.globalMatch(out);
            while (it.hasNext()) {
                auto m = it.next();
                replaced.append(QStringView(out).mid(lastPos, m.capturedStart() - lastPos));
                const QString name = m.captured(1);
                auto val = lookup(name);
                if (val.has_value()) {
                    replaced.append(*val);
                } else {
                    unresolved.insert(name);
                    replaced.append(m.captured(0));
                }
                lastPos = m.capturedEnd();
            }
            replaced.append(QStringView(out).mid(lastPos));
            out = std::move(replaced);
        }

        if (out == before) break;
    }
    return out;
}

QMap<QString, QString> VariableResolver::resolveKvs(const QList<KeyValue>& items) const {
    QMap<QString, QString> out;
    for (const auto& i : items) {
        if (i.enabled && !i.key.trimmed().isEmpty()) {
            out.insert(resolve(i.key), resolve(i.value));
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Environment
// ---------------------------------------------------------------------------
OrderedJson Environment::toJson() const {
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"variables", kvListToJson(variables)},
        {"is_active", isActive},
    };
}

Environment Environment::fromJson(const OrderedJson& j) {
    Environment e;
    if (!j.is_object()) return e;
    e.id = jStr(j, "id");
    if (e.id.isEmpty()) e.id = newId();
    e.name = jStr(j, "name", QStringLiteral("Environment"));
    e.variables = kvListFromJson(j, "variables");
    e.isActive = jBool(j, "is_active", false);
    return e;
}

QMap<QString, QString> Environment::asMap() const {
    return kvToMap(variables);
}

void Environment::set(const QString& key, const QString& value) {
    for (auto& v : variables) {
        if (v.key == key) {
            v.value = value;
            v.enabled = true;
            return;
        }
    }
    variables.append({key, value, true, {}, QStringLiteral("text"), false});
}

void Environment::unset(const QString& key) {
    variables.erase(std::remove_if(variables.begin(), variables.end(),
                                   [&](const KeyValue& v) { return v.key == key; }),
                    variables.end());
}

QString Environment::resolve(const QString& text) const {
    return VariableResolver(asMap()).resolve(text);
}

// ---------------------------------------------------------------------------
// HistoryEntry
// ---------------------------------------------------------------------------
OrderedJson HistoryEntry::toJson() const {
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"method", method.toStdString()},
        {"url", url.toStdString()},
        {"status_code", statusCode},
        {"elapsed_ms", elapsedMs},
        {"size_bytes", sizeBytes},
        {"timestamp", timestamp},
        {"request", request},
        {"response_preview", responsePreview.toStdString()},
        {"error", error.toStdString()},
        {"tests_passed", testsPassed},
        {"tests_total", testsTotal},
    };
}

HistoryEntry HistoryEntry::fromJson(const OrderedJson& j) {
    HistoryEntry h;
    if (!j.is_object()) return h;
    h.id = jStr(j, "id");
    if (h.id.isEmpty()) h.id = newId();
    h.name = jStr(j, "name");
    h.method = jStr(j, "method", QStringLiteral("GET"));
    h.url = jStr(j, "url");
    h.statusCode = jInt(j, "status_code", 0);
    h.elapsedMs = jDouble(j, "elapsed_ms", 0.0);
    if (auto it = j.find("size_bytes"); it != j.end() && it->is_number_integer())
        h.sizeBytes = it->get<qint64>();
    h.timestamp = jDouble(j, "timestamp", nowEpochSeconds());
    if (auto it = j.find("request"); it != j.end() && it->is_object())
        h.request = *it;
    h.responsePreview = jStr(j, "response_preview");
    h.error = jStr(j, "error");
    h.testsPassed = jInt(j, "tests_passed", 0);
    h.testsTotal = jInt(j, "tests_total", 0);
    return h;
}

QString HistoryEntry::label() const {
    const QString stamp = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(timestamp))
                              .toLocalTime()
                              .toString(QStringLiteral("HH:mm:ss"));
    const QString status = error.isEmpty() ? QString::number(statusCode) : QStringLiteral("ERR");
    return QStringLiteral("%1  %2 %3  %4")
        .arg(stamp, method.leftJustified(6, QLatin1Char(' ')),
             status.rightJustified(4, QLatin1Char(' ')), url.left(70));
}

// ---------------------------------------------------------------------------
// Default Settings
// ---------------------------------------------------------------------------
OrderedJson defaultSettings() {
    return OrderedJson{
        // appearance
        {"theme", "dark"},
        {"accent", "blue"},
        {"density", "normal"},
        {"font_size", 10},
        {"mono_font", ""},
        {"ui_font", ""},
        {"show_toolbar", true},
        {"show_statusbar", true},
        {"tab_position", "top"},
        // editor
        {"editor_word_wrap", false},
        {"editor_line_numbers", true},
        {"editor_tab_width", 2},
        {"editor_auto_pairs", true},
        {"editor_format_on_load", false},
        // requests
        {"timeout", 30},
        {"follow_redirects", true},
        {"verify_ssl", true},
        {"http2", true},
        {"send_cookies", true},
        {"proxy", ""},
        {"max_retries", 0},
        {"max_body_mb", 25},
        {"default_headers", OrderedJson::array()},
        // scripts
        {"script_timeout", 5},
        {"stop_on_test_failure", false},
        // web runner
        {"web_runner_home", "http://localhost:3000"},
        {"web_runner_search", "https://duckduckgo.com/?q="},
        {"devtools_side", "right"},
        {"ignore_cert_errors", true},
        {"persistent_cookies", true},
        {"web_cache_mb", 250},
        {"gpu_mode", "auto"},
        {"smooth_scrolling", true},
        {"freeze_background_tabs", true},
        {"mute_background_tabs", false},
        {"web_default_zoom", 100},
        {"web_block_images", false},
        {"web_disable_js", false},
        {"web_user_agent", ""},
        {"web_custom_headers", OrderedJson::array()},
        {"web_restore_tabs", true},
        {"web_show_bookmarks", true},
        {"web_live_reload_path", ""},
        {"web_live_reload", false},
        {"extra_chromium_flags", ""},
        {"verbose_logging", false},
        // data
        {"auto_save", true},
        {"restore_tabs", true},
        {"max_history", 300},
        {"max_browser_history", 500},
        {"confirm_on_quit", true},
        {"backup_on_save", true},
    };
}

void mergeDefaultSettings(OrderedJson& settings) {
    if (!settings.is_object()) settings = OrderedJson::object();
    OrderedJson defs = defaultSettings();
    for (auto it = defs.begin(); it != defs.end(); ++it) {
        if (!settings.contains(it.key())) {
            settings[it.key()] = it.value();
        }
    }
}

// ---------------------------------------------------------------------------
// Storage
// ---------------------------------------------------------------------------
Storage::Storage(const QString& dir)
    : m_dataDir(dir.isEmpty() ? dataDirPath() : dir) {
    QDir().mkpath(m_dataDir);
    m_collectionsFile = m_dataDir + QStringLiteral("/collections.json");
    m_environmentsFile = m_dataDir + QStringLiteral("/environments.json");
    m_historyFile = m_dataDir + QStringLiteral("/history.json");
    m_settingsFile = m_dataDir + QStringLiteral("/settings.json");
    m_globalsFile = m_dataDir + QStringLiteral("/globals.json");
    m_sessionFile = m_dataDir + QStringLiteral("/session.json");
    m_browserFile = m_dataDir + QStringLiteral("/browser.json");
    m_cookiesFile = m_dataDir + QStringLiteral("/cookies.json");
    m_trashFile = m_dataDir + QStringLiteral("/trash.json");
}

OrderedJson Storage::loadJson(const QString& filePath, const OrderedJson& fallback) {
    QFile f(filePath);
    if (!f.exists()) return fallback;
    if (!f.open(QIODevice::ReadOnly)) return fallback;
    const QByteArray bytes = f.readAll();
    f.close();
    try {
        return OrderedJson::parse(bytes.constData(), bytes.constData() + bytes.size());
    } catch (...) {
        // Keep a backup of the corrupt file so the user can recover it
        const QString backup = filePath + QStringLiteral(".corrupt");
        QFile::remove(backup);
        QFile::rename(filePath, backup);
        return fallback;
    }
}

bool Storage::saveJsonAtomic(const QString& filePath, const OrderedJson& data, bool rotateBackup) {
    if (rotateBackup && m_backupEnabled && QFile::exists(filePath)) {
        const QString bak = filePath + QStringLiteral(".bak");
        QFile::remove(bak);
        QFile::copy(filePath, bak);
    }
    QSaveFile f(filePath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const std::string dumped = data.dump(2);
    if (f.write(dumped.data(), static_cast<qint64>(dumped.size())) < 0) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

QList<Collection> Storage::loadCollections() {
    OrderedJson raw = loadJson(m_collectionsFile, OrderedJson::array());
    if (raw.is_object() && raw.contains("collections")) raw = raw["collections"];
    QList<Collection> out;
    if (raw.is_array()) {
        for (const auto& c : raw) out.append(Collection::fromJson(c));
    }
    return out;
}

void Storage::saveCollections(const QList<Collection>& collections) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& c : collections) arr.push_back(c.toJson());
    saveJsonAtomic(m_collectionsFile, OrderedJson{{"version", kSchemaVersion}, {"collections", arr}}, true);
}

static OrderedJson kvListToVaultJson(const QList<KeyValue>& list) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& kv : list) {
        OrderedJson j = kv.toJson();
        if (kv.secret && !kv.value.isEmpty()) {
            j["value"] = vault::protect(kv.value).toStdString();
        }
        arr.push_back(std::move(j));
    }
    return arr;
}

static QList<KeyValue> kvListFromVaultJson(const OrderedJson& arr) {
    QList<KeyValue> out;
    if (!arr.is_array()) return out;
    for (const auto& el : arr) {
        KeyValue kv = KeyValue::fromJson(el);
        if (vault::isEncrypted(kv.value)) {
            kv.value = vault::unprotect(kv.value);
            kv.secret = true;
        }
        out.append(std::move(kv));
    }
    return out;
}

QList<Environment> Storage::loadEnvironments() {
    OrderedJson raw = loadJson(m_environmentsFile, OrderedJson::array());
    if (raw.is_object() && raw.contains("environments")) raw = raw["environments"];
    QList<Environment> out;
    if (raw.is_array()) {
        for (const auto& e : raw) {
            Environment env = Environment::fromJson(e);
            if (e.is_object() && e.contains("variables")) {
                env.variables = kvListFromVaultJson(e["variables"]);
            }
            out.append(std::move(env));
        }
    }
    return out;
}

void Storage::saveEnvironments(const QList<Environment>& envs) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& e : envs) {
        OrderedJson ej = e.toJson();
        ej["variables"] = kvListToVaultJson(e.variables);
        arr.push_back(std::move(ej));
    }
    saveJsonAtomic(m_environmentsFile, OrderedJson{{"version", kSchemaVersion}, {"environments", arr}}, true);
}

QList<KeyValue> Storage::loadGlobals() {
    OrderedJson raw = loadJson(m_globalsFile, OrderedJson::array());
    return kvListFromVaultJson(raw);
}

void Storage::saveGlobals(const QList<KeyValue>& items) {
    saveJsonAtomic(m_globalsFile, kvListToVaultJson(items), true);
}

QList<HistoryEntry> Storage::loadHistory(int limit) {
    if (!m_historyCache.has_value()) {
        OrderedJson raw = loadJson(m_historyFile, OrderedJson::array());
        QList<HistoryEntry> list;
        if (raw.is_array()) {
            for (const auto& h : raw) list.append(HistoryEntry::fromJson(h));
        }
        m_historyCache = std::move(list);
    }
    if (limit <= 0) return {};
    return m_historyCache->mid(0, limit);
}

void Storage::saveHistory(const QList<HistoryEntry>* overrideList) {
    if (overrideList) m_historyCache = *overrideList;
    if (!m_historyCache.has_value()) m_historyCache = QList<HistoryEntry>{};
    const OrderedJson settings = loadSettings();
    const int limit = std::max(0, jInt(settings, "max_history", 300));
    if (m_historyCache->size() > limit) {
        m_historyCache->resize(limit);
    }
    OrderedJson arr = OrderedJson::array();
    for (const auto& h : *m_historyCache) arr.push_back(h.toJson());
    saveJsonAtomic(m_historyFile, arr, false);
}

void Storage::addHistory(const HistoryEntry& entry) {
    if (!m_historyCache.has_value()) loadHistory();
    m_historyCache->prepend(entry);
}

void Storage::clearHistory() {
    m_historyCache = QList<HistoryEntry>{};
    saveHistory();
}

OrderedJson Storage::loadSettings() {
    OrderedJson stored = loadJson(m_settingsFile, OrderedJson::object());
    mergeDefaultSettings(stored);
    return stored;
}

void Storage::saveSettings(const OrderedJson& settings) {
    saveJsonAtomic(m_settingsFile, settings, true);
}

QList<OrderedJson> Storage::loadSession() {
    OrderedJson raw = loadJson(m_sessionFile, OrderedJson::array());
    QList<OrderedJson> out;
    if (raw.is_array()) {
        for (const auto& s : raw) {
            if (s.is_object()) out.append(s);
        }
    }
    return out;
}

void Storage::saveSession(const QList<OrderedJson>& tabs) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& t : tabs) arr.push_back(t);
    saveJsonAtomic(m_sessionFile, arr, false);
}

OrderedJson Storage::loadBrowser() {
    OrderedJson raw = loadJson(m_browserFile, OrderedJson::object());
    if (!raw.is_object()) raw = OrderedJson::object();
    if (!raw.contains("bookmarks")) raw["bookmarks"] = OrderedJson::array();
    if (!raw.contains("history")) raw["history"] = OrderedJson::array();
    if (!raw.contains("tabs")) raw["tabs"] = OrderedJson::array();
    if (!raw.contains("zoom")) raw["zoom"] = OrderedJson::object();
    return raw;
}

void Storage::saveBrowser(const OrderedJson& data) {
    saveJsonAtomic(m_browserFile, data, false);
}

QList<CookieItem> Storage::loadCookies() {
    OrderedJson raw = loadJson(m_cookiesFile, OrderedJson::array());
    QList<CookieItem> out;
    if (raw.is_array()) {
        for (const auto& c : raw) out.append(CookieItem::fromJson(c));
    }
    return out;
}

void Storage::saveCookies(const QList<CookieItem>& cookies) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& c : cookies) arr.push_back(c.toJson());
    saveJsonAtomic(m_cookiesFile, arr, false);
}

QList<TrashItem> Storage::loadTrash() {
    QList<TrashItem> out;
    OrderedJson raw = loadJson(m_trashFile, OrderedJson::array());
    if (raw.is_array()) {
        for (const auto& j : raw) out.append(TrashItem::fromJson(j));
    }
    return out;
}

void Storage::saveTrash(const QList<TrashItem>& items) {
    OrderedJson arr = OrderedJson::array();
    for (const auto& t : items) arr.push_back(t.toJson());
    saveJsonAtomic(m_trashFile, arr, false);
}

bool Storage::exportWorkspaceBackup(const QString& path) {
    OrderedJson bundle{
        {"format", "api-tester-backup"},
        {"version", kSchemaVersion},
        {"exported_at", QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString()},
        {"collections", loadJson(m_collectionsFile, OrderedJson::object())},
        {"environments", loadJson(m_environmentsFile, OrderedJson::object())},
        {"globals", loadJson(m_globalsFile, OrderedJson::array())},
        {"settings", loadSettings()},
        {"browser", loadBrowser()},
        {"cookies", loadJson(m_cookiesFile, OrderedJson::array())},
    };
    return saveJsonAtomic(path, bundle, false);
}

bool Storage::importWorkspaceBackup(const QString& path, QString* errorOut) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open backup file.");
        return false;
    }
    try {
        const QByteArray bytes = f.readAll();
        OrderedJson bundle = OrderedJson::parse(bytes.constData(), bytes.constData() + bytes.size());
        if (!bundle.is_object() || jStr(bundle, "format") != QStringLiteral("api-tester-backup")) {
            if (errorOut) *errorOut = QStringLiteral("Not a valid API Tester backup file.");
            return false;
        }
        if (bundle.contains("collections")) saveJsonAtomic(m_collectionsFile, bundle["collections"], true);
        if (bundle.contains("environments")) saveJsonAtomic(m_environmentsFile, bundle["environments"], true);
        if (bundle.contains("globals")) saveJsonAtomic(m_globalsFile, bundle["globals"], true);
        if (bundle.contains("settings")) saveJsonAtomic(m_settingsFile, bundle["settings"], true);
        if (bundle.contains("browser")) saveJsonAtomic(m_browserFile, bundle["browser"], true);
        if (bundle.contains("cookies")) saveJsonAtomic(m_cookiesFile, bundle["cookies"], true);
        return true;
    } catch (const std::exception& e) {
        if (errorOut) *errorOut = QString::fromUtf8(e.what());
        return false;
    }
}

} // namespace core
