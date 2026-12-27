#include "core/json_schema.hpp"

#include <QRegularExpression>

#include <cmath>

namespace core {

namespace {

const OrderedJson* resolveRef(const OrderedJson& root, const QString& ref) {
    if (!ref.startsWith(QStringLiteral("#/"))) return nullptr;
    const QStringList parts = ref.mid(2).split(QLatin1Char('/'));
    const OrderedJson* cur = &root;
    for (QString part : parts) {
        part.replace(QStringLiteral("~1"), QStringLiteral("/"));
        part.replace(QStringLiteral("~0"), QStringLiteral("~"));
        if (cur->is_object()) {
            const std::string k = part.toStdString();
            if (!cur->contains(k)) return nullptr;
            cur = &(*cur)[k];
        } else if (cur->is_array()) {
            bool ok = false;
            const int idx = part.toInt(&ok);
            if (!ok || idx < 0 || idx >= static_cast<int>(cur->size())) return nullptr;
            cur = &(*cur)[static_cast<size_t>(idx)];
        } else {
            return nullptr;
        }
    }
    return cur;
}

bool matchesType(const OrderedJson& val, const QString& typeName) {
    if (typeName == QLatin1String("null")) return val.is_null();
    if (typeName == QLatin1String("boolean")) return val.is_boolean();
    if (typeName == QLatin1String("object")) return val.is_object();
    if (typeName == QLatin1String("array")) return val.is_array();
    if (typeName == QLatin1String("string")) return val.is_string();
    if (typeName == QLatin1String("number")) return val.is_number();
    if (typeName == QLatin1String("integer")) {
        if (val.is_number_integer()) return true;
        if (val.is_number_float()) {
            const double d = val.get<double>();
            return std::isfinite(d) && std::floor(d) == d;
        }
        return false;
    }
    return true;
}

QString typeOfJson(const OrderedJson& val) {
    if (val.is_null()) return QStringLiteral("null");
    if (val.is_boolean()) return QStringLiteral("boolean");
    if (val.is_object()) return QStringLiteral("object");
    if (val.is_array()) return QStringLiteral("array");
    if (val.is_string()) return QStringLiteral("string");
    if (val.is_number_integer()) return QStringLiteral("integer");
    if (val.is_number()) return QStringLiteral("number");
    return QStringLiteral("unknown");
}

void validateNode(const OrderedJson& inst, const OrderedJson& schema, const OrderedJson& rootSchema,
                  const QString& path, QStringList& errors, int depth) {
    if (depth > 32 || !schema.is_object()) return;

    if (auto it = schema.find("$ref"); it != schema.end() && it->is_string()) {
        const QString ref = QString::fromStdString(it->get<std::string>());
        if (const OrderedJson* target = resolveRef(rootSchema, ref)) {
            validateNode(inst, *target, rootSchema, path, errors, depth + 1);
            return;
        }
        errors << QStringLiteral("%1: unresolved $ref '%2'").arg(path, ref);
        return;
    }

    // enum / const
    if (auto it = schema.find("const"); it != schema.end()) {
        if (inst != *it) {
            errors << QStringLiteral("%1: expected const %2, got %3")
                .arg(path, QString::fromStdString(it->dump()), QString::fromStdString(inst.dump()));
        }
    }
    if (auto it = schema.find("enum"); it != schema.end() && it->is_array()) {
        bool found = false;
        for (const auto& candidate : *it) {
            if (inst == candidate) { found = true; break; }
        }
        if (!found) {
            errors << QStringLiteral("%1: value %2 is not in enum %3")
                .arg(path, QString::fromStdString(inst.dump()), QString::fromStdString(it->dump()));
        }
    }

    // type
    if (auto it = schema.find("type"); it != schema.end()) {
        if (it->is_string()) {
            const QString t = QString::fromStdString(it->get<std::string>());
            if (!matchesType(inst, t)) {
                errors << QStringLiteral("%1: expected type '%2', got '%3'").arg(path, t, typeOfJson(inst));
                return;
            }
        } else if (it->is_array()) {
            bool any = false;
            QStringList wanted;
            for (const auto& te : *it) {
                if (te.is_string()) {
                    const QString ts = QString::fromStdString(te.get<std::string>());
                    wanted << ts;
                    if (matchesType(inst, ts)) any = true;
                }
            }
            if (!any) {
                errors << QStringLiteral("%1: expected one of [%2], got '%3'")
                    .arg(path, wanted.join(QStringLiteral(", ")), typeOfJson(inst));
                return;
            }
        }
    }

    // String constraints
    if (inst.is_string()) {
        const QString s = QString::fromStdString(inst.get<std::string>());
        if (auto it = schema.find("minLength"); it != schema.end() && it->is_number()) {
            if (s.size() < it->get<int>()) errors << QStringLiteral("%1: length %2 < minLength %3").arg(path).arg(s.size()).arg(it->get<int>());
        }
        if (auto it = schema.find("maxLength"); it != schema.end() && it->is_number()) {
            if (s.size() > it->get<int>()) errors << QStringLiteral("%1: length %2 > maxLength %3").arg(path).arg(s.size()).arg(it->get<int>());
        }
        if (auto it = schema.find("pattern"); it != schema.end() && it->is_string()) {
            const QString pat = QString::fromStdString(it->get<std::string>());
            QRegularExpression re(pat);
            if (re.isValid() && !re.match(s).hasMatch()) {
                errors << QStringLiteral("%1: '%2' does not match pattern /%3/").arg(path, s.left(40), pat);
            }
        }
    }

    // Numeric constraints
    if (inst.is_number()) {
        const double v = inst.get<double>();
        if (auto it = schema.find("minimum"); it != schema.end() && it->is_number()) {
            if (v < it->get<double>()) errors << QStringLiteral("%1: %2 < minimum %3").arg(path).arg(v).arg(it->get<double>());
        }
        if (auto it = schema.find("maximum"); it != schema.end() && it->is_number()) {
            if (v > it->get<double>()) errors << QStringLiteral("%1: %2 > maximum %3").arg(path).arg(v).arg(it->get<double>());
        }
        if (auto it = schema.find("exclusiveMinimum"); it != schema.end() && it->is_number()) {
            if (v <= it->get<double>()) errors << QStringLiteral("%1: %2 <= exclusiveMinimum %3").arg(path).arg(v).arg(it->get<double>());
        }
        if (auto it = schema.find("exclusiveMaximum"); it != schema.end() && it->is_number()) {
            if (v >= it->get<double>()) errors << QStringLiteral("%1: %2 >= exclusiveMaximum %3").arg(path).arg(v).arg(it->get<double>());
        }
    }

    // Object constraints
    if (inst.is_object()) {
        if (auto it = schema.find("required"); it != schema.end() && it->is_array()) {
            for (const auto& reqKey : *it) {
                if (reqKey.is_string() && !inst.contains(reqKey.get<std::string>())) {
                    errors << QStringLiteral("%1: missing required property '%2'").arg(path, QString::fromStdString(reqKey.get<std::string>()));
                }
            }
        }
        const auto propIt = schema.find("properties");
        const auto addIt = schema.find("additionalProperties");
        for (auto it = inst.begin(); it != inst.end(); ++it) {
            const std::string key = it.key();
            const QString childPath = path + QLatin1Char('.') + QString::fromStdString(key);
            if (propIt != schema.end() && propIt->is_object() && propIt->contains(key)) {
                validateNode(it.value(), (*propIt)[key], rootSchema, childPath, errors, depth + 1);
            } else if (addIt != schema.end()) {
                if (addIt->is_boolean() && !addIt->get<bool>()) {
                    errors << QStringLiteral("%1: unexpected additional property '%2'").arg(path, QString::fromStdString(key));
                } else if (addIt->is_object()) {
                    validateNode(it.value(), *addIt, rootSchema, childPath, errors, depth + 1);
                }
            }
        }
    }

    // Array constraints
    if (inst.is_array()) {
        if (auto it = schema.find("minItems"); it != schema.end() && it->is_number()) {
            if (static_cast<int>(inst.size()) < it->get<int>()) {
                errors << QStringLiteral("%1: array size %2 < minItems %3").arg(path).arg(inst.size()).arg(it->get<int>());
            }
        }
        if (auto it = schema.find("maxItems"); it != schema.end() && it->is_number()) {
            if (static_cast<int>(inst.size()) > it->get<int>()) {
                errors << QStringLiteral("%1: array size %2 > maxItems %3").arg(path).arg(inst.size()).arg(it->get<int>());
            }
        }
        if (auto it = schema.find("items"); it != schema.end() && it->is_object()) {
            for (size_t i = 0; i < inst.size(); ++i) {
                validateNode(inst[i], *it, rootSchema, path + QStringLiteral("[%1]").arg(i), errors, depth + 1);
            }
        }
    }

    // Combinators: allOf, anyOf, oneOf
    if (auto it = schema.find("allOf"); it != schema.end() && it->is_array()) {
        for (const auto& sub : *it) validateNode(inst, sub, rootSchema, path, errors, depth + 1);
    }
    if (auto it = schema.find("anyOf"); it != schema.end() && it->is_array()) {
        bool any = false;
        for (const auto& sub : *it) {
            QStringList tmp;
            validateNode(inst, sub, rootSchema, path, tmp, depth + 1);
            if (tmp.isEmpty()) { any = true; break; }
        }
        if (!any) errors << QStringLiteral("%1: does not match any schema in anyOf").arg(path);
    }
    if (auto it = schema.find("oneOf"); it != schema.end() && it->is_array()) {
        int matched = 0;
        for (const auto& sub : *it) {
            QStringList tmp;
            validateNode(inst, sub, rootSchema, path, tmp, depth + 1);
            if (tmp.isEmpty()) ++matched;
        }
        if (matched != 1) errors << QStringLiteral("%1: expected exactly 1 match in oneOf, got %2").arg(path).arg(matched);
    }
}

} // namespace

SchemaValidationResult validateJsonSchema(const OrderedJson& instance, const OrderedJson& schema) {
    SchemaValidationResult res;
    validateNode(instance, schema, schema, QStringLiteral("$"), res.errors, 0);
    res.valid = res.errors.isEmpty();
    return res;
}

SchemaValidationResult validateJsonSchemaText(const QString& jsonText, const QString& schemaText) {
    SchemaValidationResult res;
    OrderedJson inst, sch;
    try {
        inst = OrderedJson::parse(jsonText.toStdString());
    } catch (const std::exception& e) {
        res.valid = false;
        res.errors << QStringLiteral("Invalid response JSON: %1").arg(QString::fromUtf8(e.what()));
        return res;
    }
    try {
        sch = OrderedJson::parse(schemaText.toStdString());
    } catch (const std::exception& e) {
        res.valid = false;
        res.errors << QStringLiteral("Invalid schema JSON: %1").arg(QString::fromUtf8(e.what()));
        return res;
    }
    return validateJsonSchema(inst, sch);
}

} // namespace core
