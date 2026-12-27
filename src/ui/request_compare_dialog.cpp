#include "ui/request_compare_dialog.hpp"
#include "core/request_diff.hpp"
#include "ui/diff_dialog.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

namespace ui {

RequestCompareDialog::RequestCompareDialog(
    const QList<core::RequestItem>& requests,
    QWidget* parent,
    bool dark)
    : QDialog(parent), m_dark(dark), m_requests(requests) {
    setWindowTitle(QStringLiteral("Compare Requests (Request vs. Request)"));
    configureSubWindow(this, 860, 560);
    theme::applyNativeWindowStyle(this, dark);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 12);
    root->setSpacing(8);

    auto* pickRow = new QHBoxLayout();
    m_cmbLeft = new QComboBox(this);
    m_cmbRight = new QComboBox(this);
    for (int i = 0; i < m_requests.size(); ++i) {
        const auto& r = m_requests[i];
        const QString lbl = QStringLiteral("%1  %2  —  %3").arg(r.method, r.name, r.url.left(42));
        m_cmbLeft->addItem(lbl, i);
        m_cmbRight->addItem(lbl, i);
    }
    if (m_requests.size() > 1) m_cmbRight->setCurrentIndex(1);

    auto* btnSwap = new QPushButton(QStringLiteral("⇄"), this);
    btnSwap->setFixedWidth(36);
    btnSwap->setToolTip(QStringLiteral("Swap left and right requests"));
    connect(btnSwap, &QPushButton::clicked, this, [this]() {
        const int l = m_cmbLeft->currentIndex();
        m_cmbLeft->setCurrentIndex(m_cmbRight->currentIndex());
        m_cmbRight->setCurrentIndex(l);
    });

    pickRow->addWidget(new QLabel(QStringLiteral("A:"), this));
    pickRow->addWidget(m_cmbLeft, 1);
    pickRow->addWidget(btnSwap);
    pickRow->addWidget(new QLabel(QStringLiteral("B:"), this));
    pickRow->addWidget(m_cmbRight, 1);
    root->addLayout(pickRow);

    m_lblSummary = new QLabel(this);
    root->addWidget(m_lblSummary);

    m_tbl = new QTableWidget(0, 4, this);
    m_tbl->setHorizontalHeaderLabels({QStringLiteral("Section"), QStringLiteral("Field"), QStringLiteral("Request A"), QStringLiteral("Request B")});
    m_tbl->verticalHeader()->setVisible(false);
    m_tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tbl->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_tbl->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(m_tbl, 1);

    auto* foot = new QHBoxLayout();
    auto* btnTextDiff = new QPushButton(QStringLiteral("Open Side-by-Side LCS Diff…"), this);
    btnTextDiff->setObjectName(QStringLiteral("primary"));
    connect(btnTextDiff, &QPushButton::clicked, this, &RequestCompareDialog::openTextDiff);
    auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
    foot->addWidget(btnTextDiff);
    foot->addStretch();
    foot->addWidget(btnClose);
    root->addLayout(foot);

    connect(m_cmbLeft, &QComboBox::currentIndexChanged, this, [this](int) { refreshDiff(); });
    connect(m_cmbRight, &QComboBox::currentIndexChanged, this, [this](int) { refreshDiff(); });
    refreshDiff();
}

void RequestCompareDialog::refreshDiff() {
    m_tbl->setRowCount(0);
    if (m_requests.isEmpty()) {
        m_lblSummary->setText(QStringLiteral("No saved requests to compare yet."));
        return;
    }
    const int li = m_cmbLeft->currentIndex();
    const int ri = m_cmbRight->currentIndex();
    if (li < 0 || ri < 0 || li >= m_requests.size() || ri >= m_requests.size()) return;

    const auto diffs = core::compareRequests(m_requests[li], m_requests[ri]);
    if (diffs.isEmpty()) {
        m_lblSummary->setText(QStringLiteral("Identical — no differences found."));
        m_lblSummary->setProperty("tone", QStringLiteral("ok"));
    } else {
        m_lblSummary->setText(QStringLiteral("%1 difference(s) found.").arg(diffs.size()));
        m_lblSummary->setProperty("tone", QStringLiteral("warn"));
    }
    if (auto* st = m_lblSummary->style()) { st->unpolish(m_lblSummary); st->polish(m_lblSummary); }

    const auto c = theme::colors(m_dark ? 1 : 0);
    for (const auto& d : diffs) {
        const int r = m_tbl->rowCount();
        m_tbl->insertRow(r);
        m_tbl->setItem(r, 0, new QTableWidgetItem(d.section));
        m_tbl->setItem(r, 1, new QTableWidgetItem(d.name));
        auto* il = new QTableWidgetItem(d.leftValue);
        auto* ir = new QTableWidgetItem(d.rightValue);
        if (d.status == QLatin1String("removed")) {
            il->setForeground(QColor(c["error"]));
            ir->setForeground(QColor(c["text_dim"]));
        } else if (d.status == QLatin1String("added")) {
            il->setForeground(QColor(c["text_dim"]));
            ir->setForeground(QColor(c["ok"]));
        } else {
            il->setForeground(QColor(c["warn"]));
            ir->setForeground(QColor(c["accent"]));
        }
        m_tbl->setItem(r, 2, il);
        m_tbl->setItem(r, 3, ir);
    }
}

void RequestCompareDialog::openTextDiff() {
    const int li = m_cmbLeft->currentIndex();
    const int ri = m_cmbRight->currentIndex();
    if (li < 0 || ri < 0 || li >= m_requests.size() || ri >= m_requests.size()) return;
    const auto& l = m_requests[li];
    const auto& r = m_requests[ri];
    ResponseDiffDialog dlg(
        QStringLiteral("%1 %2").arg(l.method, l.name), core::formatRequestForDiff(l),
        QStringLiteral("%1 %2").arg(r.method, r.name), core::formatRequestForDiff(r),
        this, m_dark);
    dlg.exec();
}

} // namespace ui
