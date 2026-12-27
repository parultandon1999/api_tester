#include "ui/load_test_dialog.hpp"
#include "core/runner.hpp"
#include "ui/dialogs.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"

#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

class LoadChartWidget final : public QWidget {
public:
    explicit LoadChartWidget(QWidget* parent = nullptr, bool dark = true)
        : QWidget(parent), m_dark(dark) {
        setMinimumHeight(210);
    }

    void setDark(bool dark) { m_dark = dark; update(); }
    void setTimeline(const QList<core::LoadTimeBucket>& timeline) {
        m_timeline = timeline;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const auto c = theme::colors(m_dark ? 1 : 0);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF bgRect = rect().adjusted(0, 0, -1, -1);
        p.fillRect(bgRect, QColor(c["surface"]));
        p.setPen(QColor(c["border_soft"]));
        p.drawRoundedRect(bgRect, 6, 6);

        if (m_timeline.isEmpty()) {
            p.setPen(QColor(c["text_dim"]));
            p.drawText(rect(), Qt::AlignCenter, QStringLiteral("Latency (avg / p95) & Throughput chart appears here once the test starts"));
            return;
        }

        const QRectF plot = bgRect.adjusted(48, 22, -44, -26);
        double maxLat = 10.0;
        int maxRps = 1;
        for (const auto& b : m_timeline) {
            maxLat = std::max(maxLat, std::max(b.p95Ms, b.avgMs));
            maxRps = std::max(maxRps, b.count);
        }
        maxLat *= 1.15;

        // Horizontal gridlines
        const QColor gridCol(c["border_soft"]);
        QPen gridPen(gridCol, 1, Qt::DashLine);
        p.setFont(theme::monoFont(8));
        for (int i = 0; i <= 4; ++i) {
            const double y = plot.bottom() - (plot.height() * i / 4.0);
            p.setPen(gridPen);
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            p.setPen(QColor(c["text_dim"]));
            p.drawText(QRectF(4, y - 8, 40, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(maxLat * i / 4.0, 'f', 0));
            p.drawText(QRectF(plot.right() + 4, y - 8, 36, 16), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::number(qRound(maxRps * i / 4.0)));
        }

        const int n = m_timeline.size();
        auto xFor = [&](int idx) -> double {
            if (n == 1) return plot.center().x();
            return plot.left() + (plot.width() * idx) / (n - 1);
        };
        auto yLat = [&](double ms) -> double {
            return plot.bottom() - (ms / maxLat) * plot.height();
        };

        // Throughput bars (background)
        const double barW = std::max(4.0, std::min(22.0, plot.width() / std::max(2, n) * 0.55));
        for (int i = 0; i < n; ++i) {
            const auto& b = m_timeline[i];
            const double h = (static_cast<double>(b.count) / maxRps) * plot.height();
            const double x = xFor(i) - barW / 2.0;
            QColor barCol(c["accent"]);
            barCol.setAlpha(m_dark ? 55 : 42);
            p.fillRect(QRectF(x, plot.bottom() - h, barW, h), barCol);
            if (b.errors > 0) {
                const double eh = (static_cast<double>(b.errors) / maxRps) * plot.height();
                QColor errCol(c["error"]);
                errCol.setAlpha(150);
                p.fillRect(QRectF(x, plot.bottom() - eh, barW, eh), errCol);
            }
        }

        // Avg latency line
        QPainterPath avgPath, p95Path;
        for (int i = 0; i < n; ++i) {
            const QPointF pa(xFor(i), yLat(m_timeline[i].avgMs));
            const QPointF pp(xFor(i), yLat(m_timeline[i].p95Ms));
            if (i == 0) { avgPath.moveTo(pa); p95Path.moveTo(pp); }
            else { avgPath.lineTo(pa); p95Path.lineTo(pp); }
        }
        p.setPen(QPen(QColor(c["ok"]), 2.0));
        p.drawPath(avgPath);
        p.setPen(QPen(QColor(c["warn"]), 2.0));
        p.drawPath(p95Path);

        // Legend & axis labels
        p.setPen(QColor(c["text_dim"]));
        p.drawText(QRectF(plot.left(), 3, 280, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("Latency (ms) · Green=avg · Amber=p95 · Bars=req/s"));
        p.drawText(QRectF(plot.left(), plot.bottom() + 6, plot.width(), 16), Qt::AlignCenter,
                   QStringLiteral("%1 s elapsed").arg(m_timeline.last().secondIndex + 1));
    }

private:
    bool m_dark = true;
    QList<core::LoadTimeBucket> m_timeline;
};

LoadTestDialog::LoadTestDialog(
    const QList<core::RequestItem>& requests,
    const core::RequestData* currentReq,
    const QMap<QString, QString>& env,
    const QMap<QString, QString>& globals,
    QWidget* parent,
    bool dark)
    : QDialog(parent)
    , m_dark(dark)
    , m_requests(requests)
    , m_hasCurrentReq(currentReq != nullptr)
    , m_env(env)
    , m_globals(globals) {
    if (currentReq) m_currentReq = *currentReq;

    setWindowTitle(QStringLiteral("Performance / VU Load Tester"));
    configureSubWindow(this, 860, 620);
    theme::applyNativeWindowStyle(this, dark);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 12);
    root->setSpacing(10);

    // Config row
    auto* cfgLay = new QGridLayout();
    cfgLay->setSpacing(8);
    cfgLay->addWidget(new QLabel(QStringLiteral("Target Request:"), this), 0, 0);
    m_cmbTarget = new QComboBox(this);
    if (m_hasCurrentReq) {
        m_cmbTarget->addItem(QStringLiteral("[Current Tab] %1 %2").arg(m_currentReq.method, m_currentReq.url.left(64)), -1);
    }
    for (int i = 0; i < m_requests.size(); ++i) {
        const auto& r = m_requests[i];
        m_cmbTarget->addItem(QStringLiteral("%1 %2 — %3").arg(r.method, r.name, r.url.left(48)), i);
    }
    cfgLay->addWidget(m_cmbTarget, 0, 1, 1, 7);

    cfgLay->addWidget(new QLabel(QStringLiteral("Virtual Users:"), this), 1, 0);
    m_spinVus = new QSpinBox(this); m_spinVus->setRange(1, 200); m_spinVus->setValue(5);
    cfgLay->addWidget(m_spinVus, 1, 1);

    cfgLay->addWidget(new QLabel(QStringLiteral("Duration (s):"), this), 1, 2);
    m_spinDuration = new QSpinBox(this); m_spinDuration->setRange(1, 3600); m_spinDuration->setValue(10);
    cfgLay->addWidget(m_spinDuration, 1, 3);

    cfgLay->addWidget(new QLabel(QStringLiteral("Ramp-up (s):"), this), 1, 4);
    m_spinRamp = new QSpinBox(this); m_spinRamp->setRange(0, 600); m_spinRamp->setValue(0);
    cfgLay->addWidget(m_spinRamp, 1, 5);

    cfgLay->addWidget(new QLabel(QStringLiteral("Think (ms):"), this), 1, 6);
    m_spinThink = new QSpinBox(this); m_spinThink->setRange(0, 60000); m_spinThink->setValue(0);
    cfgLay->addWidget(m_spinThink, 1, 7);

    cfgLay->addWidget(new QLabel(QStringLiteral("Max requests (0=∞):"), this), 2, 0);
    m_spinMaxReq = new QSpinBox(this); m_spinMaxReq->setRange(0, 100000); m_spinMaxReq->setValue(0);
    cfgLay->addWidget(m_spinMaxReq, 2, 1);

    m_lblState = new QLabel(QStringLiteral("Idle"), this);
    m_lblState->setProperty("tone", QStringLiteral("dim"));
    cfgLay->addWidget(m_lblState, 2, 2, 1, 3);

    m_btnStart = new QPushButton(QStringLiteral("Start Load Test"), this);
    m_btnStart->setObjectName(QStringLiteral("primary"));
    connect(m_btnStart, &QPushButton::clicked, this, &LoadTestDialog::startTest);
    m_btnStop = new QPushButton(QStringLiteral("Stop"), this);
    m_btnStop->setEnabled(false);
    connect(m_btnStop, &QPushButton::clicked, this, &LoadTestDialog::stopTest);
    cfgLay->addWidget(m_btnStart, 2, 5, 1, 2);
    cfgLay->addWidget(m_btnStop, 2, 7);
    root->addLayout(cfgLay);

    // KPI cards row
    auto* kpiLay = new QHBoxLayout();
    kpiLay->setSpacing(8);
    auto mkCard = [&](const QString& title, QLabel** outVal) {
        auto* card = new QFrame(this);
        card->setObjectName(QStringLiteral("card"));
        card->setFrameShape(QFrame::StyledPanel);
        auto* vl = new QVBoxLayout(card);
        vl->setContentsMargins(10, 6, 10, 6);
        vl->setSpacing(2);
        auto* lt = new QLabel(title, card);
        lt->setProperty("tone", QStringLiteral("dim"));
        auto* lv = new QLabel(QStringLiteral("—"), card);
        QFont f = lv->font(); f.setBold(true); f.setPointSize(f.pointSize() + 2); lv->setFont(f);
        vl->addWidget(lt);
        vl->addWidget(lv);
        *outVal = lv;
        kpiLay->addWidget(card, 1);
    };
    mkCard(QStringLiteral("Requests"), &m_lblReqs);
    mkCard(QStringLiteral("RPS"), &m_lblRps);
    mkCard(QStringLiteral("Error Rate"), &m_lblErr);
    mkCard(QStringLiteral("Avg (ms)"), &m_lblAvg);
    mkCard(QStringLiteral("p50 (ms)"), &m_lblP50);
    mkCard(QStringLiteral("p95 (ms)"), &m_lblP95);
    mkCard(QStringLiteral("p99 (ms)"), &m_lblP99);
    root->addLayout(kpiLay);

    // Chart
    m_chart = new LoadChartWidget(this, dark);
    root->addWidget(m_chart, 2);

    // Status code table
    m_tblStatuses = new QTableWidget(0, 3, this);
    m_tblStatuses->setHorizontalHeaderLabels({QStringLiteral("HTTP Status"), QStringLiteral("Count"), QStringLiteral("Share")});
    m_tblStatuses->verticalHeader()->setVisible(false);
    m_tblStatuses->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tblStatuses->setMaximumHeight(130);
    m_tblStatuses->setEditTriggers(QAbstractItemView::NoEditTriggers);
    root->addWidget(m_tblStatuses, 1);

    // Footer export buttons
    auto* foot = new QHBoxLayout();
    m_btnExportJson = new QPushButton(QStringLiteral("Export JSON…"), this);
    m_btnExportJson->setEnabled(false);
    connect(m_btnExportJson, &QPushButton::clicked, this, [this]() { exportReport(false); });
    m_btnExportCsv = new QPushButton(QStringLiteral("Export CSV…"), this);
    m_btnExportCsv->setEnabled(false);
    connect(m_btnExportCsv, &QPushButton::clicked, this, [this]() { exportReport(true); });
    auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
    foot->addWidget(m_btnExportJson);
    foot->addWidget(m_btnExportCsv);
    foot->addStretch();
    foot->addWidget(btnClose);
    root->addLayout(foot);

    connect(&m_tester, &core::LoadTester::progress, this, &LoadTestDialog::applySnapshot);
    connect(&m_tester, &core::LoadTester::finished, this, [this](const core::LoadTestSnapshot& snap) {
        applySnapshot(snap);
        m_btnStart->setEnabled(true);
        m_btnStop->setEnabled(false);
        m_btnExportJson->setEnabled(snap.totalRequests > 0);
        m_btnExportCsv->setEnabled(snap.totalRequests > 0);
        m_lblState->setText(QStringLiteral("Done · %1 req in %2 s").arg(snap.totalRequests).arg(snap.elapsedSec, 0, 'f', 1));
        m_lblState->setProperty("tone", snap.errorCount == 0 ? QStringLiteral("ok") : QStringLiteral("warn"));
        if (auto* st = m_lblState->style()) { st->unpolish(m_lblState); st->polish(m_lblState); }
    });
}

LoadTestDialog::~LoadTestDialog() {
    m_tester.stop();
}

void LoadTestDialog::startTest() {
    if (m_cmbTarget->count() == 0) {
        dialogs::warning(this, QStringLiteral("Load Test"), QStringLiteral("No requests available to test."));
        return;
    }
    core::LoadTestConfig cfg;
    const int idx = m_cmbTarget->currentData().toInt();
    if (idx == -1 && m_hasCurrentReq) {
        cfg.request = m_currentReq;
    } else if (idx >= 0 && idx < m_requests.size()) {
        core::VariableResolver vr(m_env, {}, m_globals);
        cfg.request = core::itemToRequestData(m_requests[idx], vr);
    }
    if (cfg.request.url.trimmed().isEmpty()) {
        dialogs::warning(this, QStringLiteral("Load Test"), QStringLiteral("Selected request has an empty URL."));
        return;
    }
    cfg.virtualUsers = m_spinVus->value();
    cfg.durationSeconds = m_spinDuration->value();
    cfg.rampUpSeconds = m_spinRamp->value();
    cfg.thinkTimeMs = m_spinThink->value();
    cfg.maxRequests = m_spinMaxReq->value();

    m_btnStart->setEnabled(false);
    m_btnStop->setEnabled(true);
    m_btnExportJson->setEnabled(false);
    m_btnExportCsv->setEnabled(false);
    m_lblState->setText(QStringLiteral("Running…"));
    m_lblState->setProperty("tone", QStringLiteral("accent"));
    if (auto* st = m_lblState->style()) { st->unpolish(m_lblState); st->polish(m_lblState); }
    m_tester.start(cfg);
}

void LoadTestDialog::stopTest() {
    m_btnStop->setEnabled(false);
    m_lblState->setText(QStringLiteral("Stopping…"));
    m_tester.stop();
}

void LoadTestDialog::applySnapshot(const core::LoadTestSnapshot& snap) {
    m_lastSnap = snap;
    m_lblReqs->setText(QString::number(snap.totalRequests));
    m_lblRps->setText(QString::number(snap.rps, 'f', 1));
    m_lblErr->setText(QStringLiteral("%1%").arg(snap.errorRatePct, 0, 'f', 1));
    m_lblErr->setProperty("tone", snap.errorCount > 0 ? QStringLiteral("error") : QStringLiteral("ok"));
    if (auto* st = m_lblErr->style()) { st->unpolish(m_lblErr); st->polish(m_lblErr); }
    m_lblAvg->setText(QString::number(snap.avgMs, 'f', 1));
    m_lblP50->setText(QString::number(snap.p50Ms, 'f', 1));
    m_lblP95->setText(QString::number(snap.p95Ms, 'f', 1));
    m_lblP99->setText(QString::number(snap.p99Ms, 'f', 1));
    if (snap.running) {
        m_lblState->setText(QStringLiteral("Running · %1 VUs · %2 s").arg(snap.activeVus).arg(snap.elapsedSec, 0, 'f', 1));
    }
    if (m_chart) m_chart->setTimeline(snap.timeline);

    m_tblStatuses->setRowCount(0);
    for (auto it = snap.statusCounts.constBegin(); it != snap.statusCounts.constEnd(); ++it) {
        const int r = m_tblStatuses->rowCount();
        m_tblStatuses->insertRow(r);
        const QString code = it.key() == 0 ? QStringLiteral("Network / Timeout") : QString::number(it.key());
        const double pct = snap.totalRequests > 0 ? (100.0 * it.value() / snap.totalRequests) : 0.0;
        m_tblStatuses->setItem(r, 0, new QTableWidgetItem(code));
        m_tblStatuses->setItem(r, 1, new QTableWidgetItem(QString::number(it.value())));
        m_tblStatuses->setItem(r, 2, new QTableWidgetItem(QStringLiteral("%1%").arg(pct, 0, 'f', 1)));
    }
}

void LoadTestDialog::exportReport(bool asCsv) {
    const QString filter = asCsv ? QStringLiteral("CSV (*.csv)") : QStringLiteral("JSON (*.json)");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export Load Test Report"),
        asCsv ? QStringLiteral("load_test.csv") : QStringLiteral("load_test.json"), filter);
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        dialogs::warning(this, QStringLiteral("Export"), f.errorString());
        return;
    }
    if (asCsv) f.write(m_lastSnap.asCsv().toUtf8());
    else f.write(m_lastSnap.asJson(m_cmbTarget->currentText()).dump(2).c_str());
    Toast::success(this, QStringLiteral("Exported load test report."));
}

} // namespace ui
