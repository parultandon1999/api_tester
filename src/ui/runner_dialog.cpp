#include "ui/runner_dialog.hpp"
#include "ui/dialogs.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QCloseEvent>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPainter>
#include <QSplitter>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

class RunnerTimingChart final : public QWidget {
public:
    explicit RunnerTimingChart(QWidget* parent = nullptr, bool dark = true)
        : QWidget(parent), m_dark(dark) {
        setFixedHeight(68);
    }

    void setResults(const QList<core::RunResult>& results) {
        m_results = results;
        update();
    }

    void clear() { m_results.clear(); update(); }

protected:
    void paintEvent(QPaintEvent*) override {
        const auto c = theme::colors(m_dark ? 1 : 0);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor(c["surface"]));
        p.setPen(QColor(c["border_soft"]));
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);

        if (m_results.isEmpty()) {
            p.setPen(QColor(c["text_dim"]));
            p.drawText(rect(), Qt::AlignCenter, QStringLiteral("Per-request response timing chart"));
            return;
        }

        const QRectF plot = rect().adjusted(8, 16, -8, -6);
        double maxMs = 10.0;
        for (const auto& r : m_results) maxMs = std::max(maxMs, r.elapsedMs);

        const int n = m_results.size();
        const double gap = n > 40 ? 1.0 : 2.0;
        const double barW = std::max(2.0, (plot.width() - gap * (n - 1)) / n);
        for (int i = 0; i < n; ++i) {
            const auto& r = m_results[i];
            if (r.skipped) continue;
            const double h = std::max(3.0, (r.elapsedMs / maxMs) * plot.height());
            const double x = plot.left() + i * (barW + gap);
            QColor col(r.ok() ? c["ok"] : c["error"]);
            col.setAlpha(215);
            p.fillRect(QRectF(x, plot.bottom() - h, barW, h), col);
        }
        p.setFont(theme::monoFont(8));
        p.setPen(QColor(c["text_dim"]));
        p.drawText(QRectF(8, 2, plot.width(), 13), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("Timing (max %1 ms · %2 run)").arg(maxMs, 0, 'f', 0).arg(n));
    }

private:
    bool m_dark = true;
    QList<core::RunResult> m_results;
};

RunnerDialog::RunnerDialog(
    core::RequestEngine* engine,
    const QString& sourceName,
    const QList<core::RequestItem>& items,
    const QMap<QString, QString>& environment,
    const QMap<QString, QString>& collectionVars,
    const QMap<QString, QString>& globals,
    const core::OrderedJson& defaults,
    QWidget* parent, bool dark)
    : QDialog(parent)
    , m_dark(dark)
    , m_engine(engine)
    , m_sourceName(sourceName)
    , m_items(items)
    , m_env(environment)
    , m_colVars(collectionVars)
    , m_globals(globals)
    , m_defaults(defaults) {
    setWindowTitle(QStringLiteral("Run — ") + sourceName);
    configureSubWindow(this, 960, 680);
    theme::applyNativeWindowStyle(this, theme::isDark());

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(8);

    auto* ctrl = new QHBoxLayout();
    ctrl->addWidget(new QLabel(QStringLiteral("Iterations"), this));
    m_spnIter = new QSpinBox(this);
    m_spnIter->setRange(1, 500);
    ctrl->addWidget(m_spnIter);

    ctrl->addWidget(new QLabel(QStringLiteral("Delay"), this));
    m_spnDelay = new QSpinBox(this);
    m_spnDelay->setRange(0, 60000);
    m_spnDelay->setSingleStep(100);
    m_spnDelay->setSuffix(QStringLiteral(" ms"));
    ctrl->addWidget(m_spnDelay);

    m_chkStop = new QCheckBox(QStringLiteral("Stop on failure"), this);
    m_chkStop->setChecked(core::jBool(m_defaults, "stop_on_test_failure", false));
    ctrl->addWidget(m_chkStop);

    auto* btnData = new QPushButton(QStringLiteral("Data file (CSV/JSON)…"), this);
    connect(btnData, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Load iteration data"), {},
                                                       QStringLiteral("Data files (*.csv *.json);;All files (*)"));
        if (p.isEmpty()) return;
        QString err;
        const auto rows = core::loadDataFile(p, &err);
        if (!err.isEmpty()) {
            dialogs::warning(this, QStringLiteral("Invalid data file"), err);
            return;
        }
        m_dataRows = rows;
        m_lblDataFile->setText(QStringLiteral("%1 (%2 rows)").arg(QFileInfo(p).fileName()).arg(rows.size()));
        m_spnIter->setEnabled(rows.isEmpty());
        if (!rows.isEmpty()) m_spnIter->setValue(rows.size());
    });
    ctrl->addWidget(btnData);
    m_lblDataFile = new QLabel(this);
    m_lblDataFile->setObjectName(QStringLiteral("hint"));
    ctrl->addWidget(m_lblDataFile);
    ctrl->addStretch(1);

    m_btnRun = new QPushButton(QStringLiteral("Run"), this);
    m_btnRun->setObjectName(QStringLiteral("primary"));
    connect(m_btnRun, &QPushButton::clicked, this, &RunnerDialog::startRun);
    ctrl->addWidget(m_btnRun);

    m_btnStop = new QPushButton(QStringLiteral("Stop"), this);
    m_btnStop->setObjectName(QStringLiteral("danger"));
    m_btnStop->setEnabled(false);
    connect(m_btnStop, &QPushButton::clicked, this, &RunnerDialog::stopRun);
    ctrl->addWidget(m_btnStop);
    lay->addLayout(ctrl);

    // Progress + live pass/fail filter bar
    auto* progRow = new QHBoxLayout();
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, m_items.size()));
    m_progress->setValue(0);
    m_progress->setFormat(QStringLiteral("%v / %m"));
    progRow->addWidget(m_progress, 1);

    auto mkFilter = [&](const QString& label, int mode) {
        auto* b = new QPushButton(label, this);
        b->setCheckable(true);
        b->setChecked(mode == 0);
        b->setFixedHeight(24);
        connect(b, &QPushButton::clicked, this, [this, mode]() {
            m_filterMode = mode;
            m_btnAll->setChecked(mode == 0);
            m_btnPass->setChecked(mode == 1);
            m_btnFail->setChecked(mode == 2);
            applyFilter();
        });
        progRow->addWidget(b);
        return b;
    };
    m_btnAll = mkFilter(QStringLiteral("All (0)"), 0);
    m_btnPass = mkFilter(QStringLiteral("Passed (0)"), 1);
    m_btnFail = mkFilter(QStringLiteral("Failed (0)"), 2);
    lay->addLayout(progRow);

    m_chart = new RunnerTimingChart(this, m_dark);
    lay->addWidget(m_chart);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    m_table = new QTableWidget(0, 5, splitter);
    m_table->setHorizontalHeaderLabels({QString(), QStringLiteral("Request"), QStringLiteral("Status"), QStringLiteral("Time"), QStringLiteral("Tests")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto* hh = m_table->horizontalHeader();
    hh->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->setColumnWidth(0, 34);
    hh->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int col : {2, 3, 4}) hh->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int r, int, int, int) { showDetail(r); });

    m_detailTabs = new QTabWidget(splitter);
    m_detailTabs->setDocumentMode(true);
    m_detailSummary = new QTextEdit(m_detailTabs);
    m_detailSummary->setReadOnly(true);
    m_detailSummary->setFont(theme::monoFont(9));
    m_detailSummary->setPlaceholderText(QStringLiteral("Click any row above to inspect test assertions, console logs, and full wire data."));
    m_detailReqWire = new QTextEdit(m_detailTabs);
    m_detailReqWire->setReadOnly(true);
    m_detailReqWire->setFont(theme::monoFont(9));
    m_detailRespWire = new QTextEdit(m_detailTabs);
    m_detailRespWire->setReadOnly(true);
    m_detailRespWire->setFont(theme::monoFont(9));
    m_detailTabs->addTab(m_detailSummary, QStringLiteral("Tests & Console"));
    m_detailTabs->addTab(m_detailReqWire, QStringLiteral("Sent Request"));
    m_detailTabs->addTab(m_detailRespWire, QStringLiteral("Response Wire"));

    splitter->setSizes({310, 220});
    lay->addWidget(splitter, 1);

    auto* footer = new QHBoxLayout();
    m_lblSummary = new QLabel(QStringLiteral("%1 request(s) queued.").arg(m_items.size()), this);
    footer->addWidget(m_lblSummary, 1);
    m_btnExport = new QPushButton(QStringLiteral("Export report…"), this);
    m_btnExport->setEnabled(false);
    connect(m_btnExport, &QPushButton::clicked, this, &RunnerDialog::exportReport);
    footer->addWidget(m_btnExport);
    auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::reject);
    footer->addWidget(btnClose);
    lay->addLayout(footer);

    if (m_items.isEmpty()) {
        m_btnRun->setEnabled(false);
        m_lblSummary->setText(QStringLiteral("This collection has no requests."));
    }
}

void RunnerDialog::startRun() {
    m_table->setRowCount(0);
    m_detailSummary->clear();
    m_detailReqWire->clear();
    m_detailRespWire->clear();
    m_results.clear();
    m_chart->clear();
    m_hasSummary = false;
    m_filterMode = 0;
    m_btnAll->setChecked(true); m_btnPass->setChecked(false); m_btnFail->setChecked(false);
    m_btnAll->setText(QStringLiteral("All (0)"));
    m_btnPass->setText(QStringLiteral("Passed (0)"));
    m_btnFail->setText(QStringLiteral("Failed (0)"));
    m_progress->setRange(0, qMax(1, m_items.size() * m_spnIter->value()));
    m_progress->setValue(0);
    m_btnRun->setEnabled(false);
    m_btnStop->setEnabled(true);
    m_btnExport->setEnabled(false);
    m_lblSummary->setText(QStringLiteral("Running…"));
    m_lblSummary->setProperty("tone", QStringLiteral("accent"));
    if (auto* st = m_lblSummary->style()) { st->unpolish(m_lblSummary); st->polish(m_lblSummary); }

    m_runner = new core::CollectionRunner(
        m_engine, m_items, m_env, m_colVars, m_globals, m_defaults,
        m_spnDelay->value(), m_spnIter->value(), m_chkStop->isChecked(),
        core::jDouble(m_defaults, "script_timeout", 5.0), this);
    if (!m_dataRows.isEmpty()) m_runner->setDataRows(m_dataRows);
    connect(m_runner, &core::CollectionRunner::requestStarted, this, &RunnerDialog::onStarted);
    connect(m_runner, &core::CollectionRunner::requestFinished, this, &RunnerDialog::onFinished);
    connect(m_runner, &core::CollectionRunner::runFinished, this, &RunnerDialog::onDone);
    connect(m_runner, &core::CollectionRunner::envUpdated, this, [this](const QMap<QString, QString>& env) {
        for (auto it = env.constBegin(); it != env.constEnd(); ++it) {
            m_env.insert(it.key(), it.value());
            m_updatedEnv.insert(it.key(), it.value());
        }
    });
    connect(m_runner, &core::CollectionRunner::globalsUpdated, this, [this](const QMap<QString, QString>& globs) {
        if (globs != m_globals) {
            m_globals = globs;
            m_updatedGlobals = globs;
            m_globalsChanged = true;
        }
    });
    m_runner->start();
}

void RunnerDialog::stopRun() {
    if (m_runner) {
        m_runner->stop();
        m_btnStop->setEnabled(false);
        m_lblSummary->setText(QStringLiteral("Stopping after current request…"));
    }
}

void RunnerDialog::onStarted(int /*index*/, const QString& name) {
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    m_table->setItem(row, 0, new QTableWidgetItem(QStringLiteral("…")));
    m_table->setItem(row, 1, new QTableWidgetItem(name));
    m_table->setItem(row, 2, new QTableWidgetItem(QStringLiteral("running")));
    m_table->setItem(row, 3, new QTableWidgetItem(QString()));
    m_table->setItem(row, 4, new QTableWidgetItem(QString()));
    m_table->scrollToBottom();
}

void RunnerDialog::onFinished(int index, const core::RunResult& result) {
    m_results.append(result);
    const int row = qBound(0, index, m_table->rowCount() - 1);
    if (m_table->rowCount() == 0) return;
    const bool ok = result.ok();
    m_table->setItem(row, 0, new QTableWidgetItem(result.skipped ? QStringLiteral("–") : (ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"))));
    m_table->setItem(row, 1, new QTableWidgetItem(result.method + QStringLiteral("  ") + result.name));
    m_table->setItem(row, 2, new QTableWidgetItem(result.error.isEmpty() ? QString::number(result.statusCode) : result.error));
    m_table->setItem(row, 3, new QTableWidgetItem(QStringLiteral("%1 ms").arg(result.elapsedMs, 0, 'f', 0)));
    m_table->setItem(row, 4, new QTableWidgetItem(result.total() ? QStringLiteral("%1/%2").arg(result.passed()).arg(result.total()) : QStringLiteral("—")));

    const auto c = theme::colors(m_dark ? 1 : 0);
    const QColor col(result.skipped ? c["text_dim"] : (ok ? c["ok"] : c["error"]));
    for (int colIdx = 0; colIdx < 5; ++colIdx) {
        if (auto* cell = m_table->item(row, colIdx)) cell->setForeground(col);
    }
    m_progress->setValue(m_progress->value() + 1);
    m_chart->setResults(m_results);

    int passed = 0, failed = 0;
    for (const auto& r : m_results) {
        if (r.skipped) continue;
        if (r.ok()) ++passed;
        else ++failed;
    }
    m_btnAll->setText(QStringLiteral("All (%1)").arg(m_results.size()));
    m_btnPass->setText(QStringLiteral("Passed (%1)").arg(passed));
    m_btnFail->setText(QStringLiteral("Failed (%1)").arg(failed));
    applyFilter();
}

void RunnerDialog::applyFilter() {
    for (int i = 0; i < m_table->rowCount() && i < m_results.size(); ++i) {
        const auto& r = m_results[i];
        bool vis = true;
        if (m_filterMode == 1) vis = !r.skipped && r.ok();
        else if (m_filterMode == 2) vis = !r.skipped && !r.ok();
        m_table->setRowHidden(i, !vis);
    }
}

void RunnerDialog::onDone(const core::RunSummary& summary) {
    m_summary = summary;
    m_hasSummary = true;
    m_btnRun->setEnabled(true);
    m_btnStop->setEnabled(false);
    m_btnExport->setEnabled(true);
    const int fails = summary.failureCount();
    m_lblSummary->setText(QStringLiteral("%1 request(s) · %2/%3 tests passed · %4 failure(s) · %5 s")
        .arg(summary.requestsRun()).arg(summary.testsPassed()).arg(summary.testsTotal())
        .arg(fails).arg(summary.durationMs() / 1000.0, 0, 'f', 2));
    m_lblSummary->setProperty("tone", fails ? QStringLiteral("error") : QStringLiteral("ok"));
    if (auto* st = m_lblSummary->style()) { st->unpolish(m_lblSummary); st->polish(m_lblSummary); }
    if (!m_results.isEmpty() && m_table->currentRow() < 0) {
        m_table->selectRow(0);
        showDetail(0);
    }
}

void RunnerDialog::showDetail(int row) {
    if (row < 0 || row >= m_results.size()) return;
    const auto& r = m_results[row];
    QStringList lines = {r.method + QStringLiteral("  ") + r.url, QString()};
    if (!r.error.isEmpty()) lines << (QStringLiteral("Error: ") + r.error);
    else lines << QStringLiteral("Status %1 · %2 ms · %3 bytes").arg(r.statusCode).arg(r.elapsedMs, 0, 'f', 0).arg(r.sizeBytes);
    if (!r.tests.isEmpty()) {
        lines << QString() << QStringLiteral("Tests");
        for (const auto& [name, passed] : r.tests) {
            lines << QStringLiteral("  [%1] %2%3").arg(passed ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name,
                passed ? QString() : (QStringLiteral("   → ") + r.details.value(name)));
        }
    }
    if (!r.logs.isEmpty()) {
        lines << QString() << QStringLiteral("Console");
        for (const auto& l : r.logs) lines << (QStringLiteral("  ") + l);
    }
    m_detailSummary->setPlainText(lines.join(QLatin1Char('\n')));

    QStringList reqLines = {r.method + QStringLiteral(" ") + r.url, QStringLiteral("── Headers ──")};
    for (auto it = r.reqHeaders.constBegin(); it != r.reqHeaders.constEnd(); ++it) {
        reqLines << QStringLiteral("%1: %2").arg(it.key(), it.value());
    }
    if (!r.reqBody.isEmpty()) reqLines << QString() << QStringLiteral("── Body ──") << r.reqBody;
    m_detailReqWire->setPlainText(reqLines.join(QLatin1Char('\n')));

    QStringList respLines = {QStringLiteral("HTTP %1 · %2 ms · %3 bytes").arg(r.statusCode).arg(r.elapsedMs, 0, 'f', 1).arg(r.sizeBytes),
                             QStringLiteral("── Headers ──")};
    for (auto it = r.respHeaders.constBegin(); it != r.respHeaders.constEnd(); ++it) {
        respLines << QStringLiteral("%1: %2").arg(it.key(), it.value());
    }
    if (!r.respBody.isEmpty()) respLines << QString() << QStringLiteral("── Body ──") << r.respBody;
    m_detailRespWire->setPlainText(respLines.join(QLatin1Char('\n')));
}

void RunnerDialog::exportReport() {
    if (!m_hasSummary) return;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString selected;
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export run report"), QStringLiteral("run-%1.html").arg(stamp),
        QStringLiteral("HTML report (*.html);;JSON report (*.json);;JUnit XML (*.xml);;Text report (*.txt)"), &selected);
    if (path.isEmpty()) return;

    QByteArray out;
    if (path.endsWith(QLatin1String(".json")) || selected.contains(QLatin1String("JSON"))) {
        out = QByteArray::fromStdString(m_summary.asJson(m_sourceName).dump(2));
    } else if (path.endsWith(QLatin1String(".xml")) || selected.contains(QLatin1String("JUnit"))) {
        out = m_summary.asJUnitXml(m_sourceName).toUtf8();
    } else if (path.endsWith(QLatin1String(".txt")) || selected.contains(QLatin1String("Text"))) {
        out = m_summary.asText().toUtf8();
    } else {
        out = m_summary.asHtml(m_sourceName).toUtf8();
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        dialogs::warning(this, QStringLiteral("Export failed"), f.errorString());
        return;
    }
    f.write(out);
    dialogs::information(this, QStringLiteral("Exported"), QStringLiteral("Saved run report to:\n") + path);
}

void RunnerDialog::closeEvent(QCloseEvent* event) {
    if (m_runner && m_runner->isRunning()) {
        m_runner->stop();
        m_runner->wait(3000);
    }
    event->accept();
}

} // namespace ui
