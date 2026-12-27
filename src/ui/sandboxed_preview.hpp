#pragma once

#include <QByteArray>
#include <QString>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTextBrowser;

namespace ui {

// Sandboxed Edge WebView2 preview widget for modern HTML/CSS/SVG/PDF/Image responses.
// Scripts are DISABLED by default (toggleable via "Allow scripts"), host objects and
// web messages are blocked, and external link clicks open in the system browser.
// Lazily initializes WebView2 only when shown, and falls back to QTextBrowser if unavailable.
class SandboxedPreview : public QWidget {
    Q_OBJECT
public:
    explicit SandboxedPreview(QWidget* parent = nullptr, bool dark = true, bool allowScriptsDefault = false);
    ~SandboxedPreview() override;

    void setDark(bool dark);
    void setHtml(const QString& html);
    void setContent(const QByteArray& rawBytes, const QString& contentType, const QString& fallbackText = {});
    void setPlaceholderText(const QString& text);
    void clear();

    bool isUsingWebView2() const { return m_useWebView; }
    bool scriptsAllowed() const { return m_allowScripts; }

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void initWebViewIfNeeded();
    void renderCurrent();
    void updateBounds();
    void openExternal();
    void cleanupTempFile();
    void applyZoom(double factor);

    struct Impl;
    Impl* m_impl = nullptr;

    bool m_dark = true;
    bool m_allowScripts = false;
    bool m_useWebView = false;
    bool m_initAttempted = false;
    bool m_hasContent = false;
    double m_zoom = 1.0;

    QString m_html;
    QByteArray m_rawBytes;
    QString m_contentType;
    QString m_fallbackText;
    QString m_tempFilePath;
    QString m_placeholder;

    QLabel* m_lblBadge = nullptr;
    QCheckBox* m_chkScripts = nullptr;
    QLabel* m_lblZoom = nullptr;
    QPushButton* m_btnOpen = nullptr;
    QStackedWidget* m_stack = nullptr;
    QWidget* m_wvHost = nullptr;
    QTextBrowser* m_fallback = nullptr;
};

} // namespace ui
