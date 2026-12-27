#include "ui/command_palette.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QKeyEvent>
#include <QLabel>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

int subsequenceScore(const QString& query, const QString& text) {
    if (query.isEmpty()) return 0;
    const QString q = query.toLower();
    const QString lowered = text.toLower();
    int score = 0, pos = 0, streak = 0;
    for (QChar ch : q) {
        const int found = lowered.indexOf(ch, pos);
        if (found < 0) return -1;
        if (found == pos && pos > 0) {
            ++streak;
            score += 5 + streak;
        } else {
            streak = 0;
            score += 1;
        }
        if (found == 0 || (found > 0 && QStringLiteral(" -_/").contains(lowered[found - 1]))) {
            score += 3;
        }
        pos = found + 1;
    }
    return score + std::max(0, 12 - static_cast<int>(text.size() / 6));
}

CommandPalette::CommandPalette(const QList<PaletteCommand>& commands, QWidget* parent)
    : QDialog(parent), m_commands(commands) {
    setWindowTitle(QStringLiteral("Commands"));
    configureSubWindow(this, 560, 420);
    theme::applyNativeWindowStyle(this, theme::isDark());

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(12, 12, 12, 12);
    lay->setSpacing(8);

    m_txt = new QLineEdit(this);
    m_txt->setPlaceholderText(QStringLiteral("Type a command…"));
    connect(m_txt, &QLineEdit::textChanged, this, &CommandPalette::filter);
    connect(m_txt, &QLineEdit::returnPressed, this, &CommandPalette::runCurrent);
    lay->addWidget(m_txt);

    m_list = new QListWidget(this);
    m_list->setAlternatingRowColors(true);
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem*) { runCurrent(); });
    lay->addWidget(m_list, 1);

    auto* hint = new QLabel(QStringLiteral("Enter runs the highlighted command · Esc closes"), this);
    hint->setObjectName(QStringLiteral("hint"));
    lay->addWidget(hint);

    filter({});
    m_txt->setFocus();
}

void CommandPalette::filter(const QString& query) {
    m_list->clear();
    struct Entry { int score; int idx; };
    QList<Entry> scored;
    for (int i = 0; i < m_commands.size(); ++i) {
        const int s = subsequenceScore(query, m_commands[i].title);
        if (s >= 0) scored.append({s, i});
    }
    std::sort(scored.begin(), scored.end(), [&](const Entry& a, const Entry& b) {
        if (a.score != b.score) return a.score > b.score;
        return m_commands[a.idx].title < m_commands[b.idx].title;
    });
    const int limit = std::min<int>(200, scored.size());
    for (int k = 0; k < limit; ++k) {
        const auto& cmd = m_commands[scored[k].idx];
        const QString label = cmd.shortcut.isEmpty() ? cmd.title : (cmd.title + QStringLiteral("    ") + cmd.shortcut);
        auto* item = new QListWidgetItem(label, m_list);
        item->setData(Qt::UserRole, scored[k].idx);
    }
    if (m_list->count() > 0) m_list->setCurrentRow(0);
}

void CommandPalette::runCurrent() {
    auto* item = m_list->currentItem();
    if (!item) return;
    const int idx = item->data(Qt::UserRole).toInt();
    accept();
    if (idx >= 0 && idx < m_commands.size() && m_commands[idx].callback) {
        m_commands[idx].callback();
    }
}

void CommandPalette::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
        const int row = m_list->currentRow() + (event->key() == Qt::Key_Down ? 1 : -1);
        if (m_list->count() > 0) m_list->setCurrentRow(std::clamp(row, 0, m_list->count() - 1));
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

} // namespace ui
