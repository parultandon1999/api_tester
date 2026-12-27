#include "ui/theme.hpp"

#include <QColor>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOption>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace ui::theme {

namespace {

void applyUxThemeDarkMode(HWND hwnd, bool dark) {
#ifdef Q_OS_WIN
    HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
    if (!hUx) return;
    // Undocumented Windows 10/11 uxtheme ordinals (safe: resolved dynamically, ignored if absent)
    using SetPreferredAppModeFn = int(WINAPI*)(int);
    using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND, BOOL);
    using RefreshImmersiveFn = void(WINAPI*)();
    using FlushMenuThemesFn = void(WINAPI*)();

    auto setPreferred = reinterpret_cast<SetPreferredAppModeFn>(
        reinterpret_cast<void*>(GetProcAddress(hUx, MAKEINTRESOURCEA(135))));
    auto allowForWin = reinterpret_cast<AllowDarkModeForWindowFn>(
        reinterpret_cast<void*>(GetProcAddress(hUx, MAKEINTRESOURCEA(133))));
    auto refresh = reinterpret_cast<RefreshImmersiveFn>(
        reinterpret_cast<void*>(GetProcAddress(hUx, MAKEINTRESOURCEA(104))));
    auto flushMenus = reinterpret_cast<FlushMenuThemesFn>(
        reinterpret_cast<void*>(GetProcAddress(hUx, MAKEINTRESOURCEA(136))));

    // 2 = ForceDark, 3 = ForceLight (keeps BOTH active & inactive title bars themed on Win10!)
    if (setPreferred) setPreferred(dark ? 2 : 3);
    if (allowForWin && hwnd) allowForWin(hwnd, dark ? TRUE : FALSE);
    if (flushMenus) flushMenus();
    if (refresh) refresh();
#else
    Q_UNUSED(hwnd);
    Q_UNUSED(dark);
#endif
}

int windowsBuildNumber() {
#ifdef Q_OS_WIN
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    static int cached = -1;
    if (cached >= 0) return cached;
    cached = 0;
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
        if (fn) {
            OSVERSIONINFOW vi{};
            vi.dwOSVersionInfoSize = sizeof(vi);
            if (fn(&vi) == 0) cached = static_cast<int>(vi.dwBuildNumber);
        }
    }
    return cached;
#else
    return 0;
#endif
}

QString g_accent = QStringLiteral("blue");
QString g_density = QStringLiteral("normal");
QString g_monoFamily;
bool g_dark = true;

QMap<QString, QString> lightPalette() {
    // Cohesive, high-clarity Light palette with unmistakable hover/pressed/selected states
    return {
        {"bg", "#f3f4f6"},            // App chrome / sidebar / left rail / status bar
        {"surface", "#ffffff"},       // Primary content canvas / editors / inputs
        {"surface_alt", "#eef0f3"},   // Active pill / subtle secondary surface
        {"surface_raised", "#e3e7ed"},// Hover background (clearly visible!)
        {"border", "#cfd4dc"},        // Control & input borders
        {"border_soft", "#e2e5ea"},   // Hairline dividers
        {"text", "#181c22"},          // Strong readable primary text
        {"text_dim", "#5f6875"},      // Crisp secondary text
        {"accent_text", "#ffffff"},
        {"ok", "#0f7b3e"},
        {"warn", "#b54708"},
        {"error", "#c42b1c"},
        {"syn_key", "#0451a5"},
        {"syn_str", "#a31515"},
        {"syn_num", "#098658"},
        {"syn_kw", "#0000c0"},
        {"syn_comment", "#4f8a10"},
        {"syn_punct", "#444444"},
        {"syn_tag", "#800000"},
        {"syn_attr", "#b02020"},
    };
}

QMap<QString, QString> darkPalette() {
    // Exact 1:1 calm Dark mirror with unmistakable hover/pressed/selected states
    return {
        {"bg", "#15181e"},            // App chrome / sidebar / left rail / status bar
        {"surface", "#1d2129"},       // Primary content canvas / editors / inputs
        {"surface_alt", "#262b35"},   // Active pill / subtle secondary surface
        {"surface_raised", "#303643"},// Hover background (clearly visible!)
        {"border", "#3d4454"},        // Control & input borders
        {"border_soft", "#2b303c"},   // Hairline dividers
        {"text", "#eceff4"},          // Strong readable primary text
        {"text_dim", "#969fae"},      // Crisp secondary text
        {"accent_text", "#ffffff"},
        {"ok", "#4ec970"},
        {"warn", "#eab949"},
        {"error", "#f46c6c"},
        {"syn_key", "#9cdcfe"},
        {"syn_str", "#ce9178"},
        {"syn_num", "#b5cea8"},
        {"syn_kw", "#569cd6"},
        {"syn_comment", "#6a9955"},
        {"syn_punct", "#d4d4d4"},
        {"syn_tag", "#569cd6"},
        {"syn_attr", "#9cdcfe"},
    };
}

QString accentHex(const QString& name, bool dark) {
    if (name == QLatin1String("teal"))   return dark ? QStringLiteral("#2ec4b6") : QStringLiteral("#008272");
    if (name == QLatin1String("violet")) return dark ? QStringLiteral("#a48bff") : QStringLiteral("#68217a");
    if (name == QLatin1String("amber"))  return dark ? QStringLiteral("#f0a83c") : QStringLiteral("#ca5010");
    if (name == QLatin1String("rose"))   return dark ? QStringLiteral("#ff6d92") : QStringLiteral("#c239b3");
    if (name == QLatin1String("green"))  return dark ? QStringLiteral("#63c96a") : QStringLiteral("#107c10");
    return dark ? QStringLiteral("#2b88d8") : QStringLiteral("#0078d7"); // Classic Windows 10 Blue
}

// Custom QProxyStyle guaranteeing crisp, unmistakable Windows 10 dropdown arrows & spin arrows everywhere
class WindowsStockStyle final : public QProxyStyle {
public:
    explicit WindowsStockStyle() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}

    int styleHint(StyleHint hint, const QStyleOption* opt = nullptr,
                  const QWidget* widget = nullptr, QStyleHintReturn* ret = nullptr) const override {
        if (hint == SH_ToolTip_WakeUpDelay) return 350;
        if (hint == SH_ToolTip_FallAsleepDelay) return 80;
        return QProxyStyle::styleHint(hint, opt, widget, ret);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption* opt,
                       QPainter* p, const QWidget* widget = nullptr) const override {
        // Never draw ugly dotted/solid focus rectangles when clicking buttons, toggles, options, or items
        if (element == PE_FrameFocusRect) return;
        if (element == PE_IndicatorArrowDown || element == PE_IndicatorArrowUp ||
            element == PE_IndicatorArrowLeft || element == PE_IndicatorArrowRight) {
            if (!opt || opt->rect.isEmpty()) return;
            p->save();
            p->setRenderHint(QPainter::Antialiasing, true);
            const bool enabled = (opt->state & State_Enabled) != 0;
            const auto c = colors(g_dark ? 1 : 0);
            const QColor col(enabled ? c["text"] : c["text_dim"]);
            p->setPen(QPen(col, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);

            const QRectF r = opt->rect;
            const double cx = r.center().x();
            const double cy = r.center().y();
            const double halfW = qBound(2.8, qMin(r.width(), r.height()) * 0.28, 4.5);
            const double halfH = halfW * 0.55;

            QPainterPath path;
            if (element == PE_IndicatorArrowDown) {
                path.moveTo(cx - halfW, cy - halfH * 0.6);
                path.lineTo(cx, cy + halfH);
                path.lineTo(cx + halfW, cy - halfH * 0.6);
            } else if (element == PE_IndicatorArrowUp) {
                path.moveTo(cx - halfW, cy + halfH * 0.6);
                path.lineTo(cx, cy - halfH);
                path.lineTo(cx + halfW, cy + halfH * 0.6);
            } else if (element == PE_IndicatorArrowRight) {
                path.moveTo(cx - halfH * 0.6, cy - halfW);
                path.lineTo(cx + halfH, cy);
                path.lineTo(cx - halfH * 0.6, cy + halfW);
            } else {
                path.moveTo(cx + halfH * 0.6, cy - halfW);
                path.lineTo(cx - halfH, cy);
                path.lineTo(cx + halfH * 0.6, cy + halfW);
            }
            p->drawPath(path);
            p->restore();
            return;
        }
        QProxyStyle::drawPrimitive(element, opt, p, widget);
    }
};

QString shiftColor(const QString& hex, int amount) {
    QColor c(hex);
    if (!c.isValid()) return hex;
    return (amount >= 0 ? c.lighter(100 + amount) : c.darker(100 - amount)).name();
}

QString mixColors(const QString& a, const QString& b, double ratio) {
    QColor ca(a), cb(b);
    if (!ca.isValid() || !cb.isValid()) return a;
    return QColor(
        static_cast<int>(ca.red() * (1.0 - ratio) + cb.red() * ratio),
        static_cast<int>(ca.green() * (1.0 - ratio) + cb.green() * ratio),
        static_cast<int>(ca.blue() * (1.0 - ratio) + cb.blue() * ratio)
    ).name();
}

QPalette buildPalette(const QMap<QString, QString>& c) {
    QPalette p;
    p.setColor(QPalette::Window, QColor(c["bg"]));
    p.setColor(QPalette::WindowText, QColor(c["text"]));
    p.setColor(QPalette::Base, QColor(c["surface"]));
    p.setColor(QPalette::AlternateBase, QColor(c["surface_alt"]));
    p.setColor(QPalette::Text, QColor(c["text"]));
    p.setColor(QPalette::PlaceholderText, QColor(c["text_dim"]));
    p.setColor(QPalette::Button, QColor(c["surface_alt"]));
    p.setColor(QPalette::ButtonText, QColor(c["text"]));
    p.setColor(QPalette::BrightText, QColor(c["error"]));
    p.setColor(QPalette::Highlight, QColor(c["accent"]));
    p.setColor(QPalette::HighlightedText, QColor(c["accent_text"]));
    p.setColor(QPalette::ToolTipBase, QColor(c["surface_raised"]));
    p.setColor(QPalette::ToolTipText, QColor(c["text"]));
    p.setColor(QPalette::Link, QColor(c["accent"]));
    p.setColor(QPalette::LinkVisited, QColor(c["accent_pressed"]));
    p.setColor(QPalette::Light, QColor(c["border_soft"]));
    p.setColor(QPalette::Midlight, QColor(c["border_soft"]));
    p.setColor(QPalette::Mid, QColor(c["border"]));
    p.setColor(QPalette::Dark, QColor(c["border"]));
    p.setColor(QPalette::Shadow, QColor(c["bg"]));
    QColor dis(c["text_dim"]);
    p.setColor(QPalette::Disabled, QPalette::WindowText, dis);
    p.setColor(QPalette::Disabled, QPalette::Text, dis);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, dis);
    return p;
}

} // namespace

QStringList accentNames() {
    return {
        QStringLiteral("blue"), QStringLiteral("teal"), QStringLiteral("violet"),
        QStringLiteral("amber"), QStringLiteral("rose"), QStringLiteral("green"),
    };
}

QStringList densityNames() {
    return {QStringLiteral("compact"), QStringLiteral("normal"), QStringLiteral("comfortable")};
}

bool systemPrefersDark() {
    if (!qApp || !qApp->styleHints()) return true;
    return qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

bool resolveDark(const QString& themeValue) {
    const QString v = themeValue.toLower();
    if (v == QLatin1String("system")) return systemPrefersDark();
    return v == QLatin1String("dark");
}

bool isDark() {
    return g_dark;
}

QMap<QString, QString> colors(int darkMode) {
    const bool dark = (darkMode < 0) ? g_dark : (darkMode != 0);
    auto table = dark ? darkPalette() : lightPalette();
    const QString acc = accentHex(g_accent, dark);
    table["accent"] = acc;
    table["accent_hover"] = shiftColor(acc, dark ? 14 : 12);
    table["accent_pressed"] = shiftColor(acc, -14);
    table["accent_soft"] = mixColors(table["surface"], acc, dark ? 0.18 : 0.12);
    table["selection"] = mixColors(table["surface"], acc, dark ? 0.30 : 0.22);
    table["info"] = acc;
    table["success"] = table["ok"];
    table["warning"] = table["warn"];
    table["danger"] = table["error"];
    table["muted"] = table["text_dim"];
    return table;
}

Metrics metrics() {
    if (g_density == QLatin1String("compact")) return {2, 6, 18, 3, 9, 2};
    if (g_density == QLatin1String("comfortable")) return {6, 11, 26, 7, 15, 2};
    return {4, 8, 22, 5, 12, 2};
}

QString statusColor(int code, bool dark) {
    const auto c = colors(dark ? 1 : 0);
    if (code == 0) return c["text_dim"];
    if (code >= 200 && code < 300) return c["ok"];
    if (code >= 300 && code < 400) return c["warn"];
    return c["error"];
}

QString methodColor(const QString& method, bool dark) {
    const auto c = colors(dark ? 1 : 0);
    const QString m = method.toUpper();
    if (m == QLatin1String("GET")) return c["ok"];
    if (m == QLatin1String("POST")) return c["accent"];
    if (m == QLatin1String("PUT") || m == QLatin1String("PATCH")) return c["warn"];
    if (m == QLatin1String("DELETE")) return c["error"];
    return c["text_dim"];
}

QFont monoFont(int size, const QString& preferred) {
    QStringList candidates;
    if (!preferred.isEmpty()) candidates << preferred;
    if (!g_monoFamily.isEmpty()) candidates << g_monoFamily;
    candidates << QStringLiteral("Cascadia Mono") << QStringLiteral("JetBrains Mono")
               << QStringLiteral("Consolas") << QStringLiteral("SF Mono")
               << QStringLiteral("Menlo") << QStringLiteral("DejaVu Sans Mono")
               << QStringLiteral("Liberation Mono") << QStringLiteral("Courier New");
    const QStringList families = QFontDatabase::families();
    for (const auto& name : candidates) {
        if (families.contains(name)) {
            QFont f(name, size);
            f.setStyleHint(QFont::Monospace);
            f.setFixedPitch(true);
            return f;
        }
    }
    QFont f;
    f.setStyleHint(QFont::Monospace);
    f.setFixedPitch(true);
    f.setPointSize(size);
    return f;
}

QFont uiFont(int size, const QString& preferred) {
    QStringList candidates;
    if (!preferred.isEmpty()) candidates << preferred;
    candidates << QStringLiteral("Segoe UI Variable Text") << QStringLiteral("Segoe UI")
               << QStringLiteral("Inter") << QStringLiteral("SF Pro Text")
               << QStringLiteral("Noto Sans") << QStringLiteral("Arial");
    const QStringList families = QFontDatabase::families();
    for (const auto& name : candidates) {
        if (families.contains(name)) return QFont(name, size);
    }
    return QFont(QString(), size);
}

QString stylesheet(bool dark) {
    const auto c = colors(dark ? 1 : 0);
    const QString dangerHover = dark ? QStringLiteral("#d94c4c") : QStringLiteral("#a32215");
    const QString dangerPress = dark ? QStringLiteral("#b83939") : QStringLiteral("#851a10");
    QString qss = QStringLiteral(R"QSS(
    QWidget { color: %TEXT%; }
    QMainWindow, QDialog { background: %SURFACE%; }
    QPushButton, QToolButton, QCheckBox, QRadioButton, QTabBar::tab, QListWidget, QTreeWidget, QTableWidget {
        outline: none;
    }
    QToolButton::menu-indicator { image: none; width: 0px; height: 0px; }

    /* Menus */
    QMenuBar { background: %BG%; border-bottom: 1px solid %BORDER_SOFT%; }
    QMenuBar::item { padding: 4px 10px; background: transparent; border-radius: 4px; }
    QMenuBar::item:selected { background: %SURFACE_RAISED%; color: %TEXT%; }
    QMenuBar::item:pressed { background: %ACC_SOFT%; color: %ACC%; }
    QMenu {
        background: %SURFACE%;
        border: 1px solid %BORDER%;
        border-radius: 6px;
        padding: 4px;
    }
    QMenu::item { padding: 6px 26px 6px 12px; border-radius: 4px; }
    QMenu::item:selected { background: %ACC_SOFT%; color: %TEXT%; }
    QMenu::item:pressed { background: %SEL%; }
    QMenu::item:disabled { color: %TEXT_DIM%; }
    QMenu::separator { height: 1px; background: %BORDER_SOFT%; margin: 4px 8px; }

    /* Status bar */
    QStatusBar { background: %BG%; border-top: 1px solid %BORDER_SOFT%; min-height: 26px; }
    QStatusBar::item { border: 0px; }
    QStatusBar QLabel { color: %TEXT_DIM%; font-size: 11px; padding: 0px 8px; }
    QLabel#hdrDim { color: %TEXT_DIM%; background: transparent; border: none; font-size: 12px; }
    QLabel#hdrDimSm { color: %TEXT_DIM%; background: transparent; border: none; font-size: 11px; }
    QLabel#sidebarTitle { font-size: 11px; font-weight: 700; letter-spacing: 0.6px; color: %TEXT_DIM%; background: transparent; }
    QPushButton#sidebarAccBtn {
        background: transparent;
        border: none;
        border-top: 1px solid %BORDER_SOFT%;
        border-radius: 0px;
        text-align: left;
        padding: 0px 10px;
        font-size: 11px;
        font-weight: 600;
        color: %TEXT_DIM%;
    }
    QPushButton#sidebarAccBtn:hover { background: %SURFACE_RAISED%; color: %TEXT%; }
    QPushButton#sidebarAccBtn:pressed { background: %ACC_SOFT%; color: %ACC%; }
    QLabel#respEmptyTitle { font-size: 14px; font-weight: 600; color: %TEXT_DIM%; background: transparent; }
    QLabel#respEmptyHint { font-size: 12px; color: %TEXT_DIM%; background: transparent; }

    /* Top header bar & search box */
    QWidget#appHeader {
        background: %BG%;
        border-bottom: 1px solid %BORDER_SOFT%;
    }
    QPushButton#searchBoxWrap {
        background: %SURFACE%;
        border: 1px solid %BORDER%;
        border-radius: 6px;
    }
    QPushButton#searchBoxWrap:hover {
        background: %SURFACE%;
        border-color: %ACC%;
    }
    QPushButton#searchBoxWrap:pressed {
        background: %SURFACE_ALT%;
        border-color: %ACC%;
    }

    /* Left navigation rail */
    QWidget#navRail {
        background: %BG%;
        border-right: 1px solid %BORDER_SOFT%;
    }
    QToolButton#railBtn {
        background: transparent;
        border: none;
        border-left: 3px solid transparent;
        border-radius: 0px;
        padding: 6px;
        margin: 0px;
        color: %TEXT_DIM%;
    }
    QToolButton#railBtn:hover {
        background: %SURFACE_RAISED%;
        color: %TEXT%;
    }
    QToolButton#railBtn:pressed {
        background: %ACC_SOFT%;
        color: %ACC%;
    }
    QToolButton#railBtn:checked {
        background: %SURFACE%;
        border-left: 3px solid %ACC%;
        color: %ACC%;
    }
    QToolButton#railBtn:checked:hover {
        background: %SURFACE_ALT%;
    }

    /* Collections / History sidebar */
    QWidget#sidebarPane {
        background: %BG%;
        border-right: 1px solid %BORDER_SOFT%;
    }
    QWidget#sidebarHeader {
        background: transparent;
        border-bottom: 1px solid %BORDER_SOFT%;
    }

    /* Joined Method + URL bar */
    QWidget#urlPill {
        background: %SURFACE%;
        border: 1px solid %BORDER%;
        border-radius: 6px;
    }
    QWidget#urlPill:hover {
        border-color: %TEXT_DIM%;
    }
    QWidget#urlPill QComboBox, QWidget#urlPill QLineEdit {
        background: transparent;
        border: none;
        border-radius: 0px;
    }
    QWidget#urlPill QComboBox:hover, QWidget#urlPill QLineEdit:hover,
    QWidget#urlPill QComboBox:focus, QWidget#urlPill QLineEdit:focus {
        border: none;
        background: transparent;
    }
    QWidget#urlPill QComboBox::drop-down {
        border-left: none;
        background: transparent;
    }
    QWidget#urlPill QComboBox::drop-down:hover {
        background: %SURFACE_ALT%;
        border-radius: 4px;
    }
    QFrame#pillDivider {
        background: %BORDER_SOFT%;
        max-width: 1px;
        margin: 6px 0px;
    }

    /* Split Send button */
    QPushButton#sendMain {
        background: %ACC%;
        color: #ffffff;
        border: 1px solid %ACC%;
        border-top-left-radius: 6px;
        border-bottom-left-radius: 6px;
        border-top-right-radius: 0px;
        border-bottom-right-radius: 0px;
        font-weight: 600;
        padding: 0px 16px;
    }
    QPushButton#sendMain:hover { background: %ACC_HOVER%; border-color: %ACC_HOVER%; }
    QPushButton#sendMain:pressed { background: %ACC_PRESS%; border-color: %ACC_PRESS%; }
    QPushButton#sendMain:disabled { background: %BORDER%; color: %TEXT_DIM%; border-color: %BORDER%; }
    QToolButton#sendDrop {
        background: %ACC%;
        color: #ffffff;
        border: 1px solid %ACC%;
        border-left: 1px solid rgba(255,255,255,0.28);
        border-top-left-radius: 0px;
        border-bottom-left-radius: 0px;
        border-top-right-radius: 6px;
        border-bottom-right-radius: 6px;
        padding: 0px 6px;
    }
    QToolButton#sendDrop:hover { background: %ACC_HOVER%; border-color: %ACC_HOVER%; }
    QToolButton#sendDrop:pressed { background: %ACC_PRESS%; border-color: %ACC_PRESS%; }

    /* Response header strip */
    QWidget#responseMetaBar {
        background: %SURFACE%;
        border-top: 1px solid %BORDER_SOFT%;
        border-bottom: 1px solid %BORDER_SOFT%;
    }

    /* Main request tab strip — Postman / browser-style connected tabs */
    QTabWidget#mainTabs {
        background: %BG%;
    }
    QTabWidget#mainTabs::pane {
        border: none;
        border-top: 1px solid %BORDER%;
        background: %SURFACE%;
        margin-top: -1px;
    }
    QTabWidget#mainTabs::tab-bar {
        alignment: left;
    }
    QTabWidget#mainTabs > QTabBar {
        background: %BG%;
        border-bottom: 1px solid %BORDER%;
    }
    QTabWidget#mainTabs > QTabBar::tab {
        background: %BG%;
        border: none;
        border-top: 2px solid transparent;
        border-right: 1px solid %BORDER_SOFT%;
        border-bottom: 1px solid %BORDER%;
        border-radius: 0px;
        padding: 0px 8px 0px 10px;
        margin: 0px;
        height: 36px;
        min-width: 112px;
        max-width: 240px;
        color: %TEXT_DIM%;
        font-weight: 400;
    }
    QTabWidget#mainTabs > QTabBar::tab:hover:!selected {
        background: %SURFACE_ALT%;
        color: %TEXT%;
    }
    QTabWidget#mainTabs > QTabBar::tab:selected {
        background: %SURFACE%;
        border-top: 2px solid %ACC%;
        border-bottom: 1px solid %SURFACE%;
        color: %TEXT%;
        font-weight: 600;
    }
    QTabWidget#mainTabs > QTabBar::tab:selected:hover {
        background: %SURFACE%;
    }
    QWidget#tabCornerRight {
        background: %BG%;
        border-left: 1px solid %BORDER_SOFT%;
        border-bottom: 1px solid %BORDER%;
    }
    QToolButton#tabPlusBtn {
        background: transparent;
        border: 1px solid transparent;
        border-radius: 5px;
        padding: 0px;
        margin: 0px;
    }
    QToolButton#tabPlusBtn:hover {
        background: %SURFACE_RAISED%;
        border-color: %BORDER_SOFT%;
    }
    QToolButton#tabPlusBtn:pressed {
        background: %ACC_SOFT%;
        border-color: %ACC%;
    }
    QToolButton#tabCloseBtn {
        background: transparent;
        border: none;
        border-radius: 4px;
        padding: 0px;
        margin: 0px 0px 0px 4px;
    }
    QToolButton#tabCloseBtn:hover {
        background: %SURFACE_RAISED%;
    }
    QToolButton#tabCloseBtn:pressed {
        background: %ACC_SOFT%;
    }
    QLabel#tabMethodBadge {
        background: transparent;
        font-size: 8.5pt;
        font-weight: 700;
        padding: 0px 4px 0px 2px;
        margin: 0px;
    }
    QPushButton#tabLayoutBtn {
        background: transparent;
        border: 1px solid transparent;
        border-radius: 5px;
        padding: 3px 8px;
        color: %TEXT_DIM%;
        font-size: 9pt;
        font-weight: 500;
    }
    QPushButton#tabLayoutBtn:hover {
        background: %SURFACE_RAISED%;
        border-color: %BORDER_SOFT%;
        color: %TEXT%;
    }
    QPushButton#tabLayoutBtn:pressed {
        background: %ACC_SOFT%;
        border-color: %ACC%;
        color: %TEXT%;
    }

    /* Pill-style inner tabs (Params / Headers / Body / Response) */
    QTabWidget::pane {
        border: none;
        border-top: 1px solid %BORDER_SOFT%;
        background: %SURFACE%;
    }
    QTabBar { background: transparent; }
    QTabBar::tab {
        background: transparent;
        border: 1px solid transparent;
        border-radius: 5px;
        padding: 5px 12px;
        margin: 3px 2px;
        color: %TEXT_DIM%;
    }
    QTabBar::tab:hover:!selected {
        background: %SURFACE_RAISED%;
        color: %TEXT%;
    }
    QTabBar::tab:selected {
        background: %SURFACE_ALT%;
        border-color: %BORDER_SOFT%;
        color: %TEXT%;
        font-weight: 600;
    }
    QTabBar::tab:selected:hover {
        background: %SURFACE_RAISED%;
    }

    /* Inputs, spinboxes & true downward dropdowns */
    QLineEdit, QTextEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {
        background: %SURFACE%;
        border: 1px solid %BORDER%;
        border-radius: 5px;
        selection-background-color: %ACC%;
        selection-color: %ACC_TEXT%;
    }
    QLineEdit, QSpinBox, QDoubleSpinBox { padding: 3px 8px; }
    QComboBox {
        combobox-popup: 0;
        padding: 3px 26px 3px 8px;
    }
    QComboBox::drop-down {
        subcontrol-origin: padding;
        subcontrol-position: top right;
        width: 22px;
        border-left: 1px solid %BORDER_SOFT%;
        background: transparent;
    }
    QComboBox::drop-down:hover { background: %SURFACE_RAISED%; }
    QComboBox::down-arrow { image: url(:/icons/arrow_down_%MODE%.png); width: 10px; height: 10px; }
    QComboBox::down-arrow:on { image: url(:/icons/arrow_up_%MODE%.png); }
    QComboBox QAbstractItemView {
        background: %SURFACE%;
        border: 1px solid %BORDER%;
        border-radius: 6px;
        selection-background-color: %ACC_SOFT%;
        selection-color: %TEXT%;
        padding: 4px;
        outline: none;
    }
    QComboBox QAbstractItemView::item { padding: 5px 10px; border-radius: 4px; }
    QComboBox QAbstractItemView::item:hover { background: %SURFACE_RAISED%; color: %TEXT%; }
    QSpinBox::up-button, QDoubleSpinBox::up-button,
    QSpinBox::down-button, QDoubleSpinBox::down-button {
        width: 17px;
        background: %SURFACE_ALT%;
        border-left: 1px solid %BORDER_SOFT%;
    }
    QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
    QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover { background: %SURFACE_RAISED%; }
    QSpinBox::up-button:pressed, QDoubleSpinBox::up-button:pressed,
    QSpinBox::down-button:pressed, QDoubleSpinBox::down-button:pressed { background: %ACC_SOFT%; }
    QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(:/icons/arrow_up_%MODE%.png); width: 8px; height: 8px; }
    QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(:/icons/arrow_down_%MODE%.png); width: 8px; height: 8px; }
    QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover {
        border-color: %TEXT_DIM%;
        background: %SURFACE%;
    }
    QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus, QComboBox:focus,
    QSpinBox:focus, QDoubleSpinBox:focus { border: 1px solid %ACC%; }
    QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
        background: %BG%;
        color: %TEXT_DIM%;
        border-color: %BORDER_SOFT%;
    }

    /* Buttons — crisp hover, pressed, checked & disabled states everywhere */
    QPushButton {
        background: %SURFACE%;
        border: 1px solid %BORDER%;
        border-radius: 5px;
        padding: 3px 10px;
    }
    QPushButton:hover {
        background: %SURFACE_RAISED%;
        border-color: %TEXT_DIM%;
    }
    QPushButton:pressed {
        background: %ACC_SOFT%;
        border-color: %ACC%;
    }
    QPushButton:disabled {
        color: %TEXT_DIM%;
        background: %BG%;
        border-color: %BORDER_SOFT%;
    }
    QPushButton:checked {
        background: %ACC_SOFT%;
        color: %TEXT%;
        border-color: %ACC%;
    }
    QPushButton:checked:hover {
        background: %SEL%;
        border-color: %ACC%;
    }
    QPushButton#primary {
        background: %ACC%;
        color: #ffffff;
        border: 1px solid %ACC%;
        font-weight: 600;
        padding: 3px 14px;
    }
    QPushButton#primary:hover { background: %ACC_HOVER%; border-color: %ACC_HOVER%; }
    QPushButton#primary:pressed { background: %ACC_PRESS%; border-color: %ACC_PRESS%; }
    QPushButton#primary:disabled { background: %BORDER%; color: %TEXT_DIM%; border-color: %BORDER%; }
    QPushButton#danger {
        background: %ERR%;
        color: #ffffff;
        border: 1px solid %ERR%;
        font-weight: 600;
    }
    QPushButton#danger:hover { background: %ERR_HOVER%; border-color: %ERR_HOVER%; }
    QPushButton#danger:pressed { background: %ERR_PRESS%; border-color: %ERR_PRESS%; }
    QPushButton#flat, QToolButton#flat {
        background: transparent;
        border: 1px solid transparent;
        border-radius: 5px;
        padding: 3px 7px;
    }
    QPushButton#flat:hover, QToolButton#flat:hover {
        background: %SURFACE_RAISED%;
        border-color: %BORDER_SOFT%;
    }
    QPushButton#flat:pressed, QToolButton#flat:pressed {
        background: %ACC_SOFT%;
        border-color: %ACC%;
    }
    QPushButton#flat:checked, QToolButton#flat:checked {
        background: %ACC_SOFT%;
        border-color: %ACC%;
    }
    QPushButton#flat:disabled, QToolButton#flat:disabled {
        color: %TEXT_DIM%;
        background: transparent;
        border-color: transparent;
    }

    QToolButton {
        background: transparent;
        border: 1px solid transparent;
        border-radius: 5px;
        padding: 3px 6px;
    }
    QToolButton:hover { background: %SURFACE_RAISED%; border-color: %BORDER_SOFT%; }
    QToolButton:pressed { background: %ACC_SOFT%; border-color: %ACC%; }

    /* Trees, lists & tables */
    QListWidget, QTreeWidget, QTableWidget {
        background: %SURFACE%;
        border: none;
        outline: none;
        selection-background-color: %ACC_SOFT%;
        selection-color: %TEXT%;
    }
    QWidget#sidebarPane QTreeWidget, QWidget#sidebarPane QListWidget {
        background: transparent;
        border: none;
    }
    QHeaderView::section {
        background: %SURFACE%;
        color: %TEXT_DIM%;
        border: 0px;
        border-right: 1px solid %BORDER_SOFT%;
        border-bottom: 1px solid %BORDER_SOFT%;
        padding: 5px 8px;
        font-size: 11px;
        font-weight: 600;
    }
    QHeaderView::section:hover { background: %SURFACE_ALT%; color: %TEXT%; }
    QTableWidget { gridline-color: %BORDER_SOFT%; alternate-background-color: %BG%; }
    QTableWidget::item:hover, QTreeWidget::item:hover, QListWidget::item:hover {
        background: %SURFACE_RAISED%;
    }
    QTableWidget::item:selected, QTreeWidget::item:selected, QListWidget::item:selected {
        background: %ACC_SOFT%;
        color: %TEXT%;
    }
    QTableWidget::item:selected:hover, QTreeWidget::item:selected:hover, QListWidget::item:selected:hover {
        background: %SEL%;
    }
    QTreeWidget::item, QListWidget::item { padding: 4px 6px; border-radius: 4px; }

    /* Checkboxes & radio buttons */
    QCheckBox, QRadioButton { spacing: 7px; padding: 2px 4px; border-radius: 4px; }
    QCheckBox:hover, QRadioButton:hover { color: %TEXT%; }
    QCheckBox:disabled, QRadioButton:disabled { color: %TEXT_DIM%; }

    /* Splitters */
    QSplitter::handle { background: %BORDER_SOFT%; }
    QSplitter::handle:horizontal { width: 1px; }
    QSplitter::handle:vertical { height: 1px; }
    QSplitter::handle:hover { background: %ACC%; }

    /* Scrollbars */
    QScrollBar:vertical { background: transparent; width: 10px; margin: 2px 0px; }
    QScrollBar::handle:vertical { background: %BORDER%; border-radius: 4px; min-height: 28px; margin: 1px; }
    QScrollBar::handle:vertical:hover { background: %TEXT_DIM%; }
    QScrollBar::handle:vertical:pressed { background: %ACC%; }
    QScrollBar:horizontal { background: transparent; height: 10px; margin: 0px 2px; }
    QScrollBar::handle:horizontal { background: %BORDER%; border-radius: 4px; min-width: 28px; margin: 1px; }
    QScrollBar::handle:horizontal:hover { background: %TEXT_DIM%; }
    QScrollBar::handle:horizontal:pressed { background: %ACC%; }
    QScrollBar::add-line, QScrollBar::sub-line { height: 0px; width: 0px; }
    QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

    QProgressBar { border: 0px; background: %BORDER_SOFT%; max-height: 3px; }
    QProgressBar::chunk { background: %ACC%; }

    QToolTip {
        background: %SURFACE%;
        color: %TEXT%;
        border: 1px solid %BORDER_SOFT%;
        border-radius: 4px;
        padding: 3px 7px;
        font-size: 11px;
    }
    QWidget#customTitleBar {
        background: %BG%;
        border: none;
    }
    QLabel#titleBarText {
        color: %TEXT%;
        font-size: 12px;
        font-weight: 500;
        background: transparent;
    }
    QPushButton#titleBarBtn {
        background: transparent;
        border: none;
        border-radius: 0px;
        padding: 0px;
        color: %TEXT%;
    }
    QPushButton#titleBarBtn:hover {
        background: %SURFACE_RAISED%;
    }
    QPushButton#titleBarBtn:pressed {
        background: %ACC_SOFT%;
    }
    QPushButton#titleBarClose {
        background: transparent;
        border: none;
        border-radius: 0px;
        padding: 0px;
        color: %TEXT%;
    }
    QPushButton#titleBarClose:hover {
        background: #c42b1c;
        color: #ffffff;
    }
    QPushButton#titleBarClose:pressed {
        background: #a52417;
        color: #ffffff;
    }
    QGroupBox {
        border: 1px solid %BORDER_SOFT%; border-radius: 6px;
        margin-top: 10px; padding: 10px 8px 8px 8px; background: %SURFACE%;
    }
    QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 5px; color: %TEXT%; font-weight: 600; }
    QDockWidget::title { background: %BG%; padding: 6px; border-bottom: 1px solid %BORDER_SOFT%; }

    /* Settings dialog — calm, minimalistic, modern flat rows */
    QWidget#settingsNav { background: %BG%; border-right: 1px solid %BORDER_SOFT%; }
    QWidget#settingsNav QListWidget {
        background: transparent;
        border: none;
        outline: none;
    }
    QWidget#settingsNav QListWidget::item {
        padding: 7px 10px;
        margin: 1px 0px;
        border-radius: 5px;
        color: %TEXT_DIM%;
        font-weight: 500;
    }
    QWidget#settingsNav QListWidget::item:hover:!selected {
        background: %SURFACE_RAISED%;
        color: %TEXT%;
    }
    QWidget#settingsNav QListWidget::item:selected {
        background: %SURFACE%;
        color: %TEXT%;
        font-weight: 600;
    }
    QWidget#settingsCard {
        background: transparent;
        border: none;
        border-bottom: 1px solid %BORDER_SOFT%;
        border-radius: 0px;
    }
    QWidget#settingsCard:hover {
        background: %SURFACE_ALT%;
    }
    QLabel#settingsSectionTitle {
        font-size: 9pt;
        font-weight: 700;
        color: %TEXT_DIM%;
        padding-top: 14px;
        padding-bottom: 4px;
        border-bottom: 1px solid %BORDER_SOFT%;
    }
    QLabel#pageTitle { font-size: 16pt; font-weight: 600; padding-bottom: 2px; }
    QLabel#hint { color: %TEXT_DIM%; font-size: 9pt; }
    QWidget#devtoolsHeader, QWidget#panelHeader, QWidget#bookmarkBar {
        background: %BG%; border-bottom: 1px solid %BORDER_SOFT%;
    }
    QWidget#kvFooter {
        background: %BG%; border-top: 1px solid %BORDER_SOFT%;
    }
    QWidget#findBar { background: %SURFACE%; border: 1px solid %BORDER%; border-radius: 5px; }
    QWidget#titleBarHairline { background: %BORDER_SOFT%; border: none; }
    /* Centralized semantic tone & pill rules (zero inline setStyleSheet drift!) */
    QLineEdit#reqNameEdit {
        background: transparent;
        border: 1px solid transparent;
        border-radius: 4px;
        padding: 1px 6px;
        font-weight: 600;
        font-size: 10pt;
    }
    QLineEdit#reqNameEdit:hover { border-color: %BORDER_SOFT%; }
    QLineEdit#reqNameEdit:focus { background: %SURFACE%; border-color: %ACC%; }
    QLabel[tone="ok"]     { color: %OK%; }
    QLabel[tone="warn"]   { color: %WARN%; }
    QLabel[tone="error"]  { color: %ERR%; }
    QLabel[tone="dim"]    { color: %TEXT_DIM%; }
    QLabel[tone="accent"] { color: %ACC%; }
    QLabel[pill="status"] {
        border: 1px solid %BORDER%;
        border-radius: 10px;
        padding: 2px 9px;
        font-weight: 700;
        font-size: 11px;
    }
    QLabel[pill="status"][tone="ok"]     { color: %OK%;   border-color: %OK%; }
    QLabel[pill="status"][tone="warn"]   { color: %WARN%; border-color: %WARN%; }
    QLabel[pill="status"][tone="error"]  { color: %ERR%;  border-color: %ERR%; }
    QLabel[pill="status"][tone="dim"]    { color: %TEXT_DIM%; border-color: %BORDER%; }
    QLabel[pill="status"][tone="accent"] { color: %ACC%;  border-color: %ACC%; }
    QLabel[pill="meta"] {
        color: %TEXT%;
        background: %SURFACE%;
        border: 1px solid %BORDER_SOFT%;
        border-radius: 10px;
        padding: 2px 8px;
        font-size: 11px;
        font-weight: 600;
    }
    QPushButton#toneBtn[tone="ok"],    QPushButton#flat[tone="ok"]    { color: %OK%;  font-weight: 600; }
    QPushButton#toneBtn[tone="error"], QPushButton#flat[tone="error"] { color: %ERR%; font-weight: 600; }
    QPushButton#toneBtn[tone="dim"],   QPushButton#flat[tone="dim"]   { color: %TEXT_DIM%; }
    QLabel#respStatus { font-weight: bold; font-size: 12px; }
    QLineEdit[invalid="true"], QComboBox[invalid="true"], QTextEdit[invalid="true"], QPlainTextEdit[invalid="true"], QWidget#urlPill[invalid="true"] {
        border: 1px solid %ERR%;
    }
    QLineEdit[invalid="true"]:focus, QComboBox[invalid="true"]:focus, QTextEdit[invalid="true"]:focus, QPlainTextEdit[invalid="true"]:focus {
        border: 1px solid %ERR%;
    }
    )QSS");

    qss.replace(QStringLiteral("%TEXT_DIM%"), c["text_dim"]);
    qss.replace(QStringLiteral("%MODE%"), dark ? QStringLiteral("dark") : QStringLiteral("light"));
    qss.replace(QStringLiteral("%TEXT%"), c["text"]);
    qss.replace(QStringLiteral("%BG%"), c["bg"]);
    qss.replace(QStringLiteral("%SURFACE_RAISED%"), c["surface_raised"]);
    qss.replace(QStringLiteral("%SURFACE_ALT%"), c["surface_alt"]);
    qss.replace(QStringLiteral("%SURFACE%"), c["surface"]);
    qss.replace(QStringLiteral("%BORDER_SOFT%"), c["border_soft"]);
    qss.replace(QStringLiteral("%BORDER%"), c["border"]);
    qss.replace(QStringLiteral("%ACC_TEXT%"), c["accent_text"]);
    qss.replace(QStringLiteral("%ACC_SOFT%"), c["accent_soft"]);
    qss.replace(QStringLiteral("%ACC_HOVER%"), c["accent_hover"]);
    qss.replace(QStringLiteral("%ACC_PRESS%"), c["accent_pressed"]);
    qss.replace(QStringLiteral("%ACC%"), c["accent"]);
    qss.replace(QStringLiteral("%SEL%"), c["selection"]);
    qss.replace(QStringLiteral("%ERR_HOVER%"), dangerHover);
    qss.replace(QStringLiteral("%ERR_PRESS%"), dangerPress);
    qss.replace(QStringLiteral("%ERR%"), c["error"]);
    qss.replace(QStringLiteral("%OK%"), c["ok"]);
    qss.replace(QStringLiteral("%WARN%"), c["warn"]);
    return qss;
}

void apply(QApplication* app, bool dark, int fontSize,
           const QString& accent, const QString& density,
           const QString& uiFamily, const QString& monoFamily) {
    if (accentNames().contains(accent)) g_accent = accent;
    if (densityNames().contains(density)) g_density = density;
    if (!monoFamily.isNull()) g_monoFamily = monoFamily;
    g_dark = dark;
#ifdef Q_OS_WIN
    applyUxThemeDarkMode(nullptr, dark);
#endif

    static bool styleInstalled = false;
    if (!styleInstalled) {
        app->setStyle(new WindowsStockStyle());
        styleInstalled = true;
    }
    app->setPalette(buildPalette(colors(dark ? 1 : 0)));
    app->setStyleSheet(stylesheet(dark));
    app->setFont(uiFont(fontSize, uiFamily));
}

bool applySettings(QApplication* app, const core::OrderedJson& settings) {
    const bool dark = resolveDark(core::jStr(settings, "theme", QStringLiteral("dark")));
    apply(app, dark,
          core::jInt(settings, "font_size", 10),
          core::jStr(settings, "accent", QStringLiteral("blue")),
          core::jStr(settings, "density", QStringLiteral("normal")),
          core::jStr(settings, "ui_font"),
          core::jStr(settings, "mono_font"));
    return dark;
}

void applyNativeWindowStyle(QWidget* window, bool dark, bool micaBackdrop) {
#ifdef Q_OS_WIN
    if (!window) return;
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    // 1. Force Windows 10/11 uxtheme app & window dark mode so INACTIVE title bars stay dark too!
    applyUxThemeDarkMode(hwnd, dark);

    // 2. Sync title bar dark/light mode (Win10 1809+ / Win11)
    const int build = windowsBuildNumber();
    BOOL useDark = dark ? TRUE : FALSE;
    const DWORD kImmersiveDark = (build >= 18985 || build == 0) ? 20 : 19;
    if (FAILED(DwmSetWindowAttribute(hwnd, kImmersiveDark, &useDark, sizeof(useDark)))) {
        const DWORD fallbackAttr = (kImmersiveDark == 20) ? 19 : 20;
        DwmSetWindowAttribute(hwnd, fallbackAttr, &useDark, sizeof(useDark));
    }

    // 2. Windows 11-only DWM attributes (corners, border, caption color, text color, Mica)
    if (build >= 22000) {
        DWORD cornerPref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref, sizeof(cornerPref));

        const auto c = colors(dark ? 1 : 0);
        auto toColorRef = [](const QString& hex) -> COLORREF {
            const QColor qc(hex);
            return RGB(qc.red(), qc.green(), qc.blue());
        };
        COLORREF borderCol = toColorRef(c["border"]);
        COLORREF captionCol = toColorRef(c["bg"]);
        COLORREF textCol = toColorRef(c["text"]);
        DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderCol, sizeof(borderCol));
        DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &captionCol, sizeof(captionCol));
        DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &textCol, sizeof(textCol));

        if (micaBackdrop && build >= 22621) {
            DWORD backdrop = 2; // DWMSBT_MAINWINDOW (Mica)
            DwmSetWindowAttribute(hwnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &backdrop, sizeof(backdrop));
        }
    }

    // 3. Force immediate non-client title bar repaint on BOTH Windows 10 and Windows 11!
    // On Win10, toggling DWMWA_USE_IMMERSIVE_DARK_MODE doesn't redraw the active caption until WM_NCACTIVATE flips.
    if (IsWindowVisible(hwnd)) {
        const BOOL isActive = (GetActiveWindow() == hwnd);
        SendMessageW(hwnd, WM_NCACTIVATE, isActive ? FALSE : TRUE, 0);
        SendMessageW(hwnd, WM_NCACTIVATE, isActive ? TRUE : FALSE, 0);
    }
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    DwmFlush();
#else
    Q_UNUSED(window);
    Q_UNUSED(dark);
    Q_UNUSED(micaBackdrop);
#endif
}

} // namespace ui::theme
