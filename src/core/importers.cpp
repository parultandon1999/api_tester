#include "core/importers.hpp"

#include <QUrl>
#include <QUrlQuery>

#ifdef HAS_YAML_CPP
#include <yaml-cpp/yaml.h>
#endif

namespace core {

namespace {

const QStringList kHttpMethods = {
    QStringLiteral("get"), QStringLiteral("post"), QStringLiteral("put"),
    QStringLiteral("patch"), QStringLiteral("delete"), QStringLiteral("head"),
    QStringLiteral("options"), QStringLiteral("trace"),
};

#ifdef HAS_YAML_CPP
OrderedJson yamlNodeToJson(const YAML::Node& node) {
    switch (node.Type()) {
    case YAML::NodeType::Null:
    case YAML::NodeType::Undefined:
        return nullptr;
    case YAML::NodeType::Scalar: {
        bool b = false;
        if (YAML::convert<bool>::decode(node, b) &&
            (node.Scalar() == "true" || node.Scalar() == "false")) {
            return b;
        }
        qint64 i = 0;
        if (node.Tag() != "!" && YAML::convert<qint64>::decode(node, i) &&
            node.Scalar().find('.') == std::string::npos) {
            return i;
        }
        double d = 0.0;
        if (node.Tag() != "!" && YAML::convert<double>::decode(node, d) &&
            node.Scalar().find('.') != std::string::npos) {
            return d;
        }
        return node.Scalar();
    }
    case YAML::NodeType::Sequence: {
        OrderedJson arr = OrderedJson::array();
        for (const auto& item : node) arr.push_back(yamlNodeToJson(item));
        return arr;
    }
    case YAML::NodeType::Map: {
        OrderedJson obj = OrderedJson::object();
        for (const auto& kv : node) {
            obj[kv.first.as<std::string>()] = yamlNodeToJson(kv.second);
        }
        return obj;
    }
    }
    return nullptr;
}
#endif

OrderedJson exampleForSchema(const OrderedJson& schema, const OrderedJson& spec, int depth = 0) {
    if (!schema.is_object() || depth > 6) return OrderedJson::object();

    if (schema.contains("$ref") && schema["$ref"].is_string()) {
        const QString ref = QString::fromStdString(schema["$ref"].get<std::string>());
        if (ref.startsWith(QLatin1String("#/"))) {
            const OrderedJson* node = &spec;
            for (const auto& part : ref.mid(2).split(QLatin1Char('/'))) {
                const std::string key = part.toStdString();
                if (node->is_object() && node->contains(key)) {
                    node = &(*node)[key];
                } else {
                    return OrderedJson::object();
                }
            }
            return exampleForSchema(*node, spec, depth + 1);
        }
        return OrderedJson::object();
    }

    if (schema.contains("example")) return schema["example"];
    if (schema.contains("default")) return schema["default"];

    for (const char* comb : {"allOf", "oneOf", "anyOf"}) {
        if (schema.contains(comb) && schema[comb].is_array() && !schema[comb].empty()) {
            if (std::string(comb) == "allOf") {
                OrderedJson merged = OrderedJson::object();
                for (const auto& sub : schema[comb]) {
                    auto v = exampleForSchema(sub, spec, depth + 1);
                    if (v.is_object()) {
                        for (auto it = v.begin(); it != v.end(); ++it) merged[it.key()] = it.value();
                    }
                }
                return merged;
            }
            return exampleForSchema(schema[comb][0], spec, depth + 1);
        }
    }

    const QString t = jStr(schema, "type");
    if (t == QLatin1String("object") || schema.contains("properties")) {
        OrderedJson obj = OrderedJson::object();
        if (schema.contains("properties") && schema["properties"].is_object()) {
            for (auto it = schema["properties"].begin(); it != schema["properties"].end(); ++it) {
                obj[it.key()] = exampleForSchema(it.value(), spec, depth + 1);
            }
        }
        return obj;
    }
    if (t == QLatin1String("array")) {
        OrderedJson arr = OrderedJson::array();
        arr.push_back(schema.contains("items") ? exampleForSchema(schema["items"], spec, depth + 1) : OrderedJson::object());
        return arr;
    }
    if (t == QLatin1String("integer")) return jInt(schema, "minimum", 0);
    if (t == QLatin1String("number")) return 0.0;
    if (t == QLatin1String("boolean")) return true;
    if (t == QLatin1String("string")) {
        if (schema.contains("enum") && schema["enum"].is_array() && !schema["enum"].empty()) {
            return schema["enum"][0];
        }
        const QString fmt = jStr(schema, "format");
        if (fmt == QLatin1String("date-time")) return "2026-01-01T00:00:00Z";
        if (fmt == QLatin1String("date")) return "2026-01-01";
        if (fmt == QLatin1String("email")) return "user@example.com";
        if (fmt == QLatin1String("uuid")) return "00000000-0000-0000-0000-000000000000";
        if (fmt == QLatin1String("uri")) return "https://example.com";
        return "string";
    }
    return nullptr;
}

QString baseUrlFromSpec(const OrderedJson& spec) {
    if (spec.contains("servers") && spec["servers"].is_array() && !spec["servers"].empty()) {
        const auto& s = spec["servers"][0];
        QString url = jStr(s, "url");
        if (s.contains("variables") && s["variables"].is_object()) {
            for (auto it = s["variables"].begin(); it != s["variables"].end(); ++it) {
                url.replace(QLatin1Char('{') + QString::fromStdString(it.key()) + QLatin1Char('}'),
                            jStr(it.value(), "default"));
            }
        }
        while (url.endsWith(QLatin1Char('/'))) url.chop(1);
        return url;
    }
    const QString host = jStr(spec, "host");
    if (!host.isEmpty()) {
        QString scheme = QStringLiteral("https");
        if (spec.contains("schemes") && spec["schemes"].is_array() && !spec["schemes"].empty()) {
            scheme = QString::fromStdString(spec["schemes"][0].get<std::string>());
        }
        QString bp = jStr(spec, "basePath");
        while (bp.endsWith(QLatin1Char('/'))) bp.chop(1);
        return scheme + QStringLiteral("://") + host + bp;
    }
    return QStringLiteral("{{base_url}}");
}

QString pmUrl(const OrderedJson& url, QList<KeyValue>& paramsOut) {
    if (url.is_string()) return QString::fromStdString(url.get<std::string>());
    if (!url.is_object()) return {};
    QString raw = jStr(url, "raw");
    if (url.contains("query") && url["query"].is_array()) {
        for (const auto& q : url["query"]) {
            if (!q.is_object()) continue;
            const QString k = jStr(q, "key");
            if (!k.isEmpty()) {
                paramsOut.append({k, jStr(q, "value"), !jBool(q, "disabled", false),
                                  jStr(q, "description").left(120), QStringLiteral("text"), false});
            }
        }
    }
    if (!raw.isEmpty() && raw.contains(QLatin1Char('?')) && !paramsOut.isEmpty()) {
        raw = raw.section(QLatin1Char('?'), 0, 0);
    }
    return raw;
}

QString pmAuthVal(const OrderedJson& auth, const char* section, const char* key, const QString& def = {}) {
    if (!auth.contains(section)) return def;
    const auto& sec = auth[section];
    if (sec.is_array()) {
        for (const auto& entry : sec) {
            if (entry.is_object() && jStr(entry, "key") == QLatin1String(key)) {
                return jStr(entry, "value", def);
            }
        }
    } else if (sec.is_object()) {
        return jStr(sec, key, def);
    }
    return def;
}

RequestItem pmRequest(const OrderedJson& node) {
    RequestItem item;
    item.name = jStr(node, "name", QStringLiteral("Request"));
    const OrderedJson req = (node.contains("request") && node["request"].is_object())
        ? node["request"]
        : OrderedJson{{"method", "GET"}, {"url", node.contains("request") && node["request"].is_string() ? node["request"].get<std::string>() : ""}};

    item.method = jStr(req, "method", QStringLiteral("GET")).toUpper();
    if (req.contains("url")) item.url = pmUrl(req["url"], item.params);
    item.description = jStr(req, "description").left(500);

    if (req.contains("header") && req["header"].is_array()) {
        for (const auto& h : req["header"]) {
            if (!h.is_object()) continue;
            const QString k = jStr(h, "key");
            if (!k.isEmpty()) {
                item.headers.append({k, jStr(h, "value"), !jBool(h, "disabled", false),
                                     jStr(h, "description").left(120), QStringLiteral("text"), false});
            }
        }
    }

    if (req.contains("body") && req["body"].is_object()) {
        const auto& b = req["body"];
        const QString mode = jStr(b, "mode");
        if (mode == QLatin1String("raw")) {
            const QString raw = jStr(b, "raw");
            QString lang;
            if (b.contains("options") && b["options"].is_object() && b["options"].contains("raw")) {
                lang = jStr(b["options"]["raw"], "language");
            }
            item.body = raw;
            const QString s = raw.trimmed();
            item.bodyType = (lang == QLatin1String("json") || s.startsWith(QLatin1Char('{')) || s.startsWith(QLatin1Char('[')))
                ? QStringLiteral("json") : QStringLiteral("raw");
        } else if (mode == QLatin1String("graphql") && b.contains("graphql")) {
            item.bodyType = QStringLiteral("graphql");
            item.graphqlQuery = jStr(b["graphql"], "query");
            const auto& g = b["graphql"];
            if (g.contains("variables")) {
                item.graphqlVariables = g["variables"].is_string()
                    ? QString::fromStdString(g["variables"].get<std::string>())
                    : QString::fromStdString(g["variables"].dump(2));
            }
        } else if (mode == QLatin1String("urlencoded") || mode == QLatin1String("formdata")) {
            item.bodyType = (mode == QLatin1String("urlencoded")) ? QStringLiteral("x-www-form-urlencoded") : QStringLiteral("form-data");
            const std::string key = mode.toStdString();
            if (b.contains(key) && b[key].is_array()) {
                for (const auto& f : b[key]) {
                    if (!f.is_object()) continue;
                    const QString k = jStr(f, "key");
                    if (!k.isEmpty()) {
                        QString v = jStr(f, "value");
                        if (v.isEmpty()) v = jStr(f, "src");
                        item.formData.append({k, v, !jBool(f, "disabled", false), {},
                                              jStr(f, "type") == QLatin1String("file") ? QStringLiteral("file") : QStringLiteral("text"), false});
                    }
                }
            }
        }
    }

    if (req.contains("auth") && req["auth"].is_object()) {
        const auto& a = req["auth"];
        const QString kind = jStr(a, "type");
        if (kind == QLatin1String("bearer")) {
            item.authType = QStringLiteral("bearer");
            item.authToken = pmAuthVal(a, "bearer", "token");
        } else if (kind == QLatin1String("basic")) {
            item.authType = QStringLiteral("basic");
            item.authUsername = pmAuthVal(a, "basic", "username");
            item.authPassword = pmAuthVal(a, "basic", "password");
        } else if (kind == QLatin1String("apikey")) {
            item.authType = QStringLiteral("api-key");
            item.authKeyName = pmAuthVal(a, "apikey", "key", QStringLiteral("X-API-Key"));
            item.authKeyValue = pmAuthVal(a, "apikey", "value");
            item.authKeyIn = pmAuthVal(a, "apikey", "in", QStringLiteral("header"));
        }
    }

    // Postman JavaScript scripts work directly in our QJSEngine pm.* sandbox!
    if (node.contains("event") && node["event"].is_array()) {
        for (const auto& ev : node["event"]) {
            if (!ev.is_object() || !ev.contains("script") || !ev["script"].is_object()) continue;
            QStringList lines;
            if (ev["script"].contains("exec") && ev["script"]["exec"].is_array()) {
                for (const auto& l : ev["script"]["exec"]) {
                    if (l.is_string()) lines.append(QString::fromStdString(l.get<std::string>()));
                }
            }
            const QString script = lines.join(QLatin1Char('\n'));
            if (script.trimmed().isEmpty()) continue;
            const QString listen = jStr(ev, "listen");
            if (listen == QLatin1String("prerequest")) item.preRequest = script;
            else if (listen == QLatin1String("test")) item.tests = script;
        }
    }
    return item;
}

void pmWalk(const OrderedJson& nodes, QList<Folder>& folders, QList<RequestItem>& requests) {
    if (!nodes.is_array()) return;
    for (const auto& node : nodes) {
        if (!node.is_object()) continue;
        if (node.contains("item")) {
            Folder sub;
            sub.name = jStr(node, "name", QStringLiteral("Folder"));
            pmWalk(node["item"], sub.folders, sub.requests);
            folders.append(sub);
        } else if (node.contains("request")) {
            requests.append(pmRequest(node));
        }
    }
}

} // namespace

OrderedJson parseDefinitionFile(const QString& text, QString* errorOut) {
    try {
        return OrderedJson::parse(text.toStdString());
    } catch (const std::exception& jsonErr) {
#ifdef HAS_YAML_CPP
        try {
            YAML::Node node = YAML::Load(text.toStdString());
            return yamlNodeToJson(node);
        } catch (const std::exception& yamlErr) {
            if (errorOut) *errorOut = QStringLiteral("JSON/YAML parse error: %1").arg(QString::fromUtf8(yamlErr.what()));
            return nullptr;
        }
#else
        if (errorOut) *errorOut = QStringLiteral("JSON parse error: %1 (YAML support not compiled)").arg(QString::fromUtf8(jsonErr.what()));
        return nullptr;
#endif
    }
}

Collection importOpenApi(const OrderedJson& spec) {
    Collection col;
    if (spec.contains("info") && spec["info"].is_object()) {
        col.name = jStr(spec["info"], "title", QStringLiteral("OpenAPI Import"));
        col.description = jStr(spec["info"], "description").left(500);
    } else {
        col.name = QStringLiteral("OpenAPI Import");
    }
    col.variables.append({QStringLiteral("base_url"), baseUrlFromSpec(spec), true, {}, QStringLiteral("text"), false});

    QMap<QString, int> folderIndex;

    if (spec.contains("paths") && spec["paths"].is_object()) {
        for (auto pit = spec["paths"].begin(); pit != spec["paths"].end(); ++pit) {
            if (!pit.value().is_object()) continue;
            const QString path = QString::fromStdString(pit.key());
            OrderedJson sharedParams = pit.value().contains("parameters") ? pit.value()["parameters"] : OrderedJson::array();

            for (auto mit = pit.value().begin(); mit != pit.value().end(); ++mit) {
                const QString method = QString::fromStdString(mit.key()).toLower();
                if (!kHttpMethods.contains(method) || !mit.value().is_object()) continue;
                const OrderedJson& op = mit.value();

                QString group = QStringLiteral("default");
                if (op.contains("tags") && op["tags"].is_array() && !op["tags"].empty() && op["tags"][0].is_string()) {
                    group = QString::fromStdString(op["tags"][0].get<std::string>());
                } else {
                    const QString firstSeg = path.section(QLatin1Char('/'), 1, 1);
                    if (!firstSeg.isEmpty()) group = firstSeg;
                }

                if (!folderIndex.contains(group)) {
                    folderIndex.insert(group, col.folders.size());
                    Folder f;
                    f.name = group;
                    col.folders.append(f);
                }
                Folder& folder = col.folders[folderIndex[group]];

                RequestItem item;
                item.name = jStr(op, "summary", jStr(op, "operationId", method.toUpper() + QLatin1Char(' ') + path));
                item.method = method.toUpper();
                item.url = QStringLiteral("{{base_url}}") + path;
                item.description = jStr(op, "description").left(500);

                // Parameters
                OrderedJson allParams = sharedParams;
                if (op.contains("parameters") && op["parameters"].is_array()) {
                    for (const auto& p : op["parameters"]) allParams.push_back(p);
                }
                for (const auto& p : allParams) {
                    if (!p.is_object()) continue;
                    const QString loc = jStr(p, "in");
                    const QString name = jStr(p, "name");
                    if (name.isEmpty()) continue;
                    OrderedJson ex = p.contains("example") ? p["example"]
                        : (p.contains("schema") ? exampleForSchema(p["schema"], spec) : OrderedJson(nullptr));
                    QString val;
                    if (ex.is_string()) val = QString::fromStdString(ex.get<std::string>());
                    else if (!ex.is_null()) val = QString::fromStdString(ex.dump());
                    const QString desc = jStr(p, "description").left(120);
                    if (loc == QLatin1String("query")) {
                        item.params.append({name, val, jBool(p, "required", false), desc, QStringLiteral("text"), false});
                    } else if (loc == QLatin1String("header")) {
                        item.headers.append({name, val, true, desc, QStringLiteral("text"), false});
                    } else if (loc == QLatin1String("path")) {
                        item.url.replace(QLatin1Char('{') + name + QLatin1Char('}'), QStringLiteral("{{") + name + QStringLiteral("}}"));
                    } else if (loc == QLatin1String("body") && p.contains("schema")) {
                        item.bodyType = QStringLiteral("json");
                        item.body = QString::fromStdString(exampleForSchema(p["schema"], spec).dump(2));
                    }
                }

                // RequestBody (OpenAPI 3.x)
                if (op.contains("requestBody") && op["requestBody"].is_object() &&
                    op["requestBody"].contains("content") && op["requestBody"]["content"].is_object()) {
                    const auto& content = op["requestBody"]["content"];
                    if (content.contains("application/json")) {
                        const auto& jNode = content["application/json"];
                        OrderedJson ex = jNode.contains("example") ? jNode["example"]
                            : (jNode.contains("schema") ? exampleForSchema(jNode["schema"], spec) : OrderedJson::object());
                        item.bodyType = QStringLiteral("json");
                        item.body = QString::fromStdString(ex.dump(2));
                        item.headers.append({QStringLiteral("Content-Type"), QStringLiteral("application/json"), true, {}, QStringLiteral("text"), false});
                    } else if (content.contains("application/x-www-form-urlencoded")) {
                        item.bodyType = QStringLiteral("x-www-form-urlencoded");
                    } else if (content.contains("multipart/form-data")) {
                        item.bodyType = QStringLiteral("form-data");
                    }
                }

                item.tests = QStringLiteral("pm.test(\"Status is OK\", () => pm.expect(pm.response.code).to.be.below(400));\n");
                folder.requests.append(item);
            }
        }
    }
    return col;
}

Collection importPostman(const OrderedJson& data) {
    Collection col;
    if (data.contains("info") && data["info"].is_object()) {
        col.name = jStr(data["info"], "name", QStringLiteral("Postman Import"));
        col.description = jStr(data["info"], "description").left(500);
    } else {
        col.name = QStringLiteral("Postman Import");
    }
    if (data.contains("item")) pmWalk(data["item"], col.folders, col.requests);
    if (data.contains("variable") && data["variable"].is_array()) {
        for (const auto& v : data["variable"]) {
            if (v.is_object() && !jStr(v, "key").isEmpty()) {
                col.variables.append({jStr(v, "key"), jStr(v, "value"), true, {}, QStringLiteral("text"), false});
            }
        }
    }
    return col;
}

static OrderedJson exportReqNode(const RequestItem& item) {
    OrderedJson headers = OrderedJson::array();
    for (const auto& h : item.headers) {
        headers.push_back({{"key", h.key.toStdString()}, {"value", h.value.toStdString()},
                           {"disabled", !h.enabled}, {"description", h.description.toStdString()}});
    }
    OrderedJson query = OrderedJson::array();
    for (const auto& p : item.params) {
        query.push_back({{"key", p.key.toStdString()}, {"value", p.value.toStdString()}, {"disabled", !p.enabled}});
    }
    OrderedJson req{
        {"method", item.method.toStdString()},
        {"header", headers},
        {"url", {{"raw", item.url.toStdString()}, {"query", query}}},
        {"description", item.description.toStdString()},
    };
    if (item.bodyType == QLatin1String("graphql")) {
        req["body"] = {{"mode", "graphql"}, {"graphql", {{"query", item.graphqlQuery.toStdString()}, {"variables", item.graphqlVariables.toStdString()}}}};
    } else if ((item.bodyType == QLatin1String("json") || item.bodyType == QLatin1String("raw")) && !item.body.isEmpty()) {
        req["body"] = {{"mode", "raw"}, {"raw", item.body.toStdString()},
                       {"options", {{"raw", {{"language", item.bodyType == QLatin1String("json") ? "json" : "text"}}}}}};
    } else if (item.bodyType == QLatin1String("form-data") || item.bodyType == QLatin1String("x-www-form-urlencoded")) {
        const std::string mode = (item.bodyType == QLatin1String("form-data")) ? "formdata" : "urlencoded";
        OrderedJson arr = OrderedJson::array();
        for (const auto& f : item.formData) {
            arr.push_back({{"key", f.key.toStdString()}, {"value", f.value.toStdString()},
                           {"type", f.type.toStdString()}, {"disabled", !f.enabled}});
        }
        req["body"] = {{"mode", mode}, {mode, arr}};
    }
    if (item.authType == QLatin1String("bearer")) {
        req["auth"] = {{"type", "bearer"}, {"bearer", OrderedJson::array({{{"key", "token"}, {"value", item.authToken.toStdString()}}})}};
    } else if (item.authType == QLatin1String("basic")) {
        req["auth"] = {{"type", "basic"}, {"basic", OrderedJson::array({
            {{"key", "username"}, {"value", item.authUsername.toStdString()}},
            {{"key", "password"}, {"value", item.authPassword.toStdString()}},
        })}};
    } else if (item.authType == QLatin1String("api-key")) {
        req["auth"] = {{"type", "apikey"}, {"apikey", OrderedJson::array({
            {{"key", "key"}, {"value", item.authKeyName.toStdString()}},
            {{"key", "value"}, {"value", item.authKeyValue.toStdString()}},
            {{"key", "in"}, {"value", item.authKeyIn.toStdString()}},
        })}};
    }
    OrderedJson node{{"name", item.name.toStdString()}, {"request", req}};
    OrderedJson events = OrderedJson::array();
    if (!item.preRequest.trimmed().isEmpty()) {
        OrderedJson exec = OrderedJson::array();
        for (const auto& l : item.preRequest.split(QLatin1Char('\n'))) exec.push_back(l.toStdString());
        events.push_back({{"listen", "prerequest"}, {"script", {{"type", "text/javascript"}, {"exec", exec}}}});
    }
    if (!item.tests.trimmed().isEmpty()) {
        OrderedJson exec = OrderedJson::array();
        for (const auto& l : item.tests.split(QLatin1Char('\n'))) exec.push_back(l.toStdString());
        events.push_back({{"listen", "test"}, {"script", {{"type", "text/javascript"}, {"exec", exec}}}});
    }
    if (!events.empty()) node["event"] = events;
    return node;
}

static OrderedJson exportFolderNode(const Folder& f) {
    OrderedJson items = OrderedJson::array();
    for (const auto& r : f.requests) items.push_back(exportReqNode(r));
    for (const auto& sub : f.folders) items.push_back(exportFolderNode(sub));
    return OrderedJson{{"name", f.name.toStdString()}, {"item", items}};
}

OrderedJson exportPostman(const QList<Collection>& collections) {
    const Collection col = collections.isEmpty() ? Collection{} : collections.first();
    OrderedJson items = OrderedJson::array();
    for (const auto& r : col.requests) items.push_back(exportReqNode(r));
    for (const auto& f : col.folders) items.push_back(exportFolderNode(f));
    OrderedJson vars = OrderedJson::array();
    for (const auto& v : col.variables) vars.push_back({{"key", v.key.toStdString()}, {"value", v.value.toStdString()}});
    return OrderedJson{
        {"info", {
            {"_postman_id", col.id.toStdString()},
            {"name", col.name.toStdString()},
            {"description", col.description.toStdString()},
            {"schema", "https://schema.getpostman.com/json/collection/v2.1.0/collection.json"},
        }},
        {"item", items},
        {"variable", vars},
    };
}

Collection importHar(const OrderedJson& data) {
    Collection col;
    col.name = QStringLiteral("HAR Import");
    QMap<QString, int> hosts;
    if (!data.contains("log") || !data["log"].is_object() || !data["log"].contains("entries")) return col;

    for (const auto& e : data["log"]["entries"]) {
        if (!e.is_object() || !e.contains("request")) continue;
        const auto& req = e["request"];
        const QString urlStr = jStr(req, "url");
        if (urlStr.isEmpty()) continue;
        const QUrl u(urlStr);
        const QString host = u.host().isEmpty() ? QStringLiteral("requests") : u.host();
        if (!hosts.contains(host)) {
            hosts.insert(host, col.folders.size());
            Folder f;
            f.name = host;
            col.folders.append(f);
        }
        RequestItem item;
        item.method = jStr(req, "method", QStringLiteral("GET")).toUpper();
        item.name = item.method + QLatin1Char(' ') + (u.path().isEmpty() ? QStringLiteral("/") : u.path());
        item.url = urlStr.section(QLatin1Char('?'), 0, 0);
        if (req.contains("queryString") && req["queryString"].is_array()) {
            for (const auto& q : req["queryString"]) {
                item.params.append({jStr(q, "name"), jStr(q, "value"), true, {}, QStringLiteral("text"), false});
            }
        }
        if (req.contains("headers") && req["headers"].is_array()) {
            for (const auto& h : req["headers"]) {
                const QString n = jStr(h, "name");
                const QString nl = n.toLower();
                if (n.startsWith(QLatin1Char(':')) || nl == QLatin1String("cookie") ||
                    nl == QLatin1String("content-length") || nl == QLatin1String("host")) continue;
                item.headers.append({n, jStr(h, "value"), true, {}, QStringLiteral("text"), false});
            }
        }
        if (req.contains("postData") && req["postData"].is_object()) {
            const QString txt = jStr(req["postData"], "text");
            if (!txt.isEmpty()) {
                item.body = txt;
                item.bodyType = jStr(req["postData"], "mimeType").contains(QLatin1String("json"))
                    ? QStringLiteral("json") : QStringLiteral("raw");
            }
        }
        col.folders[hosts[host]].requests.append(item);
    }
    return col;
}

Collection importInsomnia(const OrderedJson& data) {
    Collection col;
    col.name = QStringLiteral("Insomnia Import");
    if (!data.contains("resources") || !data["resources"].is_array()) return col;
    QMap<QString, int> folderMap;
    for (const auto& r : data["resources"]) {
        if (r.is_object() && jStr(r, "_type") == QLatin1String("request_group")) {
            Folder f;
            f.name = jStr(r, "name", QStringLiteral("Folder"));
            folderMap.insert(jStr(r, "_id"), col.folders.size());
            col.folders.append(f);
        }
    }
    for (const auto& r : data["resources"]) {
        if (!r.is_object() || jStr(r, "_type") != QLatin1String("request")) continue;
        RequestItem item;
        item.name = jStr(r, "name", QStringLiteral("Request"));
        item.method = jStr(r, "method", QStringLiteral("GET")).toUpper();
        item.url = jStr(r, "url");
        if (r.contains("headers") && r["headers"].is_array()) {
            for (const auto& h : r["headers"]) item.headers.append({jStr(h, "name"), jStr(h, "value"), true, {}, QStringLiteral("text"), false});
        }
        if (r.contains("parameters") && r["parameters"].is_array()) {
            for (const auto& p : r["parameters"]) item.params.append({jStr(p, "name"), jStr(p, "value"), true, {}, QStringLiteral("text"), false});
        }
        if (r.contains("body") && r["body"].is_object()) {
            const QString txt = jStr(r["body"], "text");
            if (!txt.isEmpty()) {
                item.body = txt;
                item.bodyType = jStr(r["body"], "mimeType").contains(QLatin1String("json")) ? QStringLiteral("json") : QStringLiteral("raw");
            }
        }
        const QString pid = jStr(r, "parentId");
        if (folderMap.contains(pid)) col.folders[folderMap[pid]].requests.append(item);
        else col.requests.append(item);
    }
    return col;
}

QList<Collection> detectAndImport(const OrderedJson& data) {
    if (data.is_array()) {
        QList<Collection> out;
        for (const auto& c : data) out.append(Collection::fromJson(c));
        return out;
    }
    if (!data.is_object()) return {};
    if (data.contains("collections") && data["collections"].is_array()) {
        QList<Collection> out;
        for (const auto& c : data["collections"]) out.append(Collection::fromJson(c));
        return out;
    }
    if (data.contains("openapi") || data.contains("swagger")) return {importOpenApi(data)};
    if (data.contains("log") && data["log"].is_object()) return {importHar(data)};
    if (data.contains("info") && data.contains("item")) return {importPostman(data)};
    if (jStr(data, "_type") == QLatin1String("export") && data.contains("resources")) return {importInsomnia(data)};
    if (data.contains("requests") || data.contains("folders") || data.contains("name")) return {Collection::fromJson(data)};
    return {};
}

} // namespace core
