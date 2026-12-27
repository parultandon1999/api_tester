#pragma once

#include <QDialog>
#include <QString>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace ui {

class JwtDialog : public QDialog {
    Q_OBJECT
public:
    explicit JwtDialog(const QString& initialToken = {}, QWidget* parent = nullptr, bool dark = true);

    QString resultToken() const { return m_resultToken; }

signals:
    void applyTokenRequested(const QString& token);

private:
    void decodeAndInspect();
    void signToken();
    void verifyToken();
    void applyTone(QLabel* lbl, const QString& tone);

    bool m_dark = true;
    QString m_resultToken;

    QPlainTextEdit* m_txtToken = nullptr;
    QLabel* m_lblDecodeStatus = nullptr;
    QLabel* m_lblClaims = nullptr;
    QPlainTextEdit* m_txtHeader = nullptr;
    QPlainTextEdit* m_txtPayload = nullptr;
    QComboBox* m_cmbAlg = nullptr;
    QLineEdit* m_txtSecret = nullptr;
    QLabel* m_lblVerifyStatus = nullptr;
    QPushButton* m_btnApply = nullptr;
};

} // namespace ui
