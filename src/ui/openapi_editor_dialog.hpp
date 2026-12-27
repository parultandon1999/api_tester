#pragma once

#include "core/models.hpp"
#include "core/openapi_sync.hpp"

#include <QDialog>
#include <QList>

class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QTimer;
class QTreeWidget;

namespace ui {

class OpenApiEditorDialog : public QDialog {
    Q_OBJECT
public:
    OpenApiEditorDialog(const QList<core::Collection>& collections,
                        QWidget* parent = nullptr,
                        bool dark = true);

signals:
    void collectionSynced(const core::Collection& collection);

private:
    void validateNow();
    void loadFile();
    void saveFile();
    void pullFromCollection();
    void pushToCollection();

    bool m_dark = true;
    QList<core::Collection> m_collections;
    core::OpenApiValidationResult m_lastRes;
    QTimer* m_debounce = nullptr;

    QComboBox* m_cmbCol = nullptr;
    QPlainTextEdit* m_editor = nullptr;
    QLabel* m_lblStatus = nullptr;
    QTreeWidget* m_tree = nullptr;
    QListWidget* m_issues = nullptr;
};

} // namespace ui
