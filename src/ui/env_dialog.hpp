#pragma once

#include "core/models.hpp"
#include "ui/key_value_table.hpp"

#include <QDialog>
#include <QLabel>
#include <QListWidget>

namespace ui {

class EnvironmentDialog : public QDialog {
    Q_OBJECT
public:
    EnvironmentDialog(const QList<core::Environment>& environments,
                      const QList<core::KeyValue>& globals,
                      QWidget* parent = nullptr,
                      bool dark = true,
                      bool singleCollectionMode = false);

    QList<core::Environment> environments() const { return m_environments; }
    QList<core::KeyValue> globals() const { return m_globals; }

private:
    void refreshList(int select = 0);
    void onSelect(int row);
    void saveCurrent();
    void addEnv();
    void duplicateEnv();
    void renameEnv();
    void deleteEnv();
    void importEnv();
    void exportEnv();

    QList<core::Environment> m_environments;
    QList<core::KeyValue> m_globals;
    int m_currentIndex = -1;
    bool m_globalsMode = false;

    QListWidget* m_list = nullptr;
    QLabel* m_lblTitle = nullptr;
    KeyValueTable* m_table = nullptr;
};

} // namespace ui
