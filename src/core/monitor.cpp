#include "core/monitor.hpp"

#include <QDir>
#include <QFile>
#include <QSaveFile>

#include <algorithm>

namespace core {

namespace {
constexpr int kMaxHistoryPerJob = 50;
} // namespace

OrderedJson MonitorRunLog::toJson() const {
    return OrderedJson{
        {"timestamp", timestamp},
        {"requests_run", requestsRun},
        {"tests_passed", testsPassed},
        {"tests_total", testsTotal},
        {"failures", failures},
        {"duration_ms", durationMs},
        {"summary", summary.toStdString()},
    };
}

MonitorRunLog MonitorRunLog::fromJson(const OrderedJson& j) {
    MonitorRunLog l;
    if (!j.is_object()) return l;
    l.timestamp = jDouble(j, "timestamp", 0.0);
    l.requestsRun = jInt(j, "requests_run", 0);
    l.testsPassed = jInt(j, "tests_passed", 0);
    l.testsTotal = jInt(j, "tests_total", 0);
    l.failures = jInt(j, "failures", 0);
    l.durationMs = jDouble(j, "duration_ms", 0.0);
    l.summary = jStr(j, "summary");
    return l;
}

OrderedJson MonitorJob::toJson() const {
    OrderedJson hist = OrderedJson::array();
    for (const auto& h : history) hist.push_back(h.toJson());
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"collection_id", collectionId.toStdString()},
        {"collection_name", collectionName.toStdString()},
        {"environment_id", environmentId.toStdString()},
        {"interval_seconds", intervalSeconds},
        {"enabled", enabled},
        {"last_run_at", lastRunAt},
        {"last_ok", lastOk},
        {"history", hist},
    };
}

MonitorJob MonitorJob::fromJson(const OrderedJson& j) {
    MonitorJob m;
    if (!j.is_object()) return m;
    m.id = jStr(j, "id", newId());
    m.name = jStr(j, "name", QStringLiteral("Monitor"));
    m.collectionId = jStr(j, "collection_id");
    m.collectionName = jStr(j, "collection_name");
    m.environmentId = jStr(j, "environment_id");
    m.intervalSeconds = std::clamp(jInt(j, "interval_seconds", 300), 10, 86400 * 7);
    m.enabled = jBool(j, "enabled", true);
    m.lastRunAt = jDouble(j, "last_run_at", 0.0);
    m.lastOk = jBool(j, "last_ok", true);
    if (auto it = j.find("history"); it != j.end() && it->is_array()) {
        for (const auto& el : *it) m.history.append(MonitorRunLog::fromJson(el));
    }
    return m;
}

MonitorScheduler::MonitorScheduler(RequestEngine* engine, QObject* parent)
    : QObject(parent), m_engine(engine), m_timer(new QTimer(this)) {
    qRegisterMetaType<core::MonitorRunLog>("core::MonitorRunLog");
    m_timer->setInterval(5000);
    connect(m_timer, &QTimer::timeout, this, &MonitorScheduler::onTick);
}

MonitorScheduler::~MonitorScheduler() {
    stop();
}

void MonitorScheduler::setProviders(CollectionsProvider cols, EnvProvider envs, GlobalsProvider globs) {
    m_colsProvider = std::move(cols);
    m_envProvider = std::move(envs);
    m_globProvider = std::move(globs);
}

QString MonitorScheduler::monitorsFilePath() const {
    const QString base = m_dataDir.isEmpty() ? dataDirPath() : m_dataDir;
    return QDir(base).filePath(QStringLiteral("monitors.json"));
}

void MonitorScheduler::load() {
    m_jobs.clear();
    QFile f(monitorsFilePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    try {
        const auto arr = OrderedJson::parse(f.readAll().toStdString());
        if (arr.is_array()) {
            for (const auto& el : arr) m_jobs.append(MonitorJob::fromJson(el));
        }
    } catch (...) {}
    emit jobsChanged();
}

bool MonitorScheduler::save() const {
    const QString path = monitorsFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    OrderedJson arr = OrderedJson::array();
    for (const auto& j : m_jobs) arr.push_back(j.toJson());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const std::string dump = arr.dump(2);
    if (f.write(dump.data(), static_cast<qint64>(dump.size())) < 0) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

void MonitorScheduler::setJobs(const QList<MonitorJob>& jobs) {
    m_jobs = jobs;
    save();
    emit jobsChanged();
}

void MonitorScheduler::upsertJob(const MonitorJob& job) {
    for (auto& existing : m_jobs) {
        if (existing.id == job.id) {
            existing = job;
            save();
            emit jobsChanged();
            return;
        }
    }
    m_jobs.append(job);
    save();
    emit jobsChanged();
}

void MonitorScheduler::removeJob(const QString& jobId) {
    for (int i = 0; i < m_jobs.size(); ++i) {
        if (m_jobs[i].id == jobId) {
            m_jobs.removeAt(i);
            save();
            emit jobsChanged();
            return;
        }
    }
}

void MonitorScheduler::setJobEnabled(const QString& jobId, bool enabled) {
    for (auto& j : m_jobs) {
        if (j.id == jobId) {
            j.enabled = enabled;
            save();
            emit jobsChanged();
            return;
        }
    }
}

void MonitorScheduler::start() {
    if (!m_timer->isActive()) m_timer->start();
}

void MonitorScheduler::stop() {
    if (m_timer->isActive()) m_timer->stop();
    for (auto it = m_running.begin(); it != m_running.end(); ++it) {
        if (it.value()) {
            it.value()->stop();
            it.value()->wait(3000);
        }
    }
    m_running.clear();
}

void MonitorScheduler::onTick() {
    const double now = nowEpochSeconds();
    for (const auto& j : m_jobs) {
        if (!j.enabled || m_running.contains(j.id)) continue;
        if (now - j.lastRunAt >= static_cast<double>(std::max(10, j.intervalSeconds))) {
            runNow(j.id);
        }
    }
}

bool MonitorScheduler::runNow(const QString& jobId) {
    if (!m_engine || m_running.contains(jobId)) return false;
    MonitorJob* job = nullptr;
    for (auto& j : m_jobs) {
        if (j.id == jobId) { job = &j; break; }
    }
    if (!job) return false;

    QList<RequestItem> items;
    QMap<QString, QString> colVars;
    bool found = false;
    if (m_colsProvider) {
        for (const auto& c : m_colsProvider()) {
            if (c.id == job->collectionId || (!job->collectionName.isEmpty() && c.name == job->collectionName)) {
                c.collectRequests(items);
                colVars = kvToMap(c.variables);
                job->collectionName = c.name;
                found = true;
                break;
            }
        }
    }
    if (!found || items.isEmpty()) {
        MonitorRunLog log;
        log.failures = 1;
        log.summary = !found ? QStringLiteral("Collection not found") : QStringLiteral("Collection has 0 requests");
        finishJob(jobId, log);
        return false;
    }

    const QMap<QString, QString> env = m_envProvider ? m_envProvider(job->environmentId) : QMap<QString, QString>{};
    const QMap<QString, QString> globs = m_globProvider ? m_globProvider() : QMap<QString, QString>{};
    auto* runner = new CollectionRunner(m_engine, items, env, colVars, globs, OrderedJson::object(), 0, 1, false, 5.0, this);
    m_running.insert(jobId, runner);
    emit jobStarted(jobId, job->name);

    connect(runner, &CollectionRunner::runFinished, this, [this, jobId, runner](const RunSummary& s) {
        m_running.remove(jobId);
        runner->deleteLater();
        MonitorRunLog log;
        log.requestsRun = s.requestsRun();
        log.testsPassed = s.testsPassed();
        log.testsTotal = s.testsTotal();
        log.failures = s.failureCount();
        log.durationMs = s.durationMs();
        log.summary = QStringLiteral("%1 req · %2/%3 tests · %4 fail (%5 ms)")
            .arg(log.requestsRun).arg(log.testsPassed).arg(log.testsTotal)
            .arg(log.failures).arg(log.durationMs, 0, 'f', 0);
        finishJob(jobId, log);
    });
    runner->start();
    return true;
}

void MonitorScheduler::finishJob(const QString& jobId, const MonitorRunLog& log) {
    for (auto& j : m_jobs) {
        if (j.id == jobId) {
            j.lastRunAt = log.timestamp;
            j.lastOk = log.ok();
            j.history.prepend(log);
            if (j.history.size() > kMaxHistoryPerJob) j.history.resize(kMaxHistoryPerJob);
            save();
            emit jobsChanged();
            emit jobFinished(jobId, j.name, log);
            return;
        }
    }
}

} // namespace core
