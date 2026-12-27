#include "core/openapi_sync.hpp"
#include "core/importers.hpp"

#include <QUrl>

#ifdef HAS_YAML_CPP
#include <yaml-cpp/yaml.h>
#endif

namespace core {

OpenApiValidationResult validateOpenApiSpec(const QString& text) {
    OpenApiValidationResult res;
    if (text.trimmed().isEmpty()) {
        res.errors << QStringLiteral("Specification is empty.");
        return res;
    }
    QString parseErr;
    const OrderedJson doc = parseDefinitionFile(text, &parseErr);
    if (!parseErr.isEmpty() || !doc.is_object()) {
        res.errors << (parseErr.isEmpty() ? QStringLiteral("Root must be a JSON/YAML object.") : parseErr);
        return res;
    }
    const bool isOas3 = doc.contains("openapi");
    const bool isSwag2 = doc.contains("swagger");
    if (!isOas3 && !isSwag2) {
        res.errors << QStringLiteral("Missing top-level 'openapi' (3.x) or 'swagger' (2.0) field.");
    } else {
        res.specVersion = isOas3 ? jStr(doc, "openapi") : jStr(doc, "swagger");
    }
    if (!doc.contains("info") || !doc["info"].is_object()) {
        res.errors << QStringLiteral("Missing required 'info' object.");
    } else {
        res.title = jStr(doc["info"], "title");
        if (res.title.isEmpty()) res.warnings << QStringLiteral("info.title is empty.");
        if (jStr(doc["info"], "version").isEmpty()) res.warnings << QStringLiteral("info.version is empty.");
    }
    if (!doc.contains("paths") || !doc["paths"].is_object()) {
        res.errors << QStringLiteral("Missing required 'paths' object.");
    } else {
        static const QStringList kHttpMethods = {
            QStringLiteral("get"), QStringLiteral("post"), QStringLiteral("put"),
            QStringLiteral("patch"), QStringLiteral("delete"), QStringLiteral("head"), QStringLiteral("options")
        };
        for (auto it = doc["paths"].begin(); it != doc["paths"].end(); ++it) {
            ++res.pathCount;
            const QString path = QString::fromStdString(it.key());
            if (!path.startsWith(QLatin1Char('/'))) {
                res.warnings << QStringLiteral("Path '%1' should start with '/'.").arg(path);
            }
            if (!it.value().is_object()) continue;
            for (auto mit = it.value().begin(); mit != it.value().end(); ++mit) {
                const QString m = QString::fromStdString(mit.key()).toLower();
                if (kHttpMethods.contains(m)) ++res.operationCount;
            }
        }
    }
    if (res.errors.isEmpty()) {
        res.valid = true;
        res.collection = importOpenApi(doc);
    }
    return res;
}

OrderedJson collectionToOpenApiJson(const Collection& col) {
    QList<RequestItem> all;
    col.collectRequests(all);

    QString baseUrl = QStringLiteral("https://api.example.com");
    for (const auto& v : col.variables) {
        if (v.key == QLatin1String("base_url") || v.key == QLatin1String("host")) {
            if (!v.value.trimmed().isEmpty()) { baseUrl = v.value.trimmed(); break; }
        }
    }

    OrderedJson paths = OrderedJson::object();
    for (const auto& req : all) {
        QString rawUrl = req.url.trimmed();
        rawUrl.replace(QStringLiteral("{{base_url}}"), QString());
        rawUrl.replace(QStringLiteral("{{host}}"), QString());
        QString path;
        if (rawUrl.startsWith(QLatin1String("http://")) || rawUrl.startsWith(QLatin1String("https://"))) {
            const QUrl u(rawUrl);
            path = u.path();
        } else {
            path = rawUrl.section(QLatin1Char('?'), 0, 0);
        }
        if (path.isEmpty()) path = QStringLiteral("/");
        if (!path.startsWith(QLatin1Char('/'))) path.prepend(QLatin1Char('/'));

        const std::string pKey = path.toStdString();
        const std::string mKey = req.method.toLower().toStdString();
        if (!paths.contains(pKey)) paths[pKey] = OrderedJson::object();

        OrderedJson op = OrderedJson::object();
        op["summary"] = req.name.toStdString();
        if (!req.description.trimmed().isEmpty()) op["description"] = req.description.toStdString();

        OrderedJson params = OrderedJson::array();
        for (const auto& p : req.params) {
            if (p.key.trimmed().isEmpty()) continue;
            params.push_back({
                {"name", p.key.toStdString()},
                {"in", "query"},
                {"required", p.enabled},
                {"schema", {{"type", "string"}}},
            });
        }
        if (!params.empty()) op["parameters"] = params;

        if ((req.bodyType == QLatin1String("json") || req.bodyType == QLatin1String("raw")) && !req.body.trimmed().isEmpty()) {
            const std::string ct = (req.bodyType == QLatin1String("json")) ? "application/json" : "text/plain";
            OrderedJson content = OrderedJson::object();
            OrderedJson media = OrderedJson::object();
            if (req.bodyType == QLatin1String("json")) {
                try { media["example"] = OrderedJson::parse(req.body.toStdString()); }
                catch (...) { media["example"] = req.body.toStdString(); }
            } else {
                media["example"] = req.body.toStdString();
            }
            content[ct] = media;
            op["requestBody"] = {{"content", content}};
        }

        op["responses"] = {{"200", {{"description", "Successful response"}}}};
        paths[pKey][mKey] = op;
    }

    return OrderedJson{
        {"openapi", "3.0.3"},
        {"info", {
            {"title", col.name.toStdString()},
            {"version", "1.0.0"},
            {"description", col.description.toStdString()},
        }},
        {"servers", OrderedJson::array({{{"url", baseUrl.toStdString()}}})},
        {"paths", paths},
    };
}

#ifdef HAS_YAML_CPP
static void emitYamlNode(YAML::Emitter& out, const OrderedJson& j) {
    if (j.is_object()) {
        out << YAML::BeginMap;
        for (auto it = j.begin(); it != j.end(); ++it) {
            out << YAML::Key << it.key() << YAML::Value;
            emitYamlNode(out, it.value());
        }
        out << YAML::EndMap;
    } else if (j.is_array()) {
        out << YAML::BeginSeq;
        for (const auto& el : j) emitYamlNode(out, el);
        out << YAML::EndSeq;
    } else if (j.is_boolean()) {
        out << j.get<bool>();
    } else if (j.is_number_integer()) {
        out << j.get<long long>();
    } else if (j.is_number_float()) {
        out << j.get<double>();
    } else if (j.is_null()) {
        out << YAML::Null;
    } else {
        out << j.get<std::string>();
    }
}
#endif

QString collectionToOpenApiYaml(const Collection& col) {
    const OrderedJson doc = collectionToOpenApiJson(col);
#ifdef HAS_YAML_CPP
    YAML::Emitter out;
    out.SetIndent(2);
    emitYamlNode(out, doc);
    return QString::fromUtf8(out.c_str()) + QLatin1Char('\n');
#else
    return QString::fromStdString(doc.dump(2)) + QLatin1Char('\n');
#endif
}

} // namespace core
