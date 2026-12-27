#include "ui/openapi_editor_dialog.hpp"
#include "ui/dialogs.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace ui {

OpenApiEditorDialog::OpenApiEditorDialog(
    const QList<core::Collection>& collections,
    QWidget* parent,
    bool dark)
    : QDialog(parent), m_dark(dark), m_collections(collections) {
    setWindowTitle(QStringLiteral("OpenAPI Live Editor & Bi-directional Sync"));
    configureSubWindow(this, 1020, 680);
    theme::applyNativeWindowStyle(this, dark);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 12);
    root->setSpacing(8);

    // Toolbar row
    auto* tb = new QHBoxLayout();
    auto* btnLoad = new QPushButton(QStringLiteral("Open File…"), this);
    connect(btnLoad, &QPushButton::clicked, this, &OpenApiEditorDialog::loadFile);
    auto* btnSave = new QPushButton(QStringLiteral("Save File…"), this);
    connect(btnSave, &QPushButton::clicked, this, &OpenApiEditorDialog::saveFile);

    m_cmbCol = new QComboBox(this);
    for (const auto& c : m_collections) m_cmbCol->addItem(c.name, c.id);
    auto* btnPull = new QPushButton(QStringLiteral("Pull ← Collection"), this);
    connect(btnPull, &QPushButton::clicked, this, &OpenApiEditorDialog::pullFromCollection);
    auto* btnPush = new QPushButton(QStringLiteral("Sync → Collection"), this);
    btnPush->setObjectName(QStringLiteral("primary"));
    connect(btnPush, &QPushButton::clicked, this, &OpenApiEditorDialog::pushToCollection);

    tb->addWidget(btnLoad);
    tb->addWidget(btnSave);
    tb->addSpacing(12);
    tb->addWidget(m_cmbCol, 1);
    tb->addWidget(btnPull);
    tb->addWidget(btnPush);
    root->addLayout(tb);

    m_lblStatus = new QLabel(this);
    root->addWidget(m_lblStatus);

    auto* split = new QSplitter(Qt::Horizontal, this);
    m_editor = new QPlainTextEdit(split);
    m_editor->setFont(theme::monoFont(9));
    m_editor->setPlainText(QStringLiteral(
        "openapi: 3.0.3\n"
        "info:\n"
        "  title: Sample API\n"
        "  version: 1.0.0\n"
        "servers:\n"
        "  - url: https://api.example.com\n"
        "paths:\n"
        "  /users:\n"
        "    get:\n"
        "      summary: List users\n"
        "      responses:\n"
        "        '200':\n"
        "          description: OK\n"));

    auto* rightW = new QWidget(split);
    auto* rl = new QVBoxLayout(rightW);
    rl->setContentsMargins(6, 0, 0, 0);
    rl->addWidget(new QLabel(QStringLiteral("Live Endpoint Preview"), rightW));
    m_tree = new QTreeWidget(rightW);
    m_tree->setHeaderLabels({QStringLiteral("Method"), QStringLiteral("Name / Path")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    rl->addWidget(m_tree, 2);

    rl->addWidget(new QLabel(QStringLiteral("Validation Issues"), rightW));
    m_issues = new QListWidget(rightW);
    m_issues->setFont(theme::monoFont(9));
    m_issues->setMaximumHeight(140);
    rl->addWidget(m_issues, 1);

    split->setSizes({560, 420});
    root->addWidget(split, 1);

    auto* foot = new QHBoxLayout();
    foot->addStretch();
    auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
    foot->addWidget(btnClose);
    root->addLayout(foot);

    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(260);
    connect(m_debounce, &QTimer::timeout, this, &OpenApiEditorDialog::validateNow);
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() { m_debounce->start(); });

    validateNow();
}

void OpenApiEditorDialog::validateNow() {
    m_lastRes = core::validateOpenApiSpec(m_editor->toPlainText());
    const auto c = theme::colors(m_dark ? 1 : 0);
    m_tree->clear();
    m_issues->clear();

    if (m_lastRes.valid) {
        m_lblStatus->setText(QStringLiteral("VALID · OpenAPI %1 · \"%2\" · %3 path(s), %4 operation(s)")
            .arg(m_lastRes.specVersion, m_lastRes.title).arg(m_lastRes.pathCount).arg(m_lastRes.operationCount));
        m_lblStatus->setProperty("tone", QStringLiteral("ok"));

        QList<core::RequestItem> reqs;
        m_lastRes.collection.collectRequests(reqs);
        for (const auto& r : reqs) {
            auto* it = new QTreeWidgetItem(m_tree, {r.method, r.name + QStringLiteral("  (") + r.url + QLatin1Char(')')});
            it->setForeground(0, QColor(theme::methodColor(r.method, m_dark)));
        }
    } else {
        m_lblStatus->setText(QStringLiteral("INVALID · %1 error(s)").arg(m_lastRes.errors.size()));
        m_lblStatus->setProperty("tone", QStringLiteral("error"));
    }
    if (auto* st = m_lblStatus->style()) { st->unpolish(m_lblStatus); st->polish(m_lblStatus); }

    for (const auto& e : m_lastRes.errors) {
        auto* it = new QListWidgetItem(QStringLiteral("ERROR: ") + e, m_issues);
        it->setForeground(QColor(c["error"]));
    }
    for (const auto& w : m_lastRes.warnings) {
        auto* it = new QListWidgetItem(QStringLiteral("WARN: ") + w, m_issues);
        it->setForeground(QColor(c["warn"]));
    }
    if (m_lastRes.errors.isEmpty() && m_lastRes.warnings.isEmpty()) {
        auto* it = new QListWidgetItem(QStringLiteral("No validation issues."), m_issues);
        it->setForeground(QColor(c["ok"]));
    }
}

void OpenApiEditorDialog::loadFile() {
    const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Open OpenAPI Spec"), {},
                                                   QStringLiteral("OpenAPI (*.yaml *.yml *.json);;All files (*)"));
    if (p.isEmpty()) return;
    QFile f(p);
    if (f.open(QIODevice::ReadOnly)) {
        m_editor->setPlainText(QString::fromUtf8(f.readAll()));
        validateNow();
    }
}

void OpenApiEditorDialog::saveFile() {
    const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Save OpenAPI Spec"),
                                                   QStringLiteral("openapi.yaml"),
                                                   QStringLiteral("YAML (*.yaml);;JSON (*.json)"));
    if (p.isEmpty()) return;
    QFile f(p);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (p.endsWith(QLatin1String(".json"), Qt::CaseInsensitive) && m_lastRes.valid) {
            f.write(core::collectionToOpenApiJson(m_lastRes.collection).dump(2).c_str());
        } else {
            f.write(m_editor->toPlainText().toUtf8());
        }
        Toast::success(this, QStringLiteral("Saved OpenAPI specification."));
    }
}

void OpenApiEditorDialog::pullFromCollection() {
    const int idx = m_cmbCol->currentIndex();
    if (idx < 0 || idx >= m_collections.size()) {
        Toast::warning(this, QStringLiteral("Select a collection first."));
        return;
    }
    m_editor->setPlainText(core::collectionToOpenApiYaml(m_collections[idx]));
    validateNow();
    Toast::success(this, QStringLiteral("Generated OpenAPI spec from \"%1\".").arg(m_collections[idx].name));
}

void OpenApiEditorDialog::pushToCollection() {
    validateNow();
    if (!m_lastRes.valid) {
        dialogs::warning(this, QStringLiteral("OpenAPI Sync"), QStringLiteral("Fix validation errors before syncing to a collection."));
        return;
    }
    emit collectionSynced(m_lastRes.collection);
    Toast::success(this, QStringLiteral("Synced \"%1\" (%2 operations) into Collections.")
        .arg(m_lastRes.collection.name).arg(m_lastRes.operationCount));
}

} // namespace ui
