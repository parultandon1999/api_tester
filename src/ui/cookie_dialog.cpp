#include "ui/cookie_dialog.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/validators.hpp"
#include "ui/dialogs.hpp"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

CookieManagerDialog::CookieManagerDialog(core::RequestEngine* engine, QWidget* parent, bool /*dark*/)
    : QDialog(parent), m_engine(engine) {
    setWindowTitle(QStringLiteral("Cookie Manager"));
    configureSubWindow(this, 820, 480);
    theme::applyNativeWindowStyle(this, theme::isDark());

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* top = new QHBoxLayout();
    m_filter = new QLineEdit(this);
    m_filter->setPlaceholderText(QStringLiteral("Filter by domain or cookie name…"));
    m_filter->setClearButtonEnabled(true);
    connect(m_filter, &QLineEdit::textChanged, this, &CookieManagerDialog::applyFilter);
    top->addWidget(m_filter, 1);

    auto* btnAdd = new QPushButton(QStringLiteral("+ Add Cookie"), this);
    connect(btnAdd, &QPushButton::clicked, this, &CookieManagerDialog::addCookie);
    top->addWidget(btnAdd);

    auto* btnDel = new QPushButton(QStringLiteral("Delete Selected"), this);
    connect(btnDel, &QPushButton::clicked, this, &CookieManagerDialog::deleteSelected);
    top->addWidget(btnDel);

    auto* btnClear = new QPushButton(QStringLiteral("Clear All"), this);
    btnClear->setObjectName(QStringLiteral("danger"));
    connect(btnClear, &QPushButton::clicked, this, &CookieManagerDialog::clearAll);
    top->addWidget(btnClear);
    lay->addLayout(top);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Domain"), QStringLiteral("Name"), QStringLiteral("Value"),
                                        QStringLiteral("Path"), QStringLiteral("Secure"), QStringLiteral("HttpOnly")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->resizeSection(0, 170);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_table->horizontalHeader()->resizeSection(1, 140);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->resizeSection(3, 80);
    m_table->horizontalHeader()->resizeSection(4, 65);
    m_table->horizontalHeader()->resizeSection(5, 72);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem*) {
        if (!m_loading) saveEdits();
    });
    lay->addWidget(m_table, 1);

    auto* hint = new QLabel(QStringLiteral("Cookies stored here are automatically sent when \"Send and store cookies\" is enabled."), this);
    hint->setObjectName(QStringLiteral("hint"));
    lay->addWidget(hint);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(btns, &QDialogButtonBox::rejected, this, [this]() { saveEdits(); accept(); });
    lay->addWidget(btns);

    reload();
}

void CookieManagerDialog::reload() {
    m_loading = true;
    m_cookies = m_engine ? m_engine->cookies() : QList<core::CookieItem>{};
    m_table->setRowCount(0);
    for (const auto& c : m_cookies) {
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        m_table->setItem(r, 0, new QTableWidgetItem(c.domain));
        m_table->setItem(r, 1, new QTableWidgetItem(c.name));
        m_table->setItem(r, 2, new QTableWidgetItem(c.value));
        m_table->setItem(r, 3, new QTableWidgetItem(c.path));
        auto* sec = new QTableWidgetItem(c.secure ? QStringLiteral("Yes") : QStringLiteral("No"));
        sec->setCheckState(c.secure ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(r, 4, sec);
        auto* http = new QTableWidgetItem(c.httpOnly ? QStringLiteral("Yes") : QStringLiteral("No"));
        http->setCheckState(c.httpOnly ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(r, 5, http);
    }
    m_loading = false;
    applyFilter();
}

void CookieManagerDialog::applyFilter() {
    const QString needle = m_filter->text().trimmed().toLower();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QString d = m_table->item(r, 0) ? m_table->item(r, 0)->text().toLower() : QString();
        const QString n = m_table->item(r, 1) ? m_table->item(r, 1)->text().toLower() : QString();
        m_table->setRowHidden(r, !needle.isEmpty() && !d.contains(needle) && !n.contains(needle));
    }
}

void CookieManagerDialog::addCookie() {
    core::CookieItem c;
    c.domain = QStringLiteral("localhost");
    c.name = QStringLiteral("session");
    c.value = QStringLiteral("value");
    c.path = QStringLiteral("/");
    if (m_engine) m_engine->upsertCookie(c);
    reload();
    if (m_table->rowCount() > 0) {
        m_table->setCurrentCell(m_table->rowCount() - 1, 0);
        m_table->editItem(m_table->item(m_table->rowCount() - 1, 0));
    }
}

void CookieManagerDialog::deleteSelected() {
    QSet<int> rows;
    for (const auto& idx : m_table->selectionModel()->selectedIndexes()) rows.insert(idx.row());
    QList<int> sorted = rows.values();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    for (int r : sorted) m_table->removeRow(r);
    saveEdits();
}

void CookieManagerDialog::clearAll() {
    if (dialogs::question(this, QStringLiteral("Clear cookies"), QStringLiteral("Remove all cookies from the shared jar?")) != QMessageBox::Yes) return;
    if (m_engine) m_engine->clearCookies();
    reload();
}

void CookieManagerDialog::saveEdits() {
    QList<core::CookieItem> out;
    QStringList errs;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        core::CookieItem c;
        c.domain = m_table->item(r, 0) ? m_table->item(r, 0)->text().trimmed() : QString();
        c.name = m_table->item(r, 1) ? m_table->item(r, 1)->text().trimmed() : QString();
        c.value = m_table->item(r, 2) ? m_table->item(r, 2)->text() : QString();
        c.path = m_table->item(r, 3) ? m_table->item(r, 3)->text().trimmed() : QStringLiteral("/");
        c.secure = m_table->item(r, 4) && m_table->item(r, 4)->checkState() == Qt::Checked;
        c.httpOnly = m_table->item(r, 5) && m_table->item(r, 5)->checkState() == Qt::Checked;
        if (c.name.isEmpty()) continue;
        const auto nr = validate::cookieName(c.name);
        const auto dr = validate::cookieDomain(c.domain);
        const auto vr = validate::headerValue(c.value);
        if (!nr.valid) { errs << QStringLiteral("Row %1: %2").arg(r + 1).arg(nr.message); continue; }
        if (!dr.valid) { errs << QStringLiteral("Row %1: %2").arg(r + 1).arg(dr.message); continue; }
        if (!vr.valid) { errs << QStringLiteral("Row %1: %2").arg(r + 1).arg(vr.message); continue; }
        if (!c.path.startsWith(QLatin1Char('/'))) c.path.prepend(QLatin1Char('/'));
        out.append(c);
    }
    if (!errs.isEmpty()) {
        dialogs::warning(this, QStringLiteral("Invalid cookie skipped"), errs.join(QLatin1Char('\n')));
    }
    if (m_engine) m_engine->setCookies(out);
}

} // namespace ui
