#pragma once

#include "core/mock_server.hpp"
#include "core/models.hpp"
#include "core/monitor.hpp"
#include "core/workspace_manager.hpp"
#include "core/request_engine.hpp"
#include "ui/collection_tab.hpp"
#include "ui/command_palette.hpp"
#include "ui/console_drawer.hpp"
#include "ui/request_tab.hpp"
#include "ui/sidebar.hpp"
#include "ui/web_runner.hpp"
#include "ui/websocket_tab.hpp"
#include "ui/welcome_tab.hpp"

#include <QAction>
#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

#include <functional>

namespace ui {

inline constexpr const char* kAppName = "API Tester";
inline constexpr const char* kAppVersion = "4.0 (C++ / Qt 6)";

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(core::Storage* storage, QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void buildUi();
    QWidget* buildTitleBar();
    QWidget* buildTopHeader();
    QWidget* buildNavRail();
    void updateTitleBarIcons();
    void updateResponsiveLayout();
    void syncHeaderEnvs();
    void refreshIcons();
    void buildMenu();
    void buildToolbar();
    QAction* addMenuAct(QMenu* menu, const QString& text, const QString& shortcut, std::function<void()> fn);
    QAction* addTbAct(const QString& text, const QString& tip, std::function<void()> fn);

    void loadData();
    void saveCollections();
    void flushDirtyState();
    void updateCounts();

    RequestTab* newRequestTab(const core::RequestItem* item = nullptr, const QString& collectionId = {});
    WebSocketTab* newWebSocketTab();
    void newMqttTab();
    void newGrpcTab();
    void openOpenApiEditor();
    WelcomeTab* newWelcomeTab();
    void openRequest(const core::RequestItem& item, const QString& collectionId);
    void openCollectionOverview(const QString& collectionId, const QString& folderId = {});
    void saveCollectionTab(CollectionTab* tab);
    void saveAsRequest(RequestTab* tab);
    void openGlobalSearch();
    void toggleConsoleDrawer();
    void openTrashDialog();
    void updateTrashBadges();
    void updateMockBadges(bool running, quint16 port);
    void recordTabHistory(QWidget* widget);
    void navigateHistory(int dir);
    void updateNavButtons();
    void updateTabBreadcrumb(RequestTab* tab);
    void syncHeaderWorkspaces();
    void switchWorkspace(int idx);
    void addFolderWorkspace();
    void syncActiveWorkspaceNow();
    void reloadFromActiveWorkspace(bool notify);
    void toggleSplitLayout();
    void openHistoryEntry(const core::HistoryEntry& entry);
    void closeTab(int index);
    void showTabMenu(const QPoint& pos);
    void decorateTab(int idx, QWidget* tab, const QString& method = {});
    void updateTabMethodBadge(int idx, const QString& method);
    void updateTabPlusPosition();
    void updateLayoutButtonText();
    void setTabLabel(QWidget* tab, const QString& title = {});
    RequestTab* currentRequestTab() const;

    void saveCurrentRequest(RequestTab* tab = nullptr);
    void runCollectionPrompt();
    void runItems(const QString& title, const QList<core::RequestItem>& items, const QMap<QString, QString>& colVars);
    void manageEnvironments();
    void manageCookies();
    void openMockServer();
    void openLoadTester();
    void openRequestCompare();
    void openMonitors();
    void importCollection();
    void importFiles(const QStringList& paths);
    void exportCollection(const QString& collectionId = {});
    void exportCollectionDocs(const QString& collectionId = {});
    void exportWorkspaceBackup();
    void importWorkspaceBackup();
    void clearHistory();
    void openWebRunner(const QString& url = {});
    void openSettings(const QString& page = {});
    void applySettings(const core::OrderedJson& values);
    void applyTheme();
    void toggleTheme();
    void zoomUi(int dir);
    void openCommandPalette();
    void restoreSession();
    void saveSession();
    void showAbout();
    core::Collection starterCollection() const;

    core::Storage* m_storage = nullptr;
    core::OrderedJson m_settings;
    core::OrderedJson m_browserState;
    bool m_dark = true;
    core::RequestEngine m_engine;
    core::MockServer m_mockServer;
    core::MonitorScheduler m_monitors;
    core::WorkspaceManager m_workspaces;
    QList<core::KeyValue> m_globals;
    QList<core::TrashItem> m_trash;
    QList<QWidget*> m_tabHistory;
    int m_tabHistPos = -1;
    bool m_navigatingHist = false;

    bool m_historyDirty = false;
    bool m_browserDirty = false;
    QTimer* m_flushTimer = nullptr;

    Sidebar* m_sidebar = nullptr;
    QWidget* m_titleBar = nullptr;
    QLabel* m_lblTitleIcon = nullptr;
    QPushButton* m_btnTitleTheme = nullptr;
    QPushButton* m_btnTitleMin = nullptr;
    QPushButton* m_btnTitleMax = nullptr;
    QPushButton* m_btnTitleClose = nullptr;
    QWidget* m_appHeader = nullptr;
    QPushButton* m_searchWrap = nullptr;
    QLabel* m_lblHdrSearchText = nullptr;
    QLabel* m_lblHdrSearchKey = nullptr;
    QLabel* m_lblHdrEnv = nullptr;
    QComboBox* m_cmbWorkspace = nullptr;
    QComboBox* m_cmbEnv = nullptr;
    QPushButton* m_btnHeaderEnv = nullptr;
    QPushButton* m_btnHeaderTheme = nullptr;
    QPushButton* m_btnHeaderSettings = nullptr;
    QToolButton* m_btnTabPlus = nullptr;
    QPushButton* m_btnTabLayout = nullptr;
    QWidget* m_navRail = nullptr;
    QList<QPair<QToolButton*, QString>> m_railButtons;
    QList<QPair<QAction*, QString>> m_tbIcons;
    QSplitter* m_splitter = nullptr;
    QSplitter* m_workSplit = nullptr;
    QTabWidget* m_tabs = nullptr;
    ConsoleDrawer* m_console = nullptr;
    QToolButton* m_btnHistBack = nullptr;
    QToolButton* m_btnHistFwd = nullptr;
    QPushButton* m_btnBarConsole = nullptr;
    QPushButton* m_btnBarMock = nullptr;
    QPushButton* m_btnBarTrash = nullptr;
    QToolBar* m_toolbar = nullptr;
    QDockWidget* m_runnerDock = nullptr;
    WebRunnerEmbed* m_runnerEmbed = nullptr;
    WebRunnerWindow* m_runnerWindow = nullptr;

    QAction* m_actTheme = nullptr;
    QAction* m_actSidebar = nullptr;
    QAction* m_actSplitLayout = nullptr;
    QLabel* m_lblStatus = nullptr;
    QLabel* m_lblEnv = nullptr;
    QLabel* m_lblCounts = nullptr;

    QList<PaletteCommand> m_commands;
    class QAbstractNativeEventFilter* m_ncFilter = nullptr;
};

} // namespace ui
