#pragma once

#include "core/models.hpp"

#include <QList>
#include <QString>

namespace core {

Collection importOpenApi(const OrderedJson& spec);
Collection importPostman(const OrderedJson& data);
OrderedJson exportPostman(const QList<Collection>& collections);
Collection importHar(const OrderedJson& data);
Collection importInsomnia(const OrderedJson& data);
QList<Collection> detectAndImport(const OrderedJson& data);

// Load JSON or YAML (if yaml-cpp is compiled in) from text
OrderedJson parseDefinitionFile(const QString& text, QString* errorOut = nullptr);

} // namespace core
