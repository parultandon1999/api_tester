#include "ui/console_drawer.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QHBoxLayout>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace ui {

ConsoleDrawer::ConsoleDrawer(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    setObjectName(QStringLiteral("consoleDrawer"));
    setAttribute(Qt::WA_StyledBackground, true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* hdr = new QWidget(this);
    hdr->setObjectName(QStringLiteral("panelHeader"));
    hdr->setFixedHeight(32);
    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(10, 0, 6, 0);
    hl->setSpacing(6);

    auto* title = new QLabel(QStringLiteral("CONSOLE"), hdr);
    title->setObjectName(QStringLiteral("sidebarTitle"));
    hl->addWidget(title);

    m_lblCount = new QLabel(QStringLiteral("0 entries"), hdr);
    m_lblCount->setObjectName(QStringLiteral("hint"));
    hl->addWidget(m_lblCount);

    m_cmbFilter = new QComboBox(hdr);
    m_cmbFilter->addItems({QStringLiteral("All"), QStringLiteral("Requests"), QStringLiteral("Errors"), QStringLiteral("Logs")});
    m_cmbFilter->setFixedWidth(96);
    m_cmbFilter->setFixedHeight(22);
    connect(m_cmbFilter, &QComboBox::currentTextChanged, this, [this]() { rebuildList(); });
    hl->addWidget(m_cmbFilter);

    m_txtFilter = new QLineEdit(hdr);
    m_txtFilter->setPlaceholderText(QStringLiteral("Filter console…"));
    m_txtFilter->setClearButtonEnabled(true);
    m_txtFilter->setMaximumWidth(240);
    m_txtFilter->setFixedHeight(22);
    connect(m_txtFilter, &QLineEdit::textChanged, this, [this]() { rebuildList(); });
    hl->addWidget(m_txtFilter);

    hl->addStretch(1);

    auto* btnCopy = new QPushButton(QStringLiteral("Copy"), hdr);
    btnCopy->setObjectName(QStringLiteral("flat"));
    btnCopy->setFixedHeight(22);
    connect(btnCopy, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_detail->toPlainText());
    });
    hl->addWidget(btnCopy);

    auto* btnClear = new QPushButton(QStringLiteral("Clear"), hdr);
    btnClear->setObjectName(QStringLiteral("flat"));
    btnClear->setFixedHeight(22);
    connect(btnClear, &QPushButton::clicked, this, &ConsoleDrawer::clear);
    hl->addWidget(btnClear);

    auto* btnClose = new QToolButton(hdr);
    btnClose->setObjectName(QStringLiteral("tabCloseBtn"));
    btnClose->setIcon(fluentIcon(QStringLiteral("close"), dark, 12));
    btnClose->setFixedSize(22, 22);
    btnClose->setToolTip(QStringLiteral("Hide Console"));
    connect(btnClose, &QToolButton::clicked, this, &ConsoleDrawer::closeRequested);
    hl->addWidget(btnClose);
    root->addWidget(hdr);

    auto* split = new QSplitter(Qt::Horizontal, this);
    m_list = new QListWidget(split);
    m_list->setFont(theme::monoFont(8));
    m_list->setUniformItemSizes(true);
    connect(m_list, &QListWidget::currentRowChanged, this, &ConsoleDrawer::showDetail);

    m_detail = new QPlainTextEdit(split);
    m_detail->setReadOnly(true);
    m_detail->setFont(theme::monoFont(8));
    m_detail->setPlaceholderText(QStringLiteral("Select a request or log entry to inspect wire headers, body, timing, and script logs."));
    split->setSizes({520, 480});
    root->addWidget(split, 1);
}

void ConsoleDrawer::setDark(bool dark) {
    m_dark = dark;
    if (auto* closeBtn = findChild<QToolButton*>(QStringLiteral("tabCloseBtn"))) {
        closeBtn->setIcon(fluentIcon(QStringLiteral("close"), dark, 12));
    }
    rebuildList();
}

void ConsoleDrawer::logResponse(const core::RequestData& req, const core::ResponseData& resp) {
    ConsoleEntry e;
    e.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    e.method = req.method.toUpper();
    e.statusCode = resp.statusCode;
    e.elapsedMs = resp.elapsedMs;
    e.sizeBytes = resp.sizeBytes;
    e.summary = !resp.sentUrl.isEmpty() ? resp.sentUrl : (!resp.url.isEmpty() ? resp.url : req.url);
    e.kind = (!resp.error.isEmpty() || resp.statusCode >= 400 || resp.statusCode == 0) ? QStringLiteral("error") : QStringLiteral("http");
    if (e.kind == QLatin1String("error")) ++m_errorCount;

    QString d;
    d += QStringLiteral("=== %1 %2 ===\n").arg(e.method, e.summary);
    d += QStringLiteral("Time: %1   Status: %2 %3   Duration: %4 ms   Size: %5   Protocol: %6\n")
        .arg(e.timestamp).arg(resp.statusCode).arg(resp.reason)
        .arg(resp.elapsedMs, 0, 'f', 1).arg(resp.sizeLabel(), resp.httpVersion);
    if (!resp.error.isEmpty()) d += QStringLiteral("Error: %1\n").arg(resp.error);

    if (!resp.redirects.isEmpty()) {
        d += QStringLiteral("\n--- Redirects (%1) ---\n").arg(resp.redirects.size());
        for (const auto& rd : resp.redirects) d += QStringLiteral("  -> %1\n").arg(rd);
    }
    d += QStringLiteral("\n--- Timing Breakdown ---\nDNS: %1 ms   Connect: %2 ms   TLS: %3 ms   TTFB: %4 ms   Download: %5 ms\n")
        .arg(resp.dnsMs, 0, 'f', 1).arg(resp.connectMs, 0, 'f', 1).arg(resp.tlsMs, 0, 'f', 1)
        .arg(resp.ttfbMs, 0, 'f', 1).arg(resp.downloadMs, 0, 'f', 1);

    const auto& hdrMap = !resp.sentHeaders.isEmpty() ? resp.sentHeaders : req.headers;
    d += QStringLiteral("\n--- Request Headers ---\n");
    for (auto it = hdrMap.constBegin(); it != hdrMap.constEnd(); ++it) {
        d += QStringLiteral("%1: %2\n").arg(it.key(), it.value());
    }
    const QString& sentB = !resp.sentBody.isEmpty() ? resp.sentBody : req.body;
    if (!sentB.trimmed().isEmpty()) {
        d += QStringLiteral("\n--- Request Body ---\n%1\n").arg(sentB.left(4000));
    }
    d += QStringLiteral("\n--- Response Headers ---\n");
    for (auto it = resp.headers.constBegin(); it != resp.headers.constEnd(); ++it) {
        d += QStringLiteral("%1: %2\n").arg(it.key(), it.value());
    }
    if (!resp.body.isEmpty()) {
        d += QStringLiteral("\n--- Response Body (preview) ---\n%1\n").arg(resp.body.left(4000));
    }
    if (!resp.scriptLogs.isEmpty()) {
        d += QStringLiteral("\n--- Script Logs ---\n");
        for (const auto& l : resp.scriptLogs) d += QStringLiteral("%1\n").arg(l);
    }
    e.detail = d;
    m_entries.prepend(e);
    while (m_entries.size() > 300) m_entries.removeLast();

    for (const auto& l : resp.scriptLogs) logMessage(QStringLiteral("log"), l);

    rebuildList();
    emit countsChanged(m_entries.size(), m_errorCount);
}

void ConsoleDrawer::logMessage(const QString& level, const QString& text) {
    ConsoleEntry e;
    e.timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    e.kind = (level == QLatin1String("error")) ? QStringLiteral("error") : QStringLiteral("log");
    e.method = level.toUpper();
    e.summary = text;
    e.detail = QStringLiteral("[%1] %2: %3").arg(e.timestamp, e.method, text);
    if (e.kind == QLatin1String("error")) ++m_errorCount;
    m_entries.prepend(e);
    while (m_entries.size() > 300) m_entries.removeLast();
    rebuildList();
    emit countsChanged(m_entries.size(), m_errorCount);
}

void ConsoleDrawer::clear() {
    m_entries.clear();
    m_errorCount = 0;
    m_list->clear();
    m_detail->clear();
    m_lblCount->setText(QStringLiteral("0 entries"));
    emit countsChanged(0, 0);
}

void ConsoleDrawer::rebuildList() {
    const QString mode = m_cmbFilter ? m_cmbFilter->currentText() : QStringLiteral("All");
    const QString needle = m_txtFilter ? m_txtFilter->text().trimmed().toLower() : QString();
    const auto c = theme::colors(m_dark ? 1 : 0);

    m_list->clear();
    for (int i = 0; i < m_entries.size(); ++i) {
        const auto& e = m_entries[i];
        if (mode == QLatin1String("Requests") && e.statusCode == 0 && e.kind != QLatin1String("http")) continue;
        if (mode == QLatin1String("Errors") && e.kind != QLatin1String("error")) continue;
        if (mode == QLatin1String("Logs") && e.kind != QLatin1String("log")) continue;
        if (!needle.isEmpty() && !e.summary.toLower().contains(needle) && !e.detail.toLower().contains(needle)) continue;

        QString line;
        QColor fg(c["text"]);
        if (e.kind == QLatin1String("http") || (e.statusCode > 0)) {
            line = QStringLiteral("%1  %2  %3   [%4 · %5 ms]")
                .arg(e.timestamp.left(8), e.method.leftJustified(6), e.summary,
                     QString::number(e.statusCode), QString::number(static_cast<int>(e.elapsedMs)));
            fg = QColor(theme::statusColor(e.statusCode, m_dark));
        } else {
            line = QStringLiteral("%1  %2  %3").arg(e.timestamp.left(8), e.method.leftJustified(6), e.summary);
            if (e.kind == QLatin1String("error")) fg = QColor(c["error"]);
            else fg = QColor(c["text_dim"]);
        }
        auto* item = new QListWidgetItem(line, m_list);
        item->setData(Qt::UserRole, i);
        item->setForeground(fg);
    }
    m_lblCount->setText(QStringLiteral("%1 entries%2")
        .arg(m_entries.size())
        .arg(m_errorCount > 0 ? QStringLiteral(" · %1 err").arg(m_errorCount) : QString()));
}

void ConsoleDrawer::showDetail(int row) {
    if (row < 0 || row >= m_list->count()) return;
    const int idx = m_list->item(row)->data(Qt::UserRole).toInt();
    if (idx >= 0 && idx < m_entries.size()) {
        m_detail->setPlainText(m_entries[idx].detail);
    }
}

} // namespace ui
