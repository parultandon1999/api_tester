#include "core/codegen.hpp"

#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace core {

namespace {

QMap<QString, QString> effectiveHeaders(const RequestData& req) {
    QMap<QString, QString> h;
    for (auto it = req.headers.constBegin(); it != req.headers.constEnd(); ++it) {
        if (!it.key().trimmed().isEmpty()) h.insert(it.key(), it.value());
    }
    if (req.authType == QLatin1String("bearer") && !req.authToken.isEmpty()) {
        h.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer ") + req.authToken);
    } else if (req.authType == QLatin1String("api-key") && req.authKeyIn == QLatin1String("header") && !req.authKeyName.isEmpty()) {
        h.insert(req.authKeyName, req.authKeyValue);
    }
    bool hasCt = false;
    for (auto it = h.constBegin(); it != h.constEnd(); ++it) {
        if (it.key().compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) hasCt = true;
    }
    if ((req.bodyType == QLatin1String("json") || req.bodyType == QLatin1String("graphql")) && !hasCt) {
        h.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
    }
    return h;
}

QMap<QString, QString> effectiveParams(const RequestData& req) {
    QMap<QString, QString> p = req.params;
    if (req.authType == QLatin1String("api-key") && req.authKeyIn == QLatin1String("query") && !req.authKeyName.isEmpty()) {
        p.insert(req.authKeyName, req.authKeyValue);
    }
    return p;
}

QString fullUrl(const RequestData& req) {
    const auto params = effectiveParams(req);
    if (params.isEmpty()) return req.url;
    QUrl u(req.url);
    QUrlQuery q(u);
    for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
        q.removeAllQueryItems(it.key());
        q.addQueryItem(it.key(), it.value());
    }
    u.setQuery(q);
    return u.toString(QUrl::FullyEncoded);
}

QString bodyText(const RequestData& req) {
    if (req.bodyType == QLatin1String("graphql")) {
        OrderedJson payload{{"query", (req.graphqlQuery.isEmpty() ? req.body : req.graphqlQuery).toStdString()}};
        if (!req.graphqlVariables.trimmed().isEmpty()) {
            try {
                payload["variables"] = OrderedJson::parse(req.graphqlVariables.toStdString());
            } catch (...) {}
        }
        return QString::fromStdString(payload.dump(2));
    }
    if (req.bodyType == QLatin1String("x-www-form-urlencoded")) {
        QUrlQuery q;
        for (const auto& f : req.formFields) {
            if (f.enabled && !f.key.isEmpty()) q.addQueryItem(f.key, f.value);
        }
        if (!q.isEmpty()) return q.toString(QUrl::FullyEncoded);
    }
    if (req.bodyType == QLatin1String("form-data")) {
        OrderedJson obj = OrderedJson::object();
        for (const auto& f : req.formFields) {
            if (f.enabled && !f.key.isEmpty()) obj[f.key.toStdString()] = f.value.toStdString();
        }
        if (!obj.empty()) return QString::fromStdString(obj.dump(2));
    }
    if (req.bodyType == QLatin1String("none")) return {};
    return req.body;
}

QString sq(const QString& s) {
    QString out = s;
    out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}

QString jQuote(const QString& s) {
    return QString::fromStdString(OrderedJson(s.toStdString()).dump());
}

QString escDouble(const QString& s) {
    QString out = s;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    out.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    out.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    out.replace(QLatin1Char('\r'), QString());
    return out;
}

QString genHttpie(const RequestData& req) {
    QStringList parts = {QStringLiteral("http")};
    if (!req.verifySsl) parts << QStringLiteral("--verify=no");
    if (req.followRedirects) parts << QStringLiteral("--follow");
    parts << req.method.toUpper() << sq(fullUrl(req));
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        parts << sq(it.key() + QLatin1Char(':') + it.value());
    }
    if (req.authType == QLatin1String("basic")) {
        parts << QStringLiteral("-a") << sq(req.authUsername + QLatin1Char(':') + req.authPassword);
    }
    const QString body = bodyText(req);
    if (!body.trimmed().isEmpty()) {
        return parts.join(QLatin1Char(' ')) + QStringLiteral(" <<< ") + sq(body);
    }
    return parts.join(QLatin1Char(' '));
}

QString genPythonRequests(const RequestData& req) {
    QStringList L = {QStringLiteral("import requests"), QString()};
    L << QStringLiteral("url = ") + jQuote(req.url);
    OrderedJson hObj = OrderedJson::object();
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) hObj[it.key().toStdString()] = it.value().toStdString();
    L << QStringLiteral("headers = ") + QString::fromStdString(hObj.dump(4));

    OrderedJson pObj = OrderedJson::object();
    const auto prms = effectiveParams(req);
    for (auto it = prms.constBegin(); it != prms.constEnd(); ++it) pObj[it.key().toStdString()] = it.value().toStdString();
    L << QStringLiteral("params = ") + QString::fromStdString(pObj.dump(4));

    QString bodyArg;
    const QString body = bodyText(req);
    if ((req.bodyType == QLatin1String("json") || req.bodyType == QLatin1String("graphql")) && !body.trimmed().isEmpty()) {
        try {
            auto parsed = OrderedJson::parse(body.toStdString());
            L << QStringLiteral("payload = ") + QString::fromStdString(parsed.dump(4));
            bodyArg = QStringLiteral(", json=payload");
        } catch (...) {
            L << QStringLiteral("payload = ") + jQuote(body);
            bodyArg = QStringLiteral(", data=payload");
        }
    } else if (!body.trimmed().isEmpty()) {
        L << QStringLiteral("data = ") + jQuote(body);
        bodyArg = QStringLiteral(", data=data");
    }

    QString extra;
    if (req.authType == QLatin1String("basic")) {
        extra += QStringLiteral(", auth=(%1, %2)").arg(jQuote(req.authUsername), jQuote(req.authPassword));
    } else if (req.authType == QLatin1String("digest")) {
        L.insert(1, QStringLiteral("from requests.auth import HTTPDigestAuth"));
        extra += QStringLiteral(", auth=HTTPDigestAuth(%1, %2)").arg(jQuote(req.authUsername), jQuote(req.authPassword));
    }
    if (!req.verifySsl) extra += QStringLiteral(", verify=False");
    if (!req.followRedirects) extra += QStringLiteral(", allow_redirects=False");
    if (!req.proxy.isEmpty()) {
        L << QStringLiteral("proxies = {'http': %1, 'https': %1}").arg(jQuote(req.proxy));
        extra += QStringLiteral(", proxies=proxies");
    }
    L << QString();
    L << QStringLiteral("response = requests.request(%1, url, headers=headers, params=params%2, timeout=%3%4)")
             .arg(jQuote(req.method.toUpper()), bodyArg, QString::number(req.timeout), extra);
    L << QString();
    L << QStringLiteral("print(response.status_code)");
    L << QStringLiteral("print(response.text)");
    return L.join(QLatin1Char('\n'));
}

QString genPythonHttpx(const RequestData& req) {
    QStringList L = {QStringLiteral("import httpx"), QString()};
    L << QStringLiteral("url = ") + jQuote(req.url);
    OrderedJson hObj = OrderedJson::object();
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) hObj[it.key().toStdString()] = it.value().toStdString();
    L << QStringLiteral("headers = ") + QString::fromStdString(hObj.dump(4));
    OrderedJson pObj = OrderedJson::object();
    const auto prms = effectiveParams(req);
    for (auto it = prms.constBegin(); it != prms.constEnd(); ++it) pObj[it.key().toStdString()] = it.value().toStdString();
    L << QStringLiteral("params = ") + QString::fromStdString(pObj.dump(4));
    QString bodyArg;
    const QString body = bodyText(req);
    if (!body.trimmed().isEmpty()) {
        if (req.bodyType == QLatin1String("json") || req.bodyType == QLatin1String("graphql")) {
            L << QStringLiteral("payload = ") + body;
            bodyArg = QStringLiteral(", json=payload");
        } else {
            L << QStringLiteral("payload = ") + jQuote(body);
            bodyArg = QStringLiteral(", content=payload");
        }
    }
    QString clientArgs = QStringLiteral("http2=%1, timeout=%2, verify=%3, follow_redirects=%4")
        .arg(req.http2 ? QStringLiteral("True") : QStringLiteral("False"),
             QString::number(req.timeout),
             req.verifySsl ? QStringLiteral("True") : QStringLiteral("False"),
             req.followRedirects ? QStringLiteral("True") : QStringLiteral("False"));
    if (!req.proxy.isEmpty()) clientArgs += QStringLiteral(", proxy=") + jQuote(req.proxy);
    L << QString();
    L << QStringLiteral("with httpx.Client(%1) as client:").arg(clientArgs);
    L << QStringLiteral("    r = client.request(%1, url, headers=headers, params=params%2)").arg(jQuote(req.method.toUpper()), bodyArg);
    L << QStringLiteral("    print(r.status_code)");
    L << QStringLiteral("    print(r.text)");
    return L.join(QLatin1Char('\n'));
}

QString genJsFetch(const RequestData& req) {
    auto hdrs = effectiveHeaders(req);
    if (req.authType == QLatin1String("basic")) hdrs.insert(QStringLiteral("Authorization"), QStringLiteral("Basic <base64 user:pass>"));
    OrderedJson hObj = OrderedJson::object();
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) hObj[it.key().toStdString()] = it.value().toStdString();
    QStringList L = {
        QStringLiteral("const url = ") + jQuote(fullUrl(req)) + QLatin1Char(';'),
        QString(),
        QStringLiteral("const options = {"),
        QStringLiteral("  method: ") + jQuote(req.method.toUpper()) + QLatin1Char(','),
        QStringLiteral("  headers: ") + QString::fromStdString(hObj.dump(2)).replace(QLatin1Char('\n'), QStringLiteral("\n  ")) + QLatin1Char(','),
    };
    const QString body = bodyText(req);
    if (!body.trimmed().isEmpty()) {
        if (req.bodyType == QLatin1String("json") || req.bodyType == QLatin1String("graphql")) {
            L << QStringLiteral("  body: JSON.stringify(") + body + QStringLiteral("),");
        } else {
            L << QStringLiteral("  body: ") + jQuote(body) + QLatin1Char(',');
        }
    }
    if (!req.followRedirects) L << QStringLiteral("  redirect: \"manual\",");
    L << QStringLiteral("};");
    L << QString();
    L << QStringLiteral("const res = await fetch(url, options);");
    L << QStringLiteral("console.log(res.status);");
    L << QStringLiteral("console.log(await res.text());");
    return L.join(QLatin1Char('\n'));
}

QString genJsAxios(const RequestData& req) {
    OrderedJson hObj = OrderedJson::object();
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) hObj[it.key().toStdString()] = it.value().toStdString();
    OrderedJson pObj = OrderedJson::object();
    const auto prms = effectiveParams(req);
    for (auto it = prms.constBegin(); it != prms.constEnd(); ++it) pObj[it.key().toStdString()] = it.value().toStdString();
    QStringList L = {QStringLiteral("import axios from 'axios';"), QString()};
    const QString body = bodyText(req);
    L << QStringLiteral("const config = {");
    L << QStringLiteral("  method: ") + jQuote(req.method.toLower()) + QLatin1Char(',');
    L << QStringLiteral("  url: ") + jQuote(req.url) + QLatin1Char(',');
    L << QStringLiteral("  headers: ") + QString::fromStdString(hObj.dump()) + QLatin1Char(',');
    L << QStringLiteral("  params: ") + QString::fromStdString(pObj.dump()) + QLatin1Char(',');
    L << QStringLiteral("  timeout: %1,").arg(static_cast<int>(req.timeout * 1000));
    if (!body.trimmed().isEmpty()) {
        L << QStringLiteral("  data: ") + ((req.bodyType == QLatin1String("json") || req.bodyType == QLatin1String("graphql")) ? body : jQuote(body)) + QLatin1Char(',');
    }
    if (req.authType == QLatin1String("basic")) {
        L << QStringLiteral("  auth: { username: %1, password: %2 },").arg(jQuote(req.authUsername), jQuote(req.authPassword));
    }
    L << QStringLiteral("};");
    L << QString();
    L << QStringLiteral("const res = await axios(config);");
    L << QStringLiteral("console.log(res.status, res.data);");
    return L.join(QLatin1Char('\n'));
}

QString genGo(const RequestData& req) {
    const QString body = bodyText(req);
    QStringList L = {
        QStringLiteral("package main"), QString(),
        QStringLiteral("import ("),
        QStringLiteral("\t\"fmt\""),
        QStringLiteral("\t\"io\""),
        QStringLiteral("\t\"net/http\""),
    };
    if (!body.isEmpty()) L << QStringLiteral("\t\"strings\"");
    L << QStringLiteral("\t\"time\"");
    L << QStringLiteral(")");
    L << QString();
    L << QStringLiteral("func main() {");
    if (!body.isEmpty()) {
        L << QStringLiteral("\tpayload := strings.NewReader(`%1`)").arg(body);
        L << QStringLiteral("\treq, err := http.NewRequest(\"%1\", \"%2\", payload)").arg(req.method.toUpper(), escDouble(fullUrl(req)));
    } else {
        L << QStringLiteral("\treq, err := http.NewRequest(\"%1\", \"%2\", nil)").arg(req.method.toUpper(), escDouble(fullUrl(req)));
    }
    L << QStringLiteral("\tif err != nil { panic(err) }");
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        L << QStringLiteral("\treq.Header.Set(\"%1\", \"%2\")").arg(escDouble(it.key()), escDouble(it.value()));
    }
    if (req.authType == QLatin1String("basic")) {
        L << QStringLiteral("\treq.SetBasicAuth(\"%1\", \"%2\")").arg(escDouble(req.authUsername), escDouble(req.authPassword));
    } else if (req.authType == QLatin1String("digest")) {
        L << QStringLiteral("\t// Digest auth: use github.com/icholy/digest or similar transport for %1").arg(escDouble(req.authUsername));
    } else if (req.authType == QLatin1String("ntlm")) {
        L << QStringLiteral("\t// NTLM auth: use github.com/Azure/go-ntlmssp transport for %1").arg(escDouble(req.authUsername));
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        L << QStringLiteral("\t// AWS SigV4: sign request for region=%1 service=%2 with aws-sdk-go-v2/aws/signer/v4").arg(escDouble(req.awsRegion), escDouble(req.awsService));
    }
    L << QStringLiteral("\tclient := &http.Client{Timeout: %1 * time.Second}").arg(static_cast<int>(req.timeout));
    L << QStringLiteral("\tres, err := client.Do(req)");
    L << QStringLiteral("\tif err != nil { panic(err) }");
    L << QStringLiteral("\tdefer res.Body.Close()");
    L << QStringLiteral("\tbody, _ := io.ReadAll(res.Body)");
    L << QStringLiteral("\tfmt.Println(res.StatusCode)");
    L << QStringLiteral("\tfmt.Println(string(body))");
    L << QStringLiteral("}");
    return L.join(QLatin1Char('\n'));
}

QString genJava(const RequestData& req) {
    const QString body = bodyText(req);
    QStringList L = {
        QStringLiteral("import java.net.URI;"),
        QStringLiteral("import java.net.http.*;"),
        QStringLiteral("import java.time.Duration;"), QString(),
        QStringLiteral("HttpClient client = HttpClient.newBuilder()"),
        QStringLiteral("    .connectTimeout(Duration.ofSeconds(%1))").arg(static_cast<int>(req.timeout)),
        QStringLiteral("    .followRedirects(HttpClient.Redirect.%1)").arg(req.followRedirects ? QStringLiteral("NORMAL") : QStringLiteral("NEVER")),
        QStringLiteral("    .build();"), QString(),
        QStringLiteral("HttpRequest request = HttpRequest.newBuilder()"),
        QStringLiteral("    .uri(URI.create(\"%1\"))").arg(escDouble(fullUrl(req))),
    };
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        L << QStringLiteral("    .header(\"%1\", \"%2\")").arg(escDouble(it.key()), escDouble(it.value()));
    }
    if (req.authType == QLatin1String("basic")) {
        L << QStringLiteral("    .header(\"Authorization\", \"Basic \" + java.util.Base64.getEncoder().encodeToString(\"%1:%2\".getBytes()))").arg(escDouble(req.authUsername), escDouble(req.authPassword));
    } else if (req.authType == QLatin1String("digest")) {
        L << QStringLiteral("    // Digest auth: handle WWW-Authenticate challenge for %1 (e.g. Apache HttpClient5)").arg(escDouble(req.authUsername));
    } else if (req.authType == QLatin1String("ntlm")) {
        L << QStringLiteral("    // NTLM auth: use Apache HttpClient5 NTCredentials for %1").arg(escDouble(req.authUsername));
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        L << QStringLiteral("    // AWS SigV4: sign with software.amazon.awssdk.auth.signer.Aws4Signer (region=%1 service=%2)").arg(escDouble(req.awsRegion), escDouble(req.awsService));
    }
    if (!body.isEmpty()) {
        L << QStringLiteral("    .method(\"%1\", HttpRequest.BodyPublishers.ofString(\"%2\"))").arg(req.method.toUpper(), escDouble(body));
    } else {
        L << QStringLiteral("    .method(\"%1\", HttpRequest.BodyPublishers.noBody())").arg(req.method.toUpper());
    }
    L << QStringLiteral("    .build();");
    L << QString();
    L << QStringLiteral("HttpResponse<String> response = client.send(request, HttpResponse.BodyHandlers.ofString());");
    L << QStringLiteral("System.out.println(response.statusCode());");
    L << QStringLiteral("System.out.println(response.body());");
    return L.join(QLatin1Char('\n'));
}

QString genCSharp(const RequestData& req) {
    const QString body = bodyText(req);
    QStringList L = {
        QStringLiteral("using System;"),
        QStringLiteral("using System.Net.Http;"),
        QStringLiteral("using System.Text;"), QString(),
        QStringLiteral("var handler = new HttpClientHandler();"),
    };
    if (!req.verifySsl) L << QStringLiteral("handler.ServerCertificateCustomValidationCallback = (m, c, ch, e) => true;");
    if (!req.followRedirects) L << QStringLiteral("handler.AllowAutoRedirect = false;");
    if (req.authType == QLatin1String("basic") || req.authType == QLatin1String("digest") || req.authType == QLatin1String("ntlm")) {
        L << QStringLiteral("handler.Credentials = new System.Net.NetworkCredential(\"%1\", \"%2\"); // %3").arg(escDouble(req.authUsername), escDouble(req.authPassword), req.authType.toUpper());
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        L << QStringLiteral("// AWS SigV4: sign request with AWSSDK.Core (region=%1 service=%2)").arg(escDouble(req.awsRegion), escDouble(req.awsService));
    }
    L << QStringLiteral("using var client = new HttpClient(handler);");
    L << QStringLiteral("client.Timeout = TimeSpan.FromSeconds(%1);").arg(static_cast<int>(req.timeout));
    L << QStringLiteral("var request = new HttpRequestMessage(new HttpMethod(\"%1\"), \"%2\");").arg(req.method.toUpper(), escDouble(fullUrl(req)));
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        if (it.key().compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) continue;
        L << QStringLiteral("request.Headers.TryAddWithoutValidation(\"%1\", \"%2\");").arg(escDouble(it.key()), escDouble(it.value()));
    }
    if (!body.isEmpty()) {
        const QString ct = hdrs.value(QStringLiteral("Content-Type"), QStringLiteral("text/plain")).section(QLatin1Char(';'), 0, 0);
        L << QStringLiteral("request.Content = new StringContent(\"%1\", Encoding.UTF8, \"%2\");").arg(escDouble(body), ct);
    }
    L << QStringLiteral("var response = await client.SendAsync(request);");
    L << QStringLiteral("Console.WriteLine((int)response.StatusCode);");
    L << QStringLiteral("Console.WriteLine(await response.Content.ReadAsStringAsync());");
    return L.join(QLatin1Char('\n'));
}

QString genCppCurl(const RequestData& req) {
    const QString body = bodyText(req);
    QStringList L = {
        QStringLiteral("#include <curl/curl.h>"),
        QStringLiteral("#include <iostream>"),
        QStringLiteral("#include <string>"), QString(),
        QStringLiteral("static size_t write_cb(char* p, size_t s, size_t n, std::string* out) { out->append(p, s*n); return s*n; }"), QString(),
        QStringLiteral("int main() {"),
        QStringLiteral("    CURL* curl = curl_easy_init();"),
        QStringLiteral("    std::string response;"),
        QStringLiteral("    curl_easy_setopt(curl, CURLOPT_URL, \"%1\");").arg(escDouble(fullUrl(req))),
        QStringLiteral("    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, \"%1\");").arg(req.method.toUpper()),
        QStringLiteral("    curl_easy_setopt(curl, CURLOPT_TIMEOUT, %1L);").arg(static_cast<int>(req.timeout)),
        QStringLiteral("    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, %1L);").arg(req.followRedirects ? 1 : 0),
    };
    if (!req.verifySsl) L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);");
    const auto hdrs = effectiveHeaders(req);
    if (!hdrs.isEmpty()) {
        L << QStringLiteral("    struct curl_slist* headers = nullptr;");
        for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
            L << QStringLiteral("    headers = curl_slist_append(headers, \"%1: %2\");").arg(escDouble(it.key()), escDouble(it.value()));
        }
        L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);");
    }
    if (req.authType == QLatin1String("basic") || req.authType == QLatin1String("digest") || req.authType == QLatin1String("ntlm")) {
        L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_HTTPAUTH, %1);").arg(
            req.authType == QLatin1String("digest") ? QStringLiteral("CURLAUTH_DIGEST") :
            (req.authType == QLatin1String("ntlm") ? QStringLiteral("CURLAUTH_NTLM") : QStringLiteral("CURLAUTH_BASIC")));
        L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_USERPWD, \"%1:%2\");").arg(escDouble(req.authUsername), escDouble(req.authPassword));
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_AWS_SIGV4, \"aws:amz:%1:%2\");").arg(escDouble(req.awsRegion), escDouble(req.awsService));
        L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_USERPWD, \"%1:%2\");").arg(escDouble(req.awsAccessKey), escDouble(req.awsSecretKey));
    }
    if (!body.isEmpty()) {
        L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, \"%1\");").arg(escDouble(body));
    }
    L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);");
    L << QStringLiteral("    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);");
    L << QStringLiteral("    curl_easy_perform(curl);");
    L << QStringLiteral("    std::cout << response << std::endl;");
    if (!hdrs.isEmpty()) L << QStringLiteral("    curl_slist_free_all(headers);");
    L << QStringLiteral("    curl_easy_cleanup(curl);");
    L << QStringLiteral("}");
    return L.join(QLatin1Char('\n'));
}

QString genPhp(const RequestData& req) {
    QStringList L = {QStringLiteral("<?php"), QStringLiteral("$ch = curl_init();"), QStringLiteral("curl_setopt_array($ch, [")};
    L << QStringLiteral("    CURLOPT_URL => ") + jQuote(fullUrl(req)) + QLatin1Char(',');
    L << QStringLiteral("    CURLOPT_RETURNTRANSFER => true,");
    L << QStringLiteral("    CURLOPT_CUSTOMREQUEST => ") + jQuote(req.method.toUpper()) + QLatin1Char(',');
    L << QStringLiteral("    CURLOPT_TIMEOUT => %1,").arg(static_cast<int>(req.timeout));
    L << QStringLiteral("    CURLOPT_FOLLOWLOCATION => %1,").arg(req.followRedirects ? QStringLiteral("true") : QStringLiteral("false"));
    if (!req.verifySsl) L << QStringLiteral("    CURLOPT_SSL_VERIFYPEER => false,");
    const auto hdrs = effectiveHeaders(req);
    if (!hdrs.isEmpty()) {
        OrderedJson arr = OrderedJson::array();
        for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) arr.push_back((it.key() + QStringLiteral(": ") + it.value()).toStdString());
        L << QStringLiteral("    CURLOPT_HTTPHEADER => ") + QString::fromStdString(arr.dump()) + QLatin1Char(',');
    }
    const QString body = bodyText(req);
    if (!body.trimmed().isEmpty()) L << QStringLiteral("    CURLOPT_POSTFIELDS => ") + jQuote(body) + QLatin1Char(',');
    L << QStringLiteral("]);");
    L << QStringLiteral("$response = curl_exec($ch);");
    L << QStringLiteral("echo curl_getinfo($ch, CURLINFO_HTTP_CODE) . PHP_EOL . $response;");
    L << QStringLiteral("curl_close($ch);");
    return L.join(QLatin1Char('\n'));
}

QString genRuby(const RequestData& req) {
    QString m = req.method.toLower();
    if (!m.isEmpty()) m[0] = m[0].toUpper();
    QStringList L = {
        QStringLiteral("require 'net/http'"),
        QStringLiteral("require 'uri'"), QString(),
        QStringLiteral("uri = URI(") + jQuote(fullUrl(req)) + QLatin1Char(')'),
        QStringLiteral("http = Net::HTTP.new(uri.host, uri.port)"),
        QStringLiteral("http.use_ssl = uri.scheme == 'https'"),
    };
    if (!req.verifySsl) L << QStringLiteral("http.verify_mode = OpenSSL::SSL::VERIFY_NONE");
    L << QStringLiteral("http.read_timeout = %1").arg(static_cast<int>(req.timeout));
    L << QStringLiteral("request = Net::HTTP::%1.new(uri)").arg(m);
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        L << QStringLiteral("request[%1] = %2").arg(jQuote(it.key()), jQuote(it.value()));
    }
    const QString body = bodyText(req);
    if (!body.trimmed().isEmpty()) L << QStringLiteral("request.body = ") + jQuote(body);
    L << QStringLiteral("response = http.request(request)");
    L << QStringLiteral("puts response.code");
    L << QStringLiteral("puts response.body");
    return L.join(QLatin1Char('\n'));
}

QString genRust(const RequestData& req) {
    const QString body = bodyText(req);
    QStringList L = {
        QStringLiteral("// Cargo.toml: reqwest = { version = \"0.12\", features = [\"blocking\"] }"),
        QStringLiteral("use std::time::Duration;"), QString(),
        QStringLiteral("fn main() -> Result<(), Box<dyn std::error::Error>> {"),
        QStringLiteral("    let client = reqwest::blocking::Client::builder()"),
        QStringLiteral("        .timeout(Duration::from_secs(%1))").arg(static_cast<int>(req.timeout)),
    };
    if (!req.verifySsl) L << QStringLiteral("        .danger_accept_invalid_certs(true)");
    L << QStringLiteral("        .build()?;");
    L << QStringLiteral("    let mut req = client.request(reqwest::Method::from_bytes(b\"%1\")?, \"%2\");").arg(req.method.toUpper(), escDouble(fullUrl(req)));
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        L << QStringLiteral("    req = req.header(\"%1\", \"%2\");").arg(escDouble(it.key()), escDouble(it.value()));
    }
    if (!body.trimmed().isEmpty()) L << QStringLiteral("    req = req.body(r#\"%1\"#);").arg(body);
    L << QStringLiteral("    let res = req.send()?;");
    L << QStringLiteral("    println!(\"{}\", res.status());");
    L << QStringLiteral("    println!(\"{}\", res.text()?);");
    L << QStringLiteral("    Ok(())");
    L << QStringLiteral("}");
    return L.join(QLatin1Char('\n'));
}

QString genPowerShell(const RequestData& req) {
    QStringList L = {QStringLiteral("$headers = @{")};
    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        L << QStringLiteral("    \"%1\" = \"%2\"").arg(escDouble(it.key()), escDouble(it.value()));
    }
    L << QStringLiteral("}");
    QStringList args = {
        QStringLiteral("-Uri \"%1\"").arg(escDouble(fullUrl(req))),
        QStringLiteral("-Method %1").arg(req.method.toUpper()),
        QStringLiteral("-Headers $headers"),
        QStringLiteral("-TimeoutSec %1").arg(static_cast<int>(req.timeout)),
    };
    const QString body = bodyText(req);
    if (!body.trimmed().isEmpty()) {
        L << QStringLiteral("$body = @'\n%1\n'@").arg(body);
        args << QStringLiteral("-Body $body");
    }
    if (!req.verifySsl) args << QStringLiteral("-SkipCertificateCheck");
    if (!req.followRedirects) args << QStringLiteral("-MaximumRedirection 0");
    if (req.authType == QLatin1String("basic") || req.authType == QLatin1String("digest") || req.authType == QLatin1String("ntlm")) {
        L << QStringLiteral("$cred = [PSCredential]::new(\"%1\", (ConvertTo-SecureString \"%2\" -AsPlainText -Force))").arg(escDouble(req.authUsername), escDouble(req.authPassword));
        args << QStringLiteral("-Credential $cred");
        if (req.authType == QLatin1String("basic")) args << QStringLiteral("-Authentication Basic");
        else if (req.authType == QLatin1String("digest")) L << QStringLiteral("# Note: PowerShell 7+ may require a custom handler for Digest auth");
        else if (req.authType == QLatin1String("ntlm")) L << QStringLiteral("# Note: Use -UseDefaultCredentials for integrated Windows NTLM");
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        L << QStringLiteral("# AWS SigV4: sign headers for region=%1 service=%2").arg(escDouble(req.awsRegion), escDouble(req.awsService));
    }
    L << QString();
    L << QStringLiteral("$response = Invoke-WebRequest ") + args.join(QStringLiteral(" `\n    "));
    L << QStringLiteral("$response.StatusCode");
    L << QStringLiteral("$response.Content");
    return L.join(QLatin1Char('\n'));
}

// Tokenizer for cURL parsing (handles POSIX single/double quotes, $'...', escapes)
QStringList shellSplit(const QString& input) {
    QStringList tokens;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool tokenStarted = false;

    for (int i = 0; i < input.size(); ++i) {
        const QChar ch = input[i];
        if (inSingle) {
            if (ch == QLatin1Char('\'')) {
                inSingle = false;
            } else {
                current.append(ch);
            }
        } else if (inDouble) {
            if (ch == QLatin1Char('\\') && i + 1 < input.size()) {
                current.append(input[++i]);
            } else if (ch == QLatin1Char('"')) {
                inDouble = false;
            } else {
                current.append(ch);
            }
        } else {
            if (ch.isSpace()) {
                if (tokenStarted) {
                    tokens.append(current);
                    current.clear();
                    tokenStarted = false;
                }
            } else if (ch == QLatin1Char('\'')) {
                inSingle = true;
                tokenStarted = true;
            } else if (ch == QLatin1Char('"')) {
                inDouble = true;
                tokenStarted = true;
            } else if (ch == QLatin1Char('\\') && i + 1 < input.size()) {
                current.append(input[++i]);
                tokenStarted = true;
            } else {
                current.append(ch);
                tokenStarted = true;
            }
        }
    }
    if (tokenStarted) tokens.append(current);
    return tokens;
}

} // namespace

QStringList codegenLanguages() {
    return {
        QStringLiteral("cURL"),
        QStringLiteral("C++ (libcurl)"),
        QStringLiteral("HTTPie"),
        QStringLiteral("Python (requests)"),
        QStringLiteral("Python (httpx)"),
        QStringLiteral("JavaScript (fetch)"),
        QStringLiteral("JavaScript (axios)"),
        QStringLiteral("Go (net/http)"),
        QStringLiteral("Java (HttpClient)"),
        QStringLiteral("C# (HttpClient)"),
        QStringLiteral("PHP (cURL)"),
        QStringLiteral("Ruby (net/http)"),
        QStringLiteral("Rust (reqwest)"),
        QStringLiteral("PowerShell"),
    };
}

QString generateCurl(const RequestData& req) {
    QStringList lines;
    QStringList head = {QStringLiteral("curl"), QStringLiteral("-X"), req.method.toUpper()};
    if (!req.verifySsl) head << QStringLiteral("-k");
    if (req.followRedirects) head << QStringLiteral("-L");
    head << QStringLiteral("--max-time") << QString::number(static_cast<int>(req.timeout));
    head << sq(fullUrl(req));
    lines << head.join(QLatin1Char(' '));

    const auto hdrs = effectiveHeaders(req);
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        lines << QStringLiteral("-H ") + sq(it.key() + QStringLiteral(": ") + it.value());
    }
    if (req.authType == QLatin1String("basic")) {
        lines << QStringLiteral("-u ") + sq(req.authUsername + QLatin1Char(':') + req.authPassword);
    } else if (req.authType == QLatin1String("digest")) {
        lines << QStringLiteral("--digest -u ") + sq(req.authUsername + QLatin1Char(':') + req.authPassword);
    } else if (req.authType == QLatin1String("ntlm")) {
        lines << QStringLiteral("--ntlm -u ") + sq(req.authUsername + QLatin1Char(':') + req.authPassword);
    } else if (req.authType == QLatin1String("aws-sigv4")) {
        lines << QStringLiteral("--aws-sigv4 ") + sq(QStringLiteral("aws:amz:%1:%2").arg(req.awsRegion, req.awsService))
              << QStringLiteral("--user ") + sq(req.awsAccessKey + QLatin1Char(':') + req.awsSecretKey);
    }
    if (!req.proxy.isEmpty()) lines << QStringLiteral("-x ") + sq(req.proxy);

    if (req.bodyType == QLatin1String("form-data")) {
        for (const auto& f : req.formFields) {
            if (!f.enabled || f.key.isEmpty()) continue;
            const QString prefix = (f.type == QLatin1String("file")) ? QStringLiteral("@") : QString();
            lines << QStringLiteral("-F ") + sq(f.key + QLatin1Char('=') + prefix + f.value);
        }
    } else {
        const QString body = bodyText(req);
        if (!body.trimmed().isEmpty()) {
            lines << QStringLiteral("-d ") + sq(body);
        }
    }
    return lines.join(QStringLiteral(" \\\n  "));
}

QString generateCode(const RequestData& req, const QString& language) {
    if (language == QLatin1String("cURL")) return generateCurl(req);
    if (language == QLatin1String("C++ (libcurl)")) return genCppCurl(req);
    if (language == QLatin1String("HTTPie")) return genHttpie(req);
    if (language == QLatin1String("Python (requests)")) return genPythonRequests(req);
    if (language == QLatin1String("Python (httpx)")) return genPythonHttpx(req);
    if (language == QLatin1String("JavaScript (fetch)")) return genJsFetch(req);
    if (language == QLatin1String("JavaScript (axios)")) return genJsAxios(req);
    if (language == QLatin1String("Go (net/http)")) return genGo(req);
    if (language == QLatin1String("Java (HttpClient)")) return genJava(req);
    if (language == QLatin1String("C# (HttpClient)")) return genCSharp(req);
    if (language == QLatin1String("PHP (cURL)")) return genPhp(req);
    if (language == QLatin1String("Ruby (net/http)")) return genRuby(req);
    if (language == QLatin1String("Rust (reqwest)")) return genRust(req);
    if (language == QLatin1String("PowerShell")) return genPowerShell(req);
    return QStringLiteral("// No generator for ") + language;
}

QList<QPair<QString, QString>> generateAllCode(const RequestData& req) {
    QList<QPair<QString, QString>> out;
    for (const auto& lang : codegenLanguages()) {
        out.append({lang, generateCode(req, lang)});
    }
    return out;
}

QString extensionForLanguage(const QString& language) {
    if (language == QLatin1String("cURL") || language == QLatin1String("HTTPie")) return QStringLiteral("sh");
    if (language == QLatin1String("C++ (libcurl)")) return QStringLiteral("cpp");
    if (language.startsWith(QLatin1String("Python"))) return QStringLiteral("py");
    if (language.startsWith(QLatin1String("JavaScript"))) return QStringLiteral("js");
    if (language.startsWith(QLatin1String("Go"))) return QStringLiteral("go");
    if (language.startsWith(QLatin1String("Java"))) return QStringLiteral("java");
    if (language.startsWith(QLatin1String("C#"))) return QStringLiteral("cs");
    if (language.startsWith(QLatin1String("PHP"))) return QStringLiteral("php");
    if (language.startsWith(QLatin1String("Ruby"))) return QStringLiteral("rb");
    if (language.startsWith(QLatin1String("Rust"))) return QStringLiteral("rs");
    if (language == QLatin1String("PowerShell")) return QStringLiteral("ps1");
    return QStringLiteral("txt");
}

QString highlightHintForLanguage(const QString& language) {
    if (language.startsWith(QLatin1String("Python"))) return QStringLiteral("python");
    if (language.startsWith(QLatin1String("JavaScript"))) return QStringLiteral("javascript");
    return QStringLiteral("javascript");
}

std::optional<RequestData> parseCurl(const QString& curlText) {
    QString t = curlText.trimmed();
    if (t.isEmpty()) return std::nullopt;
    // Flatten line continuations (POSIX \, Windows ^, PowerShell `)
    t.replace(QRegularExpression(QStringLiteral(R"(\\\r?\n)")), QStringLiteral(" "));
    t.replace(QRegularExpression(QStringLiteral(R"(\^\r?\n)")), QStringLiteral(" "));
    t.replace(QRegularExpression(QStringLiteral(R"(`\r?\n)")), QStringLiteral(" "));
    t.replace(QRegularExpression(QStringLiteral(R"(\r?\n)")), QStringLiteral(" "));
    t.replace(QStringLiteral("$'"), QStringLiteral("'"));

    if (!t.contains(QRegularExpression(QStringLiteral(R"(^curl\b)"), QRegularExpression::CaseInsensitiveOption))) {
        return std::nullopt;
    }

    QStringList tokens = shellSplit(t);
    if (tokens.size() < 2) return std::nullopt;
    tokens.removeFirst();

    static const QSet<QString> needsVal = {
        QStringLiteral("-X"), QStringLiteral("--request"), QStringLiteral("-H"), QStringLiteral("--header"),
        QStringLiteral("-d"), QStringLiteral("--data"), QStringLiteral("--data-raw"),
        QStringLiteral("--data-binary"), QStringLiteral("--data-ascii"), QStringLiteral("--data-urlencode"),
        QStringLiteral("-u"), QStringLiteral("--user"), QStringLiteral("-b"), QStringLiteral("--cookie"),
        QStringLiteral("-A"), QStringLiteral("--user-agent"), QStringLiteral("-e"), QStringLiteral("--referer"),
        QStringLiteral("-x"), QStringLiteral("--proxy"), QStringLiteral("-F"), QStringLiteral("--form"),
        QStringLiteral("--form-string"), QStringLiteral("-m"), QStringLiteral("--max-time"),
        QStringLiteral("--connect-timeout"), QStringLiteral("--url"), QStringLiteral("-o"),
        QStringLiteral("--output"), QStringLiteral("--retry"),
    };

    RequestData req;
    req.followRedirects = false;
    QString method;
    QStringList dataParts;
    bool isUrlEncoded = false;

    for (int i = 0; i < tokens.size(); ) {
        const QString tok = tokens[i];
        const QString nxt = (i + 1 < tokens.size()) ? tokens[i + 1] : QString();
        const bool hasNext = (i + 1 < tokens.size());

        if ((tok == QLatin1String("-X") || tok == QLatin1String("--request")) && hasNext) {
            method = nxt.toUpper();
            i += 2;
        } else if ((tok == QLatin1String("-H") || tok == QLatin1String("--header")) && hasNext) {
            const int c = nxt.indexOf(QLatin1Char(':'));
            if (c > 0) {
                const QString k = nxt.left(c).trimmed();
                const QString v = nxt.mid(c + 1).trimmed();
                if (!v.isEmpty()) req.headers.insert(k, v);
            }
            i += 2;
        } else if ((tok == QLatin1String("-d") || tok == QLatin1String("--data") ||
                    tok == QLatin1String("--data-raw") || tok == QLatin1String("--data-binary") ||
                    tok == QLatin1String("--data-ascii")) && hasNext) {
            dataParts.append(nxt);
            i += 2;
        } else if (tok == QLatin1String("--data-urlencode") && hasNext) {
            dataParts.append(nxt);
            isUrlEncoded = true;
            i += 2;
        } else if ((tok == QLatin1String("-F") || tok == QLatin1String("--form") ||
                    tok == QLatin1String("--form-string")) && hasNext) {
            const int eq = nxt.indexOf(QLatin1Char('='));
            if (eq > 0) {
                const QString k = nxt.left(eq);
                QString v = nxt.mid(eq + 1);
                const bool isFile = v.startsWith(QLatin1Char('@'));
                if (isFile || v.startsWith(QLatin1Char('<'))) v.remove(0, 1);
                req.formFields.append({k, v, isFile ? QStringLiteral("file") : QStringLiteral("text"), true});
            }
            i += 2;
        } else if ((tok == QLatin1String("-u") || tok == QLatin1String("--user")) && hasNext) {
            req.authType = QStringLiteral("basic");
            const int c = nxt.indexOf(QLatin1Char(':'));
            if (c >= 0) {
                req.authUsername = nxt.left(c);
                req.authPassword = nxt.mid(c + 1);
            } else {
                req.authUsername = nxt;
            }
            i += 2;
        } else if ((tok == QLatin1String("-b") || tok == QLatin1String("--cookie")) && hasNext) {
            for (const auto& pair : nxt.split(QLatin1Char(';'))) {
                const int eq = pair.indexOf(QLatin1Char('='));
                if (eq > 0) req.cookies.insert(pair.left(eq).trimmed(), pair.mid(eq + 1).trimmed());
            }
            i += 2;
        } else if ((tok == QLatin1String("-A") || tok == QLatin1String("--user-agent")) && hasNext) {
            req.headers.insert(QStringLiteral("User-Agent"), nxt);
            i += 2;
        } else if ((tok == QLatin1String("-e") || tok == QLatin1String("--referer")) && hasNext) {
            req.headers.insert(QStringLiteral("Referer"), nxt);
            i += 2;
        } else if ((tok == QLatin1String("-x") || tok == QLatin1String("--proxy")) && hasNext) {
            req.proxy = nxt;
            i += 2;
        } else if ((tok == QLatin1String("-m") || tok == QLatin1String("--max-time") ||
                    tok == QLatin1String("--connect-timeout")) && hasNext) {
            bool ok = false;
            const double val = nxt.toDouble(&ok);
            if (ok && val > 0) req.timeout = val;
            i += 2;
        } else if (tok == QLatin1String("--url") && hasNext) {
            req.url = nxt;
            i += 2;
        } else if (tok == QLatin1String("-k") || tok == QLatin1String("--insecure")) {
            req.verifySsl = false;
            i += 1;
        } else if (tok == QLatin1String("-L") || tok == QLatin1String("--location")) {
            req.followRedirects = true;
            i += 1;
        } else if (tok == QLatin1String("-I") || tok == QLatin1String("--head")) {
            if (method.isEmpty()) method = QStringLiteral("HEAD");
            i += 1;
        } else if (needsVal.contains(tok)) {
            i += 2;
        } else if (tok.startsWith(QLatin1Char('-'))) {
            i += 1;
        } else {
            if (req.url.isEmpty()) req.url = tok;
            i += 1;
        }
    }

    if (req.url.isEmpty()) return std::nullopt;
    if (!req.url.contains(QRegularExpression(QStringLiteral(R"(^[a-zA-Z][a-zA-Z0-9+.-]*://)")))) {
        req.url.prepend(QStringLiteral("https://"));
    }

    QUrl parsed(req.url);
    if (parsed.hasQuery()) {
        QUrlQuery q(parsed);
        for (const auto& [k, v] : q.queryItems(QUrl::FullyDecoded)) {
            req.params.insert(k, v);
        }
        parsed.setQuery(QUrlQuery{});
        req.url = parsed.toString();
    }

    req.body = isUrlEncoded ? dataParts.join(QLatin1Char('&')) : dataParts.join(QLatin1Char('\n'));
    if (!req.formFields.isEmpty()) {
        req.bodyType = QStringLiteral("form-data");
    } else if (!req.body.isEmpty()) {
        const QString s = req.body.trimmed();
        const QString ct = req.contentType().toLower();
        if (s.startsWith(QLatin1Char('{')) || s.startsWith(QLatin1Char('[')) || ct.contains(QLatin1String("json"))) {
            req.bodyType = QStringLiteral("json");
        } else if (ct.contains(QLatin1String("x-www-form-urlencoded")) || isUrlEncoded) {
            req.bodyType = QStringLiteral("x-www-form-urlencoded");
            QUrlQuery q(req.body);
            for (const auto& [k, v] : q.queryItems(QUrl::FullyDecoded)) {
                req.formFields.append({k, v, QStringLiteral("text"), true});
            }
        } else {
            req.bodyType = QStringLiteral("raw");
        }
    }

    req.method = !method.isEmpty() ? method : ((!req.body.isEmpty() || !req.formFields.isEmpty()) ? QStringLiteral("POST") : QStringLiteral("GET"));

    // Extract Authorization Bearer/Basic into structured auth fields
    for (auto it = req.headers.begin(); it != req.headers.end(); ) {
        if (it.key().compare(QLatin1String("Authorization"), Qt::CaseInsensitive) == 0) {
            const QString v = it.value();
            if (v.startsWith(QLatin1String("Bearer "), Qt::CaseInsensitive)) {
                req.authType = QStringLiteral("bearer");
                req.authToken = v.mid(7).trimmed();
                it = req.headers.erase(it);
                break;
            }
            if (v.startsWith(QLatin1String("Basic "), Qt::CaseInsensitive)) {
                const QString decoded = QString::fromUtf8(QByteArray::fromBase64(v.mid(6).trimmed().toLatin1()));
                const int c = decoded.indexOf(QLatin1Char(':'));
                if (c >= 0) {
                    req.authType = QStringLiteral("basic");
                    req.authUsername = decoded.left(c);
                    req.authPassword = decoded.mid(c + 1);
                    it = req.headers.erase(it);
                    break;
                }
            }
        }
        ++it;
    }

    return req;
}

} // namespace core
