#pragma once

#include "core/models.hpp"

#include <QString>
#include <QStringList>

namespace core {

struct OpenApiValidationResult {
    bool valid = false;
    QString specVersion;
    QString title;
    int pathCount = 0;
    int operationCount = 0;
    QStringList errors;
    QStringList warnings;
    Collection collection;
};

OpenApiValidationResult validateOpenApiSpec(const QString& text);
OrderedJson collectionToOpenApiJson(const Collection& col);
QString collectionToOpenApiYaml(const Collection& col);

} // namespace core
