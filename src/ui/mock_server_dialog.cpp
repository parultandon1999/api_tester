#include "ui/mock_server_dialog.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"
#include "ui/validators.hpp"
#include "ui/dialogs.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

namespace ui {

MockServerDialog::MockServerDialog(core::MockServer* server,
                                   const QList<core::Collection>& collections,
                                   QWidget* parent,
                                   bool dark)
    : QDialog(parent), m_server(server), m_collections(collections), m_dark(dark) {
    setWindowTitle(QStringLiteral("Local Mock Server"));
    configureSubWindow(this, 1040, 660);
    theme::applyNativeWindowStyle(this, dark);

    m_routes = m_server ? m_server->routes() : core::MockServer::loadRoutes();

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    // Top control bar
    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    top->addWidget(new QLabel(QStringLiteral("Port:"), this));
    m_spnPort = new QSpinBox(this);
    m_spnPort->setRange(1024, 65535);
    m_spnPort->setValue(m_server ? m_server->port() : 4010);
    top->addWidget(m_spnPort);

    m_btnToggle = new QPushButton(QStringLiteral("Start Server"), this);
    m_btnToggle->setObjectName(QStringLiteral("primary"));
    m_btnToggle->setFixedWidth(120);
    connect(m_btnToggle, &QPushButton::clicked, this, &MockServerDialog::toggleServer);
    top->addWidget(m_btnToggle);

    m_lblState = new QLabel(this);
    top->addWidget(m_lblState);

    auto* btnCopyUrl = new QPushButton(QStringLiteral("Copy Base URL"), this);
    connect(btnCopyUrl, &QPushButton::clicked, this, [this]() {
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(m_spnPort->value());
        QApplication::clipboard()->setText(url);
        Toast::success(this, QStringLiteral("Copied %1").arg(url));
    });
    top->addWidget(btnCopyUrl);
    top->addStretch(1);

    auto* btnImportCol = new QPushButton(QStringLiteral("Generate from Collection…"), this);
    connect(btnImportCol, &QPushButton::clicked, this, &MockServerDialog::importFromCollection);
    top->addWidget(btnImportCol);
    root->addLayout(top);

    auto* mainSplit = new QSplitter(Qt::Vertical, this);
    auto* upperSplit = new QSplitter(Qt::Horizontal, mainSplit);

    // Left: Route list
    auto* leftPane = new QWidget(upperSplit);
    auto* leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(4);
    auto* rHdr = new QHBoxLayout();
    auto* lblR = new QLabel(QStringLiteral("MOCK ROUTES"), leftPane);
    lblR->setObjectName(QStringLiteral("hint"));
    rHdr->addWidget(lblR, 1);
    auto* btnAdd = new QPushButton(QStringLiteral("+ Add"), leftPane);
    connect(btnAdd, &QPushButton::clicked, this, &MockServerDialog::addRoute);
    auto* btnDel = new QPushButton(QStringLiteral("Delete"), leftPane);
    connect(btnDel, &QPushButton::clicked, this, &MockServerDialog::removeRoute);
    rHdr->addWidget(btnAdd);
    rHdr->addWidget(btnDel);
    leftLay->addLayout(rHdr);

    m_listRoutes = new QListWidget(leftPane);
    m_listRoutes->setFont(theme::monoFont(9));
    connect(m_listRoutes, &QListWidget::currentRowChanged, this, &MockServerDialog::selectRoute);
    leftLay->addWidget(m_listRoutes, 1);

    // Right: Route editor
    auto* rightPane = new QWidget(upperSplit);
    auto* rightLay = new QVBoxLayout(rightPane);
    rightLay->setContentsMargins(8, 0, 0, 0);
    rightLay->setSpacing(6);

    auto* metaRow = new QHBoxLayout();
    m_chkEnabled = new QCheckBox(QStringLiteral("Enabled"), rightPane);
    metaRow->addWidget(m_chkEnabled);
    m_cmbMethod = new QComboBox(rightPane);
    m_cmbMethod->addItems({QStringLiteral("GET"), QStringLiteral("POST"), QStringLiteral("PUT"),
                           QStringLiteral("PATCH"), QStringLiteral("DELETE"), QStringLiteral("ANY")});
    m_cmbMethod->setFixedWidth(92);
    metaRow->addWidget(m_cmbMethod);
    m_txtPath = new QLineEdit(rightPane);
    m_txtPath->setPlaceholderText(QStringLiteral("/api/users/:id  or  /api/*"));
    validate::attach(m_txtPath, [](const QString& s) { return validate::mockPath(s); });
    metaRow->addWidget(m_txtPath, 1);
    rightLay->addLayout(metaRow);

    auto* optRow = new QHBoxLayout();
    optRow->addWidget(new QLabel(QStringLiteral("Status:"), rightPane));
    m_spnStatus = new QSpinBox(rightPane);
    m_spnStatus->setRange(100, 599);
    m_spnStatus->setValue(200);
    optRow->addWidget(m_spnStatus);
    optRow->addWidget(new QLabel(QStringLiteral("Content-Type:"), rightPane));
    m_cmbContentType = new QComboBox(rightPane);
    m_cmbContentType->setEditable(true);
    m_cmbContentType->addItems({QStringLiteral("application/json"), QStringLiteral("text/plain"),
                                QStringLiteral("text/html"), QStringLiteral("application/xml")});
    optRow->addWidget(m_cmbContentType, 1);
    optRow->addWidget(new QLabel(QStringLiteral("Delay:"), rightPane));
    m_spnDelay = new QSpinBox(rightPane);
    m_spnDelay->setRange(0, 10000);
    m_spnDelay->setSingleStep(100);
    m_spnDelay->setSuffix(QStringLiteral(" ms"));
    optRow->addWidget(m_spnDelay);
    rightLay->addLayout(optRow);

    auto* lblBody = new QLabel(QStringLiteral("Response body (supports {{id}} path params, {{$method}}, {{$path}}, {{$timestamp}}, {{$isoTimestamp}}):"), rightPane);
    lblBody->setObjectName(QStringLiteral("hint"));
    rightLay->addWidget(lblBody);
    m_edBody = new CodeEditor(QStringLiteral("json"), rightPane, dark);
    rightLay->addWidget(m_edBody, 1);

    auto* lblHdrs = new QLabel(QStringLiteral("Extra response headers (optional, Key: Value per line):"), rightPane);
    lblHdrs->setObjectName(QStringLiteral("hint"));
    rightLay->addWidget(lblHdrs);
    m_txtHeaders = new QTextEdit(rightPane);
    m_txtHeaders->setMaximumHeight(64);
    m_txtHeaders->setFont(theme::monoFont(9));
    m_txtHeaders->setPlaceholderText(QStringLiteral("X-Mock-Source: local"));
    rightLay->addWidget(m_txtHeaders);

    auto* saveRow = new QHBoxLayout();
    saveRow->addStretch(1);
    auto* btnSave = new QPushButton(QStringLiteral("Save Routes"), rightPane);
    btnSave->setObjectName(QStringLiteral("primary"));
    connect(btnSave, &QPushButton::clicked, this, [this]() {
        saveCurrentEditorToRoute();
        core::MockServer::saveRoutes(m_routes);
        if (m_server) m_server->setRoutes(m_routes);
        loadRouteList();
        Toast::success(this, QStringLiteral("Mock routes saved (%1 routes)").arg(m_routes.size()));
    });
    saveRow->addWidget(btnSave);
    rightLay->addLayout(saveRow);

    upperSplit->addWidget(leftPane);
    upperSplit->addWidget(rightPane);
    upperSplit->setSizes({300, 700});

    // Bottom: Live request log
    auto* logPane = new QWidget(mainSplit);
    auto* logLay = new QVBoxLayout(logPane);
    logLay->setContentsMargins(0, 4, 0, 0);
    auto* logHdr = new QHBoxLayout();
    auto* lblLog = new QLabel(QStringLiteral("LIVE REQUEST LOG"), logPane);
    lblLog->setObjectName(QStringLiteral("hint"));
    logHdr->addWidget(lblLog, 1);
    auto* btnClrLog = new QPushButton(QStringLiteral("Clear Log"), logPane);
    connect(btnClrLog, &QPushButton::clicked, this, [this]() { m_tblLog->setRowCount(0); });
    logHdr->addWidget(btnClrLog);
    logLay->addLayout(logHdr);

    m_tblLog = new QTableWidget(0, 5, logPane);
    m_tblLog->setHorizontalHeaderLabels({QStringLiteral("Time"), QStringLiteral("Method"), QStringLiteral("Path"),
                                         QStringLiteral("Status"), QStringLiteral("Matched Route")});
    m_tblLog->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tblLog->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_tblLog->verticalHeader()->setVisible(false);
    m_tblLog->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tblLog->setSelectionBehavior(QAbstractItemView::SelectRows);
    logLay->addWidget(m_tblLog, 1);

    mainSplit->setSizes({430, 160});
    root->addWidget(mainSplit, 1);

    if (m_server) {
        connect(m_server, &core::MockServer::requestLogged, this, &MockServerDialog::appendLog);
        connect(m_server, &core::MockServer::stateChanged, this, &MockServerDialog::updateServerBadge);
        updateServerBadge(m_server->isRunning(), m_server->port());
    } else {
        updateServerBadge(false, 4010);
    }

    auto commitLive = [this]() {
        if (!m_loading) saveCurrentEditorToRoute();
    };
    connect(m_chkEnabled, &QCheckBox::toggled, this, commitLive);
    connect(m_cmbMethod, &QComboBox::currentTextChanged, this, commitLive);
    connect(m_txtPath, &QLineEdit::editingFinished, this, commitLive);
    connect(m_spnStatus, &QSpinBox::valueChanged, this, commitLive);
    connect(m_cmbContentType, &QComboBox::currentTextChanged, this, commitLive);
    connect(m_spnDelay, &QSpinBox::valueChanged, this, commitLive);

    loadRouteList();
    if (!m_routes.isEmpty()) m_listRoutes->setCurrentRow(0);
}

void MockServerDialog::loadRouteList() {
    m_loading = true;
    const int keep = m_currentRow;
    m_listRoutes->clear();
    for (const auto& r : m_routes) {
        const QString txt = QStringLiteral("%1%2  %3  → %4")
            .arg(r.enabled ? QString() : QStringLiteral("[off] "),
                 r.method.leftJustified(6), r.path, QString::number(r.statusCode));
        auto* it = new QListWidgetItem(txt, m_listRoutes);
        it->setForeground(QColor(r.enabled ? theme::methodColor(r.method, m_dark) : theme::colors(m_dark ? 1 : 0)["text_dim"]));
    }
    m_loading = false;
    if (keep >= 0 && keep < m_routes.size()) m_listRoutes->setCurrentRow(keep);
}

void MockServerDialog::selectRoute(int row) {
    if (!m_loading && m_currentRow >= 0 && m_currentRow < m_routes.size()) {
        saveCurrentEditorToRoute();
    }
    m_currentRow = row;
    if (row < 0 || row >= m_routes.size()) return;
    m_loading = true;
    const auto& r = m_routes[row];
    m_chkEnabled->setChecked(r.enabled);
    m_cmbMethod->setCurrentText(r.method);
    m_txtPath->setText(r.path);
    m_spnStatus->setValue(r.statusCode);
    m_cmbContentType->setCurrentText(r.contentType);
    m_spnDelay->setValue(r.delayMs);
    m_txtHeaders->setPlainText(r.headers);
    m_edBody->setPlainText(r.body);
    m_loading = false;
}

void MockServerDialog::saveCurrentEditorToRoute() {
    if (m_currentRow < 0 || m_currentRow >= m_routes.size()) return;
    auto& r = m_routes[m_currentRow];
    r.enabled = m_chkEnabled->isChecked();
    r.method = m_cmbMethod->currentText().toUpper();
    r.path = m_txtPath->text().trimmed();
    if (!r.path.startsWith(QLatin1Char('/'))) r.path.prepend(QLatin1Char('/'));
    validate::setFieldValid(m_txtPath, validate::mockPath(r.path));
    r.statusCode = m_spnStatus->value();
    r.contentType = m_cmbContentType->currentText().trimmed();
    r.delayMs = m_spnDelay->value();
    r.headers = m_txtHeaders->toPlainText();
    r.body = m_edBody->toPlainText();
    if (r.contentType.contains(QLatin1String("json"), Qt::CaseInsensitive) && !r.body.trimmed().isEmpty()) {
        validate::setFieldValid(m_edBody, validate::jsonText(r.body, true));
    } else {
        validate::setFieldValid(m_edBody, validate::Result::ok());
    }
    if (auto* it = m_listRoutes->item(m_currentRow)) {
        it->setText(QStringLiteral("%1%2  %3  → %4")
            .arg(r.enabled ? QString() : QStringLiteral("[off] "),
                 r.method.leftJustified(6), r.path, QString::number(r.statusCode)));
        it->setForeground(QColor(r.enabled ? theme::methodColor(r.method, m_dark) : theme::colors(m_dark ? 1 : 0)["text_dim"]));
    }
    if (m_server) m_server->setRoutes(m_routes);
}

void MockServerDialog::addRoute() {
    saveCurrentEditorToRoute();
    core::MockRoute r;
    r.method = QStringLiteral("GET");
    r.path = QStringLiteral("/api/resource-%1").arg(m_routes.size() + 1);
    r.body = QStringLiteral("{\n  \"ok\": true\n}");
    m_routes.append(r);
    loadRouteList();
    m_listRoutes->setCurrentRow(m_routes.size() - 1);
    if (m_server) m_server->setRoutes(m_routes);
}

void MockServerDialog::removeRoute() {
    const int row = m_listRoutes->currentRow();
    if (row < 0 || row >= m_routes.size()) return;
    m_routes.removeAt(row);
    m_currentRow = -1;
    loadRouteList();
    if (!m_routes.isEmpty()) m_listRoutes->setCurrentRow(qMin(row, m_routes.size() - 1));
    if (m_server) m_server->setRoutes(m_routes);
}

void MockServerDialog::importFromCollection() {
    if (m_collections.isEmpty()) {
        dialogs::information(this, QStringLiteral("No collections"), QStringLiteral("Create or import a collection first."));
        return;
    }
    QStringList names;
    for (const auto& c : m_collections) names << c.name;
    bool ok = false;
    const QString chosen = dialogs::getItem(this, QStringLiteral("Generate mock routes"),
        QStringLiteral("Collection:"), names, 0, false, &ok);
    if (!ok) return;
    const int ci = names.indexOf(chosen);
    if (ci < 0) return;

    QList<core::RequestItem> items;
    m_collections[ci].collectRequests(items);
    int added = 0;
    for (const auto& req : items) {
        QUrl u(req.url);
        QString p = u.path();
        if (p.isEmpty()) p = QStringLiteral("/");
        core::MockRoute r;
        r.method = req.method.toUpper();
        r.path = p;
        r.statusCode = 200;
        r.body = QStringLiteral("{\n  \"mock\": true,\n  \"endpoint\": \"%1 %2\",\n  \"name\": \"%3\"\n}")
            .arg(r.method, r.path, req.name);
        m_routes.append(r);
        ++added;
    }
    core::MockServer::saveRoutes(m_routes);
    if (m_server) m_server->setRoutes(m_routes);
    loadRouteList();
    Toast::success(this, QStringLiteral("Generated %1 mock route(s) from \"%2\"").arg(added).arg(chosen));
}

void MockServerDialog::toggleServer() {
    if (!m_server) return;
    saveCurrentEditorToRoute();
    core::MockServer::saveRoutes(m_routes);
    m_server->setRoutes(m_routes);
    if (m_server->isRunning()) {
        m_server->stop();
    } else {
        QString err;
        if (!m_server->start(static_cast<quint16>(m_spnPort->value()), &err)) {
            dialogs::warning(this, QStringLiteral("Mock Server Error"), err);
        }
    }
}

void MockServerDialog::updateServerBadge(bool running, quint16 port) {
    const auto c = theme::colors(m_dark ? 1 : 0);
    if (running) {
        m_btnToggle->setText(QStringLiteral("Stop Server"));
        m_btnToggle->setObjectName(QStringLiteral("danger"));
        m_lblState->setText(QStringLiteral("● Running at http://127.0.0.1:%1").arg(port));
        m_lblState->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(c["ok"]));
    } else {
        m_btnToggle->setText(QStringLiteral("Start Server"));
        m_btnToggle->setObjectName(QStringLiteral("primary"));
        m_lblState->setText(QStringLiteral("● Stopped"));
        m_lblState->setStyleSheet(QStringLiteral("color: %1;").arg(c["text_dim"]));
    }
    m_btnToggle->style()->unpolish(m_btnToggle);
    m_btnToggle->style()->polish(m_btnToggle);
    m_spnPort->setEnabled(!running);
}

void MockServerDialog::appendLog(const core::MockLogEntry& e) {
    const int row = 0;
    m_tblLog->insertRow(row);
    m_tblLog->setItem(row, 0, new QTableWidgetItem(e.timestamp));
    auto* mItem = new QTableWidgetItem(e.method);
    mItem->setForeground(QColor(theme::methodColor(e.method, m_dark)));
    m_tblLog->setItem(row, 1, mItem);
    m_tblLog->setItem(row, 2, new QTableWidgetItem(e.path));
    auto* sItem = new QTableWidgetItem(QString::number(e.statusCode));
    sItem->setForeground(QColor(theme::statusColor(e.statusCode, m_dark)));
    m_tblLog->setItem(row, 3, sItem);
    m_tblLog->setItem(row, 4, new QTableWidgetItem(e.matchedRoute));
    while (m_tblLog->rowCount() > 200) m_tblLog->removeRow(m_tblLog->rowCount() - 1);
}

} // namespace ui
