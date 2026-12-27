#pragma once

#include "core/load_tester.hpp"
#include "core/models.hpp"

#include <QDialog>
#include <QList>

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace ui {

class LoadChartWidget;

class LoadTestDialog : public QDialog {
    Q_OBJECT
public:
    LoadTestDialog(const QList<core::RequestItem>& requests,
                   const core::RequestData* currentReq = nullptr,
                   const QMap<QString, QString>& env = {},
                   const QMap<QString, QString>& globals = {},
                   QWidget* parent = nullptr,
                   bool dark = true);
    ~LoadTestDialog() override;

private:
    void startTest();
    void stopTest();
    void applySnapshot(const core::LoadTestSnapshot& snap);
    void exportReport(bool asCsv);

    bool m_dark = true;
    core::LoadTester m_tester;
    core::LoadTestSnapshot m_lastSnap;
    QList<core::RequestItem> m_requests;
    bool m_hasCurrentReq = false;
    core::RequestData m_currentReq;
    QMap<QString, QString> m_env;
    QMap<QString, QString> m_globals;

    QComboBox* m_cmbTarget = nullptr;
    QSpinBox* m_spinVus = nullptr;
    QSpinBox* m_spinDuration = nullptr;
    QSpinBox* m_spinRamp = nullptr;
    QSpinBox* m_spinThink = nullptr;
    QSpinBox* m_spinMaxReq = nullptr;
    QPushButton* m_btnStart = nullptr;
    QPushButton* m_btnStop = nullptr;
    QPushButton* m_btnExportJson = nullptr;
    QPushButton* m_btnExportCsv = nullptr;

    QLabel* m_lblState = nullptr;
    QLabel* m_lblReqs = nullptr;
    QLabel* m_lblRps = nullptr;
    QLabel* m_lblErr = nullptr;
    QLabel* m_lblP50 = nullptr;
    QLabel* m_lblP95 = nullptr;
    QLabel* m_lblP99 = nullptr;
    QLabel* m_lblAvg = nullptr;
    LoadChartWidget* m_chart = nullptr;
    QTableWidget* m_tblStatuses = nullptr;
};

} // namespace ui
