#include "ui/web_runner.hpp"
#include "core/models.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCompleter>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QClipboard>
#include <QImage>
#include <QKeySequence>
#include <QMenu>
#include <QPointer>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStatusBar>
#include <QStringListModel>
#include <QTabBar>
#include <QTcpSocket>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cstring>

#ifdef HAS_WEBVIEW2
#include <windows.h>
#include <objbase.h>
#include <shlwapi.h>
#include <WebView2.h>
#include <atomic>
#include <string>

namespace {

// Strict COM callback helper: checks expected IID properly (returns E_NOINTERFACE otherwise).
template <typename Interface, typename... Args>
class WV2Handler final : public Interface {
public:
    using Func = std::function<HRESULT(Args...)>;
    WV2Handler(const IID& expectedIid, Func fn)
        : m_expectedIid(expectedIid), m_fn(std::move(fn)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, m_expectedIid)) {
            *ppv = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = --m_ref;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override {
        return m_fn ? m_fn(args...) : S_OK;
    }

private:
    IID m_expectedIid;
    std::atomic<ULONG> m_ref{1};
    Func m_fn;
};

// Minimal WRL-free ICoreWebView2EnvironmentOptions implementation so MinGW passes
// GPU mode, smooth scrolling, cache size, verbose logging, and extra Chromium flags!
class WV2EnvOptions final : public ICoreWebView2EnvironmentOptions {
public:
    explicit WV2EnvOptions(const std::wstring& args)
        : m_args(args), m_lang(), m_targetVersion(L"100.0.1185.0") {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2EnvironmentOptions)) {
            *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = --m_ref;
        if (r == 0) delete this;
        return r;
    }

    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* value) override {
        return copyWstr(m_args, value);
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR value) override {
        m_args = value ? value : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* value) override {
        return copyWstr(m_lang, value);
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR value) override {
        m_lang = value ? value : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* value) override {
        return copyWstr(m_targetVersion, value);
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR value) override {
        m_targetVersion = value ? value : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* allow) override {
        if (!allow) return E_POINTER;
        *allow = m_allowSso;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL allow) override {
        m_allowSso = allow;
        return S_OK;
    }

private:
    static HRESULT copyWstr(const std::wstring& src, LPWSTR* out) {
        if (!out) return E_POINTER;
        const size_t bytes = (src.size() + 1) * sizeof(wchar_t);
        auto* buf = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        if (!buf) return E_OUTOFMEMORY;
        std::memcpy(buf, src.c_str(), bytes);
        *out = buf;
        return S_OK;
    }

    std::atomic<ULONG> m_ref{1};
    std::wstring m_args;
    std::wstring m_lang;
    std::wstring m_targetVersion;
    BOOL m_allowSso = FALSE;
};

using CreateEnvFn = HRESULT(STDAPICALLTYPE*)(
    PCWSTR browserExecutableFolder,
    PCWSTR userDataFolder,
    ICoreWebView2EnvironmentOptions* environmentOptions,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* environmentCreatedHandler);

CreateEnvFn loadWebView2CreateFn() {
    static CreateEnvFn fn = nullptr;
    static bool tried = false;
    if (tried) return fn;
    tried = true;
    HMODULE mod = LoadLibraryW(L"WebView2Loader.dll");
    if (!mod) return nullptr;
    FARPROC raw = GetProcAddress(mod, "CreateCoreWebView2EnvironmentWithOptions");
    if (raw) {
        std::memcpy(&fn, &raw, sizeof(fn));
    }
    return fn;
}

QString wstrToQ(LPCWSTR ws) {
    return ws ? QString::fromWCharArray(ws) : QString();
}

std::wstring qToWstr(const QString& s) {
    return s.toStdWString();
}

// Build a deduplicated Chromium command line from settings (merging --enable/disable-features)
std::wstring buildBrowserArgs(const core::OrderedJson& settings) {
    QStringList switches;
    QStringList enableFeatures;
    QStringList disableFeatures;

    auto addUnique = [](QStringList& list, const QString& val) {
        if (!val.isEmpty() && !list.contains(val)) list.append(val);
    };
    auto takeFlags = [&](const QString& raw) {
        for (const QString& tok : raw.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts)) {
            if (tok.startsWith(QLatin1String("--enable-features="))) {
                for (const auto& f : tok.mid(18).split(QLatin1Char(','), Qt::SkipEmptyParts)) addUnique(enableFeatures, f);
            } else if (tok.startsWith(QLatin1String("--disable-features="))) {
                for (const auto& f : tok.mid(19).split(QLatin1Char(','), Qt::SkipEmptyParts)) addUnique(disableFeatures, f);
            } else {
                addUnique(switches, tok);
            }
        }
    };

    const int cacheMb = std::max(32, core::jInt(settings, "web_cache_mb", 250));
    addUnique(switches, QStringLiteral("--disk-cache-size=%1").arg(static_cast<qint64>(cacheMb) * 1024LL * 1024LL));
    addUnique(switches, QStringLiteral("--autoplay-policy=no-user-gesture-required"));
    addUnique(switches, QStringLiteral("--disable-background-timer-throttling"));
    addUnique(switches, QStringLiteral("--disable-renderer-backgrounding"));

    if (core::jBool(settings, "smooth_scrolling", true)) {
        addUnique(switches, QStringLiteral("--enable-smooth-scrolling"));
    } else {
        addUnique(switches, QStringLiteral("--disable-smooth-scrolling"));
    }

    const QString gpu = core::jStr(settings, "gpu_mode", QStringLiteral("auto")).toLower();
    if (gpu == QLatin1String("software")) {
        addUnique(switches, QStringLiteral("--disable-gpu"));
        addUnique(switches, QStringLiteral("--disable-gpu-compositing"));
    } else {
        addUnique(switches, QStringLiteral("--ignore-gpu-blocklist"));
        addUnique(switches, QStringLiteral("--enable-gpu-rasterization"));
        addUnique(switches, QStringLiteral("--enable-zero-copy"));
        if (gpu == QLatin1String("gpu")) {
            addUnique(switches, QStringLiteral("--use-angle=d3d11"));
        }
    }

    if (core::jBool(settings, "verbose_logging", false)) {
        addUnique(switches, QStringLiteral("--enable-logging"));
        addUnique(switches, QStringLiteral("--v=1"));
    } else {
        addUnique(switches, QStringLiteral("--log-level=3"));
        addUnique(switches, QStringLiteral("--disable-logging"));
    }

    // Apply user's extra Chromium flags last so they can override defaults
    takeFlags(core::jStr(settings, "extra_chromium_flags"));

    if (!enableFeatures.isEmpty()) switches.append(QStringLiteral("--enable-features=") + enableFeatures.join(QLatin1Char(',')));
    if (!disableFeatures.isEmpty()) switches.append(QStringLiteral("--disable-features=") + disableFeatures.join(QLatin1Char(',')));
    return qToWstr(switches.join(QLatin1Char(' ')));
}

// Find a DevTools top-level window and dock it neatly to the right/bottom of the host window
struct DevToolsDockReq {
    RECT hostRect;
    bool bottom;
    QSet<HWND> preExisting;
};

void dockNewDevToolsWindow(HWND hostHwnd, bool bottom) {
    RECT hr{};
    if (!GetWindowRect(hostHwnd, &hr)) return;
    const int hw = hr.right - hr.left;
    const int hh = hr.bottom - hr.top;

    struct Ctx { int left, top, w, h; bool bottom; bool moved; } ctx;
    ctx.bottom = bottom;
    ctx.moved = false;
    if (bottom) {
        ctx.left = hr.left;
        ctx.top = hr.top + static_cast<int>(hh * 0.58);
        ctx.w = hw;
        ctx.h = std::max(240, static_cast<int>(hh * 0.42));
    } else {
        ctx.left = hr.left + static_cast<int>(hw * 0.58);
        ctx.top = hr.top;
        ctx.w = std::max(360, static_cast<int>(hw * 0.42));
        ctx.h = hh;
    }

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (!IsWindowVisible(hwnd)) return TRUE;
        wchar_t title[256] = {};
        if (GetWindowTextW(hwnd, title, 255) > 0) {
            const QString t = QString::fromWCharArray(title);
            if (t.startsWith(QLatin1String("DevTools"))) {
                MoveWindow(hwnd, c->left, c->top, c->w, c->h, TRUE);
                c->moved = true;
                return FALSE;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
}

} // namespace
#endif // HAS_WEBVIEW2

namespace ui {

namespace {

const QList<QPair<QString, QString>> kPresets = {
    {QStringLiteral("React / Next"), QStringLiteral("http://localhost:3000")},
    {QStringLiteral("Vite"), QStringLiteral("http://localhost:5173")},
    {QStringLiteral("Angular"), QStringLiteral("http://localhost:4200")},
    {QStringLiteral("Vue CLI"), QStringLiteral("http://localhost:8080")},
    {QStringLiteral("Django / Flask"), QStringLiteral("http://localhost:8000")},
    {QStringLiteral("Flask alt"), QStringLiteral("http://localhost:5000")},
    {QStringLiteral("Svelte"), QStringLiteral("http://localhost:5174")},
    {QStringLiteral("Storybook"), QStringLiteral("http://localhost:6006")},
    {QStringLiteral("Nuxt"), QStringLiteral("http://localhost:3001")},
    {QStringLiteral("Express"), QStringLiteral("http://localhost:4000")},
};

const QList<int> kScanPorts = {3000, 3001, 3333, 4000, 4173, 4200, 5000, 5001, 5173, 5174, 6006, 7000, 7777, 8000, 8001, 8080, 8081, 8100, 8888, 9000};

struct DevicePreset { QString name; int w; int h; };
const QList<DevicePreset> kDevices = {
    {QStringLiteral("Responsive"), 0, 0},
    {QStringLiteral("iPhone SE"), 375, 667},
    {QStringLiteral("iPhone 15"), 393, 852},
    {QStringLiteral("Pixel 8"), 412, 915},
    {QStringLiteral("iPad Air"), 820, 1180},
    {QStringLiteral("Laptop"), 1366, 768},
    {QStringLiteral("Desktop HD"), 1920, 1080},
};

QString normalizeUrl(const QString& raw, const QString& searchPrefix) {
    QString url = raw;
    // Strip control chars / CRLF before normalizing
    url.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1F\\x7F]")));
    url = url.trimmed();
    if (url.isEmpty()) return {};
    static const QStringList prefixes = {
        QStringLiteral("http://"), QStringLiteral("https://"), QStringLiteral("file://"),
        QStringLiteral("about:"), QStringLiteral("edge://"), QStringLiteral("data:"),
    };
    for (const auto& p : prefixes) if (url.startsWith(p, Qt::CaseInsensitive)) return url;
    // Smart local port shortcuts: ":3000", ":3000/api", "3000", "3000/docs"
    static const QRegularExpression portRe(QStringLiteral("^:?(\\d{2,5})(/.*)?$"));
    if (const auto m = portRe.match(url); m.hasMatch()) {
        const int port = m.captured(1).toInt();
        if (port >= 1 && port <= 65535) {
            return QStringLiteral("http://localhost:%1%2").arg(port).arg(m.captured(2));
        }
    }
    if (url.startsWith(QLatin1String("localhost"), Qt::CaseInsensitive) &&
        (url.size() == 9 || url[9] == QLatin1Char(':') || url[9] == QLatin1Char('/'))) {
        return QStringLiteral("http://") + url;
    }
    if (url.contains(QLatin1Char(' ')) || (!url.contains(QLatin1Char('.')) && !url.contains(QLatin1Char(':')))) {
        const QString pfx = searchPrefix.isEmpty() ? QStringLiteral("https://duckduckgo.com/?q=") : searchPrefix;
        return pfx + QString::fromLatin1(QUrl::toPercentEncoding(url));
    }
    return QStringLiteral("http://") + url;
}

QTabWidget::TabPosition tabPosFromSettings(const core::OrderedJson& settings) {
    const QString tp = core::jStr(settings, "tab_position", QStringLiteral("top")).toLower();
    if (tp == QLatin1String("bottom")) return QTabWidget::South;
    if (tp == QLatin1String("left")) return QTabWidget::West;
    if (tp == QLatin1String("right")) return QTabWidget::East;
    return QTabWidget::North;
}

} // namespace

bool webRunnerAvailable() {
#ifdef HAS_WEBVIEW2
    return loadWebView2CreateFn() != nullptr;
#else
    return false;
#endif
}

struct WebTab::Impl {
#ifdef HAS_WEBVIEW2
    ICoreWebView2Environment* env = nullptr;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;
    bool ready = false;
    bool persistentCookies = true;
    QString pendingUrl;

    EventRegistrationToken tokSource{};
    EventRegistrationToken tokTitle{};
    EventRegistrationToken tokNavStarting{};
    EventRegistrationToken tokNavCompleted{};
    EventRegistrationToken tokFullScreen{};
    EventRegistrationToken tokNewWindow{};
    EventRegistrationToken tokWebMsg{};
    EventRegistrationToken tokWebRes{};
    EventRegistrationToken tokCertErr{};
    EventRegistrationToken tokDownload{};
    bool eventsHooked = false;
    bool certHooked = false;
    bool downloadHooked = false;
    QMap<QString, ICoreWebView2DownloadOperation*> activeDownloads;

    void clearCookiesIfEphemeral() {
        if (persistentCookies || !webview) return;
        ICoreWebView2_2* w2 = nullptr;
        if (SUCCEEDED(webview->QueryInterface(IID_ICoreWebView2_2, reinterpret_cast<void**>(&w2))) && w2) {
            ICoreWebView2CookieManager* mgr = nullptr;
            if (SUCCEEDED(w2->get_CookieManager(&mgr)) && mgr) {
                mgr->DeleteAllCookies();
                mgr->Release();
            }
            w2->Release();
        }
    }

    void releaseAll() {
        clearCookiesIfEphemeral();
        if (webview && eventsHooked) {
            webview->remove_SourceChanged(tokSource);
            webview->remove_DocumentTitleChanged(tokTitle);
            webview->remove_NavigationStarting(tokNavStarting);
            webview->remove_NavigationCompleted(tokNavCompleted);
            webview->remove_ContainsFullScreenElementChanged(tokFullScreen);
            webview->remove_NewWindowRequested(tokNewWindow);
            webview->remove_WebMessageReceived(tokWebMsg);
            webview->remove_WebResourceRequested(tokWebRes);
            eventsHooked = false;
        }
        if (webview && certHooked) {
            ICoreWebView2_14* w14 = nullptr;
            if (SUCCEEDED(webview->QueryInterface(IID_ICoreWebView2_14, reinterpret_cast<void**>(&w14))) && w14) {
                w14->remove_ServerCertificateErrorDetected(tokCertErr);
                w14->Release();
            }
            certHooked = false;
        }
        if (webview && downloadHooked) {
            ICoreWebView2_4* w4 = nullptr;
            if (SUCCEEDED(webview->QueryInterface(IID_ICoreWebView2_4, reinterpret_cast<void**>(&w4))) && w4) {
                w4->remove_DownloadStarting(tokDownload);
                w4->Release();
            }
            downloadHooked = false;
        }
        for (auto it = activeDownloads.begin(); it != activeDownloads.end(); ++it) {
            if (it.value()) it.value()->Release();
        }
        activeDownloads.clear();
        if (controller) { controller->Close(); controller->Release(); controller = nullptr; }
        if (webview) { webview->Release(); webview = nullptr; }
        if (env) { env->Release(); env = nullptr; }
        ready = false;
    }
#endif
    ~Impl() {
#ifdef HAS_WEBVIEW2
        releaseAll();
#endif
    }
};

WebTab::WebTab(QWidget* parent, const QString& url, bool dark, const core::OrderedJson& settings)
    : QWidget(parent), m_impl(new Impl()), m_url(url), m_dark(dark), m_settings(settings) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    m_autoReload = new QTimer(this);
    connect(m_autoReload, &QTimer::timeout, this, &WebTab::reload);

    m_hostWidget = new QWidget(this);
    m_hostWidget->setAttribute(Qt::WA_NativeWindow, true);
    lay->addWidget(m_hostWidget, 1);

#ifdef HAS_WEBVIEW2
    m_impl->persistentCookies = core::jBool(m_settings, "persistent_cookies", true);
    m_impl->pendingUrl = normalizeUrl(url, core::jStr(m_settings, "web_runner_search"));
    if (!webRunnerAvailable()) {
        auto* msg = new QLabel(QStringLiteral(
            "<h3>WebView2 Runtime or WebView2Loader.dll not found</h3>"
            "<p>Ensure WebView2Loader.dll is next to APITester.exe and Microsoft Edge WebView2 Runtime is installed.</p>"), m_hostWidget);
        msg->setAlignment(Qt::AlignCenter);
        msg->setWordWrap(true);
        auto* hl = new QVBoxLayout(m_hostWidget);
        hl->addWidget(msg);
    }
#else
    auto* msg = new QLabel(QStringLiteral("<h3>Web Runner unavailable on this build</h3>"), m_hostWidget);
    msg->setAlignment(Qt::AlignCenter);
    auto* hl = new QVBoxLayout(m_hostWidget);
    hl->addWidget(msg);
#endif
}

WebTab::~WebTab() {
    shutdown();
    delete m_impl;
    m_impl = nullptr;
}

void WebTab::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!m_initialized) {
        m_initialized = true;
        initWebView();
    }
    setViewportBounds();
}

void WebTab::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    setViewportBounds();
}

void WebTab::setViewportBounds() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->controller && m_hostWidget) {
        RECT r{};
        GetClientRect(reinterpret_cast<HWND>(m_hostWidget->winId()), &r);
        m_impl->controller->put_Bounds(r);
    }
#endif
}

void WebTab::initWebView() {
#ifdef HAS_WEBVIEW2
    auto createFn = loadWebView2CreateFn();
    if (!createFn || !m_hostWidget) return;

    const bool persist = core::jBool(m_settings, "persistent_cookies", true);
    m_impl->persistentCookies = persist;
    // Use persistent ~/.api_tester/webview2 when persistent_cookies is ON,
    // or a session-only temp profile when OFF!
    const QString profileDir = persist
        ? (core::dataDirPath() + QStringLiteral("/webview2"))
        : (QDir::tempPath() + QStringLiteral("/api_tester_wv2_session_%1").arg(QCoreApplication::applicationPid()));
    QDir().mkpath(profileDir);

    const HWND hwnd = reinterpret_cast<HWND>(m_hostWidget->winId());
    QPointer<WebTab> self(this);

    auto* envHandler = new WV2Handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
        IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
        [self, hwnd](HRESULT res, ICoreWebView2Environment* env) -> HRESULT {
            if (!self || !self->m_impl) return S_OK;
            if (FAILED(res) || !env) {
                emit self->statusChanged(QStringLiteral("WebView2 failed to initialize (0x%1)").arg(static_cast<unsigned>(res), 0, 16));
                return S_OK;
            }
            self->m_impl->env = env;
            env->AddRef();

            auto* ctrlHandler = new WV2Handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
                IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                [self](HRESULT cres, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (!self || !self->m_impl) return S_OK;
                    if (FAILED(cres) || !ctrl) {
                        emit self->statusChanged(QStringLiteral("WebView2 controller error"));
                        return S_OK;
                    }
                    self->m_impl->controller = ctrl;
                    ctrl->AddRef();
                    ctrl->get_CoreWebView2(&self->m_impl->webview);
                    self->m_impl->ready = true;
                    self->setViewportBounds();
                    self->applyProfileSettings();

                    ICoreWebView2* wv = self->m_impl->webview;

                    // Standard navigation/title/console events
                    wv->add_SourceChanged(
                        new WV2Handler<ICoreWebView2SourceChangedEventHandler, ICoreWebView2*, ICoreWebView2SourceChangedEventArgs*>(
                            IID_ICoreWebView2SourceChangedEventHandler,
                            [self](ICoreWebView2* v, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
                                if (!self) return S_OK;
                                LPWSTR uri = nullptr;
                                if (SUCCEEDED(v->get_Source(&uri)) && uri) {
                                    self->m_url = wstrToQ(uri);
                                    CoTaskMemFree(uri);
                                    emit self->urlChanged(self->m_url);
                                }
                                return S_OK;
                            }), &self->m_impl->tokSource);

                    wv->add_DocumentTitleChanged(
                        new WV2Handler<ICoreWebView2DocumentTitleChangedEventHandler, ICoreWebView2*, IUnknown*>(
                            IID_ICoreWebView2DocumentTitleChangedEventHandler,
                            [self](ICoreWebView2* v, IUnknown*) -> HRESULT {
                                if (!self) return S_OK;
                                LPWSTR t = nullptr;
                                if (SUCCEEDED(v->get_DocumentTitle(&t)) && t) {
                                    self->m_title = wstrToQ(t);
                                    CoTaskMemFree(t);
                                    emit self->titleChanged(self->m_title);
                                }
                                return S_OK;
                            }), &self->m_impl->tokTitle);

                    wv->add_NavigationStarting(
                        new WV2Handler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(
                            IID_ICoreWebView2NavigationStartingEventHandler,
                            [self](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT {
                                if (!self) return S_OK;
                                self->m_loading = true;
                                emit self->loadStarted();
                                return S_OK;
                            }), &self->m_impl->tokNavStarting);

                    wv->add_NavigationCompleted(
                        new WV2Handler<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
                            IID_ICoreWebView2NavigationCompletedEventHandler,
                            [self](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                                if (!self) return S_OK;
                                self->m_loading = false;
                                BOOL ok = FALSE;
                                if (args) args->get_IsSuccess(&ok);
                                if (self->m_forceDarkPreview) self->applyForceDarkPreview();
                                emit self->loadFinished(ok != FALSE);
                                emit self->statusChanged(ok ? (self->m_title.isEmpty() ? self->m_url : self->m_title)
                                                            : (QStringLiteral("Failed to load ") + self->m_url));
                                return S_OK;
                            }), &self->m_impl->tokNavCompleted);

                    wv->add_ContainsFullScreenElementChanged(
                        new WV2Handler<ICoreWebView2ContainsFullScreenElementChangedEventHandler, ICoreWebView2*, IUnknown*>(
                            IID_ICoreWebView2ContainsFullScreenElementChangedEventHandler,
                            [self](ICoreWebView2* v, IUnknown*) -> HRESULT {
                                if (!self) return S_OK;
                                BOOL fs = FALSE;
                                v->get_ContainsFullScreenElement(&fs);
                                emit self->fullscreenRequested(fs != FALSE);
                                return S_OK;
                            }), &self->m_impl->tokFullScreen);

                    wv->add_NewWindowRequested(
                        new WV2Handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
                            IID_ICoreWebView2NewWindowRequestedEventHandler,
                            [self](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                if (!self) return S_OK;
                                LPWSTR uri = nullptr;
                                if (args && SUCCEEDED(args->get_Uri(&uri)) && uri) {
                                    const QString u = wstrToQ(uri);
                                    CoTaskMemFree(uri);
                                    args->put_Handled(TRUE);
                                    emit self->newWindowRequested(u);
                                }
                                return S_OK;
                            }), &self->m_impl->tokNewWindow);

                    wv->add_WebMessageReceived(
                        new WV2Handler<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
                            IID_ICoreWebView2WebMessageReceivedEventHandler,
                            [self](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                if (!self) return S_OK;
                                LPWSTR msg = nullptr;
                                if (args && SUCCEEDED(args->TryGetWebMessageAsString(&msg)) && msg) {
                                    emit self->consoleMessage(wstrToQ(msg));
                                    CoTaskMemFree(msg);
                                }
                                return S_OK;
                            }), &self->m_impl->tokWebMsg);

                    // Request interception: wires web_block_images AND web_custom_headers live!
                    wv->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
                    wv->add_WebResourceRequested(
                        new WV2Handler<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*>(
                            IID_ICoreWebView2WebResourceRequestedEventHandler,
                            [self](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                                if (!self || !self->m_impl || !self->m_impl->env || !args) return S_OK;
                                if (core::jBool(self->m_settings, "web_block_images", false)) {
                                    COREWEBVIEW2_WEB_RESOURCE_CONTEXT ctx = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL;
                                    if (SUCCEEDED(args->get_ResourceContext(&ctx)) &&
                                        ctx == COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE) {
                                        ICoreWebView2WebResourceResponse* blocked = nullptr;
                                        if (SUCCEEDED(self->m_impl->env->CreateWebResourceResponse(
                                                nullptr, 403, L"Blocked", L"", &blocked)) && blocked) {
                                            args->put_Response(blocked);
                                            blocked->Release();
                                            return S_OK;
                                        }
                                    }
                                }
                                if (self->m_settings.contains("web_custom_headers") &&
                                    self->m_settings["web_custom_headers"].is_array() &&
                                    !self->m_settings["web_custom_headers"].empty()) {
                                    ICoreWebView2WebResourceRequest* req = nullptr;
                                    if (SUCCEEDED(args->get_Request(&req)) && req) {
                                        ICoreWebView2HttpRequestHeaders* hdrs = nullptr;
                                        if (SUCCEEDED(req->get_Headers(&hdrs)) && hdrs) {
                                            for (const auto& h : self->m_settings["web_custom_headers"]) {
                                                if (!core::jBool(h, "enabled", true)) continue;
                                                const QString k = core::jStr(h, "key").trimmed();
                                                if (k.isEmpty()) continue;
                                                const QString v = core::jStr(h, "value");
                                                hdrs->SetHeader(qToWstr(k).c_str(), qToWstr(v).c_str());
                                            }
                                            hdrs->Release();
                                        }
                                        req->Release();
                                    }
                                }
                                return S_OK;
                            }), &self->m_impl->tokWebRes);

                    self->m_impl->eventsHooked = true;

                    // Certificate error handling: wires ignore_cert_errors live!
                    ICoreWebView2_14* w14 = nullptr;
                    if (SUCCEEDED(wv->QueryInterface(IID_ICoreWebView2_14, reinterpret_cast<void**>(&w14))) && w14) {
                        w14->add_ServerCertificateErrorDetected(
                            new WV2Handler<ICoreWebView2ServerCertificateErrorDetectedEventHandler, ICoreWebView2*, ICoreWebView2ServerCertificateErrorDetectedEventArgs*>(
                                IID_ICoreWebView2ServerCertificateErrorDetectedEventHandler,
                                [self](ICoreWebView2*, ICoreWebView2ServerCertificateErrorDetectedEventArgs* args) -> HRESULT {
                                    if (!self || !args) return S_OK;
                                    const bool ignore = core::jBool(self->m_settings, "ignore_cert_errors", true);
                                    args->put_Action(ignore
                                        ? COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_ALWAYS_ALLOW
                                        : COREWEBVIEW2_SERVER_CERTIFICATE_ERROR_ACTION_CANCEL);
                                    return S_OK;
                                }), &self->m_impl->tokCertErr);
                        self->m_impl->certHooked = true;
                        w14->Release();
                    }

                    // Downloads panel hook via ICoreWebView2_4
                    ICoreWebView2_4* w4 = nullptr;
                    if (SUCCEEDED(wv->QueryInterface(IID_ICoreWebView2_4, reinterpret_cast<void**>(&w4))) && w4) {
                        w4->add_DownloadStarting(
                            new WV2Handler<ICoreWebView2DownloadStartingEventHandler, ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs*>(
                                IID_ICoreWebView2DownloadStartingEventHandler,
                                [self](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT {
                                    if (!self || !self->m_impl || !args) return S_OK;
                                    ICoreWebView2DownloadOperation* op = nullptr;
                                    if (FAILED(args->get_DownloadOperation(&op)) || !op) return S_OK;

                                    const QString dlId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                                    LPWSTR pathW = nullptr;
                                    QString resultPath;
                                    if (SUCCEEDED(args->get_ResultFilePath(&pathW)) && pathW) {
                                        resultPath = wstrToQ(pathW);
                                        CoTaskMemFree(pathW);
                                    }
                                    args->put_Handled(TRUE); // suppress default Edge popup; use our panel

                                    op->AddRef();
                                    self->m_impl->activeDownloads.insert(dlId, op);
                                    emit self->downloadUpdated(dlId, resultPath, 0, 0, QStringLiteral("In Progress"));

                                    EventRegistrationToken tokBytes{};
                                    op->add_BytesReceivedChanged(
                                        new WV2Handler<ICoreWebView2BytesReceivedChangedEventHandler, ICoreWebView2DownloadOperation*, IUnknown*>(
                                            IID_ICoreWebView2BytesReceivedChangedEventHandler,
                                            [self, dlId, resultPath](ICoreWebView2DownloadOperation* d, IUnknown*) -> HRESULT {
                                                if (!self || !d) return S_OK;
                                                INT64 recv = 0;
                                                INT64 total = 0;
                                                d->get_BytesReceived(&recv);
                                                d->get_TotalBytesToReceive(&total);
                                                emit self->downloadUpdated(dlId, resultPath, recv, total, QStringLiteral("In Progress"));
                                                return S_OK;
                                            }), &tokBytes);

                                    EventRegistrationToken tokState{};
                                    op->add_StateChanged(
                                        new WV2Handler<ICoreWebView2StateChangedEventHandler, ICoreWebView2DownloadOperation*, IUnknown*>(
                                            IID_ICoreWebView2StateChangedEventHandler,
                                            [self, dlId, resultPath](ICoreWebView2DownloadOperation* d, IUnknown*) -> HRESULT {
                                                if (!self || !self->m_impl || !d) return S_OK;
                                                COREWEBVIEW2_DOWNLOAD_STATE st = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
                                                d->get_State(&st);
                                                INT64 recv = 0, total = 0;
                                                d->get_BytesReceived(&recv);
                                                d->get_TotalBytesToReceive(&total);
                                                QString stateStr = QStringLiteral("In Progress");
                                                if (st == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) stateStr = QStringLiteral("Completed");
                                                else if (st == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED) stateStr = QStringLiteral("Interrupted");
                                                emit self->downloadUpdated(dlId, resultPath, recv, total, stateStr);
                                                if (st != COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS) {
                                                    if (auto* stored = self->m_impl->activeDownloads.take(dlId)) stored->Release();
                                                }
                                                return S_OK;
                                            }), &tokState);

                                    op->Release();
                                    return S_OK;
                                }), &self->m_impl->tokDownload);
                        self->m_impl->downloadHooked = true;
                        w4->Release();
                    }

                    // Console log bridge
                    wv->AddScriptToExecuteOnDocumentCreated(
                        LR"JS(
                        (function(){
                          if(window.__apiTesterHooked) return;
                          window.__apiTesterHooked = true;
                          ['log','warn','error','info'].forEach(function(lvl){
                            const orig = console[lvl];
                            console[lvl] = function(){
                              try {
                                const msg = Array.from(arguments).map(a => typeof a === 'object' ? JSON.stringify(a) : String(a)).join(' ');
                                window.chrome.webview.postMessage('['+lvl+'] ' + msg);
                              } catch(e){}
                              return orig.apply(console, arguments);
                            };
                          });
                        })();
                        )JS", nullptr);

                    if (!self->m_impl->pendingUrl.isEmpty()) self->navigate(self->m_impl->pendingUrl);
                    return S_OK;
                });

            env->CreateCoreWebView2Controller(hwnd, ctrlHandler);
            ctrlHandler->Release();
            return S_OK;
        });

    auto* opts = new WV2EnvOptions(buildBrowserArgs(m_settings));
    const std::wstring wProfile = qToWstr(profileDir);
    createFn(nullptr, wProfile.c_str(), opts, envHandler);
    opts->Release();
    envHandler->Release();
#endif
}

void WebTab::applyProfileSettings() {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    ICoreWebView2Settings* s = nullptr;
    if (SUCCEEDED(m_impl->webview->get_Settings(&s)) && s) {
        s->put_IsScriptEnabled(!core::jBool(m_settings, "web_disable_js", false));
        s->put_AreDevToolsEnabled(TRUE);
        s->put_AreDefaultContextMenusEnabled(TRUE);
        s->put_IsZoomControlEnabled(TRUE);
        s->put_IsWebMessageEnabled(TRUE);
        s->Release();
    }
    const QString ua = core::jStr(m_settings, "web_user_agent");
    if (!ua.isEmpty()) {
        ICoreWebView2Settings2* s2 = nullptr;
        if (SUCCEEDED(m_impl->webview->QueryInterface(IID_ICoreWebView2Settings2, reinterpret_cast<void**>(&s2))) && s2) {
            const std::wstring wua = qToWstr(ua);
            s2->put_UserAgent(wua.c_str());
            s2->Release();
        }
    }
    setZoom(m_zoom);
    applyEffectiveMute();
#endif
}

void WebTab::applyEffectiveMute() {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    ICoreWebView2_8* w8 = nullptr;
    if (SUCCEEDED(m_impl->webview->QueryInterface(IID_ICoreWebView2_8, reinterpret_cast<void**>(&w8))) && w8) {
        w8->put_IsMuted((m_userMuted || m_bgMuted) ? TRUE : FALSE);
        w8->Release();
    }
#endif
}

void WebTab::setMuted(bool muted) {
    m_userMuted = muted;
    applyEffectiveMute();
}

void WebTab::setForceDarkPreview(bool enabled) {
    m_forceDarkPreview = enabled;
    applyForceDarkPreview();
}

void WebTab::applyForceDarkPreview() {
    if (m_forceDarkPreview) {
        runJs(QStringLiteral(
            "(function(){"
            "  var id='__apiTesterDarkPreview';"
            "  if(document.getElementById(id)) return;"
            "  var st=document.createElement('style');"
            "  st.id=id;"
            "  st.textContent='html{filter:invert(0.92) hue-rotate(180deg)!important;background:#111!important;}'"
            "    + 'img,video,picture,canvas,svg image,[style*=\"background-image\"]{filter:invert(1) hue-rotate(180deg)!important;}';"
            "  (document.head||document.documentElement).appendChild(st);"
            "})();"));
    } else {
        runJs(QStringLiteral(
            "(function(){var e=document.getElementById('__apiTesterDarkPreview');if(e)e.remove();})();"));
    }
}

void WebTab::setBackgroundState(bool isBackground, bool freezeBg, bool muteBg) {
    m_bgMuted = isBackground && muteBg;
    applyEffectiveMute();

#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->controller || !m_impl->webview) return;
    m_impl->controller->put_IsVisible(isBackground ? FALSE : TRUE);

    ICoreWebView2_3* w3 = nullptr;
    if (SUCCEEDED(m_impl->webview->QueryInterface(IID_ICoreWebView2_3, reinterpret_cast<void**>(&w3))) && w3) {
        if (isBackground && freezeBg && !m_isSuspended) {
            QPointer<WebTab> self(this);
            auto* h = new WV2Handler<ICoreWebView2TrySuspendCompletedHandler, HRESULT, BOOL>(
                IID_ICoreWebView2TrySuspendCompletedHandler,
                [self](HRESULT, BOOL ok) -> HRESULT {
                    if (self && ok) self->m_isSuspended = true;
                    return S_OK;
                });
            w3->TrySuspend(h);
            h->Release();
        } else if (!isBackground && m_isSuspended) {
            w3->Resume();
            m_isSuspended = false;
        }
        w3->Release();
    }
#else
    Q_UNUSED(freezeBg);
#endif
}

void WebTab::navigate(const QString& url) {
    const QString norm = normalizeUrl(url, core::jStr(m_settings, "web_runner_search"));
    if (norm.isEmpty()) return;
    m_url = norm;
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->ready && m_impl->webview) {
        const std::wstring wu = qToWstr(norm);
        m_impl->webview->Navigate(wu.c_str());
    } else if (m_impl) {
        m_impl->pendingUrl = norm;
    }
#endif
}

void WebTab::reload() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->webview) m_impl->webview->Reload();
#endif
}

void WebTab::hardReload() {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    QPointer<WebTab> self(this);
    auto* h = new WV2Handler<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, HRESULT, LPCWSTR>(
        IID_ICoreWebView2CallDevToolsProtocolMethodCompletedHandler,
        [self](HRESULT hr, LPCWSTR) -> HRESULT {
            if (FAILED(hr) && self && self->m_impl && self->m_impl->webview) {
                self->m_impl->webview->Reload();
            }
            return S_OK;
        });
    const HRESULT hr = m_impl->webview->CallDevToolsProtocolMethod(L"Page.reload", L"{\"ignoreCache\":true}", h);
    h->Release();
    if (FAILED(hr)) m_impl->webview->Reload();
#endif
}

void WebTab::stop() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->webview) m_impl->webview->Stop();
#endif
}

void WebTab::back() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->webview) m_impl->webview->GoBack();
#endif
}

void WebTab::forward() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->webview) m_impl->webview->GoForward();
#endif
}

void WebTab::positionDevToolsWindow() {
#ifdef HAS_WEBVIEW2
    const bool bottom = core::jStr(m_settings, "devtools_side", QStringLiteral("right")).toLower() == QLatin1String("bottom");
    QWidget* topWin = window();
    if (!topWin) return;
    const HWND hostHwnd = reinterpret_cast<HWND>(topWin->winId());
    // Wait briefly for the spawned DevTools HWND to appear, then dock it cleanly
    QTimer::singleShot(350, this, [hostHwnd, bottom]() {
        dockNewDevToolsWindow(hostHwnd, bottom);
    });
#endif
}

void WebTab::openDevTools() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->webview) {
        m_impl->webview->OpenDevToolsWindow();
        positionDevToolsWindow();
    }
#endif
}

void WebTab::setZoom(double factor) {
    m_zoom = qBound(0.25, factor, 5.0);
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->controller) m_impl->controller->put_ZoomFactor(m_zoom);
#endif
}

void WebTab::setDevice(int width, int height) {
    if (width > 0 && height > 0) {
        m_hostWidget->setFixedSize(width, height);
    } else {
        m_hostWidget->setMinimumSize(0, 0);
        m_hostWidget->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    }
    setViewportBounds();
}

void WebTab::runJs(const QString& code, std::function<void(const QString&)> cb) {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    QPointer<WebTab> self(this);
    const std::wstring wcode = qToWstr(code);
    auto* h = new WV2Handler<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(
        IID_ICoreWebView2ExecuteScriptCompletedHandler,
        [self, cb](HRESULT, LPCWSTR resultJson) -> HRESULT {
            if (self && cb) cb(wstrToQ(resultJson));
            return S_OK;
        });
    m_impl->webview->ExecuteScript(wcode.c_str(), h);
    h->Release();
#else
    Q_UNUSED(code); Q_UNUSED(cb);
#endif
}

void WebTab::findText(const QString& text, bool forward, bool caseSensitive,
                      std::function<void(int, int)> onCount) {
    if (text.isEmpty()) {
        if (onCount) onCount(0, 0);
        return;
    }
    const QString escaped = QString::fromStdString(core::OrderedJson(text.toStdString()).dump());
    const QString jsCase = caseSensitive ? QStringLiteral("true") : QStringLiteral("false");
    const QString jsBack = forward ? QStringLiteral("false") : QStringLiteral("true");
    const QString script = QStringLiteral(
        "(function(){"
        "  const needle = %1, cs = %2, back = %3;"
        "  let total = 0;"
        "  const norm = s => cs ? s : s.toLowerCase();"
        "  const n = norm(needle);"
        "  if (n.length > 0) {"
        "    const w = document.createTreeWalker(document.body || document.documentElement, NodeFilter.SHOW_TEXT, {"
        "      acceptNode: function(node) {"
        "        const p = node.parentElement;"
        "        if (!p) return NodeFilter.FILTER_REJECT;"
        "        const tag = p.tagName;"
        "        if (tag === 'SCRIPT' || tag === 'STYLE' || tag === 'NOSCRIPT') return NodeFilter.FILTER_REJECT;"
        "        return NodeFilter.FILTER_ACCEPT;"
        "      }"
        "    });"
        "    while (w.nextNode()) {"
        "      const t = norm(w.currentNode.nodeValue || '');"
        "      let pos = 0;"
        "      while ((pos = t.indexOf(n, pos)) !== -1) { total++; pos += n.length; }"
        "    }"
        "  }"
        "  const found = window.find(needle, cs, back, true);"
        "  const st = window.__apiTesterFind || (window.__apiTesterFind = {key:'', idx:0});"
        "  const key = (cs ? '1:' : '0:') + needle;"
        "  if (total === 0) { st.key = key; st.idx = 0; return '0/0'; }"
        "  if (st.key !== key) { st.key = key; st.idx = found ? 1 : 0; }"
        "  else if (found) { st.idx = back ? (st.idx <= 1 ? total : st.idx - 1) : (st.idx >= total ? 1 : st.idx + 1); }"
        "  return st.idx + '/' + total;"
        "})();").arg(escaped, jsCase, jsBack);
    runJs(script, [onCount](const QString& jsonRes) {
        if (!onCount) return;
        QString s = jsonRes;
        if (s.startsWith(QLatin1Char('"')) && s.endsWith(QLatin1Char('"')) && s.size() >= 2) {
            s = s.mid(1, s.size() - 2);
        }
        const auto parts = s.split(QLatin1Char('/'));
        if (parts.size() == 2) onCount(parts[0].toInt(), parts[1].toInt());
        else onCount(0, 0);
    });
}

void WebTab::clearSiteData() {
    runJs(QStringLiteral("try{localStorage.clear();sessionStorage.clear();}catch(e){}"));
    hardReload();
}

void WebTab::captureScreenshot(const QString& path) {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    QPointer<WebTab> self(this);
    IStream* stream = nullptr;
    if (SUCCEEDED(SHCreateStreamOnFileW(qToWstr(path).c_str(), STGM_CREATE | STGM_WRITE, &stream)) && stream) {
        auto* h = new WV2Handler<ICoreWebView2CapturePreviewCompletedHandler, HRESULT>(
            IID_ICoreWebView2CapturePreviewCompletedHandler,
            [self, stream, path](HRESULT hr) -> HRESULT {
                stream->Release();
                if (self) {
                    emit self->statusChanged(SUCCEEDED(hr) ? (QStringLiteral("Screenshot saved to ") + path)
                                                           : QStringLiteral("Screenshot failed"));
                }
                return S_OK;
            });
        m_impl->webview->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream, h);
        h->Release();
    }
#else
    Q_UNUSED(path);
#endif
}

void WebTab::printToPdf(const QString& path) {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    QPointer<WebTab> self(this);
    ICoreWebView2_7* w7 = nullptr;
    if (SUCCEEDED(m_impl->webview->QueryInterface(IID_ICoreWebView2_7, reinterpret_cast<void**>(&w7))) && w7) {
        auto* h = new WV2Handler<ICoreWebView2PrintToPdfCompletedHandler, HRESULT, BOOL>(
            IID_ICoreWebView2PrintToPdfCompletedHandler,
            [self, path](HRESULT, BOOL ok) -> HRESULT {
                if (self) {
                    emit self->statusChanged(ok ? (QStringLiteral("Saved PDF to ") + path)
                                                : QStringLiteral("PDF export failed"));
                }
                return S_OK;
            });
        w7->PrintToPdf(qToWstr(path).c_str(), nullptr, h);
        h->Release();
        w7->Release();
    }
#else
    Q_UNUSED(path);
#endif
}

void WebTab::captureScreenshotToClipboard() {
#ifdef HAS_WEBVIEW2
    if (!m_impl || !m_impl->webview) return;
    const QString tmpPath = QDir::tempPath() + QStringLiteral("/api_tester_shot_%1.png").arg(QCoreApplication::applicationPid());
    QPointer<WebTab> self(this);
    IStream* stream = nullptr;
    if (SUCCEEDED(SHCreateStreamOnFileW(qToWstr(tmpPath).c_str(), STGM_CREATE | STGM_WRITE, &stream)) && stream) {
        auto* h = new WV2Handler<ICoreWebView2CapturePreviewCompletedHandler, HRESULT>(
            IID_ICoreWebView2CapturePreviewCompletedHandler,
            [self, stream, tmpPath](HRESULT hr) -> HRESULT {
                stream->Release();
                if (SUCCEEDED(hr)) {
                    QImage img(tmpPath);
                    if (!img.isNull()) {
                        QGuiApplication::clipboard()->setImage(img);
                        if (self) emit self->statusChanged(QStringLiteral("Screenshot copied to clipboard (%1×%2)").arg(img.width()).arg(img.height()));
                    } else if (self) {
                        emit self->statusChanged(QStringLiteral("Screenshot clipboard load failed"));
                    }
                } else if (self) {
                    emit self->statusChanged(QStringLiteral("Screenshot failed"));
                }
                QFile::remove(tmpPath);
                return S_OK;
            });
        m_impl->webview->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream, h);
        h->Release();
    }
#endif
}

void WebTab::cancelDownload(const QString& id) {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->activeDownloads.contains(id)) {
        if (auto* op = m_impl->activeDownloads.value(id)) {
            op->Cancel();
        }
    }
#else
    Q_UNUSED(id);
#endif
}

void WebTab::setAutoReload(int seconds) {
    m_autoReloadSec = seconds;
    m_autoReload->stop();
    if (seconds > 0) m_autoReload->start(seconds * 1000);
}

void WebTab::applySettings(const core::OrderedJson& settings) {
    m_settings = settings;
    applyProfileSettings();
}

void WebTab::setDark(bool dark) {
    m_dark = dark;
}

void WebTab::shutdown() {
    m_autoReload->stop();
#ifdef HAS_WEBVIEW2
    if (m_impl) m_impl->releaseAll();
#endif
}

// ---------------------------------------------------------------------------
// WebRunnerWindow
// ---------------------------------------------------------------------------
WebRunnerWindow::WebRunnerWindow(QWidget* parent, const QString& url, bool dark,
                                 const core::OrderedJson& settings, const core::OrderedJson& state)
    : QMainWindow(parent), m_dark(dark), m_settings(settings), m_state(state) {
    setObjectName(QStringLiteral("webRunnerWindow"));
    setProperty("keepOwnIcon", true);
    setWindowTitle(QStringLiteral("Web Runner"));
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                   Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint |
                   Qt::WindowCloseButtonHint);
    setMinimumSize(480, 360);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    resize(1360, 880);
    setWindowIcon(webRunnerIcon());
    theme::applyNativeWindowStyle(this, m_dark, true);

    if (!m_state.is_object()) m_state = core::OrderedJson::object();
    if (!m_state.contains("bookmarks")) m_state["bookmarks"] = core::OrderedJson::array();
    if (!m_state.contains("history")) m_state["history"] = core::OrderedJson::array();
    if (!m_state.contains("tabs")) m_state["tabs"] = core::OrderedJson::array();
    if (!m_state.contains("zoom")) m_state["zoom"] = core::OrderedJson::object();

    const QString geoB64 = core::jStr(m_state, "window_geometry");
    if (!geoB64.isEmpty()) {
        restoreGeometry(QByteArray::fromBase64(geoB64.toLatin1()));
    }

    buildUi();
    registerShortcuts();

    int opened = 0;
    if (core::jBool(m_settings, "web_restore_tabs", true) && m_state["tabs"].is_array()) {
        for (const auto& t : m_state["tabs"]) {
            if (t.is_string()) {
                addTab(QString::fromStdString(t.get<std::string>()), opened > 0);
                ++opened;
                if (opened >= 8) break;
            }
        }
    }
    if (!url.isEmpty()) { addTab(url); ++opened; }
    if (opened == 0) addTab(core::jStr(m_settings, "web_runner_home", QStringLiteral("http://localhost:3000")));
    applyLiveReload();
    updateBackgroundTabStates();
    updateResponsiveToolbar();
}

void WebRunnerWindow::buildUi() {
    m_toolbar = new QToolBar(QStringLiteral("Navigation"), this);
    m_toolbar->setObjectName(QStringLiteral("wrToolbar"));
    m_toolbar->setMovable(false);
    m_toolbar->setIconSize(QSize(16, 16));
    const auto tbC = theme::colors(m_dark ? 1 : 0);
    m_toolbar->setStyleSheet(QStringLiteral(
        "QToolBar#wrToolbar { spacing: 4px; padding: 4px 6px; border-bottom: 1px solid %1; background: %2; }")
        .arg(tbC["border_soft"], tbC["bg"]));
    addToolBar(m_toolbar);

    auto addResp = [&](int minWidthPx, QAction* act) {
        if (act) m_responsiveActions.append({minWidthPx, act});
        return act;
    };
    auto mkIconBtn = [&](const QString& iconName, const QString& tip, auto fn, int w = 30, int minWinW = 0) {
        auto* b = new QPushButton(m_toolbar);
        b->setObjectName(QStringLiteral("flat"));
        b->setIcon(fluentIcon(iconName, m_dark, 16));
        b->setIconSize(QSize(16, 16));
        b->setToolTip(tip);
        if (w > 0) b->setFixedSize(w, 28);
        connect(b, &QPushButton::clicked, this, fn);
        QAction* act = m_toolbar->addWidget(b);
        if (minWinW > 0) addResp(minWinW, act);
        return b;
    };
    auto mkBtn = [&](const QString& text, const QString& tip, auto fn, int w = 32, int minWinW = 0) {
        auto* b = new QPushButton(text, m_toolbar);
        b->setObjectName(QStringLiteral("flat"));
        b->setToolTip(tip);
        b->setFixedHeight(28);
        if (w > 0) b->setMinimumWidth(w);
        connect(b, &QPushButton::clicked, this, fn);
        QAction* act = m_toolbar->addWidget(b);
        if (minWinW > 0) addResp(minWinW, act);
        return b;
    };

    m_btnBack = mkIconBtn(QStringLiteral("back"), QStringLiteral("Back (Alt+Left)"), [this]() { if (auto* t = currentTab()) t->back(); });
    m_btnForward = mkIconBtn(QStringLiteral("forward"), QStringLiteral("Forward (Alt+Right)"), [this]() { if (auto* t = currentTab()) t->forward(); });
    m_btnReload = mkIconBtn(QStringLiteral("reload"), QStringLiteral("Reload (F5) · Hard reload (Ctrl+F5) · Stop (Esc)"), [this]() {
        if (auto* t = currentTab()) {
            if (t->isLoading()) t->stop();
            else t->reload();
        }
    });
    m_btnHome = mkIconBtn(QStringLiteral("home"), QStringLiteral("Home"), [this]() {
        if (auto* t = currentTab()) t->navigate(core::jStr(m_settings, "web_runner_home", QStringLiteral("http://localhost:3000")));
    }, 30, 760);
    addResp(980, m_toolbar->addSeparator());

    m_cmbPreset = new QComboBox(m_toolbar);
    m_cmbPreset->setMinimumWidth(116);
    m_cmbPreset->setMaximumWidth(150);
    m_cmbPreset->setFixedHeight(28);
    m_cmbPreset->addItem(QStringLiteral("Dev servers"));
    for (const auto& [label, u] : kPresets) m_cmbPreset->addItem(label + QStringLiteral("  :") + u.section(QLatin1Char(':'), -1));
    m_cmbPreset->addItem(QStringLiteral("Scan localhost ports…"));
    connect(m_cmbPreset, qOverload<int>(&QComboBox::activated), this, [this](int idx) {
        if (idx <= 0) return;
        if (idx == m_cmbPreset->count() - 1) { scanLocalPorts(); }
        else {
            const QString u = kPresets[idx - 1].second;
            m_txtUrl->setText(u);
            (currentTab() ? currentTab() : addTab())->navigate(u);
        }
        m_cmbPreset->setCurrentIndex(0);
    });
    addResp(980, m_toolbar->addWidget(m_cmbPreset));

    // Origin / Security status pill right before the URL bar
    m_btnSecurity = new QPushButton(QStringLiteral("PAGE"), m_toolbar);
    m_btnSecurity->setObjectName(QStringLiteral("wrSecurityBadge"));
    m_btnSecurity->setCursor(Qt::PointingHandCursor);
    m_btnSecurity->setFixedHeight(24);
    m_btnSecurity->setToolTip(QStringLiteral("Site origin & quick actions"));
    connect(m_btnSecurity, &QPushButton::clicked, this, &WebRunnerWindow::showSecurityMenu);
    addResp(620, m_toolbar->addWidget(m_btnSecurity));

    m_txtUrl = new QLineEdit(m_toolbar);
    m_txtUrl->setFixedHeight(28);
    m_txtUrl->setMinimumWidth(90);
    m_txtUrl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_txtUrl->setPlaceholderText(QStringLiteral("http://localhost:3000, :5173, URL or search term"));
    m_txtUrl->setClearButtonEnabled(true);
    m_txtUrl->setFont(theme::monoFont(9));
    connect(m_txtUrl, &QLineEdit::returnPressed, this, [this]() {
        (currentTab() ? currentTab() : addTab())->navigate(m_txtUrl->text());
    });
    QStringList compUrls;
    for (const auto& p : kPresets) compUrls << p.second;
    if (m_state["history"].is_array()) {
        for (const auto& h : m_state["history"]) compUrls << core::jStr(h, "url");
    }
    auto* comp = new QCompleter(compUrls, m_txtUrl);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    comp->setFilterMode(Qt::MatchContains);
    m_txtUrl->setCompleter(comp);
    m_toolbar->addWidget(m_txtUrl);

    m_btnBookmark = mkIconBtn(QStringLiteral("star"), QStringLiteral("Bookmark (Ctrl+D)"), [this]() { toggleBookmark(); }, 30, 680);
    m_btnSendToApi = mkIconBtn(QStringLiteral("send"), QStringLiteral("Send current URL to API Tester (Ctrl+Shift+A)"), [this]() {
        const QString u = currentTab() ? currentTab()->currentUrl() : m_txtUrl->text().trimmed();
        if (!u.isEmpty()) emit openInApiTesterRequested(u);
    }, 30, 720);
    addResp(1120, m_toolbar->addSeparator());

    m_cmbDevice = new QComboBox(m_toolbar);
    m_cmbDevice->setFixedHeight(28);
    for (const auto& d : kDevices) m_cmbDevice->addItem(d.name);
    connect(m_cmbDevice, qOverload<int>(&QComboBox::activated), this, [this](int idx) {
        if (auto* t = currentTab(); t && idx >= 0 && idx < kDevices.size()) {
            t->setDevice(kDevices[idx].w, kDevices[idx].h);
        }
    });
    addResp(1120, m_toolbar->addWidget(m_cmbDevice));

    m_btnZoomOut = mkIconBtn(QStringLiteral("minus"), QStringLiteral("Zoom out (Ctrl+-)"), [this]() { zoomCurrent(-0.1); }, 26, 1180);
    m_lblZoom = new QLabel(QStringLiteral("100%"), m_toolbar);
    m_lblZoom->setFixedWidth(40);
    m_lblZoom->setAlignment(Qt::AlignCenter);
    addResp(1180, m_toolbar->addWidget(m_lblZoom));
    m_btnZoomIn = mkIconBtn(QStringLiteral("plus"), QStringLiteral("Zoom in (Ctrl+=)"), [this]() { zoomCurrent(0.1); }, 26, 1180);
    addResp(920, m_toolbar->addSeparator());

    mkBtn(QStringLiteral("DevTools"), QStringLiteral("Open WebView2 DevTools (F12)"), [this]() { if (auto* t = currentTab()) t->openDevTools(); }, 68, 920);
    m_btnConsole = mkBtn(QStringLiteral("Console"), QStringLiteral("Page console (Ctrl+Shift+J)"), [this]() { toggleConsole(); }, 64, 880);
    m_btnFullscreen = mkBtn(QStringLiteral("Fullscreen"), QStringLiteral("Presentation mode (F11 / Esc)"), [this]() { toggleFullscreen(); }, 74, 1040);

    m_btnMore = new QToolButton(m_toolbar);
    m_btnMore->setIcon(fluentIcon(QStringLiteral("more"), m_dark, 16));
    m_btnMore->setIconSize(QSize(16, 16));
    m_btnMore->setFixedSize(30, 28);
    m_btnMore->setToolTip(QStringLiteral("More browser actions"));
    m_btnMore->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(m_btnMore);
    menu->addAction(QStringLiteral("New tab (Ctrl+T)"), [this]() { addTab(core::jStr(m_settings, "web_runner_home")); });
    menu->addAction(QStringLiteral("Hard reload (bypass cache)"), [this]() { if (auto* t = currentTab()) t->hardReload(); });
    menu->addAction(QStringLiteral("Reopen closed tab (Ctrl+Shift+T)"), [this]() { if (!m_closedUrls.isEmpty()) addTab(m_closedUrls.takeLast()); });
    menu->addAction(QStringLiteral("Send URL to API Tester"), [this]() {
        const QString u = currentTab() ? currentTab()->currentUrl() : m_txtUrl->text().trimmed();
        if (!u.isEmpty()) emit openInApiTesterRequested(u);
    });
    menu->addSeparator();
    auto* actDarkPreview = menu->addAction(QStringLiteral("Force dark mode preview (CSS)"));
    actDarkPreview->setCheckable(true);
    connect(menu, &QMenu::aboutToShow, this, [this, actDarkPreview]() {
        actDarkPreview->setChecked(currentTab() && currentTab()->isForceDarkPreview());
    });
    connect(actDarkPreview, &QAction::triggered, this, [this](bool checked) {
        if (auto* t = currentTab()) {
            t->setForceDarkPreview(checked);
            m_lblStatus->setText(checked ? QStringLiteral("Force dark preview enabled for this tab")
                                         : QStringLiteral("Force dark preview disabled"));
        }
    });
    menu->addSeparator();
    menu->addAction(QStringLiteral("Save screenshot…"), [this]() {
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Save screenshot"), QDir::homePath() + QStringLiteral("/web-runner.png"), QStringLiteral("PNG (*.png)"));
        if (!p.isEmpty() && currentTab()) currentTab()->captureScreenshot(p);
    });
    menu->addAction(QStringLiteral("Copy screenshot to clipboard"), [this]() {
        if (auto* t = currentTab()) t->captureScreenshotToClipboard();
    });
    menu->addAction(QStringLiteral("Save page as PDF…"), [this]() {
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Save PDF"), QDir::homePath() + QStringLiteral("/page.pdf"), QStringLiteral("PDF (*.pdf)"));
        if (!p.isEmpty() && currentTab()) currentTab()->printToPdf(p);
    });
    menu->addAction(QStringLiteral("Downloads"), [this]() { toggleDownloads(); });
    auto* mAuto = menu->addMenu(QStringLiteral("Auto-reload"));
    for (const auto& [label, secs] : QList<QPair<QString, int>>{
             {QStringLiteral("Off"), 0}, {QStringLiteral("Every 1s"), 1}, {QStringLiteral("Every 2s"), 2},
             {QStringLiteral("Every 5s"), 5}, {QStringLiteral("Every 15s"), 15}, {QStringLiteral("Every 60s"), 60}}) {
        mAuto->addAction(label, [this, secs]() {
            if (auto* t = currentTab()) {
                t->setAutoReload(secs);
                updateTabAppearance(t);
                m_lblStatus->setText(secs > 0 ? QStringLiteral("Auto-reload: every %1s").arg(secs) : QStringLiteral("Auto-reload: off"));
            }
        });
    }
    menu->addAction(QStringLiteral("Open DevTools (F12)"), [this]() { if (auto* t = currentTab()) t->openDevTools(); });
    menu->addAction(QStringLiteral("Toggle Console (Ctrl+Shift+J)"), [this]() { toggleConsole(); });
    menu->addAction(QStringLiteral("Toggle Fullscreen (F11)"), [this]() { toggleFullscreen(); });
    menu->addAction(QStringLiteral("Toggle Bookmark (Ctrl+D)"), [this]() { toggleBookmark(); });
    auto* mDev = menu->addMenu(QStringLiteral("Viewport / Device"));
    for (int di = 0; di < kDevices.size(); ++di) {
        mDev->addAction(kDevices[di].name, [this, di]() {
            if (auto* t = currentTab()) t->setDevice(kDevices[di].w, kDevices[di].h);
        });
    }
    auto* mZm = menu->addMenu(QStringLiteral("Zoom"));
    mZm->addAction(QStringLiteral("Zoom In (Ctrl+=)"), [this]() { zoomCurrent(0.1); });
    mZm->addAction(QStringLiteral("Zoom Out (Ctrl+-)"), [this]() { zoomCurrent(-0.1); });
    mZm->addAction(QStringLiteral("Reset Zoom (Ctrl+0)"), [this]() { zoomCurrent(0.0, true); });
    menu->addSeparator();
    menu->addAction(QStringLiteral("Clear site storage & hard reload"), [this]() { if (auto* t = currentTab()) t->clearSiteData(); });
    menu->addAction(QStringLiteral("Open in default browser"), [this]() { if (auto* t = currentTab()) QDesktopServices::openUrl(QUrl(t->currentUrl())); });
    m_btnMore->setMenu(menu);
    m_toolbar->addWidget(m_btnMore);

    // Thin 2px loading progress bar directly below toolbar
    m_loadBar = new QProgressBar(this);
    m_loadBar->setFixedHeight(2);
    m_loadBar->setTextVisible(false);
    m_loadBar->setRange(0, 0);
    m_loadBar->setStyleSheet(QStringLiteral(
        "QProgressBar { border: none; background: transparent; }"
        "QProgressBar::chunk { background: #0ea5e9; }"));
    m_loadBar->hide();

    m_bookmarkBar = new QWidget(this);
    m_bookmarkBar->setObjectName(QStringLiteral("bookmarkBar"));
    m_bookmarkBar->setMinimumWidth(0);
    m_bookmarkBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_bookmarkLayout = new QHBoxLayout(m_bookmarkBar);
    m_bookmarkLayout->setContentsMargins(6, 2, 6, 2);
    m_bookmarkLayout->setSpacing(3);
    refreshBookmarks();
    m_bookmarkBar->setVisible(core::jBool(m_settings, "web_show_bookmarks", true));

    m_contentSplitter = new QSplitter(Qt::Horizontal, this);

    m_tabs = new QTabWidget(m_contentSplitter);
    m_tabs->setObjectName(QStringLiteral("mainTabs"));
    m_tabs->setTabsClosable(false);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->setMinimumWidth(0);
    m_tabs->tabBar()->setDrawBase(false);
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, &WebRunnerWindow::showTabContextMenu);
    applyTabPosition();
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int idx) {
        auto* w = qobject_cast<WebTab*>(m_tabs->widget(idx));
        if (w && w->isPinned()) {
            m_lblStatus->setText(QStringLiteral("Unpin tab before closing."));
            return;
        }
        if (w && !w->currentUrl().isEmpty()) m_closedUrls.append(w->currentUrl());
        if (m_tabs->count() <= 1) { close(); return; }
        m_tabs->removeTab(idx);
        if (w) { w->shutdown(); w->deleteLater(); }
        updateBackgroundTabStates();
        updateLoadingBar();
    });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        if (auto* t = currentTab()) {
            m_txtUrl->setText(t->currentUrl());
            m_lblZoom->setText(QStringLiteral("%1%").arg(static_cast<int>(t->zoom() * 100)));
            syncBookmarkButton(t->currentUrl());
            updateSecurityBadge(t->currentUrl());
            setWindowTitle(t->title().isEmpty() ? QStringLiteral("Web Runner")
                                                : (QStringLiteral("Web Runner — ") + t->title()));
        }
        updateBackgroundTabStates();
        updateLoadingBar();
    });
    auto* cornerWrap = new QWidget(m_tabs);
    cornerWrap->setObjectName(QStringLiteral("tabCornerRight"));
    cornerWrap->setAttribute(Qt::WA_StyledBackground, true);
    auto* cornerLay = new QHBoxLayout(cornerWrap);
    // Match QTabBar::tab total height (36px + 2px top + 1px bottom = 39px) via sizeHint
    // so Qt places Qt::TopRightCorner flush with the tab strip instead of shifted down.
    cornerLay->setContentsMargins(6, 5, 6, 6);
    cornerLay->setSpacing(0);
    m_btnCornerPlus = new QToolButton(cornerWrap);
    m_btnCornerPlus->setObjectName(QStringLiteral("tabPlusBtn"));
    m_btnCornerPlus->setIcon(fluentIcon(QStringLiteral("plus"), m_dark, 14));
    m_btnCornerPlus->setIconSize(QSize(14, 14));
    m_btnCornerPlus->setFixedSize(28, 28);
    m_btnCornerPlus->setToolTip(QStringLiteral("New tab (Ctrl+T)"));
    connect(m_btnCornerPlus, &QPushButton::clicked, this, [this]() { addTab(core::jStr(m_settings, "web_runner_home")); });
    cornerLay->addWidget(m_btnCornerPlus, 0, Qt::AlignCenter);
    m_tabs->setCornerWidget(cornerWrap, Qt::TopRightCorner);

    m_findBar = new QWidget(this);
    m_findBar->setObjectName(QStringLiteral("findBar"));
    auto* fl = new QHBoxLayout(m_findBar);
    fl->setContentsMargins(8, 4, 8, 4);
    m_txtFind = new QLineEdit(m_findBar);
    m_txtFind->setPlaceholderText(QStringLiteral("Find in page…"));
    auto runFind = [this](bool fwd) {
        if (auto* t = currentTab()) {
            t->findText(m_txtFind->text(), fwd, m_chkFindCase->isChecked(), [this](int idx, int total) {
                if (m_lblFindCount) {
                    m_lblFindCount->setText(total > 0 ? QStringLiteral("%1/%2").arg(idx).arg(total) : QStringLiteral("0/0"));
                }
            });
        }
    };
    connect(m_txtFind, &QLineEdit::returnPressed, this, [runFind]() { runFind(true); });
    fl->addWidget(m_txtFind, 1);
    m_chkFindCase = new QCheckBox(QStringLiteral("Aa"), m_findBar);
    m_chkFindCase->setToolTip(QStringLiteral("Match case"));
    fl->addWidget(m_chkFindCase);
    m_lblFindCount = new QLabel(QStringLiteral(""), m_findBar);
    m_lblFindCount->setMinimumWidth(46);
    m_lblFindCount->setAlignment(Qt::AlignCenter);
    fl->addWidget(m_lblFindCount);
    m_btnFindPrev = new QPushButton(m_findBar);
    m_btnFindPrev->setIcon(fluentIcon(QStringLiteral("chevron-up"), m_dark, 14));
    connect(m_btnFindPrev, &QPushButton::clicked, this, [runFind]() { runFind(false); });
    m_btnFindNext = new QPushButton(m_findBar);
    m_btnFindNext->setIcon(fluentIcon(QStringLiteral("chevron-down"), m_dark, 14));
    connect(m_btnFindNext, &QPushButton::clicked, this, [runFind]() { runFind(true); });
    m_btnFindClose = new QPushButton(m_findBar);
    m_btnFindClose->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 14));
    connect(m_btnFindClose, &QPushButton::clicked, this, [this]() { m_findBar->hide(); });
    fl->addWidget(m_btnFindPrev); fl->addWidget(m_btnFindNext); fl->addWidget(m_btnFindClose);
    m_findBar->hide();

    // Collapsible Downloads Panel
    m_downloadsPanel = new QWidget(this);
    auto* dlLay = new QVBoxLayout(m_downloadsPanel);
    dlLay->setContentsMargins(6, 4, 6, 4);
    dlLay->setSpacing(3);
    auto* dlHdr = new QHBoxLayout();
    dlHdr->addWidget(new QLabel(QStringLiteral("Downloads"), m_downloadsPanel));
    dlHdr->addStretch();
    auto* bDlClear = new QPushButton(QStringLiteral("Clear finished"), m_downloadsPanel);
    connect(bDlClear, &QPushButton::clicked, this, [this]() {
        for (auto it = m_downloads.begin(); it != m_downloads.end(); ) {
            if (it.value().state != QLatin1String("In Progress")) {
                delete it.value().item;
                it = m_downloads.erase(it);
            } else {
                ++it;
            }
        }
    });
    m_btnDlClose = new QPushButton(m_downloadsPanel);
    m_btnDlClose->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 13));
    m_btnDlClose->setFixedWidth(28);
    connect(m_btnDlClose, &QPushButton::clicked, this, [this]() { toggleDownloads(0); });
    dlHdr->addWidget(bDlClear);
    dlHdr->addWidget(m_btnDlClose);
    dlLay->addLayout(dlHdr);
    m_listDownloads = new QListWidget(m_downloadsPanel);
    m_listDownloads->setMaximumHeight(140);
    m_listDownloads->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_listDownloads, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* it = m_listDownloads->itemAt(pos);
        if (!it) return;
        const QString dlId = it->data(Qt::UserRole).toString();
        if (!m_downloads.contains(dlId)) return;
        const auto& e = m_downloads[dlId];
        QMenu menu(this);
        if (e.state == QLatin1String("In Progress") && e.tab) {
            menu.addAction(QStringLiteral("Cancel"), [tab = QPointer<WebTab>(e.tab), dlId]() {
                if (tab) tab->cancelDownload(dlId);
            });
        }
        if (!e.filePath.isEmpty()) {
            menu.addAction(QStringLiteral("Open containing folder"), [fp = e.filePath]() {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(fp).absolutePath()));
            });
        }
        menu.exec(m_listDownloads->viewport()->mapToGlobal(pos));
    });
    connect(m_listDownloads, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        const QString dlId = it->data(Qt::UserRole).toString();
        if (m_downloads.contains(dlId) && !m_downloads[dlId].filePath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_downloads[dlId].filePath).absolutePath()));
        }
    });
    dlLay->addWidget(m_listDownloads);
    m_downloadsPanel->hide();

    // Console panel docked inside m_contentSplitter respecting devtools_side (right | bottom)!
    m_consolePanel = new QWidget(m_contentSplitter);
    auto* cl = new QVBoxLayout(m_consolePanel);
    cl->setContentsMargins(0, 0, 0, 0);
    auto* ch = new QWidget(m_consolePanel);
    ch->setObjectName(QStringLiteral("panelHeader"));
    auto* chl = new QHBoxLayout(ch);
    chl->setContentsMargins(8, 3, 4, 3);
    chl->setSpacing(6);
    chl->addWidget(new QLabel(QStringLiteral("Console"), ch));
    m_cmbConsoleLevel = new QComboBox(ch);
    m_cmbConsoleLevel->addItems({QStringLiteral("All"), QStringLiteral("Errors"), QStringLiteral("Warnings"), QStringLiteral("Logs")});
    m_cmbConsoleLevel->setFixedWidth(90);
    connect(m_cmbConsoleLevel, &QComboBox::currentIndexChanged, this, [this](int) { rebuildConsoleView(); });
    chl->addWidget(m_cmbConsoleLevel);
    m_txtConsoleFilter = new QLineEdit(ch);
    m_txtConsoleFilter->setPlaceholderText(QStringLiteral("Filter…"));
    m_txtConsoleFilter->setClearButtonEnabled(true);
    connect(m_txtConsoleFilter, &QLineEdit::textChanged, this, [this](const QString&) { rebuildConsoleView(); });
    chl->addWidget(m_txtConsoleFilter, 1);
    auto* bClr = new QPushButton(QStringLiteral("Clear"), ch);
    connect(bClr, &QPushButton::clicked, this, [this]() {
        m_consoleEntries.clear();
        m_txtConsole->clear();
        m_consoleErrors = 0;
        m_consoleWarnings = 0;
        updateConsoleBadge();
    });
    m_btnConsoleClose = new QPushButton(ch);
    m_btnConsoleClose->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 13));
    m_btnConsoleClose->setFixedWidth(28);
    connect(m_btnConsoleClose, &QPushButton::clicked, this, [this]() { toggleConsole(0); });
    chl->addWidget(bClr); chl->addWidget(m_btnConsoleClose);
    cl->addWidget(ch);
    m_txtConsole = new QPlainTextEdit(m_consolePanel);
    m_txtConsole->setReadOnly(true);
    m_txtConsole->setFont(theme::monoFont(9));
    m_txtConsole->setMaximumBlockCount(4000);
    cl->addWidget(m_txtConsole, 1);
    m_txtEval = new QLineEdit(m_consolePanel);
    m_txtEval->setPlaceholderText(QStringLiteral("> Run JavaScript in the active page"));
    m_txtEval->setFont(theme::monoFont(9));
    connect(m_txtEval, &QLineEdit::returnPressed, this, [this]() {
        const QString code = m_txtEval->text().trimmed();
        if (code.isEmpty() || !currentTab()) return;
        const QString lineIn = QStringLiteral("> ") + code;
        m_consoleEntries.append({QStringLiteral("eval"), lineIn});
        if (m_consoleEntries.size() > 4000) m_consoleEntries.removeFirst();
        rebuildConsoleView();
        m_txtEval->clear();
        currentTab()->runJs(code, [this](const QString& res) {
            m_consoleEntries.append({QStringLiteral("eval"), QStringLiteral("< ") + res});
            if (m_consoleEntries.size() > 4000) m_consoleEntries.removeFirst();
            rebuildConsoleView();
        });
    });
    cl->addWidget(m_txtEval);
    m_consolePanel->hide();

    m_contentSplitter->addWidget(m_tabs);
    m_contentSplitter->addWidget(m_consolePanel);
    m_contentSplitter->setStretchFactor(0, 1);
    applyConsoleDockSide();

    auto* central = new QWidget(this);
    auto* vl = new QVBoxLayout(central);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(0);
    vl->addWidget(m_loadBar);
    vl->addWidget(m_bookmarkBar);
    vl->addWidget(m_contentSplitter, 1);
    vl->addWidget(m_findBar);
    vl->addWidget(m_downloadsPanel);
    setCentralWidget(central);

    m_lblStatus = new QLabel(QStringLiteral("Ready"), this);
    statusBar()->addWidget(m_lblStatus, 1);
    m_lblConsoleBadge = new QLabel(this);
    m_lblConsoleBadge->setCursor(Qt::PointingHandCursor);
    m_lblConsoleBadge->setToolTip(QStringLiteral("Click to open Page console"));
    m_lblConsoleBadge->setVisible(false);
    m_lblConsoleBadge->installEventFilter(this);
    statusBar()->addPermanentWidget(m_lblConsoleBadge);
    auto* bOpenCons = new QPushButton(QStringLiteral("Console"), this);
    bOpenCons->setObjectName(QStringLiteral("flat"));
    connect(bOpenCons, &QPushButton::clicked, this, [this]() { toggleConsole(1); });
    statusBar()->addPermanentWidget(bOpenCons);
    updateSecurityBadge({});
}

void WebRunnerWindow::applyTabPosition() {
    if (m_tabs) m_tabs->setTabPosition(tabPosFromSettings(m_settings));
}

void WebRunnerWindow::applyConsoleDockSide() {
    if (!m_contentSplitter) return;
    const bool bottom = core::jStr(m_settings, "devtools_side", QStringLiteral("right")).toLower() == QLatin1String("bottom");
    m_contentSplitter->setOrientation(bottom ? Qt::Vertical : Qt::Horizontal);
    if (m_consolePanel->isVisible()) {
        const int total = bottom ? m_contentSplitter->height() : m_contentSplitter->width();
        const int base = total > 200 ? total : (bottom ? 800 : 1200);
        m_contentSplitter->setSizes({static_cast<int>(base * 0.68), static_cast<int>(base * 0.32)});
    }
}

void WebRunnerWindow::updateBackgroundTabStates() {
    const bool freezeBg = core::jBool(m_settings, "freeze_background_tabs", true);
    const bool muteBg = core::jBool(m_settings, "mute_background_tabs", false);
    auto* cur = currentTab();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* t = qobject_cast<WebTab*>(m_tabs->widget(i))) {
            t->setBackgroundState(t != cur, freezeBg, muteBg);
        }
    }
}

void WebRunnerWindow::registerShortcuts() {
    auto add = [&](const QString& seq, auto fn) {
        auto* a = new QAction(this);
        a->setShortcut(QKeySequence(seq));
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
    };
    add(QStringLiteral("F12"), [this]() { if (auto* t = currentTab()) t->openDevTools(); });
    add(QStringLiteral("Ctrl+Shift+I"), [this]() { if (auto* t = currentTab()) t->openDevTools(); });
    add(QStringLiteral("Ctrl+Shift+J"), [this]() { toggleConsole(1); });
    add(QStringLiteral("Ctrl+Shift+A"), [this]() {
        const QString u = currentTab() ? currentTab()->currentUrl() : m_txtUrl->text().trimmed();
        if (!u.isEmpty()) emit openInApiTesterRequested(u);
    });
    add(QStringLiteral("F11"), [this]() { toggleFullscreen(); });
    add(QStringLiteral("Esc"), [this]() {
        if (m_presentation) exitFullscreen();
        else if (m_findBar->isVisible()) m_findBar->hide();
        else if (auto* t = currentTab()) t->stop();
    });
    add(QStringLiteral("F5"), [this]() { if (auto* t = currentTab()) t->reload(); });
    add(QStringLiteral("Ctrl+R"), [this]() { if (auto* t = currentTab()) t->reload(); });
    add(QStringLiteral("Ctrl+F5"), [this]() { if (auto* t = currentTab()) t->hardReload(); });
    add(QStringLiteral("Ctrl+F"), [this]() { m_findBar->show(); m_txtFind->setFocus(); m_txtFind->selectAll(); });
    add(QStringLiteral("Ctrl+L"), [this]() { m_txtUrl->setFocus(); m_txtUrl->selectAll(); });
    add(QStringLiteral("Ctrl+T"), [this]() { addTab(core::jStr(m_settings, "web_runner_home")); });
    add(QStringLiteral("Ctrl+Shift+T"), [this]() { if (!m_closedUrls.isEmpty()) addTab(m_closedUrls.takeLast()); });
    add(QStringLiteral("Ctrl+W"), [this]() { emit m_tabs->tabCloseRequested(m_tabs->currentIndex()); });
    add(QStringLiteral("Ctrl+D"), [this]() { toggleBookmark(); });
    add(QStringLiteral("Ctrl+="), [this]() { zoomCurrent(0.1); });
    add(QStringLiteral("Ctrl+-"), [this]() { zoomCurrent(-0.1); });
    add(QStringLiteral("Ctrl+0"), [this]() { zoomCurrent(0.0, true); });
    add(QStringLiteral("Alt+Left"), [this]() { if (auto* t = currentTab()) t->back(); });
    add(QStringLiteral("Alt+Right"), [this]() { if (auto* t = currentTab()) t->forward(); });
    for (int i = 1; i <= 8; ++i) {
        add(QStringLiteral("Ctrl+%1").arg(i), [this, i]() {
            if (i - 1 < m_tabs->count()) m_tabs->setCurrentIndex(i - 1);
        });
    }
}

WebTab* WebRunnerWindow::currentTab() const {
    return qobject_cast<WebTab*>(m_tabs->currentWidget());
}

WebTab* WebRunnerWindow::addTab(const QString& url, bool background) {
    auto* tab = new WebTab(m_tabs, url, m_dark, m_settings);
    const int idx = m_tabs->addTab(tab, QStringLiteral("New tab"));
    auto* cb = new QToolButton(m_tabs->tabBar());
    cb->setObjectName(QStringLiteral("tabCloseBtn"));
    cb->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 11));
    cb->setIconSize(QSize(11, 11));
    cb->setFixedSize(18, 18);
    cb->setCursor(Qt::PointingHandCursor);
    cb->setToolTip(QStringLiteral("Close tab (Ctrl+W)"));
    connect(cb, &QToolButton::clicked, this, [this, tab]() {
        const int i = m_tabs->indexOf(tab);
        if (i >= 0) emit m_tabs->tabCloseRequested(i);
    });
    m_tabs->tabBar()->setTabButton(idx, QTabBar::RightSide, cb);
    connect(tab, &WebTab::titleChanged, this, [this, tab](const QString& t) {
        updateTabAppearance(tab);
        if (tab == currentTab()) {
            setWindowTitle(t.isEmpty() ? QStringLiteral("Web Runner")
                                       : (QStringLiteral("Web Runner — ") + t));
        }
    });
    connect(tab, &WebTab::urlChanged, this, [this, tab](const QString& u) {
        if (tab == currentTab()) {
            if (!m_txtUrl->hasFocus()) m_txtUrl->setText(u);
            syncBookmarkButton(u);
            updateSecurityBadge(u);
        }
        updateTabAppearance(tab);
        const QString host = QUrl(u).host();
        if (!host.isEmpty() && m_state.contains("zoom") && m_state["zoom"].is_object()) {
            const std::string hs = host.toStdString();
            if (m_state["zoom"].contains(hs) && m_state["zoom"][hs].is_number()) {
                const double z = m_state["zoom"][hs].get<double>();
                tab->setZoom(z);
                if (tab == currentTab()) m_lblZoom->setText(QStringLiteral("%1%").arg(static_cast<int>(z * 100)));
            }
        }
    });
    connect(tab, &WebTab::statusChanged, this, [this, tab](const QString& s) {
        if (tab == currentTab()) m_lblStatus->setText(s);
    });
    connect(tab, &WebTab::loadStarted, this, [this, tab]() {
        if (tab == currentTab()) updateLoadingBar();
    });
    connect(tab, &WebTab::loadFinished, this, [this, tab](bool ok) {
        if (tab == currentTab()) updateLoadingBar();
        if (ok) recordHistory(tab->currentUrl(), tab->title());
    });
    connect(tab, &WebTab::consoleMessage, this, [this](const QString& line) {
        QString lvl = QStringLiteral("log");
        if (line.startsWith(QLatin1String("[error]"))) { lvl = QStringLiteral("error"); ++m_consoleErrors; }
        else if (line.startsWith(QLatin1String("[warn]"))) { lvl = QStringLiteral("warn"); ++m_consoleWarnings; }
        else if (line.startsWith(QLatin1String("[info]"))) { lvl = QStringLiteral("info"); }
        m_consoleEntries.append({lvl, line});
        if (m_consoleEntries.size() > 4000) m_consoleEntries.removeFirst();
        // Fast append when no filter is active; rebuild otherwise
        const int fIdx = m_cmbConsoleLevel ? m_cmbConsoleLevel->currentIndex() : 0;
        const QString q = m_txtConsoleFilter ? m_txtConsoleFilter->text().trimmed() : QString();
        if (fIdx == 0 && q.isEmpty()) {
            m_txtConsole->appendPlainText(line);
        } else {
            rebuildConsoleView();
        }
        updateConsoleBadge();
    });
    connect(tab, &WebTab::downloadUpdated, this, [this, tab](const QString& id, const QString& fp, qint64 recv, qint64 total, const QString& st) {
        onDownloadUpdated(tab, id, fp, recv, total, st);
    });
    connect(tab, &WebTab::fullscreenRequested, this, [this](bool on) {
        if (on) enterFullscreen(); else exitFullscreen();
    });
    connect(tab, &WebTab::newWindowRequested, this, [this](const QString& u) { addTab(u); });

    const double defZoom = core::jInt(m_settings, "web_default_zoom", 100) / 100.0;
    tab->setZoom(defZoom);
    if (!background) m_tabs->setCurrentIndex(idx);
    updateBackgroundTabStates();
    return tab;
}

void WebRunnerWindow::toggleFullscreen() {
    if (m_presentation) exitFullscreen(); else enterFullscreen();
}

void WebRunnerWindow::enterFullscreen() {
    if (m_presentation) return;
    m_prevGeo = saveGeometry();
    m_prevMaximized = isMaximized();
    m_prevToolbar = m_toolbar->isVisible();
    m_prevBookmarks = m_bookmarkBar->isVisible();
    m_prevStatusbar = statusBar()->isVisible();

    m_toolbar->hide();
    if (m_loadBar) m_loadBar->hide();
    m_bookmarkBar->hide();
    m_findBar->hide();
    m_consolePanel->hide();
    statusBar()->hide();
    m_tabs->tabBar()->hide();
    if (auto* c = m_tabs->cornerWidget(Qt::TopRightCorner)) c->hide();

    m_presentation = true;
    m_btnFullscreen->setText(QStringLiteral("Exit"));
    setMinimumSize(0, 0);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    showFullScreen();
    qApp->installEventFilter(this);
}

void WebRunnerWindow::exitFullscreen() {
    if (!m_presentation) return;
    m_presentation = false;
    qApp->removeEventFilter(this);

    showNormal();
    setMinimumSize(480, 360);
    setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    setWindowIcon(webRunnerIcon());
    if (!m_prevGeo.isEmpty()) restoreGeometry(m_prevGeo);
    if (m_prevMaximized) showMaximized();
    m_toolbar->setVisible(m_prevToolbar);
    updateLoadingBar();
    m_bookmarkBar->setVisible(m_prevBookmarks);
    statusBar()->setVisible(m_prevStatusbar);
    m_tabs->tabBar()->show();
    if (auto* c = m_tabs->cornerWidget(Qt::TopRightCorner)) c->show();
    m_btnFullscreen->setText(QStringLiteral("Fullscreen"));
}

bool WebRunnerWindow::eventFilter(QObject* obj, QEvent* event) {
    if (obj == m_lblConsoleBadge && event->type() == QEvent::MouseButtonRelease) {
        toggleConsole(1);
        return true;
    }
    if (m_presentation && (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape || ke->key() == Qt::Key_F11) {
            exitFullscreen();
            event->accept();
            return true;
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

void WebRunnerWindow::toggleConsole(int force) {
    const bool show = (force < 0) ? !m_consolePanel->isVisible() : (force != 0);
    m_consolePanel->setVisible(show);
    if (show) {
        applyConsoleDockSide();
        m_txtEval->setFocus();
    }
}

void WebRunnerWindow::toggleDownloads(int force) {
    const bool show = (force < 0) ? !m_downloadsPanel->isVisible() : (force != 0);
    m_downloadsPanel->setVisible(show);
}

void WebRunnerWindow::updateTabAppearance(WebTab* tab) {
    if (!tab || !m_tabs) return;
    const int i = m_tabs->indexOf(tab);
    if (i < 0) return;

    QString label = tab->title().isEmpty() ? QStringLiteral("New tab") : tab->title();
    if (tab->isPinned()) label = label.left(14);
    else label = label.left(26);

    QStringList prefixes;
    if (tab->autoReloadSeconds() > 0) prefixes << QStringLiteral("[%1s]").arg(tab->autoReloadSeconds());
    if (tab->isMuted()) prefixes << QStringLiteral("Muted");
    if (!prefixes.isEmpty()) label = prefixes.join(QLatin1Char(' ')) + QStringLiteral(" · ") + label;

    m_tabs->setTabText(i, label);
    QString tip = tab->title();
    if (!tab->currentUrl().isEmpty()) tip += QStringLiteral("\n") + tab->currentUrl();
    if (tab->isPinned()) tip += QStringLiteral("\n(Pinned)");
    if (tab->isMuted()) tip += QStringLiteral("\n(Muted)");
    if (tab->autoReloadSeconds() > 0) tip += QStringLiteral("\n(Auto-reload every %1s)").arg(tab->autoReloadSeconds());
    m_tabs->setTabToolTip(i, tip);

    auto* tb = m_tabs->tabBar();
    if (tab->isPinned()) {
        auto* pinLbl = qobject_cast<QLabel*>(tb->tabButton(i, QTabBar::LeftSide));
        if (!pinLbl) {
            pinLbl = new QLabel(tb);
            pinLbl->setStyleSheet(QStringLiteral("background: transparent; padding: 0px 2px 0px 2px;"));
            tb->setTabButton(i, QTabBar::LeftSide, pinLbl);
        }
        pinLbl->setPixmap(fluentIcon(QStringLiteral("pin"), m_dark, 12,
                                     QColor(theme::colors(m_dark ? 1 : 0)["accent"])).pixmap(12, 12));
        if (auto* cb = tb->tabButton(i, QTabBar::RightSide)) cb->setVisible(false);
    } else {
        tb->setTabButton(i, QTabBar::LeftSide, nullptr);
        if (auto* cb = tb->tabButton(i, QTabBar::RightSide)) cb->setVisible(true);
    }
}

void WebRunnerWindow::updateSecurityBadge(const QString& url) {
    if (!m_btnSecurity) return;
    const QUrl u(url.trimmed());
    const QString scheme = u.scheme().toLower();
    const QString host = u.host().toLower();
    QString text = QStringLiteral("PAGE");
    QString fg = m_dark ? QStringLiteral("#9ca3af") : QStringLiteral("#64748b");
    QString bg = m_dark ? QStringLiteral("rgba(156,163,175,0.12)") : QStringLiteral("rgba(100,116,139,0.10)");
    QString bd = m_dark ? QStringLiteral("rgba(156,163,175,0.28)") : QStringLiteral("rgba(100,116,139,0.25)");

    if (host == QLatin1String("localhost") || host == QLatin1String("127.0.0.1") ||
        host == QLatin1String("::1") || host.endsWith(QLatin1String(".localhost"))) {
        text = QStringLiteral("LOCAL");
        fg = m_dark ? QStringLiteral("#38bdf8") : QStringLiteral("#0284c7");
        bg = m_dark ? QStringLiteral("rgba(56,189,248,0.14)") : QStringLiteral("rgba(2,132,199,0.10)");
        bd = m_dark ? QStringLiteral("rgba(56,189,248,0.34)") : QStringLiteral("rgba(2,132,199,0.28)");
    } else if (scheme == QLatin1String("https")) {
        text = QStringLiteral("HTTPS");
        fg = m_dark ? QStringLiteral("#4ade80") : QStringLiteral("#15803d");
        bg = m_dark ? QStringLiteral("rgba(74,222,128,0.14)") : QStringLiteral("rgba(21,128,61,0.10)");
        bd = m_dark ? QStringLiteral("rgba(74,222,128,0.34)") : QStringLiteral("rgba(21,128,61,0.28)");
    } else if (scheme == QLatin1String("http")) {
        text = QStringLiteral("HTTP");
        fg = m_dark ? QStringLiteral("#fbbf24") : QStringLiteral("#b45309");
        bg = m_dark ? QStringLiteral("rgba(251,191,36,0.14)") : QStringLiteral("rgba(180,83,9,0.10)");
        bd = m_dark ? QStringLiteral("rgba(251,191,36,0.34)") : QStringLiteral("rgba(180,83,9,0.28)");
    } else if (scheme == QLatin1String("file")) {
        text = QStringLiteral("FILE");
    }

    m_btnSecurity->setText(text);
    m_btnSecurity->setStyleSheet(QStringLiteral(
        "QPushButton#wrSecurityBadge {"
        "  color: %1; background: %2; border: 1px solid %3;"
        "  border-radius: 4px; padding: 0px 7px; margin: 0px 2px;"
        "  font-size: 7.5pt; font-weight: 700; letter-spacing: 0.4px;"
        "}"
        "QPushButton#wrSecurityBadge:hover { border-color: %1; }").arg(fg, bg, bd));
}

void WebRunnerWindow::showSecurityMenu() {
    auto* tab = currentTab();
    const QString url = tab ? tab->currentUrl() : m_txtUrl->text().trimmed();
    const QUrl u(url);
    const QString origin = (!u.scheme().isEmpty() && !u.host().isEmpty())
        ? QStringLiteral("%1://%2%3").arg(u.scheme(), u.host(), u.port() > 0 ? QStringLiteral(":%1").arg(u.port()) : QString())
        : url;

    QMenu menu(this);
    if (!origin.isEmpty()) {
        auto* hdr = menu.addAction(origin);
        hdr->setEnabled(false);
        menu.addSeparator();
        menu.addAction(QStringLiteral("Copy origin"), [origin]() { QGuiApplication::clipboard()->setText(origin); });
    }
    if (!url.isEmpty()) {
        menu.addAction(QStringLiteral("Send URL to API Tester"), [this, url]() { emit openInApiTesterRequested(url); });
    }
    if (tab) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Clear site storage & hard reload"), [tab]() { tab->clearSiteData(); });
    }
    menu.exec(m_btnSecurity->mapToGlobal(QPoint(0, m_btnSecurity->height() + 2)));
}

void WebRunnerWindow::updateLoadingBar() {
    const bool loading = currentTab() && currentTab()->isLoading();
    if (m_loadBar) m_loadBar->setVisible(loading);
    if (m_btnReload) {
        m_btnReload->setIcon(fluentIcon(loading ? QStringLiteral("close") : QStringLiteral("reload"), m_dark, 16));
        m_btnReload->setToolTip(loading ? QStringLiteral("Stop loading (Esc)")
                                        : QStringLiteral("Reload (F5) · Hard reload (Ctrl+F5)"));
    }
}

void WebRunnerWindow::rebuildConsoleView() {
    if (!m_txtConsole) return;
    const int fIdx = m_cmbConsoleLevel ? m_cmbConsoleLevel->currentIndex() : 0;
    const QString needle = m_txtConsoleFilter ? m_txtConsoleFilter->text().trimmed() : QString();
    QStringList lines;
    lines.reserve(m_consoleEntries.size());
    for (const auto& e : m_consoleEntries) {
        if (fIdx == 1 && e.level != QLatin1String("error")) continue;
        if (fIdx == 2 && e.level != QLatin1String("warn")) continue;
        if (fIdx == 3 && e.level != QLatin1String("log") && e.level != QLatin1String("info")) continue;
        if (!needle.isEmpty() && !e.text.contains(needle, Qt::CaseInsensitive)) continue;
        lines.append(e.text);
    }
    m_txtConsole->setPlainText(lines.join(QLatin1Char('\n')));
    m_txtConsole->moveCursor(QTextCursor::End);
}

void WebRunnerWindow::updateConsoleBadge() {
    if (m_btnConsole) {
        m_btnConsole->setText(m_consoleErrors > 0
            ? QStringLiteral("Console (%1)").arg(m_consoleErrors)
            : QStringLiteral("Console"));
    }
    if (!m_lblConsoleBadge) return;
    if (m_consoleErrors == 0 && m_consoleWarnings == 0) {
        m_lblConsoleBadge->setVisible(false);
        return;
    }
    const auto c = theme::colors(m_dark ? 1 : 0);
    const QString col = m_consoleErrors > 0 ? c["error"] : c["warn"];
    m_lblConsoleBadge->setText(QStringLiteral("Errors: %1  Warnings: %2").arg(m_consoleErrors).arg(m_consoleWarnings));
    m_lblConsoleBadge->setStyleSheet(QStringLiteral("color: %1; font-weight: 600; padding: 0 8px;").arg(col));
    m_lblConsoleBadge->setVisible(true);
}

void WebRunnerWindow::refreshIcons() {
    if (m_btnBack) m_btnBack->setIcon(fluentIcon(QStringLiteral("back"), m_dark, 16));
    if (m_btnForward) m_btnForward->setIcon(fluentIcon(QStringLiteral("forward"), m_dark, 16));
    if (m_btnHome) m_btnHome->setIcon(fluentIcon(QStringLiteral("home"), m_dark, 16));
    if (m_btnSendToApi) m_btnSendToApi->setIcon(fluentIcon(QStringLiteral("send"), m_dark, 16));
    if (m_btnZoomOut) m_btnZoomOut->setIcon(fluentIcon(QStringLiteral("minus"), m_dark, 16));
    if (m_btnZoomIn) m_btnZoomIn->setIcon(fluentIcon(QStringLiteral("plus"), m_dark, 16));
    if (m_btnMore) m_btnMore->setIcon(fluentIcon(QStringLiteral("more"), m_dark, 16));
    if (m_btnCornerPlus) m_btnCornerPlus->setIcon(fluentIcon(QStringLiteral("plus"), m_dark, 14));
    if (m_btnFindPrev) m_btnFindPrev->setIcon(fluentIcon(QStringLiteral("chevron-up"), m_dark, 14));
    if (m_btnFindNext) m_btnFindNext->setIcon(fluentIcon(QStringLiteral("chevron-down"), m_dark, 14));
    if (m_btnFindClose) m_btnFindClose->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 14));
    if (m_btnDlClose) m_btnDlClose->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 13));
    if (m_btnConsoleClose) m_btnConsoleClose->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 13));
    if (auto* t = currentTab()) {
        syncBookmarkButton(t->currentUrl());
        updateSecurityBadge(t->currentUrl());
    } else {
        syncBookmarkButton({});
        updateSecurityBadge({});
    }
    updateLoadingBar();
    updateConsoleBadge();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* t = qobject_cast<WebTab*>(m_tabs->widget(i))) {
            if (auto* cb = qobject_cast<QToolButton*>(m_tabs->tabBar()->tabButton(i, QTabBar::RightSide))) {
                cb->setIcon(fluentIcon(QStringLiteral("close"), m_dark, 11));
            }
            updateTabAppearance(t);
        }
    }
    const auto c = theme::colors(m_dark ? 1 : 0);
    if (m_toolbar) {
        m_toolbar->setStyleSheet(QStringLiteral(
            "QToolBar#wrToolbar { spacing: 4px; padding: 4px 6px; border-bottom: 1px solid %1; background: %2; }")
            .arg(c["border_soft"], c["bg"]));
    }
    for (auto it = m_downloads.begin(); it != m_downloads.end(); ++it) {
        if (!it.value().item) continue;
        if (it.value().state == QLatin1String("Completed")) it.value().item->setForeground(QColor(c["ok"]));
        else if (it.value().state == QLatin1String("Interrupted")) it.value().item->setForeground(QColor(c["error"]));
        else it.value().item->setForeground(QColor(c["text"]));
    }
}

void WebRunnerWindow::onDownloadUpdated(WebTab* tab, const QString& id, const QString& filePath,
                                        qint64 received, qint64 total, const QString& state) {
    if (!m_downloadsPanel->isVisible()) m_downloadsPanel->show();
    auto& e = m_downloads[id];
    e.id = id;
    e.filePath = filePath;
    e.state = state;
    e.received = received;
    e.total = total;
    e.tab = tab;
    if (!e.item) {
        e.item = new QListWidgetItem(m_listDownloads);
        e.item->setData(Qt::UserRole, id);
    }
    const QString name = QFileInfo(filePath).fileName().isEmpty() ? id : QFileInfo(filePath).fileName();
    QString progress;
    if (total > 0) {
        const int pct = qBound(0, static_cast<int>((received * 100) / total), 100);
        progress = QStringLiteral("%1% (%2 / %3 KB)").arg(pct).arg(received / 1024).arg(total / 1024);
    } else if (received > 0) {
        progress = QStringLiteral("%1 KB").arg(received / 1024);
    }
    e.item->setText(QStringLiteral("%1   ·   %2   %3").arg(name, state, progress));
    const auto c = theme::colors(m_dark ? 1 : 0);
    if (state == QLatin1String("Completed")) e.item->setForeground(QColor(c["ok"]));
    else if (state == QLatin1String("Interrupted")) e.item->setForeground(QColor(c["error"]));
    else e.item->setForeground(QColor(c["text"]));
}

void WebRunnerWindow::showTabContextMenu(const QPoint& pos) {
    const int idx = m_tabs->tabBar()->tabAt(pos);
    if (idx < 0) return;
    auto* tab = qobject_cast<WebTab*>(m_tabs->widget(idx));
    if (!tab) return;
    QMenu menu(this);
    menu.addAction(QStringLiteral("Reload"), [tab]() { tab->reload(); });
    menu.addAction(QStringLiteral("Hard reload (bypass cache)"), [tab]() { tab->hardReload(); });
    menu.addAction(QStringLiteral("Duplicate tab"), [this, tab]() { addTab(tab->currentUrl()); });
    menu.addAction(QStringLiteral("Copy URL"), [tab]() { QGuiApplication::clipboard()->setText(tab->currentUrl()); });
    menu.addAction(QStringLiteral("Send URL to API Tester"), [this, tab]() {
        if (!tab->currentUrl().isEmpty()) emit openInApiTesterRequested(tab->currentUrl());
    });
    menu.addSeparator();
    menu.addAction(tab->isPinned() ? QStringLiteral("Unpin tab") : QStringLiteral("Pin tab"), [this, tab]() {
        tab->setPinned(!tab->isPinned());
        updateTabAppearance(tab);
    });
    menu.addAction(tab->isMuted() ? QStringLiteral("Unmute tab") : QStringLiteral("Mute tab"), [this, tab]() {
        tab->setMuted(!tab->isMuted());
        updateTabAppearance(tab);
    });
    menu.addAction(tab->isForceDarkPreview() ? QStringLiteral("Disable dark preview CSS") : QStringLiteral("Force dark preview CSS"),
                   [tab]() { tab->setForceDarkPreview(!tab->isForceDarkPreview()); });
    menu.addSeparator();
    auto* actClose = menu.addAction(QStringLiteral("Close"), [this, idx]() { emit m_tabs->tabCloseRequested(idx); });
    actClose->setEnabled(!tab->isPinned());
    menu.addAction(QStringLiteral("Close others"), [this, tab]() {
        for (int i = m_tabs->count() - 1; i >= 0; --i) {
            auto* other = qobject_cast<WebTab*>(m_tabs->widget(i));
            if (other && other != tab && !other->isPinned()) emit m_tabs->tabCloseRequested(i);
        }
    });
    menu.exec(m_tabs->tabBar()->mapToGlobal(pos));
}

void WebRunnerWindow::zoomCurrent(double delta, bool reset) {
    auto* t = currentTab();
    if (!t) return;
    const double z = reset ? 1.0 : (t->zoom() + delta);
    t->setZoom(z);
    m_lblZoom->setText(QStringLiteral("%1%").arg(static_cast<int>(t->zoom() * 100)));
    const QString host = QUrl(t->currentUrl()).host();
    if (!host.isEmpty()) {
        m_state["zoom"][host.toStdString()] = t->zoom();
        emit stateChanged(m_state);
    }
}

void WebRunnerWindow::refreshBookmarks() {
    while (QLayoutItem* item = m_bookmarkLayout->takeAt(0)) {
        if (auto* w = item->widget()) w->deleteLater();
        delete item;
    }
    if (m_state.contains("bookmarks") && m_state["bookmarks"].is_array()) {
        for (const auto& bm : m_state["bookmarks"]) {
            const QString u = core::jStr(bm, "url");
            const QString title = core::jStr(bm, "title", u).left(24);
            auto* b = new QPushButton(title, m_bookmarkBar);
            b->setObjectName(QStringLiteral("flat"));
            b->setToolTip(u);
            connect(b, &QPushButton::clicked, this, [this, u]() {
                m_txtUrl->setText(u);
                (currentTab() ? currentTab() : addTab())->navigate(u);
            });
            m_bookmarkLayout->addWidget(b);
        }
    }
    m_bookmarkLayout->addStretch();
}

void WebRunnerWindow::toggleBookmark() {
    auto* t = currentTab();
    if (!t || t->currentUrl().isEmpty()) return;
    const QString u = t->currentUrl();
    auto& arr = m_state["bookmarks"];
    bool found = false;
    core::OrderedJson next = core::OrderedJson::array();
    for (const auto& m : arr) {
        if (core::jStr(m, "url") == u) { found = true; continue; }
        next.push_back(m);
    }
    if (!found) next.push_back({{"url", u.toStdString()}, {"title", t->title().toStdString()}});
    arr = next;
    refreshBookmarks();
    syncBookmarkButton(u);
    emit stateChanged(m_state);
}

void WebRunnerWindow::syncBookmarkButton(const QString& url) {
    bool marked = false;
    if (m_state["bookmarks"].is_array()) {
        for (const auto& m : m_state["bookmarks"]) if (core::jStr(m, "url") == url) marked = true;
    }
    const auto c = theme::colors(m_dark ? 1 : 0);
    m_btnBookmark->setIcon(fluentIcon(marked ? QStringLiteral("star-filled") : QStringLiteral("star"),
                                      m_dark, 16, marked ? QColor(c["warn"]) : QColor()));
}

void WebRunnerWindow::recordHistory(const QString& url, const QString& title) {
    if (url.isEmpty() || url.startsWith(QLatin1String("about:"))) return;
    core::OrderedJson next = core::OrderedJson::array();
    next.push_back({{"url", url.toStdString()}, {"title", title.toStdString()}, {"time", core::nowEpochSeconds()}});
    const int cap = core::jInt(m_settings, "max_browser_history", 500);
    if (m_state["history"].is_array()) {
        for (const auto& h : m_state["history"]) {
            if (core::jStr(h, "url") == url) continue;
            next.push_back(h);
            if (static_cast<int>(next.size()) >= cap) break;
        }
    }
    m_state["history"] = next;
    if (auto* comp = m_txtUrl->completer()) {
        if (auto* model = qobject_cast<QStringListModel*>(comp->model())) {
            QStringList list = model->stringList();
            if (!list.contains(url)) {
                list.prepend(url);
                if (list.size() > 400) list.resize(400);
                model->setStringList(list);
            }
        }
    }
    emit stateChanged(m_state);
}

void WebRunnerWindow::scanLocalPorts() {
    m_lblStatus->setText(QStringLiteral("Scanning localhost ports…"));
    QPointer<WebRunnerWindow> self(this);
    auto* fw = new QFutureWatcher<QList<int>>(this);
    connect(fw, &QFutureWatcher<QList<int>>::finished, this, [self, fw]() {
        const auto ports = fw->result();
        fw->deleteLater();
        if (!self) return;
        if (ports.isEmpty()) {
            self->m_lblStatus->setText(QStringLiteral("No dev servers found on localhost."));
            return;
        }
        QMenu menu(self);
        for (int p : ports) {
            const QString u = QStringLiteral("http://localhost:%1").arg(p);
            menu.addAction(u, [self, u]() {
                if (!self) return;
                self->m_txtUrl->setText(u);
                (self->currentTab() ? self->currentTab() : self->addTab())->navigate(u);
            });
        }
        self->m_lblStatus->setText(QStringLiteral("Found %1 dev server(s)").arg(ports.size()));
        menu.exec(self->m_cmbPreset->mapToGlobal(QPoint(0, self->m_cmbPreset->height())));
    });
    fw->setFuture(QtConcurrent::run([]() {
        QList<int> open;
        for (int port : kScanPorts) {
            QTcpSocket sock;
            sock.connectToHost(QStringLiteral("127.0.0.1"), static_cast<quint16>(port));
            if (sock.waitForConnected(60)) {
                open.append(port);
                sock.disconnectFromHost();
            }
        }
        return open;
    }));
}

void WebRunnerWindow::applyLiveReload() {
    const QString rootPath = core::jStr(m_settings, "web_live_reload_path");
    const bool enabled = core::jBool(m_settings, "web_live_reload", false) && !rootPath.isEmpty();
    if (!enabled) {
        if (m_watcher) { m_watcher->deleteLater(); m_watcher = nullptr; }
        return;
    }
    if (!m_watcher) {
        m_watcher = new QFileSystemWatcher(this);
        m_reloadDebounce = new QTimer(this);
        m_reloadDebounce->setSingleShot(true);
        m_reloadDebounce->setInterval(300);
        connect(m_reloadDebounce, &QTimer::timeout, this, [this]() {
            if (auto* t = currentTab()) t->reload();
        });
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
            m_reloadDebounce->start();
        });
        connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString&) {
            m_reloadDebounce->start();
        });
    }
    const auto oldDirs = m_watcher->directories();
    if (!oldDirs.isEmpty()) m_watcher->removePaths(oldDirs);

    static const QSet<QString> kSkipDirs = {
        QStringLiteral("node_modules"), QStringLiteral(".git"), QStringLiteral(".venv"),
        QStringLiteral("venv"), QStringLiteral("__pycache__"), QStringLiteral("build"),
        QStringLiteral("dist"), QStringLiteral("target"), QStringLiteral(".next"),
    };
    QStringList watchList = {rootPath};
    std::function<void(const QString&, int)> walk = [&](const QString& dir, int depth) {
        if (depth > 8 || watchList.size() >= 400) return;
        QDir d(dir);
        const auto entries = d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& info : entries) {
            const QString name = info.fileName();
            if (name.startsWith(QLatin1Char('.')) || kSkipDirs.contains(name.toLower())) continue;
            watchList.append(info.absoluteFilePath());
            if (watchList.size() >= 400) return;
            walk(info.absoluteFilePath(), depth + 1);
        }
    };
    walk(rootPath, 0);
    m_watcher->addPaths(watchList);
}

QStringList WebRunnerWindow::openTabs() const {
    QStringList out;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* t = qobject_cast<WebTab*>(m_tabs->widget(i)); t && !t->currentUrl().isEmpty()) {
            out << t->currentUrl();
        }
    }
    return out;
}

void WebRunnerWindow::loadUrl(const QString& url) {
    m_txtUrl->setText(url);
    (currentTab() ? currentTab() : addTab())->navigate(url);
}

void WebRunnerWindow::applySettings(const core::OrderedJson& settings) {
    m_settings = settings;
    m_bookmarkBar->setVisible(core::jBool(settings, "web_show_bookmarks", true));
    applyTabPosition();
    applyConsoleDockSide();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* t = qobject_cast<WebTab*>(m_tabs->widget(i))) t->applySettings(settings);
    }
    applyLiveReload();
    updateBackgroundTabStates();
}

void WebRunnerWindow::setDark(bool dark) {
    m_dark = dark;
    theme::applyNativeWindowStyle(this, m_dark, true);
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* t = qobject_cast<WebTab*>(m_tabs->widget(i))) t->setDark(dark);
    }
    refreshIcons();
}

void WebRunnerWindow::updateResponsiveToolbar() {
    const int w = width();
    for (const auto& [minW, act] : m_responsiveActions) {
        if (act) act->setVisible(w >= minW);
    }
    if (m_bookmarkBar) {
        const bool showPref = core::jBool(m_settings, "web_show_bookmarks", true) && !m_presentation;
        m_bookmarkBar->setVisible(showPref && w >= 600);
    }
    if (m_lblConsoleBadge) m_lblConsoleBadge->setVisible(w >= 640);
}

void WebRunnerWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    updateResponsiveToolbar();
}

void WebRunnerWindow::closeEvent(QCloseEvent* event) {
    if (m_presentation) qApp->removeEventFilter(this);
    core::OrderedJson tabArr = core::OrderedJson::array();
    for (const auto& u : openTabs()) tabArr.push_back(u.toStdString());
    m_state["tabs"] = tabArr;
    m_state["window_geometry"] = QString::fromLatin1(saveGeometry().toBase64()).toStdString();
    emit stateChanged(m_state);
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* t = qobject_cast<WebTab*>(m_tabs->widget(i))) t->shutdown();
    }
    emit closed();
    QMainWindow::closeEvent(event);
}

// ---------------------------------------------------------------------------
// WebRunnerEmbed
// ---------------------------------------------------------------------------
WebRunnerEmbed::WebRunnerEmbed(QWidget* parent, const QString& url, bool dark, const core::OrderedJson& settings)
    : QWidget(parent) {
    const QString startUrl = url.isEmpty() ? core::jStr(settings, "web_runner_home", QStringLiteral("http://localhost:3000")) : url;
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(3, 3, 3, 3);
    lay->setSpacing(4);

    auto* bar = new QHBoxLayout();
    m_txtUrl = new QLineEdit(startUrl, this);
    m_txtUrl->setClearButtonEnabled(true);
    connect(m_txtUrl, &QLineEdit::returnPressed, this, [this]() { m_tab->navigate(m_txtUrl->text()); });
    bar->addWidget(m_txtUrl, 1);

    auto mk = [&](const QString& t, const QString& tip, auto fn) {
        auto* b = new QPushButton(t, this);
        b->setObjectName(QStringLiteral("flat"));
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, fn);
        bar->addWidget(b);
    };
    mk(QStringLiteral("Go"), QStringLiteral("Navigate"), [this]() { m_tab->navigate(m_txtUrl->text()); });
    auto* bRel = new QPushButton(this);
    bRel->setObjectName(QStringLiteral("flat"));
    bRel->setIcon(fluentIcon(QStringLiteral("reload"), dark, 15));
    bRel->setToolTip(QStringLiteral("Reload"));
    connect(bRel, &QPushButton::clicked, this, [this]() { m_tab->reload(); });
    bar->addWidget(bRel);
    mk(QStringLiteral("F12"), QStringLiteral("Open DevTools"), [this]() { m_tab->openDevTools(); });
    auto* bPop = new QPushButton(this);
    bPop->setObjectName(QStringLiteral("flat"));
    bPop->setIcon(fluentIcon(QStringLiteral("popout"), dark, 15));
    bPop->setToolTip(QStringLiteral("Open in separate window"));
    connect(bPop, &QPushButton::clicked, this, [this]() { emit detachRequested(m_txtUrl->text()); });
    bar->addWidget(bPop);
    lay->addLayout(bar);

    m_tab = new WebTab(this, startUrl, dark, settings);
    connect(m_tab, &WebTab::urlChanged, m_txtUrl, &QLineEdit::setText);
    lay->addWidget(m_tab, 1);
}

void WebRunnerEmbed::loadUrl(const QString& url) { m_txtUrl->setText(url); m_tab->navigate(url); }
void WebRunnerEmbed::applySettings(const core::OrderedJson& settings) { m_tab->applySettings(settings); }
void WebRunnerEmbed::setDark(bool dark) { m_tab->setDark(dark); }
void WebRunnerEmbed::shutdown() { m_tab->shutdown(); }

} // namespace ui
