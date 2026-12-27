#include "ui/key_value_table.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMimeDatabase>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

QStringList commonHeaders() {
    return {
        QStringLiteral("Accept"), QStringLiteral("Accept-Encoding"), QStringLiteral("Accept-Language"),
        QStringLiteral("Authorization"), QStringLiteral("Cache-Control"), QStringLiteral("Content-Length"),
        QStringLiteral("Content-Type"), QStringLiteral("Cookie"), QStringLiteral("Host"),
        QStringLiteral("If-Match"), QStringLiteral("If-Modified-Since"), QStringLiteral("If-None-Match"),
        QStringLiteral("Origin"), QStringLiteral("Pragma"), QStringLiteral("Range"),
        QStringLiteral("Referer"), QStringLiteral("User-Agent"), QStringLiteral("X-Api-Key"),
        QStringLiteral("X-Correlation-Id"), QStringLiteral("X-CSRF-Token"), QStringLiteral("X-Forwarded-For"),
        QStringLiteral("X-Request-Id"), QStringLiteral("X-Requested-With"), QStringLiteral("X-Signature"),
    };
}

namespace {

constexpr int kColEnabled = 0;
constexpr int kColKey = 1;
constexpr int kColValue = 2;

QCheckBox* findCheck(QTableWidget* table, int row, int col) {
    if (!table || row < 0 || row >= table->rowCount() || col < 0) return nullptr;
    QWidget* holder = table->cellWidget(row, col);
    return holder ? holder->findChild<QCheckBox*>() : nullptr;
}

QWidget* makeCheckCell(bool checked, std::function<void(bool)> onToggle) {
    auto* holder = new QWidget();
    auto* hl = new QHBoxLayout(holder);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setAlignment(Qt::AlignCenter);
    auto* chk = new QCheckBox(holder);
    chk->setChecked(checked);
    QObject::connect(chk, &QCheckBox::toggled, holder, onToggle);
    hl->addWidget(chk);
    return holder;
}

// Masks secret values AND formats file rows with a clean filename + size badge
// while keeping the real value / full path verbatim in Qt::EditRole!
class SecretValueDelegate final : public QStyledItemDelegate {
public:
    SecretValueDelegate(KeyValueTable* owner, QStringList* varNames, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_owner(owner), m_varNames(varNames) {}

    QString displayText(const QVariant& value, const QLocale& locale) const override {
        Q_UNUSED(locale);
        return value.toString();
    }

    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        if (!m_owner) return;
        if (m_owner->isRowSecret(index.row()) && !option->text.isEmpty()) {
            option->text = QString(std::clamp<qsizetype>(option->text.size(), 6, 14), QChar(0x2022));
            return;
        }
        if (m_owner->isRowFile(index.row()) && !option->text.isEmpty()) {
            const QFileInfo fi(option->text);
            if (fi.exists()) {
                const qint64 sz = fi.size();
                const QString szStr = sz >= 1024 * 1024
                    ? QStringLiteral("%1 MB").arg(sz / (1024.0 * 1024.0), 0, 'f', 1)
                    : (sz >= 1024 ? QStringLiteral("%1 KB").arg(sz / 1024.0, 0, 'f', 1)
                                  : QStringLiteral("%1 B").arg(sz));
                option->text = QStringLiteral("[FILE] %1  (%2)").arg(fi.fileName(), szStr);
            } else {
                option->text = QStringLiteral("[FILE · missing] %1").arg(fi.fileName());
            }
        }
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        Q_UNUSED(option);
        auto* edit = new QLineEdit(parent);
        if (m_owner && m_owner->isRowSecret(index.row())) {
            edit->setEchoMode(QLineEdit::Password);
            auto* actReveal = edit->addAction(QStringLiteral("👁"), QLineEdit::TrailingPosition);
            actReveal->setToolTip(QStringLiteral("Show / hide secret while editing"));
            QObject::connect(actReveal, &QAction::triggered, edit, [edit]() {
                edit->setEchoMode(edit->echoMode() == QLineEdit::Password ? QLineEdit::Normal : QLineEdit::Password);
            });
        } else if (m_varNames && !m_varNames->isEmpty()) {
            QStringList items;
            items.reserve(m_varNames->size());
            for (const auto& v : *m_varNames) items.append(QStringLiteral("{{%1}}").arg(v));
            auto* comp = new QCompleter(items, edit);
            comp->setCaseSensitivity(Qt::CaseInsensitive);
            comp->setFilterMode(Qt::MatchContains);
            comp->setCompletionMode(QCompleter::PopupCompletion);
            edit->setCompleter(comp);
        }
        return edit;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        if (auto* edit = qobject_cast<QLineEdit*>(editor)) {
            edit->setText(index.model()->data(index, Qt::EditRole).toString());
        }
    }

    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override {
        if (auto* edit = qobject_cast<QLineEdit*>(editor)) {
            model->setData(index, edit->text(), Qt::EditRole);
        }
    }

private:
    KeyValueTable* m_owner = nullptr;
    QStringList* m_varNames = nullptr;
};

// Attaches QCompleter suggestions to the Key column (e.g., HTTP header names).
class SuggestKeyDelegate final : public QStyledItemDelegate {
public:
    explicit SuggestKeyDelegate(QStringList* suggestions, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_suggestions(suggestions) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        Q_UNUSED(option);
        Q_UNUSED(index);
        auto* edit = new QLineEdit(parent);
        if (m_suggestions && !m_suggestions->isEmpty()) {
            auto* completer = new QCompleter(*m_suggestions, edit);
            completer->setCaseSensitivity(Qt::CaseInsensitive);
            completer->setFilterMode(Qt::MatchContains);
            completer->setCompletionMode(QCompleter::PopupCompletion);
            edit->setCompleter(completer);
        }
        return edit;
    }

private:
    QStringList* m_suggestions = nullptr;
};

} // namespace

KeyValueTable::KeyValueTable(const QStringList& columns, QWidget* parent,
                             bool allowFiles, bool allowSecret, bool dark,
                             const QStringList& keySuggestions)
    : QWidget(parent)
    , m_allowFiles(allowFiles)
    , m_allowSecret(allowSecret)
    , m_hasDesc(columns.size() > 2)
    , m_dark(dark)
    , m_keySuggestions(keySuggestions) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(3);

    m_mimeSuggestions = {
        QStringLiteral("application/json"), QStringLiteral("application/xml"),
        QStringLiteral("application/pdf"), QStringLiteral("application/octet-stream"),
        QStringLiteral("text/plain"), QStringLiteral("text/csv"), QStringLiteral("text/html"),
        QStringLiteral("image/png"), QStringLiteral("image/jpeg"), QStringLiteral("image/webp"),
        QStringLiteral("image/svg+xml"), QStringLiteral("application/zip"),
    };

    QStringList headers = {QString(), columns.value(0, QStringLiteral("Key")), columns.value(1, QStringLiteral("Value"))};
    if (m_allowFiles) headers << QStringLiteral("Type") << QStringLiteral("Content-Type");
    if (m_allowSecret) headers << QStringLiteral("Secret");
    if (m_hasDesc) headers << columns.value(2, QStringLiteral("Description"));

    m_table = new QTableWidget(0, headers.size(), this);
    m_table->setHorizontalHeaderLabels(headers);
    auto* hh = m_table->horizontalHeader();
    hh->setSectionResizeMode(kColEnabled, QHeaderView::Fixed);
    m_table->setColumnWidth(kColEnabled, 34);
    hh->setSectionResizeMode(kColKey, QHeaderView::Interactive);
    m_table->setColumnWidth(kColKey, 165);
    hh->setSectionResizeMode(kColValue, QHeaderView::Stretch);
    if (typeCol() >= 0) {
        hh->setSectionResizeMode(typeCol(), QHeaderView::Fixed);
        m_table->setColumnWidth(typeCol(), 72);
    }
    if (contentTypeCol() >= 0) {
        hh->setSectionResizeMode(contentTypeCol(), QHeaderView::Interactive);
        m_table->setColumnWidth(contentTypeCol(), 145);
    }
    if (secretCol() >= 0) {
        hh->setSectionResizeMode(secretCol(), QHeaderView::Fixed);
        m_table->setColumnWidth(secretCol(), 52);
    }
    if (descCol() >= 0) {
        hh->setSectionResizeMode(descCol(), QHeaderView::Interactive);
        m_table->setColumnWidth(descCol(), 145);
    }

    m_table->setItemDelegateForColumn(kColKey, new SuggestKeyDelegate(&m_keySuggestions, m_table));
    m_table->setItemDelegateForColumn(kColValue, new SecretValueDelegate(this, &m_varNames, m_table));
    if (contentTypeCol() >= 0) {
        m_table->setItemDelegateForColumn(contentTypeCol(), new SuggestKeyDelegate(&m_mimeSuggestions, m_table));
    }

    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(28);
    m_table->setAlternatingRowColors(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked |
                             QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QWidget::customContextMenuRequested, this, &KeyValueTable::showContextMenu);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem*) {
        if (m_loading) return;
        ensureTrailingRow();
        updateCount();
        updateVarTooltips();
        emit changed();
    });
    lay->addWidget(m_table, 1);

    auto* actPaste = new QAction(QStringLiteral("Paste"), m_table);
    actPaste->setShortcut(QKeySequence::Paste);
    connect(actPaste, &QAction::triggered, this, &KeyValueTable::pasteClipboard);
    m_table->addAction(actPaste);

    auto* actDel = new QAction(QStringLiteral("Delete row"), m_table);
    actDel->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(actDel, &QAction::triggered, this, &KeyValueTable::removeSelected);
    m_table->addAction(actDel);

    // Ultra-clean Postman-style footer strip: inline empty-state hint / count on left, tidied action menu on right
    auto* footer = new QWidget(this);
    footer->setObjectName(QStringLiteral("kvFooter"));
    auto* row = new QHBoxLayout(footer);
    row->setContentsMargins(10, 4, 8, 4);
    row->setSpacing(6);
    m_lblCount = new QLabel(footer);
    m_lblCount->setObjectName(QStringLiteral("hint"));
    m_lblCount->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(theme::colors(dark ? 1 : 0)["text_dim"]));
    row->addWidget(m_lblCount);
    row->addStretch();
    if (m_allowFiles) {
        auto* btnAddFiles = new QPushButton(QStringLiteral("Add files…"), footer);
        btnAddFiles->setObjectName(QStringLiteral("flat"));
        btnAddFiles->setFixedHeight(22);
        btnAddFiles->setToolTip(QStringLiteral("Attach one or more files as multipart form-data rows"));
        connect(btnAddFiles, &QPushButton::clicked, this, [this]() { pickFiles(-1); });
        row->addWidget(btnAddFiles);
    }
    auto* btnTblMenu = new QToolButton(footer);
    btnTblMenu->setObjectName(QStringLiteral("flat"));
    btnTblMenu->setIcon(fluentIcon(QStringLiteral("more"), dark, 14));
    btnTblMenu->setText(QStringLiteral("Actions"));
    btnTblMenu->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnTblMenu->setFixedHeight(22);
    btnTblMenu->setToolTip(QStringLiteral("Table actions (Add, Remove, Bulk Edit, Toggle All, Clear)"));
    btnTblMenu->setPopupMode(QToolButton::InstantPopup);
    auto* tMenu = new QMenu(btnTblMenu);
    tMenu->addAction(QStringLiteral("Add row"), [this]() { addRow({}, {}, true, {}, QStringLiteral("text"), false, true); });
    tMenu->addAction(QStringLiteral("Remove selected\tCtrl+D"), [this]() { removeSelected(); });
    tMenu->addSeparator();
    tMenu->addAction(QStringLiteral("Bulk edit…"), [this]() { bulkEdit(); });
    tMenu->addAction(QStringLiteral("Toggle all rows"), [this]() { toggleAll(); });
    tMenu->addSeparator();
    tMenu->addAction(QStringLiteral("Clear all rows"), [this]() { clearRows(); });
    btnTblMenu->setMenu(tMenu);
    row->addWidget(btnTblMenu);
    lay->addWidget(footer);

    ensureTrailingRow();
}

void KeyValueTable::setKeySuggestions(const QStringList& suggestions) {
    m_keySuggestions = suggestions;
}

void KeyValueTable::setVariableNames(const QStringList& names) {
    m_varNames = names;
    m_varNames.removeDuplicates();
    m_varNames.sort(Qt::CaseInsensitive);
}

void KeyValueTable::setVariableResolver(std::function<QString(const QString&)> resolver) {
    m_varResolver = std::move(resolver);
    updateVarTooltips();
}

void KeyValueTable::updateVarTooltips() {
    if (!m_table) return;
    const bool prev = m_loading;
    m_loading = true;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        for (int col : {kColKey, kColValue}) {
            if (auto* it = m_table->item(r, col)) {
                const QString raw = it->text();
                if (m_varResolver && raw.contains(QStringLiteral("{{"))) {
                    const QString resolved = m_varResolver(raw);
                    it->setToolTip(QStringLiteral("Resolved: %1").arg(resolved));
                } else if (!raw.contains(QStringLiteral("{{"))) {
                    it->setToolTip(QString());
                }
            }
        }
    }
    m_loading = prev;
}

bool KeyValueTable::isRowSecret(int row) const {
    if (!m_allowSecret) return false;
    auto* chk = findCheck(m_table, row, secretCol());
    return chk && chk->isChecked();
}

bool KeyValueTable::isRowFile(int row) const {
    if (!m_allowFiles || typeCol() < 0 || row < 0 || row >= m_table->rowCount()) return false;
    auto* combo = qobject_cast<QComboBox*>(m_table->cellWidget(row, typeCol()));
    return combo && combo->currentText() == QLatin1String("file");
}

int KeyValueTable::addRow(const QString& key, const QString& value, bool enabled,
                          const QString& description, const QString& type, bool secret, bool focus,
                          const QString& contentType) {
    m_loading = true;
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    m_table->setCellWidget(row, kColEnabled, makeCheckCell(enabled, [this](bool) {
        if (!m_loading) { updateCount(); emit changed(); }
    }));

    auto* keyItem = new QTableWidgetItem(key);
    m_table->setItem(row, kColKey, keyItem);

    // Real value is ALWAYS stored verbatim in the item — SecretValueDelegate masks display only!
    auto* valItem = new QTableWidgetItem(value);
    m_table->setItem(row, kColValue, valItem);

    if (typeCol() >= 0) {
        auto* combo = new QComboBox(m_table);
        combo->addItems({QStringLiteral("text"), QStringLiteral("file")});
        combo->setCurrentText(type == QLatin1String("file") ? QStringLiteral("file") : QStringLiteral("text"));
        connect(combo, &QComboBox::currentTextChanged, this, [this](const QString&) {
            if (m_loading) return;
            m_table->viewport()->update();
            emit changed();
        });
        m_table->setCellWidget(row, typeCol(), combo);
    }

    if (contentTypeCol() >= 0) {
        auto* ctItem = new QTableWidgetItem(contentType);
        ctItem->setToolTip(QStringLiteral("Optional per-part Content-Type (auto-detected for files if blank)"));
        m_table->setItem(row, contentTypeCol(), ctItem);
    }

    if (secretCol() >= 0) {
        m_table->setCellWidget(row, secretCol(), makeCheckCell(secret, [this](bool) {
            if (m_loading) return;
            // Repaint all visible cells so SecretValueDelegate immediately masks/unmasks!
            m_table->viewport()->update();
            emit changed();
        }));
    }

    if (descCol() >= 0) {
        m_table->setItem(row, descCol(), new QTableWidgetItem(description));
    }

    m_loading = false;
    if (focus) {
        m_table->setCurrentCell(row, kColKey);
        m_table->editItem(keyItem);
    }
    updateCount();
    updateVarTooltips();
    return row;
}

bool KeyValueTable::rowIsBlank(int row) const {
    auto* k = m_table->item(row, kColKey);
    auto* v = m_table->item(row, kColValue);
    const QString kt = k ? k->text().trimmed() : QString();
    const QString vt = v ? v->text().trimmed() : QString();
    return kt.isEmpty() && vt.isEmpty();
}

void KeyValueTable::ensureTrailingRow() {
    if (m_loading) return;
    const int n = m_table->rowCount();
    if (n == 0 || !rowIsBlank(n - 1)) addRow();
}

void KeyValueTable::removeSelected() {
    QSet<int> rowSet;
    for (const auto& idx : m_table->selectionModel()->selectedIndexes()) rowSet.insert(idx.row());
    if (rowSet.isEmpty() && m_table->currentRow() >= 0) rowSet.insert(m_table->currentRow());
    QList<int> rows = rowSet.values();
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int r : rows) m_table->removeRow(r);
    ensureTrailingRow();
    updateCount();
    emit changed();
}

void KeyValueTable::clearRows() {
    m_loading = true;
    m_table->setRowCount(0);
    m_loading = false;
    ensureTrailingRow();
    updateCount();
    emit changed();
}

void KeyValueTable::toggleAll() {
    QList<QCheckBox*> boxes;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (auto* b = findCheck(m_table, r, kColEnabled)) boxes.append(b);
    }
    bool allChecked = true;
    for (auto* b : boxes) if (!b->isChecked()) allChecked = false;
    m_loading = true;
    for (auto* b : boxes) b->setChecked(!allChecked);
    m_loading = false;
    updateCount();
    emit changed();
}

void KeyValueTable::moveRow(int offset) {
    const int row = m_table->currentRow();
    const int target = row + offset;
    if (row < 0 || target < 0 || target >= m_table->rowCount()) return;
    auto list = items(true);
    std::swap(list[row], list[target]);
    setItems(list);
    m_table->setCurrentCell(target, kColKey);
    emit changed();
}

void KeyValueTable::duplicateRow() {
    const int row = m_table->currentRow();
    auto list = items(true);
    if (row < 0 || row >= list.size()) return;
    list.insert(row + 1, list[row]);
    setItems(list);
    emit changed();
}

void KeyValueTable::updateCount() {
    const auto list = items(false);
    int active = 0;
    for (const auto& i : list) if (i.enabled) ++active;
    m_lblCount->setText(list.isEmpty()
        ? QStringLiteral("No entries yet — click a row above to add, paste, or use Actions")
        : QStringLiteral("%1 active / %2 total").arg(active).arg(list.size()));
}

void KeyValueTable::showContextMenu(const QPoint& pos) {
    const int row = m_table->rowAt(pos.y());
    QMenu menu(this);
    menu.addAction(QStringLiteral("Add row"), [this]() { addRow({}, {}, true, {}, QStringLiteral("text"), false, true); });
    if (row >= 0) {
        if (auto* valItem = m_table->item(row, kColValue)) {
            menu.addAction(QStringLiteral("Copy value"), [val = valItem->text()]() {
                QApplication::clipboard()->setText(val);
            });
        }
        menu.addAction(QStringLiteral("Duplicate row"), [this]() { duplicateRow(); });
        menu.addAction(QStringLiteral("Delete row"), [this]() { removeSelected(); });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Move up"), [this]() { moveRow(-1); });
        menu.addAction(QStringLiteral("Move down"), [this]() { moveRow(1); });
        if (m_allowFiles) {
            menu.addSeparator();
            menu.addAction(QStringLiteral("Choose file…"), [this, row]() { pickFile(row); });
            menu.addAction(QStringLiteral("Add multiple files…"), [this]() { pickFiles(-1); });
        }
    }
    menu.addSeparator();
    menu.addAction(QStringLiteral("Paste from clipboard"), [this]() { pasteClipboard(); });
    menu.addAction(QStringLiteral("Copy all as text"), [this]() { copyAll(); });
    menu.addAction(QStringLiteral("Bulk edit…"), [this]() { bulkEdit(); });
    menu.exec(m_table->viewport()->mapToGlobal(pos));
}

void KeyValueTable::pickFile(int row) {
    pickFiles(row);
}

void KeyValueTable::pickFiles(int targetRow) {
    const QStringList paths = QFileDialog::getOpenFileNames(this, QStringLiteral("Choose file(s)"));
    if (paths.isEmpty()) return;
    QMimeDatabase db;
    m_loading = true;
    int firstRow = targetRow;
    for (int i = 0; i < paths.size(); ++i) {
        const QString& path = paths[i];
        const QString mime = db.mimeTypeForFile(path).name();
        const QString baseName = QFileInfo(path).baseName();
        if (i == 0 && firstRow >= 0 && firstRow < m_table->rowCount()) {
            if (auto* combo = qobject_cast<QComboBox*>(m_table->cellWidget(firstRow, typeCol()))) {
                combo->setCurrentText(QStringLiteral("file"));
            }
            if (auto* item = m_table->item(firstRow, kColValue)) item->setText(path);
            if (auto* keyItem = m_table->item(firstRow, kColKey); keyItem && keyItem->text().trimmed().isEmpty()) {
                keyItem->setText(baseName.isEmpty() ? QStringLiteral("file") : baseName);
            }
            if (contentTypeCol() >= 0) {
                if (auto* ctItem = m_table->item(firstRow, contentTypeCol()); ctItem && ctItem->text().trimmed().isEmpty()) {
                    ctItem->setText(mime);
                }
            }
        } else {
            const int n = m_table->rowCount();
            if (n > 0 && rowIsBlank(n - 1)) m_table->removeRow(n - 1);
            const QString key = (paths.size() == 1) ? QStringLiteral("file") : QStringLiteral("files");
            addRow(key, path, true, {}, QStringLiteral("file"), false, false, mime);
            m_loading = true; // addRow resets m_loading
        }
    }
    m_loading = false;
    ensureTrailingRow();
    updateCount();
    m_table->viewport()->update();
    emit changed();
}

void KeyValueTable::insertBeforeBlank(const QString& key, const QString& value) {
    const int n = m_table->rowCount();
    if (n > 0 && rowIsBlank(n - 1)) m_table->removeRow(n - 1);
    addRow(key, value);
}

void KeyValueTable::pasteClipboard() {
    const QString text = QApplication::clipboard()->text();
    if (text.trimmed().isEmpty()) return;
    int added = 0;
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        QString k, v;
        if (line.contains(QLatin1Char('\t'))) {
            k = line.section(QLatin1Char('\t'), 0, 0);
            v = line.section(QLatin1Char('\t'), 1);
        } else if (line.contains(QLatin1Char(':'))) {
            k = line.section(QLatin1Char(':'), 0, 0);
            v = line.section(QLatin1Char(':'), 1);
        } else if (line.contains(QLatin1Char('='))) {
            k = line.section(QLatin1Char('='), 0, 0);
            v = line.section(QLatin1Char('='), 1);
        } else continue;
        insertBeforeBlank(k.trimmed(), v.trimmed());
        ++added;
    }
    if (added > 0) { ensureTrailingRow(); updateCount(); emit changed(); }
}

void KeyValueTable::copyAll() {
    QStringList lines;
    for (const auto& i : items()) lines << (i.key + QStringLiteral(": ") + i.value);
    QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}

QList<core::KeyValue> KeyValueTable::items(bool includeBlank) const {
    QList<core::KeyValue> out;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        auto* enChk = findCheck(m_table, r, kColEnabled);
        const bool enabled = enChk ? enChk->isChecked() : true;
        const QString key = m_table->item(r, kColKey) ? m_table->item(r, kColKey)->text().trimmed() : QString();
        const bool secret = isRowSecret(r);
        const QString value = m_table->item(r, kColValue) ? m_table->item(r, kColValue)->text() : QString();
        QString type = QStringLiteral("text");
        if (typeCol() >= 0) {
            if (auto* combo = qobject_cast<QComboBox*>(m_table->cellWidget(r, typeCol()))) type = combo->currentText();
        }
        const QString desc = (descCol() >= 0 && m_table->item(r, descCol())) ? m_table->item(r, descCol())->text() : QString();
        const QString ct = (contentTypeCol() >= 0 && m_table->item(r, contentTypeCol())) ? m_table->item(r, contentTypeCol())->text().trimmed() : QString();
        if (includeBlank || !key.isEmpty() || !value.trimmed().isEmpty()) {
            out.append({key, value, enabled, desc, type, secret, ct});
        }
    }
    return out;
}

void KeyValueTable::setItems(const QList<core::KeyValue>& list) {
    m_loading = true;
    m_table->setRowCount(0);
    for (const auto& it : list) {
        addRow(it.key, it.value, it.enabled, it.description, it.type, it.secret, false, it.contentType);
    }
    m_loading = false;
    ensureTrailingRow();
    updateCount();
}

QMap<QString, QString> KeyValueTable::toMap() const {
    return core::kvToMap(items());
}

void KeyValueTable::setFromMap(const QMap<QString, QString>& map) {
    setItems(core::kvFromMap(map));
}

QList<core::FormField> KeyValueTable::toFormFields() const {
    QList<core::FormField> out;
    for (const auto& i : items()) {
        out.append({i.key, i.value, i.type, i.enabled, i.contentType});
    }
    return out;
}

void KeyValueTable::setDark(bool dark) {
    m_dark = dark;
    m_lblCount->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(theme::colors(dark ? 1 : 0)["text_dim"]));
    if (auto* btn = findChild<QToolButton*>()) {
        if (btn->objectName() == QLatin1String("flat")) {
            btn->setIcon(fluentIcon(QStringLiteral("more"), dark, 14));
        }
    }
}

void KeyValueTable::bulkEdit() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Bulk edit"));
    configureSubWindow(&dlg, 560, 400);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(QStringLiteral("One entry per line — Key: Value or Key=Value.\nPrefix a line with // to disable that row."), &dlg));
    auto* ed = new QTextEdit(&dlg);
    ed->setFont(theme::monoFont(10));
    QStringList lines;
    for (const auto& it : items()) {
        lines << ((it.enabled ? QString() : QStringLiteral("//")) + it.key + QStringLiteral(": ") + it.value);
    }
    ed->setPlainText(lines.join(QLatin1Char('\n')));
    lay->addWidget(ed);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);
    if (dlg.exec() != QDialog::Accepted) return;

    QList<core::KeyValue> parsed;
    for (QString raw : ed->toPlainText().split(QLatin1Char('\n'))) {
        raw = raw.trimmed();
        if (raw.isEmpty() || raw.startsWith(QLatin1Char('#'))) continue;
        bool enabled = true;
        if (raw.startsWith(QLatin1String("//"))) { enabled = false; raw = raw.mid(2).trimmed(); }
        QString k, v;
        if (raw.contains(QLatin1Char(':'))) { k = raw.section(QLatin1Char(':'), 0, 0); v = raw.section(QLatin1Char(':'), 1); }
        else if (raw.contains(QLatin1Char('='))) { k = raw.section(QLatin1Char('='), 0, 0); v = raw.section(QLatin1Char('='), 1); }
        else { k = raw; }
        parsed.append({k.trimmed(), v.trimmed(), enabled, {}, QStringLiteral("text"), false});
    }
    setItems(parsed);
    emit changed();
}

} // namespace ui
