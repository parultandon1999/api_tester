#include "ui/code_dialog.hpp"
#include "core/codegen.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/dialogs.hpp"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>

namespace ui {

CodeGenDialog::CodeGenDialog(const core::RequestData& req, QWidget* parent, bool dark)
    : QDialog(parent), m_req(req) {
    setWindowTitle(QStringLiteral("Generate Code"));
    configureSubWindow(this, 840, 620);
    theme::applyNativeWindowStyle(this, theme::isDark());

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* top = new QHBoxLayout();
    top->addWidget(new QLabel(QStringLiteral("Language:"), this));
    m_cmbLang = new QComboBox(this);
    m_cmbLang->addItems(core::codegenLanguages());
    connect(m_cmbLang, &QComboBox::currentTextChanged, this, &CodeGenDialog::render);
    top->addWidget(m_cmbLang, 1);

    auto* btnCopy = new QPushButton(QStringLiteral("Copy"), this);
    btnCopy->setObjectName(QStringLiteral("primary"));
    connect(btnCopy, &QPushButton::clicked, this, &CodeGenDialog::copyCurrent);
    top->addWidget(btnCopy);

    auto* btnSave = new QPushButton(QStringLiteral("Save as…"), this);
    connect(btnSave, &QPushButton::clicked, this, &CodeGenDialog::saveAs);
    top->addWidget(btnSave);

    auto* btnAll = new QPushButton(QStringLiteral("Copy all"), this);
    connect(btnAll, &QPushButton::clicked, this, &CodeGenDialog::copyAll);
    top->addWidget(btnAll);
    lay->addLayout(top);

    m_editor = new CodeEditor(QStringLiteral("javascript"), this, dark);
    m_editor->setReadOnly(true);
    lay->addWidget(m_editor, 1);

    m_lblStatus = new QLabel(this);
    m_lblStatus->setStyleSheet(QStringLiteral("color: %1;").arg(theme::colors(dark ? 1 : 0)["text_dim"]));
    lay->addWidget(m_lblStatus);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(btns);

    render(m_cmbLang->currentText());
}

void CodeGenDialog::render(const QString& language) {
    const QString code = core::generateCode(m_req, language);
    m_editor->setLanguage(core::highlightHintForLanguage(language));
    m_editor->setPlainText(code);
    m_lblStatus->setText(QStringLiteral("%1 lines · %2 characters").arg(code.count(QLatin1Char('\n')) + 1).arg(code.size()));
}

void CodeGenDialog::copyCurrent() {
    QGuiApplication::clipboard()->setText(m_editor->toPlainText());
    m_lblStatus->setText(QStringLiteral("Copied to clipboard."));
}

void CodeGenDialog::copyAll() {
    QStringList blocks;
    for (const auto& [name, code] : core::generateAllCode(m_req)) {
        blocks << QStringLiteral("%1\n%2\n%1\n%3").arg(QString(60, QLatin1Char('=')), name, code);
    }
    QGuiApplication::clipboard()->setText(blocks.join(QStringLiteral("\n\n")));
    m_lblStatus->setText(QStringLiteral("Copied %1 languages to clipboard.").arg(core::codegenLanguages().size()));
}

void CodeGenDialog::saveAs() {
    const QString lang = m_cmbLang->currentText();
    const QString ext = core::extensionForLanguage(lang);
    const QString name = (m_req.name.isEmpty() ? QStringLiteral("request") : m_req.name).replace(QLatin1Char(' '), QLatin1Char('_')).toLower();
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save generated code"), name + QLatin1Char('.') + ext);
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        dialogs::warning(this, QStringLiteral("Save failed"), f.errorString());
        return;
    }
    f.write(m_editor->toPlainText().toUtf8());
    m_lblStatus->setText(QStringLiteral("Saved to ") + path);
}

// ---------------------------------------------------------------------------
// CurlImportDialog
// ---------------------------------------------------------------------------
CurlImportDialog::CurlImportDialog(QWidget* parent, bool dark)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("Import from cURL"));
    configureSubWindow(this, 760, 480);
    theme::applyNativeWindowStyle(this, theme::isDark());

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* info = new QLabel(QStringLiteral(
        "Paste a cURL command — Chrome / Firefox / Edge \"Copy as cURL\" all work. "
        "Multi-line continuations (\\, ^, `) are handled automatically."), this);
    info->setWordWrap(true);
    info->setStyleSheet(QStringLiteral("color: %1;").arg(theme::colors(dark ? 1 : 0)["text_dim"]));
    lay->addWidget(info);

    m_editor = new CodeEditor(QStringLiteral("bash"), this, dark);
    m_editor->setPlaceholderText(QStringLiteral(
        "curl 'https://api.example.com/v1/users?page=2' \\\n"
        "  -H 'Authorization: Bearer TOKEN' \\\n"
        "  -H 'Content-Type: application/json' \\\n"
        "  --data '{\"name\": \"Ada\"}'"));
    connect(m_editor, &QPlainTextEdit::textChanged, this, &CurlImportDialog::updatePreview);
    lay->addWidget(m_editor, 1);

    auto* row = new QHBoxLayout();
    auto* btnPaste = new QPushButton(QStringLiteral("Paste from clipboard"), this);
    connect(btnPaste, &QPushButton::clicked, this, &CurlImportDialog::pasteClipboard);
    row->addWidget(btnPaste);
    row->addStretch(1);
    lay->addLayout(row);

    m_lblPreview = new QLabel(QStringLiteral("Waiting for input…"), this);
    m_lblPreview->setWordWrap(true);
    m_lblPreview->setTextFormat(Qt::PlainText);
    m_lblPreview->setStyleSheet(QStringLiteral("color: %1;").arg(theme::colors(dark ? 1 : 0)["text_dim"]));
    lay->addWidget(m_lblPreview);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okBtn = btns->button(QDialogButtonBox::Ok);
    m_okBtn->setText(QStringLiteral("Import"));
    m_okBtn->setEnabled(false);
    connect(btns, &QDialogButtonBox::accepted, this, &CurlImportDialog::onAccept);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(btns);

    pasteClipboard();
}

void CurlImportDialog::pasteClipboard() {
    const QString text = QGuiApplication::clipboard()->text().trimmed();
    if (text.startsWith(QLatin1String("curl"), Qt::CaseInsensitive)) {
        m_editor->setPlainText(text);
    }
}

void CurlImportDialog::updatePreview() {
    const QString text = m_editor->toPlainText().trimmed();
    if (text.isEmpty()) {
        m_lblPreview->setText(QStringLiteral("Waiting for input…"));
        m_okBtn->setEnabled(false);
        return;
    }
    auto parsed = core::parseCurl(text);
    if (!parsed.has_value()) {
        m_lblPreview->setText(QStringLiteral("Could not parse that. It should start with `curl` and include a URL."));
        m_okBtn->setEnabled(false);
        return;
    }
    QStringList bits = {parsed->method + QStringLiteral("  ") + parsed->url};
    if (!parsed->params.isEmpty()) bits << QStringLiteral("%1 param(s)").arg(parsed->params.size());
    if (!parsed->headers.isEmpty()) bits << QStringLiteral("%1 header(s)").arg(parsed->headers.size());
    if (!parsed->cookies.isEmpty()) bits << QStringLiteral("%1 cookie(s)").arg(parsed->cookies.size());
    if (parsed->authType != QLatin1String("none")) bits << (QStringLiteral("auth: ") + parsed->authType);
    if (!parsed->body.isEmpty()) bits << QStringLiteral("%1 body (%2 bytes)").arg(parsed->bodyType).arg(parsed->body.size());
    if (!parsed->formFields.isEmpty()) bits << QStringLiteral("%1 form field(s)").arg(parsed->formFields.size());
    if (!parsed->verifySsl) bits << QStringLiteral("SSL verify off");
    m_lblPreview->setText(QStringLiteral("Will import →  ") + bits.join(QStringLiteral("  ·  ")));
    m_okBtn->setEnabled(true);
}

void CurlImportDialog::onAccept() {
    auto parsed = core::parseCurl(m_editor->toPlainText());
    if (!parsed.has_value()) {
        dialogs::warning(this, QStringLiteral("Cannot import"), QStringLiteral("Invalid cURL command."));
        return;
    }
    m_result = std::move(parsed);
    accept();
}

} // namespace ui
