#pragma once

#include <QDir>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <nlohmann/json.hpp>

#include <optional>
#include <vector>

namespace core {

using OrderedJson = nlohmann::ordered_json;

inline constexpr int kSchemaVersion = 2;

QString newId();
double nowEpochSeconds();
QString dataDirPath();

// ---------------------------------------------------------------------------
// KeyValue
// ---------------------------------------------------------------------------
struct KeyValue {
    QString key;
    QString value;
    bool enabled = true;
    QString description;
    QString type = QStringLiteral("text"); // "text" | "file"
    bool secret = false;                   // mask value in UI tables
    QString contentType;                   // optional per-part Content-Type (multipart form-data)

    OrderedJson toJson() const;
    static KeyValue fromJson(const OrderedJson& j);
};

QList<KeyValue> kvFromMap(const QMap<QString, QString>& map);
QMap<QString, QString> kvToMap(const QList<KeyValue>& items);

// ---------------------------------------------------------------------------
// CookieItem (for the global Cookie Manager)
// ---------------------------------------------------------------------------
struct CookieItem {
    QString name;
    QString value;
    QString domain;
    QString path = QStringLiteral("/");
    bool secure = false;
    bool httpOnly = false;
    qint64 expires = 0; // epoch seconds, 0 = session

    OrderedJson toJson() const;
    static CookieItem fromJson(const OrderedJson& j);
};

// ---------------------------------------------------------------------------
// RequestItem
// ---------------------------------------------------------------------------
struct RequestItem {
    QString id = newId();
    QString name = QStringLiteral("New Request");
    QString method = QStringLiteral("GET");
    QString url;
    QList<KeyValue> headers;
    QList<KeyValue> params;
    QList<KeyValue> formData;
    QString body;
    QString bodyType = QStringLiteral("none"); // none|json|raw|x-www-form-urlencoded|form-data|graphql|binary
    QString binaryPath;
    QString description;

    // GraphQL
    QString graphqlQuery;
    QString graphqlVariables;

    // Auth: none|bearer|basic|digest|api-key|ntlm|aws-sigv4|oauth1|oauth2
    QString authType = QStringLiteral("none");
    QString authToken;
    QString authUsername;
    QString authPassword;
    QString authKeyName = QStringLiteral("X-API-Key");
    QString authKeyValue;
    QString authKeyIn = QStringLiteral("header"); // header|query

    // AWS SigV4
    QString awsAccessKey;
    QString awsSecretKey;
    QString awsRegion = QStringLiteral("us-east-1");
    QString awsService = QStringLiteral("execute-api");
    QString awsSessionToken;

    // OAuth 1.0 (RFC 5849)
    QString oauth1ConsumerKey;
    QString oauth1ConsumerSecret;
    QString oauth1Token;
    QString oauth1TokenSecret;
    QString oauth1SigMethod = QStringLiteral("HMAC-SHA256"); // HMAC-SHA256|HMAC-SHA1|PLAINTEXT
    QString oauth1AddTo = QStringLiteral("header");            // header|query
    QString oauth1Realm;

    // OAuth 2.0
    QString oauthAuthUrl;
    QString oauthTokenUrl;
    QString oauthClientId;
    QString oauthClientSecret;
    QString oauthScope;
    QString oauthGrantType = QStringLiteral("client_credentials"); // client_credentials|password|authorization_code_pkce

    // Scripts (JavaScript pm.* sandbox)
    QString preRequest;
    QString tests;

    // Per-request settings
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

    double created = nowEpochSeconds();
    double updated = nowEpochSeconds();

    OrderedJson toJson() const;
    static RequestItem fromJson(const OrderedJson& j);
    RequestItem clone(const QString& newName = {}) const;
};

// ---------------------------------------------------------------------------
// Folder & Collection
// ---------------------------------------------------------------------------
struct Folder {
    QString id = newId();
    QString name = QStringLiteral("New Folder");
    QString description;
    QString authType = QStringLiteral("inherit"); // inherit|none|bearer|basic|api-key
    QString authToken;
    QString authUsername;
    QString authPassword;
    QString authKeyName = QStringLiteral("X-API-Key");
    QString authKeyValue;
    QString authKeyIn = QStringLiteral("header");
    QString preRequest;
    QString tests;
    QList<RequestItem> requests;
    QList<Folder> folders;

    OrderedJson toJson() const;
    static Folder fromJson(const OrderedJson& j);

    void collectRequests(QList<RequestItem>& out) const;
    bool removeRequestById(const QString& reqId);
    bool removeFolderById(const QString& folderId);
    RequestItem* findRequestById(const QString& reqId);
    Folder* findFolderById(const QString& folderId);
    int requestCount() const;
};

struct Collection {
    QString id = newId();
    QString name = QStringLiteral("New Collection");
    QString description;
    QString authType = QStringLiteral("none"); // none|bearer|basic|api-key
    QString authToken;
    QString authUsername;
    QString authPassword;
    QString authKeyName = QStringLiteral("X-API-Key");
    QString authKeyValue;
    QString authKeyIn = QStringLiteral("header");
    QString preRequest;
    QString tests;
    QList<Folder> folders;
    QList<RequestItem> requests;
    QList<KeyValue> variables;

    OrderedJson toJson() const;
    static Collection fromJson(const OrderedJson& j);

    void collectRequests(QList<RequestItem>& out) const;
    bool removeRequestById(const QString& reqId);
    bool removeFolderById(const QString& folderId);
    RequestItem* findRequestById(const QString& reqId);
    Folder* findFolderById(const QString& folderId);
    int requestCount() const;
};

struct InheritedContext {
    QString authType = QStringLiteral("none");
    QString authToken;
    QString authUsername;
    QString authPassword;
    QString authKeyName = QStringLiteral("X-API-Key");
    QString authKeyValue;
    QString authKeyIn = QStringLiteral("header");
    QString authSourceLabel;
    QString preRequestChain;
    QString testsChain;
};

InheritedContext resolveInheritedContext(const Collection& col, const QString& reqId);

struct TrashItem {
    QString id = newId();
    QString kind;           // "request" | "folder" | "collection"
    QString name;
    QString collectionId;
    QString collectionName;
    double deletedAt = nowEpochSeconds();
    OrderedJson payload = nullptr;

    OrderedJson toJson() const;
    static TrashItem fromJson(const OrderedJson& j);
};

// ---------------------------------------------------------------------------
// Environment & VariableResolver
// ---------------------------------------------------------------------------
class VariableResolver {
public:
    VariableResolver(
        QMap<QString, QString> environment = {},
        QMap<QString, QString> collection = {},
        QMap<QString, QString> globals = {},
        QMap<QString, QString> runtime = {},
        int maxDepth = 8);

    std::optional<QString> lookup(const QString& name) const;
    QMap<QString, QString> merged() const;
    QString resolve(const QString& text) const;
    QMap<QString, QString> resolveKvs(const QList<KeyValue>& items) const;

    mutable QSet<QString> unresolved;

private:
    static std::optional<QString> dynamicValue(const QString& name, const QString& arg);

    QMap<QString, QString> m_globals;
    QMap<QString, QString> m_collection;
    QMap<QString, QString> m_environment;
    QMap<QString, QString> m_runtime;
    int m_maxDepth;
};

struct Environment {
    QString id = newId();
    QString name = QStringLiteral("New Environment");
    QList<KeyValue> variables;
    bool isActive = false;

    OrderedJson toJson() const;
    static Environment fromJson(const OrderedJson& j);

    QMap<QString, QString> asMap() const;
    void set(const QString& key, const QString& value);
    void unset(const QString& key);
    QString resolve(const QString& text) const;
};

// ---------------------------------------------------------------------------
// HistoryEntry
// ---------------------------------------------------------------------------
struct HistoryEntry {
    QString id = newId();
    QString name;
    QString method = QStringLiteral("GET");
    QString url;
    int statusCode = 0;
    double elapsedMs = 0.0;
    qint64 sizeBytes = 0;
    double timestamp = nowEpochSeconds();
    OrderedJson request = nullptr;
    QString responsePreview;
    QString error;
    int testsPassed = 0;
    int testsTotal = 0;

    OrderedJson toJson() const;
    static HistoryEntry fromJson(const OrderedJson& j);
    QString label() const;
};

// ---------------------------------------------------------------------------
// Default Settings
// ---------------------------------------------------------------------------
OrderedJson defaultSettings();
void mergeDefaultSettings(OrderedJson& settings);

// ---------------------------------------------------------------------------
// Atomic JSON Storage (~/.api_tester/)
// ---------------------------------------------------------------------------
class Storage {
public:
    explicit Storage(const QString& dir = {});

    QString dataDir() const { return m_dataDir; }
    void setBackupEnabled(bool enabled) { m_backupEnabled = enabled; }
    bool backupEnabled() const { return m_backupEnabled; }

    QList<Collection> loadCollections();
    void saveCollections(const QList<Collection>& collections);

    QList<Environment> loadEnvironments();
    void saveEnvironments(const QList<Environment>& envs);

    QList<KeyValue> loadGlobals();
    void saveGlobals(const QList<KeyValue>& items);

    QList<HistoryEntry> loadHistory(int limit = 300);
    void saveHistory(const QList<HistoryEntry>* overrideList = nullptr);
    void addHistory(const HistoryEntry& entry);
    void clearHistory();

    OrderedJson loadSettings();
    void saveSettings(const OrderedJson& settings);

    QList<OrderedJson> loadSession();
    void saveSession(const QList<OrderedJson>& tabs);

    OrderedJson loadBrowser();
    void saveBrowser(const OrderedJson& data);

    QList<CookieItem> loadCookies();
    void saveCookies(const QList<CookieItem>& cookies);

    QList<TrashItem> loadTrash();
    void saveTrash(const QList<TrashItem>& items);

    // Backup export / import
    bool exportWorkspaceBackup(const QString& path);
    bool importWorkspaceBackup(const QString& path, QString* errorOut = nullptr);

private:
    OrderedJson loadJson(const QString& filePath, const OrderedJson& fallback);
    bool saveJsonAtomic(const QString& filePath, const OrderedJson& data, bool rotateBackup = false);

    QString m_dataDir;
    QString m_collectionsFile;
    QString m_environmentsFile;
    QString m_historyFile;
    QString m_settingsFile;
    QString m_globalsFile;
    QString m_sessionFile;
    QString m_browserFile;
    QString m_cookiesFile;
    QString m_trashFile;

    std::optional<QList<HistoryEntry>> m_historyCache;
    bool m_backupEnabled = true;
};

// Small JSON <-> QString helpers
inline QString jStr(const OrderedJson& j, const char* key, const QString& fallback = {}) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return fallback;
    if (it->is_string()) return QString::fromStdString(it->get<std::string>());
    if (it->is_boolean()) return it->get<bool>() ? QStringLiteral("true") : QStringLiteral("false");
    if (it->is_number_integer()) return QString::number(it->get<qint64>());
    if (it->is_number_float()) return QString::number(it->get<double>());
    return QString::fromStdString(it->dump());
}

inline bool jBool(const OrderedJson& j, const char* key, bool fallback = false) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

inline int jInt(const OrderedJson& j, const char* key, int fallback = 0) {
    auto it = j.find(key);
    if (it == j.end()) return fallback;
    if (it->is_number_integer()) return static_cast<int>(it->get<qint64>());
    if (it->is_number_float()) return static_cast<int>(it->get<double>());
    if (it->is_string()) {
        bool ok = false;
        int v = QString::fromStdString(it->get<std::string>()).toInt(&ok);
        return ok ? v : fallback;
    }
    return fallback;
}

inline double jDouble(const OrderedJson& j, const char* key, double fallback = 0.0) {
    auto it = j.find(key);
    if (it == j.end()) return fallback;
    if (it->is_number()) return it->get<double>();
    if (it->is_string()) {
        bool ok = false;
        double v = QString::fromStdString(it->get<std::string>()).toDouble(&ok);
        return ok ? v : fallback;
    }
    return fallback;
}

} // namespace core
