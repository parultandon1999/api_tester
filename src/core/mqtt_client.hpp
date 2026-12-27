#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QSslSocket>
#include <QTimer>

namespace core {

struct MqttConnectOptions {
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 1883;
    bool useTls = false;
    bool verifySsl = true;
    int protocolVersion = 4; // 4 = MQTT 3.1.1, 5 = MQTT 5.0
    QString clientId;
    QString username;
    QString password;
    quint16 keepAliveSec = 30;
    bool cleanSession = true;
};

struct MqttMessage {
    QString topic;
    QByteArray payload;
    int qos = 0;
    bool retained = false;
    bool outgoing = false;
    qint64 timestampMs = 0;
};

// Low-level wire codec helpers (public for deterministic unit tests)
namespace mqtt_wire {
QByteArray encodeRemainingLength(int length);
bool decodeRemainingLength(const QByteArray& buf, int offset, int* outLength, int* outBytesUsed);
QByteArray encodeUtf8(const QString& s);
bool decodeUtf8(const QByteArray& buf, int& pos, int end, QString* out);
QByteArray encodeConnect(const MqttConnectOptions& opts);
QByteArray encodeSubscribe(quint16 packetId, const QString& topic, int qos, int protoVer = 4);
QByteArray encodeUnsubscribe(quint16 packetId, const QString& topic, int protoVer = 4);
QByteArray encodePublish(const QString& topic, const QByteArray& payload, int qos, bool retained,
                         quint16 packetId = 0, int protoVer = 4);
QByteArray encodePubAck(quint16 packetId, int protoVer = 4);
QByteArray encodePubRec(quint16 packetId, int protoVer = 4);
QByteArray encodePubComp(quint16 packetId, int protoVer = 4);
QByteArray encodePingReq();
QByteArray encodeDisconnect(int protoVer = 4);
bool parsePublish(quint8 headerByte, const QByteArray& body, int protoVer,
                  QString* topicOut, QByteArray* payloadOut, int* qosOut, bool* retainedOut, quint16* packetIdOut);
} // namespace mqtt_wire

class MqttClient : public QObject {
    Q_OBJECT
public:
    explicit MqttClient(QObject* parent = nullptr);
    ~MqttClient() override;

    void connectToBroker(const MqttConnectOptions& opts);
    void disconnectFromBroker();
    bool isConnected() const { return m_connected; }
    QStringList subscriptions() const { return m_subscriptions; }

    bool subscribe(const QString& topic, int qos = 0);
    bool unsubscribe(const QString& topic);
    bool publish(const QString& topic, const QByteArray& payload, int qos = 0, bool retained = false);

signals:
    void stateChanged(const QString& stateText, bool connected);
    void messageReceived(const core::MqttMessage& msg);
    void messageSent(const core::MqttMessage& msg);
    void errorOccurred(const QString& error);
    void logLine(const QString& line);

private:
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onSocketError();
    void onKeepAlive();
    void processPacket(quint8 header, const QByteArray& body);
    void sendRaw(const QByteArray& bytes);
    void cleanupSocket();

    QTcpSocket* m_socket = nullptr;
    MqttConnectOptions m_opts;
    QByteArray m_rxBuf;
    bool m_connected = false;
    quint16 m_nextPacketId = 1;
    QStringList m_subscriptions;
    QTimer* m_keepAlive = nullptr;
};

} // namespace core
