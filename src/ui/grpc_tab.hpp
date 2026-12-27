#pragma once

#include "core/grpc_client.hpp"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace ui {

class GrpcTab : public QWidget {
    Q_OBJECT
public:
    explicit GrpcTab(QWidget* parent = nullptr, bool dark = true);

    void setDark(bool dark);

signals:
    void titleChanged(QWidget* self, const QString& title);

private:
    void loadProtoFile();
    void parseProto();
    void onRpcChanged(int idx);
    void reflectServices();
    void invokeRpc();

    bool m_dark = true;
    core::ProtoSchema m_schema;

    QLineEdit* m_txtUrl = nullptr;
    QCheckBox* m_chkVerifySsl = nullptr;
    QComboBox* m_cmbRpc = nullptr;
    QPushButton* m_btnInvoke = nullptr;
    QLabel* m_lblStatus = nullptr;

    QPlainTextEdit* m_txtProto = nullptr;
    QPlainTextEdit* m_txtReqJson = nullptr;
    QTableWidget* m_tblMeta = nullptr;
    QPlainTextEdit* m_txtRespJson = nullptr;
    QLabel* m_lblRespMeta = nullptr;
};

} // namespace ui
