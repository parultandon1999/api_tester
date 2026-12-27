#include "ui/main_window.hpp"
#include "core/docs_exporter.hpp"
#include "core/importers.hpp"
#include "ui/cookie_dialog.hpp"
#include "ui/env_dialog.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/global_search.hpp"
#include "ui/grpc_tab.hpp"
#include "ui/icon.hpp"
#include "ui/jwt_dialog.hpp"
#include "ui/load_test_dialog.hpp"
#include "ui/mock_server_dialog.hpp"
#include "ui/monitor_dialog.hpp"
#include "ui/mqtt_tab.hpp"
#include "ui/openapi_editor_dialog.hpp"
#include "ui/request_compare_dialog.hpp"
#include "ui/runner_dialog.hpp"
#include "ui/settings_dialog.hpp"
#include "ui/shortcut_overlay.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"
#include "ui/dialogs.hpp"

#include <QApplication>
#include <QAbstractNativeEventFilter>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QTabBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QPainter>

#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#endif

namespace ui {

#ifdef Q_OS_WIN
namespace {

// Returns the Win32 HT* code for a physical screen coordinate on MainWindow.
// Returns 0 if not on a resize edge/corner or title bar drag region.
LRESULT computeMainWindowHitTest(HWND mainHwnd, QWidget* mainWin, QWidget* titleBar,
                                 const QList<QWidget*>& captionBtns, LONG gx, LONG gy) {
    RECT wr{};
    GetWindowRect(mainHwnd, &wr);
    if (!IsZoomed(mainHwnd)) {
        const int sysX = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
        const int sysY = GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
        const int bx = qMax(8, sysX);
        const int by = qMax(8, sysY);
        const int cx = qMax(16, bx * 2);
        const int cy = qMax(16, by * 2);
        const bool inTopCornerY = gy >= wr.top && gy < wr.top + cy;
        const bool inBotCornerY = gy <= wr.bottom && gy > wr.bottom - cy;
        const bool inLeftCornerX = gx >= wr.left && gx < wr.left + cx;
        const bool inRightCornerX = gx <= wr.right && gx > wr.right - cx;
        const bool onTopEdge = gy >= wr.top && gy < wr.top + by;
        const bool onBotEdge = gy <= wr.bottom && gy > wr.bottom - by;
        const bool onLeftEdge = gx >= wr.left && gx < wr.left + bx;
        const bool onRightEdge = gx <= wr.right && gx > wr.right - bx;

        if (onTopEdge && inLeftCornerX)   return HTTOPLEFT;
        if (onTopEdge && inRightCornerX)  return HTTOPRIGHT;
        if (onBotEdge && inLeftCornerX)   return HTBOTTOMLEFT;
        if (onBotEdge && inRightCornerX)  return HTBOTTOMRIGHT;
        if (inTopCornerY && onLeftEdge)   return HTTOPLEFT;
        if (inTopCornerY && onRightEdge)  return HTTOPRIGHT;
        if (inBotCornerY && onLeftEdge)   return HTBOTTOMLEFT;
        if (inBotCornerY && onRightEdge)  return HTBOTTOMRIGHT;
        if (onLeftEdge)  return HTLEFT;
        if (onRightEdge) return HTRIGHT;
        if (onTopEdge)   return HTTOP;
        if (onBotEdge)   return HTBOTTOM;
    }

    if (titleBar) {
        POINT clientPt{gx, gy};
        ScreenToClient(mainHwnd, &clientPt);
        const double dpr = qMax(1.0, mainWin->devicePixelRatioF());
        int lx = qRound(clientPt.x / dpr);
        int ly = qRound(clientPt.y / dpr);
        // Fitts's Law when maximized: clamp outer screen edge/corner pixels right onto the
        // title bar & Close button so slamming the cursor to top-right NEVER leaves the X!
        if (IsZoomed(mainHwnd)) {
            lx = qBound(0, lx, qMax(0, mainWin->width() - 1));
            ly = qBound(0, ly, qMax(0, mainWin->height() - 1));
        }
        const QPoint barLocal = titleBar->mapFrom(mainWin, QPoint(lx, ly));
        if (titleBar->rect().contains(barLocal)) {
            QWidget* hit = titleBar->childAt(barLocal);
            for (QWidget* btn : captionBtns) {
                if (btn && (hit == btn || (hit && btn->isAncestorOf(hit)))) {
                    return HTCLIENT;
                }
            }
            return HTCAPTION;
        }
    }
    return 0;
}

class MainWindowNcFilter final : public QAbstractNativeEventFilter {
public:
    MainWindowNcFilter(QWidget* mainWin, QWidget* titleBar, QList<QWidget*> captionBtns)
        : m_mainWin(mainWin), m_titleBar(titleBar), m_captionBtns(std::move(captionBtns)) {}

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override {
        if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG") return false;
        auto* msg = static_cast<MSG*>(message);
        if (!m_mainWin || !m_mainWin->isVisible()) return false;

        const bool isNcHit = (msg->message == WM_NCHITTEST);
        const bool isMouse = (msg->message == WM_MOUSEMOVE ||
                              msg->message == WM_LBUTTONDOWN ||
                              msg->message == WM_LBUTTONUP);
        if (!isNcHit && !isMouse) return false;

        HWND mainHwnd = reinterpret_cast<HWND>(m_mainWin->internalWinId());
        if (!mainHwnd) return false;
        const bool isMain = (msg->hwnd == mainHwnd);
        const bool isDesc = !isMain && IsChild(mainHwnd, msg->hwnd);
        if (!isMain && !isDesc) return false;

        // When maximized at fractional DPI (e.g. 125%/150%), Qt maps the very last physical
        // column (x == clientRight - 1) right past m_btnTitleClose's right edge, dropping hover/click!
        // Clamp WM_MOUSEMOVE/LBUTTONDOWN/LBUTTONUP inside the maximized title-bar height by 2px
        // without changing the Close button's 46x32 visual size at all.
        if (isMouse && IsZoomed(mainHwnd) && m_titleBar) {
            RECT cr{};
            GetClientRect(msg->hwnd, &cr);
            const double dpr = qMax(1.0, m_mainWin->devicePixelRatioF());
            const int barHPhys = qRound(m_titleBar->height() * dpr);
            const int cx = GET_X_LPARAM(msg->lParam);
            const int cy = GET_Y_LPARAM(msg->lParam);
            POINT topLeft{0, 0};
            ClientToScreen(msg->hwnd, &topLeft);
            POINT mainTopLeft{0, 0};
            ClientToScreen(mainHwnd, &mainTopLeft);
            const int relY = (topLeft.y + cy) - mainTopLeft.y;
            if (relY >= 0 && relY < barHPhys && cx >= cr.right - 2 && cr.right >= 4) {
                const int clampedX = cr.right - 2;
                const int clampedY = qMax(0, cy);
                msg->lParam = MAKELPARAM(clampedX, clampedY);
            }
            return false;
        }
        if (!isNcHit) return false;

        const LONG gx = GET_X_LPARAM(msg->lParam);
        const LONG gy = GET_Y_LPARAM(msg->lParam);
        const LRESULT ht = computeMainWindowHitTest(mainHwnd, m_mainWin, m_titleBar, m_captionBtns, gx, gy);
        if (isDesc) {
            // Forward resize edges/corners & title-bar drag straight from Qt's WA_NativeWindow
            // child HWNDs (centralWidget / statusBar) up to MainWindow!
            if (ht != 0 && ht != HTCLIENT) {
                *result = HTTRANSPARENT;
                return true;
            }
            return false;
        }
        if (ht != 0) {
            *result = ht;
            return true;
        }
        return false;
    }

private:
    QPointer<QWidget> m_mainWin;
    QPointer<QWidget> m_titleBar;
    QList<QWidget*> m_captionBtns;
};

} // namespace
#endif

MainWindow::MainWindow(core::Storage* storage, QWidget* parent)
    : QMainWindow(parent), m_storage(storage), m_monitors(&m_engine, this) {
    m_settings = m_storage->loadSettings();
    m_storage->setBackupEnabled(core::jBool(m_settings, "backup_on_save", true));
    m_dark = theme::resolveDark(core::jStr(m_settings, "theme", QStringLiteral("dark")));
    m_browserState = m_storage->loadBrowser();

    setWindowTitle(QString::fromLatin1(kAppName));
    setProperty("hasCustomTitleBar", true);
    applyIcon(this);
    setAcceptDrops(true);
    {
        int w = 1440, h = 860;
        if (QScreen* sc = QGuiApplication::primaryScreen()) {
            const QRect avail = sc->availableGeometry();
            if (avail.isValid()) {
                w = qMin(w, avail.width() - 40);
                h = qMin(h, avail.height() - 60);
            }
        }
        resize(w, h);
    }
    setMinimumSize(760, 500);

    buildUi();
    buildMenu();
    buildToolbar();
    loadData();
    restoreSession();

    m_monitors.setDataDir(m_storage->dataDir());
    m_monitors.setProviders(
        [this]() { return m_sidebar->collections(); },
        [this](const QString& envId) -> QMap<QString, QString> {
            if (envId.isEmpty()) return m_sidebar->activeEnvMap();
            for (const auto& e : m_sidebar->environments()) {
                if (e.id == envId) return e.asMap();
            }
            return {};
        },
        [this]() { return core::kvToMap(m_globals); });
    connect(&m_monitors, &core::MonitorScheduler::jobFinished, this,
            [this](const QString&, const QString& name, const core::MonitorRunLog& log) {
                if (log.ok()) Toast::success(this, QStringLiteral("Monitor \"%1\" passed (%2)").arg(name, log.summary));
                else Toast::warning(this, QStringLiteral("Monitor \"%1\" failed (%2)").arg(name, log.summary));
            });
    m_monitors.load();
    m_monitors.start();

    const QString geoB64 = core::jStr(m_settings, "window_geometry");
    if (!geoB64.isEmpty()) restoreGeometry(QByteArray::fromBase64(geoB64.toLatin1()));
    if (m_settings.contains("splitter_sizes") && m_settings["splitter_sizes"].is_array() && m_settings["splitter_sizes"].size() == 2 && m_splitter) {
        m_splitter->setSizes({m_settings["splitter_sizes"][0].get<int>(), m_settings["splitter_sizes"][1].get<int>()});
    }
    if (core::jBool(m_settings, "window_maximized", false)) showMaximized();
    updateResponsiveLayout();

#ifdef Q_OS_WIN
    // Install global native WM_NCHITTEST filter so Qt WA_NativeWindow child HWNDs
    // (caused by embedded WebTab) forward edge/corner resize and title-bar drag to MainWindow!
    m_ncFilter = new MainWindowNcFilter(this, m_titleBar, {m_btnTitleTheme, m_btnTitleMin, m_btnTitleMax, m_btnTitleClose});
    qApp->installNativeEventFilter(m_ncFilter);
#endif

    m_flushTimer = new QTimer(this);
    m_flushTimer->setInterval(5000);
    connect(m_flushTimer, &QTimer::timeout, this, &MainWindow::flushDirtyState);
    m_flushTimer->start();
}

MainWindow::~MainWindow() {
    if (m_ncFilter) {
        if (qApp) qApp->removeNativeEventFilter(m_ncFilter);
        delete m_ncFilter;
        m_ncFilter = nullptr;
    }
}

void MainWindow::buildUi() {
    m_sidebar = new Sidebar(this, m_dark);
    connect(m_sidebar, &Sidebar::openRequest, this, &MainWindow::openRequest);
    connect(m_sidebar, &Sidebar::openHistory, this, &MainWindow::openHistoryEntry);
    connect(m_sidebar, &Sidebar::envChanged, this, [this](const QString& name) {
        m_lblEnv->setText(name.isEmpty() ? QStringLiteral("No environment") : (QStringLiteral("env: ") + name));
        const auto envMap = m_sidebar->activeEnvMap();
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) rt->setEnvironment(envMap);
        }
        if (!m_sidebar->environments().isEmpty()) m_storage->saveEnvironments(m_sidebar->environments());
    });
    connect(m_sidebar, &Sidebar::collectionsChanged, this, &MainWindow::saveCollections);
    connect(m_sidebar, &Sidebar::runRequested, this, &MainWindow::runItems);
    connect(m_sidebar, &Sidebar::editEnvironments, this, &MainWindow::manageEnvironments);
    connect(m_sidebar, &Sidebar::importRequested, this, &MainWindow::importCollection);
    connect(m_sidebar, &Sidebar::exportRequested, this, [this](const QString& cid) { exportCollection(cid); });
    connect(m_sidebar, &Sidebar::exportDocsRequested, this, [this](const QString& cid) { exportCollectionDocs(cid); });
    connect(m_sidebar, &Sidebar::openCollectionOverview, this, &MainWindow::openCollectionOverview);
    connect(m_sidebar, &Sidebar::openMockServerRequested, this, &MainWindow::openMockServer);
    connect(m_sidebar, &Sidebar::openTrashRequested, this, &MainWindow::openTrashDialog);
    connect(m_sidebar, &Sidebar::itemTrashed, this, [this](const core::TrashItem& ti) {
        m_trash.prepend(ti);
        while (m_trash.size() > 100) m_trash.removeLast();
        m_storage->saveTrash(m_trash);
        updateTrashBadges();
        Toast::info(this, QStringLiteral("Moved \"%1\" to Trash").arg(ti.name));
    });
    connect(m_sidebar, &Sidebar::clearHistoryRequested, this, &MainWindow::clearHistory);
    m_mockServer.setRoutes(core::MockServer::loadRoutes());
    connect(&m_mockServer, &core::MockServer::stateChanged, this, &MainWindow::updateMockBadges);
    connect(&m_workspaces, &core::WorkspaceManager::externalFilesChanged, this, [this]() {
        if (m_workspaces.activeIndex() > 0) reloadFromActiveWorkspace(true);
    });

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("mainTabs"));
    m_tabs->setTabsClosable(false); // Crisp Fluent vector close buttons on each tab
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->tabBar()->setExpanding(false);
    m_tabs->tabBar()->setDrawBase(false);
    {
        const QString tp = core::jStr(m_settings, "tab_position", QStringLiteral("top")).toLower();
        if (tp == QLatin1String("bottom")) m_tabs->setTabPosition(QTabWidget::South);
        else if (tp == QLatin1String("left")) m_tabs->setTabPosition(QTabWidget::West);
        else if (tp == QLatin1String("right")) m_tabs->setTabPosition(QTabWidget::East);
        else m_tabs->setTabPosition(QTabWidget::North);
    }
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int idx) {
        QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
        if (!m_navigatingHist && idx >= 0) recordTabHistory(m_tabs->widget(idx));
    });
    connect(m_tabs->tabBar(), &QTabBar::tabMoved, this, [this](int, int) { QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition); });
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs, &QWidget::customContextMenuRequested, this, &MainWindow::showTabMenu);
    m_tabs->installEventFilter(this);
    m_tabs->tabBar()->installEventFilter(this);

    // Inline "+" button sits directly after the last tab (Postman / browser style)
    m_btnTabPlus = new QToolButton(m_tabs);
    m_btnTabPlus->setObjectName(QStringLiteral("tabPlusBtn"));
    m_btnTabPlus->setIcon(fluentIcon(QStringLiteral("plus"), m_dark, 14));
    m_btnTabPlus->setIconSize(QSize(14, 14));
    m_btnTabPlus->setFixedSize(26, 26);
    m_btnTabPlus->setToolTip(QStringLiteral("New Request Tab (Ctrl+T)"));
    connect(m_btnTabPlus, &QToolButton::clicked, this, [this]() { newRequestTab(); });

    // Far-right corner: clearly separated labeled Layout toggle
    auto* cornerBox = new QWidget(m_tabs);
    cornerBox->setObjectName(QStringLiteral("tabCornerRight"));
    auto* cornerLay = new QHBoxLayout(cornerBox);
    cornerLay->setContentsMargins(6, 4, 8, 4);
    cornerLay->setSpacing(4);
    m_btnTabLayout = new QPushButton(cornerBox);
    m_btnTabLayout->setObjectName(QStringLiteral("tabLayoutBtn"));
    m_btnTabLayout->setIcon(fluentIcon(QStringLiteral("layout"), m_dark, 14));
    m_btnTabLayout->setIconSize(QSize(14, 14));
    m_btnTabLayout->setFixedHeight(26);
    m_btnTabLayout->setToolTip(QStringLiteral("Toggle Side-by-Side / Top-Bottom Layout (Ctrl+Shift+L)"));
    connect(m_btnTabLayout, &QPushButton::clicked, this, &MainWindow::toggleSplitLayout);
    cornerLay->addWidget(m_btnTabLayout);
    m_tabs->setCornerWidget(cornerBox, Qt::TopRightCorner);
    updateLayoutButtonText();
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);

    m_console = new ConsoleDrawer(this, m_dark);
    m_console->setVisible(false);
    connect(m_console, &ConsoleDrawer::closeRequested, this, [this]() { m_console->hide(); });
    connect(m_console, &ConsoleDrawer::countsChanged, this, [this](int total, int errors) {
        if (!m_btnBarConsole) return;
        m_btnBarConsole->setText(errors > 0
            ? QStringLiteral("Console (%1 · %2 err)").arg(total).arg(errors)
            : (total > 0 ? QStringLiteral("Console (%1)").arg(total) : QStringLiteral("Console")));
        m_btnBarConsole->setProperty("tone", errors > 0 ? QVariant(QStringLiteral("error")) : QVariant());
        m_btnBarConsole->style()->unpolish(m_btnBarConsole);
        m_btnBarConsole->style()->polish(m_btnBarConsole);
    });

    m_workSplit = new QSplitter(Qt::Vertical, this);
    m_workSplit->addWidget(m_tabs);
    m_workSplit->addWidget(m_console);
    m_workSplit->setStretchFactor(0, 1);
    m_workSplit->setSizes({700, 220});

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->addWidget(m_sidebar);
    m_splitter->addWidget(m_workSplit);
    m_splitter->setCollapsible(0, true);
    m_splitter->setCollapsible(1, false);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({290, 1146});

    // Outer shell: custom title bar (with theme button beside minimize) + 1px hairline + slim top header + workspace
    auto* outer = new QWidget(this);
    auto* outerLay = new QVBoxLayout(outer);
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    m_titleBar = buildTitleBar();
    outerLay->addWidget(m_titleBar);

    auto* titleLine = new QWidget(outer);
    titleLine->setObjectName(QStringLiteral("titleBarHairline"));
    titleLine->setAttribute(Qt::WA_StyledBackground, true);
    titleLine->setFixedHeight(1);
    outerLay->addWidget(titleLine);

    m_appHeader = buildTopHeader();
    outerLay->addWidget(m_appHeader);

    auto* shell = new QWidget(outer);
    auto* shellLay = new QHBoxLayout(shell);
    shellLay->setContentsMargins(0, 0, 0, 0);
    shellLay->setSpacing(0);
    m_navRail = buildNavRail();
    shellLay->addWidget(m_navRail);
    shellLay->addWidget(m_splitter, 1);
    outerLay->addWidget(shell, 1);
    setCentralWidget(outer);

    m_runnerDock = new QDockWidget(QStringLiteral("Web Runner"), this);
    m_runnerDock->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::RightDockWidgetArea);
    m_runnerEmbed = new WebRunnerEmbed(m_runnerDock, core::jStr(m_settings, "web_runner_home", QStringLiteral("http://localhost:3000")), m_dark, m_settings);
    connect(m_runnerEmbed, &WebRunnerEmbed::detachRequested, this, &MainWindow::openWebRunner);
    m_runnerDock->setWidget(m_runnerEmbed);
    addDockWidget(Qt::BottomDockWidgetArea, m_runnerDock);
    m_runnerDock->hide();

    // Docked Postman-style bottom utility bar
    auto* bar = statusBar();
    bar->setContentsMargins(4, 0, 6, 0);
    m_btnBarConsole = new QPushButton(QStringLiteral("Console"), bar);
    m_btnBarConsole->setObjectName(QStringLiteral("flat"));
    m_btnBarConsole->setFixedHeight(22);
    m_btnBarConsole->setToolTip(QStringLiteral("Toggle global Console & Wire Log drawer (Ctrl+Alt+C)"));
    connect(m_btnBarConsole, &QPushButton::clicked, this, &MainWindow::toggleConsoleDrawer);
    bar->addWidget(m_btnBarConsole);

    m_btnBarTrash = new QPushButton(QStringLiteral("Trash"), bar);
    m_btnBarTrash->setObjectName(QStringLiteral("flat"));
    m_btnBarTrash->setFixedHeight(22);
    m_btnBarTrash->setToolTip(QStringLiteral("View & restore deleted items"));
    connect(m_btnBarTrash, &QPushButton::clicked, this, &MainWindow::openTrashDialog);
    bar->addWidget(m_btnBarTrash);

    m_lblStatus = new QLabel(QStringLiteral("Ready"), bar);
    bar->addWidget(m_lblStatus, 1);

    m_btnBarMock = new QPushButton(QStringLiteral("● Mock"), bar);
    m_btnBarMock->setObjectName(QStringLiteral("flat"));
    m_btnBarMock->setFixedHeight(22);
    m_btnBarMock->setToolTip(QStringLiteral("Open Local Mock Server (Ctrl+Shift+M)"));
    connect(m_btnBarMock, &QPushButton::clicked, this, &MainWindow::openMockServer);
    bar->addPermanentWidget(m_btnBarMock);

    auto* btnBarGlobals = new QPushButton(QStringLiteral("Globals"), bar);
    btnBarGlobals->setObjectName(QStringLiteral("flat"));
    btnBarGlobals->setFixedHeight(22);
    connect(btnBarGlobals, &QPushButton::clicked, this, &MainWindow::manageEnvironments);
    bar->addPermanentWidget(btnBarGlobals);

    auto* btnBarCookies = new QPushButton(QStringLiteral("Cookies"), bar);
    btnBarCookies->setObjectName(QStringLiteral("flat"));
    btnBarCookies->setFixedHeight(22);
    connect(btnBarCookies, &QPushButton::clicked, this, &MainWindow::manageCookies);
    bar->addPermanentWidget(btnBarCookies);

    m_lblEnv = new QLabel(QStringLiteral("No environment"), bar);
    bar->addPermanentWidget(m_lblEnv);
    m_lblCounts = new QLabel(bar);
    bar->addPermanentWidget(m_lblCounts);
    bar->setVisible(core::jBool(m_settings, "show_statusbar", true));
    updateMockBadges(false, 4010);
}

QWidget* MainWindow::buildTitleBar() {
    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("customTitleBar"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setFixedHeight(32);

    auto* hl = new QHBoxLayout(bar);
    hl->setContentsMargins(10, 0, 0, 0);
    hl->setSpacing(0);

    m_lblTitleIcon = new QLabel(bar);
    m_lblTitleIcon->setFixedSize(18, 18);
    m_lblTitleIcon->setPixmap(appIcon().pixmap(18, 18));
    m_lblTitleIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
    hl->addWidget(m_lblTitleIcon);
    hl->addSpacing(8);

    auto* lblTitle = new QLabel(QString::fromLatin1(kAppName), bar);
    lblTitle->setObjectName(QStringLiteral("titleBarText"));
    lblTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
    hl->addWidget(lblTitle);

    hl->addStretch(1);

    // Theme toggle button positioned directly on the title bar right beside Minimize!
    m_btnTitleTheme = new QPushButton(bar);
    m_btnTitleTheme->setObjectName(QStringLiteral("titleBarBtn"));
    m_btnTitleTheme->setFixedSize(38, 32);
    m_btnTitleTheme->setCursor(Qt::PointingHandCursor);
    m_btnTitleTheme->setToolTip(QStringLiteral("Toggle Light / Dark theme (Ctrl+Shift+D)"));
    connect(m_btnTitleTheme, &QPushButton::clicked, this, [this]() {
        if (m_actTheme) { m_actTheme->setChecked(!m_actTheme->isChecked()); toggleTheme(); }
    });
    hl->addWidget(m_btnTitleTheme);

    m_btnTitleMin = new QPushButton(bar);
    m_btnTitleMin->setObjectName(QStringLiteral("titleBarBtn"));
    m_btnTitleMin->setFixedSize(46, 32);
    m_btnTitleMin->setToolTip(QStringLiteral("Minimize"));
    connect(m_btnTitleMin, &QPushButton::clicked, this, &QWidget::showMinimized);
    hl->addWidget(m_btnTitleMin);

    m_btnTitleMax = new QPushButton(bar);
    m_btnTitleMax->setObjectName(QStringLiteral("titleBarBtn"));
    m_btnTitleMax->setFixedSize(46, 32);
    m_btnTitleMax->setToolTip(QStringLiteral("Maximize"));
    connect(m_btnTitleMax, &QPushButton::clicked, this, [this]() {
        if (isMaximized()) showNormal(); else showMaximized();
    });
    hl->addWidget(m_btnTitleMax);

    m_btnTitleClose = new QPushButton(bar);
    m_btnTitleClose->setObjectName(QStringLiteral("titleBarClose"));
    m_btnTitleClose->setFixedSize(46, 32);
    m_btnTitleClose->setToolTip(QStringLiteral("Close"));
    m_btnTitleClose->installEventFilter(this);
    connect(m_btnTitleClose, &QPushButton::clicked, this, &QWidget::close);
    hl->addWidget(m_btnTitleClose);

    updateTitleBarIcons();
    return bar;
}

void MainWindow::updateTitleBarIcons() {
    auto mkCapIcon = [this](int kind, bool whiteOverride = false) -> QIcon {
        QIcon icon;
        const QColor col = whiteOverride ? QColor(Qt::white)
                                         : QColor(theme::colors(m_dark ? 1 : 0)["text"]);
        for (int dpr : {1, 2}) {
            const int sz = 12 * dpr;
            QPixmap pm(sz, sz);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, false);
            p.scale(dpr, dpr);
            QPen pen(col, 1.0);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            if (kind == 0) { // Minimize
                p.drawLine(1, 6, 10, 6);
            } else if (kind == 1) { // Maximize
                p.drawRect(QRect(1, 1, 9, 9));
            } else if (kind == 2) { // Restore
                p.drawRect(QRect(3, 1, 7, 7));
                p.fillRect(QRect(1, 3, 7, 7), Qt::transparent);
                p.drawRect(QRect(1, 3, 7, 7));
            } else { // Close
                p.setRenderHint(QPainter::Antialiasing, true);
                p.drawLine(QPointF(1.5, 1.5), QPointF(10.5, 10.5));
                p.drawLine(QPointF(10.5, 1.5), QPointF(1.5, 10.5));
            }
            p.end();
            pm.setDevicePixelRatio(dpr);
            icon.addPixmap(pm);
        }
        return icon;
    };

    if (m_btnTitleTheme) {
        m_btnTitleTheme->setIcon(fluentIcon(m_dark ? QStringLiteral("sun") : QStringLiteral("moon"), m_dark, 14));
        m_btnTitleTheme->setIconSize(QSize(14, 14));
    }
    if (m_btnTitleMin) {
        m_btnTitleMin->setIcon(mkCapIcon(0));
        m_btnTitleMin->setIconSize(QSize(12, 12));
    }
    if (m_btnTitleMax) {
        m_btnTitleMax->setIcon(mkCapIcon(isMaximized() ? 2 : 1));
        m_btnTitleMax->setIconSize(QSize(12, 12));
        m_btnTitleMax->setToolTip(isMaximized() ? QStringLiteral("Restore Down") : QStringLiteral("Maximize"));
    }
    if (m_btnTitleClose) {
        m_btnTitleClose->setIcon(mkCapIcon(3, m_btnTitleClose->underMouse()));
        m_btnTitleClose->setIconSize(QSize(12, 12));
    }
}

void MainWindow::updateResponsiveLayout() {
    const int w = width();
    const bool compact = w < 1140;
    const bool tight = w < 980;
    const bool mini = w < 880;

    if (m_lblHdrSearchKey) m_lblHdrSearchKey->setVisible(!compact);
    if (m_lblHdrSearchText) {
        m_lblHdrSearchText->setText(compact ? QStringLiteral("Search…")
                                            : QStringLiteral("Search requests and collections…"));
    }
    if (m_lblHdrEnv) m_lblHdrEnv->setVisible(!tight);
    if (m_btnHistBack) m_btnHistBack->setVisible(!mini);
    if (m_btnHistFwd) m_btnHistFwd->setVisible(!mini);
    if (m_cmbWorkspace) m_cmbWorkspace->setMaximumWidth(mini ? 105 : 160);
    if (m_cmbEnv) m_cmbEnv->setMaximumWidth(mini ? 120 : 220);
    if (m_lblCounts) m_lblCounts->setVisible(!tight);
    if (m_lblEnv) m_lblEnv->setVisible(!mini);
    if (m_btnTabLayout) {
        const bool horiz = core::jStr(m_settings, "layout_orientation", QStringLiteral("vertical")) == QLatin1String("horizontal");
        m_btnTabLayout->setText(mini ? QString() : (horiz ? QStringLiteral("Side-by-Side") : QStringLiteral("Top / Bottom")));
    }
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    updateResponsiveLayout();
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
}

void MainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::WindowStateChange) {
        updateTitleBarIcons();
    }
    QMainWindow::changeEvent(event);
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    if (eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") {
        MSG* msg = static_cast<MSG*>(message);
        if (msg->message == WM_NCCALCSIZE && msg->wParam == TRUE) {
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
            if (IsZoomed(msg->hwnd)) {
                const int padX = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                const int padY = GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                params->rgrc[0].left += padX;
                params->rgrc[0].top += padY;
                params->rgrc[0].right -= padX;
                params->rgrc[0].bottom -= padY;
            }
            *result = 0;
            return true;
        }
        if (msg->message == WM_NCHITTEST && m_titleBar) {
            const LONG gx = GET_X_LPARAM(msg->lParam);
            const LONG gy = GET_Y_LPARAM(msg->lParam);
            const LRESULT ht = computeMainWindowHitTest(
                msg->hwnd, this, m_titleBar,
                {m_btnTitleTheme, m_btnTitleMin, m_btnTitleMax, m_btnTitleClose}, gx, gy);
            *result = (ht != 0) ? ht : HTCLIENT;
            return true;
        }
    }
#else
    Q_UNUSED(eventType); Q_UNUSED(message); Q_UNUSED(result);
#endif
    return QMainWindow::nativeEvent(eventType, message, result);
}

QWidget* MainWindow::buildTopHeader() {
    auto* hdr = new QWidget(this);
    hdr->setObjectName(QStringLiteral("appHeader"));
    hdr->setAttribute(Qt::WA_StyledBackground, true);
    hdr->setFixedHeight(44);

    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(8, 0, 10, 0);
    hl->setSpacing(6);

    // Put compact menu options directly in the top bar — NO duplicate app name below the window title bar!
    auto* btnMenu = new QToolButton(hdr);
    btnMenu->setObjectName(QStringLiteral("hdrMenuBtn"));
    btnMenu->setText(QStringLiteral("Menu"));
    btnMenu->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnMenu->setIcon(fluentIcon(QStringLiteral("menu"), m_dark, 15));
    btnMenu->setIconSize(QSize(15, 15));
    btnMenu->setToolTip(QStringLiteral("File, Edit, Request, View, Tools, Help"));
    btnMenu->setPopupMode(QToolButton::InstantPopup);
    btnMenu->setFixedHeight(28);
    hl->addWidget(btnMenu);
    btnMenu->setProperty("isAppMenuBtn", true);

    // Back / Forward tab navigation history buttons (Postman style)
    m_btnHistBack = new QToolButton(hdr);
    m_btnHistBack->setObjectName(QStringLiteral("flat"));
    m_btnHistBack->setIcon(fluentIcon(QStringLiteral("back"), m_dark, 14));
    m_btnHistBack->setFixedSize(26, 26);
    m_btnHistBack->setEnabled(false);
    m_btnHistBack->setToolTip(QStringLiteral("Previous tab (Alt+Left)"));
    connect(m_btnHistBack, &QToolButton::clicked, this, [this]() { navigateHistory(-1); });
    m_btnHistFwd = new QToolButton(hdr);
    m_btnHistFwd->setObjectName(QStringLiteral("flat"));
    m_btnHistFwd->setIcon(fluentIcon(QStringLiteral("forward"), m_dark, 14));
    m_btnHistFwd->setFixedSize(26, 26);
    m_btnHistFwd->setEnabled(false);
    m_btnHistFwd->setToolTip(QStringLiteral("Next tab (Alt+Right)"));
    connect(m_btnHistFwd, &QToolButton::clicked, this, [this]() { navigateHistory(1); });
    hl->addWidget(m_btnHistBack);
    hl->addWidget(m_btnHistFwd);

    hl->addStretch(1);

    // Clean Windows search box with left icon + right-aligned Ctrl+K shortcut hint
    m_searchWrap = new QPushButton(hdr);
    m_searchWrap->setObjectName(QStringLiteral("searchBoxWrap"));
    m_searchWrap->setMinimumWidth(110);
    m_searchWrap->setMaximumWidth(460);
    m_searchWrap->setFixedHeight(28);
    m_searchWrap->setCursor(Qt::PointingHandCursor);
    auto* swLay = new QHBoxLayout(m_searchWrap);
    swLay->setContentsMargins(10, 0, 10, 0);
    swLay->setSpacing(8);
    auto* swIcon = new QLabel(m_searchWrap);
    swIcon->setObjectName(QStringLiteral("hdrSearchIcon"));
    swIcon->setPixmap(fluentIcon(QStringLiteral("search"), m_dark, 13).pixmap(13, 13));
    swIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_lblHdrSearchText = new QLabel(QStringLiteral("Search requests and collections…"), m_searchWrap);
    m_lblHdrSearchText->setObjectName(QStringLiteral("hdrDim"));
    m_lblHdrSearchText->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_lblHdrSearchKey = new QLabel(QStringLiteral("Ctrl+K"), m_searchWrap);
    m_lblHdrSearchKey->setObjectName(QStringLiteral("hdrDimSm"));
    m_lblHdrSearchKey->setAttribute(Qt::WA_TransparentForMouseEvents);
    swLay->addWidget(swIcon);
    swLay->addWidget(m_lblHdrSearchText, 1);
    swLay->addWidget(m_lblHdrSearchKey);
    connect(m_searchWrap, &QPushButton::clicked, this, &MainWindow::openGlobalSearch);
    hl->addWidget(m_searchWrap, 2);

    hl->addStretch(1);

    // Workspace switcher (supports plain-folder Git sync + live file auto-reload!)
    m_cmbWorkspace = new QComboBox(hdr);
    m_cmbWorkspace->setMinimumWidth(84);
    m_cmbWorkspace->setMaximumWidth(160);
    m_cmbWorkspace->setFixedHeight(28);
    m_cmbWorkspace->setToolTip(QStringLiteral("Switch local workspace / Git-synced folder"));
    connect(m_cmbWorkspace, qOverload<int>(&QComboBox::activated), this, [this](int idx) {
        const int count = m_workspaces.workspaces().size();
        if (idx == count) { addFolderWorkspace(); syncHeaderWorkspaces(); }
        else if (idx == count + 1) { syncActiveWorkspaceNow(); syncHeaderWorkspaces(); }
        else if (idx == count + 2) { QDesktopServices::openUrl(QUrl::fromLocalFile(m_workspaces.activeWorkspace().path)); syncHeaderWorkspaces(); }
        else { switchWorkspace(idx); }
    });
    hl->addWidget(m_cmbWorkspace);
    syncHeaderWorkspaces();

    // Environment picker
    m_lblHdrEnv = new QLabel(QStringLiteral("Environment:"), hdr);
    m_lblHdrEnv->setObjectName(QStringLiteral("hdrDim"));
    hl->addWidget(m_lblHdrEnv);
    m_cmbEnv = new QComboBox(hdr);
    m_cmbEnv->setMinimumWidth(96);
    m_cmbEnv->setMaximumWidth(220);
    m_cmbEnv->setFixedHeight(28);
    m_cmbEnv->setToolTip(QStringLiteral("Active environment"));
    connect(m_cmbEnv, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (m_sidebar) m_sidebar->selectEnvironmentIndex(idx);
    });
    hl->addWidget(m_cmbEnv);

    return hdr;
}

void MainWindow::syncHeaderEnvs() {
    if (!m_cmbEnv || !m_sidebar) return;
    m_cmbEnv->blockSignals(true);
    m_cmbEnv->clear();
    m_cmbEnv->addItems(m_sidebar->environmentNames());
    m_cmbEnv->setCurrentIndex(m_sidebar->activeEnvironmentIndex());
    m_cmbEnv->blockSignals(false);
}

QWidget* MainWindow::buildNavRail() {
    auto* rail = new QWidget(this);
    rail->setObjectName(QStringLiteral("navRail"));
    rail->setAttribute(Qt::WA_StyledBackground, true);
    // Slimmer icon-first left rail (48 px, saves horizontal workspace width just like Postman!)
    rail->setFixedWidth(48);
    auto* vl = new QVBoxLayout(rail);
    vl->setContentsMargins(0, 6, 0, 6);
    vl->setSpacing(2);

    auto mkRailBtn = [&](const QString& iconName, const QString& label, const QString& tip, bool checkable, auto fn) -> QToolButton* {
        auto* b = new QToolButton(rail);
        b->setObjectName(QStringLiteral("railBtn"));
        b->setIcon(fluentIcon(iconName, m_dark, 18));
        b->setIconSize(QSize(18, 18));
        b->setFixedSize(48, 40);
        b->setToolTip(label + QStringLiteral(" — ") + tip);
        b->setCheckable(checkable);
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QToolButton::clicked, this, fn);
        m_railButtons.append({b, iconName});
        return b;
    };

    auto* bCol = mkRailBtn(QStringLiteral("collections"), QStringLiteral("APIs"), QStringLiteral("Collections"), true, [this]() {
        m_sidebar->show();
        m_sidebar->showTab(0);
    });
    auto* bHist = mkRailBtn(QStringLiteral("history"), QStringLiteral("History"), QStringLiteral("Request History"), true, [this]() {
        m_sidebar->show();
        m_sidebar->showTab(1);
    });
    bCol->setChecked(true);
    connect(bCol, &QToolButton::clicked, this, [bCol, bHist]() { bCol->setChecked(true); bHist->setChecked(false); });
    connect(bHist, &QToolButton::clicked, this, [bCol, bHist]() { bHist->setChecked(true); bCol->setChecked(false); });

    vl->addWidget(bCol, 0, Qt::AlignHCenter);
    vl->addWidget(bHist, 0, Qt::AlignHCenter);
    vl->addWidget(mkRailBtn(QStringLiteral("play"), QStringLiteral("Runner"), QStringLiteral("Run Collection (Ctrl+R)"), false, [this]() { runCollectionPrompt(); }), 0, Qt::AlignHCenter);
    vl->addSpacing(6);
    vl->addWidget(mkRailBtn(QStringLiteral("env"), QStringLiteral("Envs"), QStringLiteral("Environments & Globals (Ctrl+E)"), false, [this]() { manageEnvironments(); }), 0, Qt::AlignHCenter);
    vl->addWidget(mkRailBtn(QStringLiteral("cookie"), QStringLiteral("Cookies"), QStringLiteral("Cookie Manager (Ctrl+Shift+K)"), false, [this]() { manageCookies(); }), 0, Qt::AlignHCenter);
    vl->addWidget(mkRailBtn(QStringLiteral("websocket"), QStringLiteral("WS"), QStringLiteral("New WebSocket / Socket.IO Tab (Ctrl+Shift+T)"), false, [this]() { newWebSocketTab(); }), 0, Qt::AlignHCenter);
    vl->addWidget(mkRailBtn(QStringLiteral("server"), QStringLiteral("Mock"), QStringLiteral("Local Mock Server (Ctrl+Shift+M)"), false, [this]() { openMockServer(); }), 0, Qt::AlignHCenter);
    vl->addWidget(mkRailBtn(QStringLiteral("globe"), QStringLiteral("Browser"), QStringLiteral("Web Runner (F9)"), false, [this]() { openWebRunner(); }), 0, Qt::AlignHCenter);
    vl->addStretch(1);
    vl->addWidget(mkRailBtn(QStringLiteral("settings"), QStringLiteral("Settings"), QStringLiteral("Settings (Ctrl+,)"), false, [this]() { openSettings(); }), 0, Qt::AlignHCenter);
    return rail;
}

void MainWindow::refreshIcons() {
    for (const auto& [btn, name] : m_railButtons) {
        if (btn) btn->setIcon(fluentIcon(name, m_dark, 18));
    }
    for (const auto& [act, name] : m_tbIcons) {
        if (act) act->setIcon(fluentIcon(name, m_dark, 15));
    }
    if (auto* btnMenu = m_appHeader ? m_appHeader->findChild<QToolButton*>(QStringLiteral("hdrMenuBtn")) : nullptr) {
        btnMenu->setIcon(fluentIcon(QStringLiteral("menu"), m_dark, 17));
    }
    if (auto* swIcon = m_appHeader ? m_appHeader->findChild<QLabel*>(QStringLiteral("hdrSearchIcon")) : nullptr) {
        swIcon->setPixmap(fluentIcon(QStringLiteral("search"), m_dark, 13).pixmap(13, 13));
    }
    updateTitleBarIcons();
    if (m_btnHistBack) m_btnHistBack->setIcon(fluentIcon(QStringLiteral("back"), m_dark, 14));
    if (m_btnHistFwd) m_btnHistFwd->setIcon(fluentIcon(QStringLiteral("forward"), m_dark, 14));
    if (m_btnTabPlus) m_btnTabPlus->setIcon(fluentIcon(QStringLiteral("plus"), m_dark, 14));
    if (m_btnTabLayout) m_btnTabLayout->setIcon(fluentIcon(QStringLiteral("layout"), m_dark, 14));
    updateLayoutButtonText();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* cb = qobject_cast<QToolButton*>(m_tabs->tabBar()->tabButton(i, QTabBar::RightSide))) {
            cb->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 11));
        }
        if (auto* badge = qobject_cast<QLabel*>(m_tabs->tabBar()->tabButton(i, QTabBar::LeftSide))) {
            const QString method = badge->text().trimmed();
            badge->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 700; padding: 0px 4px 0px 2px; background: transparent;")
                                     .arg(theme::methodColor(method, m_dark)));
        }
    }
    updateTabPlusPosition();
}

QAction* MainWindow::addMenuAct(QMenu* menu, const QString& text, const QString& shortcut, std::function<void()> fn) {
    auto* act = new QAction(text, this);
    if (!shortcut.isEmpty()) act->setShortcut(QKeySequence(shortcut));
    connect(act, &QAction::triggered, this, fn);
    menu->addAction(act);
    addAction(act);
    QString cleanTitle = text;
    cleanTitle.remove(QLatin1Char('&'));
    if (cleanTitle.endsWith(QStringLiteral("…"))) cleanTitle.chop(1);
    m_commands.append({cleanTitle, shortcut, fn});
    return act;
}

QAction* MainWindow::addTbAct(const QString& text, const QString& tip, std::function<void()> fn) {
    auto* act = new QAction(text, this);
    act->setToolTip(tip);
    connect(act, &QAction::triggered, this, fn);
    return act;
}

void MainWindow::buildMenu() {
    auto* mb = menuBar();

    auto* mFile = mb->addMenu(QStringLiteral("&File"));
    addMenuAct(mFile, QStringLiteral("New Request"), QStringLiteral("Ctrl+T"), [this]() { newRequestTab(); });
    addMenuAct(mFile, QStringLiteral("New WebSocket Tab"), QStringLiteral("Ctrl+Shift+T"), [this]() { newWebSocketTab(); });
    addMenuAct(mFile, QStringLiteral("New MQTT Tab"), {}, [this]() { newMqttTab(); });
    addMenuAct(mFile, QStringLiteral("New gRPC Tab"), {}, [this]() { newGrpcTab(); });
    addMenuAct(mFile, QStringLiteral("New Collection"), {}, [this]() { m_sidebar->newCollection(); });
    mFile->addSeparator();
    addMenuAct(mFile, QStringLiteral("Save Request to Collection"), QStringLiteral("Ctrl+S"), [this]() { saveCurrentRequest(); });
    mFile->addSeparator();
    addMenuAct(mFile, QStringLiteral("Import Collection…"), QStringLiteral("Ctrl+I"), [this]() { importCollection(); });
    addMenuAct(mFile, QStringLiteral("Import from cURL…"), QStringLiteral("Ctrl+Shift+V"), [this]() {
        (currentRequestTab() ? currentRequestTab() : newRequestTab())->importCurl();
    });
    addMenuAct(mFile, QStringLiteral("Export Collection…"), {}, [this]() { exportCollection(); });
    addMenuAct(mFile, QStringLiteral("Export Collection Docs (HTML / MD)…"), {}, [this]() { exportCollectionDocs(); });
    mFile->addSeparator();
    addMenuAct(mFile, QStringLiteral("Export Workspace Backup…"), {}, [this]() { exportWorkspaceBackup(); });
    addMenuAct(mFile, QStringLiteral("Restore Workspace Backup…"), {}, [this]() { importWorkspaceBackup(); });
    mFile->addSeparator();
    addMenuAct(mFile, QStringLiteral("Settings…"), QStringLiteral("Ctrl+,"), [this]() { openSettings(); });
    addMenuAct(mFile, QStringLiteral("Close Tab"), QStringLiteral("Ctrl+W"), [this]() { closeTab(m_tabs->currentIndex()); });
    addMenuAct(mFile, QStringLiteral("Quit"), QStringLiteral("Ctrl+Q"), [this]() { close(); });

    auto* mEdit = mb->addMenu(QStringLiteral("&Edit"));
    addMenuAct(mEdit, QStringLiteral("Global Search…"), QStringLiteral("Ctrl+K"), [this]() { openGlobalSearch(); });
    addMenuAct(mEdit, QStringLiteral("Command Palette…"), QStringLiteral("Ctrl+Shift+P"), [this]() { openCommandPalette(); });
    addMenuAct(mEdit, QStringLiteral("Find in Collections"), QStringLiteral("Ctrl+F"), [this]() { m_sidebar->focusSearch(); });
    addMenuAct(mEdit, QStringLiteral("Format Body"), QStringLiteral("Ctrl+B"), [this]() { if (auto* t = currentRequestTab()) t->formatBody(); });
    addMenuAct(mEdit, QStringLiteral("Minify Body"), QStringLiteral("Ctrl+Shift+B"), [this]() { if (auto* t = currentRequestTab()) t->minifyBody(); });

    auto* mReq = mb->addMenu(QStringLiteral("&Request"));
    addMenuAct(mReq, QStringLiteral("Send"), QStringLiteral("Ctrl+Return"), [this]() { if (auto* t = currentRequestTab()) t->sendRequest(); });
    addMenuAct(mReq, QStringLiteral("Cancel"), QStringLiteral("Esc"), [this]() { if (auto* t = currentRequestTab()) t->cancelRequest(); });
    mReq->addSeparator();
    addMenuAct(mReq, QStringLiteral("Generate Code…"), QStringLiteral("Ctrl+G"), [this]() { if (auto* t = currentRequestTab()) t->showCodegen(); });
    addMenuAct(mReq, QStringLiteral("Copy as cURL"), QStringLiteral("Ctrl+Shift+C"), [this]() {
        if (auto* t = currentRequestTab()) { t->copyAsCurl(); m_lblStatus->setText(QStringLiteral("Copied as cURL.")); }
    });
    mReq->addSeparator();
    addMenuAct(mReq, QStringLiteral("Run Collection…"), QStringLiteral("Ctrl+R"), [this]() { runCollectionPrompt(); });

    auto* mView = mb->addMenu(QStringLiteral("&View"));
    m_actTheme = new QAction(QStringLiteral("Dark Theme"), this);
    m_actTheme->setCheckable(true);
    m_actTheme->setChecked(m_dark);
    m_actTheme->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+D")));
    connect(m_actTheme, &QAction::triggered, this, &MainWindow::toggleTheme);
    mView->addAction(m_actTheme);
    addAction(m_actTheme);

    m_actSidebar = new QAction(QStringLiteral("Show Sidebar"), this);
    m_actSidebar->setCheckable(true);
    m_actSidebar->setChecked(true);
    m_actSidebar->setShortcut(QKeySequence(QStringLiteral("Ctrl+\\")));
    connect(m_actSidebar, &QAction::triggered, this, [this](bool on) { m_sidebar->setVisible(on); });
    mView->addAction(m_actSidebar);
    addAction(m_actSidebar);

    m_actSplitLayout = new QAction(QStringLiteral("Side-by-Side Request/Response"), this);
    m_actSplitLayout->setCheckable(true);
    m_actSplitLayout->setChecked(core::jStr(m_settings, "layout_orientation", QStringLiteral("vertical")) == QLatin1String("horizontal"));
    m_actSplitLayout->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    connect(m_actSplitLayout, &QAction::triggered, this, &MainWindow::toggleSplitLayout);
    mView->addAction(m_actSplitLayout);
    addAction(m_actSplitLayout);
    addMenuAct(mView, QStringLiteral("Welcome / Recent Requests"), {}, [this]() { newWelcomeTab(); });

    auto* actDock = m_runnerDock->toggleViewAction();
    actDock->setText(QStringLiteral("Show Web Runner Panel"));
    actDock->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+R")));
    mView->addAction(actDock);
    addAction(actDock);
    mView->addSeparator();
    addMenuAct(mView, QStringLiteral("Zoom In"), QStringLiteral("Ctrl+="), [this]() { zoomUi(1); });
    addMenuAct(mView, QStringLiteral("Zoom Out"), QStringLiteral("Ctrl+-"), [this]() { zoomUi(-1); });
    addMenuAct(mView, QStringLiteral("Reset Zoom"), QStringLiteral("Ctrl+0"), [this]() { zoomUi(0); });
    mView->addSeparator();

    auto* mAcc = mView->addMenu(QStringLiteral("Accent Colour"));
    for (const auto& name : theme::accentNames()) {
        mAcc->addAction(name.left(1).toUpper() + name.mid(1), [this, name]() {
            m_settings["accent"] = name.toStdString();
            m_storage->saveSettings(m_settings);
            applyTheme();
        });
    }
    auto* mDen = mView->addMenu(QStringLiteral("Density"));
    for (const auto& name : theme::densityNames()) {
        mDen->addAction(name.left(1).toUpper() + name.mid(1), [this, name]() {
            m_settings["density"] = name.toStdString();
            m_storage->saveSettings(m_settings);
            applyTheme();
        });
    }

    auto* mTools = mb->addMenu(QStringLiteral("&Tools"));
    addMenuAct(mTools, QStringLiteral("Web Runner (separate window)"), QStringLiteral("F9"), [this]() { openWebRunner(); });
    addMenuAct(mTools, QStringLiteral("Environments & Variables…"), QStringLiteral("Ctrl+E"), [this]() { manageEnvironments(); });
    addMenuAct(mTools, QStringLiteral("Cookie Manager…"), QStringLiteral("Ctrl+Shift+K"), [this]() { manageCookies(); });
    addMenuAct(mTools, QStringLiteral("JWT Builder / Decoder…"), QStringLiteral("Ctrl+Shift+J"), [this]() {
        JwtDialog dlg({}, this, m_dark);
        if (dlg.exec() == QDialog::Accepted && !dlg.resultToken().isEmpty()) {
            Toast::success(this, QStringLiteral("JWT ready — paste into Bearer Auth or copy from JWT Tool."));
        }
    });
    addMenuAct(mTools, QStringLiteral("Local Mock Server…"), QStringLiteral("Ctrl+Shift+M"), [this]() { openMockServer(); });
    addMenuAct(mTools, QStringLiteral("Performance / Load Tester…"), {}, [this]() { openLoadTester(); });
    addMenuAct(mTools, QStringLiteral("Compare Requests…"), {}, [this]() { openRequestCompare(); });
    addMenuAct(mTools, QStringLiteral("Scheduled Monitors…"), {}, [this]() { openMonitors(); });
    addMenuAct(mTools, QStringLiteral("OpenAPI Live Editor & Sync…"), {}, [this]() { openOpenApiEditor(); });
    addMenuAct(mTools, QStringLiteral("Toggle Console Drawer"), QStringLiteral("Ctrl+Alt+C"), [this]() { toggleConsoleDrawer(); });
    addMenuAct(mTools, QStringLiteral("Recoverable Trash…"), {}, [this]() { openTrashDialog(); });
    addMenuAct(mTools, QStringLiteral("Previous Visited Tab"), QStringLiteral("Alt+Left"), [this]() { navigateHistory(-1); });
    addMenuAct(mTools, QStringLiteral("Next Visited Tab"), QStringLiteral("Alt+Right"), [this]() { navigateHistory(1); });
    mTools->addSeparator();
    addMenuAct(mTools, QStringLiteral("Settings…"), {}, [this]() { openSettings(); });
    addMenuAct(mTools, QStringLiteral("Clear History"), {}, [this]() { clearHistory(); });
    addMenuAct(mTools, QStringLiteral("Open Data Folder"), {}, [this]() { QDesktopServices::openUrl(QUrl::fromLocalFile(m_storage->dataDir())); });

    auto* mHelp = mb->addMenu(QStringLiteral("&Help"));
    addMenuAct(mHelp, QStringLiteral("Keyboard Shortcut Cheat Sheet"), QStringLiteral("Ctrl+/"), [this]() {
        ShortcutOverlay dlg(this, m_dark);
        dlg.exec();
    });
    addMenuAct(mHelp, QStringLiteral("Settings Shortcuts…"), QStringLiteral("F1"), [this]() { openSettings(QStringLiteral("Shortcuts")); });
    addMenuAct(mHelp, QStringLiteral("About ") + QString::fromLatin1(kAppName), {}, [this]() { showAbout(); });

    // Put the real menu options directly inside the top header bar (File | Edit | Request | View | Tools | Help)
    // and hide the redundant classic menuBar strip!
    mb->setVisible(false);
    if (auto* btnMenu = m_appHeader ? m_appHeader->findChild<QToolButton*>(QStringLiteral("hdrMenuBtn")) : nullptr) {
        auto* hdrLay = qobject_cast<QHBoxLayout*>(m_appHeader->layout());
        if (hdrLay) {
            int insertIdx = hdrLay->indexOf(btnMenu);
            btnMenu->hide();
            for (QAction* act : mb->actions()) {
                if (QMenu* m = act->menu()) {
                    QString cleanName = act->text();
                    cleanName.remove(QLatin1Char('&'));
                    auto* b = new QToolButton(m_appHeader);
                    b->setText(cleanName);
                    b->setAutoRaise(true);
                    b->setPopupMode(QToolButton::InstantPopup);
                    b->setMenu(m);
                    b->setFixedHeight(28);
                    hdrLay->insertWidget(insertIdx++, b);
                }
            }
        }
    }

    // Ctrl+1..Ctrl+9 tab switching shortcuts
    for (int i = 1; i <= 9; ++i) {
        auto* act = new QAction(this);
        act->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(i)));
        act->setShortcutContext(Qt::WindowShortcut);
        connect(act, &QAction::triggered, this, [this, i]() {
            if (i == 9 && m_tabs->count() > 0) m_tabs->setCurrentIndex(m_tabs->count() - 1);
            else if (i - 1 < m_tabs->count()) m_tabs->setCurrentIndex(i - 1);
        });
        addAction(act);
    }
}

void MainWindow::buildToolbar() {
    // Intentionally removed the redundant classic horizontal toolbar (Postman-style layout):
    // navigation lives in the left activity rail, Search & Environment live in the top header,
    // and Save/Code/Send/Layout live contextually inside each tab!
}

core::Collection MainWindow::starterCollection() const {
    core::Collection col;
    col.name = QStringLiteral("Sample APIs");
    col.variables.append({QStringLiteral("host"), QStringLiteral("https://httpbin.org"), true, {}, QStringLiteral("text"), false});

    core::RequestItem r1;
    r1.name = QStringLiteral("Get IP");
    r1.method = QStringLiteral("GET");
    r1.url = QStringLiteral("{{host}}/ip");
    r1.tests = QStringLiteral("pm.test(\"Status is 200\", () => pm.response.to.have.status(200));\npm.test(\"Has origin\", () => pm.expect(data).to.have.property(\"origin\"));\n");

    core::RequestItem r2;
    r2.name = QStringLiteral("Post JSON");
    r2.method = QStringLiteral("POST");
    r2.url = QStringLiteral("{{host}}/post");
    r2.bodyType = QStringLiteral("json");
    r2.body = QStringLiteral("{\n  \"name\": \"Ada Lovelace\",\n  \"id\": \"{{$uuid}}\"\n}");
    r2.headers.append({QStringLiteral("Content-Type"), QStringLiteral("application/json"), true, {}, QStringLiteral("text"), false});

    core::RequestItem r3;
    r3.name = QStringLiteral("Delayed 2s");
    r3.method = QStringLiteral("GET");
    r3.url = QStringLiteral("{{host}}/delay/2");
    r3.timeout = 10.0;

    col.requests = {r1, r2, r3};
    return col;
}

void MainWindow::loadData() {
    auto cols = m_storage->loadCollections();
    if (cols.isEmpty()) {
        cols.append(starterCollection());
        m_storage->saveCollections(cols);
    }
    m_sidebar->setCollections(cols);

    auto envs = m_storage->loadEnvironments();
    if (envs.isEmpty()) {
        core::Environment e;
        e.name = QStringLiteral("Local");
        e.isActive = true;
        e.variables = {
            {QStringLiteral("base_url"), QStringLiteral("http://localhost:3000"), true, {}, QStringLiteral("text"), false},
            {QStringLiteral("token"), QString(), true, {}, QStringLiteral("text"), true},
        };
        envs.append(e);
        m_storage->saveEnvironments(envs);
    }
    m_sidebar->setEnvironments(envs);
    syncHeaderEnvs();
    m_globals = m_storage->loadGlobals();
    m_trash = m_storage->loadTrash();
    updateTrashBadges();
    m_engine.setCookies(m_storage->loadCookies());
    m_sidebar->setHistory(m_storage->loadHistory(core::jInt(m_settings, "max_history", 300)));
    updateCounts();
    applyTheme();
}

void MainWindow::saveCollections() {
    if (core::jBool(m_settings, "auto_save", true)) {
        if (m_workspaces.activeIndex() == 0) {
            m_storage->saveCollections(m_sidebar->collections());
        } else {
            m_workspaces.syncToFolder(m_sidebar->collections(), m_sidebar->environments(), m_globals);
        }
    }
    updateCounts();
}

void MainWindow::flushDirtyState() {
    if (m_historyDirty) { m_storage->saveHistory(); m_historyDirty = false; }
    if (m_browserDirty) { m_storage->saveBrowser(m_browserState); m_browserDirty = false; }
}

void MainWindow::updateCounts() {
    int total = 0;
    for (const auto& c : m_sidebar->collections()) total += c.requestCount();
    m_lblCounts->setText(QStringLiteral("%1 collections · %2 requests").arg(m_sidebar->collections().size()).arg(total));
}

RequestTab* MainWindow::newRequestTab(const core::RequestItem* item, const QString& collectionId) {
    auto* tab = new RequestTab(&m_engine, m_tabs, m_dark, m_settings);
    connect(tab, &RequestTab::titleChanged, this, [this](RequestTab* t, const QString& title) { setTabLabel(t, title); });
    connect(tab, &RequestTab::dirtyChanged, this, [this](RequestTab* t, bool) { setTabLabel(t); });
    connect(tab, &RequestTab::saveRequested, this, &MainWindow::saveCurrentRequest);
    connect(tab, &RequestTab::saveAsRequested, this, &MainWindow::saveAsRequest);
    connect(tab, &RequestTab::snapshotsChanged, this, [this]() { m_sidebar->refreshTree(); });
    connect(tab, &RequestTab::wireLogReady, this, [this](const core::RequestData& req, const core::ResponseData& resp) {
        if (m_console) m_console->logResponse(req, resp);
    });
    connect(tab, &RequestTab::envVarsUpdated, this, [this](const QMap<QString, QString>& env) {
        m_sidebar->updateEnvironment(env);
        m_storage->saveEnvironments(m_sidebar->environments());
        const auto m = m_sidebar->activeEnvMap();
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) rt->setEnvironment(m);
        }
    });
    connect(tab, &RequestTab::globalsUpdated, this, [this](const QMap<QString, QString>& globs) {
        // Preserve existing descriptions/secret flags while merging script mutations
        QList<core::KeyValue> next;
        QSet<QString> handled;
        for (auto g : m_globals) {
            if (!g.enabled) { next.append(g); continue; }
            if (globs.contains(g.key)) {
                g.value = globs.value(g.key);
                handled.insert(g.key);
                next.append(g);
            }
            // Deleted by pm.globals.unset -> omit
        }
        for (auto it = globs.constBegin(); it != globs.constEnd(); ++it) {
            if (!handled.contains(it.key())) {
                next.append({it.key(), it.value(), true, {}, QStringLiteral("text"), false});
            }
        }
        m_globals = next;
        m_storage->saveGlobals(m_globals);
        const auto gm = core::kvToMap(m_globals);
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) rt->setGlobals(gm);
        }
    });
    connect(tab, &RequestTab::responseReceived, this, [this](RequestTab* t, const core::ResponseData& resp) {
        const int idx = m_tabs->indexOf(t);
        QString name = idx >= 0 ? m_tabs->tabText(idx) : QString();
        name.remove(QStringLiteral(" ●"));
        if (!resp.error.isEmpty()) m_lblStatus->setText(QStringLiteral("Error: ") + resp.error);
        else m_lblStatus->setText(QStringLiteral("%1 %2 · %3 ms · %4").arg(resp.statusCode).arg(resp.reason).arg(resp.elapsedMs, 0, 'f', 0).arg(resp.sizeLabel()));

        if (core::jInt(m_settings, "max_history", 300) <= 0) return;
        const auto itemSnap = t->toItem(name);
        core::HistoryEntry he;
        he.name = name;
        he.method = itemSnap.method;
        he.url = !resp.sentUrl.isEmpty() ? resp.sentUrl : (!resp.url.isEmpty() ? resp.url : itemSnap.url);
        he.statusCode = resp.statusCode;
        he.elapsedMs = resp.elapsedMs;
        he.sizeBytes = resp.sizeBytes;
        he.request = itemSnap.toJson();
        he.responsePreview = resp.body.left(400);
        he.error = resp.error;
        he.testsTotal = resp.testResults.size();
        for (const auto& tr : resp.testResults) if (tr.second) ++he.testsPassed;
        m_storage->addHistory(he);
        m_sidebar->prependHistory(he);
        m_historyDirty = true;
    });

    tab->setEnvironment(m_sidebar->activeEnvMap());
    tab->setGlobals(core::kvToMap(m_globals));

    if (!item) {
        QList<core::KeyValue> dh;
        if (m_settings.contains("default_headers") && m_settings["default_headers"].is_array()) {
            for (const auto& h : m_settings["default_headers"]) dh.append(core::KeyValue::fromJson(h));
        }
        if (!dh.isEmpty()) tab->setDefaultHeaders(dh);
    } else {
        tab->loadItem(*item, collectionId);
        for (const auto& col : m_sidebar->collections()) {
            if (col.id == collectionId) { tab->setCollectionVars(core::kvToMap(col.variables)); break; }
        }
    }
    updateTabBreadcrumb(tab);

    QString title = item ? item->name : QStringLiteral("New Request");
    static const QRegularExpression reLeadMethod(QStringLiteral(R"(^(GET|POST|PUT|PATCH|DELETE|HEAD|OPTIONS|TRACE)\s+)"));
    title.remove(reLeadMethod);
    title = title.trimmed();
    if (title.isEmpty()) title = QStringLiteral("New Request");
    const QString method = item ? item->method.toUpper() : QStringLiteral("GET");
    const int idx = m_tabs->addTab(tab, title);
    decorateTab(idx, tab, method);
    m_tabs->setCurrentIndex(idx);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
    return tab;
}

WebSocketTab* MainWindow::newWebSocketTab() {
    auto* tab = new WebSocketTab(m_tabs, m_dark);
    connect(tab, &WebSocketTab::titleChanged, this, [this](WebSocketTab* t, const QString& title) { setTabLabel(t, title); });
    const int idx = m_tabs->addTab(tab, QStringLiteral("WebSocket"));
    decorateTab(idx, tab, QStringLiteral("WS"));
    m_tabs->setCurrentIndex(idx);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
    return tab;
}

void MainWindow::newMqttTab() {
    auto* tab = new MqttTab(m_tabs, m_dark);
    connect(tab, &MqttTab::titleChanged, this, [this](QWidget* t, const QString& title) { setTabLabel(t, title); });
    const int idx = m_tabs->addTab(tab, QStringLiteral("MQTT"));
    decorateTab(idx, tab, QStringLiteral("MQTT"));
    m_tabs->setCurrentIndex(idx);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
}

void MainWindow::newGrpcTab() {
    auto* tab = new GrpcTab(m_tabs, m_dark);
    connect(tab, &GrpcTab::titleChanged, this, [this](QWidget* t, const QString& title) { setTabLabel(t, title); });
    const int idx = m_tabs->addTab(tab, QStringLiteral("gRPC"));
    decorateTab(idx, tab, QStringLiteral("gRPC"));
    m_tabs->setCurrentIndex(idx);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
}

void MainWindow::openOpenApiEditor() {
    OpenApiEditorDialog dlg(m_sidebar->collections(), this, m_dark);
    connect(&dlg, &OpenApiEditorDialog::collectionSynced, this, [this](const core::Collection& synced) {
        auto& cols = m_sidebar->collectionsMutable();
        bool updated = false;
        for (auto& existing : cols) {
            if (existing.name.compare(synced.name, Qt::CaseInsensitive) == 0) {
                existing.description = synced.description;
                existing.folders = synced.folders;
                existing.requests = synced.requests;
                existing.variables = synced.variables;
                updated = true;
                break;
            }
        }
        if (!updated) cols.append(synced);
        m_sidebar->refreshTree();
        saveCollections();
        updateCounts();
    });
    dlg.exec();
}

WelcomeTab* MainWindow::newWelcomeTab() {
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* wt = qobject_cast<WelcomeTab*>(m_tabs->widget(i))) {
            wt->setHistory(m_storage->loadHistory(25));
            m_tabs->setCurrentIndex(i);
            return wt;
        }
    }
    auto* tab = new WelcomeTab(m_storage->loadHistory(25), m_tabs, m_dark);
    connect(tab, &WelcomeTab::newRequestClicked, this, [this]() { newRequestTab(); });
    connect(tab, &WelcomeTab::newWebSocketClicked, this, [this]() { newWebSocketTab(); });
    connect(tab, &WelcomeTab::importCollectionClicked, this, &MainWindow::importCollection);
    connect(tab, &WelcomeTab::importCurlClicked, this, [this]() { (currentRequestTab() ? currentRequestTab() : newRequestTab())->importCurl(); });
    connect(tab, &WelcomeTab::globalSearchClicked, this, &MainWindow::openGlobalSearch);
    connect(tab, &WelcomeTab::openWebRunnerClicked, this, [this]() { openWebRunner(); });
    connect(tab, &WelcomeTab::openHistoryEntry, this, &MainWindow::openHistoryEntry);
    const int idx = m_tabs->addTab(tab, QStringLiteral("Welcome"));
    decorateTab(idx, tab);
    m_tabs->setCurrentIndex(idx);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
    return tab;
}

void MainWindow::decorateTab(int idx, QWidget* tab, const QString& method) {
    if (!method.isEmpty()) updateTabMethodBadge(idx, method);
    auto* cb = new QToolButton(m_tabs->tabBar());
    cb->setObjectName(QStringLiteral("tabCloseBtn"));
    cb->setAutoRaise(false);
    cb->setCursor(Qt::PointingHandCursor);
    cb->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 11));
    cb->setIconSize(QSize(11, 11));
    cb->setFixedSize(20, 20);
    cb->setToolTip(QStringLiteral("Close tab (Ctrl+W)"));
    connect(cb, &QToolButton::clicked, this, [this, tab]() { closeTab(m_tabs->indexOf(tab)); });
    m_tabs->tabBar()->setTabButton(idx, QTabBar::RightSide, cb);
}

void MainWindow::updateTabMethodBadge(int idx, const QString& method) {
    if (idx < 0 || idx >= m_tabs->count()) return;
    const QString m = method.toUpper();
    if (m.isEmpty()) {
        m_tabs->tabBar()->setTabButton(idx, QTabBar::LeftSide, nullptr);
        return;
    }
    auto* badge = qobject_cast<QLabel*>(m_tabs->tabBar()->tabButton(idx, QTabBar::LeftSide));
    if (!badge) {
        badge = new QLabel(m_tabs->tabBar());
        badge->setObjectName(QStringLiteral("tabMethodBadge"));
        m_tabs->tabBar()->setTabButton(idx, QTabBar::LeftSide, badge);
    }
    const QString col = (m == QLatin1String("WS"))
        ? theme::colors(m_dark ? 1 : 0)["accent"]
        : theme::methodColor(m, m_dark);
    badge->setText(m);
    badge->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 700; padding: 0px 4px 0px 2px; background: transparent;").arg(col));
    badge->adjustSize();
}

void MainWindow::updateTabPlusPosition() {
    if (!m_btnTabPlus || !m_tabs || !m_tabs->tabBar()) return;
    const QTabWidget::TabPosition pos = m_tabs->tabPosition();
    const bool horiz = (pos == QTabWidget::North || pos == QTabWidget::South);
    if (!horiz) {
        m_btnTabPlus->hide();
        return;
    }
    QTabBar* tb = m_tabs->tabBar();
    const int count = tb->count();
    int x = 6;
    int y = (pos == QTabWidget::North) ? 5 : (m_tabs->height() - 31);
    if (count > 0) {
        const QRect lastRect = tb->tabRect(count - 1);
        const QPoint tr = tb->mapTo(m_tabs, lastRect.topRight());
        x = tr.x() + 6;
        y = tb->mapTo(m_tabs, QPoint(0, lastRect.top())).y() + qMax(0, (lastRect.height() - m_btnTabPlus->height()) / 2);
    }
    int maxX = m_tabs->width() - m_btnTabPlus->width() - 6;
    if (QWidget* corner = m_tabs->cornerWidget(Qt::TopRightCorner); corner && corner->isVisible() && pos == QTabWidget::North) {
        maxX = qMin(maxX, corner->x() - m_btnTabPlus->width() - 6);
    }
    m_btnTabPlus->move(qBound(4, x, qMax(4, maxX)), qMax(2, y));
    m_btnTabPlus->show();
    m_btnTabPlus->raise();
}

void MainWindow::updateLayoutButtonText() {
    if (!m_btnTabLayout) return;
    const bool horiz = core::jStr(m_settings, "layout_orientation", QStringLiteral("vertical")) == QLatin1String("horizontal");
    m_btnTabLayout->setText(horiz ? QStringLiteral("Side-by-Side") : QStringLiteral("Top / Bottom"));
}

bool MainWindow::eventFilter(QObject* obj, QEvent* event) {
    if (obj == m_btnTitleClose && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) {
        updateTitleBarIcons();
    }
    if (obj == m_tabs || (m_tabs && obj == m_tabs->tabBar())) {
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::Show:
        case QEvent::LayoutRequest:
            QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
            break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

void MainWindow::openGlobalSearch() {
    GlobalSearchDialog dlg(m_sidebar->collections(), this, m_dark);
    if (dlg.exec() == QDialog::Accepted && dlg.selectedHit().has_value()) {
        const auto& hit = *dlg.selectedHit();
        openRequest(hit.item, hit.collectionId);
    }
}

void MainWindow::toggleSplitLayout() {
    const bool curHoriz = core::jStr(m_settings, "layout_orientation", QStringLiteral("vertical")) == QLatin1String("horizontal");
    const bool nextHoriz = !curHoriz;
    m_settings["layout_orientation"] = nextHoriz ? "horizontal" : "vertical";
    if (m_actSplitLayout) m_actSplitLayout->setChecked(nextHoriz);
    m_storage->saveSettings(m_settings);
    updateLayoutButtonText();
    const Qt::Orientation orient = nextHoriz ? Qt::Horizontal : Qt::Vertical;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) {
            rt->setLayoutOrientation(orient);
        }
    }
    Toast::info(this, nextHoriz ? QStringLiteral("Layout: Side-by-Side") : QStringLiteral("Layout: Top / Bottom"));
}

void MainWindow::openRequest(const core::RequestItem& item, const QString& collectionId) {
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i)); rt && rt->boundItemId() == item.id && !item.id.isEmpty()) {
            m_tabs->setCurrentIndex(i);
            return;
        }
    }
    newRequestTab(&item, collectionId);
}

void MainWindow::openHistoryEntry(const core::HistoryEntry& entry) {
    auto* tab = newRequestTab();
    if (entry.request.is_object()) {
        tab->loadItem(core::RequestItem::fromJson(entry.request));
    } else {
        core::RequestItem tmp; tmp.method = entry.method; tmp.url = entry.url;
        tab->loadItem(tmp);
    }
    m_tabs->setTabText(m_tabs->currentIndex(), entry.name.isEmpty() ? entry.url.left(28) : entry.name);
}

void MainWindow::closeTab(int index) {
    if (index < 0 || index >= m_tabs->count()) return;
    QWidget* w = m_tabs->widget(index);
    if (auto* rt = qobject_cast<RequestTab*>(w); rt && rt->isDirty()) {
        QString label = m_tabs->tabText(index); label.remove(QStringLiteral(" ●"));
        const auto ans = dialogs::question(this, QStringLiteral("Unsaved changes"),
            QStringLiteral("\"%1\" has unsaved changes.\nSave it first?").arg(label),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        if (ans == QMessageBox::Cancel) return;
        if (ans == QMessageBox::Save) saveCurrentRequest(rt);
    }
    if (auto* ws = qobject_cast<WebSocketTab*>(w)) ws->shutdown();
    if (auto* mq = qobject_cast<MqttTab*>(w)) mq->shutdown();
    if (auto* rt = qobject_cast<RequestTab*>(w)) rt->cancelRequest();
    m_tabs->removeTab(index);
    w->deleteLater();
    if (m_tabs->count() == 0) newWelcomeTab();
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
}

void MainWindow::showTabMenu(const QPoint& pos) {
    const int idx = m_tabs->tabBar()->tabAt(pos);
    if (idx < 0) return;
    QMenu menu(this);
    menu.addAction(QStringLiteral("Close"), [this, idx]() { closeTab(idx); });
    menu.addAction(QStringLiteral("Close others"), [this, idx]() {
        QWidget* keep = m_tabs->widget(idx);
        for (int i = m_tabs->count() - 1; i >= 0; --i) if (m_tabs->widget(i) != keep) closeTab(i);
    });
    menu.addAction(QStringLiteral("Duplicate"), [this, idx]() {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(idx))) {
            auto copy = rt->toItem().clone();
            newRequestTab(&copy);
        }
    });
    menu.addAction(QStringLiteral("Open in Separate Window"), [this, idx]() {
        auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(idx));
        if (!rt) return;
        const core::RequestItem item = rt->toItem();
        auto* win = new QMainWindow(this);
        win->setAttribute(Qt::WA_DeleteOnClose);
        win->setWindowTitle(QStringLiteral("%1 %2 — %3").arg(item.method, item.name, QString::fromLatin1(kAppName)));
        win->resize(1020, 720);
        theme::applyNativeWindowStyle(win, m_dark, true);
        auto* detached = new RequestTab(&m_engine, win, m_dark, m_settings);
        detached->setEnvironment(m_sidebar->activeEnvMap());
        detached->setGlobals(core::kvToMap(m_globals));
        detached->loadItem(item, rt->boundCollectionId());
        win->setCentralWidget(detached);
        connect(detached, &RequestTab::saveRequested, this, [this](RequestTab* t) { saveCurrentRequest(t); });
        win->show();
    });
    menu.addAction(QStringLiteral("Rename…"), [this, idx]() {
        QString cur = m_tabs->tabText(idx); cur.remove(QStringLiteral(" ●"));
        bool ok = false;
        const QString n = dialogs::getText(this, QStringLiteral("Rename tab"), QStringLiteral("Name:"), QLineEdit::Normal, cur, &ok).trimmed();
        if (ok && !n.isEmpty()) m_tabs->setTabText(idx, n);
    });
    menu.exec(m_tabs->mapToGlobal(pos));
}

void MainWindow::setTabLabel(QWidget* tab, const QString& title) {
    const int idx = m_tabs->indexOf(tab);
    if (idx < 0) return;
    QString base = title.isEmpty() ? m_tabs->tabText(idx) : title;
    base.remove(QStringLiteral(" ●"));
    if (const auto* rt = qobject_cast<RequestTab*>(tab)) {
        static const QRegularExpression reLeadMethod(QStringLiteral(R"(^(GET|POST|PUT|PATCH|DELETE|HEAD|OPTIONS|TRACE)\s+)"));
        const QRegularExpressionMatch m = reLeadMethod.match(base);
        if (m.hasMatch()) {
            updateTabMethodBadge(idx, m.captured(1));
            base = base.mid(m.capturedLength()).trimmed();
        }
        const bool dirty = rt->isDirty();
        m_tabs->setTabText(idx, base + (dirty ? QStringLiteral(" ●") : QString()));
    } else {
        m_tabs->setTabText(idx, base);
    }
    m_tabs->setTabToolTip(idx, base);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
}

RequestTab* MainWindow::currentRequestTab() const {
    return qobject_cast<RequestTab*>(m_tabs->currentWidget());
}

void MainWindow::saveCurrentRequest(RequestTab* tab) {
    if (!tab) tab = currentRequestTab();
    if (!tab) return;
    const int idx = m_tabs->indexOf(tab);
    QString curName = idx >= 0 ? m_tabs->tabText(idx) : QStringLiteral("New Request");
    curName.remove(QStringLiteral(" ●"));

    if (!tab->boundCollectionId().isEmpty() && !tab->boundItemId().isEmpty()) {
        for (auto& col : m_sidebar->collectionsMutable()) {
            if (col.id == tab->boundCollectionId()) {
                if (auto* target = col.findRequestById(tab->boundItemId())) {
                    const double origCreated = target->created;
                    *target = tab->toItem(target->name);
                    target->created = origCreated;
                    tab->markClean();
                    m_sidebar->refreshTree();
                    saveCollections();
                    m_lblStatus->setText(QStringLiteral("Saved \"%1\".").arg(target->name));
                    Toast::success(this, QStringLiteral("Saved \"%1\".").arg(target->name));
                    return;
                }
            }
        }
    }

    if (m_sidebar->collections().isEmpty() && !m_sidebar->newCollection()) return;
    QStringList names;
    for (const auto& c : m_sidebar->collections()) names << c.name;
    bool ok = false;
    const QString colName = dialogs::getItem(this, QStringLiteral("Save request"), QStringLiteral("Collection:"), names, 0, false, &ok);
    if (!ok) return;
    const QString reqName = dialogs::getText(this, QStringLiteral("Save request"), QStringLiteral("Request name:"), QLineEdit::Normal, curName, &ok).trimmed();
    if (!ok || reqName.isEmpty()) return;

    for (auto& col : m_sidebar->collectionsMutable()) {
        if (col.name == colName) {
            core::RequestItem item = tab->toItem(reqName);
            item.id = core::newId();
            col.requests.append(item);
            tab->bindItem(item.id, col.id, item.name);
            tab->markClean();
            if (idx >= 0) m_tabs->setTabText(idx, item.name);
            m_sidebar->refreshTree();
            saveCollections();
            m_lblStatus->setText(QStringLiteral("Saved \"%1\" to %2.").arg(item.name, col.name));
            Toast::success(this, QStringLiteral("Saved \"%1\" to %2.").arg(item.name, col.name));
            return;
        }
    }
}

void MainWindow::runCollectionPrompt() {
    if (m_sidebar->collections().isEmpty()) {
        dialogs::information(this, QStringLiteral("Nothing to run"), QStringLiteral("Create a collection first."));
        return;
    }
    QStringList names;
    for (const auto& c : m_sidebar->collections()) names << c.name;
    bool ok = false;
    const QString pick = dialogs::getItem(this, QStringLiteral("Run collection"), QStringLiteral("Collection:"), names, 0, false, &ok);
    if (!ok) return;
    for (const auto& c : m_sidebar->collections()) {
        if (c.name == pick) {
            QList<core::RequestItem> list;
            c.collectRequests(list);
            runItems(c.name, list, core::kvToMap(c.variables));
            return;
        }
    }
}

void MainWindow::runItems(const QString& title, const QList<core::RequestItem>& items, const QMap<QString, QString>& colVars) {
    // Resolve Auth & Script inheritance for every request in the run queue!
    QList<core::RequestItem> resolvedItems = items;
    for (auto& ri : resolvedItems) {
        for (auto& col : m_sidebar->collectionsMutable()) {
            if (col.findRequestById(ri.id)) {
                const auto inh = core::resolveInheritedContext(col, ri.id);
                if (ri.authType == QLatin1String("inherit")) {
                    ri.authType = inh.authType;
                    ri.authToken = inh.authToken;
                    ri.authUsername = inh.authUsername;
                    ri.authPassword = inh.authPassword;
                    ri.authKeyName = inh.authKeyName;
                    ri.authKeyValue = inh.authKeyValue;
                    ri.authKeyIn = inh.authKeyIn;
                }
                if (!inh.preRequestChain.trimmed().isEmpty()) {
                    ri.preRequest = ri.preRequest.trimmed().isEmpty()
                        ? inh.preRequestChain : (inh.preRequestChain + QStringLiteral("\n;\n") + ri.preRequest);
                }
                if (!inh.testsChain.trimmed().isEmpty()) {
                    ri.tests = ri.tests.trimmed().isEmpty()
                        ? inh.testsChain : (inh.testsChain + QStringLiteral("\n;\n") + ri.tests);
                }
                break;
            }
        }
    }
    RunnerDialog dlg(&m_engine, title, resolvedItems, m_sidebar->activeEnvMap(), colVars, core::kvToMap(m_globals), m_settings, this, m_dark);
    dlg.exec();
    if (!dlg.updatedEnv().isEmpty()) {
        m_sidebar->updateEnvironment(dlg.updatedEnv());
        m_storage->saveEnvironments(m_sidebar->environments());
    }
    if (dlg.globalsChanged()) {
        const auto globs = dlg.updatedGlobals();
        QList<core::KeyValue> next;
        QSet<QString> handled;
        for (auto g : m_globals) {
            if (!g.enabled) { next.append(g); continue; }
            if (globs.contains(g.key)) {
                g.value = globs.value(g.key);
                handled.insert(g.key);
                next.append(g);
            }
        }
        for (auto it = globs.constBegin(); it != globs.constEnd(); ++it) {
            if (!handled.contains(it.key())) next.append({it.key(), it.value(), true, {}, QStringLiteral("text"), false});
        }
        m_globals = next;
        m_storage->saveGlobals(m_globals);
        const auto gm = core::kvToMap(m_globals);
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) rt->setGlobals(gm);
        }
    }
}

void MainWindow::manageEnvironments() {
    EnvironmentDialog dlg(m_sidebar->environments(), m_globals, this, m_dark);
    if (dlg.exec() != QDialog::Accepted) return;
    m_sidebar->setEnvironments(dlg.environments());
    syncHeaderEnvs();
    m_globals = dlg.globals();
    m_storage->saveEnvironments(m_sidebar->environments());
    m_storage->saveGlobals(m_globals);
    const auto gm = core::kvToMap(m_globals);
    const auto em = m_sidebar->activeEnvMap();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) { rt->setGlobals(gm); rt->setEnvironment(em); }
    }
}

void MainWindow::manageCookies() {
    CookieManagerDialog dlg(&m_engine, this, m_dark);
    dlg.exec();
    m_storage->saveCookies(m_engine.cookies());
}

void MainWindow::openMockServer() {
    MockServerDialog dlg(&m_mockServer, m_sidebar->collections(), this, m_dark);
    dlg.exec();
}

void MainWindow::openLoadTester() {
    QList<core::RequestItem> all;
    for (const auto& c : m_sidebar->collections()) c.collectRequests(all);
    core::RequestData curReq;
    const core::RequestData* curPtr = nullptr;
    if (auto* rt = currentRequestTab()) {
        curReq = rt->buildRequest(true);
        curPtr = &curReq;
    }
    LoadTestDialog dlg(all, curPtr, m_sidebar->activeEnvMap(), core::kvToMap(m_globals), this, m_dark);
    dlg.exec();
}

void MainWindow::openRequestCompare() {
    QList<core::RequestItem> all;
    for (const auto& c : m_sidebar->collections()) c.collectRequests(all);
    RequestCompareDialog dlg(all, this, m_dark);
    dlg.exec();
}

void MainWindow::openMonitors() {
    MonitorDialog dlg(&m_monitors, m_sidebar->collections(), m_sidebar->environments(), this, m_dark);
    dlg.exec();
}

void MainWindow::toggleConsoleDrawer() {
    if (!m_console) return;
    const bool show = !m_console->isVisible();
    m_console->setVisible(show);
    if (show && m_workSplit) m_workSplit->setSizes({qMax(200, m_workSplit->height() - 240), 240});
}

void MainWindow::updateMockBadges(bool running, quint16 port) {
    if (m_sidebar) m_sidebar->setMockServerState(running, port);
    if (m_btnBarMock) {
        m_btnBarMock->setText(running ? QStringLiteral("● Mock :%1").arg(port) : QStringLiteral("● Mock"));
        m_btnBarMock->setProperty("tone", running ? QStringLiteral("ok") : QStringLiteral("dim"));
        m_btnBarMock->style()->unpolish(m_btnBarMock);
        m_btnBarMock->style()->polish(m_btnBarMock);
    }
}

void MainWindow::updateTrashBadges() {
    if (m_sidebar) m_sidebar->setTrashCount(m_trash.size());
    if (m_btnBarTrash) {
        m_btnBarTrash->setText(m_trash.isEmpty() ? QStringLiteral("Trash") : QStringLiteral("Trash (%1)").arg(m_trash.size()));
    }
}

void MainWindow::openTrashDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Trash — Recoverable Items"));
    configureSubWindow(&dlg, 720, 440);
    theme::applyNativeWindowStyle(&dlg, m_dark);

    auto* lay = new QVBoxLayout(&dlg);
    auto* list = new QListWidget(&dlg);
    auto refill = [&]() {
        list->clear();
        for (const auto& t : m_trash) {
            const QString when = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(t.deletedAt)).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
            list->addItem(QStringLiteral("[%1]  %2   (from %3  ·  %4)").arg(t.kind.toUpper(), t.name, t.collectionName, when));
        }
    };
    refill();
    lay->addWidget(list, 1);

    auto* row = new QHBoxLayout();
    auto* btnRestore = new QPushButton(QStringLiteral("Restore Selected"), &dlg);
    btnRestore->setObjectName(QStringLiteral("primary"));
    connect(btnRestore, &QPushButton::clicked, &dlg, [&]() {
        const int idx = list->currentRow();
        if (idx < 0 || idx >= m_trash.size()) return;
        const auto ti = m_trash.takeAt(idx);
        auto& cols = m_sidebar->collectionsMutable();
        core::Collection* targetCol = nullptr;
        for (auto& c : cols) if (c.id == ti.collectionId) { targetCol = &c; break; }
        if (ti.kind == QLatin1String("collection")) {
            cols.append(core::Collection::fromJson(ti.payload));
        } else if (ti.kind == QLatin1String("folder")) {
            if (!targetCol && !cols.isEmpty()) targetCol = &cols.first();
            if (targetCol) targetCol->folders.append(core::Folder::fromJson(ti.payload));
        } else {
            if (!targetCol && !cols.isEmpty()) targetCol = &cols.first();
            if (targetCol) targetCol->requests.append(core::RequestItem::fromJson(ti.payload));
        }
        m_storage->saveTrash(m_trash);
        m_sidebar->refreshTree();
        saveCollections();
        updateTrashBadges();
        refill();
        Toast::success(&dlg, QStringLiteral("Restored \"%1\"").arg(ti.name));
    });
    auto* btnDel = new QPushButton(QStringLiteral("Delete Permanently"), &dlg);
    connect(btnDel, &QPushButton::clicked, &dlg, [&]() {
        const int idx = list->currentRow();
        if (idx < 0 || idx >= m_trash.size()) return;
        m_trash.removeAt(idx);
        m_storage->saveTrash(m_trash);
        updateTrashBadges();
        refill();
    });
    auto* btnEmpty = new QPushButton(QStringLiteral("Empty Trash"), &dlg);
    connect(btnEmpty, &QPushButton::clicked, &dlg, [&]() {
        if (m_trash.isEmpty()) return;
        m_trash.clear();
        m_storage->saveTrash(m_trash);
        updateTrashBadges();
        refill();
    });
    row->addWidget(btnRestore);
    row->addWidget(btnDel);
    row->addStretch(1);
    row->addWidget(btnEmpty);
    auto* btnClose = new QPushButton(QStringLiteral("Close"), &dlg);
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
    row->addWidget(btnClose);
    lay->addLayout(row);
    dlg.exec();
}

void MainWindow::openCollectionOverview(const QString& collectionId, const QString& folderId) {
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* ct = qobject_cast<CollectionTab*>(m_tabs->widget(i));
            ct && ct->collectionId() == collectionId && ct->folderId() == folderId) {
            m_tabs->setCurrentIndex(i);
            return;
        }
    }
    const core::Collection* target = nullptr;
    for (const auto& c : m_sidebar->collections()) {
        if (c.id == collectionId) { target = &c; break; }
    }
    if (!target) return;
    auto* tab = new CollectionTab(*target, folderId, m_tabs, m_dark);
    connect(tab, &CollectionTab::saveRequested, this, &MainWindow::saveCollectionTab);
    connect(tab, &CollectionTab::exportDocsRequested, this, &MainWindow::exportCollectionDocs);
    connect(tab, &CollectionTab::runRequested, this, [this](CollectionTab* ct) {
        for (const auto& c : m_sidebar->collections()) {
            if (c.id != ct->collectionId()) continue;
            QList<core::RequestItem> list;
            if (ct->folderId().isEmpty()) {
                c.collectRequests(list);
            } else {
                std::function<void(const QList<core::Folder>&)> findF = [&](const QList<core::Folder>& fs) {
                    for (const auto& f : fs) {
                        if (f.id == ct->folderId()) { f.collectRequests(list); return; }
                        findF(f.folders);
                    }
                };
                findF(c.folders);
            }
            runItems(ct->targetName(), list, core::kvToMap(c.variables));
            break;
        }
    });
    connect(tab, &CollectionTab::titleChanged, this, [this](CollectionTab* ct, const QString& title) {
        const int idx = m_tabs->indexOf(ct);
        if (idx >= 0 && !title.isEmpty()) m_tabs->setTabText(idx, title);
    });
    const int idx = m_tabs->addTab(tab, tab->targetName());
    decorateTab(idx, tab, folderId.isEmpty() ? QStringLiteral("COL") : QStringLiteral("FLD"));
    m_tabs->setCurrentIndex(idx);
    QTimer::singleShot(0, this, &MainWindow::updateTabPlusPosition);
}

void MainWindow::saveCollectionTab(CollectionTab* tab) {
    if (!tab) return;
    for (auto& c : m_sidebar->collectionsMutable()) {
        if (c.id == tab->collectionId()) {
            tab->applyToCollection(c);
            const auto vars = core::kvToMap(c.variables);
            for (int i = 0; i < m_tabs->count(); ++i) {
                if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i)); rt && rt->boundCollectionId() == c.id) {
                    rt->setCollectionVars(vars);
                    updateTabBreadcrumb(rt);
                }
            }
            break;
        }
    }
    m_sidebar->refreshTree();
    saveCollections();
}

void MainWindow::saveAsRequest(RequestTab* tab) {
    if (!tab) return;
    auto& cols = m_sidebar->collectionsMutable();
    if (cols.isEmpty()) { m_sidebar->newCollection(); }
    if (cols.isEmpty()) return;
    QStringList names;
    for (const auto& c : cols) names << c.name;
    bool ok = false;
    const QString picked = dialogs::getItem(this, QStringLiteral("Save As"), QStringLiteral("Collection:"), names, 0, false, &ok);
    if (!ok) return;
    const int ci = names.indexOf(picked);
    if (ci < 0) return;
    const QString newName = dialogs::getText(this, QStringLiteral("Save As"), QStringLiteral("Request name:"),
                                                  QLineEdit::Normal, tab->itemName() + QStringLiteral(" copy"), &ok).trimmed();
    if (!ok || newName.isEmpty()) return;
    auto item = tab->toItem(newName);
    item.id = core::newId();
    cols[ci].requests.append(item);
    tab->bindItem(item.id, cols[ci].id, item.name);
    updateTabBreadcrumb(tab);
    tab->markClean();
    m_sidebar->refreshTree();
    saveCollections();
    Toast::success(this, QStringLiteral("Saved copy \"%1\" to %2").arg(item.name, cols[ci].name));
}

void MainWindow::updateTabBreadcrumb(RequestTab* tab) {
    if (!tab) return;
    const QString cid = tab->boundCollectionId();
    const QString rid = tab->boundItemId();
    if (cid.isEmpty()) { tab->setBreadcrumb({}); return; }
    for (const auto& c : m_sidebar->collections()) {
        if (c.id != cid) continue;
        std::function<QString(const QString&, const QList<core::Folder>&, const QList<core::RequestItem>&)> findPath =
            [&](const QString& prefix, const QList<core::Folder>& fs, const QList<core::RequestItem>& rs) -> QString {
                for (const auto& r : rs) if (r.id == rid) return prefix;
                for (const auto& f : fs) {
                    const QString hit = findPath(prefix + QStringLiteral(" / ") + f.name, f.folders, f.requests);
                    if (!hit.isEmpty()) return hit;
                }
                return {};
            };
        const QString p = findPath(c.name, c.folders, c.requests);
        tab->setBreadcrumb(p.isEmpty() ? c.name : p);
        tab->setInheritedContext(core::resolveInheritedContext(c, rid));
        return;
    }
    tab->setBreadcrumb({});
    tab->setInheritedContext({});
}

void MainWindow::syncHeaderWorkspaces() {
    if (!m_cmbWorkspace) return;
    m_cmbWorkspace->blockSignals(true);
    m_cmbWorkspace->clear();
    for (const auto& ws : m_workspaces.workspaces()) m_cmbWorkspace->addItem(ws.name);
    m_cmbWorkspace->addItem(QStringLiteral("+ Open / Create Folder Workspace…"));
    m_cmbWorkspace->addItem(QStringLiteral("↻ Sync to Workspace Folder Now"));
    m_cmbWorkspace->addItem(QStringLiteral("Open Workspace Folder"));
    m_cmbWorkspace->setCurrentIndex(qBound(0, m_workspaces.activeIndex(), m_workspaces.workspaces().size() - 1));
    m_cmbWorkspace->blockSignals(false);
}

void MainWindow::switchWorkspace(int idx) {
    if (idx < 0 || idx >= m_workspaces.workspaces().size()) return;
    m_workspaces.setActiveIndex(idx);
    reloadFromActiveWorkspace(true);
}

void MainWindow::addFolderWorkspace() {
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Select Workspace / Git Folder"));
    if (dir.isEmpty()) return;
    bool ok = false;
    const QString name = dialogs::getText(this, QStringLiteral("Workspace Name"),
        QStringLiteral("Name for %1:").arg(QFileInfo(dir).fileName()),
        QLineEdit::Normal, QFileInfo(dir).fileName(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    m_workspaces.addWorkspace(name, dir);
    // Seed folder with current data if it has no collections yet
    QList<core::Collection> existing;
    m_workspaces.loadFromFolder(&existing, nullptr, nullptr);
    if (existing.isEmpty()) {
        m_workspaces.syncToFolder(m_sidebar->collections(), m_sidebar->environments(), m_globals);
        Toast::success(this, QStringLiteral("Initialized Git-ready workspace \"%1\"").arg(name));
    } else {
        reloadFromActiveWorkspace(true);
    }
    syncHeaderWorkspaces();
}

void MainWindow::syncActiveWorkspaceNow() {
    QString err;
    if (m_workspaces.syncToFolder(m_sidebar->collections(), m_sidebar->environments(), m_globals, &err)) {
        Toast::success(this, QStringLiteral("Synced workspace to %1").arg(m_workspaces.activeWorkspace().path));
    } else {
        Toast::warning(this, err.isEmpty() ? QStringLiteral("Sync failed.") : err);
    }
}

void MainWindow::reloadFromActiveWorkspace(bool notify) {
    if (m_workspaces.activeIndex() == 0) {
        m_sidebar->setCollections(m_storage->loadCollections());
        m_sidebar->setEnvironments(m_storage->loadEnvironments());
        m_globals = m_storage->loadGlobals();
    } else {
        QList<core::Collection> cols;
        QList<core::Environment> envs;
        QList<core::KeyValue> globs;
        if (!m_workspaces.loadFromFolder(&cols, &envs, &globs)) return;
        m_sidebar->setCollections(cols);
        if (!envs.isEmpty()) m_sidebar->setEnvironments(envs);
        m_globals = globs;
    }
    syncHeaderEnvs();
    updateCounts();
    if (notify) {
        Toast::info(this, QStringLiteral("Loaded workspace \"%1\"").arg(m_workspaces.activeWorkspace().name));
    }
}

void MainWindow::recordTabHistory(QWidget* widget) {
    if (!widget || m_tabs->indexOf(widget) < 0) return;
    if (m_tabHistPos >= 0 && m_tabHistPos < m_tabHistory.size() && m_tabHistory[m_tabHistPos] == widget) return;
    while (m_tabHistory.size() > m_tabHistPos + 1) m_tabHistory.removeLast();
    m_tabHistory.append(widget);
    if (m_tabHistory.size() > 40) m_tabHistory.removeFirst();
    m_tabHistPos = m_tabHistory.size() - 1;
    updateNavButtons();
}

void MainWindow::navigateHistory(int dir) {
    if (m_tabHistory.isEmpty()) return;
    int next = m_tabHistPos + dir;
    while (next >= 0 && next < m_tabHistory.size()) {
        QWidget* target = m_tabHistory[next];
        const int idx = m_tabs->indexOf(target);
        if (idx >= 0) {
            m_navigatingHist = true;
            m_tabHistPos = next;
            m_tabs->setCurrentIndex(idx);
            m_navigatingHist = false;
            updateNavButtons();
            return;
        }
        m_tabHistory.removeAt(next);
        if (dir < 0) --next;
    }
    updateNavButtons();
}

void MainWindow::updateNavButtons() {
    if (m_btnHistBack) m_btnHistBack->setEnabled(m_tabHistPos > 0);
    if (m_btnHistFwd) m_btnHistFwd->setEnabled(m_tabHistPos >= 0 && m_tabHistPos + 1 < m_tabHistory.size());
}

void MainWindow::exportCollectionDocs(const QString& collectionId) {
    if (m_sidebar->collections().isEmpty()) {
        Toast::info(this, QStringLiteral("No collections available to document."));
        return;
    }
    const core::Collection* target = nullptr;
    if (!collectionId.isEmpty()) {
        for (const auto& c : m_sidebar->collections()) {
            if (c.id == collectionId) { target = &c; break; }
        }
    } else {
        QStringList names;
        for (const auto& c : m_sidebar->collections()) names << c.name;
        bool ok = false;
        const QString pick = dialogs::getItem(this, QStringLiteral("Export Documentation"),
                                                   QStringLiteral("Collection:"), names, 0, false, &ok);
        if (!ok) return;
        for (const auto& c : m_sidebar->collections()) {
            if (c.name == pick) { target = &c; break; }
        }
    }
    if (!target) return;

    const QString slug = target->name.toLower().replace(QLatin1Char(' '), QLatin1Char('_'));
    QString selected;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export API Documentation"),
        slug + QStringLiteral("_docs.html"),
        QStringLiteral("HTML Documentation (*.html);;Markdown (*.md)"), &selected);
    if (path.isEmpty()) return;

    const bool isMd = path.endsWith(QLatin1String(".md"), Qt::CaseInsensitive) || selected.contains(QLatin1String("Markdown"));
    const QString content = isMd ? core::exportCollectionMarkdown(*target) : core::exportCollectionHtml(*target);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        dialogs::warning(this, QStringLiteral("Export failed"), f.errorString());
        return;
    }
    f.write(content.toUtf8());
    Toast::success(this, QStringLiteral("Exported docs to %1").arg(QFileInfo(path).fileName()));
}

void MainWindow::importCollection() {
    const QStringList paths = QFileDialog::getOpenFileNames(this, QStringLiteral("Import collections"), {},
                                                            QStringLiteral("API definitions (*.json *.yaml *.yml *.har);;All files (*)"));
    if (paths.isEmpty()) return;
    importFiles(paths);
}

void MainWindow::importFiles(const QStringList& paths) {
    int imported = 0;
    for (const auto& p : paths) {
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QString err;
        auto data = core::parseDefinitionFile(QString::fromUtf8(f.readAll()), &err);
        if (data.is_null()) {
            dialogs::warning(this, QStringLiteral("Import failed"), QFileInfo(p).fileName() + QStringLiteral(": ") + err);
            continue;
        }
        const auto cols = core::detectAndImport(data);
        for (const auto& c : cols) {
            m_sidebar->collectionsMutable().append(c);
            imported += c.requestCount();
        }
    }
    if (imported > 0) {
        m_sidebar->refreshTree();
        saveCollections();
        m_lblStatus->setText(QStringLiteral("Imported %1 request(s).").arg(imported));
        Toast::success(this, QStringLiteral("Imported %1 request(s).").arg(imported));
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        for (const QUrl& u : event->mimeData()->urls()) {
            const QString ext = QFileInfo(u.toLocalFile()).suffix().toLower();
            if (ext == QLatin1String("json") || ext == QLatin1String("yaml") ||
                ext == QLatin1String("yml") || ext == QLatin1String("har")) {
                event->acceptProposedAction();
                return;
            }
        }
    }
    QMainWindow::dragEnterEvent(event);
}

void MainWindow::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const QUrl& u : event->mimeData()->urls()) {
        const QString p = u.toLocalFile();
        const QString ext = QFileInfo(p).suffix().toLower();
        if (ext == QLatin1String("json") || ext == QLatin1String("yaml") ||
            ext == QLatin1String("yml") || ext == QLatin1String("har")) {
            paths.append(p);
        }
    }
    if (!paths.isEmpty()) {
        importFiles(paths);
        event->acceptProposedAction();
        return;
    }
    QMainWindow::dropEvent(event);
}

void MainWindow::exportCollection(const QString& collectionId) {
    QList<core::Collection> targets;
    if (!collectionId.isEmpty()) {
        for (const auto& c : m_sidebar->collections()) if (c.id == collectionId) targets.append(c);
    } else {
        if (m_sidebar->collections().isEmpty()) return;
        QStringList names = {QStringLiteral("All collections")};
        for (const auto& c : m_sidebar->collections()) names << c.name;
        bool ok = false;
        const QString pick = dialogs::getItem(this, QStringLiteral("Export"), QStringLiteral("Collection:"), names, 0, false, &ok);
        if (!ok) return;
        if (pick == QLatin1String("All collections")) targets = m_sidebar->collections();
        else for (const auto& c : m_sidebar->collections()) if (c.name == pick) targets.append(c);
    }
    if (targets.isEmpty()) return;

    const QString def = (targets.size() == 1 ? targets.first().name : QStringLiteral("collections")).toLower().replace(QLatin1Char(' '), QLatin1Char('_')) + QStringLiteral(".postman_collection.json");
    QString selected;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export collection"), def,
                                                      QStringLiteral("Postman v2.1 (*.json);;Native format (*.json)"), &selected);
    if (path.isEmpty()) return;
    core::OrderedJson payload;
    if (selected.contains(QLatin1String("Native"))) {
        core::OrderedJson arr = core::OrderedJson::array();
        for (const auto& c : targets) arr.push_back(c.toJson());
        payload = {{"collections", arr}};
    } else {
        payload = core::exportPostman(targets);
    }
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(payload.dump(2).c_str());
        m_lblStatus->setText(QStringLiteral("Exported to ") + path);
        Toast::success(this, QStringLiteral("Exported to %1").arg(QFileInfo(path).fileName()));
    }
}

void MainWindow::exportWorkspaceBackup() {
    const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Export workspace backup"), QStringLiteral("api-tester-backup.json"), QStringLiteral("JSON (*.json)"));
    if (p.isEmpty()) return;
    if (m_storage->exportWorkspaceBackup(p)) {
        m_lblStatus->setText(QStringLiteral("Workspace backup saved to ") + p);
        Toast::success(this, QStringLiteral("Workspace backup saved."));
    } else dialogs::warning(this, QStringLiteral("Backup failed"), QStringLiteral("Could not write backup file."));
}

void MainWindow::importWorkspaceBackup() {
    const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Restore workspace backup"), {}, QStringLiteral("JSON (*.json)"));
    if (p.isEmpty()) return;
    QString err;
    if (!m_storage->importWorkspaceBackup(p, &err)) {
        dialogs::warning(this, QStringLiteral("Restore failed"), err);
        return;
    }
    m_settings = m_storage->loadSettings();
    loadData();
    m_lblStatus->setText(QStringLiteral("Workspace backup restored."));
    Toast::success(this, QStringLiteral("Workspace backup restored."));
}

void MainWindow::clearHistory() {
    if (dialogs::question(this, QStringLiteral("Clear history"), QStringLiteral("Delete every history entry?")) != QMessageBox::Yes) return;
    m_storage->clearHistory();
    m_sidebar->setHistory({});
    m_lblStatus->setText(QStringLiteral("History cleared."));
    Toast::info(this, QStringLiteral("History cleared."));
}

void MainWindow::openWebRunner(const QString& url) {
    if (!m_runnerWindow) {
        m_runnerWindow = new WebRunnerWindow(nullptr, url, m_dark, m_settings, m_browserState);
        connect(m_runnerWindow, &WebRunnerWindow::closed, this, [this]() {
            m_storage->saveBrowser(m_browserState);
            m_runnerWindow = nullptr;
        });
        connect(m_runnerWindow, &WebRunnerWindow::stateChanged, this, [this](const core::OrderedJson& s) {
            m_browserState = s;
            m_browserDirty = true;
        });
        connect(m_runnerWindow, &WebRunnerWindow::openInApiTesterRequested, this, [this](const QString& u) {
            if (u.trimmed().isEmpty()) return;
            core::RequestItem item;
            item.name = QStringLiteral("From Web Runner");
            item.method = QStringLiteral("GET");
            item.url = u.trimmed();
            newRequestTab(&item);
            show();
            raise();
            activateWindow();
        });
    } else if (!url.isEmpty()) {
        m_runnerWindow->addTab(url);
    }
    m_runnerWindow->show();
    m_runnerWindow->raise();
    m_runnerWindow->activateWindow();
}

void MainWindow::openSettings(const QString& page) {
    SettingsDialog dlg(m_settings, this, m_dark, m_storage);
    connect(&dlg, &SettingsDialog::applied, this, &MainWindow::applySettings);
    if (!page.isEmpty()) dlg.selectPage(page);
    dlg.exec();
}

void MainWindow::applySettings(const core::OrderedJson& values) {
    const bool needsRestart =
        core::jStr(m_settings, "gpu_mode") != core::jStr(values, "gpu_mode") ||
        core::jBool(m_settings, "smooth_scrolling", true) != core::jBool(values, "smooth_scrolling", true) ||
        core::jInt(m_settings, "web_cache_mb", 250) != core::jInt(values, "web_cache_mb", 250) ||
        core::jBool(m_settings, "persistent_cookies", true) != core::jBool(values, "persistent_cookies", true) ||
        core::jBool(m_settings, "verbose_logging", false) != core::jBool(values, "verbose_logging", false) ||
        core::jStr(m_settings, "extra_chromium_flags") != core::jStr(values, "extra_chromium_flags");

    m_settings = values;
    m_storage->setBackupEnabled(core::jBool(m_settings, "backup_on_save", true));
    m_storage->saveSettings(m_settings);
    applyTheme();
    statusBar()->setVisible(core::jBool(m_settings, "show_statusbar", true));
    {
        const QString tp = core::jStr(m_settings, "tab_position", QStringLiteral("top")).toLower();
        if (tp == QLatin1String("bottom")) m_tabs->setTabPosition(QTabWidget::South);
        else if (tp == QLatin1String("left")) m_tabs->setTabPosition(QTabWidget::West);
        else if (tp == QLatin1String("right")) m_tabs->setTabPosition(QTabWidget::East);
        else m_tabs->setTabPosition(QTabWidget::North);
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) rt->applySettings(m_settings);
    }
    if (m_runnerEmbed) m_runnerEmbed->applySettings(m_settings);
    if (m_runnerWindow) m_runnerWindow->applySettings(m_settings);
    m_sidebar->setHistory(m_storage->loadHistory(core::jInt(m_settings, "max_history", 300)));
    m_lblStatus->setText(needsRestart
        ? QStringLiteral("Settings saved. New Web Runner tabs / restart apply Chromium flag changes.")
        : QStringLiteral("Settings saved."));
    Toast::success(this, needsRestart
        ? QStringLiteral("Settings saved. Restart applies Chromium flag changes.")
        : QStringLiteral("Settings saved."));
}

void MainWindow::applyTheme() {
    m_dark = theme::applySettings(qApp, m_settings);
    theme::applyNativeWindowStyle(this, m_dark, true);
    // Smart adaptive title-bar/taskbar icon follows dark/light title bar contrast
    applyIcon(this, m_dark ? 1 : 0);
    refreshIcons();
    if (m_actTheme) m_actTheme->setChecked(m_dark);
    m_sidebar->setDark(m_dark);
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) rt->setDark(m_dark);
        else if (auto* ct = qobject_cast<CollectionTab*>(m_tabs->widget(i))) ct->setDark(m_dark);
        else if (auto* ws = qobject_cast<WebSocketTab*>(m_tabs->widget(i))) ws->setDark(m_dark);
        else if (auto* mq = qobject_cast<MqttTab*>(m_tabs->widget(i))) mq->setDark(m_dark);
        else if (auto* gr = qobject_cast<GrpcTab*>(m_tabs->widget(i))) gr->setDark(m_dark);
        else if (auto* wt = qobject_cast<WelcomeTab*>(m_tabs->widget(i))) wt->setDark(m_dark);
    }
    if (m_console) m_console->setDark(m_dark);
    if (m_btnBarConsole) {
        const bool hasErr = m_btnBarConsole->text().contains(QLatin1String("err"));
        m_btnBarConsole->setProperty("tone", hasErr ? QVariant(QStringLiteral("error")) : QVariant());
        m_btnBarConsole->style()->unpolish(m_btnBarConsole);
        m_btnBarConsole->style()->polish(m_btnBarConsole);
    }
    updateMockBadges(m_mockServer.isRunning(), m_mockServer.port());
    if (m_runnerEmbed) m_runnerEmbed->setDark(m_dark);
    if (m_runnerWindow) m_runnerWindow->setDark(m_dark);
    // Repaint header, status bar, and central widget cleanly after live palette/QSS switch
    if (m_appHeader) m_appHeader->update();
    if (statusBar()) statusBar()->update();
    update();
}

void MainWindow::toggleTheme() {
    m_settings["theme"] = m_actTheme->isChecked() ? "dark" : "light";
    m_storage->saveSettings(m_settings);
    applyTheme();
}

void MainWindow::zoomUi(int dir) {
    int sz = core::jInt(m_settings, "font_size", 10);
    sz = (dir == 0) ? 10 : qBound(7, sz + dir, 18);
    m_settings["font_size"] = sz;
    m_storage->saveSettings(m_settings);
    applyTheme();
}

void MainWindow::openCommandPalette() {
    QList<PaletteCommand> cmds = m_commands;
    cmds.append({QStringLiteral("Settings: Appearance"), {}, [this]() { openSettings(QStringLiteral("Appearance")); }});
    cmds.append({QStringLiteral("Settings: Web Runner"), {}, [this]() { openSettings(QStringLiteral("Web Runner")); }});
    cmds.append({QStringLiteral("Settings: Requests"), {}, [this]() { openSettings(QStringLiteral("Requests")); }});
    cmds.append({QStringLiteral("Settings: Rendering"), {}, [this]() { openSettings(QStringLiteral("Rendering")); }});
    cmds.append({QStringLiteral("Toggle Web Runner Fullscreen"), QStringLiteral("F11"), [this]() {
        openWebRunner();
        if (m_runnerWindow) m_runnerWindow->toggleFullscreen();
    }});
    CommandPalette dlg(cmds, this);
    dlg.exec();
}

void MainWindow::restoreSession() {
    if (core::jBool(m_settings, "restore_tabs", true)) {
        for (const auto& s : m_storage->loadSession()) {
            const auto item = core::RequestItem::fromJson(s);
            const QString colId = core::jStr(s, "_collection_id");
            auto* rt = newRequestTab(&item, colId);
            if (core::jBool(s, "_dirty", false) && rt) {
                const int idx = m_tabs->indexOf(rt);
                if (idx >= 0) m_tabs->setTabText(idx, item.name + QStringLiteral(" ●"));
            }
        }
    }
    if (m_tabs->count() == 0) newWelcomeTab();
}

void MainWindow::saveSession() {
    QList<core::OrderedJson> states;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i))) {
            auto st = rt->sessionState();
            QString name = m_tabs->tabText(i); name.remove(QStringLiteral(" ●"));
            st["name"] = name.toStdString();
            st["_collection_id"] = rt->boundCollectionId().toStdString();
            st["_dirty"] = rt->isDirty();
            states.append(st);
        }
    }
    m_storage->saveSession(states);
}

void MainWindow::showAbout() {
    dialogs::about(this, QStringLiteral("About ") + QString::fromLatin1(kAppName),
        QStringLiteral("<h3>%1 %2</h3>"
                       "<p>Native C++20 / Qt 6 desktop API client powered by libcurl (HTTP/1.1, HTTP/2, AWS SigV4, NTLM, Digest, SSE), "
                       "QJSEngine (pm.* scripting), Qt WebSockets, yaml-cpp, and Edge WebView2.</p>"
                       "<p>Data directory: <code>%3</code></p>")
            .arg(QString::fromLatin1(kAppName), QString::fromLatin1(kAppVersion), m_storage->dataDir()));
}

void MainWindow::closeEvent(QCloseEvent* event) {
    int dirty = 0;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* rt = qobject_cast<RequestTab*>(m_tabs->widget(i)); rt && rt->isDirty()) ++dirty;
    }
    if (dirty > 0 && core::jBool(m_settings, "confirm_on_quit", true)) {
        if (dialogs::question(this, QStringLiteral("Unsaved changes"),
                                  QStringLiteral("%1 tab(s) have unsaved changes. Quit anyway?").arg(dirty),
                                  QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }
    saveSession();
    m_settings["window_geometry"] = QString::fromLatin1(saveGeometry().toBase64()).toStdString();
    m_settings["window_maximized"] = isMaximized();
    if (m_splitter) {
        const auto sz = m_splitter->sizes();
        if (sz.size() == 2) m_settings["splitter_sizes"] = {sz[0], sz[1]};
    }
    m_storage->saveCollections(m_sidebar->collections());
    m_storage->saveEnvironments(m_sidebar->environments());
    m_storage->saveGlobals(m_globals);
    m_storage->saveCookies(m_engine.cookies());
    m_storage->saveSettings(m_settings);
    if (m_runnerWindow) {
        core::OrderedJson arr = core::OrderedJson::array();
        for (const auto& u : m_runnerWindow->openTabs()) arr.push_back(u.toStdString());
        m_browserState["tabs"] = arr;
    }
    m_storage->saveBrowser(m_browserState);
    flushDirtyState();

    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* ws = qobject_cast<WebSocketTab*>(m_tabs->widget(i))) ws->shutdown();
        if (auto* mq = qobject_cast<MqttTab*>(m_tabs->widget(i))) mq->shutdown();
    }
    m_monitors.stop();
    m_engine.shutdown();
    if (m_runnerEmbed) m_runnerEmbed->shutdown();
    if (m_runnerWindow) m_runnerWindow->close();
    event->accept();
}

} // namespace ui
