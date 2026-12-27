#include "core/scripts.hpp"
#include "core/json_schema.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSEngine>
#include <QJSValue>
#include <QMessageAuthenticationCode>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <atomic>
#include <thread>

namespace core {

namespace {

// Pure C++ helper object exposed to the JS sandbox as `_native`
class ScriptCryptoHelper : public QObject {
    Q_OBJECT
public:
    explicit ScriptCryptoHelper(const QString& scriptsDir, QObject* parent = nullptr)
        : QObject(parent), m_scriptsDir(scriptsDir) {}

    // Sandboxed local CommonJS module loader for require("helper") / require("./helper.js")
    Q_INVOKABLE QVariantMap loadModule(const QString& rawName) const {
        QVariantMap out;
        out.insert(QStringLiteral("ok"), false);
        QString name = rawName.trimmed();
        if (name.isEmpty()) {
            out.insert(QStringLiteral("error"), QStringLiteral("require(): module name is empty"));
            return out;
        }
        if (name.startsWith(QLatin1String("./"))) name = name.mid(2);
        if (name.contains(QLatin1String("..")) || name.contains(QLatin1Char(':')) ||
            name.startsWith(QLatin1Char('/')) || name.startsWith(QLatin1Char('\\'))) {
            out.insert(QStringLiteral("error"), QStringLiteral("require(): path traversal or absolute paths are blocked (%1)").arg(rawName));
            return out;
        }
        if (!name.endsWith(QLatin1String(".js"), Qt::CaseInsensitive)) name += QStringLiteral(".js");
        const QString baseDir = m_scriptsDir.isEmpty() ? (dataDirPath() + QStringLiteral("/scripts")) : m_scriptsDir;
        const QDir root(baseDir);
        if (!root.exists()) {
            out.insert(QStringLiteral("error"), QStringLiteral("require(): scripts folder does not exist: %1").arg(baseDir));
            return out;
        }
        const QString canonicalRoot = root.canonicalPath();
        const QFileInfo fi(root.filePath(name));
        const QString canonicalFile = fi.canonicalFilePath();
        if (canonicalFile.isEmpty() || !fi.isFile() ||
            !canonicalFile.startsWith(canonicalRoot + QLatin1Char('/'), Qt::CaseInsensitive)) {
            out.insert(QStringLiteral("error"), QStringLiteral("require(): module not found in scripts folder: %1").arg(rawName));
            return out;
        }
        if (fi.size() > 256 * 1024) {
            out.insert(QStringLiteral("error"), QStringLiteral("require(): module exceeds 256 KB limit: %1").arg(rawName));
            return out;
        }
        QFile f(canonicalFile);
        if (!f.open(QIODevice::ReadOnly)) {
            out.insert(QStringLiteral("error"), QStringLiteral("require(): failed to read %1").arg(rawName));
            return out;
        }
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("id"), canonicalFile);
        out.insert(QStringLiteral("code"), QString::fromUtf8(f.readAll()));
        return out;
    }

    Q_INVOKABLE QString sha256(const QString& text) const {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
    }
    Q_INVOKABLE QString sha1(const QString& text) const {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex());
    }
    Q_INVOKABLE QString md5(const QString& text) const {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Md5).toHex());
    }
    Q_INVOKABLE QString hmacSha256(const QString& key, const QString& text) const {
        return QString::fromLatin1(QMessageAuthenticationCode::hash(
            text.toUtf8(), key.toUtf8(), QCryptographicHash::Sha256).toHex());
    }
    Q_INVOKABLE QString base64Encode(const QString& text) const {
        return QString::fromLatin1(text.toUtf8().toBase64());
    }
    Q_INVOKABLE QString base64Decode(const QString& b64) const {
        return QString::fromUtf8(QByteArray::fromBase64(b64.toLatin1()));
    }
    Q_INVOKABLE QString uuid() const {
        return QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    Q_INVOKABLE QStringList validateJsonSchema(const QString& jsonText, const QString& schemaText) const {
        const auto res = core::validateJsonSchemaText(jsonText, schemaText);
        return res.errors;
    }
    // Powers pm.sendRequest(urlOrOptions, callback) inside JS scripts!
    Q_INVOKABLE QVariantMap sendRequest(const QVariantMap& opts) const {
        core::RequestData req;
        req.url = opts.value(QStringLiteral("url")).toString().trimmed();
        req.method = opts.value(QStringLiteral("method"), QStringLiteral("GET")).toString().toUpper();
        req.timeout = qBound(1.0, opts.value(QStringLiteral("timeout"), 10.0).toDouble(), 30.0);
        const auto hdrs = opts.value(QStringLiteral("headers")).toMap();
        for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
            req.headers.insert(it.key(), it.value().toString());
        }
        const QString body = opts.value(QStringLiteral("body")).toString();
        if (!body.isEmpty()) {
            req.body = body;
            req.bodyType = body.trimmed().startsWith(QLatin1Char('{')) || body.trimmed().startsWith(QLatin1Char('['))
                ? QStringLiteral("json") : QStringLiteral("raw");
        }
        core::RequestEngine engine;
        const core::ResponseData resp = engine.sendBlocking(req);
        QVariantMap hOut;
        for (auto it = resp.headers.constBegin(); it != resp.headers.constEnd(); ++it) {
            hOut.insert(it.key(), it.value());
        }
        return {
            {QStringLiteral("error"), resp.error},
            {QStringLiteral("code"), resp.statusCode},
            {QStringLiteral("status"), resp.reason},
            {QStringLiteral("responseTime"), resp.elapsedMs},
            {QStringLiteral("body"), resp.body},
            {QStringLiteral("headers"), hOut},
        };
    }

private:
    QString m_scriptsDir;
};

QJSValue mapToJs(QJSEngine& engine, const QMap<QString, QString>& map) {
    QJSValue obj = engine.newObject();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        obj.setProperty(it.key(), it.value());
    }
    return obj;
}

QMap<QString, QString> jsToStringMap(const QJSValue& val) {
    QMap<QString, QString> out;
    if (!val.isObject()) return out;
    const QVariantMap vm = val.toVariant().toMap();
    for (auto it = vm.constBegin(); it != vm.constEnd(); ++it) {
        out.insert(it.key(), it.value().toString());
    }
    return out;
}

const char* kBootstrapJs = R"JS(
(function(ctx) {
    function makeScope(initial) {
        const data = Object.assign({}, initial || {});
        return {
            get: function(k, def) { return Object.prototype.hasOwnProperty.call(data, k) ? data[k] : (def === undefined ? "" : def); },
            set: function(k, v) { data[String(k)] = (v === null || v === undefined) ? "" : String(v); },
            unset: function(k) { delete data[String(k)]; },
            has: function(k) { return Object.prototype.hasOwnProperty.call(data, k); },
            clear: function() { for (const k of Object.keys(data)) delete data[k]; },
            toObject: function() { return Object.assign({}, data); },
            _raw: function() { return data; }
        };
    }

    function deepEqual(a, b) {
        if (a === b) return true;
        if (a && b && typeof a === 'object' && typeof b === 'object') {
            if (Array.isArray(a) !== Array.isArray(b)) return false;
            const ka = Object.keys(a).sort();
            const kb = Object.keys(b).sort();
            if (ka.length !== kb.length) return false;
            for (let i = 0; i < ka.length; i++) {
                if (ka[i] !== kb[i] || !deepEqual(a[ka[i]], b[kb[i]])) return false;
            }
            return true;
        }
        return false;
    }

    function makeExpect(value) {
        let negated = false;
        let isDeep = false;
        let keysMode = "all";
        function assertCond(ok, msg) {
            if (negated ? ok : !ok) throw new Error((negated ? "expected NOT: " : "") + msg);
        }
        function normalizeKeys(args) {
            if (args.length === 1 && Array.isArray(args[0])) return args[0].map(String);
            if (args.length === 1 && args[0] && typeof args[0] === 'object') return Object.keys(args[0]);
            return Array.prototype.slice.call(args).map(String);
        }
        const api = {
            get not() { negated = !negated; return api; },
            get deep() { isDeep = true; return api; },
            get all() { keysMode = "all"; return api; },
            get any() { keysMode = "any"; return api; },
            get to() { return api; },
            get be() { return api; },
            get have() { return api; },
            get at() { return api; },
            get been() { return api; },
            get is() { return api; },
            get that() { return api; },
            get which() { return api; },
            get and() { return api; },
            get with() { return api; },
            get of() { return api; },
            equal: function(other) {
                const ok = isDeep ? deepEqual(value, other) : (value === other);
                assertCond(ok, "expected " + JSON.stringify(other) + ", got " + JSON.stringify(value));
                return api;
            },
            eq: function(other) { return api.equal(other); },
            eql: function(other) { assertCond(deepEqual(value, other), "expected " + JSON.stringify(other) + ", got " + JSON.stringify(value)); return api; },
            to_equal: function(other) { return api.eql(other); },
            to_not_equal: function(other) { negated = !negated; return api.eql(other); },
            to_be_true: function() { assertCond(Boolean(value), "expected truthy, got " + JSON.stringify(value)); return api; },
            to_be_false: function() { assertCond(!Boolean(value), "expected falsy, got " + JSON.stringify(value)); return api; },
            to_be_none: function() { assertCond(value === null || value === undefined, "expected null/undefined, got " + JSON.stringify(value)); return api; },
            include: function(needle) {
                if (typeof value === 'string' || Array.isArray(value)) {
                    assertCond(value.indexOf(needle) >= 0, "expected " + JSON.stringify(value) + " to include " + JSON.stringify(needle));
                } else if (value && typeof value === 'object' && needle && typeof needle === 'object') {
                    let ok = true;
                    for (const k of Object.keys(needle)) {
                        if (!Object.prototype.hasOwnProperty.call(value, k) || !deepEqual(value[k], needle[k])) { ok = false; break; }
                    }
                    assertCond(ok, "expected object to include " + JSON.stringify(needle));
                } else {
                    assertCond(false, "expected " + JSON.stringify(value) + " to include " + JSON.stringify(needle));
                }
                return api;
            },
            includes: function(needle) { return api.include(needle); },
            contain: function(needle) { return api.include(needle); },
            contains: function(needle) { return api.include(needle); },
            to_contain: function(needle) { return api.include(needle); },
            string: function(sub) {
                assertCond(typeof value === 'string' && value.indexOf(String(sub)) >= 0,
                           "expected string " + JSON.stringify(value) + " to contain " + JSON.stringify(sub));
                return api;
            },
            property: function(key, expectedVal) {
                const hasKey = value !== null && typeof value === 'object' && Object.prototype.hasOwnProperty.call(value, key);
                if (arguments.length >= 2) {
                    const ok = hasKey && (isDeep ? deepEqual(value[key], expectedVal) : value[key] === expectedVal);
                    assertCond(ok, "expected property " + JSON.stringify(key) + " to equal " + JSON.stringify(expectedVal) + ", got " + (hasKey ? JSON.stringify(value[key]) : "<missing>"));
                } else {
                    assertCond(hasKey, "expected object to have property " + JSON.stringify(key));
                }
                return api;
            },
            keys: function() {
                const wanted = normalizeKeys(arguments);
                const actual = (value && typeof value === 'object') ? Object.keys(value) : [];
                let ok = false;
                if (keysMode === "any") ok = wanted.some(k => actual.indexOf(k) >= 0);
                else ok = wanted.every(k => actual.indexOf(k) >= 0);
                assertCond(ok, "expected keys " + JSON.stringify(wanted) + " (" + keysMode + ") in " + JSON.stringify(actual));
                return api;
            },
            key: function() { return api.keys.apply(api, arguments); },
            members: function(expectedArr) {
                const ok = Array.isArray(value) && Array.isArray(expectedArr) &&
                    expectedArr.every(x => value.some(y => isDeep ? deepEqual(x, y) : x === y));
                assertCond(ok, "expected members " + JSON.stringify(expectedArr) + " in " + JSON.stringify(value));
                return api;
            },
            to_have_key: function(key) { return api.property(key); },
            lengthOf: function(n) {
                const actual = (value && typeof value.length === 'number') ? value.length : -1;
                assertCond(actual === n, "expected length " + n + ", got " + actual);
                return api;
            },
            length: function(n) { return api.lengthOf(n); },
            to_have_length: function(n) { return api.lengthOf(n); },
            above: function(n) { assertCond(value > n, "expected " + value + " > " + n); return api; },
            gt: function(n) { return api.above(n); },
            least: function(n) { assertCond(value >= n, "expected " + value + " >= " + n); return api; },
            gte: function(n) { return api.least(n); },
            below: function(n) { assertCond(value < n, "expected " + value + " < " + n); return api; },
            lt: function(n) { return api.below(n); },
            most: function(n) { assertCond(value <= n, "expected " + value + " <= " + n); return api; },
            lte: function(n) { return api.most(n); },
            within: function(lo, hi) { assertCond(value >= lo && value <= hi, "expected " + value + " within [" + lo + ", " + hi + "]"); return api; },
            closeTo: function(n, delta) { assertCond(Math.abs(value - n) <= delta, "expected " + value + " within " + delta + " of " + n); return api; },
            to_be_greater_than: function(n) { return api.above(n); },
            to_be_less_than: function(n) { return api.below(n); },
            satisfy: function(fn) {
                if (typeof fn !== 'function') throw new Error("satisfy() expects a function");
                assertCond(Boolean(fn(value)), "expected " + JSON.stringify(value) + " to satisfy predicate");
                return api;
            },
            throws: function(expected) {
                if (typeof value !== 'function') throw new Error("throws() expects a function");
                let threw = false, errMsg = "";
                try { value(); } catch (e) { threw = true; errMsg = e && e.message ? String(e.message) : String(e); }
                if (!threw) { assertCond(false, "expected function to throw"); return api; }
                if (expected instanceof RegExp) assertCond(expected.test(errMsg), "expected error " + JSON.stringify(errMsg) + " to match " + expected);
                else if (typeof expected === 'string') assertCond(errMsg.indexOf(expected) >= 0, "expected error " + JSON.stringify(errMsg) + " to include " + JSON.stringify(expected));
                else assertCond(true, "function threw");
                return api;
            },
            throw: function(expected) { return api.throws(expected); },
            match: function(re) {
                const regex = (re instanceof RegExp) ? re : new RegExp(String(re));
                assertCond(regex.test(String(value)), "expected " + JSON.stringify(value) + " to match " + regex);
                return api;
            },
            to_match: function(re) { return api.match(re); },
            a: function(typeName) {
                const actual = Array.isArray(value) ? "array" : (value === null ? "null" : typeof value);
                assertCond(actual === String(typeName).toLowerCase(), "expected type " + typeName + ", got " + actual);
                return api;
            },
            an: function(typeName) { return api.a(typeName); },
            oneOf: function(arr) {
                const ok = Array.isArray(arr) && arr.indexOf(value) >= 0;
                assertCond(ok, "expected " + JSON.stringify(value) + " to be one of " + JSON.stringify(arr));
                return api;
            },
            get ok() { assertCond(Boolean(value), "expected truthy, got " + JSON.stringify(value)); return api; },
            get exist() { assertCond(value !== null && value !== undefined, "expected value to exist"); return api; },
            get true() { assertCond(value === true, "expected true, got " + JSON.stringify(value)); return api; },
            get false() { assertCond(value === false, "expected false, got " + JSON.stringify(value)); return api; },
            get null() { assertCond(value === null, "expected null, got " + JSON.stringify(value)); return api; },
            get undefined() { assertCond(value === undefined, "expected undefined, got " + JSON.stringify(value)); return api; },
            get empty() {
                const len = (value && typeof value.length === 'number') ? value.length : (value && typeof value === 'object' ? Object.keys(value).length : -1);
                assertCond(len === 0, "expected empty, got " + JSON.stringify(value));
                return api;
            }
        };
        const includeFn = function(needle) {
            if (typeof value === 'string' || Array.isArray(value)) {
                const ok = isDeep && Array.isArray(value)
                    ? value.some(function(el) { return deepEqual(el, needle); })
                    : (value.indexOf(needle) >= 0);
                assertCond(ok, "expected " + JSON.stringify(value) + " to include " + JSON.stringify(needle));
            } else if (value && typeof value === 'object' && needle && typeof needle === 'object') {
                let ok = true;
                for (const k of Object.keys(needle)) {
                    if (!Object.prototype.hasOwnProperty.call(value, k) || !deepEqual(value[k], needle[k])) { ok = false; break; }
                }
                assertCond(ok, "expected object to include " + JSON.stringify(needle));
            } else {
                assertCond(false, "expected " + JSON.stringify(value) + " to include " + JSON.stringify(needle));
            }
            return api;
        };
        includeFn.members = function(arr) { return api.members(arr); };
        includeFn.keys = function() { return api.keys.apply(api, arguments); };
        includeFn.key = function() { return api.key.apply(api, arguments); };
        includeFn.string = function(sub) { return api.string(sub); };
        Object.defineProperty(includeFn, "all", { get: function() { keysMode = "all"; return api; } });
        Object.defineProperty(includeFn, "any", { get: function() { keysMode = "any"; return api; } });
        Object.defineProperty(includeFn, "deep", { get: function() { isDeep = true; return api; } });
        Object.defineProperty(includeFn, "not", { get: function() { negated = !negated; return api; } });
        api.include = includeFn;
        api.includes = includeFn;
        api.contain = includeFn;
        api.contains = includeFn;
        return api;
    }

    const testResults = [];
    const testDetails = {};
    const logs = [];

    const envScope = makeScope(ctx.environment);
    const globScope = makeScope(ctx.globals);
    const iterScope = makeScope(ctx.iterationData || {});
    const cookieData = Object.assign({}, ctx.cookies || {});
    const cookiesRemoved = [];
    let cookiesCleared = false;
    const cookiesApi = {
        get: function(k, def) { return Object.prototype.hasOwnProperty.call(cookieData, k) ? cookieData[k] : (def === undefined ? "" : def); },
        has: function(k) { return Object.prototype.hasOwnProperty.call(cookieData, k); },
        all: function() { return Object.keys(cookieData).map(k => ({ name: k, value: cookieData[k] })); },
        toObject: function() { return Object.assign({}, cookieData); },
        set: function(k, v) {
            if (k && typeof k === 'object') { cookieData[String(k.name)] = String(k.value || ""); }
            else { cookieData[String(k)] = String(v === undefined || v === null ? "" : v); }
        },
        upsert: function(k, v) { cookiesApi.set(k, v); },
        remove: function(k) { const key = String(k); delete cookieData[key]; if (cookiesRemoved.indexOf(key) < 0) cookiesRemoved.push(key); },
        unset: function(k) { cookiesApi.remove(k); },
        clear: function() { for (const k of Object.keys(cookieData)) delete cookieData[k]; cookiesCleared = true; },
        jar: function() { return cookiesApi; }
    };
    let visualizerHtml = "";

    const _moduleCache = {};
    const _moduleLoading = {};
    globalThis.require = function(name) {
        const res = _native.loadModule(String(name));
        if (!res || !res.ok) throw new Error(res && res.error ? res.error : ("Cannot load module: " + name));
        if (Object.prototype.hasOwnProperty.call(_moduleCache, res.id)) return _moduleCache[res.id].exports;
        if (_moduleLoading[res.id]) throw new Error("Circular require detected: " + name);
        const mod = { exports: {} };
        _moduleLoading[res.id] = true;
        try {
            const fn = new Function("require", "module", "exports", "pm", "CryptoJS", res.code);
            fn(globalThis.require, mod, mod.exports, globalThis.pm, globalThis.CryptoJS);
            _moduleCache[res.id] = mod;
        } finally {
            delete _moduleLoading[res.id];
        }
        return mod.exports;
    };

    function renderMustache(tpl, data) {
        if (!tpl) return "";
        let s = String(tpl);
        const lookupPath = function(obj, path) {
            if (path === "this" || path === ".") return obj;
            const parts = String(path).split(".");
            let cur = obj;
            for (const p of parts) {
                if (cur === null || cur === undefined) return "";
                cur = cur[p];
            }
            return (cur === null || cur === undefined) ? "" : cur;
        };
        s = s.replace(/\{\{#each\s+([^}]+)\}\}([\s\S]*?)\{\{\/each\}\}/g, function(_, expr, inner) {
            const arr = lookupPath(data, expr.trim());
            if (!Array.isArray(arr)) return "";
            return arr.map(function(item) { return renderMustache(inner, item); }).join("");
        });
        s = s.replace(/\{\{\s*([^#\/}][^}]*)\s*\}\}/g, function(_, expr) {
            const v = lookupPath(data, expr.trim());
            return (typeof v === "object") ? JSON.stringify(v) : String(v);
        });
        return s;
    }

    const reqObj = {
        name: ctx.request.name || "",
        method: ctx.request.method || "GET",
        url: ctx.request.url || "",
        body: ctx.request.body || "",
        headers: Object.assign({}, ctx.request.headers || {}),
        params: Object.assign({}, ctx.request.params || {}),
        addHeader: function(k, v) { reqObj.headers[String(k)] = String(v); },
        add_header: function(k, v) { reqObj.headers[String(k)] = String(v); },
        removeHeader: function(k) {
            const lk = String(k).toLowerCase();
            for (const key of Object.keys(reqObj.headers)) {
                if (key.toLowerCase() === lk) delete reqObj.headers[key];
            }
        },
        remove_header: function(k) { reqObj.removeHeader(k); }
    };

    let respObj = null;
    if (ctx.hasResponse) {
        const hdrs = Object.assign({}, ctx.response.headers || {});
        respObj = {
            code: ctx.response.statusCode,
            status: ctx.response.reason || "",
            headers: hdrs,
            cookies: cookiesApi,
            responseTime: ctx.response.elapsedMs,
            size: ctx.response.sizeBytes,
            url: ctx.response.url || "",
            text: function() { return ctx.response.body || ""; },
            json: function() { return JSON.parse(ctx.response.body || "null"); },
            header: function(name, def) {
                const ln = String(name).toLowerCase();
                for (const k of Object.keys(hdrs)) {
                    if (k.toLowerCase() === ln) return hdrs[k];
                }
                return def === undefined ? "" : def;
            },
            to: {
                have: {
                    status: function(code) { makeExpect(respObj.code).to.equal(code); },
                    header: function(name) { makeExpect(respObj.header(name, null)).not.to.be.null; },
                    jsonSchema: function(schema) {
                        const schemaStr = (typeof schema === "string") ? schema : JSON.stringify(schema);
                        const errs = _native.validateJsonSchema(respObj.text(), schemaStr);
                        if (errs && errs.length > 0) {
                            throw new Error("JSON Schema validation failed: " + errs.join("; "));
                        }
                    }
                },
                be: {
                    get ok() { makeExpect(respObj.code >= 200 && respObj.code < 300).to.be.true; },
                    get json() { makeExpect(respObj.header("content-type").toLowerCase()).to.include("json"); }
                }
            }
        };
    }

    const logFn = function() {
        const parts = [];
        for (let i = 0; i < arguments.length; i++) {
            const a = arguments[i];
            parts.push(typeof a === 'object' ? JSON.stringify(a) : String(a));
        }
        logs.push(parts.join(" "));
    };

    globalThis.pm = {
        request: reqObj,
        response: respObj,
        environment: envScope,
        globals: globScope,
        cookies: cookiesApi,
        iterationData: iterScope,
        variables: envScope,
        visualizer: {
            set: function(template, data) {
                const payload = (data === undefined && respObj) ? (function(){ try { return respObj.json(); } catch(_) { return {}; } })() : (data || {});
                visualizerHtml = renderMustache(template, payload);
            },
            clear: function() { visualizerHtml = ""; }
        },
        info: {
            requestName: reqObj.name,
            requestId: (ctx.info && ctx.info.requestId) || "",
            eventName: (ctx.info && ctx.info.eventName) || (ctx.hasResponse ? "test" : "prerequest"),
            iteration: (ctx.info && typeof ctx.info.iteration === "number") ? ctx.info.iteration : 0,
            iterationCount: (ctx.info && typeof ctx.info.iterationCount === "number") ? ctx.info.iterationCount : 1
        },
        expect: makeExpect,
        test: function(name, fnOrBool) {
            const label = String(name);
            try {
                if (typeof fnOrBool === 'function') {
                    fnOrBool();
                    testResults.push([label, true]);
                    testDetails[label] = "passed";
                } else {
                    const ok = Boolean(fnOrBool);
                    testResults.push([label, ok]);
                    testDetails[label] = ok ? "passed" : "condition was false";
                }
            } catch (e) {
                testResults.push([label, false]);
                testDetails[label] = e && e.message ? String(e.message) : String(e);
            }
        },
        log: logFn,
        sendRequest: function(urlOrOpts, cb) {
            const opts = (typeof urlOrOpts === 'string') ? { url: urlOrOpts, method: "GET" } : Object.assign({}, urlOrOpts || {});
            if (opts.header && !opts.headers) opts.headers = opts.header;
            if (opts.body && typeof opts.body === 'object') {
                opts.body = opts.body.raw !== undefined ? String(opts.body.raw) : JSON.stringify(opts.body);
            }
            const r = _native.sendRequest(opts);
            const err = r.error ? new Error(r.error) : null;
            const res = {
                code: r.code,
                status: r.status,
                responseTime: r.responseTime,
                headers: r.headers || {},
                text: function() { return r.body || ""; },
                json: function() { return JSON.parse(r.body || "null"); }
            };
            if (typeof cb === 'function') cb(err, res);
            return res;
        }
    };
    globalThis.console = { log: logFn, info: logFn, warn: logFn, error: logFn };
    globalThis.btoa = function(s) { return _native.base64Encode(String(s)); };
    globalThis.atob = function(s) { return _native.base64Decode(String(s)); };
    globalThis.CryptoJS = {
        SHA256: function(s) { return { toString: function() { return _native.sha256(String(s)); } }; },
        SHA1: function(s) { return { toString: function() { return _native.sha1(String(s)); } }; },
        MD5: function(s) { return { toString: function() { return _native.md5(String(s)); } }; },
        HmacSHA256: function(msg, key) { return { toString: function() { return _native.hmacSha256(String(key), String(msg)); } }; }
    };
    globalThis.uuid = function() { return _native.uuid(); };

    let parsedData = null;
    if (respObj) {
        try { parsedData = respObj.json(); } catch (_e) { parsedData = null; }
    }
    globalThis.data = parsedData;
    globalThis.test = globalThis.pm.test;
    globalThis.expect = globalThis.pm.expect;

    globalThis.__collect = function() {
        return {
            tests: testResults,
            details: testDetails,
            logs: logs,
            visualizerHtml: visualizerHtml,
            environment: envScope.toObject(),
            globals: globScope.toObject(),
            cookies: cookiesApi.toObject(),
            cookiesRemoved: cookiesRemoved,
            cookiesCleared: cookiesCleared,
            request: {
                method: reqObj.method,
                url: reqObj.url,
                headers: reqObj.headers,
                params: reqObj.params,
                body: reqObj.body
            }
        };
    };
})
)JS";

ScriptResult executeScript(
    const QString& code,
    const RequestData& req,
    const ResponseData* resp,
    const QMap<QString, QString>& env,
    const QMap<QString, QString>& globals,
    double timeoutSec,
    const QMap<QString, QString>& iterationData,
    const ScriptMeta& meta) {
    ScriptResult result;
    result.environment = env;
    result.globals = globals;
    result.cookies = resp ? resp->cookies : req.cookies;
    result.reqMethod = req.method;
    result.reqUrl = req.url;
    result.reqHeaders = req.headers;
    result.reqParams = req.params;
    result.reqBody = req.body;

    if (code.trimmed().isEmpty()) return result;

    QJSEngine engine;
    engine.globalObject().setProperty(QStringLiteral("globalThis"), engine.globalObject());
    auto* helper = new ScriptCryptoHelper(meta.scriptsDir, &engine);
    engine.globalObject().setProperty(QStringLiteral("_native"), engine.newQObject(helper));

    // Build context object
    QJSValue ctx = engine.newObject();
    ctx.setProperty(QStringLiteral("environment"), mapToJs(engine, env));
    ctx.setProperty(QStringLiteral("globals"), mapToJs(engine, globals));
    ctx.setProperty(QStringLiteral("iterationData"), mapToJs(engine, iterationData));

    QMap<QString, QString> mergedCookies = req.cookies;
    if (resp) {
        for (auto it = resp->cookies.constBegin(); it != resp->cookies.constEnd(); ++it) {
            mergedCookies.insert(it.key(), it.value());
        }
    }
    ctx.setProperty(QStringLiteral("cookies"), mapToJs(engine, mergedCookies));

    QJSValue info = engine.newObject();
    info.setProperty(QStringLiteral("requestId"), req.requestId);
    info.setProperty(QStringLiteral("eventName"), resp ? QStringLiteral("test") : QStringLiteral("prerequest"));
    info.setProperty(QStringLiteral("iteration"), meta.iteration);
    info.setProperty(QStringLiteral("iterationCount"), qMax(1, meta.iterationCount));
    ctx.setProperty(QStringLiteral("info"), info);

    QJSValue jsReq = engine.newObject();
    jsReq.setProperty(QStringLiteral("name"), req.name);
    jsReq.setProperty(QStringLiteral("method"), req.method);
    jsReq.setProperty(QStringLiteral("url"), req.url);
    jsReq.setProperty(QStringLiteral("body"), req.body);
    jsReq.setProperty(QStringLiteral("headers"), mapToJs(engine, req.headers));
    jsReq.setProperty(QStringLiteral("params"), mapToJs(engine, req.params));
    ctx.setProperty(QStringLiteral("request"), jsReq);

    ctx.setProperty(QStringLiteral("hasResponse"), resp != nullptr);
    if (resp) {
        QJSValue jsResp = engine.newObject();
        jsResp.setProperty(QStringLiteral("statusCode"), resp->statusCode);
        jsResp.setProperty(QStringLiteral("reason"), resp->reason);
        jsResp.setProperty(QStringLiteral("headers"), mapToJs(engine, resp->headers));
        jsResp.setProperty(QStringLiteral("body"), resp->body);
        jsResp.setProperty(QStringLiteral("elapsedMs"), resp->elapsedMs);
        jsResp.setProperty(QStringLiteral("sizeBytes"), static_cast<double>(resp->sizeBytes));
        jsResp.setProperty(QStringLiteral("url"), resp->url);
        ctx.setProperty(QStringLiteral("response"), jsResp);
    }

    QJSValue bootstrap = engine.evaluate(QString::fromUtf8(kBootstrapJs), QStringLiteral("<bootstrap>"));
    if (bootstrap.isError()) {
        result.error = QStringLiteral("Sandbox init error: %1").arg(bootstrap.toString());
        return result;
    }
    QJSValue bootRes = bootstrap.call({ctx});
    if (bootRes.isError()) {
        result.error = QStringLiteral("Sandbox boot error: %1 (line %2)")
            .arg(bootRes.toString())
            .arg(bootRes.property(QStringLiteral("lineNumber")).toInt());
        return result;
    }

    // Timeout watchdog thread calling setInterrupted(true)
    auto done = std::make_shared<std::atomic_bool>(false);
    auto timedOut = std::make_shared<std::atomic_bool>(false);
    const int ms = std::max(500, static_cast<int>(timeoutSec * 1000.0));
    std::thread watchdog([&engine, done, timedOut, ms]() {
        const int slice = 25;
        int waited = 0;
        while (!done->load() && waited < ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(slice));
            waited += slice;
        }
        if (!done->load()) {
            timedOut->store(true);
            engine.setInterrupted(true);
        }
    });

    QJSValue evalRes = engine.evaluate(code, QStringLiteral("<script>"));
    done->store(true);
    watchdog.join();

    if (timedOut->load()) {
        result.error = QStringLiteral("Script exceeded %1s timeout and was stopped").arg(timeoutSec, 0, 'f', 1);
        result.logs.append(QStringLiteral("[timeout] ") + result.error);
    } else if (evalRes.isError()) {
        const int line = evalRes.property(QStringLiteral("lineNumber")).toInt();
        result.error = QStringLiteral("Line %1: %2").arg(line).arg(evalRes.toString());
        result.logs.append(QStringLiteral("[error] ") + result.error);
    }

    // Collect outputs even if the script threw after some tests ran
    QJSValue collected = engine.globalObject().property(QStringLiteral("__collect")).call();
    if (collected.isObject()) {
        QJSValue testsArr = collected.property(QStringLiteral("tests"));
        const int n = testsArr.property(QStringLiteral("length")).toInt();
        for (int i = 0; i < n; ++i) {
            QJSValue pair = testsArr.property(i);
            result.tests.append({pair.property(0).toString(), pair.property(1).toBool()});
        }
        result.details = jsToStringMap(collected.property(QStringLiteral("details")));
        QJSValue logsArr = collected.property(QStringLiteral("logs"));
        const int ln = logsArr.property(QStringLiteral("length")).toInt();
        for (int i = 0; i < ln; ++i) {
        result.logs.append(logsArr.property(i).toString());
        }
        result.visualizerHtml = collected.property(QStringLiteral("visualizerHtml")).toString();
        result.environment = jsToStringMap(collected.property(QStringLiteral("environment")));
        result.globals = jsToStringMap(collected.property(QStringLiteral("globals")));
        result.cookies = jsToStringMap(collected.property(QStringLiteral("cookies")));
        result.cookiesCleared = collected.property(QStringLiteral("cookiesCleared")).toBool();
        QJSValue remArr = collected.property(QStringLiteral("cookiesRemoved"));
        const int rn = remArr.property(QStringLiteral("length")).toInt();
        for (int i = 0; i < rn; ++i) result.cookiesRemoved.append(remArr.property(i).toString());

        QJSValue outReq = collected.property(QStringLiteral("request"));
        if (outReq.isObject()) {
            result.reqMethod = outReq.property(QStringLiteral("method")).toString().toUpper();
            result.reqUrl = outReq.property(QStringLiteral("url")).toString();
            result.reqHeaders = jsToStringMap(outReq.property(QStringLiteral("headers")));
            result.reqParams = jsToStringMap(outReq.property(QStringLiteral("params")));
            result.reqBody = outReq.property(QStringLiteral("body")).toString();
        }
    }

    return result;
}

} // namespace

ScriptResult runPreRequestScript(
    const QString& code,
    const RequestData& req,
    const QMap<QString, QString>& env,
    const QMap<QString, QString>& globals,
    double timeoutSec,
    const QMap<QString, QString>& iterationData,
    const ScriptMeta& meta) {
    return executeScript(code, req, nullptr, env, globals, timeoutSec, iterationData, meta);
}

ScriptResult runTestScript(
    const QString& code,
    const RequestData& req,
    const ResponseData& resp,
    const QMap<QString, QString>& env,
    const QMap<QString, QString>& globals,
    double timeoutSec,
    const QMap<QString, QString>& iterationData,
    const ScriptMeta& meta) {
    return executeScript(code, req, &resp, env, globals, timeoutSec, iterationData, meta);
}

QString preRequestExample() {
    return QStringLiteral(
R"JS(// Pre-request script (JavaScript sandbox)
// Available: pm.request, pm.environment, pm.globals, console.log, CryptoJS, btoa, atob, uuid()

// Add a timestamp header
pm.request.addHeader("X-Timestamp", String(Math.floor(Date.now() / 1000)));
pm.request.addHeader("X-Request-Id", uuid());

// Sign the request body with HMAC-SHA256
// const secret = pm.environment.get("api_secret");
// const sig = CryptoJS.HmacSHA256(pm.request.body, secret).toString();
// pm.request.addHeader("X-Signature", sig);
)JS");
}

QString testExample() {
    return QStringLiteral(
R"JS(// Post-response tests (JavaScript pm.* sandbox)
// Available: pm.response, pm.test(), pm.expect(), data (parsed JSON), console.log()

pm.test("Status is 200", function () {
    pm.response.to.have.status(200);
});

pm.test("Response time < 1000 ms", function () {
    pm.expect(pm.response.responseTime).to.be.below(1000);
});

pm.test("Content-Type is JSON", function () {
    pm.response.to.be.json;
});

// Chain a token into the active environment for the next request:
// if (data && data.access_token) {
//     pm.environment.set("token", data.access_token);
//     console.log("Saved token");
// }
)JS");
}

QList<QPair<QString, QString>> preRequestSnippets() {
    return {
        {QStringLiteral("Add timestamp header"), QStringLiteral("pm.request.addHeader(\"X-Timestamp\", String(Math.floor(Date.now() / 1000)));\n")},
        {QStringLiteral("Add UUID request ID"), QStringLiteral("pm.request.addHeader(\"X-Request-Id\", uuid());\n")},
        {QStringLiteral("HMAC-SHA256 signature"), QStringLiteral("const secret = pm.environment.get(\"api_secret\");\nconst sig = CryptoJS.HmacSHA256(pm.request.body, secret).toString();\npm.request.addHeader(\"X-Signature\", sig);\n")},
        {QStringLiteral("Set env variable"), QStringLiteral("pm.environment.set(\"nonce\", uuid());\n")},
    };
}

QList<QPair<QString, QString>> testSnippets() {
    return {
        {QStringLiteral("Status is 200"), QStringLiteral("pm.test(\"Status is 200\", () => pm.response.to.have.status(200));\n")},
        {QStringLiteral("Status is 2xx"), QStringLiteral("pm.test(\"Status is OK\", () => pm.response.to.be.ok);\n")},
        {QStringLiteral("Response time < 500ms"), QStringLiteral("pm.test(\"Fast response\", () => pm.expect(pm.response.responseTime).to.be.below(500));\n")},
        {QStringLiteral("Response is JSON"), QStringLiteral("pm.test(\"Is JSON\", () => pm.response.to.be.json);\n")},
        {QStringLiteral("Save token to env"), QStringLiteral("if (data && data.token) {\n    pm.environment.set(\"token\", data.token);\n    console.log(\"Saved token\");\n}\n")},
        {QStringLiteral("Has JSON key"), QStringLiteral("pm.test(\"Has id\", () => pm.expect(data).to.have.property(\"id\"));\n")},
    };
}

} // namespace core

#include "scripts.moc"
