#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"

#include <QLabel>
#include <QStringList>
#include <QTableWidget>
#include <QWidget>

#include <functional>

namespace ui {

QStringList commonHeaders();

class KeyValueTable : public QWidget {
    Q_OBJECT
public:
    explicit KeyValueTable(
        const QStringList& columns = {QStringLiteral("Key"), QStringLiteral("Value"), QStringLiteral("Description")},
        QWidget* parent = nullptr,
        bool allowFiles = false,
        bool allowSecret = false,
        bool dark = true,
        const QStringList& keySuggestions = {});

    void setKeySuggestions(const QStringList& suggestions);
    void setVariableNames(const QStringList& names);
    void setVariableResolver(std::function<QString(const QString&)> resolver);

    int addRow(const QString& key = {}, const QString& value = {}, bool enabled = true,
               const QString& description = {}, const QString& type = QStringLiteral("text"),
               bool secret = false, bool focus = false, const QString& contentType = {});

    QList<core::KeyValue> items(bool includeBlank = false) const;
    void setItems(const QList<core::KeyValue>& items);
    QMap<QString, QString> toMap() const;
    void setFromMap(const QMap<QString, QString>& map);
    QList<core::FormField> toFormFields() const;

    void clearRows();
    void removeSelected();
    void setDark(bool dark);

    bool isRowSecret(int row) const;
    bool isRowFile(int row) const;
    void pickFiles(int targetRow = -1);

signals:
    void changed();

private:
    bool rowIsBlank(int row) const;
    void ensureTrailingRow();
    void updateCount();
    void updateVarTooltips();
    void toggleAll();
    void moveRow(int offset);
    void duplicateRow();
    void pickFile(int row);
    void pasteClipboard();
    void copyAll();
    void bulkEdit();
    void showContextMenu(const QPoint& pos);
    void insertBeforeBlank(const QString& key, const QString& value);

    int typeCol() const { return m_allowFiles ? 3 : -1; }
    int contentTypeCol() const { return m_allowFiles ? 4 : -1; }
    int secretCol() const { return m_allowSecret ? (m_allowFiles ? 5 : 3) : -1; }
    int descCol() const {
        if (!m_hasDesc) return -1;
        return 3 + (m_allowFiles ? 2 : 0) + (m_allowSecret ? 1 : 0);
    }

    bool m_allowFiles = false;
    bool m_allowSecret = false;
    bool m_hasDesc = true;
    bool m_dark = true;
    bool m_loading = false;
    QStringList m_keySuggestions;
    QStringList m_varNames;
    QStringList m_mimeSuggestions;
    std::function<QString(const QString&)> m_varResolver;
    QTableWidget* m_table = nullptr;
    QLabel* m_lblCount = nullptr;
};

} // namespace ui
