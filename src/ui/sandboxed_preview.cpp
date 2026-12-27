#include "ui/sandboxed_preview.hpp"
#include "core/models.hpp"
#include "ui/theme.hpp"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QShowEvent>
#include <QStackedWidget>
#include <QStyle>
#include <QTextBrowser>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <cstring>
#include <functional>

#ifdef HAS_WEBVIEW2
#include <windows.h>
#include <objbase.h>
#include <WebView2.h>
#include <atomic>
#include <string>

namespace {

template <typename Interface, typename... Args>
class PreviewHandler final : public Interface {
public:
    using Func = std::function<HRESULT(Args...)>;
    PreviewHandler(const IID& expectedIid, Func fn)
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

using CreateEnvFn = HRESULT(STDAPICALLTYPE*)(
    PCWSTR browserExecutableFolder,
    PCWSTR userDataFolder,
    ICoreWebView2EnvironmentOptions* environmentOptions,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* environmentCreatedHandler);

CreateEnvFn loadPreviewCreateEnvFn() {
    static CreateEnvFn fn = nullptr;
    static bool tried = false;
    if (tried) return fn;
    tried = true;
    HMODULE mod = LoadLibraryW(L"WebView2Loader.dll");
    if (!mod) return nullptr;
    FARPROC raw = GetProcAddress(mod, "CreateCoreWebView2EnvironmentWithOptions");
    if (raw) std::memcpy(&fn, &raw, sizeof(fn));
    return fn;
}

std::wstring toW(const QString& s) {
    return s.toStdWString();
}

QString fromW(LPCWSTR ws) {
    return ws ? QString::fromWCharArray(ws) : QString();
}

} // namespace
#endif // HAS_WEBVIEW2

namespace ui {

struct SandboxedPreview::Impl {
#ifdef HAS_WEBVIEW2
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;
    ICoreWebView2Settings* settings = nullptr;
    EventRegistrationToken navToken{};
    EventRegistrationToken newWinToken{};
    bool ready = false;
#endif
};

SandboxedPreview::SandboxedPreview(QWidget* parent, bool dark, bool allowScriptsDefault)
    : QWidget(parent)
    , m_impl(new Impl())
    , m_dark(dark)
    , m_allowScripts(allowScriptsDefault) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // Slim preview control strip
    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("previewBar"));
    auto* bl = new QHBoxLayout(bar);
    bl->setContentsMargins(8, 3, 6, 3);
    bl->setSpacing(8);

    m_lblBadge = new QLabel(QStringLiteral("Preview (sandboxed)"), bar);
    m_lblBadge->setProperty("tone", QStringLiteral("dim"));
    bl->addWidget(m_lblBadge);

    m_chkScripts = new QCheckBox(QStringLiteral("Allow scripts"), bar);
    m_chkScripts->setChecked(m_allowScripts);
    m_chkScripts->setToolTip(QStringLiteral("JavaScript is disabled by default for safety. Toggle to run scripts inside the preview."));
    connect(m_chkScripts, &QCheckBox::toggled, this, [this](bool on) {
        m_allowScripts = on;
#ifdef HAS_WEBVIEW2
        if (m_impl && m_impl->settings) {
            m_impl->settings->put_IsScriptEnabled(on ? TRUE : FALSE);
        }
#endif
        renderCurrent();
    });
    bl->addWidget(m_chkScripts);
    bl->addStretch();

    auto* btnZmOut = new QPushButton(QStringLiteral("−"), bar);
    btnZmOut->setObjectName(QStringLiteral("flat"));
    btnZmOut->setFixedSize(24, 22);
    connect(btnZmOut, &QPushButton::clicked, this, [this]() { applyZoom(m_zoom - 0.15); });
    m_lblZoom = new QLabel(QStringLiteral("100%"), bar);
    m_lblZoom->setProperty("tone", QStringLiteral("dim"));
    auto* btnZmIn = new QPushButton(QStringLiteral("+"), bar);
    btnZmIn->setObjectName(QStringLiteral("flat"));
    btnZmIn->setFixedSize(24, 22);
    connect(btnZmIn, &QPushButton::clicked, this, [this]() { applyZoom(m_zoom + 0.15); });
    m_btnOpen = new QPushButton(QStringLiteral("Open in browser"), bar);
    m_btnOpen->setObjectName(QStringLiteral("flat"));
    m_btnOpen->setFixedHeight(22);
    m_btnOpen->setEnabled(false);
    connect(m_btnOpen, &QPushButton::clicked, this, &SandboxedPreview::openExternal);

    bl->addWidget(btnZmOut);
    bl->addWidget(m_lblZoom);
    bl->addWidget(btnZmIn);
    bl->addWidget(m_btnOpen);
    lay->addWidget(bar);

    m_stack = new QStackedWidget(this);
    m_fallback = new QTextBrowser(m_stack);
    m_fallback->setOpenExternalLinks(true);
    m_stack->addWidget(m_fallback); // index 0

    m_wvHost = new QWidget(m_stack);
    m_wvHost->setAttribute(Qt::WA_NativeWindow, true);
    m_stack->addWidget(m_wvHost);   // index 1
    m_stack->setCurrentIndex(0);
    lay->addWidget(m_stack, 1);
}

SandboxedPreview::~SandboxedPreview() {
    cleanupTempFile();
#ifdef HAS_WEBVIEW2
    if (m_impl) {
        if (m_impl->webview) {
            m_impl->webview->remove_NavigationStarting(m_impl->navToken);
            m_impl->webview->remove_NewWindowRequested(m_impl->newWinToken);
            m_impl->webview->Release();
            m_impl->webview = nullptr;
        }
        if (m_impl->settings) { m_impl->settings->Release(); m_impl->settings = nullptr; }
        if (m_impl->controller) {
            m_impl->controller->Close();
            m_impl->controller->Release();
            m_impl->controller = nullptr;
        }
    }
#endif
    delete m_impl;
    m_impl = nullptr;
}

void SandboxedPreview::setDark(bool dark) {
    m_dark = dark;
    if (m_hasContent) renderCurrent();
}

void SandboxedPreview::setPlaceholderText(const QString& text) {
    m_placeholder = text;
    if (m_fallback) m_fallback->setPlaceholderText(text);
}

void SandboxedPreview::setHtml(const QString& html) {
    cleanupTempFile();
    m_hasContent = !html.trimmed().isEmpty();
    m_html = html;
    m_rawBytes.clear();
    m_contentType = QStringLiteral("text/html");
    m_fallbackText = html;
    if (m_btnOpen) m_btnOpen->setEnabled(m_hasContent);
    if (isVisible()) initWebViewIfNeeded();
    renderCurrent();
}

void SandboxedPreview::setContent(const QByteArray& rawBytes, const QString& contentType, const QString& fallbackText) {
    cleanupTempFile();
    m_rawBytes = rawBytes;
    m_contentType = contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
    m_fallbackText = fallbackText;
    m_html.clear();
    m_hasContent = !rawBytes.isEmpty() || !fallbackText.isEmpty();
    if (m_btnOpen) m_btnOpen->setEnabled(m_hasContent);
    if (isVisible()) initWebViewIfNeeded();
    renderCurrent();
}

void SandboxedPreview::clear() {
    cleanupTempFile();
    m_hasContent = false;
    m_html.clear();
    m_rawBytes.clear();
    m_contentType.clear();
    m_fallbackText.clear();
    if (m_btnOpen) m_btnOpen->setEnabled(false);
    if (m_fallback) m_fallback->clear();
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->ready && m_impl->webview) {
        m_impl->webview->NavigateToString(L"<!doctype html><html><body style='background:transparent'></body></html>");
    }
#endif
}

void SandboxedPreview::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (m_hasContent) initWebViewIfNeeded();
    updateBounds();
}

void SandboxedPreview::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateBounds();
}

void SandboxedPreview::updateBounds() {
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->controller && m_wvHost) {
        const double dpr = m_wvHost->devicePixelRatioF();
        RECT r{0, 0, static_cast<LONG>(m_wvHost->width() * dpr), static_cast<LONG>(m_wvHost->height() * dpr)};
        m_impl->controller->put_Bounds(r);
    }
#endif
}

void SandboxedPreview::applyZoom(double factor) {
    m_zoom = qBound(0.5, factor, 3.0);
    if (m_lblZoom) m_lblZoom->setText(QStringLiteral("%1%").arg(qRound(m_zoom * 100.0)));
#ifdef HAS_WEBVIEW2
    if (m_impl && m_impl->controller) m_impl->controller->put_ZoomFactor(m_zoom);
#endif
}

void SandboxedPreview::cleanupTempFile() {
    if (!m_tempFilePath.isEmpty()) {
        QFile::remove(m_tempFilePath);
        m_tempFilePath.clear();
    }
}

void SandboxedPreview::openExternal() {
    if (!m_hasContent) return;
    if (!m_tempFilePath.isEmpty() && QFile::exists(m_tempFilePath)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_tempFilePath));
        return;
    }
    const bool isPdf = m_contentType.contains(QLatin1String("pdf")) || m_rawBytes.startsWith("%PDF-");
    const bool isSvg = m_contentType.contains(QLatin1String("svg"));
    const QString ext = isPdf ? QStringLiteral(".pdf") : (isSvg ? QStringLiteral(".svg") : QStringLiteral(".html"));
    const QString path = QDir::tempPath() + QStringLiteral("/api_tester_preview_%1%2")
        .arg(QUuid::createUuid().toString(QUuid::Id128).left(8), ext);
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (!m_html.isEmpty()) f.write(m_html.toUtf8());
        else if (!m_rawBytes.isEmpty()) f.write(m_rawBytes);
        else f.write(m_fallbackText.toUtf8());
        f.close();
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

void SandboxedPreview::initWebViewIfNeeded() {
#ifdef HAS_WEBVIEW2
    if (m_initAttempted || !m_wvHost) return;
    auto createEnv = loadPreviewCreateEnvFn();
    if (!createEnv) {
        m_initAttempted = true;
        if (m_lblBadge) m_lblBadge->setText(QStringLiteral("Fallback Preview"));
        return;
    }
    m_initAttempted = true;
    const QString userData = core::dataDirPath() + QStringLiteral("/webview2_preview");
    QDir().mkpath(userData);
    QPointer<SandboxedPreview> self(this);

    auto* envHandler = new PreviewHandler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
        IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
        [self](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (!self || FAILED(hr) || !env) {
                if (self && self->m_lblBadge) self->m_lblBadge->setText(QStringLiteral("Fallback Preview"));
                return S_OK;
            }
            HWND hwnd = reinterpret_cast<HWND>(self->m_wvHost->winId());
            auto* ctrlHandler = new PreviewHandler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
                IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
                [self](HRESULT hr2, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (!self || FAILED(hr2) || !ctrl || !self->m_impl) {
                        if (self && self->m_lblBadge) self->m_lblBadge->setText(QStringLiteral("Fallback Preview"));
                        return S_OK;
                    }
                    ctrl->AddRef();
                    self->m_impl->controller = ctrl;
                    ctrl->get_CoreWebView2(&self->m_impl->webview);
                    if (!self->m_impl->webview) return S_OK;

                    ICoreWebView2Settings* settings = nullptr;
                    if (SUCCEEDED(self->m_impl->webview->get_Settings(&settings)) && settings) {
                        settings->put_IsScriptEnabled(self->m_allowScripts ? TRUE : FALSE);
                        settings->put_IsWebMessageEnabled(FALSE);
                        settings->put_AreHostObjectsAllowed(FALSE);
                        settings->put_AreDevToolsEnabled(FALSE);
                        settings->put_IsStatusBarEnabled(FALSE);
                        self->m_impl->settings = settings;
                    }

                    // Block external navigations inside the sandbox; open clicked links externally.
                    auto* navHandler = new PreviewHandler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(
                        IID_ICoreWebView2NavigationStartingEventHandler,
                        [self](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                            if (!self || !args) return S_OK;
                            LPWSTR uriW = nullptr;
                            if (SUCCEEDED(args->get_Uri(&uriW)) && uriW) {
                                const QString uri = fromW(uriW);
                                CoTaskMemFree(uriW);
                                const bool allowed = uri.startsWith(QLatin1String("about:"), Qt::CaseInsensitive) ||
                                                     uri.startsWith(QLatin1String("data:"), Qt::CaseInsensitive) ||
                                                     (!self->m_tempFilePath.isEmpty() &&
                                                      uri.startsWith(QUrl::fromLocalFile(self->m_tempFilePath).toString(), Qt::CaseInsensitive));
                                if (!allowed) {
                                    args->put_Cancel(TRUE);
                                    if (uri.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) ||
                                        uri.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
                                        QDesktopServices::openUrl(QUrl(uri));
                                    }
                                }
                            }
                            return S_OK;
                        });
                    self->m_impl->webview->add_NavigationStarting(navHandler, &self->m_impl->navToken);
                    navHandler->Release();

                    auto* newWinHandler = new PreviewHandler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
                        IID_ICoreWebView2NewWindowRequestedEventHandler,
                        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                            if (!args) return S_OK;
                            LPWSTR uriW = nullptr;
                            if (SUCCEEDED(args->get_Uri(&uriW)) && uriW) {
                                const QString uri = fromW(uriW);
                                CoTaskMemFree(uriW);
                                args->put_Handled(TRUE);
                                if (uri.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) ||
                                    uri.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
                                    QDesktopServices::openUrl(QUrl(uri));
                                }
                            }
                            return S_OK;
                        });
                    self->m_impl->webview->add_NewWindowRequested(newWinHandler, &self->m_impl->newWinToken);
                    newWinHandler->Release();

                    self->m_impl->ready = true;
                    self->m_useWebView = true;
                    self->m_stack->setCurrentIndex(1);
                    if (self->m_lblBadge) {
                        self->m_lblBadge->setText(QStringLiteral("Sandboxed Chromium"));
                        self->m_lblBadge->setProperty("tone", QStringLiteral("ok"));
                        if (auto* st = self->m_lblBadge->style()) { st->unpolish(self->m_lblBadge); st->polish(self->m_lblBadge); }
                    }
                    self->updateBounds();
                    self->applyZoom(self->m_zoom);
                    self->renderCurrent();
                    return S_OK;
                });
            env->CreateCoreWebView2Controller(hwnd, ctrlHandler);
            ctrlHandler->Release();
            return S_OK;
        });

    const std::wstring ud = toW(userData);
    const HRESULT hr = createEnv(nullptr, ud.c_str(), nullptr, envHandler);
    envHandler->Release();
    if (FAILED(hr) && m_lblBadge) {
        m_lblBadge->setText(QStringLiteral("Fallback Preview"));
    }
#else
    m_initAttempted = true;
    if (m_lblBadge) m_lblBadge->setText(QStringLiteral("Fallback Preview"));
#endif
}

void SandboxedPreview::renderCurrent() {
    if (!m_hasContent) {
        if (m_fallback) m_fallback->clear();
        return;
    }

    const auto c = theme::colors(m_dark ? 1 : 0);
    const bool isPdf = m_contentType.contains(QLatin1String("pdf")) || m_rawBytes.startsWith("%PDF-");
    const bool isSvg = m_contentType.contains(QLatin1String("svg"));
    const bool isImage = m_contentType.startsWith(QLatin1String("image/")) && !isSvg;
    const bool isHtml = !m_html.isEmpty() || m_contentType.contains(QLatin1String("html"));

    QString docHtml;
    if (isHtml) {
        docHtml = !m_html.isEmpty() ? m_html : QString::fromUtf8(m_rawBytes);
    } else if (isSvg) {
        docHtml = QStringLiteral(
            "<!doctype html><html><body style='margin:0;display:flex;align-items:center;justify-content:center;min-height:100vh;background:%1'>%2</body></html>")
            .arg(c["bg"], QString::fromUtf8(m_rawBytes));
    } else if (isImage && !m_rawBytes.isEmpty()) {
        const QString b64 = QString::fromLatin1(m_rawBytes.toBase64());
        docHtml = QStringLiteral(
            "<!doctype html><html><body style='margin:0;display:flex;align-items:center;justify-content:center;min-height:100vh;background:%1'>"
            "<img style='max-width:100%;max-height:100vh;object-fit:contain' src='data:%2;base64,%3'></body></html>")
            .arg(c["bg"], m_contentType, b64);
    } else if (isPdf) {
        docHtml = QStringLiteral("<p style='padding:16px;font-family:Segoe UI,sans-serif;color:%1'>PDF response (%2 KB). Click <b>Open in browser</b> to view if fallback preview is active.</p>")
            .arg(c["text"]).arg(m_rawBytes.size() / 1024.0, 0, 'f', 1);
    } else {
        docHtml = QStringLiteral(
            "<!doctype html><html><body style='margin:0;padding:10px;background:%1;color:%2;font-family:Consolas,monospace;font-size:12px'>"
            "<pre style='white-space:pre-wrap;word-break:break-word;margin:0'>%3</pre></body></html>")
            .arg(c["bg"], c["text"], m_fallbackText.left(300000).toHtmlEscaped());
    }

#ifdef HAS_WEBVIEW2
    if (m_useWebView && m_impl && m_impl->ready && m_impl->webview) {
        if (isPdf && !m_rawBytes.isEmpty()) {
            cleanupTempFile();
            m_tempFilePath = QDir::tempPath() + QStringLiteral("/api_tester_preview_%1.pdf")
                .arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
            QFile f(m_tempFilePath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(m_rawBytes);
                f.close();
                const std::wstring wurl = toW(QUrl::fromLocalFile(m_tempFilePath).toString());
                m_impl->webview->Navigate(wurl.c_str());
                return;
            }
        }
        // WebView2 NavigateToString has a 2 MB limit; spill larger HTML/SVG docs to a temp file
        if (docHtml.size() > 1500000) {
            cleanupTempFile();
            m_tempFilePath = QDir::tempPath() + QStringLiteral("/api_tester_preview_%1.html")
                .arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
            QFile f(m_tempFilePath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(docHtml.toUtf8());
                f.close();
                const std::wstring wurl = toW(QUrl::fromLocalFile(m_tempFilePath).toString());
                m_impl->webview->Navigate(wurl.c_str());
                return;
            }
        }
        const std::wstring whtml = toW(docHtml);
        m_impl->webview->NavigateToString(whtml.c_str());
        return;
    }
#endif
    if (m_fallback) m_fallback->setHtml(docHtml);
}

} // namespace ui
