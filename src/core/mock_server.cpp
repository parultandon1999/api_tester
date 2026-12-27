#include "core/mock_server.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

namespace core {

OrderedJson MockRoute::toJson() const {
    OrderedJson j = OrderedJson::object();
    j["id"] = id.toStdString();
    j["enabled"] = enabled;
    j["method"] = method.toStdString();
    j["path"] = path.toStdString();
    j["status_code"] = statusCode;
    j["content_type"] = contentType.toStdString();
    j["body"] = body.toStdString();
    j["headers"] = headers.toStdString();
    j["delay_ms"] = delayMs;
    return j;
}

MockRoute MockRoute::fromJson(const OrderedJson& j) {
    MockRoute r;
    if (!j.is_object()) return r;
    r.id = jStr(j, "id", newId());
    r.enabled = jBool(j, "enabled", true);
    r.method = jStr(j, "method", QStringLiteral("GET")).toUpper();
    r.path = jStr(j, "path", QStringLiteral("/api/hello"));
    r.statusCode = jInt(j, "status_code", 200);
    r.contentType = jStr(j, "content_type", QStringLiteral("application/json"));
    r.body = jStr(j, "body");
    r.headers = jStr(j, "headers");
    r.delayMs = qBound(0, jInt(j, "delay_ms", 0), 10000);
    return r;
}

MockServer::MockServer(QObject* parent)
    : QObject(parent), m_server(new QTcpServer(this)) {
    connect(m_server, &QTcpServer::newConnection, this, &MockServer::onNewConnection);
}

MockServer::~MockServer() {
    stop();
}

bool MockServer::start(quint16 port, QString* errorOut) {
    if (m_server->isListening()) stop();
    if (!m_server->listen(QHostAddress::LocalHost, port)) {
        if (errorOut) *errorOut = m_server->errorString();
        return false;
    }
    m_port = m_server->serverPort();
    emit stateChanged(true, m_port);
    return true;
}

void MockServer::stop() {
    if (m_server->isListening()) {
        m_server->close();
        emit stateChanged(false, m_port);
    }
    for (auto it = m_buffers.begin(); it != m_buffers.end(); ++it) {
        if (it.key()) it.key()->deleteLater();
    }
    m_buffers.clear();
}

bool MockServer::isRunning() const {
    return m_server && m_server->isListening();
}

void MockServer::setRoutes(const QList<MockRoute>& routes) {
    m_routes = routes;
}

QString MockServer::routesFilePath() {
    return QDir(dataDirPath()).filePath(QStringLiteral("mocks.json"));
}

QList<MockRoute> MockServer::loadRoutes() {
    QList<MockRoute> out;
    QFile f(routesFilePath());
    if (!f.open(QIODevice::ReadOnly)) {
        // Provide a friendly starter route
        MockRoute starter;
        starter.method = QStringLiteral("GET");
        starter.path = QStringLiteral("/api/hello");
        starter.statusCode = 200;
        starter.body = QStringLiteral("{\n  \"status\": \"ok\",\n  \"message\": \"Hello from local Mock Server!\"\n}");
        out.append(starter);
        MockRoute userRoute;
        userRoute.method = QStringLiteral("GET");
        userRoute.path = QStringLiteral("/api/users/:id");
        userRoute.statusCode = 200;
        userRoute.body = QStringLiteral("{\n  \"id\": \"{{id}}\",\n  \"name\": \"Ada Lovelace\",\n  \"role\": \"engineer\"\n}");
        out.append(userRoute);
        return out;
    }
    try {
        auto arr = OrderedJson::parse(f.readAll().toStdString());
        if (arr.is_array()) {
            for (const auto& item : arr) out.append(MockRoute::fromJson(item));
        }
    } catch (...) {}
    return out;
}

bool MockServer::saveRoutes(const QList<MockRoute>& routes) {
    QDir().mkpath(dataDirPath());
    OrderedJson arr = OrderedJson::array();
    for (const auto& r : routes) arr.push_back(r.toJson());
    QFile f(routesFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(arr.dump(2).c_str());
    return true;
}

void MockServer::onNewConnection() {
    while (QTcpSocket* sock = m_server->nextPendingConnection()) {
        m_buffers.insert(sock, {});
        connect(sock, &QTcpSocket::readyRead, this, [this, sock]() {
            auto& buf = m_buffers[sock];
            buf.append(sock->readAll());
            const int headerEnd = buf.indexOf("\r\n\r\n");
            if (headerEnd < 0) return;

            int contentLen = 0;
            const QList<QByteArray> headerLines = buf.left(headerEnd).split('\n');
            for (const QByteArray& line : headerLines) {
                if (line.toLower().startsWith("content-length:")) {
                    contentLen = line.mid(15).trimmed().toInt();
                    break;
                }
            }
            const int totalLen = headerEnd + 4 + contentLen;
            if (buf.size() < totalLen) return;
            const QByteArray reqBytes = buf.left(totalLen);
            buf.remove(0, totalLen);
            handleRequest(sock, reqBytes);
        });
        connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
            m_buffers.remove(sock);
            sock->deleteLater();
        });
    }
}

void MockServer::handleRequest(QTcpSocket* socket, const QByteArray& raw) {
    const int headerEnd = raw.indexOf("\r\n\r\n");
    const QList<QByteArray> lines = raw.left(headerEnd).split('\n');
    if (lines.isEmpty()) return;
    const QList<QByteArray> parts = lines.first().trimmed().split(' ');
    if (parts.size() < 2) return;

    const QString method = QString::fromLatin1(parts[0]).toUpper();
    const QUrl url(QString::fromUtf8(parts[1]));
    const QString path = url.path().isEmpty() ? QStringLiteral("/") : url.path();
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));

    if (method == QLatin1String("OPTIONS")) {
        sendResponse(socket, 204, QString(), {}, QString(), 0);
        emit requestLogged({ts, method, path, 204, QStringLiteral("(CORS preflight)")});
        return;
    }

    QMap<QString, QString> pathParams;
    const MockRoute* route = matchRoute(method, path, &pathParams);
    if (!route) {
        const QByteArray errBody = QStringLiteral("{\n  \"error\": \"No mock route matched %1 %2\"\n}")
            .arg(method, path).toUtf8();
        sendResponse(socket, 404, QStringLiteral("application/json"), errBody, {}, 0);
        emit requestLogged({ts, method, path, 404, QStringLiteral("(unmatched)")});
        return;
    }

    QString body = route->body;
    for (auto it = pathParams.constBegin(); it != pathParams.constEnd(); ++it) {
        body.replace(QStringLiteral("{{%1}}").arg(it.key()), it.value());
    }
    body.replace(QStringLiteral("{{$method}}"), method);
    body.replace(QStringLiteral("{{$path}}"), path);
    body.replace(QStringLiteral("{{$timestamp}}"), QString::number(QDateTime::currentSecsSinceEpoch()));
    body.replace(QStringLiteral("{{$isoTimestamp}}"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    const QString matchedLabel = QStringLiteral("%1 %2").arg(route->method, route->path);
    sendResponse(socket, route->statusCode, route->contentType, body.toUtf8(), route->headers, route->delayMs);
    emit requestLogged({ts, method, path, route->statusCode, matchedLabel});
}

const MockRoute* MockServer::matchRoute(const QString& method, const QString& path, QMap<QString, QString>* paramsOut) const {
    const QStringList reqSegs = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const auto& r : m_routes) {
        if (!r.enabled) continue;
        if (r.method != QLatin1String("ANY") && r.method.compare(method, Qt::CaseInsensitive) != 0) continue;

        QString rPath = r.path.trimmed();
        if (!rPath.startsWith(QLatin1Char('/'))) rPath.prepend(QLatin1Char('/'));
        if (rPath == path) return &r;

        if (rPath.endsWith(QLatin1Char('*'))) {
            const QString prefix = rPath.left(rPath.size() - 1);
            if (path.startsWith(prefix)) return &r;
        }

        const QStringList routeSegs = rPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (routeSegs.size() != reqSegs.size()) continue;
        QMap<QString, QString> captured;
        bool ok = true;
        for (int i = 0; i < routeSegs.size(); ++i) {
            if (routeSegs[i].startsWith(QLatin1Char(':'))) {
                captured.insert(routeSegs[i].mid(1), reqSegs[i]);
            } else if (routeSegs[i] != reqSegs[i]) {
                ok = false;
                break;
            }
        }
        if (ok) {
            if (paramsOut) *paramsOut = captured;
            return &r;
        }
    }
    return nullptr;
}

void MockServer::sendResponse(QTcpSocket* socket, int status, const QString& contentType,
                              const QByteArray& body, const QString& extraHeaders, int delayMs) {
    QByteArray resp;
    resp += "HTTP/1.1 " + QByteArray::number(status) + " " + statusReason(status).toLatin1() + "\r\n";
    if (!contentType.isEmpty()) resp += "Content-Type: " + contentType.toUtf8() + "\r\n";
    resp += "Access-Control-Allow-Origin: *\r\n";
    resp += "Access-Control-Allow-Methods: GET, POST, PUT, PATCH, DELETE, OPTIONS, HEAD\r\n";
    resp += "Access-Control-Allow-Headers: *\r\n";
    for (QString line : extraHeaders.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            const QString k = line.left(colon).trimmed();
            const QString v = line.mid(colon + 1).trimmed();
            if (!k.isEmpty()) resp += k.toUtf8() + ": " + v.toUtf8() + "\r\n";
        }
    }
    resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    resp += "Connection: close\r\n\r\n";
    resp += body;

    auto writeNow = [sock = QPointer<QTcpSocket>(socket), resp]() {
        if (!sock) return;
        sock->write(resp);
        sock->disconnectFromHost();
    };

    if (delayMs > 0) QTimer::singleShot(delayMs, this, writeNow);
    else writeNow();
}

QString MockServer::statusReason(int code) {
    switch (code) {
    case 200: return QStringLiteral("OK");
    case 201: return QStringLiteral("Created");
    case 204: return QStringLiteral("No Content");
    case 400: return QStringLiteral("Bad Request");
    case 401: return QStringLiteral("Unauthorized");
    case 403: return QStringLiteral("Forbidden");
    case 404: return QStringLiteral("Not Found");
    case 409: return QStringLiteral("Conflict");
    case 429: return QStringLiteral("Too Many Requests");
    case 500: return QStringLiteral("Internal Server Error");
    case 502: return QStringLiteral("Bad Gateway");
    case 503: return QStringLiteral("Service Unavailable");
    default:  return QStringLiteral("OK");
    }
}

} // namespace core
