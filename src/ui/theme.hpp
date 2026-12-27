#pragma once

#include "core/models.hpp"

#include <QApplication>
#include <QFont>
#include <QMap>
#include <QString>
#include <QStringList>

namespace ui::theme {

struct Metrics {
    int padV = 4;
    int padH = 8;
    int row = 22;
    int tabV = 5;
    int tabH = 12;
    int radius = 5;
};

QStringList accentNames();
QStringList densityNames();

bool systemPrefersDark();
bool resolveDark(const QString& themeValue);
bool isDark();

QMap<QString, QString> colors(int darkMode = -1); // -1 = current
Metrics metrics();

QString statusColor(int code, bool dark);
QString methodColor(const QString& method, bool dark);

QFont monoFont(int size = 10, const QString& preferred = {});
QFont uiFont(int size = 9, const QString& preferred = {});

QString stylesheet(bool dark);

void apply(QApplication* app, bool dark, int fontSize = 10,
           const QString& accent = {}, const QString& density = {},
           const QString& uiFamily = {}, const QString& monoFamily = {});

bool applySettings(QApplication* app, const core::OrderedJson& settings);

// Apply Windows 11 DWM native styling (dark/light title bar, rounded corners, border/caption colors, optional Mica backdrop).
void applyNativeWindowStyle(QWidget* window, bool dark, bool micaBackdrop = false);

} // namespace ui::theme
