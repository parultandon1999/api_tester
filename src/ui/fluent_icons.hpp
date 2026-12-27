#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

namespace ui {

// Crisp DPI-aware vector icons styled after Windows 11 Segoe Fluent Icons (1.5 px stroke, rounded caps).
// Works on every Windows machine without external SVG assets or Qt6Svg.dll.
QIcon fluentIcon(const QString& name, bool dark = true, int logicalSize = 18, const QColor& overrideColor = {});

} // namespace ui
