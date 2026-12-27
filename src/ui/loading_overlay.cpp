#include "ui/loading_overlay.hpp"
#include "ui/theme.hpp"

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QPainter>
#include <QPen>
#include <QPropertyAnimation>

namespace ui {

LoadingOverlay::LoadingOverlay(QWidget* parent, bool dark, const QString& caption)
    : QWidget(parent), m_dark(dark), m_caption(caption) {
    setObjectName(QStringLiteral("loadingOverlay"));
    setAttribute(Qt::WA_NoSystemBackground, false);
    if (parent) {
        setGeometry(parent->rect());
        parent->installEventFilter(this);
    }
    m_spinTimer = new QTimer(this);
    m_spinTimer->setInterval(16); // smooth ~60 FPS
    connect(m_spinTimer, &QTimer::timeout, this, [this]() {
        m_angle = std::fmod(m_angle + 6.5, 360.0);
        update();
    });
    m_spinTimer->start();
    show();
    raise();
}

bool LoadingOverlay::eventFilter(QObject* obj, QEvent* event) {
    if (obj == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
        raise();
    }
    return QWidget::eventFilter(obj, event);
}

void LoadingOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const auto c = theme::colors(m_dark ? 1 : 0);
    QColor bg(c["surface"]);
    bg.setAlpha(242);
    p.fillRect(rect(), bg);

    // Minimalistic centered thin arc spinner (zero clutter, zero box)
    constexpr double kSize = 36.0;
    const QPointF center(width() / 2.0, height() / 2.0 - (m_caption.isEmpty() ? 0.0 : 12.0));
    const QRectF ring(center.x() - kSize / 2.0, center.y() - kSize / 2.0, kSize, kSize);

    // Subtle background ring
    const QColor trackCol(c["border_soft"]);
    QPen trackPen(trackCol, 2.6, Qt::SolidLine, Qt::RoundCap);
    p.setPen(trackPen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(ring);

    // Crisp rotating accent arc
    const QColor arcCol(c["accent"]);
    QPen arcPen(arcCol, 2.6, Qt::SolidLine, Qt::RoundCap);
    p.setPen(arcPen);
    p.drawArc(ring, static_cast<int>(-m_angle * 16), -96 * 16);

    if (!m_caption.isEmpty()) {
        p.setPen(QColor(c["text_dim"]));
        QFont f = font();
        f.setPointSize(9);
        p.setFont(f);
        p.drawText(QRectF(0, ring.bottom() + 14.0, width(), 22.0), Qt::AlignCenter, m_caption);
    }
}

void LoadingOverlay::finish(int delayMs) {
    if (m_finishing) return;
    m_finishing = true;
    QTimer::singleShot(delayMs, this, [this]() {
        auto* eff = new QGraphicsOpacityEffect(this);
        eff->setOpacity(1.0);
        setGraphicsEffect(eff);
        auto* anim = new QPropertyAnimation(eff, "opacity", this);
        anim->setDuration(220);
        anim->setStartValue(1.0);
        anim->setEndValue(0.0);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(anim, &QPropertyAnimation::finished, this, [this]() {
            if (m_spinTimer) m_spinTimer->stop();
            hide();
            deleteLater();
        });
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    });
}

} // namespace ui
