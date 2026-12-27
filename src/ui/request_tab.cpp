#include "ui/request_tab.hpp"
#include "core/codegen.hpp"
#include "core/scripts.hpp"
#include "ui/code_dialog.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/jwt_dialog.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"
#include "ui/validators.hpp"
#include "ui/web_runner.hpp"
#include "ui/dialogs.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QRandomGenerator>
#include <QSplitter>
#include <QTcpSocket>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace ui {

RequestTab::RequestTab(core::RequestEngine* engine, QWidget* parent, bool dark, const core::OrderedJson& settings)
    : QWidget(parent), m_engine(engine), m_dark(dark), m_settings(settings) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 4);
    root->setSpacing(6);

    // Signature Postman joined [ GET v | URL... ] pill + [ Send | v ] split button
    // Breadcrumb & inline rename bar above URL bar (Postman style)
    auto* headBar = new QHBoxLayout();
    headBar->setContentsMargins(2, 0, 2, 2);
    headBar->setSpacing(6);
    m_lblBreadcrumb = new QLabel(QStringLiteral("Unsaved request"), this);
    m_lblBreadcrumb->setObjectName(QStringLiteral("hint"));
    headBar->addWidget(m_lblBreadcrumb);

    m_txtReqName = new QLineEdit(QStringLiteral("New Request"), this);
    m_txtReqName->setObjectName(QStringLiteral("reqNameEdit"));
    m_txtReqName->setToolTip(QStringLiteral("Click to rename request"));
    m_txtReqName->setFixedHeight(26);
    connect(m_txtReqName, &QLineEdit::editingFinished, this, [this]() {
        const QString nv = m_txtReqName->text().trimmed();
        if (!nv.isEmpty() && nv != m_itemName) {
            m_itemName = nv;
            markDirty();
            emitTitle();
        }
    });
    headBar->addWidget(m_txtReqName, 1);

    // Split Save button: [ Save | v ]
    auto* saveBox = new QHBoxLayout();
    saveBox->setSpacing(0);
    m_btnSaveReq = new QPushButton(QStringLiteral("Save"), this);
    m_btnSaveReq->setObjectName(QStringLiteral("flat"));
    m_btnSaveReq->setIcon(fluentIcon(QStringLiteral("save"), dark, 13));
    m_btnSaveReq->setFixedHeight(26);
    m_btnSaveReq->setToolTip(QStringLiteral("Save request (Ctrl+S)"));
    connect(m_btnSaveReq, &QPushButton::clicked, this, [this]() { emit saveRequested(this); });
    saveBox->addWidget(m_btnSaveReq);
    m_btnSaveDrop = new QToolButton(this);
    m_btnSaveDrop->setObjectName(QStringLiteral("flat"));
    m_btnSaveDrop->setIcon(QIcon(QStringLiteral(":/icons/arrow_down_%1.png").arg(dark ? QStringLiteral("dark") : QStringLiteral("light"))));
    m_btnSaveDrop->setIconSize(QSize(11, 11));
    m_btnSaveDrop->setFixedSize(22, 26);
    m_btnSaveDrop->setPopupMode(QToolButton::InstantPopup);
    auto* sMenu = new QMenu(m_btnSaveDrop);
    sMenu->addAction(QStringLiteral("Save\tCtrl+S"), [this]() { emit saveRequested(this); });
    sMenu->addAction(QStringLiteral("Save As…"), [this]() { emit saveAsRequested(this); });
    sMenu->addSeparator();
    sMenu->addAction(QStringLiteral("Copy as cURL"), this, &RequestTab::copyAsCurl);
    sMenu->addAction(QStringLiteral("Generate code…\tCtrl+G"), this, &RequestTab::showCodegen);
    m_btnSaveDrop->setMenu(sMenu);
    saveBox->addWidget(m_btnSaveDrop);
    headBar->addLayout(saveBox);
    root->addLayout(headBar);

    auto* urlRow = new QHBoxLayout();
    urlRow->setSpacing(8);

    auto* urlPill = new QWidget(this);
    urlPill->setObjectName(QStringLiteral("urlPill"));
    urlPill->setAttribute(Qt::WA_StyledBackground, true);
    urlPill->setFixedHeight(36);
    auto* pillLay = new QHBoxLayout(urlPill);
    pillLay->setContentsMargins(2, 1, 6, 1);
    pillLay->setSpacing(0);

    m_cmbMethod = new QComboBox(urlPill);
    m_cmbMethod->addItems({QStringLiteral("GET"), QStringLiteral("POST"), QStringLiteral("PUT"),
                           QStringLiteral("PATCH"), QStringLiteral("DELETE"), QStringLiteral("HEAD"),
                           QStringLiteral("OPTIONS"), QStringLiteral("TRACE")});
    m_cmbMethod->setFixedSize(96, 32);
    auto styleMethod = [this]() {
        const QString col = theme::methodColor(m_cmbMethod->currentText(), m_dark);
        m_cmbMethod->setStyleSheet(QStringLiteral("QComboBox { color: %1; font-weight: 700; }").arg(col));
    };
    connect(m_cmbMethod, &QComboBox::currentTextChanged, this, [this, styleMethod](const QString& m) {
        styleMethod();
        if ((m == QLatin1String("POST") || m == QLatin1String("PUT") || m == QLatin1String("PATCH")) &&
            m_cmbBodyType->currentText() == QLatin1String("none")) {
            m_cmbBodyType->setCurrentText(QStringLiteral("json"));
        }
        emitTitle();
    });
    styleMethod();
    pillLay->addWidget(m_cmbMethod);

    auto* div = new QFrame(urlPill);
    div->setObjectName(QStringLiteral("pillDivider"));
    div->setFrameShape(QFrame::VLine);
    div->setFixedWidth(1);
    pillLay->addWidget(div);

    m_txtUrl = new VarLineEdit(urlPill);
    m_txtUrl->setDark(dark);
    m_txtUrl->setLookupFn([this](const QString& varName) { return resolver().lookup(varName); });
    connect(m_txtUrl, &VarLineEdit::variableEdited, this, [this](const QString& name, const QString& val) {
        m_env.insert(name, val);
        emit envVarsUpdated(m_env);
        updateResolvedHint();
        updateVarPreviews();
        Toast::success(this, QStringLiteral("Updated {{%1}} in active environment").arg(name));
    });
    m_txtUrl->setPlaceholderText(QStringLiteral("Enter URL or paste text"));
    m_txtUrl->setFont(theme::monoFont(10));
    m_txtUrl->setFixedHeight(32);
    m_txtUrl->setClearButtonEnabled(true);
    connect(m_txtUrl, &QLineEdit::returnPressed, this, &RequestTab::sendRequest);
    connect(m_txtUrl, &QLineEdit::textChanged, this, [this](const QString&) {
        updateResolvedHint();
        emitTitle();
    });
    pillLay->addWidget(m_txtUrl, 1);
    urlRow->addWidget(urlPill, 1);

    // Split Send button: [ Send | v ]
    auto* sendBox = new QHBoxLayout();
    sendBox->setSpacing(0);
    m_btnSend = new QPushButton(QStringLiteral("Send"), this);
    m_btnSend->setObjectName(QStringLiteral("sendMain"));
    m_btnSend->setFixedSize(78, 36);
    m_btnSend->setToolTip(QStringLiteral("Send request (Ctrl+Enter)"));
    connect(m_btnSend, &QPushButton::clicked, this, &RequestTab::sendRequest);
    sendBox->addWidget(m_btnSend);

    auto* btnSendDrop = new QToolButton(this);
    btnSendDrop->setObjectName(QStringLiteral("sendDrop"));
    btnSendDrop->setIcon(fluentIcon(QStringLiteral("chevron-down"), true, 12, QColor(Qt::white)));
    btnSendDrop->setIconSize(QSize(12, 12));
    btnSendDrop->setFixedSize(26, 36);
    btnSendDrop->setPopupMode(QToolButton::InstantPopup);
    btnSendDrop->setToolTip(QStringLiteral("More request actions"));
    auto* menu = new QMenu(btnSendDrop);
    menu->addAction(QStringLiteral("Save request\tCtrl+S"), [this]() { emit saveRequested(this); });
    menu->addAction(QStringLiteral("Generate code…\tCtrl+G"), this, &RequestTab::showCodegen);
    menu->addSeparator();
    menu->addAction(QStringLiteral("Extract ?query from URL"), this, &RequestTab::syncUrlToParams);
    menu->addAction(QStringLiteral("Import cURL…"), this, &RequestTab::importCurl);
    menu->addAction(QStringLiteral("Copy as cURL"), this, &RequestTab::copyAsCurl);
    menu->addSeparator();
    menu->addAction(QStringLiteral("Format JSON body"), this, &RequestTab::formatBody);
    menu->addAction(QStringLiteral("Minify JSON body"), this, &RequestTab::minifyBody);
    menu->addSeparator();
    menu->addAction(QStringLiteral("Clear response"), [this]() { m_respViewer->clear(); });
    btnSendDrop->setMenu(menu);
    sendBox->addWidget(btnSendDrop);
    urlRow->addLayout(sendBox);

    m_btnCancel = new QPushButton(QStringLiteral("Cancel"), this);
    m_btnCancel->setObjectName(QStringLiteral("danger"));
    m_btnCancel->setFixedSize(84, 36);
    m_btnCancel->setVisible(false);
    connect(m_btnCancel, &QPushButton::clicked, this, &RequestTab::cancelRequest);
    urlRow->addWidget(m_btnCancel);
    root->addLayout(urlRow);

    m_lblResolved = new QLabel(this);
    m_lblResolved->setVisible(false);
    root->addWidget(m_lblResolved);

    // Smart assistant bar: context-aware one-click fixes (e.g., missing Content-Type for JSON/XML/GraphQL)
    m_smartBar = new QWidget(this);
    auto* smLay = new QHBoxLayout(m_smartBar);
    smLay->setContentsMargins(8, 3, 8, 3);
    smLay->setSpacing(8);
    m_lblSmartHint = new QLabel(m_smartBar);
    m_lblSmartHint->setObjectName(QStringLiteral("hint"));
    smLay->addWidget(m_lblSmartHint, 1);
    m_btnSmartFix = new QPushButton(QStringLiteral("Add header"), m_smartBar);
    m_btnSmartFix->setObjectName(QStringLiteral("flat"));
    m_btnSmartFix->setFixedHeight(22);
    connect(m_btnSmartFix, &QPushButton::clicked, this, [this]() {
        if (!m_smartFixCt.isEmpty()) {
            ensureContentType(m_smartFixCt);
            updateSmartHint();
            updateTabBadges();
            Toast::success(this, QStringLiteral("Added Content-Type: %1").arg(m_smartFixCt));
        }
    });
    smLay->addWidget(m_btnSmartFix);
    m_smartBar->setVisible(false);
    root->addWidget(m_smartBar);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);
    m_progress->setFixedHeight(3);
    m_progress->setTextVisible(false);
    m_progress->setVisible(false);
    root->addWidget(m_progress);

    m_splitter = new QSplitter(
        core::jStr(m_settings, "layout_orientation", QStringLiteral("vertical")) == QLatin1String("horizontal")
            ? Qt::Horizontal : Qt::Vertical,
        this);
    m_reqTabs = new QTabWidget(m_splitter);
    m_reqTabs->setDocumentMode(true);
    m_reqTabs->setUsesScrollButtons(true);
    m_reqTabs->setElideMode(Qt::ElideRight);
    m_reqTabs->tabBar()->setDrawBase(false);

    m_tblParams = new KeyValueTable({QStringLiteral("Key"), QStringLiteral("Value"), QStringLiteral("Description")}, m_reqTabs, false, false, dark);
    connect(m_tblParams, &KeyValueTable::changed, this, [this]() { updateResolvedHint(); markDirty(); });
    m_reqTabs->addTab(m_tblParams, QStringLiteral("Params"));

    m_tblHeaders = new KeyValueTable({QStringLiteral("Key"), QStringLiteral("Value"), QStringLiteral("Description")}, m_reqTabs, false, false, dark, commonHeaders());
    m_reqTabs->addTab(m_tblHeaders, QStringLiteral("Headers"));

    m_reqTabs->addTab(buildBodyTab(), QStringLiteral("Body"));
    m_reqTabs->addTab(buildAuthTab(), QStringLiteral("Auth"));
    m_reqTabs->addTab(buildScriptsTab(), QStringLiteral("Scripts"));
    m_reqTabs->addTab(buildSettingsTab(), QStringLiteral("Settings"));
    m_reqTabs->addTab(buildDocsTab(), QStringLiteral("Docs"));

    m_respViewer = new ResponseViewer(m_splitter, dark);
    connect(m_respViewer, &ResponseViewer::snapshotsChanged, this, &RequestTab::snapshotsChanged);
    connect(m_respViewer, &ResponseViewer::setVarRequested, this, [this](const QString& name, const QString& value, const QString& path, bool isGlobal) {
        if (isGlobal) {
            m_globals.insert(name, value);
            emit globalsUpdated(m_globals);
            Toast::success(this, QStringLiteral("Saved global {{%1}} from %2").arg(name, path));
        } else {
            m_env.insert(name, value);
            emit envVarsUpdated(m_env);
            Toast::success(this, QStringLiteral("Saved env var {{%1}} from %2").arg(name, path));
        }
        updateResolvedHint();
        updateVarPreviews();
    });
    m_splitter->setSizes(m_splitter->orientation() == Qt::Horizontal ? QList<int>{560, 560} : QList<int>{320, 410});
    m_splitter->setStretchFactor(1, 1);
    root->addWidget(m_splitter, 1);

    // Engine signals (filtered strictly by m_pendingId)
    connect(m_engine, &core::RequestEngine::progress, this, [this](const QString& rid, qint64 bytes) {
        if (rid == m_pendingId) m_respViewer->setSending(bytes);
    });
    connect(m_engine, &core::RequestEngine::streamChunk, this, [this](const QString& rid, const QString& chunk) {
        if (rid == m_pendingId) m_respViewer->appendStreamChunk(chunk);
    });
    connect(m_engine, &core::RequestEngine::finished, this, [this](const QString& rid, core::ResponseData resp) {
        if (rid != m_pendingId) return;
        m_pendingId.clear();
        setSending(false);

        const QString fullTests = (!m_inherited.testsChain.trimmed().isEmpty()
            ? (m_inherited.testsChain + QStringLiteral("\n;\n") + m_edTests->toPlainText())
            : m_edTests->toPlainText());
        if (!fullTests.trimmed().isEmpty() && resp.error.isEmpty()) {
            const auto req = buildRequest(true);
            const auto sr = core::runTestScript(
                fullTests, req, resp, m_env, m_globals,
                core::jDouble(m_settings, "script_timeout", 5.0));
            resp.testResults = sr.tests;
            resp.testDetails = sr.details;
            resp.visualizerHtml = sr.visualizerHtml;
            resp.scriptLogs.append(sr.logs);
            if (!sr.error.isEmpty()) resp.scriptLogs.append(sr.error);
            if (sr.environment != m_env) {
                m_env = sr.environment;
                emit envVarsUpdated(m_env);
                updateResolvedHint();
            }
            if (sr.globals != m_globals) {
                m_globals = sr.globals;
                emit globalsUpdated(m_globals);
                updateResolvedHint();
            }
            if (m_engine) {
                if (sr.cookiesCleared) m_engine->clearCookies();
                for (const auto& name : sr.cookiesRemoved) m_engine->removeCookie({}, name);
                const QString host = QUrl(req.url).host().toLower();
                for (auto it = sr.cookies.constBegin(); it != sr.cookies.constEnd(); ++it) {
                    if (resp.cookies.value(it.key()) != it.value()) {
                        core::CookieItem ci;
                        ci.name = it.key();
                        ci.value = it.value();
                        ci.domain = host;
                        ci.path = QStringLiteral("/");
                        m_engine->upsertCookie(ci);
                    }
                }
            }
        }
        m_respViewer->showResponse(resp);
        emit wireLogReady(m_lastReq, resp);
        emit responseReceived(this, resp);
    });

    for (const char* seq : {"Ctrl+Return", "Ctrl+Enter"}) {
        auto* a = new QAction(this);
        a->setShortcut(QKeySequence(QLatin1String(seq)));
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, &RequestTab::sendRequest);
        addAction(a);
    }
    auto* aEsc = new QAction(this);
    aEsc->setShortcut(QKeySequence(Qt::Key_Escape));
    aEsc->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(aEsc, &QAction::triggered, this, &RequestTab::cancelRequest);
    addAction(aEsc);

    wireDirtyTracking();
    onBodyTypeChanged(QStringLiteral("none"));
    onAuthChanged(QStringLiteral("none"));
    updateVarPreviews();
    markClean();
}

QWidget* RequestTab::buildBodyTab() {
    auto* w = new QWidget();
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(4);

    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel(QStringLiteral("Type:"), w));
    m_cmbBodyType = new QComboBox(w);
    m_cmbBodyType->addItems({QStringLiteral("none"), QStringLiteral("json"), QStringLiteral("raw"),
                             QStringLiteral("x-www-form-urlencoded"), QStringLiteral("form-data"),
                             QStringLiteral("graphql"), QStringLiteral("binary")});
    m_cmbBodyType->setFixedWidth(190);
    connect(m_cmbBodyType, &QComboBox::currentTextChanged, this, &RequestTab::onBodyTypeChanged);
    row->addWidget(m_cmbBodyType);

    m_btnFormat = new QPushButton(QStringLiteral("Format"), w);
    connect(m_btnFormat, &QPushButton::clicked, this, &RequestTab::formatBody);
    m_btnMinify = new QPushButton(QStringLiteral("Minify"), w);
    connect(m_btnMinify, &QPushButton::clicked, this, &RequestTab::minifyBody);
    m_btnPickBinary = new QPushButton(QStringLiteral("Choose file…"), w);
    connect(m_btnPickBinary, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Choose binary body file"));
        if (!p.isEmpty()) {
            m_binaryPath = p;
            m_lblBinary->setText(p);
            m_lblBodyHint->setText(QStringLiteral("Sending file: ") + p);
            markDirty();
        }
    });
    m_lblBinary = new QLabel(w);
    row->addWidget(m_btnFormat);
    row->addWidget(m_btnMinify);
    row->addWidget(m_btnPickBinary);
    row->addWidget(m_lblBinary, 1);
    row->addStretch();
    lay->addLayout(row);

    m_gqlWidget = new QWidget(w);
    auto* gl = new QVBoxLayout(m_gqlWidget);
    gl->setContentsMargins(0, 0, 0, 0);
    auto* gqlHdr = new QHBoxLayout();
    gqlHdr->addWidget(new QLabel(QStringLiteral("Query"), m_gqlWidget));
    gqlHdr->addStretch();
    auto* btnIntrospect = new QPushButton(QStringLiteral("Introspect Schema"), m_gqlWidget);
    btnIntrospect->setToolTip(QStringLiteral("Fetch the GraphQL schema from this endpoint and browse types/fields/docs"));
    connect(btnIntrospect, &QPushButton::clicked, this, &RequestTab::introspectGraphQlSchema);
    gqlHdr->addWidget(btnIntrospect);
    gl->addLayout(gqlHdr);
    m_edGqlQuery = new EditorPane(QStringLiteral("graphql"), m_gqlWidget, m_dark, 10, false);
    m_edGqlQuery->setPlaceholderText(QStringLiteral("query GetUser($id: ID!) { user(id: $id) { name email } }"));
    gl->addWidget(m_edGqlQuery, 3);
    gl->addWidget(new QLabel(QStringLiteral("Variables (JSON)"), m_gqlWidget));
    m_edGqlVars = new EditorPane(QStringLiteral("json"), m_gqlWidget, m_dark, 10, false);
    m_edGqlVars->setPlaceholderText(QStringLiteral("{\"id\": \"1\"}"));
    gl->addWidget(m_edGqlVars, 1);
    lay->addWidget(m_gqlWidget, 1);

    m_tblForm = new KeyValueTable({QStringLiteral("Key"), QStringLiteral("Value"), QStringLiteral("Description")}, w, true, false, m_dark);
    lay->addWidget(m_tblForm, 1);

    m_edBody = new EditorPane(QStringLiteral("json"), w, m_dark, 10, true);
    m_edBody->setPlaceholderText(QStringLiteral("{\n  \"name\": \"Ada\"\n}"));
    lay->addWidget(m_edBody, 1);

    m_lblBodyHint = new QLabel(QStringLiteral("This request has no body. Pick a type above to add one."), w);
    m_lblBodyHint->setAlignment(Qt::AlignCenter);
    m_lblBodyHint->setObjectName(QStringLiteral("hint"));
    lay->addWidget(m_lblBodyHint, 1);
    return w;
}

QWidget* RequestTab::buildAuthTab() {
    auto* w = new QWidget();
    m_authForm = new QFormLayout(w);
    m_authForm->setContentsMargins(10, 10, 10, 10);
    m_authForm->setSpacing(7);

    m_cmbAuth = new QComboBox(w);
    m_cmbAuth->addItems({QStringLiteral("inherit"), QStringLiteral("none"), QStringLiteral("bearer"), QStringLiteral("basic"),
                         QStringLiteral("digest"), QStringLiteral("api-key"), QStringLiteral("ntlm"),
                         QStringLiteral("aws-sigv4"), QStringLiteral("oauth1"), QStringLiteral("oauth2")});
    m_cmbAuth->setFixedWidth(190);
    connect(m_cmbAuth, &QComboBox::currentTextChanged, this, &RequestTab::onAuthChanged);
    m_authForm->addRow(QStringLiteral("Type:"), m_cmbAuth);

    m_rowToken = new QWidget(w);
    auto* tr = new QHBoxLayout(m_rowToken);
    tr->setContentsMargins(0, 0, 0, 0);
    m_txtToken = new QLineEdit(m_rowToken);
    m_txtToken->setPlaceholderText(QStringLiteral("Token or {{token}}"));
    m_txtToken->setEchoMode(QLineEdit::Password);
    auto* btnShow = new QPushButton(QStringLiteral("Show"), m_rowToken);
    btnShow->setCheckable(true);
    connect(btnShow, &QPushButton::toggled, this, [this](bool on) {
        m_txtToken->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });
    auto* btnJwt = new QPushButton(QStringLiteral("JWT Tool…"), m_rowToken);
    btnJwt->setToolTip(QStringLiteral("Decode, verify, or build a signed JWT (HS256/HS384/HS512)"));
    connect(btnJwt, &QPushButton::clicked, this, [this]() {
        JwtDialog dlg(m_txtToken->text(), this, m_dark);
        if (dlg.exec() == QDialog::Accepted && !dlg.resultToken().isEmpty()) {
            m_txtToken->setText(dlg.resultToken());
            markDirty();
        }
    });
    tr->addWidget(m_txtToken, 1);
    tr->addWidget(btnShow);
    tr->addWidget(btnJwt);
    m_authForm->addRow(QStringLiteral("Token:"), m_rowToken);

    m_txtUser = new QLineEdit(w);
    m_txtPass = new QLineEdit(w);
    m_txtPass->setEchoMode(QLineEdit::Password);
    m_authForm->addRow(QStringLiteral("Username:"), m_txtUser);
    m_authForm->addRow(QStringLiteral("Password:"), m_txtPass);

    m_txtKeyName = new QLineEdit(QStringLiteral("X-API-Key"), w);
    m_txtKeyValue = new QLineEdit(w);
    m_cmbKeyIn = new QComboBox(w);
    m_cmbKeyIn->addItems({QStringLiteral("header"), QStringLiteral("query")});
    m_authForm->addRow(QStringLiteral("Key name:"), m_txtKeyName);
    m_authForm->addRow(QStringLiteral("Key value:"), m_txtKeyValue);
    m_authForm->addRow(QStringLiteral("Add to:"), m_cmbKeyIn);

    m_txtAwsKey = new QLineEdit(w);
    m_txtAwsSecret = new QLineEdit(w);
    m_txtAwsSecret->setEchoMode(QLineEdit::Password);
    m_txtAwsRegion = new QLineEdit(QStringLiteral("us-east-1"), w);
    m_txtAwsService = new QLineEdit(QStringLiteral("execute-api"), w);
    m_txtAwsToken = new QLineEdit(w);
    m_authForm->addRow(QStringLiteral("Access Key:"), m_txtAwsKey);
    m_authForm->addRow(QStringLiteral("Secret Key:"), m_txtAwsSecret);
    m_authForm->addRow(QStringLiteral("Region:"), m_txtAwsRegion);
    m_authForm->addRow(QStringLiteral("Service:"), m_txtAwsService);
    m_authForm->addRow(QStringLiteral("Session Token:"), m_txtAwsToken);

    // OAuth 1.0 (RFC 5849)
    m_txtOauth1ConsumerKey = new QLineEdit(w);
    m_txtOauth1ConsumerSecret = new QLineEdit(w);
    m_txtOauth1ConsumerSecret->setEchoMode(QLineEdit::Password);
    m_txtOauth1Token = new QLineEdit(w);
    m_txtOauth1TokenSecret = new QLineEdit(w);
    m_txtOauth1TokenSecret->setEchoMode(QLineEdit::Password);
    m_cmbOauth1SigMethod = new QComboBox(w);
    m_cmbOauth1SigMethod->addItems({QStringLiteral("HMAC-SHA256"), QStringLiteral("HMAC-SHA1"), QStringLiteral("PLAINTEXT")});
    m_cmbOauth1AddTo = new QComboBox(w);
    m_cmbOauth1AddTo->addItems({QStringLiteral("header"), QStringLiteral("query")});
    m_txtOauth1Realm = new QLineEdit(w);
    m_txtOauth1Realm->setPlaceholderText(QStringLiteral("Optional realm"));
    m_authForm->addRow(QStringLiteral("Consumer Key:"), m_txtOauth1ConsumerKey);
    m_authForm->addRow(QStringLiteral("Consumer Secret:"), m_txtOauth1ConsumerSecret);
    m_authForm->addRow(QStringLiteral("Access Token:"), m_txtOauth1Token);
    m_authForm->addRow(QStringLiteral("Token Secret:"), m_txtOauth1TokenSecret);
    m_authForm->addRow(QStringLiteral("Signature Method:"), m_cmbOauth1SigMethod);
    m_authForm->addRow(QStringLiteral("Add Auth To:"), m_cmbOauth1AddTo);
    m_authForm->addRow(QStringLiteral("Realm:"), m_txtOauth1Realm);

    m_txtOauthAuthUrl = new QLineEdit(w);
    m_txtOauthAuthUrl->setPlaceholderText(QStringLiteral("https://auth.example.com/oauth/authorize"));
    m_txtOauthUrl = new QLineEdit(w);
    m_txtOauthUrl->setPlaceholderText(QStringLiteral("https://auth.example.com/oauth/token"));
    m_txtOauthClientId = new QLineEdit(w);
    m_txtOauthSecret = new QLineEdit(w);
    m_txtOauthSecret->setEchoMode(QLineEdit::Password);
    m_txtOauthScope = new QLineEdit(w);
    m_cmbOauthGrant = new QComboBox(w);
    m_cmbOauthGrant->addItems({QStringLiteral("client_credentials"), QStringLiteral("password"),
                               QStringLiteral("authorization_code_pkce")});
    connect(m_cmbOauthGrant, &QComboBox::currentTextChanged, this, [this](const QString&) {
        if (m_cmbAuth->currentText() == QLatin1String("oauth2")) {
            onAuthChanged(QStringLiteral("oauth2"));
        }
    });
    m_chkOauthWebView = new QCheckBox(QStringLiteral("Use built-in WebView2 login window (auto-closes on callback)"), w);
    m_chkOauthWebView->setChecked(webRunnerAvailable());
    m_chkOauthWebView->setEnabled(webRunnerAvailable());
    m_btnFetchOauth = new QPushButton(QStringLiteral("Fetch Access Token → Bearer"), w);
    m_btnFetchOauth->setObjectName(QStringLiteral("primary"));
    connect(m_btnFetchOauth, &QPushButton::clicked, this, &RequestTab::fetchOAuthToken);
    m_authForm->addRow(QStringLiteral("Auth URL:"), m_txtOauthAuthUrl);
    m_authForm->addRow(QStringLiteral("Token URL:"), m_txtOauthUrl);
    m_authForm->addRow(QStringLiteral("Grant type:"), m_cmbOauthGrant);
    m_authForm->addRow(QStringLiteral("Client ID:"), m_txtOauthClientId);
    m_authForm->addRow(QStringLiteral("Client Secret:"), m_txtOauthSecret);
    m_authForm->addRow(QStringLiteral("Scope:"), m_txtOauthScope);
    m_authForm->addRow(QString(), m_chkOauthWebView);
    m_authForm->addRow(QString(), m_btnFetchOauth);

    m_lblAuthHint = new QLabel(w);
    m_lblAuthHint->setWordWrap(true);
    m_lblAuthHint->setObjectName(QStringLiteral("hint"));
    m_authForm->addRow(QString(), m_lblAuthHint);
    return w;
}

QWidget* RequestTab::buildScriptsTab() {
    auto* w = new QWidget();
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(4, 4, 4, 4);
    auto* splitter = new QSplitter(Qt::Vertical, w);

    auto* top = new QWidget(splitter);
    auto* tl = new QVBoxLayout(top);
    tl->setContentsMargins(0, 0, 0, 0);
    auto* h1 = new QHBoxLayout();
    h1->addWidget(new QLabel(QStringLiteral("Pre-request script (JS pm.*)"), top));
    h1->addStretch();
    auto styleSnipBtn = [this](QToolButton* b) {
        b->setObjectName(QStringLiteral("snipMenuBtn"));
        b->setText(QStringLiteral("Snippets"));
        b->setIcon(QIcon(QStringLiteral(":/icons/arrow_down_%1.png").arg(m_dark ? QStringLiteral("dark") : QStringLiteral("light"))));
        b->setIconSize(QSize(11, 11));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setLayoutDirection(Qt::RightToLeft);
        b->setPopupMode(QToolButton::InstantPopup);
    };
    auto* bPreSnip = new QToolButton(top);
    styleSnipBtn(bPreSnip);
    auto* mPre = new QMenu(bPreSnip);
    mPre->setLayoutDirection(Qt::LeftToRight);
    for (const auto& [label, code] : core::preRequestSnippets()) {
        mPre->addAction(label, [this, code]() { m_edPrereq->editor()->insertPlainText(code); });
    }
    bPreSnip->setMenu(mPre);
    h1->addWidget(bPreSnip);
    auto* bEx1 = new QPushButton(QStringLiteral("Example"), top);
    connect(bEx1, &QPushButton::clicked, this, [this]() { m_edPrereq->setPlainText(core::preRequestExample()); });
    h1->addWidget(bEx1);
    tl->addLayout(h1);
    m_edPrereq = new EditorPane(QStringLiteral("javascript"), top, m_dark, 10, false);
    m_edPrereq->setPlaceholderText(core::preRequestExample());
    tl->addWidget(m_edPrereq);

    auto* bot = new QWidget(splitter);
    auto* bl = new QVBoxLayout(bot);
    bl->setContentsMargins(0, 0, 0, 0);
    auto* h2 = new QHBoxLayout();
    h2->addWidget(new QLabel(QStringLiteral("Tests (JS pm.*)"), bot));
    h2->addStretch();
    auto* bTestSnip = new QToolButton(bot);
    styleSnipBtn(bTestSnip);
    auto* mTest = new QMenu(bTestSnip);
    mTest->setLayoutDirection(Qt::LeftToRight);
    for (const auto& [label, code] : core::testSnippets()) {
        mTest->addAction(label, [this, code]() { m_edTests->editor()->insertPlainText(code); });
    }
    bTestSnip->setMenu(mTest);
    h2->addWidget(bTestSnip);
    auto* bEx2 = new QPushButton(QStringLiteral("Example"), bot);
    connect(bEx2, &QPushButton::clicked, this, [this]() { m_edTests->setPlainText(core::testExample()); });
    h2->addWidget(bEx2);
    bl->addLayout(h2);
    m_edTests = new EditorPane(QStringLiteral("javascript"), bot, m_dark, 10, false);
    m_edTests->setPlaceholderText(core::testExample());
    bl->addWidget(m_edTests);

    splitter->setSizes({200, 260});
    lay->addWidget(splitter);
    return w;
}

QWidget* RequestTab::buildSettingsTab() {
    auto* w = new QWidget();
    auto* form = new QFormLayout(w);
    form->setContentsMargins(10, 10, 10, 10);
    form->setSpacing(7);

    m_spinTimeout = new QSpinBox(w);
    m_spinTimeout->setRange(1, 3600);
    m_spinTimeout->setValue(core::jInt(m_settings, "timeout", 30));
    m_spinTimeout->setSuffix(QStringLiteral(" s"));
    form->addRow(QStringLiteral("Timeout:"), m_spinTimeout);

    m_spinRetries = new QSpinBox(w);
    m_spinRetries->setRange(0, 10);
    m_spinRetries->setValue(core::jInt(m_settings, "max_retries", 0));
    form->addRow(QStringLiteral("Retries:"), m_spinRetries);

    m_chkRedirects = new QCheckBox(QStringLiteral("Follow redirects"), w);
    m_chkRedirects->setChecked(core::jBool(m_settings, "follow_redirects", true));
    form->addRow(QString(), m_chkRedirects);

    m_chkSsl = new QCheckBox(QStringLiteral("Verify TLS certificates"), w);
    m_chkSsl->setChecked(core::jBool(m_settings, "verify_ssl", true));
    form->addRow(QString(), m_chkSsl);

    m_chkHttp2 = new QCheckBox(QStringLiteral("Enable HTTP/2"), w);
    m_chkHttp2->setChecked(core::jBool(m_settings, "http2", true));
    form->addRow(QString(), m_chkHttp2);

    m_chkHttp3 = new QCheckBox(QStringLiteral("Enable HTTP/3 (QUIC, falls back if unsupported by server)"), w);
    m_chkHttp3->setChecked(core::jBool(m_settings, "http3", false));
    form->addRow(QString(), m_chkHttp3);

    m_chkCookies = new QCheckBox(QStringLiteral("Send and store cookies from the shared jar"), w);
    m_chkCookies->setChecked(core::jBool(m_settings, "send_cookies", true));
    form->addRow(QString(), m_chkCookies);

    m_chkStreamSse = new QCheckBox(QStringLiteral("Stream SSE chunks live into Stream tab"), w);
    form->addRow(QString(), m_chkStreamSse);

    m_txtProxy = new QLineEdit(core::jStr(m_settings, "proxy"), w);
    m_txtProxy->setPlaceholderText(QStringLiteral("http://127.0.0.1:8080"));
    validate::attach(m_txtProxy, [](const QString& s) { return validate::proxyUrl(s); });
    form->addRow(QStringLiteral("Proxy:"), m_txtProxy);

    auto mkFilePickerRow = [&](const QString& placeholder, const QString& filter, QLineEdit** outEdit) {
        auto* row = new QHBoxLayout();
        auto* ed = new QLineEdit(w);
        ed->setPlaceholderText(placeholder);
        validate::attach(ed, [](const QString& s) { return validate::filePath(s, true, false); });
        auto* btn = new QPushButton(QStringLiteral("Browse…"), w);
        connect(btn, &QPushButton::clicked, this, [this, ed, filter]() {
            const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Select Certificate / Key"), {}, filter);
            if (!p.isEmpty()) ed->setText(p);
        });
        row->addWidget(ed, 1);
        row->addWidget(btn);
        *outEdit = ed;
        return row;
    };
    form->addRow(new QLabel(QStringLiteral("<b>Client Certificates (mTLS)</b>"), w));
    form->addRow(QStringLiteral("Client Cert:"), mkFilePickerRow(QStringLiteral("cert.pem / cert.crt / cert.pfx"),
                 QStringLiteral("Certificates (*.pem *.crt *.cer *.pfx *.p12);;All files (*)"), &m_txtClientCert));
    form->addRow(QStringLiteral("Private Key:"), mkFilePickerRow(QStringLiteral("key.pem / client.key (leave empty for .pfx)"),
                 QStringLiteral("Keys (*.key *.pem);;All files (*)"), &m_txtClientKey));
    m_txtClientPass = new QLineEdit(w);
    m_txtClientPass->setEchoMode(QLineEdit::Password);
    m_txtClientPass->setPlaceholderText(QStringLiteral("Optional passphrase"));
    form->addRow(QStringLiteral("Passphrase:"), m_txtClientPass);
    form->addRow(QStringLiteral("CA Bundle:"), mkFilePickerRow(QStringLiteral("Custom CA .pem / .crt (optional)"),
                 QStringLiteral("Certificates (*.pem *.crt *.cer);;All files (*)"), &m_txtCaCert));
    return w;
}

QWidget* RequestTab::buildDocsTab() {
    auto* w = new QWidget();
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->addWidget(new QLabel(QStringLiteral("Notes for this request (saved with the collection)"), w));
    m_edDocs = new EditorPane(QString(), w, m_dark, 10, false);
    m_edDocs->setPlaceholderText(QStringLiteral("Endpoint documentation, required parameters, notes…"));
    lay->addWidget(m_edDocs, 1);
    return w;
}

void RequestTab::wireDirtyTracking() {
    for (QLineEdit* w : {static_cast<QLineEdit*>(m_txtUrl), m_txtToken, m_txtUser, m_txtPass, m_txtKeyName, m_txtKeyValue, m_txtProxy,
                    m_txtAwsKey, m_txtAwsSecret, m_txtAwsRegion, m_txtAwsService, m_txtAwsToken,
                    m_txtOauthAuthUrl, m_txtOauthUrl, m_txtOauthClientId, m_txtOauthSecret, m_txtOauthScope}) {
        connect(w, &QLineEdit::textChanged, this, [this]() { markDirty(); updateVarPreviews(); });
    }
    for (auto* c : {m_cmbMethod, m_cmbBodyType, m_cmbAuth, m_cmbKeyIn, m_cmbOauthGrant}) {
        connect(c, &QComboBox::currentTextChanged, this, [this]() { markDirty(); });
    }
    for (auto* chk : {m_chkRedirects, m_chkSsl, m_chkHttp2, m_chkHttp3, m_chkCookies, m_chkStreamSse}) {
        connect(chk, &QCheckBox::toggled, this, [this]() { markDirty(); });
    }
    for (auto* sp : {m_spinTimeout, m_spinRetries}) {
        connect(sp, qOverload<int>(&QSpinBox::valueChanged), this, [this]() { markDirty(); });
    }
    connect(m_tblHeaders, &KeyValueTable::changed, this, [this]() { updateTabBadges(); updateSmartHint(); markDirty(); });
    connect(m_tblForm, &KeyValueTable::changed, this, [this]() { updateTabBadges(); markDirty(); });
    for (auto* ed : allEditors()) connect(ed, &EditorPane::textChanged, this, [this]() { updateTabBadges(); updateSmartHint(); markDirty(); });
}

void RequestTab::updateTabBadges() {
    if (!m_reqTabs) return;
    int pCount = 0;
    for (const auto& i : m_tblParams->items(false)) if (i.enabled && !i.key.isEmpty()) ++pCount;
    int hCount = 0;
    for (const auto& i : m_tblHeaders->items(false)) if (i.enabled && !i.key.isEmpty()) ++hCount;
    const QString bType = m_cmbBodyType ? m_cmbBodyType->currentText() : QString();
    const bool hasBody = (bType != QLatin1String("none")) && (
        (bType == QLatin1String("binary") && !m_binaryPath.isEmpty()) ||
        (bType == QLatin1String("graphql") && m_edGqlQuery && !m_edGqlQuery->toPlainText().trimmed().isEmpty()) ||
        (m_edBody && !m_edBody->toPlainText().trimmed().isEmpty()) ||
        (m_tblForm && !m_tblForm->items(false).isEmpty())
    );
    const bool hasAuth = m_cmbAuth && m_cmbAuth->currentText() != QLatin1String("none");
    const bool hasScripts = (m_edPrereq && !m_edPrereq->toPlainText().trimmed().isEmpty()) ||
                            (m_edTests && !m_edTests->toPlainText().trimmed().isEmpty());
    const bool hasDocs = m_edDocs && !m_edDocs->toPlainText().trimmed().isEmpty();

    m_reqTabs->setTabText(0, pCount > 0 ? QStringLiteral("Params (%1)").arg(pCount) : QStringLiteral("Params"));
    m_reqTabs->setTabText(1, hCount > 0 ? QStringLiteral("Headers (%1)").arg(hCount) : QStringLiteral("Headers"));
    m_reqTabs->setTabText(2, hasBody ? QStringLiteral("Body •") : QStringLiteral("Body"));
    m_reqTabs->setTabText(3, hasAuth ? QStringLiteral("Auth •") : QStringLiteral("Auth"));
    m_reqTabs->setTabText(4, hasScripts ? QStringLiteral("Scripts •") : QStringLiteral("Scripts"));
    m_reqTabs->setTabText(6, hasDocs ? QStringLiteral("Docs •") : QStringLiteral("Docs"));
}

void RequestTab::updateSmartHint() {
    if (!m_smartBar || !m_cmbBodyType || !m_tblHeaders) return;
    const QString bt = m_cmbBodyType->currentText();
    QString wantedCt;
    QString reason;
    if (bt == QLatin1String("json") || (bt == QLatin1String("raw") && m_edBody && m_edBody->toPlainText().trimmed().startsWith(QLatin1Char('{')))) {
        wantedCt = QStringLiteral("application/json");
        reason = QStringLiteral("Body looks like JSON, but no Content-Type header is set.");
    } else if (bt == QLatin1String("xml")) {
        wantedCt = QStringLiteral("application/xml");
        reason = QStringLiteral("Body type is XML, but no Content-Type header is set.");
    } else if (bt == QLatin1String("graphql")) {
        wantedCt = QStringLiteral("application/json");
        reason = QStringLiteral("GraphQL requests typically require Content-Type: application/json.");
    }
    bool hasCt = false;
    if (!wantedCt.isEmpty()) {
        for (const auto& h : m_tblHeaders->items(false)) {
            if (h.enabled && h.key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) { hasCt = true; break; }
        }
    }
    if (!wantedCt.isEmpty() && !hasCt) {
        m_smartFixCt = wantedCt;
        m_lblSmartHint->setText(reason);
        m_btnSmartFix->setText(QStringLiteral("Add Content-Type: %1").arg(wantedCt));
        m_smartBar->setVisible(true);
    } else {
        m_smartFixCt.clear();
        m_smartBar->setVisible(false);
    }
}

void RequestTab::markDirty() {
    updateTabBadges();
    updateSmartHint();
    if (m_loading || m_dirty) return;
    m_dirty = true;
    emit dirtyChanged(this, true);
    emitTitle();
}

void RequestTab::markClean() {
    m_dirty = false;
    updateTabBadges();
    updateSmartHint();
    emit dirtyChanged(this, false);
    emitTitle();
}

void RequestTab::emitTitle() {
    QString base = m_itemName;
    if (base.isEmpty() || base == QLatin1String("New Request")) {
        base = m_txtUrl->text().trimmed();
        if (base.isEmpty()) base = QStringLiteral("New Request");
    }
    static const QRegularExpression reLeadMethod(QStringLiteral(R"(^(GET|POST|PUT|PATCH|DELETE|HEAD|OPTIONS|TRACE)\s+)"));
    base.remove(reLeadMethod);
    if (base.startsWith(QLatin1String("http://"))) base.remove(0, 7);
    if (base.startsWith(QLatin1String("https://"))) base.remove(0, 8);
    QString label = m_cmbMethod->currentText() + QStringLiteral("  ") + base.left(28);
    if (m_dirty) label += QStringLiteral(" ●");
    emit titleChanged(this, label);
}

void RequestTab::syncUrlToParams() {
    const QString text = m_txtUrl->text();
    const int q = text.indexOf(QLatin1Char('?'));
    if (q < 0) return;
    const QString base = text.left(q);
    const QString queryStr = text.mid(q + 1);
    if (queryStr.isEmpty()) return;

    QUrlQuery query(queryStr);
    const auto pairs = query.queryItems(QUrl::FullyDecoded);
    if (pairs.isEmpty()) return;

    m_loading = true;
    auto list = m_tblParams->items();
    for (const auto& [k, v] : pairs) {
        bool updated = false;
        for (auto& kv : list) {
            if (kv.key == k) { kv.value = v; updated = true; break; }
        }
        if (!updated) list.append({k, v, true, {}, QStringLiteral("text"), false});
    }
    m_tblParams->setItems(list);
    m_txtUrl->setText(base);
    m_loading = false;
    markDirty();
}

void RequestTab::onBodyTypeChanged(const QString& kind) {
    const bool isGql = (kind == QLatin1String("graphql"));
    const bool isForm = (kind == QLatin1String("form-data") || kind == QLatin1String("x-www-form-urlencoded"));
    const bool isBinary = (kind == QLatin1String("binary"));
    const bool isText = (kind == QLatin1String("json") || kind == QLatin1String("raw"));

    m_gqlWidget->setVisible(isGql);
    m_tblForm->setVisible(isForm);
    m_edBody->setVisible(isText);
    m_lblBodyHint->setVisible(kind == QLatin1String("none") || isBinary);
    m_btnPickBinary->setVisible(isBinary);
    m_lblBinary->setVisible(isBinary);
    m_btnFormat->setEnabled(kind == QLatin1String("json"));
    m_btnMinify->setEnabled(kind == QLatin1String("json"));

    if (isBinary) m_lblBodyHint->setText(m_binaryPath.isEmpty() ? QStringLiteral("Choose a file to send as the raw body.") : (QStringLiteral("Sending file: ") + m_binaryPath));
    else if (kind == QLatin1String("none")) m_lblBodyHint->setText(QStringLiteral("This request has no body. Pick a type above to add one."));

    m_edBody->setLanguage(kind == QLatin1String("json") ? QStringLiteral("json") : QString());
    if (kind == QLatin1String("json") || isGql) ensureContentType(QStringLiteral("application/json"));
    else if (kind == QLatin1String("x-www-form-urlencoded")) ensureContentType(QStringLiteral("application/x-www-form-urlencoded"));
    markDirty();
}

void RequestTab::ensureContentType(const QString& value) {
    auto list = m_tblHeaders->items();
    for (const auto& kv : list) {
        if (kv.key.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) return;
    }
    list.append({QStringLiteral("Content-Type"), value, true, {}, QStringLiteral("text"), false});
    m_loading = true;
    m_tblHeaders->setItems(list);
    m_loading = false;
}

void RequestTab::onAuthChanged(const QString& kind) {
    auto show = [&](QWidget* w, bool vis) {
        w->setVisible(vis);
        if (auto* lbl = m_authForm->labelForField(w)) lbl->setVisible(vis);
    };
    show(m_rowToken, kind == QLatin1String("bearer"));
    const bool userPass = (kind == QLatin1String("basic") || kind == QLatin1String("digest") ||
                           kind == QLatin1String("ntlm") ||
                           (kind == QLatin1String("oauth2") && m_cmbOauthGrant->currentText() == QLatin1String("password")));
    show(m_txtUser, userPass);
    show(m_txtPass, userPass);
    show(m_txtKeyName, kind == QLatin1String("api-key"));
    show(m_txtKeyValue, kind == QLatin1String("api-key"));
    show(m_cmbKeyIn, kind == QLatin1String("api-key"));
    const bool aws = (kind == QLatin1String("aws-sigv4"));
    show(m_txtAwsKey, aws); show(m_txtAwsSecret, aws); show(m_txtAwsRegion, aws);
    show(m_txtAwsService, aws); show(m_txtAwsToken, aws);
    const bool oauth1 = (kind == QLatin1String("oauth1"));
    show(m_txtOauth1ConsumerKey, oauth1); show(m_txtOauth1ConsumerSecret, oauth1);
    show(m_txtOauth1Token, oauth1); show(m_txtOauth1TokenSecret, oauth1);
    show(m_cmbOauth1SigMethod, oauth1); show(m_cmbOauth1AddTo, oauth1); show(m_txtOauth1Realm, oauth1);
    const bool oauth = (kind == QLatin1String("oauth2"));
    const bool pkce = oauth && m_cmbOauthGrant->currentText() == QLatin1String("authorization_code_pkce");
    show(m_txtOauthAuthUrl, pkce);
    show(m_chkOauthWebView, pkce);
    show(m_txtOauthUrl, oauth); show(m_cmbOauthGrant, oauth);
    show(m_txtOauthClientId, oauth); show(m_txtOauthSecret, oauth);
    show(m_txtOauthScope, oauth); show(m_btnFetchOauth, oauth);

    if (kind == QLatin1String("bearer")) m_lblAuthHint->setText(QStringLiteral("Sent as Authorization: Bearer <token>. Supports {{token}}."));
    else if (kind == QLatin1String("basic")) m_lblAuthHint->setText(QStringLiteral("HTTP Basic Authentication via libcurl."));
    else if (kind == QLatin1String("digest")) m_lblAuthHint->setText(QStringLiteral("HTTP Digest challenge/response via libcurl."));
    else if (kind == QLatin1String("ntlm")) m_lblAuthHint->setText(QStringLiteral("NTLM Authentication via libcurl."));
    else if (kind == QLatin1String("aws-sigv4")) m_lblAuthHint->setText(QStringLiteral("Signs requests natively using libcurl CURLOPT_AWS_SIGV4."));
    else if (oauth1) m_lblAuthHint->setText(QStringLiteral("Signs requests per RFC 5849 (OAuth 1.0) using HMAC-SHA256, HMAC-SHA1, or PLAINTEXT."));
    else if (pkce) m_lblAuthHint->setText(QStringLiteral("Opens your browser for Authorization Code + PKCE login, captures http://127.0.0.1:<port>/callback, and exchanges the code for a Bearer token."));
    else if (kind == QLatin1String("oauth2")) m_lblAuthHint->setText(QStringLiteral("Click Fetch Access Token to retrieve a token and switch to Bearer auth."));
    else if (kind == QLatin1String("api-key")) m_lblAuthHint->setText(QStringLiteral("Adds key as header or query parameter."));
    else if (kind == QLatin1String("inherit")) {
        m_lblAuthHint->setText(!m_inherited.authSourceLabel.isEmpty()
            ? QStringLiteral("Inheriting %1 auth from %2").arg(m_inherited.authType, m_inherited.authSourceLabel)
            : QStringLiteral("No parent auth configured (request will send without auth)."));
    }
    else m_lblAuthHint->setText(QStringLiteral("No authentication is applied."));
    markDirty();
}

void RequestTab::cleanupOAuthServer() {
    if (m_oauthDialog) {
        m_oauthDialog->close();
        m_oauthDialog->deleteLater();
        m_oauthDialog = nullptr;
    }
    if (m_oauthTimeout) {
        m_oauthTimeout->stop();
        m_oauthTimeout->deleteLater();
        m_oauthTimeout = nullptr;
    }
    if (m_oauthServer) {
        m_oauthServer->close();
        m_oauthServer->deleteLater();
        m_oauthServer = nullptr;
    }
    if (m_btnFetchOauth) {
        m_btnFetchOauth->setEnabled(true);
        m_btnFetchOauth->setText(QStringLiteral("Fetch Access Token → Bearer"));
    }
}

void RequestTab::fetchOAuthToken() {
    auto r = resolver();
    const QString url = r.resolve(m_txtOauthUrl->text().trimmed());
    if (url.isEmpty()) { dialogs::warning(this, QStringLiteral("OAuth 2.0"), QStringLiteral("Enter a Token URL first.")); return; }

    const QString cid = r.resolve(m_txtOauthClientId->text());
    const QString csec = r.resolve(m_txtOauthSecret->text());
    const QString scope = r.resolve(m_txtOauthScope->text());
    const QString grant = m_cmbOauthGrant->currentText();
    const bool ssl = m_chkSsl->isChecked();
    const QString proxy = r.resolve(m_txtProxy->text().trimmed());

    if (grant == QLatin1String("authorization_code_pkce")) {
        const QString authUrl = r.resolve(m_txtOauthAuthUrl->text().trimmed());
        if (authUrl.isEmpty()) {
            dialogs::warning(this, QStringLiteral("OAuth 2.0 PKCE"), QStringLiteral("Enter an Auth URL first."));
            return;
        }
        startOAuthPkceFlow(authUrl, url, cid, csec, scope, ssl, proxy);
        return;
    }

    m_btnFetchOauth->setEnabled(false);
    m_btnFetchOauth->setText(QStringLiteral("Fetching…"));

    const QString user = r.resolve(m_txtUser->text());
    const QString pass = r.resolve(m_txtPass->text());

    auto* future = new QFutureWatcher<QPair<QString, QString>>(this);
    connect(future, &QFutureWatcher<QPair<QString, QString>>::finished, this, [this, future]() {
        const auto [token, err] = future->result();
        future->deleteLater();
        m_btnFetchOauth->setEnabled(true);
        m_btnFetchOauth->setText(QStringLiteral("Fetch Access Token → Bearer"));
        if (!err.isEmpty()) {
            dialogs::warning(this, QStringLiteral("OAuth 2.0 failed"), err);
            return;
        }
        m_txtToken->setText(token);
        m_cmbAuth->setCurrentText(QStringLiteral("bearer"));
        Toast::success(this, QStringLiteral("OAuth 2.0 access token fetched and applied as Bearer token."));
    });
    future->setFuture(QtConcurrent::run([this, url, cid, csec, scope, grant, user, pass, ssl, proxy]() {
        return m_engine->fetchOAuth2Token(url, cid, csec, scope, grant, user, pass, ssl, proxy);
    }));
}

void RequestTab::startOAuthPkceFlow(const QString& authUrl, const QString& tokenUrl,
                                    const QString& clientId, const QString& clientSecret,
                                    const QString& scope, bool ssl, const QString& proxy) {
    cleanupOAuthServer();

    auto randomBase64Url = [](int byteCount) {
        QByteArray buf(byteCount, Qt::Uninitialized);
        for (int i = 0; i < byteCount; ++i) {
            buf[i] = static_cast<char>(QRandomGenerator::system()->generate() & 0xFF);
        }
        return QString::fromLatin1(buf.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    };

    const QString verifier = randomBase64Url(48); // 64 base64url chars
    const QString challenge = QString::fromLatin1(
        QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)
            .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    const QString state = randomBase64Url(24);

    m_oauthServer = new QTcpServer(this);
    if (!m_oauthServer->listen(QHostAddress::LocalHost, 0)) {
        const QString err = m_oauthServer->errorString();
        cleanupOAuthServer();
        dialogs::warning(this, QStringLiteral("OAuth 2.0 PKCE"),
                             QStringLiteral("Could not start local callback server: ") + err);
        return;
    }

    const quint16 port = m_oauthServer->serverPort();
    const QString redirectUri = QStringLiteral("http://127.0.0.1:%1/callback").arg(port);

    QUrl u(authUrl);
    QUrlQuery q(u);
    q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    q.addQueryItem(QStringLiteral("client_id"), clientId);
    q.addQueryItem(QStringLiteral("redirect_uri"), redirectUri);
    q.addQueryItem(QStringLiteral("code_challenge"), challenge);
    q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    q.addQueryItem(QStringLiteral("state"), state);
    if (!scope.trimmed().isEmpty()) q.addQueryItem(QStringLiteral("scope"), scope.trimmed());
    u.setQuery(q);

    m_btnFetchOauth->setEnabled(false);
    m_btnFetchOauth->setText(QStringLiteral("Waiting for browser login…"));

    m_oauthTimeout = new QTimer(this);
    m_oauthTimeout->setSingleShot(true);
    connect(m_oauthTimeout, &QTimer::timeout, this, [this]() {
        cleanupOAuthServer();
        dialogs::warning(this, QStringLiteral("OAuth 2.0 PKCE"),
                             QStringLiteral("Timed out waiting for browser authorization callback (120 s)."));
    });
    m_oauthTimeout->start(120000);

    connect(m_oauthServer, &QTcpServer::newConnection, this,
            [this, state, redirectUri, verifier, tokenUrl, clientId, clientSecret, ssl, proxy]() {
        while (m_oauthServer && m_oauthServer->hasPendingConnections()) {
            QTcpSocket* sock = m_oauthServer->nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, this,
                    [this, sock, state, redirectUri, verifier, tokenUrl, clientId, clientSecret, ssl, proxy]() {
                const QByteArray raw = sock->readAll();
                const int lineEnd = raw.indexOf("\r\n");
                const QString reqLine = QString::fromLatin1(lineEnd >= 0 ? raw.left(lineEnd) : raw);
                const QStringList parts = reqLine.split(QLatin1Char(' '));
                if (parts.size() < 2) { sock->disconnectFromHost(); sock->deleteLater(); return; }

                const QUrl reqUrl(QStringLiteral("http://127.0.0.1") + parts[1]);
                if (reqUrl.path() != QLatin1String("/callback")) {
                    sock->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    sock->disconnectFromHost();
                    sock->deleteLater();
                    return;
                }

                const QUrlQuery q(reqUrl);
                const QString code = q.queryItemValue(QStringLiteral("code"));
                const QString gotState = q.queryItemValue(QStringLiteral("state"));
                const QString err = q.queryItemValue(QStringLiteral("error_description")).isEmpty()
                    ? q.queryItemValue(QStringLiteral("error"))
                    : q.queryItemValue(QStringLiteral("error_description"));

                const bool valid = !code.isEmpty() && gotState == state && err.isEmpty();
                const QByteArray body = valid
                    ? QByteArray("<!doctype html><html><body style='font-family:sans-serif;padding:40px;text-align:center'>"
                                 "<h2>Authorization Complete</h2><p>You can close this tab and return to API Tester.</p></body></html>")
                    : QByteArray("<!doctype html><html><body style='font-family:sans-serif;padding:40px;text-align:center'>"
                                 "<h2>Authorization Failed</h2><p>Return to API Tester for details.</p></body></html>");
                sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: " +
                            QByteArray::number(body.size()) + "\r\n\r\n" + body);
                sock->flush();
                sock->disconnectFromHost();
                sock->deleteLater();

                cleanupOAuthServer();
                if (!valid) {
                    dialogs::warning(this, QStringLiteral("OAuth 2.0 PKCE failed"),
                                         !err.isEmpty() ? err : QStringLiteral("Invalid state or missing authorization code."));
                    return;
                }

                m_btnFetchOauth->setEnabled(false);
                m_btnFetchOauth->setText(QStringLiteral("Exchanging code…"));
                auto* future = new QFutureWatcher<QPair<QString, QString>>(this);
                connect(future, &QFutureWatcher<QPair<QString, QString>>::finished, this, [this, future]() {
                    const auto [token, exErr] = future->result();
                    future->deleteLater();
                    m_btnFetchOauth->setEnabled(true);
                    m_btnFetchOauth->setText(QStringLiteral("Fetch Access Token → Bearer"));
                    if (!exErr.isEmpty()) {
                        dialogs::warning(this, QStringLiteral("OAuth 2.0 PKCE failed"), exErr);
                        return;
                    }
                    m_txtToken->setText(token);
                    m_cmbAuth->setCurrentText(QStringLiteral("bearer"));
                    Toast::success(this, QStringLiteral("OAuth 2.0 PKCE token exchanged and applied as Bearer token."));
                });
                future->setFuture(QtConcurrent::run([this, tokenUrl, clientId, clientSecret, code, redirectUri, verifier, ssl, proxy]() {
                    return m_engine->exchangeOAuth2AuthCode(tokenUrl, clientId, clientSecret, code, redirectUri, verifier, ssl, proxy);
                }));
            });
        }
    });

    if (m_chkOauthWebView && m_chkOauthWebView->isChecked() && webRunnerAvailable()) {
        auto* dlg = new QDialog(this);
        dlg->setWindowTitle(QStringLiteral("OAuth 2.0 Login (WebView2)"));
        configureSubWindow(dlg, 560, 720);
        theme::applyNativeWindowStyle(dlg, m_dark);
        auto* vl = new QVBoxLayout(dlg);
        vl->setContentsMargins(0, 0, 0, 0);
        auto* wt = new WebTab(dlg, u.toString(), m_dark, m_settings);
        vl->addWidget(wt);
        connect(dlg, &QDialog::finished, this, [this](int) {
            if (m_oauthServer) cleanupOAuthServer();
        });
        m_oauthDialog = dlg;
        dlg->show();
    } else if (!QDesktopServices::openUrl(u)) {
        cleanupOAuthServer();
        dialogs::warning(this, QStringLiteral("OAuth 2.0 PKCE"),
                             QStringLiteral("Could not open your default browser. URL:\n") + u.toString());
    }
}

void RequestTab::introspectGraphQlSchema() {
    auto req = buildRequest(true);
    if (req.url.trimmed().isEmpty()) {
        Toast::warning(this, QStringLiteral("Enter a GraphQL endpoint URL first."));
        return;
    }
    req.method = QStringLiteral("POST");
    req.bodyType = QStringLiteral("json");
    static const char* kIntrospectionQuery = R"GQL(
    query IntrospectionQuery {
      __schema {
        queryType { name }
        mutationType { name }
        subscriptionType { name }
        types {
          kind
          name
          description
          fields {
            name
            description
            args { name description type { kind name ofType { kind name ofType { kind name } } } }
            type { kind name ofType { kind name ofType { kind name } } }
          }
        }
      }
    })GQL";
    req.body = QString::fromStdString(core::OrderedJson{{"query", kIntrospectionQuery}}.dump());
    bool hasCt = false;
    for (auto it = req.headers.constBegin(); it != req.headers.constEnd(); ++it) {
        if (it.key().compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) hasCt = true;
    }
    if (!hasCt) req.headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));

    Toast::info(this, QStringLiteral("Fetching GraphQL schema…"));
    auto* fw = new QFutureWatcher<core::ResponseData>(this);
    connect(fw, &QFutureWatcher<core::ResponseData>::finished, this, [this, fw]() {
        const auto resp = fw->result();
        fw->deleteLater();
        if (!resp.error.isEmpty() || resp.statusCode >= 400) {
            Toast::error(this, QStringLiteral("Introspection failed: %1")
                .arg(!resp.error.isEmpty() ? resp.error : QStringLiteral("HTTP %1").arg(resp.statusCode)));
            return;
        }
        core::OrderedJson parsed;
        try {
            parsed = core::OrderedJson::parse(resp.body.toStdString());
        } catch (const std::exception& e) {
            Toast::error(this, QStringLiteral("Invalid JSON schema response: ") + QString::fromUtf8(e.what()));
            return;
        }
        if (!parsed.contains("data") || !parsed["data"].contains("__schema")) {
            Toast::warning(this, QStringLiteral("Server did not return __schema (introspection may be disabled)."));
            return;
        }
        const auto& schema = parsed["data"]["__schema"];
        auto typeName = [](const core::OrderedJson& t, auto& self) -> QString {
            if (!t.is_object()) return QStringLiteral("?");
            const QString kind = core::jStr(t, "kind");
            const QString name = core::jStr(t, "name");
            if (!name.isEmpty()) return name;
            if (t.contains("ofType") && t["ofType"].is_object()) {
                const QString inner = self(t["ofType"], self);
                if (kind == QLatin1String("NON_NULL")) return inner + QLatin1Char('!');
                if (kind == QLatin1String("LIST")) return QLatin1Char('[') + inner + QLatin1Char(']');
                return inner;
            }
            return kind;
        };

        auto* dlg = new QDialog(this);
        dlg->setWindowTitle(QStringLiteral("GraphQL Schema Explorer"));
        configureSubWindow(dlg, 820, 620);
        theme::applyNativeWindowStyle(dlg, m_dark);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        auto* vl = new QVBoxLayout(dlg);
        auto* filter = new QLineEdit(dlg);
        filter->setPlaceholderText(QStringLiteral("Filter types or fields…"));
        filter->setClearButtonEnabled(true);
        vl->addWidget(filter);

        auto* tree = new QTreeWidget(dlg);
        tree->setHeaderLabels({QStringLiteral("Type / Field"), QStringLiteral("Signature / Kind"), QStringLiteral("Description")});
        tree->setFont(theme::monoFont(9));
        tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
        tree->header()->resizeSection(0, 260);
        tree->header()->setSectionResizeMode(1, QHeaderView::Interactive);
        tree->header()->resizeSection(1, 220);
        tree->header()->setSectionResizeMode(2, QHeaderView::Stretch);

        QStringList gqlCompletions;
        if (schema.contains("types") && schema["types"].is_array()) {
            for (const auto& t : schema["types"]) {
                const QString tName = core::jStr(t, "name");
                if (tName.startsWith(QStringLiteral("__"))) continue;
                gqlCompletions.append(tName);
                const QString tKind = core::jStr(t, "kind");
                const QString tDesc = core::jStr(t, "description");
                auto* tNode = new QTreeWidgetItem(tree, {tName, tKind, tDesc});
                QFont bf = tNode->font(0); bf.setBold(true); tNode->setFont(0, bf);
                if (t.contains("fields") && t["fields"].is_array()) {
                    for (const auto& f : t["fields"]) {
                        const QString fName = core::jStr(f, "name");
                        gqlCompletions.append(fName);
                        QStringList argStrs;
                        if (f.contains("args") && f["args"].is_array()) {
                            for (const auto& a : f["args"]) {
                                const QString aName = core::jStr(a, "name");
                                gqlCompletions.append(aName);
                                argStrs.append(aName + QStringLiteral(": ") + typeName(a["type"], typeName));
                            }
                        }
                        const QString sig = (argStrs.isEmpty() ? QString() : (QLatin1Char('(') + argStrs.join(QStringLiteral(", ")) + QLatin1Char(')'))) +
                            QStringLiteral(": ") + typeName(f["type"], typeName);
                        auto* fNode = new QTreeWidgetItem(tNode, {fName, sig, core::jStr(f, "description")});
                        fNode->setData(0, Qt::UserRole, fName);
                    }
                }
            }
        }
        if (m_edGqlQuery && !gqlCompletions.isEmpty()) {
            m_edGqlQuery->setExtraCompletions(gqlCompletions);
        }
        connect(filter, &QLineEdit::textChanged, dlg, [tree](const QString& q) {
            const QString needle = q.trimmed().toLower();
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                auto* top = tree->topLevelItem(i);
                bool any = needle.isEmpty() || top->text(0).toLower().contains(needle);
                for (int j = 0; j < top->childCount(); ++j) {
                    auto* ch = top->child(j);
                    const bool m = needle.isEmpty() || ch->text(0).toLower().contains(needle) || ch->text(2).toLower().contains(needle);
                    ch->setHidden(!m && !top->text(0).toLower().contains(needle));
                    if (m) any = true;
                }
                top->setHidden(!any);
                if (!needle.isEmpty() && any) top->setExpanded(true);
            }
        });
        connect(tree, &QTreeWidget::itemDoubleClicked, dlg, [this](QTreeWidgetItem* it, int) {
            const QString fName = it->data(0, Qt::UserRole).toString();
            if (!fName.isEmpty() && m_edGqlQuery) {
                m_edGqlQuery->editor()->insertPlainText(fName + QLatin1Char('\n'));
                Toast::success(this, QStringLiteral("Inserted field \"%1\" into query.").arg(fName));
            }
        });
        vl->addWidget(tree, 1);
        auto* hint = new QLabel(QStringLiteral("Tip: Double-click any field to insert it into your GraphQL query editor."), dlg);
        hint->setObjectName(QStringLiteral("hint"));
        vl->addWidget(hint);
        auto* btns = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
        connect(btns, &QDialogButtonBox::rejected, dlg, &QDialog::close);
        vl->addWidget(btns);
        dlg->show();
        Toast::success(this, QStringLiteral("Loaded GraphQL schema (%1 types).").arg(tree->topLevelItemCount()));
    });
    fw->setFuture(QtConcurrent::run([this, req]() {
        return m_engine->sendBlocking(req);
    }));
}

void RequestTab::updateVarPreviews() {
    auto resolveFn = [this](const QString& raw) { return resolver().resolve(raw); };
    QStringList varNames = resolver().merged().keys();
    varNames << QStringLiteral("$uuid") << QStringLiteral("$timestamp")
             << QStringLiteral("$isoTimestamp") << QStringLiteral("$randomInt")
             << QStringLiteral("$randomEmail") << QStringLiteral("$guid");
    varNames.removeDuplicates();
    varNames.sort(Qt::CaseInsensitive);
    if (m_txtUrl) m_txtUrl->setVariableNames(varNames);
    if (m_tblParams) { m_tblParams->setVariableResolver(resolveFn); m_tblParams->setVariableNames(varNames); }
    if (m_tblHeaders) { m_tblHeaders->setVariableResolver(resolveFn); m_tblHeaders->setVariableNames(varNames); }
    if (m_tblForm) { m_tblForm->setVariableResolver(resolveFn); m_tblForm->setVariableNames(varNames); }
    for (auto* ed : allEditors()) {
        if (ed) {
            ed->setVariableResolver(resolveFn);
            ed->setVariableNames(varNames);
        }
    }
    for (QLineEdit* le : {static_cast<QLineEdit*>(m_txtUrl), m_txtToken, m_txtUser, m_txtPass, m_txtKeyName, m_txtKeyValue, m_txtProxy,
                     m_txtAwsKey, m_txtAwsSecret, m_txtAwsRegion, m_txtAwsService, m_txtAwsToken,
                     m_txtOauth1ConsumerKey, m_txtOauth1ConsumerSecret, m_txtOauth1Token, m_txtOauth1TokenSecret, m_txtOauth1Realm,
                     m_txtOauthAuthUrl, m_txtOauthUrl, m_txtOauthClientId, m_txtOauthSecret, m_txtOauthScope}) {
        if (!le) continue;
        const QString raw = le->text();
        if (raw.contains(QStringLiteral("{{"))) {
            le->setToolTip(QStringLiteral("Resolved: %1").arg(resolveFn(raw)));
        } else {
            le->setToolTip(QString());
        }
    }
}

core::VariableResolver RequestTab::resolver() const {
    return core::VariableResolver(m_env, m_colVars, m_globals);
}

void RequestTab::updateResolvedHint() {
    const QString raw = m_txtUrl->text();
    if (!raw.contains(QStringLiteral("{{"))) { m_lblResolved->setVisible(false); return; }
    auto r = resolver();
    const QString resolved = r.resolve(raw);
    const QString tone = !r.unresolved.isEmpty() ? QStringLiteral("warn") : QStringLiteral("dim");
    m_lblResolved->setText(!r.unresolved.isEmpty()
        ? QStringLiteral("→ %1    (undefined: %2)").arg(resolved, r.unresolved.values().join(QStringLiteral(", ")))
        : (QStringLiteral("→ ") + resolved));
    m_lblResolved->setProperty("tone", tone);
    if (auto* st = m_lblResolved->style()) { st->unpolish(m_lblResolved); st->polish(m_lblResolved); }
    m_lblResolved->setVisible(true);
}

void RequestTab::setEnvironment(const QMap<QString, QString>& env) { m_env = env; updateResolvedHint(); updateVarPreviews(); }
void RequestTab::setCollectionVars(const QMap<QString, QString>& vars) { m_colVars = vars; updateResolvedHint(); updateVarPreviews(); }
void RequestTab::setGlobals(const QMap<QString, QString>& globals) { m_globals = globals; updateResolvedHint(); updateVarPreviews(); }
void RequestTab::setDefaultHeaders(const QList<core::KeyValue>& headers) {
    m_loading = true; m_tblHeaders->setItems(headers); m_loading = false; markClean();
}

core::RequestData RequestTab::buildRequest(bool resolve) const {
    auto r = resolve ? resolver() : core::VariableResolver();
    core::RequestData req;
    req.name = m_itemName;
    req.requestId = m_boundItemId;
    req.method = m_cmbMethod->currentText();
    req.url = r.resolve(m_txtUrl->text().trimmed());
    req.headers = r.resolveKvs(m_tblHeaders->items());
    req.params = r.resolveKvs(m_tblParams->items());
    req.body = r.resolve(m_edBody->toPlainText());
    req.bodyType = m_cmbBodyType->currentText();
    if (req.bodyType == QLatin1String("form-data") || req.bodyType == QLatin1String("x-www-form-urlencoded")) {
        for (const auto& f : m_tblForm->toFormFields()) {
            req.formFields.append({r.resolve(f.key), r.resolve(f.value), f.type, f.enabled, r.resolve(f.contentType)});
        }
    }
    req.binaryPath = r.resolve(m_binaryPath);
    req.graphqlQuery = r.resolve(m_edGqlQuery->toPlainText());
    req.graphqlVariables = r.resolve(m_edGqlVars->toPlainText());
    req.authType = m_cmbAuth->currentText();
    req.authToken = r.resolve(m_txtToken->text());
    req.authUsername = r.resolve(m_txtUser->text());
    req.authPassword = r.resolve(m_txtPass->text());
    req.authKeyName = r.resolve(m_txtKeyName->text());
    req.authKeyValue = r.resolve(m_txtKeyValue->text());
    req.authKeyIn = m_cmbKeyIn->currentText();
    req.awsAccessKey = r.resolve(m_txtAwsKey->text());
    req.awsSecretKey = r.resolve(m_txtAwsSecret->text());
    req.awsRegion = r.resolve(m_txtAwsRegion->text());
    req.awsService = r.resolve(m_txtAwsService->text());
    req.awsSessionToken = r.resolve(m_txtAwsToken->text());
    req.oauth1ConsumerKey = r.resolve(m_txtOauth1ConsumerKey->text());
    req.oauth1ConsumerSecret = r.resolve(m_txtOauth1ConsumerSecret->text());
    req.oauth1Token = r.resolve(m_txtOauth1Token->text());
    req.oauth1TokenSecret = r.resolve(m_txtOauth1TokenSecret->text());
    req.oauth1SigMethod = m_cmbOauth1SigMethod->currentText();
    req.oauth1AddTo = m_cmbOauth1AddTo->currentText();
    req.oauth1Realm = r.resolve(m_txtOauth1Realm->text());
    req.oauthAuthUrl = r.resolve(m_txtOauthAuthUrl->text());
    req.oauthTokenUrl = r.resolve(m_txtOauthUrl->text());
    req.oauthClientId = r.resolve(m_txtOauthClientId->text());
    req.oauthClientSecret = r.resolve(m_txtOauthSecret->text());
    req.oauthScope = r.resolve(m_txtOauthScope->text());
    req.oauthGrantType = m_cmbOauthGrant->currentText();
    req.timeout = m_spinTimeout->value();
    req.maxRetries = m_spinRetries->value();
    req.followRedirects = m_chkRedirects->isChecked();
    req.verifySsl = m_chkSsl->isChecked();
    req.http2 = m_chkHttp2->isChecked();
    req.http3 = m_chkHttp3->isChecked();
    req.sendCookies = m_chkCookies->isChecked();
    req.streamSse = m_chkStreamSse->isChecked();
    req.proxy = r.resolve(m_txtProxy->text().trimmed());
    if (m_txtClientCert) req.clientCertPath = r.resolve(m_txtClientCert->text().trimmed());
    if (m_txtClientKey) req.clientKeyPath = r.resolve(m_txtClientKey->text().trimmed());
    if (m_txtClientPass) req.clientKeyPassphrase = r.resolve(m_txtClientPass->text());
    if (m_txtCaCert) req.caCertPath = r.resolve(m_txtCaCert->text().trimmed());

    req.preRequestScript = m_edPrereq->toPlainText();
    req.testScript = m_edTests->toPlainText();

    // Apply Auth & Script inheritance from parent Collection / Folder
    if (req.authType == QLatin1String("inherit")) {
        req.authType = m_inherited.authType;
        req.authToken = r.resolve(m_inherited.authToken);
        req.authUsername = r.resolve(m_inherited.authUsername);
        req.authPassword = r.resolve(m_inherited.authPassword);
        req.authKeyName = r.resolve(m_inherited.authKeyName);
        req.authKeyValue = r.resolve(m_inherited.authKeyValue);
        req.authKeyIn = m_inherited.authKeyIn;
    }
    if (!m_inherited.preRequestChain.trimmed().isEmpty()) {
        req.preRequestScript = req.preRequestScript.trimmed().isEmpty()
            ? m_inherited.preRequestChain
            : (m_inherited.preRequestChain + QStringLiteral("\n;\n") + req.preRequestScript);
    }
    req.maxBodyBytes = qMax<qint64>(1, core::jInt(m_settings, "max_body_mb", 25)) * 1024LL * 1024LL;
    return req;
}

void RequestTab::sendRequest() {
    if (!m_pendingId.isEmpty()) return;
    const QString rawUrl = m_txtUrl->text().trimmed();
    if (rawUrl.isEmpty()) {
        validate::setFieldValid(m_txtUrl, validate::Result::fail(QStringLiteral("Enter a URL before sending.")));
        dialogs::warning(this, QStringLiteral("No URL"), QStringLiteral("Enter a URL before sending."));
        m_txtUrl->setFocus();
        return;
    }
    const auto urlCheck = validate::httpUrl(rawUrl, false, true);
    validate::setFieldValid(m_txtUrl, urlCheck);
    if (!urlCheck.valid) {
        dialogs::warning(this, QStringLiteral("Invalid URL"), urlCheck.message);
        m_txtUrl->setFocus();
        return;
    }
    if (m_txtProxy) {
        const auto pr = validate::proxyUrl(m_txtProxy->text());
        validate::setFieldValid(m_txtProxy, pr);
        if (!pr.valid) {
            dialogs::warning(this, QStringLiteral("Invalid proxy"), pr.message);
            return;
        }
    }
    for (auto* fp : {m_txtClientCert, m_txtClientKey, m_txtCaCert}) {
        if (!fp) continue;
        const auto fr = validate::filePath(fp->text(), true, false);
        validate::setFieldValid(fp, fr);
        if (!fr.valid) {
            dialogs::warning(this, QStringLiteral("Missing certificate file"), fr.message);
            return;
        }
    }
    for (const auto& h : m_tblHeaders->items()) {
        if (!h.enabled || h.key.trimmed().isEmpty()) continue;
        const auto nr = validate::headerName(h.key);
        if (!nr.valid) {
            dialogs::warning(this, QStringLiteral("Invalid header name"), nr.message);
            return;
        }
        const auto vr = validate::headerValue(h.value);
        if (!vr.valid) {
            dialogs::warning(this, QStringLiteral("Invalid header value"),
                             QStringLiteral("Header \"%1\": %2").arg(h.key, vr.message));
            return;
        }
    }
    auto checkRes = resolver();
    checkRes.resolve(rawUrl);
    if (!checkRes.unresolved.isEmpty()) {
        const auto ans = dialogs::question(this, QStringLiteral("Undefined variables"),
            QStringLiteral("Undefined variables: %1\nSend anyway?").arg(checkRes.unresolved.values().join(QStringLiteral(", "))),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
    }

    auto req = buildRequest(true);
    if (!req.preRequestScript.trimmed().isEmpty()) {
        const auto sr = core::runPreRequestScript(req.preRequestScript, req, m_env, m_globals,
                                                  core::jDouble(m_settings, "script_timeout", 5.0));
        req.method = sr.reqMethod;
        req.url = sr.reqUrl;
        req.headers = sr.reqHeaders;
        req.params = sr.reqParams;
        req.body = sr.reqBody;
        for (auto it = sr.cookies.constBegin(); it != sr.cookies.constEnd(); ++it) {
            req.cookies.insert(it.key(), it.value());
        }
        if (!sr.logs.isEmpty()) m_respViewer->appendScriptLog(QStringLiteral("Pre-request"), sr.logs);
        if (!sr.error.isEmpty()) m_respViewer->appendScriptLog(QStringLiteral("Pre-request error"), {sr.error});
        if (sr.environment != m_env) {
            m_env = sr.environment;
            emit envVarsUpdated(m_env);
            updateResolvedHint();
        }
        if (sr.globals != m_globals) {
            m_globals = sr.globals;
            emit globalsUpdated(m_globals);
            updateResolvedHint();
        }
    }

    setSending(true);
    if (m_respViewer) {
        m_respViewer->setSnapshotKey(!m_boundItemId.isEmpty() ? m_boundItemId : (req.method + QLatin1Char(' ') + m_txtUrl->text().trimmed()));
    }
    m_lastReq = req;
    m_pendingId = m_engine->send(req);
}

void RequestTab::cancelRequest() {
    if (!m_pendingId.isEmpty()) {
        m_engine->cancel(m_pendingId);
        m_btnCancel->setEnabled(false);
        m_btnCancel->setText(QStringLiteral("Stopping…"));
    }
}

void RequestTab::setSending(bool sending) {
    m_btnSend->setVisible(!sending);
    m_btnCancel->setVisible(sending);
    m_btnCancel->setEnabled(true);
    m_btnCancel->setText(QStringLiteral("Cancel"));
    m_progress->setVisible(sending);
    if (sending) { m_respViewer->clear(); m_respViewer->setSending(); }
}

void RequestTab::loadItem(const core::RequestItem& item, const QString& collectionId) {
    m_loading = true;
    m_boundItemId = item.id;
    m_boundCollectionId = collectionId;
    m_itemName = item.name;
    if (m_lblReqTitle) m_lblReqTitle->setText(m_itemName);
    m_binaryPath = item.binaryPath;
    m_lblBinary->setText(m_binaryPath);
    m_cmbMethod->setCurrentText(item.method.isEmpty() ? QStringLiteral("GET") : item.method);
    m_txtUrl->setText(item.url);
    m_tblHeaders->setItems(item.headers);
    m_tblParams->setItems(item.params);
    m_tblForm->setItems(item.formData);
    m_edBody->setPlainText(item.body);
    m_cmbBodyType->setCurrentText(item.bodyType.isEmpty() ? QStringLiteral("none") : item.bodyType);
    if (core::jBool(m_settings, "editor_format_on_load", false) && item.bodyType == QLatin1String("json")) {
        m_edBody->formatJson();
    }
    m_edGqlQuery->setPlainText(item.graphqlQuery);
    m_edGqlVars->setPlainText(item.graphqlVariables);
    m_cmbAuth->setCurrentText(item.authType.isEmpty() ? QStringLiteral("none") : item.authType);
    m_txtToken->setText(item.authToken);
    m_txtUser->setText(item.authUsername);
    m_txtPass->setText(item.authPassword);
    m_txtKeyName->setText(item.authKeyName.isEmpty() ? QStringLiteral("X-API-Key") : item.authKeyName);
    m_txtKeyValue->setText(item.authKeyValue);
    m_cmbKeyIn->setCurrentText(item.authKeyIn.isEmpty() ? QStringLiteral("header") : item.authKeyIn);
    m_txtAwsKey->setText(item.awsAccessKey);
    m_txtAwsSecret->setText(item.awsSecretKey);
    m_txtAwsRegion->setText(item.awsRegion);
    m_txtAwsService->setText(item.awsService);
    m_txtAwsToken->setText(item.awsSessionToken);
    m_txtOauth1ConsumerKey->setText(item.oauth1ConsumerKey);
    m_txtOauth1ConsumerSecret->setText(item.oauth1ConsumerSecret);
    m_txtOauth1Token->setText(item.oauth1Token);
    m_txtOauth1TokenSecret->setText(item.oauth1TokenSecret);
    m_cmbOauth1SigMethod->setCurrentText(item.oauth1SigMethod.isEmpty() ? QStringLiteral("HMAC-SHA256") : item.oauth1SigMethod);
    m_cmbOauth1AddTo->setCurrentText(item.oauth1AddTo.isEmpty() ? QStringLiteral("header") : item.oauth1AddTo);
    m_txtOauth1Realm->setText(item.oauth1Realm);
    m_txtOauthAuthUrl->setText(item.oauthAuthUrl);
    m_txtOauthUrl->setText(item.oauthTokenUrl);
    m_txtOauthClientId->setText(item.oauthClientId);
    m_txtOauthSecret->setText(item.oauthClientSecret);
    m_txtOauthScope->setText(item.oauthScope);
    m_cmbOauthGrant->setCurrentText(item.oauthGrantType);
    m_edPrereq->setPlainText(item.preRequest);
    m_edTests->setPlainText(item.tests);
    m_edDocs->setPlainText(item.description);
    m_spinTimeout->setValue(static_cast<int>(item.timeout > 0 ? item.timeout : 30));
    m_spinRetries->setValue(qMax(0, item.maxRetries));
    m_chkRedirects->setChecked(item.followRedirects);
    m_chkSsl->setChecked(item.verifySsl);
    m_chkHttp2->setChecked(item.http2);
    m_chkHttp3->setChecked(item.http3);
    m_chkCookies->setChecked(item.sendCookies);
    m_chkStreamSse->setChecked(item.streamSse);
    m_txtProxy->setText(item.proxy);
    if (m_txtClientCert) m_txtClientCert->setText(item.clientCertPath);
    if (m_txtClientKey) m_txtClientKey->setText(item.clientKeyPath);
    if (m_txtClientPass) m_txtClientPass->setText(item.clientKeyPassphrase);
    if (m_txtCaCert) m_txtCaCert->setText(item.caCertPath);
    m_loading = false;
    if (m_respViewer) {
        m_respViewer->setSnapshotKey(!m_boundItemId.isEmpty() ? m_boundItemId : (item.method + QLatin1Char(' ') + item.url));
    }
    onBodyTypeChanged(item.bodyType.isEmpty() ? QStringLiteral("none") : item.bodyType);
    onAuthChanged(item.authType.isEmpty() ? QStringLiteral("none") : item.authType);
    markClean();
    updateResolvedHint();
    updateVarPreviews();
}

void RequestTab::loadFromRequestData(const core::RequestData& data) {
    m_loading = true;
    m_cmbMethod->setCurrentText(data.method);
    m_txtUrl->setText(data.url);
    m_tblHeaders->setFromMap(data.headers);
    m_tblParams->setFromMap(data.params);
    m_edBody->setPlainText(data.body);
    m_cmbBodyType->setCurrentText(data.bodyType);
    QList<core::KeyValue> fItems;
    for (const auto& f : data.formFields) fItems.append({f.key, f.value, f.enabled, {}, f.type, false, f.contentType});
    if (!fItems.isEmpty()) m_tblForm->setItems(fItems);
    m_cmbAuth->setCurrentText(data.authType);
    m_txtToken->setText(data.authToken);
    m_txtUser->setText(data.authUsername);
    m_txtPass->setText(data.authPassword);
    m_chkSsl->setChecked(data.verifySsl);
    m_chkRedirects->setChecked(data.followRedirects);
    m_txtProxy->setText(data.proxy);
    m_spinTimeout->setValue(static_cast<int>(data.timeout > 0 ? data.timeout : 30));
    m_loading = false;
    onBodyTypeChanged(data.bodyType);
    onAuthChanged(data.authType);
    markDirty();
}

core::RequestItem RequestTab::toItem(const QString& overrideName) const {
    core::RequestItem item;
    item.id = m_boundItemId.isEmpty() ? core::newId() : m_boundItemId;
    item.name = !overrideName.isEmpty() ? overrideName : m_itemName;
    if (item.name.isEmpty()) item.name = QStringLiteral("New Request");
    item.method = m_cmbMethod->currentText();
    item.url = m_txtUrl->text();
    item.headers = m_tblHeaders->items();
    item.params = m_tblParams->items();
    item.formData = m_tblForm->items();
    item.body = m_edBody->toPlainText();
    item.bodyType = m_cmbBodyType->currentText();
    item.binaryPath = m_binaryPath;
    item.graphqlQuery = m_edGqlQuery->toPlainText();
    item.graphqlVariables = m_edGqlVars->toPlainText();
    item.authType = m_cmbAuth->currentText();
    item.authToken = m_txtToken->text();
    item.authUsername = m_txtUser->text();
    item.authPassword = m_txtPass->text();
    item.authKeyName = m_txtKeyName->text();
    item.authKeyValue = m_txtKeyValue->text();
    item.authKeyIn = m_cmbKeyIn->currentText();
    item.awsAccessKey = m_txtAwsKey->text();
    item.awsSecretKey = m_txtAwsSecret->text();
    item.awsRegion = m_txtAwsRegion->text();
    item.awsService = m_txtAwsService->text();
    item.awsSessionToken = m_txtAwsToken->text();
    item.oauth1ConsumerKey = m_txtOauth1ConsumerKey->text();
    item.oauth1ConsumerSecret = m_txtOauth1ConsumerSecret->text();
    item.oauth1Token = m_txtOauth1Token->text();
    item.oauth1TokenSecret = m_txtOauth1TokenSecret->text();
    item.oauth1SigMethod = m_cmbOauth1SigMethod->currentText();
    item.oauth1AddTo = m_cmbOauth1AddTo->currentText();
    item.oauth1Realm = m_txtOauth1Realm->text();
    item.oauthAuthUrl = m_txtOauthAuthUrl->text();
    item.oauthTokenUrl = m_txtOauthUrl->text();
    item.oauthClientId = m_txtOauthClientId->text();
    item.oauthClientSecret = m_txtOauthSecret->text();
    item.oauthScope = m_txtOauthScope->text();
    item.oauthGrantType = m_cmbOauthGrant->currentText();
    item.preRequest = m_edPrereq->toPlainText();
    item.tests = m_edTests->toPlainText();
    item.description = m_edDocs->toPlainText();
    item.timeout = m_spinTimeout->value();
    item.maxRetries = m_spinRetries->value();
    item.followRedirects = m_chkRedirects->isChecked();
    item.verifySsl = m_chkSsl->isChecked();
    item.http2 = m_chkHttp2->isChecked();
    item.http3 = m_chkHttp3->isChecked();
    item.sendCookies = m_chkCookies->isChecked();
    item.streamSse = m_chkStreamSse->isChecked();
    item.proxy = m_txtProxy->text();
    if (m_txtClientCert) item.clientCertPath = m_txtClientCert->text().trimmed();
    if (m_txtClientKey) item.clientKeyPath = m_txtClientKey->text().trimmed();
    if (m_txtClientPass) item.clientKeyPassphrase = m_txtClientPass->text();
    if (m_txtCaCert) item.caCertPath = m_txtCaCert->text().trimmed();
    item.updated = core::nowEpochSeconds();
    return item;
}

void RequestTab::bindItem(const QString& itemId, const QString& collectionId, const QString& name) {
    m_boundItemId = itemId;
    m_boundCollectionId = collectionId;
    m_itemName = name;
    if (m_lblReqTitle) m_lblReqTitle->setText(m_itemName);
    if (m_txtReqName) m_txtReqName->setText(m_itemName);
    if (m_respViewer && !itemId.isEmpty()) m_respViewer->setSnapshotKey(itemId);
}

void RequestTab::setBreadcrumb(const QString& path) {
    if (!m_lblBreadcrumb) return;
    if (path.isEmpty()) {
        m_lblBreadcrumb->setText(QStringLiteral("Unsaved request  /"));
    } else {
        m_lblBreadcrumb->setText(path + QStringLiteral("  /"));
    }
}

void RequestTab::setInheritedContext(const core::InheritedContext& ctx) {
    m_inherited = ctx;
    if (m_lblAuthHint && m_cmbAuth && m_cmbAuth->currentText() == QLatin1String("inherit")) {
        m_lblAuthHint->setText(!ctx.authSourceLabel.isEmpty()
            ? QStringLiteral("Inheriting %1 auth from %2").arg(ctx.authType, ctx.authSourceLabel)
            : QStringLiteral("No parent auth configured (request will send without auth)."));
    }
}

void RequestTab::formatBody() {
    const QString err = m_edBody->formatJson();
    if (!err.isEmpty()) dialogs::warning(this, QStringLiteral("Invalid JSON"), err);
}

void RequestTab::minifyBody() {
    const QString err = m_edBody->minifyJson();
    if (!err.isEmpty()) dialogs::warning(this, QStringLiteral("Invalid JSON"), err);
}

void RequestTab::showCodegen() {
    CodeGenDialog dlg(buildRequest(true), this, m_dark);
    dlg.exec();
}

void RequestTab::copyAsCurl() {
    QGuiApplication::clipboard()->setText(core::generateCurl(buildRequest(true)));
    Toast::success(this, QStringLiteral("Copied request as cURL."));
}

void RequestTab::importCurl() {
    CurlImportDialog dlg(this, m_dark);
    if (dlg.exec() == QDialog::Accepted && dlg.result().has_value()) {
        loadFromRequestData(*dlg.result());
    }
}

QList<EditorPane*> RequestTab::allEditors() const {
    return {m_edBody, m_edGqlQuery, m_edGqlVars, m_edPrereq, m_edTests, m_edDocs};
}

void RequestTab::applySettings(const core::OrderedJson& settings) {
    m_settings = settings;
    const QString orient = core::jStr(settings, "layout_orientation", QStringLiteral("vertical"));
    setLayoutOrientation(orient == QLatin1String("horizontal") ? Qt::Horizontal : Qt::Vertical);
    for (auto* ed : allEditors()) ed->applySettings(settings);
}

void RequestTab::setLayoutOrientation(Qt::Orientation orientation) {
    if (!m_splitter || m_splitter->orientation() == orientation) return;
    m_splitter->setOrientation(orientation);
    const int total = orientation == Qt::Horizontal ? m_splitter->width() : m_splitter->height();
    const int base = total > 200 ? total : (orientation == Qt::Horizontal ? 1100 : 720);
    m_splitter->setSizes({base / 2, base - base / 2});
}

Qt::Orientation RequestTab::layoutOrientation() const {
    return m_splitter ? m_splitter->orientation() : Qt::Vertical;
}

void RequestTab::setDark(bool dark) {
    m_dark = dark;
    if (m_txtUrl) m_txtUrl->setDark(dark);
    if (m_cmbMethod) {
        m_cmbMethod->setStyleSheet(QStringLiteral("QComboBox { color: %1; font-weight: 700; padding-left: 10px; }")
                                       .arg(theme::methodColor(m_cmbMethod->currentText(), dark)));
    }
    if (m_btnSaveReq) m_btnSaveReq->setIcon(fluentIcon(QStringLiteral("save"), dark, 13));
    const QIcon chev(QStringLiteral(":/icons/arrow_down_%1.png").arg(dark ? QStringLiteral("dark") : QStringLiteral("light")));
    if (m_btnSaveDrop) m_btnSaveDrop->setIcon(chev);
    for (auto* b : findChildren<QToolButton*>(QStringLiteral("snipMenuBtn"))) {
        b->setIcon(chev);
    }
    m_respViewer->setDark(dark);
    for (auto* ed : allEditors()) ed->setDark(dark);
    m_tblParams->setDark(dark);
    m_tblHeaders->setDark(dark);
    m_tblForm->setDark(dark);
    updateResolvedHint();
}

} // namespace ui
