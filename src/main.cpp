#include "cli/cli_runner.hpp"
#include "core/models.hpp"
#include "ui/icon.hpp"
#include "ui/loading_overlay.hpp"
#include "ui/main_window.hpp"
#include "ui/theme.hpp"

#include <QApplication>
#include <QGuiApplication>
#include <QStyleHints>

#ifdef Q_OS_WIN
#include <objbase.h>
#endif

int main(int argc, char* argv[]) {
    if (cli::hasCliArgs(argc, argv)) {
        return cli::runCli(argc, argv);
    }
#ifdef Q_OS_WIN
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui::claimWindowsTaskbarIdentity();
#endif
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    app.setApplicationName(QString::fromLatin1(ui::kAppName));
    app.setApplicationVersion(QString::fromLatin1(ui::kAppVersion));
    app.setOrganizationName(QStringLiteral("API Tester"));
    // Do NOT call app.setWindowIcon() — keep the app icon exclusively on MainWindow,
    // never on QMessageBox / QInputDialog / QFileDialog / dialogs / subwindows!

    core::Storage storage;
    core::OrderedJson settings = storage.loadSettings();
    ui::theme::applySettings(&app, settings);

    ui::MainWindow window(&storage);
    ui::installNoIconSubWindowFilter(&app, &window);

    QObject::connect(app.styleHints(), &QStyleHints::colorSchemeChanged, &app, [&app, &storage, &window]() {
        const auto s = storage.loadSettings();
        if (core::jStr(s, "theme") == QLatin1String("system")) {
            ui::theme::applySettings(&app, s);
        }
        // Smart adaptive icon follows Windows Light/Dark mode live
        ui::applyIcon(&window);
    });

    window.show();
    auto* loader = new ui::LoadingOverlay(&window, ui::theme::isDark());
    loader->finish(450);
    const int rc = app.exec();

#ifdef Q_OS_WIN
    CoUninitialize();
#endif
    return rc;
}
