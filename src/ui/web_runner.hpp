#pragma once

#include "core/models.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidget>

namespace ui {

bool webRunnerAvailable();

// Single native Edge WebView2 tab (gracefully shows hint if runtime is unavailable)
class WebTab : public QWidget {
    Q_OBJECT
public:
    explicit WebTab(QWidget* parent = nullptr, const QString& url = {},
                    bool dark = true, const core::OrderedJson& settings = core::OrderedJson::object());
    ~WebTab() override;

    void navigate(const QString& url);
    void reload();
    void hardReload();
    void stop();
    void back();
    void forward();
    void openDevTools();
    void setZoom(double factor);
    double zoom() const { return m_zoom; }

    // Manual mute toggle vs automatic background mute
    void setMuted(bool muted);
    bool isMuted() const { return m_userMuted; }
    void setPinned(bool pinned) { m_pinned = pinned; }
    bool isPinned() const { return m_pinned; }
    void setForceDarkPreview(bool enabled);
    bool isForceDarkPreview() const { return m_forceDarkPreview; }
    bool isLoading() const { return m_loading; }
    void setBackgroundState(bool isBackground, bool freezeBg, bool muteBg);

    void setDevice(int width, int height);
    void runJs(const QString& code, std::function<void(const QString&)> cb = {});
    void findText(const QString& text, bool forward = true, bool caseSensitive = false,
                  std::function<void(int, int)> onCount = {});
    void clearSiteData();
    void captureScreenshot(const QString& path);
    void captureScreenshotToClipboard();
    void printToPdf(const QString& path);
    void setAutoReload(int seconds);
    int autoReloadSeconds() const { return m_autoReloadSec; }
    void cancelDownload(const QString& id);
    void applySettings(const core::OrderedJson& settings);
    void setDark(bool dark);
    void shutdown();

    QString currentUrl() const { return m_url; }
    QString title() const { return m_title; }
    void setViewportBounds();

signals:
    void urlChanged(const QString& url);
    void titleChanged(const QString& title);
    void statusChanged(const QString& text);
    void loadStarted();
    void loadFinished(bool ok);
    void consoleMessage(const QString& line);
    void fullscreenRequested(bool on);
    void newWindowRequested(const QString& url);
    void downloadUpdated(const QString& id, const QString& filePath, qint64 received, qint64 total, const QString& state);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void initWebView();
    void applyProfileSettings();
    void applyEffectiveMute();
    void applyForceDarkPreview();
    void positionDevToolsWindow();

    struct Impl;
    Impl* m_impl = nullptr;

    QString m_url;
    QString m_title = QStringLiteral("New tab");
    bool m_dark = true;
    core::OrderedJson m_settings;
    double m_zoom = 1.0;
    bool m_userMuted = false;
    bool m_bgMuted = false;
    bool m_pinned = false;
    bool m_forceDarkPreview = false;
    bool m_loading = false;
    bool m_isSuspended = false;
    bool m_initialized = false;
    int m_autoReloadSec = 0;
    QTimer* m_autoReload = nullptr;
    QWidget* m_hostWidget = nullptr;
};

class WebRunnerWindow : public QMainWindow {
    Q_OBJECT
public:
    WebRunnerWindow(QWidget* parent = nullptr, const QString& url = {},
                    bool dark = true, const core::OrderedJson& settings = core::OrderedJson::object(),
                    const core::OrderedJson& state = core::OrderedJson::object());

    WebTab* addTab(const QString& url = {}, bool background = false);
    QStringList openTabs() const;
    void loadUrl(const QString& url);
    void toggleFullscreen();
    void applySettings(const core::OrderedJson& settings);
    void setDark(bool dark);

signals:
    void closed();
    void stateChanged(const core::OrderedJson& state);
    void openInApiTesterRequested(const QString& url);

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void buildUi();
    void registerShortcuts();
    void refreshBookmarks();
    void toggleBookmark();
    void syncBookmarkButton(const QString& url);
    void recordHistory(const QString& url, const QString& title);
    void scanLocalPorts();
    void applyLiveReload();
    void applyTabPosition();
    void applyConsoleDockSide();
    void updateBackgroundTabStates();
    void enterFullscreen();
    void exitFullscreen();
    void toggleConsole(int force = -1);
    void toggleDownloads(int force = -1);
    void showTabContextMenu(const QPoint& pos);
    void updateTabAppearance(WebTab* tab);
    void updateSecurityBadge(const QString& url);
    void showSecurityMenu();
    void updateLoadingBar();
    void rebuildConsoleView();
    void updateConsoleBadge();
    void updateResponsiveToolbar();
    void refreshIcons();
    void onDownloadUpdated(WebTab* tab, const QString& id, const QString& filePath,
                           qint64 received, qint64 total, const QString& state);
    void zoomCurrent(double delta, bool reset = false);
    WebTab* currentTab() const;

    bool m_dark = true;
    core::OrderedJson m_settings;
    core::OrderedJson m_state;
    bool m_presentation = false;
    QByteArray m_prevGeo;
    bool m_prevMaximized = false;
    bool m_prevToolbar = true;
    bool m_prevBookmarks = true;
    bool m_prevStatusbar = true;
    QStringList m_closedUrls;

    QToolBar* m_toolbar = nullptr;
    QPushButton* m_btnBack = nullptr;
    QPushButton* m_btnForward = nullptr;
    QPushButton* m_btnReload = nullptr;
    QPushButton* m_btnHome = nullptr;
    QComboBox* m_cmbPreset = nullptr;
    QPushButton* m_btnSecurity = nullptr;
    QLineEdit* m_txtUrl = nullptr;
    QPushButton* m_btnBookmark = nullptr;
    QPushButton* m_btnSendToApi = nullptr;
    QComboBox* m_cmbDevice = nullptr;
    QPushButton* m_btnZoomOut = nullptr;
    QLabel* m_lblZoom = nullptr;
    QPushButton* m_btnZoomIn = nullptr;
    QPushButton* m_btnConsole = nullptr;
    QPushButton* m_btnFullscreen = nullptr;
    QToolButton* m_btnMore = nullptr;
    QList<QPair<int, QAction*>> m_responsiveActions;
    QToolButton* m_btnCornerPlus = nullptr;
    QProgressBar* m_loadBar = nullptr;
    QWidget* m_bookmarkBar = nullptr;
    QHBoxLayout* m_bookmarkLayout = nullptr;
    QSplitter* m_contentSplitter = nullptr;
    QTabWidget* m_tabs = nullptr;
    QWidget* m_findBar = nullptr;
    QLineEdit* m_txtFind = nullptr;
    QCheckBox* m_chkFindCase = nullptr;
    QLabel* m_lblFindCount = nullptr;
    QPushButton* m_btnFindPrev = nullptr;
    QPushButton* m_btnFindNext = nullptr;
    QPushButton* m_btnFindClose = nullptr;
    QWidget* m_downloadsPanel = nullptr;
    QPushButton* m_btnDlClose = nullptr;
    QListWidget* m_listDownloads = nullptr;
    struct DownloadEntry {
        QString id;
        QString filePath;
        QString state;
        qint64 received = 0;
        qint64 total = 0;
        WebTab* tab = nullptr;
        QListWidgetItem* item = nullptr;
    };
    QMap<QString, DownloadEntry> m_downloads;
    struct ConsoleEntry {
        QString level; // error | warn | info | log | eval
        QString text;
    };
    QList<ConsoleEntry> m_consoleEntries;
    int m_consoleErrors = 0;
    int m_consoleWarnings = 0;
    QLabel* m_lblConsoleBadge = nullptr;
    QWidget* m_consolePanel = nullptr;
    QComboBox* m_cmbConsoleLevel = nullptr;
    QLineEdit* m_txtConsoleFilter = nullptr;
    QPushButton* m_btnConsoleClose = nullptr;
    QPlainTextEdit* m_txtConsole = nullptr;
    QLineEdit* m_txtEval = nullptr;
    QLabel* m_lblStatus = nullptr;
    QFileSystemWatcher* m_watcher = nullptr;
    QTimer* m_reloadDebounce = nullptr;
};

class WebRunnerEmbed : public QWidget {
    Q_OBJECT
public:
    WebRunnerEmbed(QWidget* parent = nullptr, const QString& url = {},
                   bool dark = true, const core::OrderedJson& settings = core::OrderedJson::object());

    void loadUrl(const QString& url);
    void applySettings(const core::OrderedJson& settings);
    void setDark(bool dark);
    void shutdown();

signals:
    void detachRequested(const QString& url);

private:
    QLineEdit* m_txtUrl = nullptr;
    WebTab* m_tab = nullptr;
};

} // namespace ui
