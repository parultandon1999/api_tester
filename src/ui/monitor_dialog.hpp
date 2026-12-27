#pragma once

#include "core/models.hpp"
#include "core/monitor.hpp"

#include <QDialog>
#include <QList>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace ui {

class MonitorDialog : public QDialog {
    Q_OBJECT
public:
    MonitorDialog(core::MonitorScheduler* scheduler,
                  const QList<core::Collection>& collections,
                  const QList<core::Environment>& environments,
                  QWidget* parent = nullptr,
                  bool dark = true);

private:
    void reloadList();
    void loadSelected();
    void addJob();
    void saveSelected();
    void deleteSelected();
    void runSelectedNow();
    QString selectedJobId() const;

    bool m_dark = true;
    core::MonitorScheduler* m_scheduler = nullptr;
    QList<core::Collection> m_collections;
    QList<core::Environment> m_environments;

    QTableWidget* m_tblJobs = nullptr;
    QLineEdit* m_txtName = nullptr;
    QComboBox* m_cmbCol = nullptr;
    QComboBox* m_cmbEnv = nullptr;
    QSpinBox* m_spinInterval = nullptr;
    QCheckBox* m_chkEnabled = nullptr;
    QListWidget* m_lstHistory = nullptr;
};

} // namespace ui
