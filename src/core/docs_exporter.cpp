#include "core/docs_exporter.hpp"
#include "core/codegen.hpp"

#include <QDateTime>

namespace core {

namespace {

QString escHtml(const QString& s) {
    return s.toHtmlEscaped();
}

QString slugify(const QString& s) {
    QString out;
    for (QChar ch : s.toLower()) {
        if (ch.isLetterOrNumber()) out.append(ch);
        else if (!out.endsWith(QLatin1Char('-'))) out.append(QLatin1Char('-'));
    }
    return out.isEmpty() ? QStringLiteral("item") : out;
}

QString methodBadgeColor(const QString& method) {
    const QString m = method.toUpper();
    if (m == QLatin1String("GET")) return QStringLiteral("#1a7f37");
    if (m == QLatin1String("POST")) return QStringLiteral("#0969da");
    if (m == QLatin1String("PUT") || m == QLatin1String("PATCH")) return QStringLiteral("#9a6700");
    if (m == QLatin1String("DELETE")) return QStringLiteral("#cf222e");
    return QStringLiteral("#57606a");
}

QString authSummary(const RequestItem& r) {
    if (r.authType == QLatin1String("bearer")) return QStringLiteral("Bearer Token");
    if (r.authType == QLatin1String("basic")) return QStringLiteral("Basic Auth");
    if (r.authType == QLatin1String("digest")) return QStringLiteral("Digest Auth");
    if (r.authType == QLatin1String("api-key")) return QStringLiteral("API Key (%1 in %2)").arg(r.authKeyName, r.authKeyIn);
    if (r.authType == QLatin1String("ntlm")) return QStringLiteral("NTLM");
    if (r.authType == QLatin1String("aws-sigv4")) return QStringLiteral("AWS SigV4 (%1 / %2)").arg(r.awsService, r.awsRegion);
    if (r.authType == QLatin1String("oauth2")) return QStringLiteral("OAuth 2.0 (%1)").arg(r.oauthGrantType);
    return QString();
}

RequestData toSampleReqData(const RequestItem& r) {
    RequestData rd;
    rd.method = r.method;
    rd.url = r.url;
    rd.headers = kvToMap(r.headers);
    rd.params = kvToMap(r.params);
    rd.body = r.body;
    rd.bodyType = r.bodyType;
    rd.authType = r.authType;
    rd.authToken = r.authToken;
    rd.authUsername = r.authUsername;
    rd.authPassword = r.authPassword;
    rd.authKeyName = r.authKeyName;
    rd.authKeyValue = r.authKeyValue;
    rd.authKeyIn = r.authKeyIn;
    return rd;
}

void writeRequestMd(QString& out, const RequestItem& r, const QString& headingPrefix) {
    out += QStringLiteral("%1 `%2` %3\n\n").arg(headingPrefix, r.method.toUpper(), r.name);
    out += QStringLiteral("```http\n%1 %2\n```\n\n").arg(r.method.toUpper(), r.url);
    if (!r.description.trimmed().isEmpty()) out += r.description.trimmed() + QStringLiteral("\n\n");

    const QString auth = authSummary(r);
    if (!auth.isEmpty()) out += QStringLiteral("**Authentication:** %1\n\n").arg(auth);

    auto writeKvTable = [&](const QString& title, const QList<KeyValue>& kvs) {
        QList<KeyValue> active;
        for (const auto& kv : kvs) if (kv.enabled && !kv.key.isEmpty()) active.append(kv);
        if (active.isEmpty()) return;
        out += QStringLiteral("**%1**\n\n| Key | Value | Description |\n| --- | --- | --- |\n").arg(title);
        for (const auto& kv : active) {
            const QString val = kv.secret ? QStringLiteral("••••••") : kv.value;
            out += QStringLiteral("| `%1` | `%2` | %3 |\n").arg(kv.key, val, kv.description);
        }
        out += QStringLiteral("\n");
    };
    writeKvTable(QStringLiteral("Query Parameters"), r.params);
    writeKvTable(QStringLiteral("Headers"), r.headers);

    if (r.bodyType == QLatin1String("graphql") && !r.graphqlQuery.trimmed().isEmpty()) {
        out += QStringLiteral("**GraphQL Query**\n\n```graphql\n%1\n```\n\n").arg(r.graphqlQuery.trimmed());
    } else if (!r.body.trimmed().isEmpty() && r.bodyType != QLatin1String("none")) {
        const QString lang = (r.bodyType == QLatin1String("json")) ? QStringLiteral("json") : QString();
        out += QStringLiteral("**Body** (`%1`)\n\n```%2\n%3\n```\n\n").arg(r.bodyType, lang, r.body.trimmed());
    }

    out += QStringLiteral("**cURL Example**\n\n```bash\n%1\n```\n\n---\n\n")
        .arg(generateCurl(toSampleReqData(r)));
}

void writeFolderMd(QString& out, const Folder& f, int depth) {
    const QString h = QString(qMin(depth, 5), QLatin1Char('#'));
    out += QStringLiteral("%1 %2\n\n").arg(h, f.name);
    for (const auto& r : f.requests) writeRequestMd(out, r, QString(qMin(depth + 1, 6), QLatin1Char('#')));
    for (const auto& sub : f.folders) writeFolderMd(out, sub, depth + 1);
}

void collectTocHtml(QString& toc, const QList<Folder>& folders, const QList<RequestItem>& requests, int depth) {
    for (const auto& r : requests) {
        const QString anchor = QStringLiteral("req-") + r.id;
        toc += QStringLiteral("<a class='nav-item' style='padding-left:%1px' href='#%2'>"
                              "<span class='m-badge' style='color:%3'>%4</span> %5</a>\n")
            .arg(12 + depth * 12).arg(escHtml(anchor), methodBadgeColor(r.method),
                 escHtml(r.method.toUpper().left(6)), escHtml(r.name));
    }
    for (const auto& f : folders) {
        toc += QStringLiteral("<div class='nav-folder' style='padding-left:%1px'>%2</div>\n")
            .arg(12 + depth * 12).arg(escHtml(f.name));
        collectTocHtml(toc, f.folders, f.requests, depth + 1);
    }
}

void writeRequestHtml(QString& body, const RequestItem& r) {
    const QString anchor = QStringLiteral("req-") + r.id;
    const QString col = methodBadgeColor(r.method);
    body += QStringLiteral("<section class='endpoint' id='%1'>\n").arg(escHtml(anchor));
    body += QStringLiteral("<h2><span class='pill' style='background:%1'>%2</span> %3</h2>\n")
        .arg(col, escHtml(r.method.toUpper()), escHtml(r.name));
    body += QStringLiteral("<div class='url-bar'><code>%1</code></div>\n").arg(escHtml(r.url));
    if (!r.description.trimmed().isEmpty()) {
        body += QStringLiteral("<p class='desc'>%1</p>\n").arg(escHtml(r.description.trimmed()).replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    }
    const QString auth = authSummary(r);
    if (!auth.isEmpty()) body += QStringLiteral("<p><strong>Auth:</strong> %1</p>\n").arg(escHtml(auth));

    auto writeKvHtml = [&](const QString& title, const QList<KeyValue>& kvs) {
        QList<KeyValue> active;
        for (const auto& kv : kvs) if (kv.enabled && !kv.key.isEmpty()) active.append(kv);
        if (active.isEmpty()) return;
        body += QStringLiteral("<h4>%1</h4><table><thead><tr><th>Key</th><th>Value</th><th>Description</th></tr></thead><tbody>\n").arg(escHtml(title));
        for (const auto& kv : active) {
            const QString val = kv.secret ? QStringLiteral("••••••") : kv.value;
            body += QStringLiteral("<tr><td><code>%1</code></td><td><code>%2</code></td><td>%3</td></tr>\n")
                .arg(escHtml(kv.key), escHtml(val), escHtml(kv.description));
        }
        body += QStringLiteral("</tbody></table>\n");
    };
    writeKvHtml(QStringLiteral("Query Parameters"), r.params);
    writeKvHtml(QStringLiteral("Headers"), r.headers);

    if (r.bodyType == QLatin1String("graphql") && !r.graphqlQuery.trimmed().isEmpty()) {
        body += QStringLiteral("<h4>GraphQL Query</h4><pre><code>%1</code></pre>\n").arg(escHtml(r.graphqlQuery.trimmed()));
    } else if (!r.body.trimmed().isEmpty() && r.bodyType != QLatin1String("none")) {
        body += QStringLiteral("<h4>Body (%1)</h4><pre><code>%2</code></pre>\n").arg(escHtml(r.bodyType), escHtml(r.body.trimmed()));
    }
    body += QStringLiteral("<h4>cURL</h4><pre><code>%1</code></pre>\n</section>\n")
        .arg(escHtml(generateCurl(toSampleReqData(r))));
}

void writeFolderHtml(QString& body, const Folder& f) {
    body += QStringLiteral("<h2 class='folder-title' id='%1'>%2</h2>\n").arg(escHtml(slugify(f.name)), escHtml(f.name));
    for (const auto& r : f.requests) writeRequestHtml(body, r);
    for (const auto& sub : f.folders) writeFolderHtml(body, sub);
}

} // namespace

QString exportCollectionMarkdown(const Collection& col) {
    QString out;
    out += QStringLiteral("# %1\n\n").arg(col.name);
    if (!col.description.trimmed().isEmpty()) out += col.description.trimmed() + QStringLiteral("\n\n");
    out += QStringLiteral("_Generated by API Tester on %1_\n\n---\n\n")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    for (const auto& r : col.requests) writeRequestMd(out, r, QStringLiteral("##"));
    for (const auto& f : col.folders) writeFolderMd(out, f, 2);
    return out;
}

QString exportCollectionHtml(const Collection& col) {
    QString toc, body;
    collectTocHtml(toc, col.folders, col.requests, 0);
    for (const auto& r : col.requests) writeRequestHtml(body, r);
    for (const auto& f : col.folders) writeFolderHtml(body, f);

    const QString html = QStringLiteral(R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>%1 — API Documentation</title>
<style>
  :root { --bg:#f6f8fa; --surface:#ffffff; --text:#1f2328; --dim:#59636e; --border:#d0d7de; --code:#f0f3f6; }
  @media (prefers-color-scheme: dark) {
    :root { --bg:#0d1117; --surface:#161b22; --text:#e6edf3; --dim:#8b949e; --border:#30363d; --code:#1c2128; }
  }
  * { box-sizing: border-box; }
  body { margin:0; font-family:-apple-system,Segoe UI,Roboto,sans-serif; background:var(--bg); color:var(--text); display:flex; min-height:100vh; }
  aside { width:280px; flex-shrink:0; background:var(--surface); border-right:1px solid var(--border); padding:18px 0; position:sticky; top:0; height:100vh; overflow-y:auto; }
  aside h1 { font-size:15px; margin:0 16px 12px; }
  .nav-folder { font-size:11px; font-weight:700; text-transform:uppercase; color:var(--dim); margin:12px 0 4px; letter-spacing:.04em; }
  .nav-item { display:block; padding:5px 14px; font-size:13px; color:var(--text); text-decoration:none; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
  .nav-item:hover { background:var(--code); }
  .m-badge { display:inline-block; width:46px; font-size:10px; font-weight:700; }
  main { flex:1; max-width:920px; padding:32px 40px; }
  .subtitle { color:var(--dim); margin-top:4px; }
  .folder-title { margin-top:36px; border-bottom:1px solid var(--border); padding-bottom:6px; }
  .endpoint { background:var(--surface); border:1px solid var(--border); border-radius:8px; padding:18px 22px; margin:16px 0; }
  .endpoint h2 { margin:0 0 10px; font-size:17px; display:flex; align-items:center; gap:10px; }
  .pill { color:#fff; font-size:11px; font-weight:700; padding:3px 8px; border-radius:4px; }
  .url-bar { background:var(--code); border:1px solid var(--border); border-radius:6px; padding:8px 12px; font-family:Consolas,monospace; font-size:13px; word-break:break-all; }
  .desc { color:var(--dim); line-height:1.5; }
  h4 { margin:14px 0 6px; font-size:13px; color:var(--dim); text-transform:uppercase; letter-spacing:.04em; }
  table { width:100%%; border-collapse:collapse; font-size:13px; }
  th, td { text-align:left; padding:6px 10px; border:1px solid var(--border); }
  th { background:var(--code); }
  pre { background:var(--code); border:1px solid var(--border); border-radius:6px; padding:12px; overflow-x:auto; font-family:Consolas,monospace; font-size:12.5px; }
  @media (max-width:800px) { aside { display:none; } main { padding:18px; } }
</style>
</head>
<body>
  <aside>
    <h1>%1</h1>
    %2
  </aside>
  <main>
    <h1>%1</h1>
    <p class="subtitle">%3</p>
    <p class="subtitle" style="font-size:12px">Generated by API Tester on %4</p>
    %5
  </main>
</body>
</html>
)HTML")
        .arg(escHtml(col.name), toc, escHtml(col.description),
             QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), body);
    return html;
}

} // namespace core
