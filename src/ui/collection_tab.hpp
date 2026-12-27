#pragma once

#include "core/models.hpp"
#include "ui/editor.hpp"
#include "ui/key_value_table.hpp"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <QTabWidget>
#include <QWidget>

namespace ui {

class CollectionTab : public QWidget {
    Q_OBJECT
public:
    // Opens either a Collection (folderId empty) or a Folder inside a Collection
    CollectionTab(const core::Collection& col, const QString& folderId, QWidget* parent = nullptr, bool dark = true);

    QString collectionId() const { return m_colId; }
    QString folderId() const { return m_folderId; }
    QString targetName() const;
    void setDark(bool dark);

    void applyToCollection(core::Collection& col) const;

signals:
    void saveRequested(ui::CollectionTab* tab);
    void runRequested(ui::CollectionTab* tab);
    void exportDocsRequested(const QString& colId);
    void titleChanged(ui::CollectionTab* tab, const QString& title);

private:
    void onAuthChanged(const QString& type);

    QString m_colId;
    QString m_folderId;
    bool m_dark = true;

    QLineEdit* m_txtName = nullptr;
    QLabel* m_lblMeta = nullptr;
    EditorPane* m_edDesc = nullptr;
    KeyValueTable* m_tblVars = nullptr;

    QComboBox* m_cmbAuth = nullptr;
    QStackedWidget* m_authStack = nullptr;
    QLineEdit* m_txtToken = nullptr;
    QLineEdit* m_txtUser = nullptr;
    QLineEdit* m_txtPass = nullptr;
    QLineEdit* m_txtKeyName = nullptr;
    QLineEdit* m_txtKeyVal = nullptr;
    QComboBox* m_cmbKeyIn = nullptr;

    EditorPane* m_edPre = nullptr;
    EditorPane* m_edTests = nullptr;
};

} // namespace ui
