#pragma once

#include "core/models.hpp"

#include <QHostAddress>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

namespace core {

struct MockRoute {
    QString id = newId();
    bool enabled = true;
    QString method = QStringLiteral("GET");       // GET|POST|PUT|PATCH|DELETE|ANY
    QString path = QStringLiteral("/api/hello");  // supports :param and trailing *
    int statusCode = 200;
    QString contentType = QStringLiteral("application/json");
    QString body = QStringLiteral("{\n  \"message\": \"Hello from APITester Mock Server\"\n}");
    QString headers; // "Key: Value" per line
    int delayMs = 0;

    OrderedJson toJson() const;
    static MockRoute fromJson(const OrderedJson& j);
};

struct MockLogEntry {
    QString timestamp;
    QString method;
    QString path;
    int statusCode = 0;
    QString matchedRoute;
};

class MockServer : public QObject {
    Q_OBJECT
public:
    explicit MockServer(QObject* parent = nullptr);
    ~MockServer() override;

    bool start(quint16 port, QString* errorOut = nullptr);
    void stop();
    bool isRunning() const;
    quint16 port() const { return m_port; }

    void setRoutes(const QList<MockRoute>& routes);
    const QList<MockRoute>& routes() const { return m_routes; }

    static QString routesFilePath();
    static QList<MockRoute> loadRoutes();
    static bool saveRoutes(const QList<MockRoute>& routes);

signals:
    void requestLogged(const core::MockLogEntry& entry);
    void stateChanged(bool running, quint16 port);

private:
    void onNewConnection();
    void handleRequest(QTcpSocket* socket, const QByteArray& raw);
    const MockRoute* matchRoute(const QString& method, const QString& path, QMap<QString, QString>* paramsOut) const;
    void sendResponse(QTcpSocket* socket, int status, const QString& contentType,
                      const QByteArray& body, const QString& extraHeaders, int delayMs);
    static QString statusReason(int code);

    QTcpServer* m_server = nullptr;
    quint16 m_port = 4010;
    QList<MockRoute> m_routes;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};

} // namespace core
