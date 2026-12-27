#pragma once

#include "core/request_engine.hpp"

#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>

namespace core {

QStringList codegenLanguages();
QString generateCode(const RequestData& req, const QString& language);
QString generateCurl(const RequestData& req);
QList<QPair<QString, QString>> generateAllCode(const RequestData& req);
QString extensionForLanguage(const QString& language);
QString highlightHintForLanguage(const QString& language);

std::optional<RequestData> parseCurl(const QString& curlText);

} // namespace core
