#include "core/mqtt_client.hpp"

#include <QDateTime>
#include <QUuid>

namespace core {

namespace mqtt_wire {

QByteArray encodeRemainingLength(int length) {
    QByteArray out;
    int x = length;
    do {
        unsigned char digit = static_cast<unsigned char>(x % 128);
        x /= 128;
        if (x > 0) digit |= 0x80;
        out.append(static_cast<char>(digit));
    } while (x > 0);
    return out;
}

bool decodeRemainingLength(const QByteArray& buf, int offset, int* outLength, int* outBytesUsed) {
    int multiplier = 1;
    int value = 0;
    int idx = offset;
    for (int i = 0; i < 4; ++i) {
        if (idx >= buf.size()) return false;
        const unsigned char b = static_cast<unsigned char>(buf[idx++]);
        value += (b & 0x7F) * multiplier;
        if ((b & 0x80) == 0) {
            if (outLength) *outLength = value;
            if (outBytesUsed) *outBytesUsed = idx - offset;
            return true;
        }
        multiplier *= 128;
    }
    return false;
}

QByteArray encodeUtf8(const QString& s) {
    const QByteArray u = s.toUtf8();
    QByteArray out;
    out.append(static_cast<char>((u.size() >> 8) & 0xFF));
    out.append(static_cast<char>(u.size() & 0xFF));
    out.append(u);
    return out;
}

bool decodeUtf8(const QByteArray& buf, int& pos, int end, QString* out) {
    if (pos + 2 > end) return false;
    const int len = (static_cast<unsigned char>(buf[pos]) << 8) | static_cast<unsigned char>(buf[pos + 1]);
    pos += 2;
    if (pos + len > end) return false;
    if (out) *out = QString::fromUtf8(buf.constData() + pos, len);
    pos += len;
    return true;
}

static QByteArray wrapPacket(quint8 header, const QByteArray& body) {
    QByteArray pkt;
    pkt.append(static_cast<char>(header));
    pkt.append(encodeRemainingLength(body.size()));
    pkt.append(body);
    return pkt;
}

QByteArray encodeConnect(const MqttConnectOptions& opts) {
    QByteArray var;
    var.append(encodeUtf8(QStringLiteral("MQTT")));
    var.append(static_cast<char>(opts.protocolVersion == 5 ? 5 : 4));

    unsigned char flags = 0;
    if (opts.cleanSession) flags |= 0x02;
    if (!opts.username.isEmpty()) flags |= 0x80;
    if (!opts.password.isEmpty()) flags |= 0x40;
    var.append(static_cast<char>(flags));

    var.append(static_cast<char>((opts.keepAliveSec >> 8) & 0xFF));
    var.append(static_cast<char>(opts.keepAliveSec & 0xFF));
    if (opts.protocolVersion == 5) var.append('\x00'); // empty CONNECT properties

    const QString cid = opts.clientId.isEmpty()
        ? (QStringLiteral("apitester-") + QUuid::createUuid().toString(QUuid::Id128).left(8))
        : opts.clientId;
    var.append(encodeUtf8(cid));
    if (!opts.username.isEmpty()) var.append(encodeUtf8(opts.username));
    if (!opts.password.isEmpty()) var.append(encodeUtf8(opts.password));

    return wrapPacket(0x10, var);
}

QByteArray encodeSubscribe(quint16 packetId, const QString& topic, int qos, int protoVer) {
    QByteArray body;
    body.append(static_cast<char>((packetId >> 8) & 0xFF));
    body.append(static_cast<char>(packetId & 0xFF));
    if (protoVer == 5) body.append('\x00'); // empty properties
    body.append(encodeUtf8(topic));
    body.append(static_cast<char>(qBound(0, qos, 2)));
    return wrapPacket(0x82, body);
}

QByteArray encodeUnsubscribe(quint16 packetId, const QString& topic, int protoVer) {
    QByteArray body;
    body.append(static_cast<char>((packetId >> 8) & 0xFF));
    body.append(static_cast<char>(packetId & 0xFF));
    if (protoVer == 5) body.append('\x00');
    body.append(encodeUtf8(topic));
    return wrapPacket(0xA2, body);
}

QByteArray encodePublish(const QString& topic, const QByteArray& payload, int qos, bool retained,
                         quint16 packetId, int protoVer) {
    const int q = qBound(0, qos, 2);
    quint8 header = static_cast<quint8>(0x30 | (q << 1) | (retained ? 0x01 : 0x00));
    QByteArray body;
    body.append(encodeUtf8(topic));
    if (q > 0) {
        body.append(static_cast<char>((packetId >> 8) & 0xFF));
        body.append(static_cast<char>(packetId & 0xFF));
    }
    if (protoVer == 5) body.append('\x00');
    body.append(payload);
    return wrapPacket(header, body);
}

static QByteArray encodeSimpleAck(quint8 header, quint16 packetId, int protoVer) {
    QByteArray body;
    body.append(static_cast<char>((packetId >> 8) & 0xFF));
    body.append(static_cast<char>(packetId & 0xFF));
    if (protoVer == 5) body.append('\x00'); // reason code = Success
    return wrapPacket(header, body);
}

QByteArray encodePubAck(quint16 packetId, int protoVer) { return encodeSimpleAck(0x40, packetId, protoVer); }
QByteArray encodePubRec(quint16 packetId, int protoVer) { return encodeSimpleAck(0x50, packetId, protoVer); }
QByteArray encodePubComp(quint16 packetId, int protoVer) { return encodeSimpleAck(0x70, packetId, protoVer); }

QByteArray encodePingReq() {
    return QByteArray("\xC0\x00", 2);
}

QByteArray encodeDisconnect(int protoVer) {
    if (protoVer == 5) return QByteArray("\xE0\x00", 2);
    return QByteArray("\xE0\x00", 2);
}

bool parsePublish(quint8 headerByte, const QByteArray& body, int protoVer,
                  QString* topicOut, QByteArray* payloadOut, int* qosOut, bool* retainedOut, quint16* packetIdOut) {
    const int qos = (headerByte >> 1) & 0x03;
    const bool retained = (headerByte & 0x01) != 0;
    int pos = 0;
    const int end = body.size();
    QString topic;
    if (!decodeUtf8(body, pos, end, &topic)) return false;

    quint16 pid = 0;
    if (qos > 0) {
        if (pos + 2 > end) return false;
        pid = static_cast<quint16>((static_cast<unsigned char>(body[pos]) << 8) |
                                   static_cast<unsigned char>(body[pos + 1]));
        pos += 2;
    }
    if (protoVer == 5) {
        int propLen = 0, propBytes = 0;
        if (!decodeRemainingLength(body, pos, &propLen, &propBytes)) return false;
        pos += propBytes + propLen;
        if (pos > end) return false;
    }
    if (topicOut) *topicOut = topic;
    if (payloadOut) *payloadOut = body.mid(pos);
    if (qosOut) *qosOut = qos;
    if (retainedOut) *retainedOut = retained;
    if (packetIdOut) *packetIdOut = pid;
    return true;
}

} // namespace mqtt_wire

MqttClient::MqttClient(QObject* parent)
    : QObject(parent), m_keepAlive(new QTimer(this)) {
    qRegisterMetaType<core::MqttMessage>("core::MqttMessage");
    connect(m_keepAlive, &QTimer::timeout, this, &MqttClient::onKeepAlive);
}

MqttClient::~MqttClient() {
    disconnectFromBroker();
}

void MqttClient::cleanupSocket() {
    m_keepAlive->stop();
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    m_rxBuf.clear();
    m_connected = false;
}

void MqttClient::connectToBroker(const MqttConnectOptions& opts) {
    disconnectFromBroker();
    m_opts = opts;
    emit stateChanged(QStringLiteral("Connecting…"), false);

    if (opts.useTls) {
        auto* ssl = new QSslSocket(this);
        if (!opts.verifySsl) ssl->ignoreSslErrors();
        m_socket = ssl;
        connect(ssl, &QSslSocket::encrypted, this, &MqttClient::onConnected);
        connect(ssl, &QSslSocket::readyRead, this, &MqttClient::onReadyRead);
        connect(ssl, &QSslSocket::disconnected, this, &MqttClient::onDisconnected);
        connect(ssl, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) { onSocketError(); });
        if (!opts.verifySsl) {
            connect(ssl, &QSslSocket::sslErrors, ssl, [ssl](const QList<QSslError>&) { ssl->ignoreSslErrors(); });
        }
        ssl->connectToHostEncrypted(opts.host, opts.port);
    } else {
        m_socket = new QTcpSocket(this);
        connect(m_socket, &QTcpSocket::connected, this, &MqttClient::onConnected);
        connect(m_socket, &QTcpSocket::readyRead, this, &MqttClient::onReadyRead);
        connect(m_socket, &QTcpSocket::disconnected, this, &MqttClient::onDisconnected);
        connect(m_socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) { onSocketError(); });
        m_socket->connectToHost(opts.host, opts.port);
    }
}

void MqttClient::disconnectFromBroker() {
    if (m_socket && m_connected) {
        sendRaw(mqtt_wire::encodeDisconnect(m_opts.protocolVersion));
        m_socket->flush();
    }
    const bool was = m_connected || m_socket != nullptr;
    cleanupSocket();
    m_subscriptions.clear();
    if (was) emit stateChanged(QStringLiteral("Disconnected"), false);
}

void MqttClient::onConnected() {
    emit logLine(QStringLiteral("TCP connected — sending MQTT %1 CONNECT…")
        .arg(m_opts.protocolVersion == 5 ? QStringLiteral("5.0") : QStringLiteral("3.1.1")));
    sendRaw(mqtt_wire::encodeConnect(m_opts));
}

void MqttClient::onReadyRead() {
    if (!m_socket) return;
    m_rxBuf.append(m_socket->readAll());
    while (m_rxBuf.size() >= 2) {
        const quint8 header = static_cast<quint8>(m_rxBuf[0]);
        int remLen = 0, used = 0;
        if (!mqtt_wire::decodeRemainingLength(m_rxBuf, 1, &remLen, &used)) return;
        const int total = 1 + used + remLen;
        if (m_rxBuf.size() < total) return;
        const QByteArray body = m_rxBuf.mid(1 + used, remLen);
        m_rxBuf.remove(0, total);
        processPacket(header, body);
    }
}

void MqttClient::processPacket(quint8 header, const QByteArray& body) {
    const quint8 type = header >> 4;
    if (type == 2) { // CONNACK
        const int rc = body.size() >= 2 ? static_cast<unsigned char>(body[1]) : 255;
        if (rc == 0) {
            m_connected = true;
            const int kaMs = qMax(5, static_cast<int>(m_opts.keepAliveSec)) * 1000;
            m_keepAlive->start(kaMs);
            emit stateChanged(QStringLiteral("Connected (%1)").arg(m_opts.protocolVersion == 5 ? QStringLiteral("MQTT 5.0") : QStringLiteral("MQTT 3.1.1")), true);
            emit logLine(QStringLiteral("CONNACK accepted."));
        } else {
            emit errorOccurred(QStringLiteral("Broker rejected CONNECT (code %1)").arg(rc));
            disconnectFromBroker();
        }
    } else if (type == 3) { // PUBLISH
        QString topic;
        QByteArray payload;
        int qos = 0;
        bool retained = false;
        quint16 pid = 0;
        if (mqtt_wire::parsePublish(header, body, m_opts.protocolVersion, &topic, &payload, &qos, &retained, &pid)) {
            if (qos == 1) sendRaw(mqtt_wire::encodePubAck(pid, m_opts.protocolVersion));
            else if (qos == 2) sendRaw(mqtt_wire::encodePubRec(pid, m_opts.protocolVersion));
            MqttMessage msg;
            msg.topic = topic;
            msg.payload = payload;
            msg.qos = qos;
            msg.retained = retained;
            msg.outgoing = false;
            msg.timestampMs = QDateTime::currentMSecsSinceEpoch();
            emit messageReceived(msg);
        }
    } else if (type == 4) { // PUBACK
        emit logLine(QStringLiteral("PUBACK received."));
    } else if (type == 6 && body.size() >= 2) { // PUBREL
        const quint16 pid = static_cast<quint16>((static_cast<unsigned char>(body[0]) << 8) |
                                                 static_cast<unsigned char>(body[1]));
        sendRaw(mqtt_wire::encodePubComp(pid, m_opts.protocolVersion));
    } else if (type == 9) { // SUBACK
        emit logLine(QStringLiteral("SUBACK confirmed."));
    } else if (type == 11) { // UNSUBACK
        emit logLine(QStringLiteral("UNSUBACK confirmed."));
    } else if (type == 13) { // PINGRESP
        // Healthy keep-alive
    }
}

void MqttClient::onDisconnected() {
    cleanupSocket();
    emit stateChanged(QStringLiteral("Disconnected"), false);
}

void MqttClient::onSocketError() {
    if (m_socket) emit errorOccurred(m_socket->errorString());
}

void MqttClient::onKeepAlive() {
    if (m_connected) sendRaw(mqtt_wire::encodePingReq());
}

void MqttClient::sendRaw(const QByteArray& bytes) {
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->write(bytes);
    }
}

bool MqttClient::subscribe(const QString& topic, int qos) {
    if (!m_connected || topic.trimmed().isEmpty()) return false;
    const quint16 pid = m_nextPacketId++;
    sendRaw(mqtt_wire::encodeSubscribe(pid, topic.trimmed(), qos, m_opts.protocolVersion));
    if (!m_subscriptions.contains(topic.trimmed())) m_subscriptions.append(topic.trimmed());
    emit logLine(QStringLiteral("Subscribed → %1 (QoS %2)").arg(topic.trimmed()).arg(qos));
    return true;
}

bool MqttClient::unsubscribe(const QString& topic) {
    if (!m_connected || topic.trimmed().isEmpty()) return false;
    const quint16 pid = m_nextPacketId++;
    sendRaw(mqtt_wire::encodeUnsubscribe(pid, topic.trimmed(), m_opts.protocolVersion));
    m_subscriptions.removeAll(topic.trimmed());
    emit logLine(QStringLiteral("Unsubscribed ← %1").arg(topic.trimmed()));
    return true;
}

bool MqttClient::publish(const QString& topic, const QByteArray& payload, int qos, bool retained) {
    if (!m_connected || topic.trimmed().isEmpty()) return false;
    const quint16 pid = qos > 0 ? m_nextPacketId++ : 0;
    sendRaw(mqtt_wire::encodePublish(topic.trimmed(), payload, qos, retained, pid, m_opts.protocolVersion));
    MqttMessage msg;
    msg.topic = topic.trimmed();
    msg.payload = payload;
    msg.qos = qos;
    msg.retained = retained;
    msg.outgoing = true;
    msg.timestampMs = QDateTime::currentMSecsSinceEpoch();
    emit messageSent(msg);
    return true;
}

} // namespace core
