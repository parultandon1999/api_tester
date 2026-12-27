#pragma once

#include <QApplication>
#include <QIcon>
#include <QString>
#include <QWidget>

namespace ui {

// Detects Windows Light/Dark mode (taskbar uses SystemUsesLightTheme; window uses AppsUseLightTheme).
bool isWindowsDarkTheme(bool forTaskbar = false);

// Smart adaptive app icon using the user's exact uploaded artwork:
// - Light mode: black squircle with white </> and purple API pill (:/icons/app_light.png)
// - Dark mode:  white squircle with dark  </> and purple API pill (:/icons/app_dark.png)
QIcon appIconForTheme(bool dark);
QIcon appIcon();

// Distinct rounded-squircle browser/globe icon exclusively for Web Runner's title bar & taskbar.
QIcon webRunnerIcon();

// Applies the adaptive icon ONLY to MainWindow (darkOverride: -1 auto-detects Windows theme).
void applyIcon(QWidget* widget, int darkOverride = -1);

// Removes the title-bar icon while keeping the window's existing resize/min/max controls.
void stripTitleBarIcon(QWidget* widget);

// Removes the title-bar icon, collapses the empty icon slot so the title text shifts left,
// and locks a dialog/subwindow to a fixed non-resizable size (no resize cursor).
void configureSubWindow(QWidget* widget, int width, int height);

// Global application event filter guaranteeing NO dialog (incl. QMessageBox, QInputDialog, QDialog)
// or subwindow ever displays an app icon in its title bar — only mainWindow keeps the icon.
void installNoIconSubWindowFilter(QApplication* app, QWidget* mainWindow);

void claimWindowsTaskbarIdentity(const QString& appId = QStringLiteral("APITester.Desktop.Cpp"));

} // namespace ui
