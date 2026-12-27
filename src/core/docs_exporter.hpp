#pragma once

#include "core/models.hpp"

#include <QString>

namespace core {

QString exportCollectionMarkdown(const Collection& col);
QString exportCollectionHtml(const Collection& col);

} // namespace core
