#pragma once

#include "ui/editor.hpp"
#include "ui/key_value_table.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTextEdit>
#include <QTimer>
#include <QWebSocket>
#include <QWidget>

namespace ui {

class WebSocketTab : public QWidget {
    Q_OBJECT
public:
    explicit WebSocketTab(QWidget* parent = nullptr, bool dark = true);
    ~WebSocketTab() override;

    void setDark(bool dark);
    void shutdown();

signals:
    void titleChanged(ui::WebSocketTab* tab, const QString& title);

private:
    void toggleConnection();
    void connectSocket();
    void disconnectSocket();
    void sendMessage();
    void formatOutgoing();
    void appendLog(const QString& direction, const QString& text);
    void showMessage(int row);
    void updateStats();
    void setStatus(const QString& text, const QString& colorKey);
    void maybeReconnect();
    void clearLog();
    void saveLog();
    void loadTemplates();
    void saveTemplates() const;
    void refreshTemplateCombo();
    void saveCurrentTemplate();
    void deleteSelectedTemplate();
    void updateLatencyBadge(quint64 ms);

    struct Entry { QString direction; double timestamp; QString text; };

    bool m_dark = true;
    QWebSocket* m_ws = nullptr;
    QTimer* m_pingTimer = nullptr;
    QTimer* m_reconnectTimer = nullptr;
    QElapsedTimer m_pingClock;
    bool m_connected = false;
    bool m_manualClose = false;
    double m_connectedAt = 0.0;
    int m_sent = 0;
    int m_received = 0;
    int m_retries = 0;
    QList<Entry> m_log;

    QLineEdit* m_txtUrl = nullptr;
    QComboBox* m_cmbProtocol = nullptr;
    QLineEdit* m_txtEventName = nullptr;
    QLineEdit* m_txtSubproto = nullptr;
    QLineEdit* m_txtOnConnect = nullptr;
    QPushButton* m_btnConnect = nullptr;
    QPushButton* m_btnSend = nullptr;
    QSpinBox* m_spnPing = nullptr;
    QCheckBox* m_chkReconnect = nullptr;
    QCheckBox* m_chkPretty = nullptr;
    QCheckBox* m_chkScroll = nullptr;
    QLabel* m_lblStatus = nullptr;
    QLabel* m_lblLatency = nullptr;
    QLabel* m_lblStats = nullptr;
    KeyValueTable* m_tblHeaders = nullptr;
    QListWidget* m_listMessages = nullptr;
    QTextEdit* m_txtDetail = nullptr;
    QComboBox* m_cmbFormat = nullptr;
    QComboBox* m_cmbTemplates = nullptr;
    QMap<QString, QString> m_templates;
    CodeEditor* m_edSend = nullptr;
};

} // namespace ui
