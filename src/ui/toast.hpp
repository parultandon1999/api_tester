#pragma once

#include <QString>
#include <QWidget>

namespace ui {

enum class ToastKind { Info, Success, Warning, Error };

// Non-blocking floating toast notifications anchored to the bottom-right of the host window.
class Toast {
public:
    static void show(QWidget* anchor, const QString& message,
                     ToastKind kind = ToastKind::Info, int durationMs = 2800);
    static void info(QWidget* anchor, const QString& message, int durationMs = 2600);
    static void success(QWidget* anchor, const QString& message, int durationMs = 2600);
    static void warning(QWidget* anchor, const QString& message, int durationMs = 3400);
    static void error(QWidget* anchor, const QString& message, int durationMs = 4200);
};

} // namespace ui
