#include "ui/welcome_tab.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"

#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace ui {

WelcomeTab::WelcomeTab(const QList<core::HistoryEntry>& recent, QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark), m_recent(recent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(32, 28, 32, 24);
    outer->setSpacing(14);

    auto* titleRow = new QHBoxLayout();
    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(4);
    auto* title = new QLabel(QStringLiteral("Recent Requests"), this);
    title->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600;"));
    titleCol->addWidget(title);

    auto* sub = new QLabel(QStringLiteral("Select a request from Collections, press Ctrl+T for a new tab, or drop a .json / .yaml / .har file anywhere."), this);
    sub->setObjectName(QStringLiteral("hint"));
    sub->setWordWrap(true);
    titleCol->addWidget(sub);
    titleRow->addLayout(titleCol, 1);

    auto* btnNew = new QPushButton(QStringLiteral("New Request"), this);
    btnNew->setObjectName(QStringLiteral("primary"));
    btnNew->setIcon(fluentIcon(QStringLiteral("plus"), m_dark, 14, QColor(Qt::white)));
    btnNew->setMinimumSize(130, 32);
    connect(btnNew, &QPushButton::clicked, this, [this]() { emit newRequestClicked(); });
    titleRow->addWidget(btnNew, 0, Qt::AlignRight | Qt::AlignVCenter);
    outer->addLayout(titleRow);

    m_listRecent = new QListWidget(this);
    m_listRecent->setFont(theme::uiFont(9));
    m_listRecent->setWordWrap(true);
    m_listRecent->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listRecent->setAlternatingRowColors(false);
    connect(m_listRecent, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        const int idx = it->data(Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_recent.size()) emit openHistoryEntry(m_recent[idx]);
    });
    outer->addWidget(m_listRecent, 1);

    setHistory(recent);
}

void WelcomeTab::setHistory(const QList<core::HistoryEntry>& recent) {
    m_recent = recent;
    m_listRecent->clear();
    const auto c = theme::colors(m_dark ? 1 : 0);
    const int limit = qMin(25, m_recent.size());
    for (int i = 0; i < limit; ++i) {
        const auto& e = m_recent[i];
        const QString status = e.error.isEmpty() ? QString::number(e.statusCode) : QStringLiteral("ERR");
        const QString line = QStringLiteral("%1   %2   ·   %3   ·   %4 ms   ·   %5")
            .arg(e.method.leftJustified(6), e.url.left(76), status)
            .arg(e.elapsedMs, 0, 'f', 0)
            .arg(QDateTime::fromSecsSinceEpoch(static_cast<qint64>(e.timestamp)).toLocalTime().toString(QStringLiteral("MMM d, HH:mm")));
        auto* it = new QListWidgetItem(line, m_listRecent);
        it->setData(Qt::UserRole, i);
        it->setForeground(QColor(e.error.isEmpty() ? theme::statusColor(e.statusCode, m_dark) : c["error"]));
    }
    if (limit == 0) {
        auto* it = new QListWidgetItem(QStringLiteral("No recent requests yet. Open a request from Collections or click New Request above."), m_listRecent);
        it->setForeground(QColor(c["text_dim"]));
        it->setFlags(Qt::NoItemFlags);
    }
}

void WelcomeTab::setDark(bool dark) {
    m_dark = dark;
    setHistory(m_recent);
}

} // namespace ui
