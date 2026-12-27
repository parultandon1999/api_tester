#pragma once

#include "core/request_engine.hpp"

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

namespace core {

struct ScriptResult {
    QList<QPair<QString, bool>> tests;
    QMap<QString, QString> details;
    QStringList logs;
    QMap<QString, QString> environment;
    QMap<QString, QString> globals;
    // Cookie mutations from pm.cookies.set/upsert/remove/clear
    QMap<QString, QString> cookies;
    QStringList cookiesRemoved;
    bool cookiesCleared = false;
    // Mutable request fields applied by pre-request scripts
    QString reqMethod;
    QString reqUrl;
    QMap<QString, QString> reqHeaders;
    QMap<QString, QString> reqParams;
    QString reqBody;
    QString visualizerHtml;
    QString error;
};

struct ScriptMeta {
    int iteration = 0;
    int iterationCount = 1;
    QString scriptsDir; // Defaults to <dataDir>/scripts when empty
};

ScriptResult runPreRequestScript(
    const QString& code,
    const RequestData& req,
    const QMap<QString, QString>& env,
    const QMap<QString, QString>& globals = {},
    double timeoutSec = 5.0,
    const QMap<QString, QString>& iterationData = {},
    const ScriptMeta& meta = {});

ScriptResult runTestScript(
    const QString& code,
    const RequestData& req,
    const ResponseData& resp,
    const QMap<QString, QString>& env,
    const QMap<QString, QString>& globals = {},
    double timeoutSec = 5.0,
    const QMap<QString, QString>& iterationData = {},
    const ScriptMeta& meta = {});

QString preRequestExample();
QString testExample();
QList<QPair<QString, QString>> testSnippets();
QList<QPair<QString, QString>> preRequestSnippets();

} // namespace core
