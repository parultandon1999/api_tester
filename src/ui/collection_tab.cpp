#include "ui/collection_tab.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

namespace ui {

CollectionTab::CollectionTab(const core::Collection& col, const QString& folderId, QWidget* parent, bool dark)
    : QWidget(parent), m_colId(col.id), m_folderId(folderId), m_dark(dark) {
    const bool isFolder = !folderId.isEmpty();
    const core::Folder* fld = nullptr;
    if (isFolder) {
        // Find folder recursively
        std::function<const core::Folder*(const QList<core::Folder>&)> findF = [&](const QList<core::Folder>& fs) -> const core::Folder* {
            for (const auto& f : fs) {
                if (f.id == folderId) return &f;
                if (auto* hit = findF(f.folders)) return hit;
            }
            return nullptr;
        };
        fld = findF(col.folders);
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    // Header bar: editable name + action buttons
    auto* hdr = new QHBoxLayout();
    hdr->setSpacing(8);
    auto* kindBadge = new QLabel(isFolder ? QStringLiteral("FOLDER") : QStringLiteral("COLLECTION"), this);
    kindBadge->setStyleSheet(QStringLiteral("background: %1; color: %2; padding: 3px 8px; border-radius: 4px; font-size: 10px; font-weight: 700;")
        .arg(theme::colors(dark ? 1 : 0)["accent_soft"], theme::colors(dark ? 1 : 0)["accent"]));
    hdr->addWidget(kindBadge);

    m_txtName = new QLineEdit(isFolder && fld ? fld->name : col.name, this);
    m_txtName->setFixedHeight(32);
    QFont nf = theme::uiFont(12);
    nf.setBold(true);
    m_txtName->setFont(nf);
    connect(m_txtName, &QLineEdit::editingFinished, this, [this]() {
        emit titleChanged(this, m_txtName->text().trimmed());
    });
    hdr->addWidget(m_txtName, 1);

    auto* btnRun = new QPushButton(QStringLiteral("Run"), this);
    btnRun->setIcon(fluentIcon(QStringLiteral("play"), dark, 13));
    connect(btnRun, &QPushButton::clicked, this, [this]() { emit runRequested(this); });
    hdr->addWidget(btnRun);

    if (!isFolder) {
        auto* btnDocs = new QPushButton(QStringLiteral("Export Docs"), this);
        connect(btnDocs, &QPushButton::clicked, this, [this]() { emit exportDocsRequested(m_colId); });
        hdr->addWidget(btnDocs);
    }

    auto* btnSave = new QPushButton(QStringLiteral("Save"), this);
    btnSave->setObjectName(QStringLiteral("primary"));
    btnSave->setFixedWidth(84);
    connect(btnSave, &QPushButton::clicked, this, [this]() {
        emit saveRequested(this);
        Toast::success(this, QStringLiteral("Saved \"%1\"").arg(m_txtName->text().trimmed()));
    });
    hdr->addWidget(btnSave);
    root->addLayout(hdr);

    const int reqCount = isFolder && fld ? fld->requestCount() : col.requestCount();
    const int subFolders = isFolder && fld ? fld->folders.size() : col.folders.size();
    m_lblMeta = new QLabel(QStringLiteral("%1 request(s)  ·  %2 sub-folder(s)%3")
        .arg(reqCount).arg(subFolders)
        .arg(isFolder ? QStringLiteral("  ·  Collection: %1").arg(col.name) : QString()), this);
    m_lblMeta->setObjectName(QStringLiteral("hint"));
    root->addWidget(m_lblMeta);

    auto* tabs = new QTabWidget(this);
    tabs->setDocumentMode(true);

    // Overview / Description
    auto* descPage = new QWidget(tabs);
    auto* dl = new QVBoxLayout(descPage);
    dl->setContentsMargins(0, 8, 0, 0);
    auto* dlbl = new QLabel(QStringLiteral("Documentation / Overview (Markdown supported, included in HTML/Markdown docs export):"), descPage);
    dlbl->setObjectName(QStringLiteral("hint"));
    dl->addWidget(dlbl);
    m_edDesc = new EditorPane(QStringLiteral("markdown"), descPage, dark, 10, false);
    m_edDesc->setPlainText(isFolder && fld ? fld->description : col.description);
    dl->addWidget(m_edDesc, 1);
    tabs->addTab(descPage, QStringLiteral("Overview"));

    // Shared Auth
    auto* authPage = new QWidget(tabs);
    auto* al = new QVBoxLayout(authPage);
    al->setContentsMargins(0, 10, 0, 0);
    al->setSpacing(8);
    auto* aTop = new QHBoxLayout();
    aTop->addWidget(new QLabel(QStringLiteral("Default Auth Type:"), authPage));
    m_cmbAuth = new QComboBox(authPage);
    if (isFolder) m_cmbAuth->addItems({QStringLiteral("inherit"), QStringLiteral("none"), QStringLiteral("bearer"), QStringLiteral("basic"), QStringLiteral("api-key")});
    else m_cmbAuth->addItems({QStringLiteral("none"), QStringLiteral("bearer"), QStringLiteral("basic"), QStringLiteral("api-key")});
    m_cmbAuth->setFixedWidth(180);
    aTop->addWidget(m_cmbAuth);
    aTop->addStretch(1);
    al->addLayout(aTop);

    m_authStack = new QStackedWidget(authPage);
    // 0: inherit / none
    auto* pNone = new QLabel(QStringLiteral("Requests inside this container use their own Auth (or inherit from parent)."), m_authStack);
    pNone->setObjectName(QStringLiteral("hint"));
    m_authStack->addWidget(pNone);
    // 1: bearer
    auto* pBearer = new QWidget(m_authStack);
    auto* bl = new QFormLayout(pBearer);
    m_txtToken = new QLineEdit(isFolder && fld ? fld->authToken : col.authToken, pBearer);
    m_txtToken->setPlaceholderText(QStringLiteral("{{auth_token}} or JWT"));
    bl->addRow(QStringLiteral("Token:"), m_txtToken);
    m_authStack->addWidget(pBearer);
    // 2: basic
    auto* pBasic = new QWidget(m_authStack);
    auto* ul = new QFormLayout(pBasic);
    m_txtUser = new QLineEdit(isFolder && fld ? fld->authUsername : col.authUsername, pBasic);
    m_txtPass = new QLineEdit(isFolder && fld ? fld->authPassword : col.authPassword, pBasic);
    m_txtPass->setEchoMode(QLineEdit::Password);
    ul->addRow(QStringLiteral("Username:"), m_txtUser);
    ul->addRow(QStringLiteral("Password:"), m_txtPass);
    m_authStack->addWidget(pBasic);
    // 3: api-key
    auto* pKey = new QWidget(m_authStack);
    auto* kl = new QFormLayout(pKey);
    m_txtKeyName = new QLineEdit(isFolder && fld ? fld->authKeyName : col.authKeyName, pKey);
    m_txtKeyVal = new QLineEdit(isFolder && fld ? fld->authKeyValue : col.authKeyValue, pKey);
    m_cmbKeyIn = new QComboBox(pKey);
    m_cmbKeyIn->addItems({QStringLiteral("header"), QStringLiteral("query")});
    m_cmbKeyIn->setCurrentText(isFolder && fld ? fld->authKeyIn : col.authKeyIn);
    kl->addRow(QStringLiteral("Key Name:"), m_txtKeyName);
    kl->addRow(QStringLiteral("Key Value:"), m_txtKeyVal);
    kl->addRow(QStringLiteral("Add to:"), m_cmbKeyIn);
    m_authStack->addWidget(pKey);

    al->addWidget(m_authStack);
    al->addStretch(1);
    const QString initAuth = isFolder && fld ? fld->authType : col.authType;
    m_cmbAuth->setCurrentText(initAuth);
    connect(m_cmbAuth, &QComboBox::currentTextChanged, this, &CollectionTab::onAuthChanged);
    onAuthChanged(initAuth);
    tabs->addTab(authPage, QStringLiteral("Auth"));

    // Shared Scripts
    auto* scriptPage = new QWidget(tabs);
    auto* sl = new QVBoxLayout(scriptPage);
    sl->setContentsMargins(0, 8, 0, 0);
    auto* sTabs = new QTabWidget(scriptPage);
    sTabs->setDocumentMode(true);
    m_edPre = new EditorPane(QStringLiteral("js"), sTabs, dark, 10, false);
    m_edPre->setPlainText(isFolder && fld ? fld->preRequest : col.preRequest);
    sTabs->addTab(m_edPre, QStringLiteral("Pre-request Script"));
    m_edTests = new EditorPane(QStringLiteral("js"), sTabs, dark, 10, false);
    m_edTests->setPlainText(isFolder && fld ? fld->tests : col.tests);
    sTabs->addTab(m_edTests, QStringLiteral("Tests Script"));
    sl->addWidget(sTabs, 1);
    tabs->addTab(scriptPage, QStringLiteral("Scripts"));

    // Variables (Collection only)
    if (!isFolder) {
        m_tblVars = new KeyValueTable({QStringLiteral("Variable"), QStringLiteral("Value"), QStringLiteral("Description")},
                                      tabs, false, true, dark);
        m_tblVars->setItems(col.variables);
        tabs->addTab(m_tblVars, QStringLiteral("Variables"));
    }

    root->addWidget(tabs, 1);
}

QString CollectionTab::targetName() const {
    return m_txtName ? m_txtName->text().trimmed() : QString();
}

void CollectionTab::setDark(bool dark) {
    m_dark = dark;
    if (m_edDesc) m_edDesc->setDark(dark);
    if (m_edPre) m_edPre->setDark(dark);
    if (m_edTests) m_edTests->setDark(dark);
    if (m_tblVars) m_tblVars->setDark(dark);
}

void CollectionTab::onAuthChanged(const QString& type) {
    if (type == QLatin1String("bearer")) m_authStack->setCurrentIndex(1);
    else if (type == QLatin1String("basic")) m_authStack->setCurrentIndex(2);
    else if (type == QLatin1String("api-key")) m_authStack->setCurrentIndex(3);
    else m_authStack->setCurrentIndex(0);
}

void CollectionTab::applyToCollection(core::Collection& col) const {
    const QString nm = m_txtName->text().trimmed();
    if (m_folderId.isEmpty()) {
        if (!nm.isEmpty()) col.name = nm;
        col.description = m_edDesc->toPlainText();
        col.authType = m_cmbAuth->currentText();
        col.authToken = m_txtToken->text();
        col.authUsername = m_txtUser->text();
        col.authPassword = m_txtPass->text();
        col.authKeyName = m_txtKeyName->text();
        col.authKeyValue = m_txtKeyVal->text();
        col.authKeyIn = m_cmbKeyIn->currentText();
        col.preRequest = m_edPre->toPlainText();
        col.tests = m_edTests->toPlainText();
        if (m_tblVars) col.variables = m_tblVars->items(false);
    } else if (auto* f = col.findFolderById(m_folderId)) {
        if (!nm.isEmpty()) f->name = nm;
        f->description = m_edDesc->toPlainText();
        f->authType = m_cmbAuth->currentText();
        f->authToken = m_txtToken->text();
        f->authUsername = m_txtUser->text();
        f->authPassword = m_txtPass->text();
        f->authKeyName = m_txtKeyName->text();
        f->authKeyValue = m_txtKeyVal->text();
        f->authKeyIn = m_cmbKeyIn->currentText();
        f->preRequest = m_edPre->toPlainText();
        f->tests = m_edTests->toPlainText();
    }
}

} // namespace ui
