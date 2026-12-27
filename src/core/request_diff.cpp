#include "core/request_diff.hpp"

#include <QMap>
#include <QSet>
#include <QStringList>

namespace core {

namespace {

QString maskIfSecret(const KeyValue& kv) {
    if (!kv.secret || kv.value.isEmpty()) return kv.value;
    return QStringLiteral("•••••• (secret)");
}

QString formatKvList(const QList<KeyValue>& list) {
    QStringList lines;
    for (const auto& kv : list) {
        if (kv.key.isEmpty() && kv.value.isEmpty()) continue;
        lines << QStringLiteral("  %1%2: %3")
            .arg(kv.enabled ? QString() : QStringLiteral("[off] "), kv.key, maskIfSecret(kv));
    }
    return lines.isEmpty() ? QStringLiteral("  (none)") : lines.join(QLatin1Char('\n'));
}

void diffKvSection(
    const QString& section,
    const QList<KeyValue>& left,
    const QList<KeyValue>& right,
    QList<RequestDiffField>& out) {
    QMap<QString, QString> lMap, rMap;
    for (const auto& kv : left) {
        if (!kv.key.isEmpty()) lMap.insert(kv.key, QStringLiteral("%1%2").arg(kv.enabled ? QString() : QStringLiteral("[off] "), maskIfSecret(kv)));
    }
    for (const auto& kv : right) {
        if (!kv.key.isEmpty()) rMap.insert(kv.key, QStringLiteral("%1%2").arg(kv.enabled ? QString() : QStringLiteral("[off] "), maskIfSecret(kv)));
    }
    QSet<QString> keys;
    for (auto it = lMap.constBegin(); it != lMap.constEnd(); ++it) keys.insert(it.key());
    for (auto it = rMap.constBegin(); it != rMap.constEnd(); ++it) keys.insert(it.key());
    QStringList sorted = keys.values();
    sorted.sort(Qt::CaseInsensitive);
    for (const auto& k : sorted) {
        const bool inL = lMap.contains(k);
        const bool inR = rMap.contains(k);
        const QString lv = inL ? lMap.value(k) : QString();
        const QString rv = inR ? rMap.value(k) : QString();
        if (inL && !inR) out.append({section, k, lv, QStringLiteral("(missing)"), QStringLiteral("removed")});
        else if (!inL && inR) out.append({section, k, QStringLiteral("(missing)"), rv, QStringLiteral("added")});
        else if (lv != rv) out.append({section, k, lv, rv, QStringLiteral("changed")});
    }
}

void addField(QList<RequestDiffField>& out, const QString& section, const QString& name,
              const QString& lv, const QString& rv) {
    if (lv == rv) return;
    out.append({section, name, lv, rv, QStringLiteral("changed")});
}

} // namespace

QString formatRequestForDiff(const RequestItem& item) {
    QStringList s;
    s << QStringLiteral("%1 %2").arg(item.method.toUpper(), item.url);
    s << QStringLiteral("Name: %1").arg(item.name);
    s << QStringLiteral("Auth: %1").arg(item.authType);
    if (item.authType == QLatin1String("bearer")) {
        s << QStringLiteral("  Token: %1").arg(item.authToken.isEmpty() ? QStringLiteral("(empty)") : item.authToken);
    } else if (item.authType == QLatin1String("basic") || item.authType == QLatin1String("digest") || item.authType == QLatin1String("ntlm")) {
        s << QStringLiteral("  Username: %1").arg(item.authUsername);
    } else if (item.authType == QLatin1String("api-key")) {
        s << QStringLiteral("  Key: %1 (%2)").arg(item.authKeyName, item.authKeyIn);
    } else if (item.authType == QLatin1String("oauth1")) {
        s << QStringLiteral("  Consumer Key: %1 (%2, %3)").arg(item.oauth1ConsumerKey, item.oauth1SigMethod, item.oauth1AddTo);
    }
    s << QString();
    s << QStringLiteral("[Params]");
    s << formatKvList(item.params);
    s << QString();
    s << QStringLiteral("[Headers]");
    s << formatKvList(item.headers);
    s << QString();
    s << QStringLiteral("[Body: %1]").arg(item.bodyType);
    if (item.bodyType == QLatin1String("graphql")) {
        s << item.graphqlQuery;
        if (!item.graphqlVariables.trimmed().isEmpty()) s << QStringLiteral("Variables:\n") + item.graphqlVariables;
    } else if (item.bodyType == QLatin1String("form-data") || item.bodyType == QLatin1String("x-www-form-urlencoded")) {
        s << formatKvList(item.formData);
    } else if (item.bodyType == QLatin1String("binary")) {
        s << QStringLiteral("  File: %1").arg(item.binaryPath);
    } else if (!item.body.isEmpty()) {
        s << item.body;
    }
    if (!item.preRequest.trimmed().isEmpty()) {
        s << QString() << QStringLiteral("[Pre-request Script]") << item.preRequest;
    }
    if (!item.tests.trimmed().isEmpty()) {
        s << QString() << QStringLiteral("[Test Script]") << item.tests;
    }
    s << QString() << QStringLiteral("[Settings]");
    s << QStringLiteral("  timeout: %1s, retries: %2, redirects: %3, verify_ssl: %4, http2: %5, http3: %6")
        .arg(item.timeout, 0, 'f', 0)
        .arg(item.maxRetries)
        .arg(item.followRedirects ? QStringLiteral("on") : QStringLiteral("off"))
        .arg(item.verifySsl ? QStringLiteral("on") : QStringLiteral("off"))
        .arg(item.http2 ? QStringLiteral("on") : QStringLiteral("off"))
        .arg(item.http3 ? QStringLiteral("on") : QStringLiteral("off"));
    return s.join(QLatin1Char('\n'));
}

QList<RequestDiffField> compareRequests(const RequestItem& left, const RequestItem& right) {
    QList<RequestDiffField> out;
    addField(out, QStringLiteral("General"), QStringLiteral("Method"), left.method.toUpper(), right.method.toUpper());
    addField(out, QStringLiteral("General"), QStringLiteral("URL"), left.url, right.url);
    addField(out, QStringLiteral("Auth"), QStringLiteral("Type"), left.authType, right.authType);
    if (left.authType == right.authType) {
        if (left.authType == QLatin1String("bearer")) addField(out, QStringLiteral("Auth"), QStringLiteral("Token"), left.authToken, right.authToken);
        if (left.authType == QLatin1String("api-key")) {
            addField(out, QStringLiteral("Auth"), QStringLiteral("Key name"), left.authKeyName, right.authKeyName);
            addField(out, QStringLiteral("Auth"), QStringLiteral("Add to"), left.authKeyIn, right.authKeyIn);
        }
        if (left.authType == QLatin1String("oauth1")) {
            addField(out, QStringLiteral("Auth"), QStringLiteral("Consumer Key"), left.oauth1ConsumerKey, right.oauth1ConsumerKey);
            addField(out, QStringLiteral("Auth"), QStringLiteral("Signature Method"), left.oauth1SigMethod, right.oauth1SigMethod);
        }
    }
    diffKvSection(QStringLiteral("Params"), left.params, right.params, out);
    diffKvSection(QStringLiteral("Headers"), left.headers, right.headers, out);
    addField(out, QStringLiteral("Body"), QStringLiteral("Type"), left.bodyType, right.bodyType);
    if (left.bodyType == QLatin1String("graphql") || right.bodyType == QLatin1String("graphql")) {
        addField(out, QStringLiteral("Body"), QStringLiteral("GraphQL Query"), left.graphqlQuery, right.graphqlQuery);
        addField(out, QStringLiteral("Body"), QStringLiteral("GraphQL Variables"), left.graphqlVariables, right.graphqlVariables);
    } else if (left.bodyType == QLatin1String("form-data") || right.bodyType == QLatin1String("form-data") ||
               left.bodyType == QLatin1String("x-www-form-urlencoded") || right.bodyType == QLatin1String("x-www-form-urlencoded")) {
        diffKvSection(QStringLiteral("Body"), left.formData, right.formData, out);
    } else {
        addField(out, QStringLiteral("Body"), QStringLiteral("Payload"), left.body, right.body);
    }
    addField(out, QStringLiteral("Scripts"), QStringLiteral("Pre-request"), left.preRequest, right.preRequest);
    addField(out, QStringLiteral("Scripts"), QStringLiteral("Tests"), left.tests, right.tests);
    addField(out, QStringLiteral("Settings"), QStringLiteral("Timeout"),
             QString::number(left.timeout), QString::number(right.timeout));
    addField(out, QStringLiteral("Settings"), QStringLiteral("Verify SSL"),
             left.verifySsl ? QStringLiteral("on") : QStringLiteral("off"),
             right.verifySsl ? QStringLiteral("on") : QStringLiteral("off"));
    addField(out, QStringLiteral("Settings"), QStringLiteral("Proxy"), left.proxy, right.proxy);
    return out;
}

} // namespace core
