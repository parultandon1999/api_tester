#include "ui/jwt_dialog.hpp"
#include "core/auth_tools.hpp"
#include "ui/dialogs.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>

namespace ui {

JwtDialog::JwtDialog(const QString& initialToken, QWidget* parent, bool dark)
    : QDialog(parent), m_dark(dark) {
    setWindowTitle(QStringLiteral("JWT Builder / Decoder / Verifier"));
    configureSubWindow(this, 760, 560);
    theme::applyNativeWindowStyle(this, dark);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 12);
    root->setSpacing(8);

    // Top row: encoded token input
    auto* hdrRow = new QHBoxLayout();
    hdrRow->addWidget(new QLabel(QStringLiteral("Encoded JWT:"), this));
    hdrRow->addStretch();
    auto* btnSample = new QPushButton(QStringLiteral("Sample"), this);
    connect(btnSample, &QPushButton::clicked, this, [this]() {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        m_cmbAlg->setCurrentText(QStringLiteral("HS256"));
        m_txtHeader->setPlainText(QStringLiteral("{\n  \"alg\": \"HS256\",\n  \"typ\": \"JWT\"\n}"));
        m_txtPayload->setPlainText(QStringLiteral("{\n  \"sub\": \"1234567890\",\n  \"name\": \"Ada Lovelace\",\n  \"iat\": %1,\n  \"exp\": %2\n}").arg(now).arg(now + 3600));
        if (m_txtSecret->text().isEmpty()) m_txtSecret->setText(QStringLiteral("your-256-bit-secret"));
        signToken();
    });
    auto* btnCopy = new QPushButton(QStringLiteral("Copy"), this);
    connect(btnCopy, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_txtToken->toPlainText().trimmed());
        Toast::success(this, QStringLiteral("JWT copied to clipboard."));
    });
    hdrRow->addWidget(btnSample);
    hdrRow->addWidget(btnCopy);
    root->addLayout(hdrRow);

    m_txtToken = new QPlainTextEdit(this);
    m_txtToken->setPlaceholderText(QStringLiteral("Paste a JWT (eyJ...) to decode & verify, or click Sign to build one…"));
    m_txtToken->setFixedHeight(88);
    connect(m_txtToken, &QPlainTextEdit::textChanged, this, &JwtDialog::decodeAndInspect);
    root->addWidget(m_txtToken);

    m_lblDecodeStatus = new QLabel(this);
    m_lblDecodeStatus->setWordWrap(true);
    root->addWidget(m_lblDecodeStatus);

    // Split decoded Header / Payload JSON editors
    auto* split = new QSplitter(Qt::Horizontal, this);

    auto* leftW = new QWidget(split);
    auto* leftL = new QVBoxLayout(leftW);
    leftL->setContentsMargins(0, 0, 4, 0);
    leftL->addWidget(new QLabel(QStringLiteral("Header (JSON):"), leftW));
    m_txtHeader = new QPlainTextEdit(leftW);
    m_txtHeader->setPlainText(QStringLiteral("{\n  \"alg\": \"HS256\",\n  \"typ\": \"JWT\"\n}"));
    leftL->addWidget(m_txtHeader, 1);

    auto* rightW = new QWidget(split);
    auto* rightL = new QVBoxLayout(rightW);
    rightL->setContentsMargins(4, 0, 0, 0);
    rightL->addWidget(new QLabel(QStringLiteral("Payload / Claims (JSON):"), rightW));
    m_txtPayload = new QPlainTextEdit(rightW);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    m_txtPayload->setPlainText(QStringLiteral("{\n  \"sub\": \"user-1\",\n  \"iat\": %1,\n  \"exp\": %2\n}").arg(now).arg(now + 3600));
    rightL->addWidget(m_txtPayload, 1);

    split->setSizes({260, 460});
    root->addWidget(split, 1);

    m_lblClaims = new QLabel(this);
    m_lblClaims->setWordWrap(true);
    m_lblClaims->setObjectName(QStringLiteral("hint"));
    root->addWidget(m_lblClaims);

    // Signing & Verification controls
    auto* form = new QFormLayout();
    form->setContentsMargins(0, 2, 0, 0);
    form->setSpacing(6);

    auto* algRow = new QHBoxLayout();
    m_cmbAlg = new QComboBox(this);
    m_cmbAlg->addItems({QStringLiteral("HS256"), QStringLiteral("HS384"), QStringLiteral("HS512"), QStringLiteral("none")});
    m_cmbAlg->setFixedWidth(110);
    algRow->addWidget(m_cmbAlg);
    m_txtSecret = new QLineEdit(this);
    m_txtSecret->setPlaceholderText(QStringLiteral("HMAC shared secret (for HS256 / HS384 / HS512)"));
    connect(m_txtSecret, &QLineEdit::textChanged, this, [this]() {
        if (!m_txtToken->toPlainText().trimmed().isEmpty()) verifyToken();
    });
    algRow->addWidget(m_txtSecret, 1);
    form->addRow(QStringLiteral("Algorithm & Secret:"), algRow);
    root->addLayout(form);

    m_lblVerifyStatus = new QLabel(this);
    m_lblVerifyStatus->setWordWrap(true);
    root->addWidget(m_lblVerifyStatus);

    // Bottom buttons
    auto* btnRow = new QHBoxLayout();
    auto* btnSign = new QPushButton(QStringLiteral("Build & Sign JWT"), this);
    btnSign->setObjectName(QStringLiteral("primary"));
    connect(btnSign, &QPushButton::clicked, this, &JwtDialog::signToken);
    auto* btnVerify = new QPushButton(QStringLiteral("Verify Signature"), this);
    connect(btnVerify, &QPushButton::clicked, this, &JwtDialog::verifyToken);
    m_btnApply = new QPushButton(QStringLiteral("Apply as Bearer Token"), this);
    connect(m_btnApply, &QPushButton::clicked, this, [this]() {
        const QString tok = m_txtToken->toPlainText().trimmed();
        if (tok.isEmpty()) return;
        m_resultToken = tok;
        emit applyTokenRequested(tok);
        accept();
    });
    auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::reject);

    btnRow->addWidget(btnSign);
    btnRow->addWidget(btnVerify);
    btnRow->addStretch();
    btnRow->addWidget(m_btnApply);
    btnRow->addWidget(btnClose);
    root->addLayout(btnRow);

    if (!initialToken.trimmed().isEmpty()) {
        m_txtToken->setPlainText(initialToken.trimmed());
    } else {
        decodeAndInspect();
    }
}

void JwtDialog::applyTone(QLabel* lbl, const QString& tone) {
    if (!lbl) return;
    lbl->setProperty("tone", tone);
    if (auto* st = lbl->style()) { st->unpolish(lbl); st->polish(lbl); }
}

void JwtDialog::decodeAndInspect() {
    const QString raw = m_txtToken->toPlainText().trimmed();
    if (raw.isEmpty()) {
        m_lblDecodeStatus->setText(QStringLiteral("Paste a JWT above or edit Header/Payload and click Build & Sign JWT."));
        applyTone(m_lblDecodeStatus, QStringLiteral("dim"));
        m_lblClaims->clear();
        m_lblVerifyStatus->clear();
        return;
    }

    const auto d = core::decodeJwt(raw);
    if (!d.validFormat) {
        m_lblDecodeStatus->setText(d.error);
        applyTone(m_lblDecodeStatus, QStringLiteral("error"));
        m_lblClaims->clear();
        m_lblVerifyStatus->clear();
        return;
    }

    m_lblDecodeStatus->setText(QStringLiteral("Decoded JWT · alg=%1%2")
        .arg(d.algorithm.isEmpty() ? QStringLiteral("?") : d.algorithm,
             d.type.isEmpty() ? QString() : QStringLiteral(" · typ=%1").arg(d.type)));
    applyTone(m_lblDecodeStatus, QStringLiteral("ok"));

    m_txtHeader->blockSignals(true);
    m_txtHeader->setPlainText(d.headerJson);
    m_txtHeader->blockSignals(false);
    m_txtPayload->blockSignals(true);
    m_txtPayload->setPlainText(d.payloadJson);
    m_txtPayload->blockSignals(false);
    if (!d.algorithm.isEmpty()) {
        const int idx = m_cmbAlg->findText(d.algorithm, Qt::MatchFixedString);
        if (idx >= 0) m_cmbAlg->setCurrentIndex(idx);
    }

    QStringList claims;
    if (!d.issuer.isEmpty()) claims << QStringLiteral("iss: %1").arg(d.issuer);
    if (!d.subject.isEmpty()) claims << QStringLiteral("sub: %1").arg(d.subject);
    if (!d.audience.isEmpty()) claims << QStringLiteral("aud: %1").arg(d.audience);
    if (!d.jwtId.isEmpty()) claims << QStringLiteral("jti: %1").arg(d.jwtId);
    if (d.hasIat) claims << QStringLiteral("iat: %1").arg(QDateTime::fromSecsSinceEpoch(d.iat).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    if (d.hasNbf) claims << QStringLiteral("nbf: %1%2").arg(QDateTime::fromSecsSinceEpoch(d.nbf).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                                                             d.isNotYetValid ? QStringLiteral(" (NOT YET VALID)") : QString());
    if (d.hasExp) claims << QStringLiteral("exp: %1%2").arg(QDateTime::fromSecsSinceEpoch(d.exp).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                                                             d.isExpired ? QStringLiteral(" (EXPIRED)") : QStringLiteral(" (valid)"));
    m_lblClaims->setText(claims.join(QStringLiteral("   ·   ")));

    if (!m_txtSecret->text().isEmpty() || d.algorithm.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0) {
        verifyToken();
    } else {
        m_lblVerifyStatus->setText(QStringLiteral("Enter a shared secret below to verify the signature."));
        applyTone(m_lblVerifyStatus, QStringLiteral("dim"));
    }
}

void JwtDialog::signToken() {
    QString err;
    const QString tok = core::encodeJwt(
        m_cmbAlg->currentText(),
        m_txtPayload->toPlainText(),
        m_txtSecret->text(),
        m_txtHeader->toPlainText(),
        &err);
    if (!err.isEmpty()) {
        m_lblVerifyStatus->setText(err);
        applyTone(m_lblVerifyStatus, QStringLiteral("error"));
        return;
    }
    m_txtToken->setPlainText(tok);
    m_resultToken = tok;
    verifyToken();
}

void JwtDialog::verifyToken() {
    const QString raw = m_txtToken->toPlainText().trimmed();
    if (raw.isEmpty()) return;
    const auto vr = core::verifyJwt(raw, m_txtSecret->text());
    m_lblVerifyStatus->setText(vr.statusText);
    applyTone(m_lblVerifyStatus, (vr.signatureValid && vr.timeValid) ? QStringLiteral("ok")
                                : (!vr.signatureValid ? QStringLiteral("error") : QStringLiteral("warn")));
}

} // namespace ui
