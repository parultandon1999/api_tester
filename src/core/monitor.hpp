#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"
#include "core/runner.hpp"

#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

namespace core {

struct MonitorRunLog {
    double timestamp = nowEpochSeconds();
    int requestsRun = 0;
    int testsPassed = 0;
    int testsTotal = 0;
    int failures = 0;
    double durationMs = 0.0;
    QString summary;
    bool ok() const { return failures == 0; }

    OrderedJson toJson() const;
    static MonitorRunLog fromJson(const OrderedJson& j);
};

struct MonitorJob {
    QString id = newId();
    QString name = QStringLiteral("API Health Monitor");
    QString collectionId;
    QString collectionName;
    QString environmentId;
    int intervalSeconds = 300; // default 5 min
    bool enabled = true;
    double lastRunAt = 0.0;
    bool lastOk = true;
    QList<MonitorRunLog> history;

    OrderedJson toJson() const;
    static MonitorJob fromJson(const OrderedJson& j);
};

class MonitorScheduler : public QObject {
    Q_OBJECT
public:
    using CollectionsProvider = std::function<QList<Collection>()>;
    using EnvProvider = std::function<QMap<QString, QString>(const QString& envId)>;
    using GlobalsProvider = std::function<QMap<QString, QString>()>;

    explicit MonitorScheduler(RequestEngine* engine, QObject* parent = nullptr);
    ~MonitorScheduler() override;

    void setProviders(CollectionsProvider cols, EnvProvider envs, GlobalsProvider globs);
    void setDataDir(const QString& dir) { m_dataDir = dir; }

    QList<MonitorJob> jobs() const { return m_jobs; }
    void setJobs(const QList<MonitorJob>& jobs);
    void upsertJob(const MonitorJob& job);
    void removeJob(const QString& jobId);
    void setJobEnabled(const QString& jobId, bool enabled);

    void load();
    bool save() const;
    QString monitorsFilePath() const;

    void start();
    void stop();
    bool runNow(const QString& jobId);
    bool isJobRunning(const QString& jobId) const { return m_running.contains(jobId); }

signals:
    void jobsChanged();
    void jobStarted(const QString& jobId, const QString& name);
    void jobFinished(const QString& jobId, const QString& name, const core::MonitorRunLog& log);

private:
    void onTick();
    void finishJob(const QString& jobId, const MonitorRunLog& log);

    RequestEngine* m_engine = nullptr;
    QString m_dataDir;
    QList<MonitorJob> m_jobs;
    QMap<QString, CollectionRunner*> m_running;
    QTimer* m_timer = nullptr;

    CollectionsProvider m_colsProvider;
    EnvProvider m_envProvider;
    GlobalsProvider m_globProvider;
};

} // namespace core
