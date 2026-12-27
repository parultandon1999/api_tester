#include "core/load_tester.hpp"

#include <QElapsedTimer>
#include <QMetaObject>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace core {

double computePercentile(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) return 0.0;
    if (sorted.size() == 1) return sorted.front();
    const double clamped = std::clamp(p, 0.0, 100.0) / 100.0;
    const double idx = clamped * static_cast<double>(sorted.size() - 1);
    const size_t lo = static_cast<size_t>(std::floor(idx));
    const size_t hi = std::min(sorted.size() - 1, lo + 1);
    const double frac = idx - static_cast<double>(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

QString LoadTestSnapshot::asCsv() const {
    QString out = QStringLiteral("second,requests,errors,avg_ms,p95_ms\n");
    for (const auto& b : timeline) {
        out += QStringLiteral("%1,%2,%3,%4,%5\n")
            .arg(b.secondIndex).arg(b.count).arg(b.errors)
            .arg(b.avgMs, 0, 'f', 2).arg(b.p95Ms, 0, 'f', 2);
    }
    return out;
}

OrderedJson LoadTestSnapshot::asJson(const QString& targetLabel) const {
    OrderedJson statuses = OrderedJson::object();
    for (auto it = statusCounts.constBegin(); it != statusCounts.constEnd(); ++it) {
        statuses[std::to_string(it.key())] = it.value();
    }
    OrderedJson buckets = OrderedJson::array();
    for (const auto& b : timeline) {
        buckets.push_back({
            {"second", b.secondIndex},
            {"requests", b.count},
            {"errors", b.errors},
            {"avg_ms", b.avgMs},
            {"p95_ms", b.p95Ms},
        });
    }
    return OrderedJson{
        {"target", targetLabel.toStdString()},
        {"elapsed_sec", elapsedSec},
        {"total_requests", totalRequests},
        {"ok_count", okCount},
        {"error_count", errorCount},
        {"rps", rps},
        {"error_rate_pct", errorRatePct},
        {"bytes_total", totalBytes},
        {"latency_ms", {
            {"min", minMs},
            {"avg", avgMs},
            {"p50", p50Ms},
            {"p95", p95Ms},
            {"p99", p99Ms},
            {"max", maxMs},
        }},
        {"status_counts", statuses},
        {"timeline", buckets},
    };
}

LoadTester::LoadTester(QObject* parent) : QObject(parent) {
    qRegisterMetaType<core::LoadTestSnapshot>("core::LoadTestSnapshot");
}

LoadTester::~LoadTester() {
    stop();
}

void LoadTester::stop() {
    m_stop.store(true);
    if (m_coordThread.joinable()) m_coordThread.join();
    m_running.store(false);
}

LoadTestSnapshot LoadTester::snapshot() const {
    QMutexLocker lk(&m_mutex);
    return buildSnapshotLocked(m_running.load(), m_lastElapsed);
}

LoadTestSnapshot LoadTester::buildSnapshotLocked(bool runningFlag, double elapsedSec) const {
    LoadTestSnapshot snap;
    snap.running = runningFlag;
    snap.elapsedSec = elapsedSec;
    snap.activeVus = m_activeVus.load();
    snap.totalRequests = static_cast<int>(m_samples.size());
    if (m_samples.empty()) return snap;

    std::vector<double> lats;
    lats.reserve(m_samples.size());
    QMap<int, std::vector<double>> bucketLats;
    QMap<int, int> bucketErrs;
    double sum = 0.0;

    for (const auto& s : m_samples) {
        lats.push_back(s.ms);
        sum += s.ms;
        snap.totalBytes += s.bytes;
        if (s.ok) ++snap.okCount;
        else ++snap.errorCount;
        snap.statusCounts[s.status] += 1;
        bucketLats[s.sec].push_back(s.ms);
        if (!s.ok) bucketErrs[s.sec] += 1;
    }

    std::sort(lats.begin(), lats.end());
    snap.minMs = lats.front();
    snap.maxMs = lats.back();
    snap.avgMs = sum / static_cast<double>(lats.size());
    snap.p50Ms = computePercentile(lats, 50.0);
    snap.p95Ms = computePercentile(lats, 95.0);
    snap.p99Ms = computePercentile(lats, 99.0);
    snap.rps = elapsedSec > 0.05 ? (static_cast<double>(snap.totalRequests) / elapsedSec) : 0.0;
    snap.errorRatePct = 100.0 * static_cast<double>(snap.errorCount) / static_cast<double>(snap.totalRequests);

    for (auto it = bucketLats.begin(); it != bucketLats.end(); ++it) {
        auto& v = it.value();
        std::sort(v.begin(), v.end());
        const double bSum = std::accumulate(v.begin(), v.end(), 0.0);
        LoadTimeBucket b;
        b.secondIndex = it.key();
        b.count = static_cast<int>(v.size());
        b.errors = bucketErrs.value(it.key(), 0);
        b.avgMs = v.empty() ? 0.0 : (bSum / static_cast<double>(v.size()));
        b.p95Ms = computePercentile(v, 95.0);
        snap.timeline.append(b);
    }
    return snap;
}

bool LoadTester::start(const LoadTestConfig& rawCfg) {
    if (m_running.load()) return false;
    if (m_coordThread.joinable()) m_coordThread.join();

    LoadTestConfig cfg = rawCfg;
    cfg.virtualUsers = std::clamp(cfg.virtualUsers, 1, 200);
    cfg.durationSeconds = std::clamp(cfg.durationSeconds, 1, 3600);
    cfg.rampUpSeconds = std::clamp(cfg.rampUpSeconds, 0, cfg.durationSeconds);
    cfg.thinkTimeMs = std::clamp(cfg.thinkTimeMs, 0, 60000);
    cfg.maxRequests = std::max(0, cfg.maxRequests);

    {
        QMutexLocker lk(&m_mutex);
        m_samples.clear();
        m_lastElapsed = 0.0;
    }
    m_stop.store(false);
    m_activeVus.store(0);
    m_dispatched.store(0);
    m_running.store(true);

    m_coordThread = std::thread([this, cfg]() {
        QElapsedTimer wall;
        wall.start();
        const qint64 endMs = static_cast<qint64>(cfg.durationSeconds) * 1000LL;
        const int rampMs = cfg.rampUpSeconds * 1000;

        RequestEngine engine(nullptr, std::max(4, cfg.virtualUsers));
        std::vector<std::thread> workers;
        workers.reserve(static_cast<size_t>(cfg.virtualUsers));

        for (int vu = 0; vu < cfg.virtualUsers; ++vu) {
            const int startDelayMs = (rampMs > 0 && cfg.virtualUsers > 1)
                ? static_cast<int>((static_cast<qint64>(rampMs) * vu) / cfg.virtualUsers)
                : 0;
            workers.emplace_back([this, &engine, &wall, cfg, endMs, startDelayMs]() {
                // Ramp-up delay in responsive slices
                int waited = 0;
                while (waited < startDelayMs && !m_stop.load() && wall.elapsed() < endMs) {
                    const int step = std::min(50, startDelayMs - waited);
                    std::this_thread::sleep_for(std::chrono::milliseconds(step));
                    waited += step;
                }
                if (m_stop.load() || wall.elapsed() >= endMs) return;

                m_activeVus.fetch_add(1);
                while (!m_stop.load() && wall.elapsed() < endMs) {
                    if (cfg.maxRequests > 0) {
                        const int slot = m_dispatched.fetch_add(1);
                        if (slot >= cfg.maxRequests) break;
                    }
                    const ResponseData resp = engine.sendBlocking(cfg.request);
                    const int sec = static_cast<int>(wall.elapsed() / 1000LL);
                    Sample s;
                    s.sec = sec;
                    s.ms = resp.elapsedMs;
                    s.status = resp.error.isEmpty() ? resp.statusCode : 0;
                    s.bytes = resp.sizeBytes;
                    s.ok = resp.error.isEmpty() && resp.statusCode >= 200 && resp.statusCode < 400;
                    {
                        QMutexLocker lk(&m_mutex);
                        m_samples.push_back(s);
                        m_lastElapsed = static_cast<double>(wall.elapsed()) / 1000.0;
                    }
                    if (cfg.thinkTimeMs > 0 && !m_stop.load() && wall.elapsed() < endMs) {
                        int tw = 0;
                        while (tw < cfg.thinkTimeMs && !m_stop.load() && wall.elapsed() < endMs) {
                            const int step = std::min(50, cfg.thinkTimeMs - tw);
                            std::this_thread::sleep_for(std::chrono::milliseconds(step));
                            tw += step;
                        }
                    }
                }
                m_activeVus.fetch_sub(1);
            });
        }

        // Emit progress snapshots every 250ms until duration elapses or stopped
        while (!m_stop.load() && wall.elapsed() < endMs) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            const double el = static_cast<double>(wall.elapsed()) / 1000.0;
            LoadTestSnapshot snap;
            {
                QMutexLocker lk(&m_mutex);
                m_lastElapsed = el;
                snap = buildSnapshotLocked(true, el);
            }
            QMetaObject::invokeMethod(this, [this, snap]() { emit progress(snap); }, Qt::QueuedConnection);
            if (cfg.maxRequests > 0 && m_dispatched.load() >= cfg.maxRequests && m_activeVus.load() == 0) break;
        }

        m_stop.store(true);
        for (auto& t : workers) {
            if (t.joinable()) t.join();
        }
        const double finalEl = static_cast<double>(wall.elapsed()) / 1000.0;
        m_running.store(false);
        LoadTestSnapshot finalSnap;
        {
            QMutexLocker lk(&m_mutex);
            m_lastElapsed = finalEl;
            finalSnap = buildSnapshotLocked(false, finalEl);
        }
        QMetaObject::invokeMethod(this, [this, finalSnap]() { emit finished(finalSnap); }, Qt::QueuedConnection);
    });

    return true;
}

} // namespace core
