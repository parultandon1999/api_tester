#include "core/runner.hpp"
#include "core/scripts.hpp"

#include <QFile>
#include <QUrl>
#include <QXmlStreamWriter>

#include <algorithm>

namespace core {

int RunResult::passed() const {
    int c = 0;
    for (const auto& t : tests) if (t.second) ++c;
    return c;
}

bool RunResult::ok() const {
    if (!error.isEmpty()) return false;
    if (!tests.isEmpty()) return passed() == total();
    return statusCode >= 200 && statusCode < 400;
}

int RunSummary::requestsRun() const {
    int c = 0;
    for (const auto& r : results) if (!r.skipped) ++c;
    return c;
}

int RunSummary::testsPassed() const {
    int c = 0;
    for (const auto& r : results) c += r.passed();
    return c;
}

int RunSummary::testsTotal() const {
    int c = 0;
    for (const auto& r : results) c += r.total();
    return c;
}

int RunSummary::failureCount() const {
    int c = 0;
    for (const auto& r : results) if (!r.skipped && !r.ok()) ++c;
    return c;
}

QString RunSummary::asText() const {
    QStringList lines = {
        QStringLiteral("Collection run summary"),
        QString(60, QLatin1Char('=')),
        QStringLiteral("Requests : %1").arg(requestsRun()),
        QStringLiteral("Tests    : %1/%2 passed").arg(testsPassed()).arg(testsTotal()),
        QStringLiteral("Failures : %1").arg(failureCount()),
        QStringLiteral("Duration : %1 s").arg(durationMs() / 1000.0, 0, 'f', 2),
        QString(),
    };
    for (const auto& r : results) {
        if (r.skipped) {
            lines << QStringLiteral("  -  %1 (skipped)").arg(r.name);
            continue;
        }
        const QString mark = r.ok() ? QStringLiteral("PASS") : QStringLiteral("FAIL");
        const QString status = r.error.isEmpty()
            ? QStringLiteral("%1 in %2 ms").arg(r.statusCode).arg(r.elapsedMs, 0, 'f', 0)
            : r.error;
        lines << QStringLiteral("  %1  %2 %3 — %4").arg(mark, r.method.leftJustified(6), r.name, status);
        for (const auto& [tname, tpassed] : r.tests) {
            const QString icon = tpassed ? QStringLiteral("ok  ") : QStringLiteral("FAIL");
            const QString detail = tpassed ? QString() : QStringLiteral("  (%1)").arg(r.details.value(tname));
            lines << QStringLiteral("          %1 %2%3").arg(icon, tname, detail);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

OrderedJson RunSummary::asJson(const QString& collectionName) const {
    OrderedJson arr = OrderedJson::array();
    for (const auto& r : results) {
        OrderedJson testsObj = OrderedJson::object();
        for (const auto& [k, v] : r.tests) testsObj[k.toStdString()] = v;
        OrderedJson detObj = OrderedJson::object();
        for (auto it = r.details.constBegin(); it != r.details.constEnd(); ++it) detObj[it.key().toStdString()] = it.value().toStdString();
        arr.push_back({
            {"name", r.name.toStdString()},
            {"method", r.method.toStdString()},
            {"url", r.url.toStdString()},
            {"status", r.statusCode},
            {"elapsed_ms", r.elapsedMs},
            {"size_bytes", r.sizeBytes},
            {"error", r.error.toStdString()},
            {"skipped", r.skipped},
            {"tests", testsObj},
            {"details", detObj},
        });
    }
    return OrderedJson{
        {"collection", collectionName.toStdString()},
        {"started", started},
        {"finished", finished},
        {"duration_ms", durationMs()},
        {"requests", requestsRun()},
        {"tests_passed", testsPassed()},
        {"tests_total", testsTotal()},
        {"failures", failureCount()},
        {"results", arr},
    };
}

QString RunSummary::asJUnitXml(const QString& suiteName) const {
    QString out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeStartElement(QStringLiteral("testsuite"));
    w.writeAttribute(QStringLiteral("name"), suiteName);
    w.writeAttribute(QStringLiteral("tests"), QString::number(requestsRun()));
    w.writeAttribute(QStringLiteral("failures"), QString::number(failureCount()));
    w.writeAttribute(QStringLiteral("time"), QString::number(durationMs() / 1000.0, 'f', 3));
    for (const auto& r : results) {
        if (r.skipped) continue;
        w.writeStartElement(QStringLiteral("testcase"));
        w.writeAttribute(QStringLiteral("name"), r.method + QLatin1Char(' ') + r.name);
        w.writeAttribute(QStringLiteral("time"), QString::number(r.elapsedMs / 1000.0, 'f', 3));
        if (!r.ok()) {
            w.writeStartElement(QStringLiteral("failure"));
            QString msg = r.error;
            if (msg.isEmpty()) {
                QStringList fails;
                for (const auto& [k, v] : r.tests) if (!v) fails << (k + QStringLiteral(": ") + r.details.value(k));
                msg = fails.isEmpty() ? QStringLiteral("HTTP %1").arg(r.statusCode) : fails.join(QStringLiteral("; "));
            }
            w.writeAttribute(QStringLiteral("message"), msg);
            w.writeCharacters(msg);
            w.writeEndElement();
        }
        w.writeEndElement();
    }
    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

QString RunSummary::asHtml(const QString& collectionName) const {
    QString html = QStringLiteral(
        "<!doctype html><html><head><meta charset='utf-8'><title>Run Report — %1</title>"
        "<style>body{font-family:system-ui,sans-serif;background:#15171a;color:#e7e9ec;padding:24px}"
        "table{width:100%;border-collapse:collapse;margin-top:16px}th,td{padding:8px 10px;border-bottom:1px solid #343a42;text-align:left}"
        ".ok{color:#4cc38a;font-weight:600}.fail{color:#f2706b;font-weight:600}.dim{color:#9aa1ab}</style></head><body>"
        "<h2>%1 — Run Report</h2><p>Requests: <b>%2</b> · Tests: <b>%3/%4</b> · Failures: <b>%5</b> · Duration: <b>%6 s</b></p>"
        "<table><tr><th>Result</th><th>Request</th><th>Status</th><th>Time</th><th>Tests</th></tr>")
        .arg(collectionName.toHtmlEscaped())
        .arg(requestsRun()).arg(testsPassed()).arg(testsTotal()).arg(failureCount())
        .arg(durationMs() / 1000.0, 0, 'f', 2);
    for (const auto& r : results) {
        if (r.skipped) {
            html += QStringLiteral("<tr><td class='dim'>SKIP</td><td>%1</td><td>—</td><td>—</td><td>—</td></tr>").arg(r.name.toHtmlEscaped());
            continue;
        }
        html += QStringLiteral("<tr><td class='%1'>%2</td><td><b>%3</b> %4<br><span class='dim'>%5</span></td><td>%6</td><td>%7 ms</td><td>%8</td></tr>")
            .arg(r.ok() ? QStringLiteral("ok") : QStringLiteral("fail"),
                 r.ok() ? QStringLiteral("PASS") : QStringLiteral("FAIL"),
                 r.method.toHtmlEscaped(), r.name.toHtmlEscaped(), r.url.toHtmlEscaped(),
                 r.error.isEmpty() ? QString::number(r.statusCode) : r.error.toHtmlEscaped(),
                 QString::number(r.elapsedMs, 'f', 0),
                 r.total() ? QStringLiteral("%1/%2").arg(r.passed()).arg(r.total()) : QStringLiteral("—"));
    }
    html += QStringLiteral("</table></body></html>");
    return html;
}

RequestData itemToRequestData(const RequestItem& item, const VariableResolver& resolver, const OrderedJson& defaults) {
    RequestData req;
    req.name = item.name;
    req.requestId = item.id;
    req.method = item.method;
    req.url = resolver.resolve(item.url);
    req.headers = resolver.resolveKvs(item.headers);
    req.params = resolver.resolveKvs(item.params);
    req.body = resolver.resolve(item.body);
    req.bodyType = item.bodyType;
    req.binaryPath = resolver.resolve(item.binaryPath);
    for (const auto& f : item.formData) {
        req.formFields.append({resolver.resolve(f.key), resolver.resolve(f.value), f.type, f.enabled, resolver.resolve(f.contentType)});
    }
    req.graphqlQuery = resolver.resolve(item.graphqlQuery);
    req.graphqlVariables = resolver.resolve(item.graphqlVariables);
    req.authType = item.authType;
    req.authToken = resolver.resolve(item.authToken);
    req.authUsername = resolver.resolve(item.authUsername);
    req.authPassword = resolver.resolve(item.authPassword);
    req.authKeyName = resolver.resolve(item.authKeyName);
    req.authKeyValue = resolver.resolve(item.authKeyValue);
    req.authKeyIn = item.authKeyIn;
    req.awsAccessKey = resolver.resolve(item.awsAccessKey);
    req.awsSecretKey = resolver.resolve(item.awsSecretKey);
    req.awsRegion = resolver.resolve(item.awsRegion);
    req.awsService = resolver.resolve(item.awsService);
    req.awsSessionToken = resolver.resolve(item.awsSessionToken);
    req.oauth1ConsumerKey = resolver.resolve(item.oauth1ConsumerKey);
    req.oauth1ConsumerSecret = resolver.resolve(item.oauth1ConsumerSecret);
    req.oauth1Token = resolver.resolve(item.oauth1Token);
    req.oauth1TokenSecret = resolver.resolve(item.oauth1TokenSecret);
    req.oauth1SigMethod = item.oauth1SigMethod;
    req.oauth1AddTo = item.oauth1AddTo;
    req.oauth1Realm = resolver.resolve(item.oauth1Realm);
    req.oauthAuthUrl = resolver.resolve(item.oauthAuthUrl);
    req.oauthTokenUrl = resolver.resolve(item.oauthTokenUrl);
    req.oauthClientId = resolver.resolve(item.oauthClientId);
    req.oauthClientSecret = resolver.resolve(item.oauthClientSecret);
    req.oauthScope = resolver.resolve(item.oauthScope);
    req.oauthGrantType = item.oauthGrantType;
    req.timeout = item.timeout > 0 ? item.timeout : jDouble(defaults, "timeout", 30.0);
    req.followRedirects = item.followRedirects;
    req.verifySsl = item.verifySsl;
    req.http2 = item.http2;
    req.http3 = item.http3;
    req.proxy = !item.proxy.isEmpty() ? resolver.resolve(item.proxy) : jStr(defaults, "proxy");
    req.maxRetries = item.maxRetries >= 0 ? item.maxRetries : jInt(defaults, "max_retries", 0);
    req.sendCookies = item.sendCookies;
    req.streamSse = item.streamSse;
    req.clientCertPath = resolver.resolve(item.clientCertPath);
    req.clientKeyPath = resolver.resolve(item.clientKeyPath);
    req.clientKeyPassphrase = resolver.resolve(item.clientKeyPassphrase);
    req.caCertPath = resolver.resolve(item.caCertPath);
    const qint64 maxMb = jInt(defaults, "max_body_mb", 25);
    req.maxBodyBytes = std::max<qint64>(1, maxMb) * 1024LL * 1024LL;
    req.preRequestScript = item.preRequest;
    req.testScript = item.tests;
    return req;
}

CollectionRunner::CollectionRunner(
    RequestEngine* engine,
    const QList<RequestItem>& items,
    const QMap<QString, QString>& environment,
    const QMap<QString, QString>& collectionVars,
    const QMap<QString, QString>& globals,
    const OrderedJson& defaults,
    int delayMs,
    int iterations,
    bool stopOnFailure,
    double scriptTimeout,
    QObject* parent)
    : QThread(parent)
    , m_engine(engine)
    , m_items(items)
    , m_environment(environment)
    , m_collectionVars(collectionVars)
    , m_globals(globals)
    , m_defaults(defaults)
    , m_delayMs(std::max(0, delayMs))
    , m_iterations(std::max(1, iterations))
    , m_stopOnFailure(stopOnFailure)
    , m_scriptTimeout(scriptTimeout > 0 ? scriptTimeout : 5.0) {
    qRegisterMetaType<core::RunResult>("core::RunResult");
    qRegisterMetaType<core::RunSummary>("core::RunSummary");
}

QList<QMap<QString, QString>> loadDataFile(const QString& path, QString* errorOut) {
    QList<QMap<QString, QString>> rows;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = f.errorString();
        return rows;
    }
    const QString text = QString::fromUtf8(f.readAll());
    if (path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive) || text.trimmed().startsWith(QLatin1Char('['))) {
        try {
            auto arr = OrderedJson::parse(text.toStdString());
            if (!arr.is_array()) {
                if (errorOut) *errorOut = QStringLiteral("JSON data file must be an array of objects.");
                return rows;
            }
            for (const auto& obj : arr) {
                if (!obj.is_object()) continue;
                QMap<QString, QString> row;
                for (auto it = obj.begin(); it != obj.end(); ++it) {
                    const QString k = QString::fromStdString(it.key());
                    QString v;
                    if (it.value().is_string()) v = QString::fromStdString(it.value().get<std::string>());
                    else if (it.value().is_null()) v = QString();
                    else v = QString::fromStdString(it.value().dump());
                    row.insert(k, v);
                }
                rows.append(row);
            }
        } catch (const std::exception& e) {
            if (errorOut) *errorOut = QString::fromUtf8(e.what());
        }
        return rows;
    }

    // RFC-4180 CSV parser (supports quoted fields, commas inside quotes, escaped "")
    auto parseCsvLine = [](const QString& line) -> QStringList {
        QStringList fields;
        QString cur;
        bool inQuotes = false;
        for (int i = 0; i < line.size(); ++i) {
            const QChar ch = line[i];
            if (inQuotes) {
                if (ch == QLatin1Char('"')) {
                    if (i + 1 < line.size() && line[i + 1] == QLatin1Char('"')) {
                        cur.append(QLatin1Char('"'));
                        ++i;
                    } else {
                        inQuotes = false;
                    }
                } else {
                    cur.append(ch);
                }
            } else {
                if (ch == QLatin1Char('"')) inQuotes = true;
                else if (ch == QLatin1Char(',')) { fields << cur; cur.clear(); }
                else cur.append(ch);
            }
        }
        fields << cur;
        return fields;
    };

    QString norm = text;
    norm.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    const QStringList lines = norm.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty()) return rows;
    const QStringList headers = parseCsvLine(lines.first());
    for (int i = 1; i < lines.size(); ++i) {
        if (lines[i].trimmed().isEmpty()) continue;
        const QStringList vals = parseCsvLine(lines[i]);
        QMap<QString, QString> row;
        for (int c = 0; c < headers.size(); ++c) {
            row.insert(headers[c].trimmed(), c < vals.size() ? vals[c] : QString());
        }
        rows.append(row);
    }
    return rows;
}

void CollectionRunner::run() {
    RunSummary summary;
    summary.started = nowEpochSeconds();
    const int totalIters = m_dataRows.isEmpty() ? m_iterations : m_dataRows.size();
    summary.iterations = totalIters;
    int index = 0;

    for (int iter = 0; iter < totalIters; ++iter) {
        const QMap<QString, QString> iterData = m_dataRows.isEmpty() ? QMap<QString, QString>{} : m_dataRows[iter];
        for (const auto& item : m_items) {
            if (m_abort.load()) {
                RunResult skip;
                skip.name = item.name;
                skip.method = item.method;
                skip.skipped = true;
                summary.results.append(skip);
                ++index;
                continue;
            }
            const QString label = m_dataRows.isEmpty() ? item.name : QStringLiteral("%1 [row %2]").arg(item.name).arg(iter + 1);
            emit requestStarted(index, label);
            RunResult result = runOne(item, iterData, iter, totalIters);
            result.name = label;
            summary.results.append(result);
            emit requestFinished(index, result);
            ++index;

            if (m_stopOnFailure && !result.ok()) m_abort.store(true);
            if (m_delayMs > 0 && !m_abort.load()) msleep(static_cast<unsigned long>(m_delayMs));
        }
    }

    summary.finished = nowEpochSeconds();
    emit envUpdated(m_environment);
    emit globalsUpdated(m_globals);
    emit runFinished(summary);
}

RunResult CollectionRunner::runOne(const RequestItem& item, const QMap<QString, QString>& iterData, int iteration, int iterationCount) {
    RunResult result;
    result.name = item.name;
    result.method = item.method;

    VariableResolver resolver(m_environment, m_collectionVars, m_globals, iterData);
    RequestData req = itemToRequestData(item, resolver, m_defaults);
    ScriptMeta meta;
    meta.iteration = iteration;
    meta.iterationCount = iterationCount;

    if (!item.preRequest.trimmed().isEmpty()) {
        ScriptResult sr = runPreRequestScript(item.preRequest, req, m_environment, m_globals, m_scriptTimeout, iterData, meta);
        for (auto it = sr.environment.constBegin(); it != sr.environment.constEnd(); ++it) m_environment.insert(it.key(), it.value());
        for (auto it = sr.globals.constBegin(); it != sr.globals.constEnd(); ++it) m_globals.insert(it.key(), it.value());
        result.logs.append(sr.logs);
        req.method = sr.reqMethod;
        req.url = resolver.resolve(sr.reqUrl);
        req.headers = sr.reqHeaders;
        req.params = sr.reqParams;
        req.body = sr.reqBody;
        for (auto it = sr.cookies.constBegin(); it != sr.cookies.constEnd(); ++it) req.cookies.insert(it.key(), it.value());
    }

    result.url = req.url;
    ResponseData resp = m_engine->sendBlocking(req);
    result.statusCode = resp.statusCode;
    result.elapsedMs = resp.elapsedMs;
    result.sizeBytes = resp.sizeBytes;
    result.error = resp.error;
    result.reqHeaders = resp.sentHeaders;
    result.reqBody = resp.sentBody.left(32000);
    result.respHeaders = resp.headers;
    result.respBody = resp.body.left(64000);

    if (!item.tests.trimmed().isEmpty() && resp.error.isEmpty()) {
        ScriptResult sr = runTestScript(item.tests, req, resp, m_environment, m_globals, m_scriptTimeout, iterData, meta);
        result.tests = sr.tests;
        result.details = sr.details;
        result.logs.append(sr.logs);
        for (auto it = sr.environment.constBegin(); it != sr.environment.constEnd(); ++it) m_environment.insert(it.key(), it.value());
        for (auto it = sr.globals.constBegin(); it != sr.globals.constEnd(); ++it) m_globals.insert(it.key(), it.value());
        for (const auto& ck : sr.cookiesRemoved) m_engine->removeCookie({}, ck);
        for (auto it = sr.cookies.constBegin(); it != sr.cookies.constEnd(); ++it) {
            CookieItem ci;
            ci.name = it.key();
            ci.value = it.value();
            ci.domain = QUrl(req.url).host().toLower();
            ci.path = QStringLiteral("/");
            m_engine->upsertCookie(ci);
        }
    }
    return result;
}

} // namespace core
