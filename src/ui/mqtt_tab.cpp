#include "ui/mqtt_tab.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>

namespace ui {

MqttTab::MqttTab(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    // Top connection bar
    auto* connRow = new QHBoxLayout();
    m_txtHost = new QLineEdit(QStringLiteral("127.0.0.1"), this);
    m_txtHost->setPlaceholderText(QStringLiteral("Broker host (e.g. test.mosquitto.org)"));
    m_spinPort = new QSpinBox(this);
    m_spinPort->setRange(1, 65535);
    m_spinPort->setValue(1883);
    m_cmbProto = new QComboBox(this);
    m_cmbProto->addItem(QStringLiteral("MQTT 3.1.1"), 4);
    m_cmbProto->addItem(QStringLiteral("MQTT 5.0"), 5);
    m_chkTls = new QCheckBox(QStringLiteral("TLS"), this);
    connect(m_chkTls, &QCheckBox::toggled, this, [this](bool on) {
        if (on && m_spinPort->value() == 1883) m_spinPort->setValue(8883);
        else if (!on && m_spinPort->value() == 8883) m_spinPort->setValue(1883);
    });
    m_btnConnect = new QPushButton(QStringLiteral("Connect"), this);
    m_btnConnect->setObjectName(QStringLiteral("primary"));
    connect(m_btnConnect, &QPushButton::clicked, this, &MqttTab::toggleConnect);
    m_lblState = new QLabel(QStringLiteral("Disconnected"), this);
    m_lblState->setProperty("tone", QStringLiteral("dim"));

    connRow->addWidget(new QLabel(QStringLiteral("Host:"), this));
    connRow->addWidget(m_txtHost, 2);
    connRow->addWidget(new QLabel(QStringLiteral("Port:"), this));
    connRow->addWidget(m_spinPort);
    connRow->addWidget(m_cmbProto);
    connRow->addWidget(m_chkTls);
    connRow->addWidget(m_btnConnect);
    connRow->addWidget(m_lblState);
    root->addLayout(connRow);

    // Optional credentials row
    auto* authRow = new QHBoxLayout();
    m_txtClientId = new QLineEdit(this);
    m_txtClientId->setPlaceholderText(QStringLiteral("Client ID (auto if blank)"));
    m_txtUser = new QLineEdit(this);
    m_txtUser->setPlaceholderText(QStringLiteral("Username (optional)"));
    m_txtPass = new QLineEdit(this);
    m_txtPass->setEchoMode(QLineEdit::Password);
    m_txtPass->setPlaceholderText(QStringLiteral("Password (optional)"));
    authRow->addWidget(m_txtClientId, 1);
    authRow->addWidget(m_txtUser, 1);
    authRow->addWidget(m_txtPass, 1);
    root->addLayout(authRow);

    auto* split = new QSplitter(Qt::Horizontal, this);

    // Left: Subscribe + Publish
    auto* leftW = new QWidget(split);
    auto* ll = new QVBoxLayout(leftW);
    ll->setContentsMargins(0, 0, 4, 0);
    ll->setSpacing(6);

    ll->addWidget(new QLabel(QStringLiteral("Subscriptions"), leftW));
    auto* subRow = new QHBoxLayout();
    m_txtSubTopic = new QLineEdit(QStringLiteral("sensors/#"), leftW);
    m_cmbSubQos = new QComboBox(leftW);
    m_cmbSubQos->addItems({QStringLiteral("QoS 0"), QStringLiteral("QoS 1"), QStringLiteral("QoS 2")});
    auto* btnSub = new QPushButton(QStringLiteral("Subscribe"), leftW);
    connect(btnSub, &QPushButton::clicked, this, &MqttTab::doSubscribe);
    subRow->addWidget(m_txtSubTopic, 1);
    subRow->addWidget(m_cmbSubQos);
    subRow->addWidget(btnSub);
    ll->addLayout(subRow);

    m_lstSubs = new QListWidget(leftW);
    m_lstSubs->setMaximumHeight(110);
    auto* btnUnsub = new QPushButton(QStringLiteral("Unsubscribe Selected"), leftW);
    connect(btnUnsub, &QPushButton::clicked, this, [this]() {
        if (auto* it = m_lstSubs->currentItem()) {
            const QString t = it->data(Qt::UserRole).toString();
            m_client.unsubscribe(t);
            delete m_lstSubs->takeItem(m_lstSubs->currentRow());
        }
    });
    ll->addWidget(m_lstSubs);
    ll->addWidget(btnUnsub, 0, Qt::AlignLeft);

    ll->addSpacing(6);
    ll->addWidget(new QLabel(QStringLiteral("Publish Message"), leftW));
    auto* pubRow = new QHBoxLayout();
    m_txtPubTopic = new QLineEdit(QStringLiteral("sensors/temp"), leftW);
    m_cmbPubQos = new QComboBox(leftW);
    m_cmbPubQos->addItems({QStringLiteral("QoS 0"), QStringLiteral("QoS 1"), QStringLiteral("QoS 2")});
    m_chkRetain = new QCheckBox(QStringLiteral("Retain"), leftW);
    pubRow->addWidget(m_txtPubTopic, 1);
    pubRow->addWidget(m_cmbPubQos);
    pubRow->addWidget(m_chkRetain);
    ll->addLayout(pubRow);

    m_txtPayload = new QPlainTextEdit(leftW);
    m_txtPayload->setFont(theme::monoFont(10));
    m_txtPayload->setPlainText(QStringLiteral("{\n  \"temp\": 22.5,\n  \"unit\": \"C\"\n}"));
    ll->addWidget(m_txtPayload, 1);

    auto* btnPub = new QPushButton(QStringLiteral("Publish"), leftW);
    btnPub->setObjectName(QStringLiteral("primary"));
    connect(btnPub, &QPushButton::clicked, this, &MqttTab::doPublish);
    ll->addWidget(btnPub, 0, Qt::AlignRight);

    // Right: Live message log
    auto* rightW = new QWidget(split);
    auto* rl = new QVBoxLayout(rightW);
    rl->setContentsMargins(4, 0, 0, 0);
    auto* logHdr = new QHBoxLayout();
    logHdr->addWidget(new QLabel(QStringLiteral("Message Log"), rightW));
    m_txtFilter = new QLineEdit(rightW);
    m_txtFilter->setPlaceholderText(QStringLiteral("Filter topic or payload…"));
    m_txtFilter->setClearButtonEnabled(true);
    connect(m_txtFilter, &QLineEdit::textChanged, this, [this](const QString& q) {
        const QString needle = q.trimmed().toLower();
        for (int i = 0; i < m_lstLog->count(); ++i) {
            auto* it = m_lstLog->item(i);
            it->setHidden(!needle.isEmpty() && !it->text().toLower().contains(needle));
        }
    });
    auto* btnClear = new QPushButton(QStringLiteral("Clear"), rightW);
    connect(btnClear, &QPushButton::clicked, this, [this]() { m_lstLog->clear(); });
    logHdr->addWidget(m_txtFilter, 1);
    logHdr->addWidget(btnClear);
    rl->addLayout(logHdr);

    m_lstLog = new QListWidget(rightW);
    m_lstLog->setFont(theme::monoFont(9));
    m_lstLog->setWordWrap(true);
    rl->addWidget(m_lstLog, 1);

    split->setSizes({420, 560});
    root->addWidget(split, 1);

    connect(&m_client, &core::MqttClient::stateChanged, this, [this](const QString& text, bool connected) {
        m_lblState->setText(text);
        m_lblState->setProperty("tone", connected ? QStringLiteral("ok") : QStringLiteral("dim"));
        if (auto* st = m_lblState->style()) { st->unpolish(m_lblState); st->polish(m_lblState); }
        m_btnConnect->setText(connected ? QStringLiteral("Disconnect") : QStringLiteral("Connect"));
        if (!connected) m_lstSubs->clear();
        emit titleChanged(this, QStringLiteral("MQTT  ") + m_txtHost->text().trimmed());
    });
    connect(&m_client, &core::MqttClient::messageReceived, this, &MqttTab::appendMessage);
    connect(&m_client, &core::MqttClient::messageSent, this, &MqttTab::appendMessage);
    connect(&m_client, &core::MqttClient::logLine, this, &MqttTab::appendLog);
    connect(&m_client, &core::MqttClient::errorOccurred, this, [this](const QString& err) {
        appendLog(QStringLiteral("ERROR: ") + err);
        Toast::error(this, err);
    });
}

MqttTab::~MqttTab() {
    shutdown();
}

void MqttTab::setDark(bool dark) {
    m_dark = dark;
}

void MqttTab::shutdown() {
    m_client.disconnectFromBroker();
}

void MqttTab::toggleConnect() {
    if (m_client.isConnected()) {
        m_client.disconnectFromBroker();
        return;
    }
    core::MqttConnectOptions opts;
    opts.host = m_txtHost->text().trimmed();
    opts.port = static_cast<quint16>(m_spinPort->value());
    opts.useTls = m_chkTls->isChecked();
    opts.protocolVersion = m_cmbProto->currentData().toInt();
    opts.clientId = m_txtClientId->text().trimmed();
    opts.username = m_txtUser->text();
    opts.password = m_txtPass->text();
    if (opts.host.isEmpty()) {
        Toast::warning(this, QStringLiteral("Enter an MQTT broker host."));
        return;
    }
    m_client.connectToBroker(opts);
}

void MqttTab::doSubscribe() {
    const QString topic = m_txtSubTopic->text().trimmed();
    const int qos = m_cmbSubQos->currentIndex();
    if (m_client.subscribe(topic, qos)) {
        auto* it = new QListWidgetItem(QStringLiteral("%1  (QoS %2)").arg(topic).arg(qos), m_lstSubs);
        it->setData(Qt::UserRole, topic);
    } else {
        Toast::warning(this, QStringLiteral("Connect to a broker first."));
    }
}

void MqttTab::doPublish() {
    const QString topic = m_txtPubTopic->text().trimmed();
    if (!m_client.publish(topic, m_txtPayload->toPlainText().toUtf8(),
                          m_cmbPubQos->currentIndex(), m_chkRetain->isChecked())) {
        Toast::warning(this, QStringLiteral("Connect to a broker first."));
    }
}

void MqttTab::appendMessage(const core::MqttMessage& msg) {
    const auto c = theme::colors(m_dark ? 1 : 0);
    const QString ts = QDateTime::fromMSecsSinceEpoch(msg.timestampMs).toString(QStringLiteral("HH:mm:ss.zzz"));
    const QString dir = msg.outgoing ? QStringLiteral("PUB ↑") : QStringLiteral("SUB ↓");
    const QString flags = QStringLiteral("QoS %1%2").arg(msg.qos).arg(msg.retained ? QStringLiteral(" · RETAIN") : QString());
    auto* it = new QListWidgetItem(QStringLiteral("[%1] %2  %3  (%4)\n%5")
        .arg(ts, dir, msg.topic, flags, QString::fromUtf8(msg.payload)));
    it->setForeground(QColor(msg.outgoing ? c["accent"] : c["ok"]));
    m_lstLog->insertItem(0, it);
}

void MqttTab::appendLog(const QString& line) {
    const auto c = theme::colors(m_dark ? 1 : 0);
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    auto* it = new QListWidgetItem(QStringLiteral("[%1] %2").arg(ts, line));
    it->setForeground(QColor(line.startsWith(QLatin1String("ERROR")) ? c["error"] : c["text_dim"]));
    m_lstLog->insertItem(0, it);
}

} // namespace ui
