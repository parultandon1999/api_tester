#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"
#include "ui/editor.hpp"
#include "ui/sandboxed_preview.hpp"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QTreeWidget>
#include <QWidget>

#include <optional>

namespace ui {

class JsonTree : public QWidget {
    Q_OBJECT
public:
    explicit JsonTree(QWidget* parent = nullptr, bool dark = true);
    void setDark(bool dark);
    void load(const core::OrderedJson& data);
    void clear();

signals:
    void setVarRequested(const QString& varName, const QString& value, const QString& jsonPath, bool isGlobal);

private:
    void addNode(QTreeWidgetItem* parent, const QString& key, const core::OrderedJson& value, const QString& path);
    void applyFilter(const QString& text);
    void evaluateJsonPath();
    void showContextMenu(const QPoint& pos);

    bool m_dark = true;
    core::OrderedJson m_data = nullptr;
    bool m_hasData = false;
    QLineEdit* m_txtFilter = nullptr;
    QLineEdit* m_txtPath = nullptr;
    QLabel* m_lblPathResult = nullptr;
    QTreeWidget* m_tree = nullptr;
};

class SearchableTable : public QWidget {
    Q_OBJECT
public:
    SearchableTable(const QString& col1, const QString& col2, QWidget* parent = nullptr);
    void setRows(const QList<QPair<QString, QString>>& rows);
    void clear();

private:
    void filter(const QString& text);
    void showMenu(const QPoint& pos);
    void copyAll();

    QLineEdit* m_txtFilter = nullptr;
    QTableWidget* m_table = nullptr;
};

class ResponseViewer : public QWidget {
    Q_OBJECT
public:
    explicit ResponseViewer(QWidget* parent = nullptr, bool dark = true);

    void setDark(bool dark);
    void showPlaceholder();
    void clear();
    void setSending(qint64 bytesReceived = 0);
    void appendStreamChunk(const QString& chunk);
    void showResponse(const core::ResponseData& resp);
    void appendScriptLog(const QString& title, const QStringList& lines);
    void saveToFile();
    void openDiffDialog();
    void setSnapshotKey(const QString& key);

    bool hasResponse() const { return m_hasResponse; }

signals:
    void setVarRequested(const QString& varName, const QString& value, const QString& jsonPath, bool isGlobal);
    void snapshotsChanged();

private:
    void paintStatus(const core::ResponseData& resp);
    void renderPreview(const core::ResponseData& resp);
    void renderTests(const core::ResponseData& resp);
    void renderTiming(const core::ResponseData& resp);
    void renderLogs(const core::ResponseData& resp);
    void searchChanged(const QString& text);
    void jumpMatch(int step);
    void goToMatch(int index);
    void toggleWrap(bool on);
    void copyText(const QString& text);
    void pinCurrentSnapshot();
    void showSnapshotsMenu();
    void flushSseBuffer(bool flushPartial = false);
    void addSseEventCard(const QString& eventName, const QString& eventId, const QString& data);
    void clearStream();
    QPlainTextEdit* activeEditor() const;

    bool m_dark = true;
    bool m_hasResponse = false;
    core::ResponseData m_response;
    bool m_hasPrevResponse = false;
    QString m_prevPretty;
    QString m_prevLabel;
    QString m_pretty;
    QString m_snapshotKey;

    QList<int> m_matches;
    int m_matchIndex = 0;

    QLabel* m_lblStatus = nullptr;
    QLabel* m_lblTime = nullptr;
    QLabel* m_lblSize = nullptr;
    QLabel* m_lblVersion = nullptr;
    QLabel* m_lblFormat = nullptr;
    QLabel* m_lblTests = nullptr;
    QPushButton* m_btnPin = nullptr;
    QPushButton* m_btnSnapshots = nullptr;
    QToolButton* m_btnCopy = nullptr;
    QPushButton* m_btnSave = nullptr;
    QPushButton* m_btnDiff = nullptr;

    QLineEdit* m_txtSearch = nullptr;
    QLabel* m_lblMatches = nullptr;
    QCheckBox* m_chkRegex = nullptr;
    QCheckBox* m_chkWrap = nullptr;

    QStackedWidget* m_viewStack = nullptr;
    QTabWidget* m_tabs = nullptr;
    EditorPane* m_prettyEd = nullptr;
    JsonTree* m_tree = nullptr;
    QPlainTextEdit* m_raw = nullptr;
    QString m_sseBuffer;
    int m_sseEventCount = 0;
    QStackedWidget* m_streamStack = nullptr;
    QListWidget* m_sseCards = nullptr;
    QPlainTextEdit* m_stream = nullptr;
    QLabel* m_lblStreamCount = nullptr;
    SandboxedPreview* m_preview = nullptr;
    SandboxedPreview* m_visualizer = nullptr;
    int m_visTabIdx = -1;
    QPlainTextEdit* m_schemaEd = nullptr;
    QLabel* m_lblSchemaResult = nullptr;
    QListWidget* m_schemaErrors = nullptr;
    SearchableTable* m_headersTable = nullptr;
    SearchableTable* m_cookiesTable = nullptr;
    QListWidget* m_testsList = nullptr;
    QLabel* m_lblTiming = nullptr;
    QPlainTextEdit* m_logs = nullptr;
};

} // namespace ui
