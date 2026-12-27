#include "ui/monitor_dialog.hpp"
#include "ui/dialogs.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

namespace ui {

MonitorDialog::MonitorDialog(
    core::MonitorScheduler* scheduler,
    const QList<core::Collection>& collections,
    const QList<core::Environment>& environments,
    QWidget* parent,
    bool dark)
    : QDialog(parent)
    , m_dark(dark)
    , m_scheduler(scheduler)
    , m_collections(collections)
    , m_environments(environments) {
    setWindowTitle(QStringLiteral("Scheduled Collection Monitors"));
    configureSubWindow(this, 860, 560);
    theme::applyNativeWindowStyle(this, dark);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 12);
    root->setSpacing(8);

    auto* hint = new QLabel(QStringLiteral("Monitors run selected collections automatically at the configured interval while API Tester is open."), this);
    hint->setObjectName(QStringLiteral("hint"));
    root->addWidget(hint);

    auto* split = new QSplitter(Qt::Horizontal, this);

    // Left: job table
    auto* leftW = new QWidget(split);
    auto* ll = new QVBoxLayout(leftW);
    ll->setContentsMargins(0, 0, 4, 0);
    m_tblJobs = new QTableWidget(0, 4, leftW);
    m_tblJobs->setHorizontalHeaderLabels({QStringLiteral("Name"), QStringLiteral("Collection"), QStringLiteral("Every"), QStringLiteral("Status")});
    m_tblJobs->verticalHeader()->setVisible(false);
    m_tblJobs->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tblJobs->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tblJobs->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tblJobs->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tblJobs->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tblJobs->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_tblJobs->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    connect(m_tblJobs, &QTableWidget::itemSelectionChanged, this, &MonitorDialog::loadSelected);
    ll->addWidget(m_tblJobs, 1);

    auto* lb = new QHBoxLayout();
    auto* btnAdd = new QPushButton(QStringLiteral("+ New Monitor"), leftW);
    connect(btnAdd, &QPushButton::clicked, this, &MonitorDialog::addJob);
    auto* btnRun = new QPushButton(QStringLiteral("Run Now"), leftW);
    btnRun->setObjectName(QStringLiteral("primary"));
    connect(btnRun, &QPushButton::clicked, this, &MonitorDialog::runSelectedNow);
    auto* btnDel = new QPushButton(QStringLiteral("Delete"), leftW);
    connect(btnDel, &QPushButton::clicked, this, &MonitorDialog::deleteSelected);
    lb->addWidget(btnAdd);
    lb->addWidget(btnRun);
    lb->addWidget(btnDel);
    lb->addStretch();
    ll->addLayout(lb);

    // Right: editor + history log
    auto* rightW = new QWidget(split);
    auto* rl = new QVBoxLayout(rightW);
    rl->setContentsMargins(6, 0, 0, 0);
    auto* form = new QFormLayout();
    m_txtName = new QLineEdit(rightW);
    m_cmbCol = new QComboBox(rightW);
    for (const auto& c : m_collections) m_cmbCol->addItem(c.name, c.id);
    m_cmbEnv = new QComboBox(rightW);
    m_cmbEnv->addItem(QStringLiteral("(None)"), QString());
    for (const auto& e : m_environments) m_cmbEnv->addItem(e.name, e.id);
    m_spinInterval = new QSpinBox(rightW);
    m_spinInterval->setRange(10, 86400 * 7);
    m_spinInterval->setValue(300);
    m_spinInterval->setSuffix(QStringLiteral(" s"));
    m_chkEnabled = new QCheckBox(QStringLiteral("Enabled (run automatically)"), rightW);
    form->addRow(QStringLiteral("Name:"), m_txtName);
    form->addRow(QStringLiteral("Collection:"), m_cmbCol);
    form->addRow(QStringLiteral("Environment:"), m_cmbEnv);
    form->addRow(QStringLiteral("Interval:"), m_spinInterval);
    form->addRow(QString(), m_chkEnabled);
    rl->addLayout(form);

    auto* btnSave = new QPushButton(QStringLiteral("Save Changes"), rightW);
    connect(btnSave, &QPushButton::clicked, this, &MonitorDialog::saveSelected);
    rl->addWidget(btnSave, 0, Qt::AlignLeft);

    rl->addWidget(new QLabel(QStringLiteral("Recent Run History:"), rightW));
    m_lstHistory = new QListWidget(rightW);
    m_lstHistory->setFont(theme::monoFont(9));
    rl->addWidget(m_lstHistory, 1);

    split->setSizes({440, 390});
    root->addWidget(split, 1);

    auto* foot = new QHBoxLayout();
    foot->addStretch();
    auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
    foot->addWidget(btnClose);
    root->addLayout(foot);

    connect(m_scheduler, &core::MonitorScheduler::jobsChanged, this, &MonitorDialog::reloadList);
    reloadList();
}

QString MonitorDialog::selectedJobId() const {
    const int r = m_tblJobs->currentRow();
    if (r < 0 || !m_tblJobs->item(r, 0)) return {};
    return m_tblJobs->item(r, 0)->data(Qt::UserRole).toString();
}

void MonitorDialog::reloadList() {
    const QString keepId = selectedJobId();
    const auto jobs = m_scheduler->jobs();
    const auto c = theme::colors(m_dark ? 1 : 0);
    m_tblJobs->setRowCount(0);
    int reselect = -1;
    for (int i = 0; i < jobs.size(); ++i) {
        const auto& j = jobs[i];
        m_tblJobs->insertRow(i);
        auto* nItem = new QTableWidgetItem(j.name);
        nItem->setData(Qt::UserRole, j.id);
        m_tblJobs->setItem(i, 0, nItem);
        m_tblJobs->setItem(i, 1, new QTableWidgetItem(j.collectionName));
        m_tblJobs->setItem(i, 2, new QTableWidgetItem(QStringLiteral("%1s").arg(j.intervalSeconds)));
        QString status = !j.enabled ? QStringLiteral("Paused")
            : (m_scheduler->isJobRunning(j.id) ? QStringLiteral("Running…")
               : (j.lastRunAt <= 0 ? QStringLiteral("Pending")
                  : (j.lastOk ? QStringLiteral("PASS") : QStringLiteral("FAIL"))));
        auto* sItem = new QTableWidgetItem(status);
        sItem->setForeground(QColor(status == QLatin1String("PASS") ? c["ok"]
            : (status == QLatin1String("FAIL") ? c["error"] : c["text_dim"])));
        m_tblJobs->setItem(i, 3, sItem);
        if (j.id == keepId) reselect = i;
    }
    if (reselect >= 0) m_tblJobs->selectRow(reselect);
    else if (!jobs.isEmpty()) m_tblJobs->selectRow(0);
    loadSelected();
}

void MonitorDialog::loadSelected() {
    m_lstHistory->clear();
    const QString id = selectedJobId();
    if (id.isEmpty()) return;
    const auto c = theme::colors(m_dark ? 1 : 0);
    for (const auto& j : m_scheduler->jobs()) {
        if (j.id != id) continue;
        m_txtName->setText(j.name);
        const int ci = m_cmbCol->findData(j.collectionId);
        if (ci >= 0) m_cmbCol->setCurrentIndex(ci);
        const int ei = m_cmbEnv->findData(j.environmentId);
        if (ei >= 0) m_cmbEnv->setCurrentIndex(ei);
        m_spinInterval->setValue(j.intervalSeconds);
        m_chkEnabled->setChecked(j.enabled);
        for (const auto& h : j.history) {
            const QString ts = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(h.timestamp))
                .toLocalTime().toString(QStringLiteral("MM-dd HH:mm:ss"));
            auto* it = new QListWidgetItem(QStringLiteral("%1  %2  %3")
                .arg(ts, h.ok() ? QStringLiteral("PASS") : QStringLiteral("FAIL"), h.summary), m_lstHistory);
            it->setForeground(QColor(h.ok() ? c["ok"] : c["error"]));
        }
        return;
    }
}

void MonitorDialog::addJob() {
    if (m_collections.isEmpty()) {
        dialogs::warning(this, QStringLiteral("Monitors"), QStringLiteral("Create a collection first."));
        return;
    }
    core::MonitorJob job;
    job.name = QStringLiteral("Monitor %1").arg(m_scheduler->jobs().size() + 1);
    job.collectionId = m_collections.first().id;
    job.collectionName = m_collections.first().name;
    job.intervalSeconds = 300;
    job.enabled = false;
    m_scheduler->upsertJob(job);
    if (m_tblJobs->rowCount() > 0) m_tblJobs->selectRow(m_tblJobs->rowCount() - 1);
}

void MonitorDialog::saveSelected() {
    const QString id = selectedJobId();
    if (id.isEmpty()) return;
    for (auto j : m_scheduler->jobs()) {
        if (j.id != id) continue;
        j.name = m_txtName->text().trimmed().isEmpty() ? QStringLiteral("Monitor") : m_txtName->text().trimmed();
        j.collectionId = m_cmbCol->currentData().toString();
        j.collectionName = m_cmbCol->currentText();
        j.environmentId = m_cmbEnv->currentData().toString();
        j.intervalSeconds = m_spinInterval->value();
        j.enabled = m_chkEnabled->isChecked();
        m_scheduler->upsertJob(j);
        Toast::success(this, QStringLiteral("Saved monitor \"%1\".").arg(j.name));
        return;
    }
}

void MonitorDialog::deleteSelected() {
    const QString id = selectedJobId();
    if (!id.isEmpty()) m_scheduler->removeJob(id);
}

void MonitorDialog::runSelectedNow() {
    const QString id = selectedJobId();
    if (id.isEmpty()) return;
    if (m_scheduler->runNow(id)) {
        Toast::info(this, QStringLiteral("Monitor run started…"));
    }
}

} // namespace ui
