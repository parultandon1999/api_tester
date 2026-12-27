#include "ui/websocket_tab.hpp"
#include "core/models.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"
#include "ui/validators.hpp"
#include "ui/dialogs.hpp"

#include <QAction>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QMessageBox>
#include <QNetworkRequest>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

WebSocketTab::WebSocketTab(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    m_ws = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    m_pingTimer = new QTimer(this);
    m_reconnectTimer = new QTimer(this);
    m_reconnectTimer->setSingleShot(true);

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 8, 10, 8);
    lay->setSpacing(8);

    auto* row = new QHBoxLayout();
    row->setSpacing(5);
    m_cmbProtocol = new QComboBox(this);
    m_cmbProtocol->addItems({QStringLiteral("WebSocket"), QStringLiteral("Socket.IO v4")});
    m_cmbProtocol->setFixedWidth(116);
    m_cmbProtocol->setFixedHeight(32);
    m_cmbProtocol->setToolTip(QStringLiteral("Switch between raw WebSocket and Socket.IO v4 framing"));
    connect(m_cmbProtocol, &QComboBox::currentTextChanged, this, [this](const QString& p) {
        const bool sio = (p == QLatin1String("Socket.IO v4"));
        if (m_txtEventName) m_txtEventName->setVisible(sio);
        if (sio && m_txtUrl->text().contains(QLatin1String("echo.websocket.events"))) {
            m_txtUrl->setText(QStringLiteral("ws://localhost:3000/socket.io/"));
        }
    });
    row->addWidget(m_cmbProtocol);

    m_txtUrl = new QLineEdit(QStringLiteral("wss://echo.websocket.events"), this);
    m_txtUrl->setFixedHeight(32);
    m_txtUrl->setPlaceholderText(QStringLiteral("ws://localhost:8080/socket  or  ws://localhost:3000/socket.io/"));
    connect(m_txtUrl, &QLineEdit::returnPressed, this, &WebSocketTab::toggleConnection);
    row->addWidget(m_txtUrl, 1);

    m_btnConnect = new QPushButton(QStringLiteral("Connect"), this);
    m_btnConnect->setObjectName(QStringLiteral("primary"));
    m_btnConnect->setFixedSize(104, 32);
    connect(m_btnConnect, &QPushButton::clicked, this, &WebSocketTab::toggleConnection);
    row->addWidget(m_btnConnect);
    lay->addLayout(row);

    auto* opt = new QHBoxLayout();
    opt->setSpacing(8);
    opt->addWidget(new QLabel(QStringLiteral("Ping every"), this));
    m_spnPing = new QSpinBox(this);
    m_spnPing->setRange(0, 600);
    m_spnPing->setValue(20);
    m_spnPing->setSuffix(QStringLiteral(" s"));
    opt->addWidget(m_spnPing);

    m_chkReconnect = new QCheckBox(QStringLiteral("Auto-reconnect"), this);
    m_chkReconnect->setChecked(true);
    opt->addWidget(m_chkReconnect);

    m_chkPretty = new QCheckBox(QStringLiteral("Pretty JSON"), this);
    m_chkPretty->setChecked(true);
    opt->addWidget(m_chkPretty);

    m_chkScroll = new QCheckBox(QStringLiteral("Auto-scroll"), this);
    m_chkScroll->setChecked(true);
    opt->addWidget(m_chkScroll);

    opt->addStretch(1);
    m_lblLatency = new QLabel(this);
    opt->addWidget(m_lblLatency);
    m_lblStatus = new QLabel(QStringLiteral("Disconnected"), this);
    opt->addWidget(m_lblStatus);
    lay->addLayout(opt);

    auto* extraRow = new QHBoxLayout();
    m_txtSubproto = new QLineEdit(this);
    m_txtSubproto->setPlaceholderText(QStringLiteral("Sub-protocol (optional)"));
    m_txtOnConnect = new QLineEdit(this);
    m_txtOnConnect->setPlaceholderText(QStringLiteral("Send automatically on connect (optional)"));
    extraRow->addWidget(m_txtSubproto, 1);
    extraRow->addWidget(m_txtOnConnect, 2);
    lay->addLayout(extraRow);

    auto* hdrLbl = new QLabel(QStringLiteral("Connect headers (Authorization, Origin, Cookie)"), this);
    hdrLbl->setObjectName(QStringLiteral("hint"));
    lay->addWidget(hdrLbl);
    m_tblHeaders = new KeyValueTable({QStringLiteral("Header"), QStringLiteral("Value")}, this, false, false, dark);
    m_tblHeaders->setMaximumHeight(132);
    lay->addWidget(m_tblHeaders);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    m_listMessages = new QListWidget(splitter);
    m_listMessages->setFont(theme::monoFont(9));
    connect(m_listMessages, &QListWidget::currentRowChanged, this, &WebSocketTab::showMessage);

    m_txtDetail = new QTextEdit(splitter);
    m_txtDetail->setReadOnly(true);
    m_txtDetail->setFont(theme::monoFont(9));
    m_txtDetail->setPlaceholderText(QStringLiteral("Select a message to inspect it."));

    auto* sendPanel = new QWidget(splitter);
    auto* sv = new QVBoxLayout(sendPanel);
    sv->setContentsMargins(0, 0, 0, 0);
    auto* tools = new QHBoxLayout();
    m_cmbFormat = new QComboBox(sendPanel);
    m_cmbFormat->addItems({QStringLiteral("JSON"), QStringLiteral("Text")});
    connect(m_cmbFormat, &QComboBox::currentTextChanged, this, [this](const QString& t) {
        m_edSend->setLanguage(t == QLatin1String("JSON") ? QStringLiteral("json") : QString());
    });
    tools->addWidget(m_cmbFormat);
    auto* bFmt = new QPushButton(QStringLiteral("Format"), sendPanel);
    connect(bFmt, &QPushButton::clicked, this, &WebSocketTab::formatOutgoing);
    tools->addWidget(bFmt);

    tools->addSpacing(8);
    m_txtEventName = new QLineEdit(QStringLiteral("message"), sendPanel);
    m_txtEventName->setPlaceholderText(QStringLiteral("Socket.IO event"));
    m_txtEventName->setFixedWidth(130);
    m_txtEventName->setToolTip(QStringLiteral("Socket.IO event name for emit (42[\"event\", payload])"));
    m_txtEventName->setVisible(false);
    tools->addWidget(m_txtEventName);

    m_cmbTemplates = new QComboBox(sendPanel);
    m_cmbTemplates->setMinimumWidth(140);
    m_cmbTemplates->setToolTip(QStringLiteral("Saved outgoing message templates"));
    connect(m_cmbTemplates, &QComboBox::textActivated, this, [this](const QString& name) {
        if (m_templates.contains(name)) m_edSend->setPlainText(m_templates.value(name));
    });
    tools->addWidget(m_cmbTemplates);
    auto* bSaveTpl = new QPushButton(QStringLiteral("Save template"), sendPanel);
    connect(bSaveTpl, &QPushButton::clicked, this, &WebSocketTab::saveCurrentTemplate);
    tools->addWidget(bSaveTpl);
    auto* bDelTpl = new QPushButton(sendPanel);
    bDelTpl->setIcon(fluentIcon(QStringLiteral("close"), dark, 13));
    bDelTpl->setFixedWidth(28);
    bDelTpl->setToolTip(QStringLiteral("Delete selected template"));
    connect(bDelTpl, &QPushButton::clicked, this, &WebSocketTab::deleteSelectedTemplate);
    tools->addWidget(bDelTpl);

    tools->addStretch(1);
    m_btnSend = new QPushButton(QStringLiteral("Send  (Ctrl+Enter)"), sendPanel);
    m_btnSend->setObjectName(QStringLiteral("primary"));
    m_btnSend->setEnabled(false);
    connect(m_btnSend, &QPushButton::clicked, this, &WebSocketTab::sendMessage);
    tools->addWidget(m_btnSend);
    sv->addLayout(tools);
    m_edSend = new CodeEditor(QStringLiteral("json"), sendPanel, dark);
    m_edSend->setPlaceholderText(QStringLiteral("{\"type\": \"ping\"}"));
    sv->addWidget(m_edSend);
    splitter->setSizes({240, 150, 180});
    lay->addWidget(splitter, 1);

    auto* footer = new QHBoxLayout();
    m_lblStats = new QLabel(QStringLiteral("0 sent · 0 received"), this);
    m_lblStats->setObjectName(QStringLiteral("hint"));
    footer->addWidget(m_lblStats, 1);
    auto* bClr = new QPushButton(QStringLiteral("Clear"), this);
    connect(bClr, &QPushButton::clicked, this, &WebSocketTab::clearLog);
    footer->addWidget(bClr);
    auto* bSave = new QPushButton(QStringLiteral("Save log…"), this);
    connect(bSave, &QPushButton::clicked, this, &WebSocketTab::saveLog);
    footer->addWidget(bSave);
    lay->addLayout(footer);

    // Wire QWebSocket signals
    connect(m_ws, &QWebSocket::connected, this, [this]() {
        m_connected = true;
        m_retries = 0;
        m_connectedAt = core::nowEpochSeconds();
        m_btnConnect->setText(QStringLiteral("Disconnect"));
        m_btnConnect->setObjectName(QStringLiteral("danger"));
        m_btnConnect->style()->unpolish(m_btnConnect);
        m_btnConnect->style()->polish(m_btnConnect);
        m_btnSend->setEnabled(true);
        setStatus(QStringLiteral("Connected"), QStringLiteral("ok"));
        appendLog(QStringLiteral("system"), QStringLiteral("Connected to ") + m_txtUrl->text());
        if (m_spnPing->value() > 0) m_pingTimer->start(m_spnPing->value() * 1000);
        if (!m_txtOnConnect->text().trimmed().isEmpty()) {
            const QString msg = m_txtOnConnect->text();
            m_ws->sendTextMessage(msg);
            ++m_sent;
            appendLog(QStringLiteral("sent"), msg);
            updateStats();
        }
    });
    connect(m_ws, &QWebSocket::disconnected, this, [this]() {
        const bool was = m_connected;
        m_connected = false;
        m_pingTimer->stop();
        m_btnConnect->setText(QStringLiteral("Connect"));
        m_btnConnect->setObjectName(QStringLiteral("primary"));
        m_btnConnect->style()->unpolish(m_btnConnect);
        m_btnConnect->style()->polish(m_btnConnect);
        m_btnSend->setEnabled(false);
        setStatus(QStringLiteral("Disconnected"), QStringLiteral("text_dim"));
        if (was) {
            const double up = core::nowEpochSeconds() - m_connectedAt;
            appendLog(QStringLiteral("system"), QStringLiteral("Connection closed (up %1s)").arg(up, 0, 'f', 1));
        }
        if (!m_manualClose) maybeReconnect();
    });
    connect(m_ws, &QWebSocket::textMessageReceived, this, [this](const QString& msg) {
        ++m_received;
        const bool sio = m_cmbProtocol && m_cmbProtocol->currentText() == QLatin1String("Socket.IO v4");
        if (sio) {
            if (msg == QLatin1String("2")) {
                m_ws->sendTextMessage(QStringLiteral("3")); // Engine.IO ping -> pong
                return;
            }
            if (msg.startsWith(QLatin1Char('0'))) {
                m_ws->sendTextMessage(QStringLiteral("40")); // Connect default Socket.IO namespace
                appendLog(QStringLiteral("system"), QStringLiteral("Socket.IO handshake: ") + msg);
                updateStats();
                return;
            }
            if (msg.startsWith(QLatin1String("40"))) {
                appendLog(QStringLiteral("system"), QStringLiteral("Socket.IO connected to namespace"));
                updateStats();
                return;
            }
            if (msg.startsWith(QLatin1String("42"))) {
                appendLog(QStringLiteral("received"), QStringLiteral("[Socket.IO event] ") + msg.mid(2));
                updateStats();
                return;
            }
        }
        appendLog(QStringLiteral("received"), msg);
        updateStats();
    });
    connect(m_ws, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray& data) {
        ++m_received;
        appendLog(QStringLiteral("received"), QStringLiteral("<binary %1 bytes> %2").arg(data.size()).arg(QString::fromLatin1(data.left(128).toHex())));
        updateStats();
    });
    connect(m_ws, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        appendLog(QStringLiteral("error"), m_ws->errorString());
        setStatus(QStringLiteral("Error"), QStringLiteral("error"));
    });
    connect(m_ws, &QWebSocket::pong, this, [this](quint64 elapsed, const QByteArray&) {
        updateLatencyBadge(elapsed);
    });
    connect(m_pingTimer, &QTimer::timeout, this, [this]() {
        if (m_connected) m_ws->ping();
    });
    connect(m_reconnectTimer, &QTimer::timeout, this, [this]() {
        if (!m_connected && !m_manualClose && m_chkReconnect->isChecked()) connectSocket();
    });

    auto* act = new QAction(this);
    act->setShortcut(QKeySequence(QStringLiteral("Ctrl+Return")));
    act->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(act, &QAction::triggered, this, &WebSocketTab::sendMessage);
    addAction(act);

    loadTemplates();
    updateLatencyBadge(0);
    m_lblLatency->clear();
    m_lblLatency->setStyleSheet({});
    validate::attach(m_txtUrl, [this](const QString& s) {
        if (s.trimmed().isEmpty()) return validate::Result::ok();
        const bool sio = m_cmbProtocol && m_cmbProtocol->currentText() == QLatin1String("Socket.IO v4");
        return validate::wsUrl(s, sio || s.startsWith(QLatin1String("http://")) || s.startsWith(QLatin1String("https://")));
    });
}

WebSocketTab::~WebSocketTab() {
    shutdown();
}

void WebSocketTab::toggleConnection() {
    if (m_connected || m_ws->state() == QAbstractSocket::ConnectingState) {
        m_manualClose = true;
        m_reconnectTimer->stop();
        disconnectSocket();
    } else {
        m_manualClose = false;
        m_retries = 0;
        connectSocket();
    }
}

void WebSocketTab::connectSocket() {
    QString urlStr = m_txtUrl->text().trimmed();
    if (urlStr.isEmpty()) {
        validate::setFieldValid(m_txtUrl, validate::Result::fail(QStringLiteral("Enter a WebSocket URL (ws:// or wss://).")));
        return;
    }
    const bool sio = m_cmbProtocol && m_cmbProtocol->currentText() == QLatin1String("Socket.IO v4");
    const auto vr = validate::wsUrl(urlStr, sio || urlStr.startsWith(QLatin1String("http://")) || urlStr.startsWith(QLatin1String("https://")));
    if (!vr.valid && urlStr.contains(QLatin1String("://"))) {
        validate::setFieldValid(m_txtUrl, vr);
        dialogs::warning(this, QStringLiteral("Invalid WebSocket URL"), vr.message);
        return;
    }
    validate::setFieldValid(m_txtUrl, validate::Result::ok());
    if (!urlStr.startsWith(QLatin1String("ws://")) && !urlStr.startsWith(QLatin1String("wss://"))) {
        if (urlStr.startsWith(QLatin1String("http://"))) urlStr = QStringLiteral("ws://") + urlStr.mid(7);
        else if (urlStr.startsWith(QLatin1String("https://"))) urlStr = QStringLiteral("wss://") + urlStr.mid(8);
        else urlStr = QStringLiteral("ws://") + urlStr;
        const auto afterNorm = validate::wsUrl(urlStr, false);
        if (!afterNorm.valid) {
            validate::setFieldValid(m_txtUrl, afterNorm);
            dialogs::warning(this, QStringLiteral("Invalid WebSocket URL"), afterNorm.message);
            return;
        }
        m_txtUrl->setText(urlStr);
    }

    if (sio && !urlStr.contains(QLatin1String("EIO="))) {
        if (!urlStr.contains(QLatin1String("/socket.io"))) {
            if (!urlStr.endsWith(QLatin1Char('/'))) urlStr += QLatin1Char('/');
            urlStr += QStringLiteral("socket.io/");
        }
        urlStr += (urlStr.contains(QLatin1Char('?')) ? QStringLiteral("&") : QStringLiteral("?")) + QStringLiteral("EIO=4&transport=websocket");
    }
    QNetworkRequest req{QUrl(urlStr)};
    const auto hdrs = m_tblHeaders->toMap();
    for (auto it = hdrs.constBegin(); it != hdrs.constEnd(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    if (!m_txtSubproto->text().trimmed().isEmpty()) {
        req.setRawHeader("Sec-WebSocket-Protocol", m_txtSubproto->text().trimmed().toUtf8());
    }

    setStatus(QStringLiteral("Connecting…"), QStringLiteral("warn"));
    m_btnConnect->setText(QStringLiteral("Cancel"));
    m_ws->open(req);
    const QString host = QUrl(urlStr).host();
    emit titleChanged(this, QStringLiteral("WS  ") + (host.isEmpty() ? urlStr.left(20) : host));
}

void WebSocketTab::disconnectSocket() {
    m_pingTimer->stop();
    m_ws->close();
}

void WebSocketTab::sendMessage() {
    const QString text = m_edSend->toPlainText();
    if (text.trimmed().isEmpty() || !m_connected) return;
    if (m_cmbFormat->currentText() == QLatin1String("JSON")) {
        try { auto parsed = core::OrderedJson::parse(text.toStdString()); Q_UNUSED(parsed); }
        catch (const std::exception& e) {
            dialogs::warning(this, QStringLiteral("Invalid JSON"), QString::fromUtf8(e.what()));
            return;
        }
    }
    const bool sio = m_cmbProtocol && m_cmbProtocol->currentText() == QLatin1String("Socket.IO v4");
    QString wireText = text;
    if (sio && !text.startsWith(QLatin1String("42"))) {
        const QString ev = (m_txtEventName && !m_txtEventName->text().trimmed().isEmpty())
            ? m_txtEventName->text().trimmed() : QStringLiteral("message");
        QString payload = text;
        if (m_cmbFormat->currentText() != QLatin1String("JSON")) {
            payload = QString::fromStdString(core::OrderedJson(text.toStdString()).dump());
        }
        wireText = QStringLiteral("42[%1,%2]")
            .arg(QString::fromStdString(core::OrderedJson(ev.toStdString()).dump()), payload);
    }
    m_ws->sendTextMessage(wireText);
    ++m_sent;
    appendLog(QStringLiteral("sent"), sio ? QStringLiteral("[Socket.IO] ") + wireText : text);
    updateStats();
}

void WebSocketTab::formatOutgoing() {
    try {
        auto j = core::OrderedJson::parse(m_edSend->toPlainText().toStdString());
        m_edSend->setPlainText(QString::fromStdString(j.dump(2)));
    } catch (const std::exception& e) {
        dialogs::warning(this, QStringLiteral("Invalid JSON"), QString::fromUtf8(e.what()));
    }
}

void WebSocketTab::maybeReconnect() {
    if (!m_chkReconnect->isChecked() || m_retries >= 5) return;
    ++m_retries;
    const int delay = std::min(30, 1 << m_retries);
    appendLog(QStringLiteral("system"), QStringLiteral("Reconnecting in %1s (attempt %2/5)…").arg(delay).arg(m_retries));
    m_reconnectTimer->start(delay * 1000);
}

void WebSocketTab::appendLog(const QString& direction, const QString& text) {
    const double ts = core::nowEpochSeconds();
    m_log.append({direction, ts, text});
    QString icon = QStringLiteral("•");
    QString colKey = QStringLiteral("text_dim");
    if (direction == QLatin1String("sent")) { icon = QStringLiteral("▲"); colKey = QStringLiteral("accent"); }
    else if (direction == QLatin1String("received")) { icon = QStringLiteral("▼"); colKey = QStringLiteral("ok"); }
    else if (direction == QLatin1String("error")) { icon = QStringLiteral("✕"); colKey = QStringLiteral("error"); }
    const QString clock = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(ts)).toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    QString preview = text;
    preview.replace(QLatin1Char('\n'), QLatin1Char(' '));
    auto* item = new QListWidgetItem(QStringLiteral("%1 %2  %3").arg(icon, clock, preview.left(110)), m_listMessages);
    item->setForeground(QColor(theme::colors(m_dark ? 1 : 0)[colKey]));
    item->setData(Qt::UserRole, m_log.size() - 1);
    if (m_chkScroll->isChecked()) m_listMessages->scrollToBottom();
}

void WebSocketTab::showMessage(int row) {
    auto* item = m_listMessages->item(row);
    if (!item) return;
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_log.size()) return;
    const auto& e = m_log[idx];
    QString body = e.text;
    if (m_chkPretty->isChecked()) {
        try { body = QString::fromStdString(core::OrderedJson::parse(e.text.toStdString()).dump(2)); }
        catch (...) {}
    }
    const QString clock = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(e.timestamp)).toLocalTime().toString(QStringLiteral("HH:mm:ss"));
    m_txtDetail->setPlainText(QStringLiteral("%1  ·  %2  ·  %3 bytes\n%4\n%5")
        .arg(e.direction.toUpper(), clock).arg(e.text.size()).arg(QString(60, QLatin1Char('-')), body));
}

void WebSocketTab::updateStats() {
    m_lblStats->setText(QStringLiteral("%1 sent · %2 received").arg(m_sent).arg(m_received));
}

void WebSocketTab::setStatus(const QString& text, const QString& colorKey) {
    m_lblStatus->setText(text);
    m_lblStatus->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(theme::colors(m_dark ? 1 : 0)[colorKey]));
}

void WebSocketTab::clearLog() {
    m_log.clear();
    m_listMessages->clear();
    m_txtDetail->clear();
    m_sent = m_received = 0;
    updateStats();
}

void WebSocketTab::saveLog() {
    if (m_log.isEmpty()) return;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save WebSocket log"),
                                                      QStringLiteral("websocket.log"), QStringLiteral("Log (*.log *.txt);;JSON (*.json)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    if (path.endsWith(QLatin1String(".json"))) {
        core::OrderedJson arr = core::OrderedJson::array();
        for (const auto& e : m_log) {
            arr.push_back({{"direction", e.direction.toStdString()}, {"timestamp", e.timestamp}, {"message", e.text.toStdString()}});
        }
        f.write(arr.dump(2).c_str());
    } else {
        QStringList lines;
        for (const auto& e : m_log) {
            lines << QStringLiteral("[%1] %2 %3")
                .arg(QDateTime::fromSecsSinceEpoch(static_cast<qint64>(e.timestamp)).toLocalTime().toString(Qt::ISODate),
                     e.direction.toUpper().leftJustified(8), e.text);
        }
        f.write(lines.join(QLatin1Char('\n')).toUtf8());
    }
}

void WebSocketTab::setDark(bool dark) {
    m_dark = dark;
    m_edSend->setDark(dark);
    m_tblHeaders->setDark(dark);
}

void WebSocketTab::updateLatencyBadge(quint64 ms) {
    const auto c = theme::colors(m_dark ? 1 : 0);
    const QString col = ms < 100 ? c["ok"] : (ms < 300 ? c["warn"] : c["error"]);
    m_lblLatency->setText(QStringLiteral("RTT: %1 ms").arg(ms));
    m_lblLatency->setStyleSheet(
        QStringLiteral("color: %1; border: 1px solid %1; border-radius: 9px; padding: 1px 7px; font-weight: 600; font-size: 11px;")
            .arg(col));
}

void WebSocketTab::loadTemplates() {
    m_templates.clear();
    const QString path = QDir::homePath() + QStringLiteral("/.api_tester/ws_templates.json");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        refreshTemplateCombo();
        return;
    }
    try {
        const auto j = core::OrderedJson::parse(f.readAll().toStdString());
        if (j.is_object()) {
            for (auto it = j.begin(); it != j.end(); ++it) {
                if (it.value().is_string()) {
                    m_templates.insert(QString::fromStdString(it.key()), QString::fromStdString(it.value().get<std::string>()));
                }
            }
        }
    } catch (...) {}
    refreshTemplateCombo();
}

void WebSocketTab::saveTemplates() const {
    const QString dirPath = QDir::homePath() + QStringLiteral("/.api_tester");
    QDir().mkpath(dirPath);
    const QString path = dirPath + QStringLiteral("/ws_templates.json");
    core::OrderedJson j = core::OrderedJson::object();
    for (auto it = m_templates.constBegin(); it != m_templates.constEnd(); ++it) {
        j[it.key().toStdString()] = it.value().toStdString();
    }
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(j.dump(2).c_str());
    }
}

void WebSocketTab::refreshTemplateCombo() {
    if (!m_cmbTemplates) return;
    const QString cur = m_cmbTemplates->currentText();
    m_cmbTemplates->blockSignals(true);
    m_cmbTemplates->clear();
    m_cmbTemplates->addItem(QStringLiteral("Templates…"));
    for (auto it = m_templates.constBegin(); it != m_templates.constEnd(); ++it) {
        m_cmbTemplates->addItem(it.key());
    }
    const int idx = m_cmbTemplates->findText(cur);
    m_cmbTemplates->setCurrentIndex(idx >= 0 ? idx : 0);
    m_cmbTemplates->blockSignals(false);
}

void WebSocketTab::saveCurrentTemplate() {
    const QString body = m_edSend->toPlainText();
    if (body.trimmed().isEmpty()) {
        dialogs::information(this, QStringLiteral("Save template"), QStringLiteral("Enter a message first."));
        return;
    }
    bool ok = false;
    const QString name = dialogs::getText(this, QStringLiteral("Save WebSocket template"),
                                               QStringLiteral("Template name:"), QLineEdit::Normal,
                                               QStringLiteral("Ping"), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    m_templates.insert(name, body);
    saveTemplates();
    refreshTemplateCombo();
    m_cmbTemplates->setCurrentText(name);
}

void WebSocketTab::deleteSelectedTemplate() {
    const QString name = m_cmbTemplates->currentText();
    if (!m_templates.contains(name)) return;
    if (dialogs::question(this, QStringLiteral("Delete template"),
                              QStringLiteral("Delete template \"%1\"?").arg(name)) != QMessageBox::Yes) return;
    m_templates.remove(name);
    saveTemplates();
    refreshTemplateCombo();
}

void WebSocketTab::shutdown() {
    m_manualClose = true;
    m_pingTimer->stop();
    m_reconnectTimer->stop();
    if (m_ws) m_ws->abort();
}

} // namespace ui
