#include "ui/toggle_switch.hpp"
#include "ui/theme.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QShowEvent>

namespace ui {

namespace {
constexpr int kTrackW = 42;
constexpr int kTrackH = 22;
constexpr int kPadX = 2;
constexpr int kSpacing = 10;
}

ToggleSwitch::ToggleSwitch(const QString& text, QWidget* parent)
    : QCheckBox(text, parent) {
    setCursor(Qt::PointingHandCursor);
    m_thumbPos = isChecked() ? 1.0 : 0.0;
    m_anim = new QPropertyAnimation(this, "thumbPos", this);
    m_anim->setDuration(140);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(this, &QCheckBox::toggled, this, &ToggleSwitch::animateTo);
}

void ToggleSwitch::setThumbPos(double pos) {
    m_thumbPos = pos;
    update();
}

void ToggleSwitch::animateTo(bool checked) {
    if (!m_anim) {
        m_thumbPos = checked ? 1.0 : 0.0;
        update();
        return;
    }
    m_anim->stop();
    m_anim->setStartValue(m_thumbPos);
    m_anim->setEndValue(checked ? 1.0 : 0.0);
    m_anim->start();
}

void ToggleSwitch::nextCheckState() {
    QCheckBox::nextCheckState();
}

void ToggleSwitch::showEvent(QShowEvent* event) {
    if (m_anim) m_anim->stop();
    m_thumbPos = isChecked() ? 1.0 : 0.0;
    QCheckBox::showEvent(event);
}

void ToggleSwitch::enterEvent(QEnterEvent* event) {
    m_hovered = true;
    update();
    QCheckBox::enterEvent(event);
}

void ToggleSwitch::leaveEvent(QEvent* event) {
    m_hovered = false;
    update();
    QCheckBox::leaveEvent(event);
}

bool ToggleSwitch::hitButton(const QPoint& pos) const {
    return rect().contains(pos);
}

QSize ToggleSwitch::sizeHint() const {
    const int labelW = text().isEmpty() ? 0 : (kSpacing + fontMetrics().horizontalAdvance(text()) + 4);
    const int h = qMax(kTrackH + 6, fontMetrics().height() + 6);
    return QSize(kTrackW + kPadX * 2 + labelW, h);
}

void ToggleSwitch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool dark = theme::isDark();
    const auto c = theme::colors(dark ? 1 : 0);
    const bool on = isChecked();
    const bool en = isEnabled();

    const double ty = (height() - kTrackH) / 2.0;
    const QRectF track(kPadX + 0.5, ty + 0.5, kTrackW - 1.0, kTrackH - 1.0);
    const double rad = track.height() / 2.0;

    QColor trackFill;
    QColor trackBorder;
    QColor thumbCol;

    if (on) {
        trackFill = en ? QColor(m_hovered ? c["accent_hover"] : c["accent"]) : QColor(c["border"]);
        trackBorder = trackFill;
        thumbCol = en ? QColor(c["accent_text"]) : QColor(c["text_dim"]);
    } else {
        trackFill = en ? QColor(m_hovered ? c["surface_raised"] : c["surface_alt"]) : QColor(c["bg"]);
        trackBorder = QColor(en ? (m_hovered ? c["text_dim"] : c["border"]) : c["border_soft"]);
        thumbCol = QColor(en ? (m_hovered ? c["text"] : c["text_dim"]) : c["border"]);
    }

    p.setPen(QPen(trackBorder, 1.2));
    p.setBrush(trackFill);
    p.drawRoundedRect(track, rad, rad);

    // Crisp centered thumb with subtle hover scale (zero edge clipping at any DPI)
    const double thumbD = m_hovered && en ? 14.0 : 12.5;
    const double minCx = track.left() + rad;
    const double maxCx = track.right() - rad;
    const double pos = qBound(0.0, m_thumbPos, 1.0);
    const double cx = minCx + (maxCx - minCx) * pos;
    const double cy = track.center().y();

    p.setPen(Qt::NoPen);
    p.setBrush(thumbCol);
    p.drawEllipse(QPointF(cx, cy), thumbD / 2.0, thumbD / 2.0);

    if (!text().isEmpty()) {
        p.setPen(QColor(en ? c["text"] : c["text_dim"]));
        p.setFont(font());
        const int tx = kPadX * 2 + kTrackW + kSpacing;
        p.drawText(QRect(tx, 0, width() - tx, height()),
                   Qt::AlignVCenter | Qt::AlignLeft, text());
    }
}

} // namespace ui
