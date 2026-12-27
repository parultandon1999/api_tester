#include "cli/cli_runner.hpp"
#include "core/importers.hpp"
#include "core/models.hpp"
#include "core/request_engine.hpp"
#include "core/runner.hpp"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QTextStream>
#ifdef Q_OS_WIN
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace cli {

bool hasCliArgs(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QByteArray a(argv[i]);
        if (a == "--run" || a == "--help" || a == "-h" || a == "--version" || a == "-v") return true;
    }
    return false;
}

int runCli(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("APITester"));
    app.setApplicationVersion(QStringLiteral("4.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("API Tester headless collection runner for CI/CD scripts."));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption optRun(QStringLiteral("run"), QStringLiteral("Path to collection file (APITester JSON, Postman, OpenAPI, YAML, HAR)."), QStringLiteral("file"));
    QCommandLineOption optEnv(QStringLiteral("env"), QStringLiteral("Path to environment JSON file."), QStringLiteral("file"));
    QCommandLineOption optGlobals(QStringLiteral("globals"), QStringLiteral("Path to globals JSON file."), QStringLiteral("file"));
    QCommandLineOption optFormat(QStringLiteral("format"), QStringLiteral("Report format: text | json | junit | html"), QStringLiteral("fmt"), QStringLiteral("text"));
    QCommandLineOption optOut(QStringLiteral("out"), QStringLiteral("Write report output to file instead of stdout."), QStringLiteral("file"));
    QCommandLineOption optBail(QStringLiteral("bail"), QStringLiteral("Stop on first failure."));
    QCommandLineOption optTimeout(QStringLiteral("timeout"), QStringLiteral("Default request timeout in seconds."), QStringLiteral("sec"), QStringLiteral("30"));
    QCommandLineOption optData(QStringLiteral("data"), QStringLiteral("Path to CSV or JSON iteration data file for data-driven runs."), QStringLiteral("file"));
    QCommandLineOption optNoColor(QStringLiteral("no-color"), QStringLiteral("Disable ANSI color output."));
    parser.addOption(optRun);
    parser.addOption(optEnv);
    parser.addOption(optGlobals);
    parser.addOption(optFormat);
    parser.addOption(optOut);
    parser.addOption(optBail);
    parser.addOption(optTimeout);
    parser.addOption(optData);
    parser.addOption(optNoColor);
    if (!parser.parse(app.arguments())) {
        QTextStream errStream(stderr);
        errStream << "Error: " << parser.errorText() << "\n\n" << parser.helpText();
        errStream.flush();
        return 2;
    }
    if (parser.isSet(QStringLiteral("version"))) {
        QTextStream outStream(stdout);
        outStream << app.applicationName() << " " << app.applicationVersion() << "\n";
        outStream.flush();
        return 0;
    }
    if (parser.isSet(QStringLiteral("help"))) {
        QTextStream outStream(stdout);
        outStream << parser.helpText();
        outStream.flush();
        return 0;
    }

    bool useColor = !parser.isSet(optNoColor) && !parser.isSet(optOut);
#ifdef Q_OS_WIN
    if (useColor) {
        useColor = (_isatty(_fileno(stdout)) != 0);
        if (useColor) {
            HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
            DWORD mode = 0;
            if (GetConsoleMode(hOut, &mode)) SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#else
    if (useColor) useColor = (isatty(fileno(stdout)) != 0);
#endif

    QTextStream err(stderr);
    QTextStream out(stdout);

    const QString colPath = parser.value(optRun);
    if (colPath.isEmpty()) {
        err << "Error: --run <collection-file> is required.\n";
        return 2;
    }

    QFile cf(colPath);
    if (!cf.open(QIODevice::ReadOnly)) {
        err << "Failed to open collection file: " << cf.errorString() << "\n";
        return 2;
    }
    QString parseErr;
    const auto parsed = core::parseDefinitionFile(QString::fromUtf8(cf.readAll()), &parseErr);
    if (!parseErr.isEmpty()) {
        err << "Failed to parse collection: " << parseErr << "\n";
        return 2;
    }

    const auto cols = core::detectAndImport(parsed);
    if (cols.isEmpty()) {
        err << "No collections found in file.\n";
        return 2;
    }

    QList<core::RequestItem> items;
    QMap<QString, QString> colVars;
    for (const auto& c : cols) {
        c.collectRequests(items);
        const auto m = core::kvToMap(c.variables);
        for (auto it = m.constBegin(); it != m.constEnd(); ++it) colVars.insert(it.key(), it.value());
    }
    if (items.isEmpty()) {
        err << "Collection contains 0 requests.\n";
        return 2;
    }

    QMap<QString, QString> envMap;
    if (parser.isSet(optEnv)) {
        QFile f(parser.value(optEnv));
        if (f.open(QIODevice::ReadOnly)) {
            try {
                auto j = core::OrderedJson::parse(f.readAll().toStdString());
                if (j.is_object() && j.contains("variables") && j["variables"].is_array()) {
                    for (const auto& kv : j["variables"]) {
                        auto k = core::KeyValue::fromJson(kv);
                        if (k.enabled && !k.key.isEmpty()) envMap.insert(k.key, k.value);
                    }
                } else if (j.is_object() && j.contains("values") && j["values"].is_array()) {
                    for (const auto& kv : j["values"]) {
                        auto k = core::KeyValue::fromJson(kv);
                        if (k.enabled && !k.key.isEmpty()) envMap.insert(k.key, k.value);
                    }
                } else if (j.is_object()) {
                    for (auto it = j.begin(); it != j.end(); ++it) {
                        if (it.value().is_string()) envMap.insert(QString::fromStdString(it.key()), QString::fromStdString(it.value().get<std::string>()));
                    }
                }
            } catch (...) {
                err << "Warning: failed to parse --env file.\n";
            }
        }
    }

    QMap<QString, QString> globalsMap;
    if (parser.isSet(optGlobals)) {
        QFile f(parser.value(optGlobals));
        if (f.open(QIODevice::ReadOnly)) {
            try {
                auto j = core::OrderedJson::parse(f.readAll().toStdString());
                if (j.is_array()) {
                    for (const auto& kv : j) {
                        auto k = core::KeyValue::fromJson(kv);
                        if (k.enabled && !k.key.isEmpty()) globalsMap.insert(k.key, k.value);
                    }
                }
            } catch (...) {}
        }
    }

    const double defaultTimeout = qMax(1.0, parser.value(optTimeout).toDouble());
    for (auto& it : items) {
        if (it.timeout <= 0) it.timeout = defaultTimeout;
    }

    core::RequestEngine engine;
    core::CollectionRunner runner(&engine, items, envMap, colVars, globalsMap,
                                  core::OrderedJson::object(), 0, 1, parser.isSet(optBail), 5.0);
    if (parser.isSet(optData)) {
        QString dataErr;
        const auto rows = core::loadDataFile(parser.value(optData), &dataErr);
        if (!dataErr.isEmpty()) {
            err << "Failed to load --data file: " << dataErr << "\n";
            return 2;
        }
        runner.setDataRows(rows);
    }
    core::RunSummary summary;
    QEventLoop loop;
    QObject::connect(&runner, &core::CollectionRunner::runFinished, &loop, [&](const core::RunSummary& s) {
        summary = s;
        loop.quit();
    });
    const QString fmt = parser.value(optFormat).toLower();
    if (fmt == QLatin1String("text") && !parser.isSet(optOut)) {
        QObject::connect(&runner, &core::CollectionRunner::requestFinished, &loop, [&](int idx, const core::RunResult& r) {
            const QString badge = r.skipped ? QStringLiteral("SKIP")
                : (r.ok() ? (useColor ? QStringLiteral("\x1b[32mPASS\x1b[0m") : QStringLiteral("PASS"))
                          : (useColor ? QStringLiteral("\x1b[31mFAIL\x1b[0m") : QStringLiteral("FAIL")));
            out << QStringLiteral("[%1] %2  %3 %4  (%5 ms)\n")
                .arg(idx + 1).arg(badge, r.method, r.name).arg(r.elapsedMs, 0, 'f', 0);
            out.flush();
        });
    }
    runner.start();
    loop.exec();
    runner.wait();

    const QString colName = cols.first().name;
    QString report;
    if (fmt == QLatin1String("json")) report = QString::fromStdString(summary.asJson(colName).dump(2));
    else if (fmt == QLatin1String("junit")) report = summary.asJUnitXml(colName);
    else if (fmt == QLatin1String("html")) report = summary.asHtml(colName);
    else report = summary.asText();

    if (parser.isSet(optOut)) {
        QFile f(parser.value(optOut));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(report.toUtf8());
        } else {
            err << "Failed to write report to " << parser.value(optOut) << "\n";
            return 2;
        }
    } else {
        out << report << "\n";
        out.flush();
    }

    return summary.failureCount() == 0 ? 0 : 1;
}

} // namespace cli
