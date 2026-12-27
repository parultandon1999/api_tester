#include "ui/toast.hpp"
#include "ui/theme.hpp"

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QPropertyAnimation>
#include <QTimer>

#include <QHash>
#include <QList>

namespace ui {

namespace {

class ToastCard final : public QWidget {
public:
    ToastCard(QWidget* parentWindow, const QString& message, ToastKind kind, int durationMs,
              std::function<void(ToastCard*)> onDone)
        : QWidget(parentWindow), m_onDone(std::move(onDone)) {
        setAttribute(Qt::WA_StyledBackground, true);
        setAttribute(Qt::WA_DeleteOnClose, true);
        setCursor(Qt::PointingHandCursor);

        const bool dark = theme::isDark();
        const auto c = theme::colors(dark ? 1 : 0);
        QString icon = QStringLiteral("ℹ");
        QString accent = c["accent"];
        switch (kind) {
        case ToastKind::Success:
            icon = QStringLiteral("✓");
            accent = c["ok"];
            break;
        case ToastKind::Warning:
            icon = QStringLiteral("⚠");
            accent = c["warn"];
            break;
        case ToastKind::Error:
            icon = QStringLiteral("✕");
            accent = c["error"];
            break;
        case ToastKind::Info:
            break;
        }

        setStyleSheet(QStringLiteral(
            "QWidget { background: %1; border: 1px solid %2; "
            "border-left: 3px solid %3; border-radius: 7px; }"
            "QLabel { background: transparent; border: none; color: %4; font-size: 12px; }")
            .arg(c["surface_raised"], c["border"], accent, c["text"]));

        auto* lay = new QHBoxLayout(this);
        lay->setContentsMargins(12, 8, 14, 8);
        lay->setSpacing(8);

        auto* lblIcon = new QLabel(icon, this);
        lblIcon->setStyleSheet(QStringLiteral("color: %1; font-weight: bold; font-size: 13px;").arg(accent));
        lay->addWidget(lblIcon, 0, Qt::AlignTop);

        auto* lblMsg = new QLabel(message, this);
        lblMsg->setWordWrap(true);
        lblMsg->setMaximumWidth(360);
        lay->addWidget(lblMsg, 1);

        adjustSize();

        m_effect = new QGraphicsOpacityEffect(this);
        m_effect->setOpacity(0.0);
        setGraphicsEffect(m_effect);

        auto* fadeIn = new QPropertyAnimation(m_effect, "opacity", this);
        fadeIn->setDuration(150);
        fadeIn->setStartValue(0.0);
        fadeIn->setEndValue(1.0);
        fadeIn->start(QAbstractAnimation::DeleteWhenStopped);

        m_timer = new QTimer(this);
        m_timer->setSingleShot(true);
        connect(m_timer, &QTimer::timeout, this, &ToastCard::dismiss);
        m_timer->start(qMax(800, durationMs));
    }

    void dismiss() {
        if (m_closing) return;
        m_closing = true;
        if (m_timer) m_timer->stop();
        auto* fadeOut = new QPropertyAnimation(m_effect, "opacity", this);
        fadeOut->setDuration(180);
        fadeOut->setStartValue(m_effect->opacity());
        fadeOut->setEndValue(0.0);
        connect(fadeOut, &QPropertyAnimation::finished, this, [this]() {
            if (m_onDone) m_onDone(this);
            close();
        });
        fadeOut->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    void mousePressEvent(QMouseEvent*) override { dismiss(); }

private:
    QGraphicsOpacityEffect* m_effect = nullptr;
    QTimer* m_timer = nullptr;
    bool m_closing = false;
    std::function<void(ToastCard*)> m_onDone;
};

QHash<QWidget*, QList<QPointer<ToastCard>>>& stacks() {
    static QHash<QWidget*, QList<QPointer<ToastCard>>> s;
    return s;
}

void reposition(QWidget* host) {
    if (!host) return;
    auto& list = stacks()[host];
    list.erase(std::remove_if(list.begin(), list.end(),
                              [](const QPointer<ToastCard>& p) { return p.isNull(); }),
               list.end());
    int y = host->height() - 36;
    const int marginRight = 18;
    for (int i = list.size() - 1; i >= 0; --i) {
        ToastCard* card = list[i];
        card->adjustSize();
        y -= card->height();
        const int x = qMax(12, host->width() - card->width() - marginRight);
        card->move(x, qMax(12, y));
        card->raise();
        y -= 8;
    }
}

class HostWatcher final : public QObject {
public:
    explicit HostWatcher(QWidget* host) : QObject(host), m_host(host) {
        host->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::Resize) reposition(m_host);
        return false;
    }
private:
    QWidget* m_host = nullptr;
};

void ensureWatcher(QWidget* host) {
    if (!host->findChild<QObject*>(QStringLiteral("__toastHostWatcher"), Qt::FindDirectChildrenOnly)) {
        auto* w = new HostWatcher(host);
        w->setObjectName(QStringLiteral("__toastHostWatcher"));
    }
}

} // namespace

void Toast::show(QWidget* anchor, const QString& message, ToastKind kind, int durationMs) {
    if (!anchor) return;
    QWidget* host = anchor->window();
    if (!host) host = anchor;
    ensureWatcher(host);

    auto& list = stacks()[host];
    // Keep at most 4 stacked toasts
    while (list.size() >= 4) {
        auto oldest = list.takeFirst();
        if (oldest) oldest->dismiss();
    }

    QPointer<QWidget> hostPtr(host);
    auto* card = new ToastCard(host, message, kind, durationMs, [hostPtr](ToastCard* c) {
        if (!hostPtr) return;
        auto& l = stacks()[hostPtr];
        l.removeAll(c);
        reposition(hostPtr);
    });
    list.append(card);
    card->show();
    reposition(host);
}

void Toast::info(QWidget* anchor, const QString& message, int durationMs) {
    show(anchor, message, ToastKind::Info, durationMs);
}
void Toast::success(QWidget* anchor, const QString& message, int durationMs) {
    show(anchor, message, ToastKind::Success, durationMs);
}
void Toast::warning(QWidget* anchor, const QString& message, int durationMs) {
    show(anchor, message, ToastKind::Warning, durationMs);
}
void Toast::error(QWidget* anchor, const QString& message, int durationMs) {
    show(anchor, message, ToastKind::Error, durationMs);
}

} // namespace ui
