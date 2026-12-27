#include "ui/global_search.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace ui {

namespace {

enum {
    RoleMethod = Qt::UserRole + 1,
    RoleTitle,
    RolePath,
    RoleBadge,
    RoleSnippet,
};

class SearchResultDelegate final : public QStyledItemDelegate {
public:
    explicit SearchResultDelegate(bool dark, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_dark(dark) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        Q_UNUSED(option);
        const QString snippet = index.data(RoleSnippet).toString();
        return QSize(400, snippet.isEmpty() ? 30 : 46);
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        const auto c = theme::colors(m_dark ? 1 : 0);
        if (option.state & QStyle::State_Selected) {
            p->fillRect(option.rect, QColor(c["accent_soft"]));
        } else if (option.state & QStyle::State_MouseOver) {
            p->fillRect(option.rect, QColor(c["surface_raised"]));
        }

        const QRect r = option.rect.adjusted(8, 5, -8, -4);
        const QString method = index.data(RoleMethod).toString().toUpper();
        const QString title = index.data(RoleTitle).toString();
        const QString path = index.data(RolePath).toString();
        const QString badge = index.data(RoleBadge).toString();
        const QString snippet = index.data(RoleSnippet).toString();

        // Color-coded HTTP method pill
        const QColor mc(theme::methodColor(method, m_dark));
        QColor bg = mc;
        bg.setAlpha(m_dark ? 42 : 28);
        const QRect pillRect(r.left(), r.top() + 1, 56, 18);
        p->setPen(Qt::NoPen);
        p->setBrush(bg);
        p->drawRoundedRect(pillRect, 4, 4);
        QFont f = theme::uiFont(8);
        f.setBold(true);
        p->setFont(f);
        p->setPen(mc);
        p->drawText(pillRect, Qt::AlignCenter, method);

        // Request title + collection path
        QFont titleFont = theme::uiFont(9);
        titleFont.setWeight(QFont::DemiBold);
        p->setFont(titleFont);
        const int x = pillRect.right() + 10;
        const int badgeW = badge.isEmpty() ? 0 : (p->fontMetrics().horizontalAdvance(badge) + 12);
        const QRect titleRect(x, r.top(), r.right() - x - badgeW, 19);
        p->setPen(QColor(c["text"]));
        const QString line1 = title + QStringLiteral("   ·   ") + path;
        p->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft,
                    p->fontMetrics().elidedText(line1, Qt::ElideRight, titleRect.width()));

        if (!badge.isEmpty()) {
            p->setFont(theme::uiFont(8));
            p->setPen(QColor(c["accent"]));
            p->drawText(QRect(r.right() - badgeW, r.top(), badgeW, 19), Qt::AlignVCenter | Qt::AlignRight, badge);
        }

        if (!snippet.isEmpty()) {
            p->setFont(theme::monoFont(8));
            p->setPen(QColor(c["text_dim"]));
            const QRect snipRect(x, r.top() + 21, r.right() - x, 16);
            p->drawText(snipRect, Qt::AlignVCenter | Qt::AlignLeft,
                        p->fontMetrics().elidedText(snippet, Qt::ElideRight, snipRect.width()));
        }
        p->restore();
    }

private:
    bool m_dark = true;
};

} // namespace

GlobalSearchDialog::GlobalSearchDialog(const QList<core::Collection>& collections, QWidget* parent, bool dark)
    : QDialog(parent), m_dark(dark) {
    setWindowTitle(QStringLiteral("Global Search (Ctrl+K)"));
    configureSubWindow(this, 740, 480);
    theme::applyNativeWindowStyle(this, dark);
    setModal(true);

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 10, 10, 10);
    lay->setSpacing(6);

    auto* top = new QHBoxLayout();
    m_txtQuery = new QLineEdit(this);
    m_txtQuery->setPlaceholderText(QStringLiteral("Search all requests by name, URL, header, parameter, body, or docs…"));
    m_txtQuery->setClearButtonEnabled(true);
    m_txtQuery->setFont(theme::monoFont(10));
    m_txtQuery->installEventFilter(this);
    connect(m_txtQuery, &QLineEdit::textChanged, this, &GlobalSearchDialog::runSearch);
    top->addWidget(m_txtQuery, 1);

    m_lblCount = new QLabel(this);
    m_lblCount->setObjectName(QStringLiteral("hint"));
    top->addWidget(m_lblCount);
    lay->addLayout(top);

    m_list = new QListWidget(this);
    m_list->setItemDelegate(new SearchResultDelegate(dark, m_list));
    m_list->setSpacing(1);
    m_list->setUniformItemSizes(false);
    connect(m_list, &QListWidget::itemActivated, this, [this]() { acceptCurrent(); });
    lay->addWidget(m_list, 1);

    auto* hint = new QLabel(QStringLiteral("↑/↓ to navigate  ·  Enter to open  ·  Esc to close"), this);
    hint->setObjectName(QStringLiteral("hint"));
    lay->addWidget(hint);

    indexCollections(collections);
    runSearch({});
    m_txtQuery->setFocus();
}

void GlobalSearchDialog::indexCollections(const QList<core::Collection>& collections) {
    m_index.clear();
    for (const auto& c : collections) {
        indexContainer(c.id, c.name, c.folders, c.requests);
    }
}

void GlobalSearchDialog::indexContainer(const QString& colId, const QString& path,
                                        const QList<core::Folder>& folders, const QList<core::RequestItem>& requests) {
    for (const auto& r : requests) {
        m_index.append({r, colId, path});
    }
    for (const auto& f : folders) {
        indexContainer(colId, path + QStringLiteral(" / ") + f.name, f.folders, f.requests);
    }
}

void GlobalSearchDialog::runSearch(const QString& query) {
    const QString needle = query.trimmed().toLower();
    m_list->clear();
    m_results.clear();

    auto snippetAround = [&](const QString& text) -> QString {
        if (needle.isEmpty()) return text.left(90);
        const int pos = text.toLower().indexOf(needle);
        if (pos < 0) return text.left(90);
        const int start = qMax(0, pos - 24);
        QString out = text.mid(start, 96).replace(QLatin1Char('\n'), QLatin1Char(' '));
        if (start > 0) out.prepend(QStringLiteral("…"));
        return out;
    };

    for (const auto& entry : m_index) {
        const auto& r = entry.item;
        QString matchedIn;
        QString snippet;

        if (needle.isEmpty()) {
            matchedIn = QStringLiteral("all");
            snippet = r.url;
        } else if (r.name.toLower().contains(needle)) {
            matchedIn = QStringLiteral("name");
            snippet = r.url;
        } else if (r.method.toLower().contains(needle) || r.url.toLower().contains(needle)) {
            matchedIn = QStringLiteral("url");
            snippet = snippetAround(r.url);
        } else {
            for (const auto& h : r.headers) {
                const QString pair = h.key + QStringLiteral(": ") + h.value;
                if (pair.toLower().contains(needle)) {
                    matchedIn = QStringLiteral("header");
                    snippet = snippetAround(pair);
                    break;
                }
            }
            if (matchedIn.isEmpty()) {
                for (const auto& p : r.params) {
                    const QString pair = p.key + QStringLiteral("=") + p.value;
                    if (pair.toLower().contains(needle)) {
                        matchedIn = QStringLiteral("param");
                        snippet = snippetAround(pair);
                        break;
                    }
                }
            }
            if (matchedIn.isEmpty() && r.body.toLower().contains(needle)) {
                matchedIn = QStringLiteral("body");
                snippet = snippetAround(r.body);
            }
            if (matchedIn.isEmpty() && r.graphqlQuery.toLower().contains(needle)) {
                matchedIn = QStringLiteral("graphql");
                snippet = snippetAround(r.graphqlQuery);
            }
            if (matchedIn.isEmpty() && r.description.toLower().contains(needle)) {
                matchedIn = QStringLiteral("docs");
                snippet = snippetAround(r.description);
            }
        }

        if (matchedIn.isEmpty()) continue;
        SearchHit hit{r, entry.collectionId, entry.pathLabel, matchedIn, snippet};
        m_results.append(hit);

        const QString badge = needle.isEmpty() ? QString() : QStringLiteral("in %1").arg(matchedIn);
        auto* item = new QListWidgetItem(m_list);
        item->setData(RoleMethod, r.method);
        item->setData(RoleTitle, r.name);
        item->setData(RolePath, entry.pathLabel);
        item->setData(RoleBadge, badge);
        item->setData(RoleSnippet, snippet);
        if (m_results.size() >= 150) break;
    }

    m_lblCount->setText(QStringLiteral("%1 match(es)").arg(m_results.size()));
    if (m_list->count() > 0) m_list->setCurrentRow(0);
}

bool GlobalSearchDialog::eventFilter(QObject* obj, QEvent* event) {
    if (obj == m_txtQuery && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Down) {
            if (m_list->count() > 0) m_list->setCurrentRow((m_list->currentRow() + 1) % m_list->count());
            return true;
        }
        if (ke->key() == Qt::Key_Up) {
            if (m_list->count() > 0) m_list->setCurrentRow((m_list->currentRow() - 1 + m_list->count()) % m_list->count());
            return true;
        }
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            acceptCurrent();
            return true;
        }
    }
    return QDialog::eventFilter(obj, event);
}

void GlobalSearchDialog::acceptCurrent() {
    const int row = m_list->currentRow();
    if (row >= 0 && row < m_results.size()) {
        m_selected = m_results[row];
        accept();
    }
}

} // namespace ui
