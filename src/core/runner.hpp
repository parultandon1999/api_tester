#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>

namespace core {

struct RunResult {
    QString name;
    QString method;
    QString url;
    int statusCode = 0;
    double elapsedMs = 0.0;
    qint64 sizeBytes = 0;
    QString error;
    QList<QPair<QString, bool>> tests;
    QMap<QString, QString> details;
    QStringList logs;
    bool skipped = false;

    // Wire snapshot for interactive Runner inspection
    QMap<QString, QString> reqHeaders;
    QString reqBody;
    QMap<QString, QString> respHeaders;
    QString respBody;

    int passed() const;
    int total() const { return tests.size(); }
    bool ok() const;
};

struct RunSummary {
    QList<RunResult> results;
    double started = 0.0;
    double finished = 0.0;
    int iterations = 1;

    double durationMs() const { return (finished - started) * 1000.0; }
    int requestsRun() const;
    int testsPassed() const;
    int testsTotal() const;
    int failureCount() const;

    QString asText() const;
    OrderedJson asJson(const QString& collectionName) const;
    QString asJUnitXml(const QString& suiteName) const;
    QString asHtml(const QString& collectionName) const;
};

RequestData itemToRequestData(const RequestItem& item, const VariableResolver& resolver, const OrderedJson& defaults = OrderedJson::object());
QList<QMap<QString, QString>> loadDataFile(const QString& path, QString* errorOut = nullptr);

class CollectionRunner : public QThread {
    Q_OBJECT
public:
    CollectionRunner(
        RequestEngine* engine,
        const QList<RequestItem>& items,
        const QMap<QString, QString>& environment,
        const QMap<QString, QString>& collectionVars,
        const QMap<QString, QString>& globals,
        const OrderedJson& defaults,
        int delayMs = 0,
        int iterations = 1,
        bool stopOnFailure = false,
        double scriptTimeout = 5.0,
        QObject* parent = nullptr);

    void setDataRows(const QList<QMap<QString, QString>>& rows) { m_dataRows = rows; }
    void stop() { m_abort.store(true); }

signals:
    void requestStarted(int index, const QString& name);
    void requestFinished(int index, const core::RunResult& result);
    void runFinished(const core::RunSummary& summary);
    void envUpdated(const QMap<QString, QString>& env);
    void globalsUpdated(const QMap<QString, QString>& globals);

protected:
    void run() override;

private:
    RunResult runOne(const RequestItem& item, const QMap<QString, QString>& iterData, int iteration, int iterationCount);

    RequestEngine* m_engine;
    QList<RequestItem> m_items;
    QMap<QString, QString> m_environment;
    QMap<QString, QString> m_collectionVars;
    QMap<QString, QString> m_globals;
    QList<QMap<QString, QString>> m_dataRows;
    OrderedJson m_defaults;
    int m_delayMs;
    int m_iterations;
    bool m_stopOnFailure;
    double m_scriptTimeout;
    std::atomic_bool m_abort{false};
};

} // namespace core

Q_DECLARE_METATYPE(core::RunResult)
Q_DECLARE_METATYPE(core::RunSummary)
