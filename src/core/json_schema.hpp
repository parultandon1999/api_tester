#pragma once

#include "core/models.hpp"

#include <QString>
#include <QStringList>

namespace core {

struct SchemaValidationResult {
    bool valid = true;
    QStringList errors;
};

SchemaValidationResult validateJsonSchema(const OrderedJson& instance, const OrderedJson& schema);
SchemaValidationResult validateJsonSchemaText(const QString& jsonText, const QString& schemaText);

} // namespace core
