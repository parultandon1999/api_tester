#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QDialog>
#include <QEvent>
#include <QGuiApplication>
#include <QImage>
#include <QMainWindow>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QStyleHints>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

namespace ui {

namespace {

QIcon blankTransparentIcon() {
    static QIcon blank = [] {
        QIcon ic;
        for (int sz : {16, 20, 24, 32}) {
            QPixmap pm(sz, sz);
            pm.fill(Qt::transparent);
            ic.addPixmap(pm);
        }
        return ic;
    }();
    return blank;
}

void forceNoIconWin32(QWidget* widget, bool isFixedDialog) {
    if (!widget) return;
    widget->setWindowIcon(blankTransparentIcon());
#ifdef Q_OS_WIN
    HWND hwnd = reinterpret_cast<HWND>(widget->winId());
    if (!hwnd) return;
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_DLGMODALFRAME) == 0) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_DLGMODALFRAME);
    }
    if (isFixedDialog) {
        LONG_PTR st = GetWindowLongPtrW(hwnd, GWL_STYLE);
        LONG_PTR next = (st & ~(WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX)) | WS_SYSMENU;
        if (next != st) SetWindowLongPtrW(hwnd, GWL_STYLE, next);
    }
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, 0);
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, 0);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#else
    Q_UNUSED(isFixedDialog);
#endif
}

// Ensures EVERY window, subwindow, and dialog gets a crisp 1px bottom hairline directly under its title bar.
void ensureTitleBarHairline(QWidget* w) {
    if (!w || !w->isWindow()) return;
    if (w->property("hasCustomTitleBar").toBool()) return;
    auto* line = w->findChild<QWidget*>(QStringLiteral("titleBarHairline"), Qt::FindDirectChildrenOnly);
    if (!line) {
        line = new QWidget(w);
        line->setObjectName(QStringLiteral("titleBarHairline"));
        line->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        line->setAttribute(Qt::WA_StyledBackground, true);
        line->setFixedHeight(1);
    }
    line->setGeometry(0, 0, w->width(), 1);
    line->show();
    line->raise();
}

class NoIconSubWindowFilter final : public QObject {
public:
    explicit NoIconSubWindowFilter(QWidget* mainWin, QObject* parent = nullptr)
        : QObject(parent), m_mainWin(mainWin) {}

protected:
    bool eventFilter(QObject* obj, QEvent* event) override {
        const auto t = event->type();
        if (t == QEvent::Resize || t == QEvent::Show) {
            if (auto* w = qobject_cast<QWidget*>(obj)) {
                if (w->isWindow() && (w == m_mainWin || qobject_cast<QDialog*>(w) || qobject_cast<QMainWindow*>(w))) {
                    ensureTitleBarHairline(w);
                }
            }
        }
        if (m_guard) return QObject::eventFilter(obj, event);
        if (t == QEvent::Polish || t == QEvent::Show ||
            t == QEvent::WinIdChange || t == QEvent::WindowIconChange) {
            if (auto* w = qobject_cast<QWidget*>(obj)) {
                if (w != m_mainWin && w->isWindow()) {
                    if (qobject_cast<QDialog*>(w)) {
                        m_guard = true;
                        // Match configureSubWindow's EXACT window flags so Windows DWM hides the icon slot
                        // AND shifts the title text flush left on QInputDialog, QMessageBox, and ALL QDialogs!
                        Qt::WindowFlags flags = w->windowFlags();
                        Qt::WindowFlags wanted = flags | Qt::CustomizeWindowHint | Qt::WindowTitleHint
                                                 | Qt::WindowCloseButtonHint | Qt::MSWindowsFixedSizeDialogHint;
                        wanted &= ~(Qt::WindowSystemMenuHint | Qt::WindowMaximizeButtonHint
                                    | Qt::WindowMinimizeButtonHint | Qt::WindowContextHelpButtonHint);
                        if (wanted != flags) {
                            const bool wasVisible = w->isVisible();
                            w->setWindowFlags(wanted);
                            if (wasVisible) w->show();
                        }
                        w->setWindowIcon(blankTransparentIcon());
                        forceNoIconWin32(w, true);
                        if (t == QEvent::Show) {
                            theme::applyNativeWindowStyle(w, theme::isDark(), false);
                            ensureTitleBarHairline(w);
                        }
                        m_guard = false;
                    } else if (qobject_cast<QMainWindow*>(w)) {
                        if (!w->property("keepOwnIcon").toBool()) {
                            m_guard = true;
                            stripTitleBarIcon(w);
                            m_guard = false;
                        }
                        if (t == QEvent::Show) {
                            ensureTitleBarHairline(w);
                        }
                    }
                }
            }
        }
        return QObject::eventFilter(obj, event);
    }

private:
    QPointer<QWidget> m_mainWin;
    bool m_guard = false;
};

} // namespace

bool isWindowsDarkTheme(bool forTaskbar) {
#ifdef Q_OS_WIN
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                  QSettings::NativeFormat);
    const QString key = forTaskbar ? QStringLiteral("SystemUsesLightTheme") : QStringLiteral("AppsUseLightTheme");
    if (reg.contains(key)) {
        return reg.value(key).toInt() == 0;
    }
#endif
    if (QGuiApplication::instance() && QGuiApplication::styleHints()) {
        return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    }
    return false;
}

QIcon appIconForTheme(bool /*dark*/) {
    // Always use the user's chosen white squircle API icon (:/icons/app_dark.png).
    static QIcon cached;
    if (!cached.isNull()) return cached;
    const QImage base(QStringLiteral(":/icons/app_dark.png"));
    if (!base.isNull()) {
        for (int sz : {16, 20, 24, 32, 48, 64, 128, 256}) {
            cached.addPixmap(QPixmap::fromImage(
                base.scaled(sz, sz, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
    }
    return cached;
}

QIcon appIcon() {
    return appIconForTheme(false);
}

QIcon webRunnerIcon() {
    static QIcon cached;
    if (!cached.isNull()) return cached;

    auto renderAt = [](int sz) -> QPixmap {
        QPixmap pm(sz, sz);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.scale(sz / 256.0, sz / 256.0);

        // Rounded squircle matching MainWindow's visual geometry, distinct cyan-to-blue palette
        const QRectF body(14, 14, 228, 228);
        QPainterPath sq;
        sq.addRoundedRect(body, 56, 56);

        QLinearGradient grad(14, 14, 242, 242);
        grad.setColorAt(0.0, QColor(QStringLiteral("#0ea5e9")));
        grad.setColorAt(0.55, QColor(QStringLiteral("#0284c7")));
        grad.setColorAt(1.0, QColor(QStringLiteral("#0369a1")));
        p.fillPath(sq, grad);

        // Subtle crisp inner border for high contrast in both light and dark title bars
        QPen border(QColor(255, 255, 255, 70), 6.0);
        p.setPen(border);
        p.setBrush(Qt::NoBrush);
        p.drawPath(sq);

        // Minimalist crisp white globe (stays razor-sharp at 16x16)
        const double stroke = sz <= 24 ? 18.0 : 14.0;
        QPen gp(Qt::white, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(gp);
        p.setBrush(Qt::NoBrush);

        const QRectF globe(62, 62, 132, 132);
        p.drawEllipse(globe);
        // Central vertical meridian ellipse
        p.drawEllipse(QRectF(96, 62, 64, 132));
        // Equator + upper/lower parallels
        p.drawLine(QPointF(64, 128), QPointF(192, 128));
        if (sz >= 24) {
            p.drawLine(QPointF(78, 92), QPointF(178, 92));
            p.drawLine(QPointF(78, 164), QPointF(178, 164));
        }

        // Small crisp accent runner dot on top-right corner of the globe (32px+ only for crisp 16-24px title bars)
        if (sz >= 32) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(QStringLiteral("#38bdf8")));
            p.drawEllipse(QPointF(184, 72), 26, 26);
            p.setBrush(QColor(QStringLiteral("#e0f2fe")));
            p.drawEllipse(QPointF(184, 72), 12, 12);
        }

        p.end();
        return pm;
    };

    for (int sz : {16, 20, 24, 32, 48, 64, 128, 256}) {
        cached.addPixmap(renderAt(sz));
    }
    return cached;
}

void applyIcon(QWidget* widget, int /*darkOverride*/) {
    if (!widget) return;
    widget->setWindowIcon(appIcon());
}

void stripTitleBarIcon(QWidget* widget) {
    if (!widget) return;
    widget->setWindowIcon(blankTransparentIcon());
#ifdef Q_OS_WIN
    if (HWND hwnd = reinterpret_cast<HWND>(widget->winId())) {
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((ex & WS_EX_DLGMODALFRAME) == 0) {
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_DLGMODALFRAME);
        }
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
#endif
}

void configureSubWindow(QWidget* widget, int width, int height) {
    if (!widget) return;
    widget->setWindowIcon(blankTransparentIcon());
    Qt::WindowFlags flags = widget->windowFlags();
    flags |= Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::MSWindowsFixedSizeDialogHint;
    flags &= ~(Qt::WindowSystemMenuHint | Qt::WindowMaximizeButtonHint | Qt::WindowMinimizeButtonHint | Qt::WindowContextHelpButtonHint);
    widget->setWindowFlags(flags);

    int w = width;
    int h = height;
    if (QScreen* sc = widget->screen() ? widget->screen() : QGuiApplication::primaryScreen()) {
        const QRect avail = sc->availableGeometry();
        if (avail.isValid()) {
            w = qMin(w, avail.width() - 40);
            h = qMin(h, avail.height() - 60);
        }
    }
    widget->setFixedSize(w, h);
    forceNoIconWin32(widget, true);
}

void installNoIconSubWindowFilter(QApplication* app, QWidget* mainWindow) {
    if (!app || !mainWindow) return;
    static bool installed = false;
    if (installed) return;
    installed = true;
    app->installEventFilter(new NoIconSubWindowFilter(mainWindow, app));
}

void claimWindowsTaskbarIdentity(const QString& appId) {
#ifdef Q_OS_WIN
    SetCurrentProcessExplicitAppUserModelID(reinterpret_cast<PCWSTR>(appId.utf16()));
#else
    Q_UNUSED(appId);
#endif
}

} // namespace ui
