#pragma once

#include <QCheckBox>
#include <QPropertyAnimation>

namespace ui {

// Windows 11 / WinUI 3 animated ToggleSwitch that drops straight in anywhere a QCheckBox is expected.
class ToggleSwitch : public QCheckBox {
    Q_OBJECT
    Q_PROPERTY(double thumbPos READ thumbPos WRITE setThumbPos)
public:
    explicit ToggleSwitch(const QString& text = {}, QWidget* parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

    double thumbPos() const { return m_thumbPos; }
    void setThumbPos(double pos);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool hitButton(const QPoint& pos) const override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void nextCheckState() override;

private:
    void animateTo(bool checked);

    double m_thumbPos = 0.0;
    bool m_hovered = false;
    QPropertyAnimation* m_anim = nullptr;
};

} // namespace ui
