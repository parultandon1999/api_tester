#include "core/auth_tools.hpp"
#include "core/grpc_client.hpp"
#include "core/importers.hpp"
#include "core/json_schema.hpp"
#include "core/load_tester.hpp"
#include "core/mock_server.hpp"
#include "core/models.hpp"
#include "core/monitor.hpp"
#include "core/mqtt_client.hpp"
#include "core/openapi_sync.hpp"
#include "core/request_diff.hpp"
#include "core/request_engine.hpp"
#include "core/runner.hpp"
#include "core/scripts.hpp"
#include "core/secret_vault.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFutureWatcher>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextStream>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

#include <functional>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, const char* testName, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << testName << ":" << line << "  (" << expr << ")\n";
    }
}

#define CHECK(expr) check((expr), #expr, __func__, __LINE__)

void testJsonSchema() {
    const QString schema = QStringLiteral(R"({
        "type": "object",
        "required": ["id", "name"],
        "properties": {
            "id": { "type": "integer", "minimum": 1 },
            "name": { "type": "string", "minLength": 2 },
            "role": { "type": "string", "enum": ["admin", "user"] },
            "tags": { "type": "array", "items": { "type": "string" } }
        }
    })");

    const auto ok = core::validateJsonSchemaText(
        QStringLiteral(R"({"id": 7, "name": "Alice", "role": "admin", "tags": ["dev"]})"), schema);
    CHECK(ok.valid);
    CHECK(ok.errors.isEmpty());

    const auto badType = core::validateJsonSchemaText(
        QStringLiteral(R"({"id": "abc", "name": "Alice"})"), schema);
    CHECK(!badType.valid);

    const auto missingReq = core::validateJsonSchemaText(
        QStringLiteral(R"({"id": 1})"), schema);
    CHECK(!missingReq.valid);

    const auto badEnum = core::validateJsonSchemaText(
        QStringLiteral(R"({"id": 1, "name": "Bob", "role": "guest"})"), schema);
    CHECK(!badEnum.valid);

    const auto badMin = core::validateJsonSchemaText(
        QStringLiteral(R"({"id": 0, "name": "Bob"})"), schema);
    CHECK(!badMin.valid);
}

void testImporters() {
    // 1. Postman v2.1 import + export round-trip
    const QString pmJson = QStringLiteral(R"({
        "info": { "name": "Test PM", "schema": "https://schema.getpostman.com/json/collection/v2.1.0/collection.json" },
        "variable": [{ "key": "baseUrl", "value": "https://api.example.com" }],
        "item": [
            {
                "name": "Users",
                "item": [
                    {
                        "name": "List Users",
                        "request": {
                            "method": "GET",
                            "header": [{ "key": "Accept", "value": "application/json" }],
                            "url": { "raw": "{{baseUrl}}/users?limit=10" }
                        }
                    }
                ]
            }
        ]
    })");
    QString err;
    const auto pmDoc = core::parseDefinitionFile(pmJson, &err);
    CHECK(err.isEmpty());
    const auto pmCols = core::detectAndImport(pmDoc);
    CHECK(pmCols.size() == 1);
    CHECK(pmCols[0].name == QLatin1String("Test PM"));
    CHECK(pmCols[0].folders.size() == 1);
    CHECK(pmCols[0].folders[0].requests.size() == 1);
    CHECK(pmCols[0].folders[0].requests[0].method == QLatin1String("GET"));
    CHECK(pmCols[0].folders[0].requests[0].url.contains(QLatin1String("/users")));

    const auto exported = core::exportPostman(pmCols);
    CHECK(exported.contains("item"));
    const auto reimported = core::importPostman(exported);
    CHECK(reimported.name == QLatin1String("Test PM"));

    // 2. OpenAPI 3.0 JSON import
    const QString oaJson = QStringLiteral(R"({
        "openapi": "3.0.3",
        "info": { "title": "Orders API", "version": "1.0" },
        "servers": [{ "url": "https://orders.test" }],
        "paths": {
            "/orders": {
                "post": {
                    "summary": "Create order",
                    "requestBody": { "content": { "application/json": { "example": { "sku": "A1" } } } }
                }
            }
        }
    })");
    const auto oaDoc = core::parseDefinitionFile(oaJson, &err);
    CHECK(err.isEmpty());
    const auto oaCols = core::detectAndImport(oaDoc);
    CHECK(oaCols.size() == 1);
    CHECK(oaCols[0].name == QLatin1String("Orders API"));

    // 3. HAR import
    const QString harJson = QStringLiteral(R"({
        "log": {
            "entries": [{
                "request": {
                    "method": "POST",
                    "url": "https://har.test/login",
                    "headers": [{ "name": "Content-Type", "value": "application/json" }],
                    "postData": { "text": "{\"user\":\"a\"}" }
                }
            }]
        }
    })");
    const auto harDoc = core::parseDefinitionFile(harJson, &err);
    CHECK(err.isEmpty());
    const auto harCols = core::detectAndImport(harDoc);
    CHECK(harCols.size() == 1);
    CHECK(harCols[0].folders.size() == 1);
    CHECK(harCols[0].folders[0].name == QLatin1String("har.test"));
    CHECK(!harCols[0].folders[0].requests.isEmpty());
    if (!harCols[0].folders.isEmpty() && !harCols[0].folders[0].requests.isEmpty()) {
        CHECK(harCols[0].folders[0].requests[0].method == QLatin1String("POST"));
    }

    // 4. Insomnia import
    const QString insJson = QStringLiteral(R"({
        "_type": "export",
        "__export_format": 4,
        "resources": [
            { "_id": "wrk_1", "_type": "workspace", "name": "Insomnia WS" },
            { "_id": "req_1", "_type": "request", "parentId": "wrk_1", "name": "Ping", "method": "GET", "url": "https://ins.test/ping" }
        ]
    })");
    const auto insDoc = core::parseDefinitionFile(insJson, &err);
    CHECK(err.isEmpty());
    const auto insCols = core::detectAndImport(insDoc);
    CHECK(insCols.size() == 1);
    CHECK(!insCols[0].requests.isEmpty());

    // 5. YAML OpenAPI (only when HAS_YAML_CPP is enabled)
#ifdef HAS_YAML_CPP
    const QString oaYaml = QStringLiteral(
        "openapi: 3.0.0\n"
        "info:\n  title: YAML API\n  version: 1.0\n"
        "servers:\n  - url: https://yaml.test\n"
        "paths:\n  /health:\n    get:\n      summary: Health\n");
    const auto yamlDoc = core::parseDefinitionFile(oaYaml, &err);
    CHECK(err.isEmpty());
    const auto yamlCols = core::detectAndImport(yamlDoc);
    CHECK(yamlCols.size() == 1);
    CHECK(yamlCols[0].name == QLatin1String("YAML API"));
#endif
}

void testScriptsAndVisualizer() {
    core::RequestData req;
    req.method = QStringLiteral("POST");
    req.url = QStringLiteral("http://localhost/api/login");
    req.body = QStringLiteral("{}");

    // Pre-request script mutates headers, env, and globals
    const auto pre = core::runPreRequestScript(
        QStringLiteral(R"JS(
            pm.request.addHeader("X-Test-Id", uuid());
            pm.environment.set("pre_token", "abc123");
            pm.globals.set("global_flag", "yes");
            console.log("pre ok");
        )JS"),
        req, {}, {}, 3.0);
    if (!pre.error.isEmpty()) std::cerr << "  pre.error: " << pre.error.toStdString() << "\n";
    CHECK(pre.error.isEmpty());
    CHECK(!pre.reqHeaders.value(QStringLiteral("X-Test-Id")).isEmpty());
    CHECK(pre.environment.value(QStringLiteral("pre_token")) == QLatin1String("abc123"));
    CHECK(pre.globals.value(QStringLiteral("global_flag")) == QLatin1String("yes"));
    CHECK(!pre.logs.isEmpty());

    // Test script: pm.test, pm.expect, jsonSchema, iterationData, visualizer
    core::ResponseData resp;
    resp.statusCode = 200;
    resp.elapsedMs = 42.0;
    resp.contentType = QStringLiteral("application/json");
    resp.body = QStringLiteral(R"({"id": 9, "name": "Neo", "items": ["a","b"]})");
    resp.headers.insert(QStringLiteral("content-type"), QStringLiteral("application/json"));

    QMap<QString, QString> iterData = {{QStringLiteral("expectedName"), QStringLiteral("Neo")}};
    const auto tst = core::runTestScript(
        QStringLiteral(R"JS(
            pm.test("Status 200", () => pm.response.to.have.status(200));
            pm.test("Matches iterationData", () => pm.expect(data.name).to.eql(pm.iterationData.get("expectedName")));
            pm.test("Schema ok", () => pm.response.to.have.jsonSchema({
                type: "object",
                required: ["id", "name"],
                properties: { id: { type: "integer" }, name: { type: "string" } }
            }));
            pm.environment.set("user_id", String(data.id));
            pm.visualizer.set("<h1>{{title}}</h1>", { title: data.name });
        )JS"),
        req, resp, pre.environment, pre.globals, 3.0, iterData);
    if (!tst.error.isEmpty()) std::cerr << "  tst.error: " << tst.error.toStdString() << "\n";
    CHECK(tst.error.isEmpty());
    CHECK(tst.tests.size() == 3);
    for (const auto& [name, ok] : tst.tests) CHECK(ok);
    CHECK(tst.environment.value(QStringLiteral("user_id")) == QLatin1String("9"));
    CHECK(tst.visualizerHtml.contains(QLatin1String("<h1>Neo</h1>")));

    // Watchdog timeout terminates infinite loop safely
    const auto hung = core::runTestScript(QStringLiteral("while(true){}"), req, resp, {}, {}, 0.4);
    CHECK(!hung.error.isEmpty());
}

void testMockServerAndRequestEngine() {
    core::MockServer mock;
    core::MockRoute r1;
    r1.method = QStringLiteral("GET");
    r1.path = QStringLiteral("/api/users/:id");
    r1.statusCode = 200;
    r1.contentType = QStringLiteral("application/json");
    r1.body = QStringLiteral(R"({"id":"{{id}}","ok":true})");
    r1.headers = QStringLiteral("Set-Cookie: sid=xyz123; Path=/; Max-Age=3600\nX-Mock: yes");

    core::MockRoute r2;
    r2.method = QStringLiteral("POST");
    r2.path = QStringLiteral("/api/echo");
    r2.statusCode = 201;
    r2.contentType = QStringLiteral("application/json");
    r2.body = QStringLiteral(R"({"method":"{{$method}}","path":"{{$path}}"})");

    mock.setRoutes({r1, r2});
    QString err;
    const quint16 port = 18473;
    CHECK(mock.start(port, &err));
    CHECK(mock.isRunning());

    core::RequestEngine engine;

    // Helper: run blocking libcurl call on worker thread so main-thread QTcpServer can respond.
    auto runReq = [&engine](const core::RequestData& req) {
        core::ResponseData out;
        QEventLoop loop;
        auto fut = QtConcurrent::run([&engine, req]() { return engine.sendBlocking(req); });
        QFutureWatcher<core::ResponseData> watcher;
        QObject::connect(&watcher, &QFutureWatcher<core::ResponseData>::finished, &loop, [&]() {
            out = watcher.result();
            loop.quit();
        });
        watcher.setFuture(fut);
        loop.exec();
        return out;
    };

    // 1. GET with path param + cookie storage check
    core::RequestData getReq;
    getReq.method = QStringLiteral("GET");
    getReq.url = QStringLiteral("http://127.0.0.1:%1/api/users/42").arg(port);
    getReq.sendCookies = true;
    getReq.timeout = 5.0;
    const auto getResp = runReq(getReq);
    if (!getResp.error.isEmpty()) std::cerr << "  getResp.error: " << getResp.error.toStdString() << "\n";
    CHECK(getResp.error.isEmpty());
    CHECK(getResp.statusCode == 200);
    CHECK(getResp.body.contains(QLatin1String("\"id\":\"42\"")));
    CHECK(getResp.headers.value(QStringLiteral("X-Mock")) == QLatin1String("yes"));
    bool foundSid = false;
    for (const auto& ck : engine.cookies()) {
        if (ck.name == QLatin1String("sid") && ck.value == QLatin1String("xyz123")) foundSid = true;
    }
    CHECK(foundSid);

    // 2. POST echo
    core::RequestData postReq;
    postReq.method = QStringLiteral("POST");
    postReq.url = QStringLiteral("http://127.0.0.1:%1/api/echo").arg(port);
    postReq.bodyType = QStringLiteral("json");
    postReq.body = QStringLiteral(R"({"hello":"world"})");
    postReq.timeout = 5.0;
    const auto postResp = runReq(postReq);
    if (!postResp.error.isEmpty()) std::cerr << "  postResp.error: " << postResp.error.toStdString() << "\n";
    CHECK(postResp.error.isEmpty());
    CHECK(postResp.statusCode == 201);
    CHECK(postResp.body.contains(QLatin1String("\"method\":\"POST\"")));

    // 3. CollectionRunner + CSV data file + inheritance + reports
    const QString csvPath = QDir::tempPath() + QStringLiteral("/api_tester_test_data.csv");
    {
        QFile f(csvPath);
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QTextStream ts(&f);
        ts << "userId\n10\n20\n";
    }
    QString csvErr;
    const auto rows = core::loadDataFile(csvPath, &csvErr);
    CHECK(csvErr.isEmpty());
    CHECK(rows.size() == 2);
    CHECK(rows[0].value(QStringLiteral("userId")) == QLatin1String("10"));
    CHECK(rows[1].value(QStringLiteral("userId")) == QLatin1String("20"));
    QFile::remove(csvPath);

    core::RequestItem item;
    item.name = QStringLiteral("Fetch User");
    item.method = QStringLiteral("GET");
    item.url = QStringLiteral("http://127.0.0.1:%1/api/users/{{userId}}").arg(port);
    item.tests = QStringLiteral(
        "pm.test('ok', () => pm.response.to.have.status(200));"
        "pm.globals.set('last_id', String(data.id));");

    core::CollectionRunner runner(&engine, {item}, {}, {}, {}, core::OrderedJson::object(), 0, 1, false, 3.0);
    runner.setDataRows(rows);
    core::RunSummary summary;
    QMap<QString, QString> outGlobals;
    QEventLoop loop;
    QObject::connect(&runner, &core::CollectionRunner::globalsUpdated, [&](const QMap<QString, QString>& g) { outGlobals = g; });
    QObject::connect(&runner, &core::CollectionRunner::runFinished, [&](const core::RunSummary& s) {
        summary = s;
        loop.quit();
    });
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    runner.start();
    loop.exec();
    runner.wait();

    CHECK(summary.requestsRun() == 2);
    CHECK(summary.testsPassed() == 2);
    CHECK(summary.failureCount() == 0);
    CHECK(outGlobals.value(QStringLiteral("last_id")) == QLatin1String("20"));
    CHECK(!summary.asText().isEmpty());
    CHECK(summary.asJUnitXml(QStringLiteral("Suite")).contains(QLatin1String("testsuite")));
    CHECK(summary.asHtml(QStringLiteral("Suite")).contains(QLatin1String("<html")));

    // 4. Inheritance resolver check
    core::Collection col;
    col.name = QStringLiteral("AuthCol");
    col.authType = QStringLiteral("bearer");
    col.authToken = QStringLiteral("tok_col");
    col.preRequest = QStringLiteral("// col-pre");
    core::Folder fld;
    fld.name = QStringLiteral("Sub");
    fld.authType = QStringLiteral("inherit");
    fld.preRequest = QStringLiteral("// fld-pre");
    core::RequestItem nested;
    nested.name = QStringLiteral("Nested");
    fld.requests.append(nested);
    col.folders.append(fld);
    const auto inh = core::resolveInheritedContext(col, nested.id);
    CHECK(inh.authType == QLatin1String("bearer"));
    CHECK(inh.authToken == QLatin1String("tok_col"));
    CHECK(inh.preRequestChain.contains(QLatin1String("col-pre")));
    CHECK(inh.preRequestChain.contains(QLatin1String("fld-pre")));

    mock.stop();
    CHECK(!mock.isRunning());
}

void testSecretVault() {
    CHECK(core::vault::isSupported());
    const QString secret = QStringLiteral("s3cr3t-tok3n-🚀-value");
    const QString enc = core::vault::protect(secret);
    CHECK(core::vault::isEncrypted(enc));
    CHECK(enc != secret);
    CHECK(core::vault::protect(enc) == enc); // idempotent, never double-encrypts

    bool ok = false;
    CHECK(core::vault::unprotect(enc, &ok) == secret);
    CHECK(ok);

    // Plaintext passthrough for legacy files
    CHECK(core::vault::unprotect(QStringLiteral("plain-legacy"), &ok) == QLatin1String("plain-legacy"));
    CHECK(ok);

    // Corrupt ciphertext fails gracefully
    core::vault::unprotect(QStringLiteral("dpapi:not-valid-base64!!!"), &ok);
    CHECK(!ok);

    // Storage round-trip encrypts secret=true at rest on disk
    const QString tmpDir = QDir::tempPath() + QStringLiteral("/api_tester_vault_test");
    QDir(tmpDir).removeRecursively();
    core::Storage store(tmpDir);
    core::Environment env;
    env.name = QStringLiteral("Prod");
    env.variables.append({QStringLiteral("api_key"), QStringLiteral("sk_live_999"), true, {}, QStringLiteral("text"), true});
    env.variables.append({QStringLiteral("base_url"), QStringLiteral("https://api.test"), true, {}, QStringLiteral("text"), false});
    store.saveEnvironments({env});
    store.saveGlobals({{QStringLiteral("g_sec"), QStringLiteral("top_secret"), true, {}, QStringLiteral("text"), true}});

    // Raw JSON on disk MUST contain dpapi: and NOT plaintext secrets
    QFile ef(tmpDir + QStringLiteral("/environments.json"));
    CHECK(ef.open(QIODevice::ReadOnly));
    const QString rawEnv = QString::fromUtf8(ef.readAll());
    CHECK(rawEnv.contains(QLatin1String("dpapi:")));
    CHECK(!rawEnv.contains(QLatin1String("sk_live_999")));
    CHECK(rawEnv.contains(QLatin1String("https://api.test")));
    ef.close();

    QFile gf(tmpDir + QStringLiteral("/globals.json"));
    CHECK(gf.open(QIODevice::ReadOnly));
    const QString rawGlob = QString::fromUtf8(gf.readAll());
    CHECK(rawGlob.contains(QLatin1String("dpapi:")));
    CHECK(!rawGlob.contains(QLatin1String("top_secret")));
    gf.close();

    // Reloading decrypts transparently
    const auto loadedEnvs = store.loadEnvironments();
    CHECK(loadedEnvs.size() == 1);
    CHECK(loadedEnvs[0].variables[0].value == QLatin1String("sk_live_999"));
    CHECK(loadedEnvs[0].variables[0].secret);
    CHECK(loadedEnvs[0].variables[1].value == QLatin1String("https://api.test"));
    const auto loadedGlobs = store.loadGlobals();
    CHECK(loadedGlobs.size() == 1);
    CHECK(loadedGlobs[0].value == QLatin1String("top_secret"));
    QDir(tmpDir).removeRecursively();
}

void testOAuth1AndJwt() {
    // OAuth 1.0 RFC 5849 percent encoding
    CHECK(core::oauth1PercentEncode(QStringLiteral("a b~c-d_e.f!")) == QLatin1String("a%20b~c-d_e.f%21"));

    core::OAuth1Params cfg;
    cfg.consumerKey = QStringLiteral("dpf43f3p2l4k3l03");
    cfg.consumerSecret = QStringLiteral("kd94hf93k423kf44");
    cfg.token = QStringLiteral("nnch734d00sl2jdk");
    cfg.tokenSecret = QStringLiteral("pfkkdhi9sl3r4s00");
    cfg.signatureMethod = QStringLiteral("HMAC-SHA1");
    cfg.timestamp = QStringLiteral("1191242096");
    cfg.nonce = QStringLiteral("kllo9940pd9333jh");

    const auto r1 = core::signOAuth1(
        QStringLiteral("GET"),
        QStringLiteral("http://photos.example.net/photos?file=vacation.jpg&size=original"),
        {}, cfg);
    CHECK(r1.authorizationHeader.startsWith(QLatin1String("OAuth ")));
    CHECK(r1.authorizationHeader.contains(QLatin1String("oauth_signature_method=\"HMAC-SHA1\"")));
    // Canonical RFC 5849 §3.4 test vector signature!
    CHECK(r1.signature == QLatin1String("tR3+Ty81lMeYAr/Fid0kMTYa/WM="));

    // HMAC-SHA256 & query placement
    cfg.signatureMethod = QStringLiteral("HMAC-SHA256");
    cfg.addTo = QStringLiteral("query");
    const auto r2 = core::signOAuth1(QStringLiteral("POST"), QStringLiteral("https://api.test/res"), {{QStringLiteral("a"), QStringLiteral("1")}}, cfg);
    CHECK(r2.authorizationHeader.isEmpty());
    CHECK(!r2.queryParams.isEmpty());

    // PLAINTEXT
    cfg.signatureMethod = QStringLiteral("PLAINTEXT");
    cfg.addTo = QStringLiteral("header");
    const auto r3 = core::signOAuth1(QStringLiteral("GET"), QStringLiteral("https://api.test/res"), {}, cfg);
    CHECK(r3.signature == QLatin1String("kd94hf93k423kf44&pfkkdhi9sl3r4s00"));

    // JWT build / decode / verify (HS256, HS384, HS512, none)
    const qint64 now = 1700000000;
    const QString payload = QStringLiteral("{\"sub\":\"ada\",\"iss\":\"api-tester\",\"iat\":%1,\"exp\":%2}").arg(now).arg(now + 3600);
    for (const QString& alg : {QStringLiteral("HS256"), QStringLiteral("HS384"), QStringLiteral("HS512")}) {
        QString err;
        const QString jwt = core::encodeJwt(alg, payload, QStringLiteral("super-secret"), {}, &err);
        CHECK(err.isEmpty());
        CHECK(jwt.count(QLatin1Char('.')) == 2);

        const auto dec = core::decodeJwt(QStringLiteral("Bearer ") + jwt);
        CHECK(dec.validFormat);
        CHECK(dec.algorithm == alg);
        CHECK(dec.subject == QLatin1String("ada"));
        CHECK(dec.issuer == QLatin1String("api-tester"));
        CHECK(dec.hasExp && dec.exp == now + 3600);

        const auto okv = core::verifyJwt(jwt, QStringLiteral("super-secret"), now + 60);
        CHECK(okv.signatureValid);
        CHECK(okv.timeValid);

        const auto badSig = core::verifyJwt(jwt, QStringLiteral("wrong-secret"), now + 60);
        CHECK(!badSig.signatureValid);

        const auto expired = core::verifyJwt(jwt, QStringLiteral("super-secret"), now + 7200);
        CHECK(expired.signatureValid);
        CHECK(!expired.timeValid);
    }
    QString uErr;
    const QString unsignedJwt = core::encodeJwt(QStringLiteral("none"), payload, {}, {}, &uErr);
    CHECK(uErr.isEmpty());
    CHECK(core::verifyJwt(unsignedJwt, {}, now + 10).signatureValid);
}

void testAdvancedScriptingPass1() {
    // Prepare temp scripts directory with a helper module
    const QString scriptsDir = QDir::tempPath() + QStringLiteral("/api_tester_scripts_test");
    QDir(scriptsDir).removeRecursively();
    QDir().mkpath(scriptsDir);
    {
        QFile mf(scriptsDir + QStringLiteral("/math_helper.js"));
        CHECK(mf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        mf.write("exports.double = function(n) { return n * 2; };");
    }

    core::RequestData req;
    req.name = QStringLiteral("Advanced");
    req.requestId = QStringLiteral("req-42");
    req.method = QStringLiteral("GET");
    req.url = QStringLiteral("http://localhost/test");
    req.cookies.insert(QStringLiteral("sid"), QStringLiteral("initial"));

    core::ResponseData resp;
    resp.statusCode = 200;
    resp.elapsedMs = 25.0;
    resp.body = QStringLiteral("{\"user\":{\"id\":5,\"roles\":[\"admin\",\"dev\"]},\"score\":9.5}");
    resp.headers.insert(QStringLiteral("content-type"), QStringLiteral("application/json"));
    resp.cookies.insert(QStringLiteral("csrf"), QStringLiteral("tok789"));

    core::ScriptMeta meta;
    meta.iteration = 2;
    meta.iterationCount = 5;
    meta.scriptsDir = scriptsDir;

    const auto sr = core::runTestScript(
        QStringLiteral(R"JS(
            const mh = require("./math_helper");
            pm.test("require helper", () => pm.expect(mh.double(21)).to.equal(42));
            pm.test("info metadata", () => {
                pm.expect(pm.info.requestId).to.equal("req-42");
                pm.expect(pm.info.eventName).to.equal("test");
                pm.expect(pm.info.iteration).to.equal(2);
                pm.expect(pm.info.iterationCount).to.equal(5);
            });
            pm.test("deep chai", () => {
                pm.expect({ a: 1, b: [2, 3] }).to.deep.equal({ b: [2, 3], a: 1 });
                pm.expect(data.user).to.have.all.keys("id", "roles");
                pm.expect(data.user).to.have.any.keys("missing", "roles");
                pm.expect(data.score).to.be.within(9, 10);
                pm.expect(data.score).to.be.at.least(9.5);
                pm.expect(data.score).to.be.closeTo(9.4, 0.2);
                pm.expect(data.user.roles).to.include.members(["dev", "admin"]);
                pm.expect(() => { throw new Error("boom!"); }).to.throw("boom");
                pm.expect(data.user.id).to.satisfy(n => n > 0 && n < 10);
            });
            pm.test("cookies api", () => {
                pm.expect(pm.cookies.get("sid")).to.equal("initial");
                pm.expect(pm.response.cookies.get("csrf")).to.equal("tok789");
                pm.cookies.set("theme", "dark");
                pm.cookies.remove("sid");
            });
            pm.test("require blocks traversal", () => {
                let blocked = false;
                try { require("../evil.js"); } catch (e) { blocked = true; }
                pm.expect(blocked).to.be.true;
            });
        )JS"),
        req, resp, {}, {}, 3.0, {}, meta);

    if (!sr.error.isEmpty()) std::cerr << "  adv.error: " << sr.error.toStdString() << "\n";
    CHECK(sr.error.isEmpty());
    CHECK(sr.tests.size() == 5);
    for (const auto& [name, ok] : sr.tests) {
        if (!ok) std::cerr << "  adv FAIL: " << name.toStdString() << " -> " << sr.details.value(name).toStdString() << "\n";
        CHECK(ok);
    }
    CHECK(sr.cookies.value(QStringLiteral("theme")) == QLatin1String("dark"));
    CHECK(sr.cookiesRemoved.contains(QStringLiteral("sid")));
    QDir(scriptsDir).removeRecursively();
}

void testMultipartContentTypePass2() {
    // 1. KeyValue JSON round-trip preserves content_type
    core::KeyValue kv;
    kv.key = QStringLiteral("metadata");
    kv.value = QStringLiteral("{\"a\":1}");
    kv.type = QStringLiteral("text");
    kv.contentType = QStringLiteral("application/json");
    const auto kv2 = core::KeyValue::fromJson(kv.toJson());
    CHECK(kv2.contentType == QLatin1String("application/json"));

    // 2. Real multipart upload verifies per-part Content-Type on the wire
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    const quint16 port = server.serverPort();
    QByteArray captured;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (auto* sock = server.nextPendingConnection()) {
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, &captured]() {
                captured.append(sock->readAll());
                const int hdrEnd = captured.indexOf("\r\n\r\n");
                if (hdrEnd < 0) return;
                int cl = 0;
                for (const auto& ln : captured.left(hdrEnd).split('\n')) {
                    if (ln.toLower().startsWith("content-length:")) cl = ln.mid(15).trimmed().toInt();
                }
                if (captured.size() >= hdrEnd + 4 + cl) {
                    const QByteArray resp = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 11\r\nConnection: close\r\n\r\n{\"ok\":true}";
                    sock->write(resp);
                    sock->flush();
                    sock->disconnectFromHost();
                }
            });
        }
    });

    const QString tmpFile = QDir::tempPath() + QStringLiteral("/api_tester_mp_test.txt");
    {
        QFile f(tmpFile);
        CHECK(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("hello multipart");
    }

    core::RequestEngine engine;
    core::RequestData req;
    req.method = QStringLiteral("POST");
    req.url = QStringLiteral("http://127.0.0.1:%1/upload").arg(port);
    req.bodyType = QStringLiteral("form-data");
    req.timeout = 5.0;
    req.formFields.append({QStringLiteral("meta"), QStringLiteral("{\"v\":2}"), QStringLiteral("text"), true, QStringLiteral("application/json")});
    req.formFields.append({QStringLiteral("doc"), tmpFile, QStringLiteral("file"), true, QStringLiteral("text/x-custom")});

    core::ResponseData resp;
    QEventLoop loop;
    auto fut = QtConcurrent::run([&engine, req]() { return engine.sendBlocking(req); });
    QFutureWatcher<core::ResponseData> watcher;
    QObject::connect(&watcher, &QFutureWatcher<core::ResponseData>::finished, &loop, [&]() {
        resp = watcher.result();
        loop.quit();
    });
    watcher.setFuture(fut);
    loop.exec();

    QFile::remove(tmpFile);
    CHECK(resp.error.isEmpty());
    CHECK(resp.statusCode == 200);
    const QString wire = QString::fromUtf8(captured);
    CHECK(wire.contains(QLatin1String("Content-Type: application/json")));
    CHECK(wire.contains(QLatin1String("Content-Type: text/x-custom")));
    CHECK(wire.contains(QLatin1String("hello multipart")));
}

void testPass3LoadDiffMonitor() {
    // 1. Percentile math
    std::vector<double> sorted = {10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
    CHECK(qAbs(core::computePercentile(sorted, 50.0) - 55.0) < 0.01);
    CHECK(qAbs(core::computePercentile(sorted, 95.0) - 95.5) < 0.01);
    CHECK(qAbs(core::computePercentile(sorted, 0.0) - 10.0) < 0.01);
    CHECK(qAbs(core::computePercentile(sorted, 100.0) - 100.0) < 0.01);

    // 2. Request-vs-Request diff
    core::RequestItem a, b;
    a.name = QStringLiteral("List v1"); a.method = QStringLiteral("GET"); a.url = QStringLiteral("https://api.test/v1/items");
    a.headers.append({QStringLiteral("Accept"), QStringLiteral("application/json"), true, {}, QStringLiteral("text"), false, {}});
    a.headers.append({QStringLiteral("X-Old"), QStringLiteral("1"), true, {}, QStringLiteral("text"), false, {}});
    b = a;
    b.name = QStringLiteral("List v2"); b.url = QStringLiteral("https://api.test/v2/items");
    b.headers.removeAt(1);
    b.headers.append({QStringLiteral("X-New"), QStringLiteral("2"), true, {}, QStringLiteral("text"), false, {}});
    const auto diffs = core::compareRequests(a, b);
    CHECK(diffs.size() == 3); // URL changed, X-Old removed, X-New added
    CHECK(core::formatRequestForDiff(a).contains(QLatin1String("GET https://api.test/v1/items")));

    // 3. LoadTester live run against MockServer
    core::MockServer mock;
    core::MockRoute route;
    route.method = QStringLiteral("GET");
    route.path = QStringLiteral("/ping");
    route.statusCode = 200;
    route.body = QStringLiteral("{\"pong\":true}");
    mock.setRoutes({route});
    CHECK(mock.start(0));
    const quint16 port = mock.port();

    core::LoadTestConfig cfg;
    cfg.request.method = QStringLiteral("GET");
    cfg.request.url = QStringLiteral("http://127.0.0.1:%1/ping").arg(port);
    cfg.request.timeout = 5.0;
    cfg.virtualUsers = 3;
    cfg.durationSeconds = 5;
    cfg.maxRequests = 12;

    core::LoadTester tester;
    core::LoadTestSnapshot finalSnap;
    QEventLoop loop;
    QObject::connect(&tester, &core::LoadTester::finished, &loop, [&](const core::LoadTestSnapshot& s) {
        finalSnap = s;
        loop.quit();
    });
    QTimer::singleShot(8000, &loop, &QEventLoop::quit);
    CHECK(tester.start(cfg));
    loop.exec();
    tester.stop();
    CHECK(finalSnap.totalRequests == 12);
    CHECK(finalSnap.okCount == 12);
    CHECK(finalSnap.errorCount == 0);
    CHECK(finalSnap.p95Ms >= finalSnap.p50Ms);
    CHECK(finalSnap.asCsv().contains(QLatin1String("second,requests,errors")));
    CHECK(finalSnap.asJson(QStringLiteral("ping")).contains("latency_ms"));

    // 4. MonitorJob JSON round-trip & MonitorScheduler persistence + Run Now
    const QString tmpDir = QDir::tempPath() + QStringLiteral("/api_tester_mon_test");
    QDir(tmpDir).removeRecursively();
    core::Collection col;
    col.name = QStringLiteral("PingCol");
    core::RequestItem req;
    req.name = QStringLiteral("Ping");
    req.method = QStringLiteral("GET");
    req.url = QStringLiteral("http://127.0.0.1:%1/ping").arg(port);
    req.tests = QStringLiteral("pm.test('200', () => pm.response.to.have.status(200));");
    col.requests.append(req);

    core::RequestEngine engine;
    core::MonitorScheduler sched(&engine);
    sched.setDataDir(tmpDir);
    sched.setProviders([&]() { return QList<core::Collection>{col}; },
                       [](const QString&) { return QMap<QString, QString>{}; },
                       []() { return QMap<QString, QString>{}; });
    core::MonitorJob job;
    job.name = QStringLiteral("Health");
    job.collectionId = col.id;
    job.collectionName = col.name;
    job.intervalSeconds = 60;
    job.enabled = false;
    sched.upsertJob(job);

    core::MonitorRunLog gotLog;
    QEventLoop mloop;
    QObject::connect(&sched, &core::MonitorScheduler::jobFinished, &mloop,
                     [&](const QString&, const QString&, const core::MonitorRunLog& l) {
                         gotLog = l;
                         mloop.quit();
                     });
    QTimer::singleShot(8000, &mloop, &QEventLoop::quit);
    CHECK(sched.runNow(job.id));
    mloop.exec();
    CHECK(gotLog.ok());
    CHECK(gotLog.requestsRun == 1);
    CHECK(gotLog.testsPassed == 1);

    // Reload persisted monitors.json
    core::MonitorScheduler sched2(&engine);
    sched2.setDataDir(tmpDir);
    sched2.load();
    CHECK(sched2.jobs().size() == 1);
    CHECK(sched2.jobs()[0].history.size() == 1);
    CHECK(sched2.jobs()[0].lastOk);
    QDir(tmpDir).removeRecursively();
    mock.stop();
}

void testPass4MqttGrpcOpenApi() {
    // 1. MQTT remaining-length codec & packet round-trips (3.1.1 & 5.0)
    for (int v : {0, 127, 128, 16383, 16384, 2097151}) {
        const QByteArray enc = core::mqtt_wire::encodeRemainingLength(v);
        int dec = -1, used = 0;
        CHECK(core::mqtt_wire::decodeRemainingLength(enc, 0, &dec, &used));
        CHECK(dec == v);
        CHECK(used == enc.size());
    }
    for (int proto : {4, 5}) {
        const QByteArray pub = core::mqtt_wire::encodePublish(
            QStringLiteral("sensors/room1"), QByteArray("{\"t\":21}"), 1, true, 42, proto);
        int remLen = 0, used = 0;
        CHECK(core::mqtt_wire::decodeRemainingLength(pub, 1, &remLen, &used));
        QString topic; QByteArray payload; int qos = -1; bool retained = false; quint16 pid = 0;
        CHECK(core::mqtt_wire::parsePublish(static_cast<quint8>(pub[0]), pub.mid(1 + used, remLen), proto,
                                            &topic, &payload, &qos, &retained, &pid));
        CHECK(topic == QLatin1String("sensors/room1"));
        CHECK(payload == QByteArray("{\"t\":21}"));
        CHECK(qos == 1);
        CHECK(retained);
        CHECK(pid == 42);
    }

    // Live MQTT loopback mini-broker test (CONNECT -> CONNACK -> SUBSCRIBE -> PUBLISH -> PUBACK)
    QTcpServer broker;
    CHECK(broker.listen(QHostAddress::LocalHost, 0));
    const quint16 mport = broker.serverPort();
    QObject::connect(&broker, &QTcpServer::newConnection, &broker, [&]() {
        auto* s = broker.nextPendingConnection();
        QObject::connect(s, &QTcpSocket::readyRead, s, [s]() {
            const QByteArray rx = s->readAll();
            if (rx.isEmpty()) return;
            const quint8 pktType = static_cast<quint8>(rx[0]) >> 4;
            if (pktType == 1) { // CONNECT -> CONNACK accepted
                s->write(QByteArray("\x20\x02\x00\x00", 4));
            } else if (pktType == 8) { // SUBSCRIBE -> SUBACK + echo PUBLISH
                const quint16 pid = static_cast<quint16>((static_cast<unsigned char>(rx[2]) << 8) | static_cast<unsigned char>(rx[3]));
                QByteArray suback;
                suback.append('\x90'); suback.append('\x03');
                suback.append(static_cast<char>(pid >> 8)); suback.append(static_cast<char>(pid & 0xFF));
                suback.append('\x00');
                s->write(suback);
                s->write(core::mqtt_wire::encodePublish(QStringLiteral("test/echo"), QByteArray("hello-mqtt"), 0, false, 0, 4));
            }
            s->flush();
        });
    });
    core::MqttClient mq;
    bool gotMsg = false;
    QString gotPayload;
    QEventLoop mqLoop;
    QObject::connect(&mq, &core::MqttClient::stateChanged, &mqLoop, [&](const QString&, bool ok) {
        if (ok) mq.subscribe(QStringLiteral("test/echo"), 0);
    });
    QObject::connect(&mq, &core::MqttClient::messageReceived, &mqLoop, [&](const core::MqttMessage& m) {
        gotMsg = true;
        gotPayload = QString::fromUtf8(m.payload);
        mqLoop.quit();
    });
    QTimer::singleShot(4000, &mqLoop, &QEventLoop::quit);
    core::MqttConnectOptions mo;
    mo.host = QStringLiteral("127.0.0.1"); mo.port = mport; mo.protocolVersion = 4;
    mq.connectToBroker(mo);
    mqLoop.exec();
    mq.disconnectFromBroker();
    CHECK(gotMsg);
    CHECK(gotPayload == QLatin1String("hello-mqtt"));

    // 2. gRPC .proto parser + Protobuf wire JSON round-trip + 5-byte gRPC frame
    const QString proto = QStringLiteral(R"PROTO(
        syntax = "proto3";
        package demo;
        service Echo {
            rpc Send (EchoReq) returns (EchoResp);
        }
        message EchoReq {
            string text = 1;
            int32 count = 2;
            sint32 delta = 3;
            bool active = 4;
            repeated string tags = 5;
            double ratio = 6;
        }
        message EchoResp {
            string ok = 1;
        }
    )PROTO");
    const auto schema = core::parseProtoText(proto);
    CHECK(schema.ok());
    CHECK(schema.package == QLatin1String("demo"));
    CHECK(schema.rpcs.size() == 1);
    CHECK(schema.rpcs[0].fullPath() == QLatin1String("/demo.Echo/Send"));
    CHECK(schema.sampleJsonFor(QStringLiteral("EchoReq")).contains(QLatin1String("tags")));

    QString pErr;
    const QByteArray wire = core::encodeJsonToProtobuf(
        schema, QStringLiteral("EchoReq"),
        QStringLiteral(R"({"text":"hi","count":42,"delta":-7,"active":true,"tags":["a","b"],"ratio":1.5})"),
        &pErr);
    CHECK(pErr.isEmpty());
    CHECK(!wire.isEmpty());

    const QByteArray frame = core::frameGrpcMessage(wire);
    QByteArray unframed;
    bool compressed = true;
    CHECK(core::unframeGrpcMessage(frame, &unframed, &compressed));
    CHECK(!compressed);
    CHECK(unframed == wire);

    const QString decJson = core::decodeProtobufToJson(schema, QStringLiteral("EchoReq"), unframed, &pErr);
    CHECK(pErr.isEmpty());
    CHECK(decJson.contains(QLatin1String("\"hi\"")));
    CHECK(decJson.contains(QLatin1String("-7")));
    CHECK(decJson.contains(QLatin1String("42")));
    CHECK(decJson.contains(QLatin1String("true")));

    // 3. OpenAPI validation & bi-directional Collection <-> OpenAPI round-trip
    core::Collection col;
    col.name = QStringLiteral("Sync API");
    col.description = QStringLiteral("Round-trip test");
    core::RequestItem req;
    req.name = QStringLiteral("Create Item");
    req.method = QStringLiteral("POST");
    req.url = QStringLiteral("https://api.sync.test/items");
    req.bodyType = QStringLiteral("json");
    req.body = QStringLiteral("{\"name\":\"Widget\"}");
    col.requests.append(req);

    const QString yaml = core::collectionToOpenApiYaml(col);
    CHECK(yaml.contains(QLatin1String("Sync API")));
    CHECK(yaml.contains(QLatin1String("/items")));
    const auto valRes = core::validateOpenApiSpec(yaml);
    CHECK(valRes.valid);
    CHECK(valRes.pathCount == 1);
    CHECK(valRes.operationCount == 1);
    CHECK(valRes.collection.name == QLatin1String("Sync API"));

    const auto badRes = core::validateOpenApiSpec(QStringLiteral("{\"foo\":\"bar\"}"));
    CHECK(!badRes.valid);
    CHECK(!badRes.errors.isEmpty());
}

void testVariableResolver() {
    core::VariableResolver r(
        {{QStringLiteral("host"), QStringLiteral("env.test")}},
        {{QStringLiteral("host"), QStringLiteral("col.test")}},
        {{QStringLiteral("host"), QStringLiteral("global.test")}});
    CHECK(r.resolve(QStringLiteral("https://{{host}}/v1")) == QLatin1String("https://env.test/v1"));
    const QString u = r.resolve(QStringLiteral("{{$uuid}}"));
    CHECK(u.length() >= 32);
    r.resolve(QStringLiteral("{{missing_var}}"));
    CHECK(r.unresolved.contains(QStringLiteral("missing_var")));
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    testVariableResolver();
    testSecretVault();
    testOAuth1AndJwt();
    testJsonSchema();
    testImporters();
    testScriptsAndVisualizer();
    testAdvancedScriptingPass1();
    testMultipartContentTypePass2();
    testPass3LoadDiffMonitor();
    testPass4MqttGrpcOpenApi();
    testMockServerAndRequestEngine();

    std::cout << "APITesterTests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
