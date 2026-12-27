#pragma once

#include "core/mock_server.hpp"
#include "core/models.hpp"
#include "ui/editor.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextEdit>

namespace ui {

class MockServerDialog : public QDialog {
    Q_OBJECT
public:
    explicit MockServerDialog(core::MockServer* server,
                              const QList<core::Collection>& collections,
                              QWidget* parent = nullptr,
                              bool dark = true);

private:
    void loadRouteList();
    void selectRoute(int row);
    void saveCurrentEditorToRoute();
    void addRoute();
    void removeRoute();
    void importFromCollection();
    void toggleServer();
    void updateServerBadge(bool running, quint16 port);
    void appendLog(const core::MockLogEntry& entry);

    core::MockServer* m_server = nullptr;
    QList<core::Collection> m_collections;
    QList<core::MockRoute> m_routes;
    int m_currentRow = -1;
    bool m_loading = false;
    bool m_dark = true;

    QSpinBox* m_spnPort = nullptr;
    QPushButton* m_btnToggle = nullptr;
    QLabel* m_lblState = nullptr;
    QListWidget* m_listRoutes = nullptr;

    QCheckBox* m_chkEnabled = nullptr;
    QComboBox* m_cmbMethod = nullptr;
    QLineEdit* m_txtPath = nullptr;
    QSpinBox* m_spnStatus = nullptr;
    QComboBox* m_cmbContentType = nullptr;
    QSpinBox* m_spnDelay = nullptr;
    QTextEdit* m_txtHeaders = nullptr;
    CodeEditor* m_edBody = nullptr;
    QTableWidget* m_tblLog = nullptr;
};

} // namespace ui
