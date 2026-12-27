#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"
#include "core/runner.hpp"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextEdit>

namespace ui {

class RunnerTimingChart;

class RunnerDialog : public QDialog {
    Q_OBJECT
public:
    RunnerDialog(
        core::RequestEngine* engine,
        const QString& sourceName,
        const QList<core::RequestItem>& items,
        const QMap<QString, QString>& environment,
        const QMap<QString, QString>& collectionVars,
        const QMap<QString, QString>& globals,
        const core::OrderedJson& defaults,
        QWidget* parent = nullptr,
        bool dark = true);

    QMap<QString, QString> updatedEnv() const { return m_updatedEnv; }
    QMap<QString, QString> updatedGlobals() const { return m_updatedGlobals; }
    bool globalsChanged() const { return m_globalsChanged; }

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void startRun();
    void stopRun();
    void onStarted(int index, const QString& name);
    void onFinished(int index, const core::RunResult& result);
    void onDone(const core::RunSummary& summary);
    void applyFilter();
    void showDetail(int row);
    void exportReport();

    bool m_dark = true;
    core::RequestEngine* m_engine = nullptr;
    QString m_sourceName;
    QList<core::RequestItem> m_items;
    QMap<QString, QString> m_env;
    QMap<QString, QString> m_colVars;
    QMap<QString, QString> m_globals;
    core::OrderedJson m_defaults;
    QMap<QString, QString> m_updatedEnv;
    QMap<QString, QString> m_updatedGlobals;
    bool m_globalsChanged = false;
    core::CollectionRunner* m_runner = nullptr;
    QList<core::RunResult> m_results;
    core::RunSummary m_summary;
    bool m_hasSummary = false;
    int m_filterMode = 0; // 0=All, 1=Passed, 2=Failed

    QSpinBox* m_spnIter = nullptr;
    QSpinBox* m_spnDelay = nullptr;
    QCheckBox* m_chkStop = nullptr;
    QLabel* m_lblDataFile = nullptr;
    QList<QMap<QString, QString>> m_dataRows;
    QPushButton* m_btnRun = nullptr;
    QPushButton* m_btnStop = nullptr;
    QPushButton* m_btnExport = nullptr;
    QPushButton* m_btnAll = nullptr;
    QPushButton* m_btnPass = nullptr;
    QPushButton* m_btnFail = nullptr;
    QProgressBar* m_progress = nullptr;
    RunnerTimingChart* m_chart = nullptr;
    QTableWidget* m_table = nullptr;
    QTabWidget* m_detailTabs = nullptr;
    QTextEdit* m_detailSummary = nullptr;
    QTextEdit* m_detailReqWire = nullptr;
    QTextEdit* m_detailRespWire = nullptr;
    QLabel* m_lblSummary = nullptr;
};

} // namespace ui
