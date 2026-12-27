#pragma once

#include <QTimer>
#include <QWidget>

namespace ui {

// Minimalistic full-window startup loading spinner that fades out cleanly once ready.
class LoadingOverlay : public QWidget {
    Q_OBJECT
public:
    explicit LoadingOverlay(QWidget* parent, bool dark = true, const QString& caption = {});

    void finish(int delayMs = 360);

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    bool m_dark = true;
    QString m_caption;
    double m_angle = 0.0;
    bool m_finishing = false;
    QTimer* m_spinTimer = nullptr;
};

} // namespace ui
