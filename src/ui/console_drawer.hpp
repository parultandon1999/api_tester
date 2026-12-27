#pragma once

#include "core/request_engine.hpp"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QWidget>

namespace ui {

struct ConsoleEntry {
    QString kind;        // "http" | "error" | "log" | "warn"
    QString timestamp;
    QString method;
    QString summary;     // URL or log line
    int statusCode = 0;
    double elapsedMs = 0.0;
    qint64 sizeBytes = 0;
    QString detail;      // full wire log (request headers, body, response headers, script output)
};

class ConsoleDrawer : public QWidget {
    Q_OBJECT
public:
    explicit ConsoleDrawer(QWidget* parent = nullptr, bool dark = true);

    void setDark(bool dark);
    void logResponse(const core::RequestData& req, const core::ResponseData& resp);
    void logMessage(const QString& level, const QString& text);
    void clear();

    int entryCount() const { return m_entries.size(); }
    int errorCount() const { return m_errorCount; }

signals:
    void countsChanged(int total, int errors);
    void closeRequested();

private:
    void rebuildList();
    void showDetail(int row);

    bool m_dark = true;
    int m_errorCount = 0;
    QList<ConsoleEntry> m_entries;

    QComboBox* m_cmbFilter = nullptr;
    QLineEdit* m_txtFilter = nullptr;
    QLabel* m_lblCount = nullptr;
    QListWidget* m_list = nullptr;
    QPlainTextEdit* m_detail = nullptr;
};

} // namespace ui
