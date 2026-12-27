#pragma once

#include "core/mqtt_client.hpp"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

namespace ui {

class MqttTab : public QWidget {
    Q_OBJECT
public:
    explicit MqttTab(QWidget* parent = nullptr, bool dark = true);
    ~MqttTab() override;

    void setDark(bool dark);
    void shutdown();

signals:
    void titleChanged(QWidget* self, const QString& title);

private:
    void toggleConnect();
    void doSubscribe();
    void doPublish();
    void appendMessage(const core::MqttMessage& msg);
    void appendLog(const QString& line);

    bool m_dark = true;
    core::MqttClient m_client;

    QLineEdit* m_txtHost = nullptr;
    QSpinBox* m_spinPort = nullptr;
    QComboBox* m_cmbProto = nullptr;
    QCheckBox* m_chkTls = nullptr;
    QLineEdit* m_txtClientId = nullptr;
    QLineEdit* m_txtUser = nullptr;
    QLineEdit* m_txtPass = nullptr;
    QPushButton* m_btnConnect = nullptr;
    QLabel* m_lblState = nullptr;

    QLineEdit* m_txtSubTopic = nullptr;
    QComboBox* m_cmbSubQos = nullptr;
    QListWidget* m_lstSubs = nullptr;

    QLineEdit* m_txtPubTopic = nullptr;
    QComboBox* m_cmbPubQos = nullptr;
    QCheckBox* m_chkRetain = nullptr;
    QPlainTextEdit* m_txtPayload = nullptr;

    QLineEdit* m_txtFilter = nullptr;
    QListWidget* m_lstLog = nullptr;
};

} // namespace ui
