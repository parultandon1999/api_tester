#pragma once

#include "core/request_engine.hpp"

#include <QList>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QString>

#include <atomic>
#include <thread>
#include <vector>

namespace core {

struct LoadTestConfig {
    RequestData request;
    int virtualUsers = 5;
    int durationSeconds = 10;
    int rampUpSeconds = 0;
    int thinkTimeMs = 0;
    int maxRequests = 0; // 0 = unlimited (bound by durationSeconds)
};

struct LoadTimeBucket {
    int secondIndex = 0;
    int count = 0;
    int errors = 0;
    double avgMs = 0.0;
    double p95Ms = 0.0;
};

struct LoadTestSnapshot {
    bool running = false;
    double elapsedSec = 0.0;
    int activeVus = 0;
    int totalRequests = 0;
    int okCount = 0;
    int errorCount = 0;
    double rps = 0.0;
    double errorRatePct = 0.0;
    double minMs = 0.0;
    double avgMs = 0.0;
    double p50Ms = 0.0;
    double p95Ms = 0.0;
    double p99Ms = 0.0;
    double maxMs = 0.0;
    qint64 totalBytes = 0;
    QMap<int, int> statusCounts; // 0 = network/timeout error
    QList<LoadTimeBucket> timeline;

    QString asCsv() const;
    OrderedJson asJson(const QString& targetLabel = {}) const;
};

// Computes percentile p in [0, 100] from a sorted ascending list of durations.
double computePercentile(const std::vector<double>& sorted, double p);

class LoadTester : public QObject {
    Q_OBJECT
public:
    explicit LoadTester(QObject* parent = nullptr);
    ~LoadTester() override;

    bool start(const LoadTestConfig& config);
    void stop();
    bool isRunning() const { return m_running.load(); }
    LoadTestSnapshot snapshot() const;

signals:
    void progress(const core::LoadTestSnapshot& snap);
    void finished(const core::LoadTestSnapshot& snap);

private:
    struct Sample {
        int sec = 0;
        double ms = 0.0;
        int status = 0;
        qint64 bytes = 0;
        bool ok = false;
    };

    LoadTestSnapshot buildSnapshotLocked(bool runningFlag, double elapsedSec) const;

    std::atomic_bool m_running{false};
    std::atomic_bool m_stop{false};
    std::atomic<int> m_activeVus{0};
    std::atomic<int> m_dispatched{0};

    mutable QMutex m_mutex;
    std::vector<Sample> m_samples;
    double m_lastElapsed = 0.0;

    std::thread m_coordThread;
};

} // namespace core
