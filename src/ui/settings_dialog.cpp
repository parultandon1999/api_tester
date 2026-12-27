#include "ui/settings_dialog.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/toggle_switch.hpp"
#include "ui/validators.hpp"
#include "ui/dialogs.hpp"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHeaderView>
#include <QClipboard>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QUrl>

namespace ui {

SettingsDialog::SettingsDialog(const core::OrderedJson& settings, QWidget* parent,
                               bool dark, core::Storage* storage)
    : QDialog(parent), m_settings(settings), m_storage(storage), m_dark(dark) {
    core::mergeDefaultSettings(m_settings);
    setWindowTitle(QStringLiteral("Settings"));
    configureSubWindow(this, 980, 680);
    theme::applyNativeWindowStyle(this, m_dark);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    auto* left = new QWidget(this);
    left->setObjectName(QStringLiteral("settingsNav"));
    left->setFixedWidth(196);
    auto* ll = new QVBoxLayout(left);
    ll->setContentsMargins(10, 10, 10, 10);
    ll->setSpacing(8);

    m_txtSearch = new QLineEdit(left);
    m_txtSearch->setPlaceholderText(QStringLiteral("Search settings…"));
    m_txtSearch->setClearButtonEnabled(true);
    connect(m_txtSearch, &QLineEdit::textChanged, this, &SettingsDialog::onSearch);
    ll->addWidget(m_txtSearch);

    m_nav = new QListWidget(left);
    m_nav->setFrameShape(QFrame::NoFrame);
    connect(m_nav, &QListWidget::currentRowChanged, this, [this](int r) {
        if (r >= 0 && r < m_pages->count()) m_pages->setCurrentIndex(r);
    });
    ll->addWidget(m_nav, 1);

    m_lblFound = new QLabel(left);
    m_lblFound->setObjectName(QStringLiteral("hint"));
    m_lblFound->setWordWrap(true);
    ll->addWidget(m_lblFound);
    body->addWidget(left);

    m_pages = new QStackedWidget(this);
    body->addWidget(m_pages, 1);
    root->addLayout(body, 1);

    auto add = [&](const QString& title, const QString& iconName, auto fn) {
        const int idx = m_pages->count();
        m_pages->addWidget(scrollable((this->*fn)(idx)));
        auto* item = new QListWidgetItem(fluentIcon(iconName, m_dark, 16), title);
        item->setSizeHint(QSize(0, 34));
        m_nav->addItem(item);
    };
    add(QStringLiteral("General"), QStringLiteral("home"), &SettingsDialog::pageGeneral);
    add(QStringLiteral("Appearance"), QStringLiteral("palette"), &SettingsDialog::pageAppearance);
    add(QStringLiteral("Editor"), QStringLiteral("code"), &SettingsDialog::pageEditor);
    add(QStringLiteral("Requests"), QStringLiteral("send"), &SettingsDialog::pageRequests);
    add(QStringLiteral("Scripts & Tests"), QStringLiteral("terminal"), &SettingsDialog::pageScripts);
    add(QStringLiteral("Web Runner"), QStringLiteral("globe"), &SettingsDialog::pageRunner);
    add(QStringLiteral("Rendering"), QStringLiteral("bolt"), &SettingsDialog::pageRendering);
    add(QStringLiteral("Privacy & Data"), QStringLiteral("shield"), &SettingsDialog::pageData);
    add(QStringLiteral("Shortcuts"), QStringLiteral("keyboard"), &SettingsDialog::pageShortcuts);
    add(QStringLiteral("Advanced"), QStringLiteral("sliders"), &SettingsDialog::pageAdvanced);
    m_nav->setIconSize(QSize(16, 16));
    m_nav->setCurrentRow(0);

    auto* sep = new QFrame(this);
    sep->setFixedHeight(1);
    sep->setStyleSheet(QStringLiteral("background: %1;").arg(theme::colors(m_dark ? 1 : 0)["border_soft"]));
    root->addWidget(sep);

    auto* footer = new QWidget(this);
    auto* fl = new QHBoxLayout(footer);
    fl->setContentsMargins(16, 10, 16, 12);
    fl->setSpacing(6);
    auto addFBtn = [&](const QString& t, auto fn) {
        auto* b = new QPushButton(t, footer);
        b->setObjectName(QStringLiteral("flat"));
        connect(b, &QPushButton::clicked, this, fn);
        fl->addWidget(b);
    };
    addFBtn(QStringLiteral("Import"), [this]() { importJson(); });
    addFBtn(QStringLiteral("Export"), [this]() { exportJson(); });
    addFBtn(QStringLiteral("Reset page"), [this]() { resetPage(); });
    fl->addStretch();

    auto* btns = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel | QDialogButtonBox::Apply | QDialogButtonBox::RestoreDefaults,
        footer);
    btns->button(QDialogButtonBox::RestoreDefaults)->setObjectName(QStringLiteral("flat"));
    btns->button(QDialogButtonBox::Apply)->setObjectName(QStringLiteral("flat"));
    btns->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("primary"));
    auto validateBeforeApply = [this]() -> bool {
        QStringList errs;
        auto chk = [&](QWidget* w, const validate::Result& r, const QString& label) {
            validate::setFieldValid(w, r);
            if (!r.valid) errs << QStringLiteral("• %1: %2").arg(label, r.message);
        };
        chk(m_txtHome, validate::httpUrl(m_txtHome->text(), true, false), QStringLiteral("Web Runner home page"));
        chk(m_txtProxy, validate::proxyUrl(m_txtProxy->text()), QStringLiteral("Proxy"));
        chk(m_txtSearchEngine, validate::searchUrlTemplate(m_txtSearchEngine->text()), QStringLiteral("Search engine URL"));
        chk(m_txtWatch, validate::filePath(m_txtWatch->text(), true, true), QStringLiteral("Live reload folder"));
        chk(m_txtFlags, validate::extraFlags(m_txtFlags->toPlainText()), QStringLiteral("Extra Chromium flags"));
        for (const auto& h : m_tblHeaders->items()) {
            const auto nr = validate::headerName(h.key);
            if (!nr.valid) errs << QStringLiteral("• Default header: %1").arg(nr.message);
            const auto vr = validate::headerValue(h.value);
            if (!vr.valid) errs << QStringLiteral("• Default header \"%1\": %2").arg(h.key, vr.message);
        }
        for (const auto& h : m_tblWebHeaders->items()) {
            const auto nr = validate::headerName(h.key);
            if (!nr.valid) errs << QStringLiteral("• Web Runner header: %1").arg(nr.message);
            const auto vr = validate::headerValue(h.value);
            if (!vr.valid) errs << QStringLiteral("• Web Runner header \"%1\": %2").arg(h.key, vr.message);
        }
        if (!errs.isEmpty()) {
            dialogs::warning(this, QStringLiteral("Invalid settings"),
                             QStringLiteral("Please fix the following before saving:\n\n") + errs.join(QLatin1Char('\n')));
            return false;
        }
        return true;
    };

    validate::attach(m_txtHome, [](const QString& s) { return validate::httpUrl(s, true, false); });
    validate::attach(m_txtProxy, [](const QString& s) { return validate::proxyUrl(s); });
    validate::attach(m_txtSearchEngine, [](const QString& s) { return validate::searchUrlTemplate(s); });
    validate::attach(m_txtWatch, [](const QString& s) { return validate::filePath(s, true, true); });
    connect(m_txtFlags, &QPlainTextEdit::textChanged, this, [this]() {
        validate::setFieldValid(m_txtFlags, validate::extraFlags(m_txtFlags->toPlainText()));
    });

    connect(btns, &QDialogButtonBox::accepted, this, [this, validateBeforeApply]() {
        if (!validateBeforeApply()) return;
        m_settings = values();
        emit applied(m_settings);
        accept();
    });
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btns->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this, validateBeforeApply]() {
        if (!validateBeforeApply()) return;
        m_settings = values();
        emit applied(m_settings);
    });
    connect(btns->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, &SettingsDialog::restoreAll);
    fl->addWidget(btns);
    root->addWidget(footer);
}

void SettingsDialog::selectPage(const QString& title) {
    for (int i = 0; i < m_nav->count(); ++i) {
        if (m_nav->item(i)->text().compare(title, Qt::CaseInsensitive) == 0) {
            m_nav->setCurrentRow(i);
            return;
        }
    }
}

QWidget* SettingsDialog::scrollable(QWidget* w) {
    auto* area = new QScrollArea();
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(w);
    return area;
}

QWidget* SettingsDialog::makePage(const QString& title, const QString& subtitle, QVBoxLayout*& outLay) {
    auto* page = new QWidget();
    outLay = new QVBoxLayout(page);
    outLay->setContentsMargins(28, 22, 28, 22);
    outLay->setSpacing(4);
    auto* h = new QLabel(title, page);
    h->setObjectName(QStringLiteral("pageTitle"));
    outLay->addWidget(h);
    if (!subtitle.isEmpty()) {
        auto* s = new QLabel(subtitle, page);
        s->setObjectName(QStringLiteral("hint"));
        s->setWordWrap(true);
        outLay->addWidget(s);
    }
    return page;
}

QVBoxLayout* SettingsDialog::makeGroup(QVBoxLayout* lay, const QString& title) {
    auto* hdr = new QLabel(title.toUpper());
    hdr->setObjectName(QStringLiteral("settingsSectionTitle"));
    lay->addWidget(hdr);
    auto* sec = new QVBoxLayout();
    sec->setContentsMargins(0, 0, 0, 0);
    sec->setSpacing(0);
    lay->addLayout(sec);
    return sec;
}

QWidget* SettingsDialog::regRow(QVBoxLayout* sectionLay, int pageIdx, const QString& label, QWidget* w,
                                const QString& hint, const QString& iconName) {
    auto* card = new QWidget();
    card->setObjectName(QStringLiteral("settingsCard"));
    card->setAttribute(Qt::WA_StyledBackground, true);
    auto* row = new QHBoxLayout(card);
    row->setContentsMargins(4, 12, 4, 12);
    row->setSpacing(14);

    if (!iconName.isEmpty()) {
        auto* ic = new QLabel(card);
        ic->setPixmap(fluentIcon(iconName, m_dark, 18).pixmap(18, 18));
        ic->setFixedSize(22, 22);
        row->addWidget(ic);
    }

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);
    auto* lblTitle = new QLabel(label, card);
    lblTitle->setStyleSheet(QStringLiteral("font-weight: 500;"));
    textCol->addWidget(lblTitle);
    if (!hint.isEmpty()) {
        auto* lblSub = new QLabel(hint, card);
        lblSub->setObjectName(QStringLiteral("hint"));
        lblSub->setWordWrap(true);
        textCol->addWidget(lblSub);
    }
    row->addLayout(textCol, 1);

    if (w->minimumWidth() < 120 && qobject_cast<QLineEdit*>(w)) w->setMinimumWidth(220);
    row->addWidget(w, 0, Qt::AlignRight | Qt::AlignVCenter);
    sectionLay->addWidget(card);
    m_fields.append({pageIdx, (label + QLatin1Char(' ') + hint).toLower(), card});
    return w;
}

QCheckBox* SettingsDialog::regCheck(QVBoxLayout* sectionLay, int pageIdx, const QString& text, const char* key,
                                    const QString& hint, const QString& iconName) {
    auto* sw = new ToggleSwitch();
    sw->setChecked(core::jBool(m_settings, key, false));
    sw->setFixedSize(sw->sizeHint());
    if (!hint.isEmpty()) sw->setToolTip(hint);

    auto* card = new QWidget();
    card->setObjectName(QStringLiteral("settingsCard"));
    card->setAttribute(Qt::WA_StyledBackground, true);
    auto* row = new QHBoxLayout(card);
    row->setContentsMargins(4, 12, 6, 12);
    row->setSpacing(14);

    if (!iconName.isEmpty()) {
        auto* ic = new QLabel(card);
        ic->setPixmap(fluentIcon(iconName, m_dark, 18).pixmap(18, 18));
        ic->setFixedSize(22, 22);
        row->addWidget(ic);
    }

    auto* textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);
    auto* lblTitle = new QLabel(text, card);
    lblTitle->setStyleSheet(QStringLiteral("font-weight: 500;"));
    textCol->addWidget(lblTitle);
    if (!hint.isEmpty()) {
        auto* lblSub = new QLabel(hint, card);
        lblSub->setObjectName(QStringLiteral("hint"));
        lblSub->setWordWrap(true);
        textCol->addWidget(lblSub);
    }
    row->addLayout(textCol, 1);
    row->addWidget(sw, 0, Qt::AlignRight | Qt::AlignVCenter);
    sectionLay->addWidget(card);
    m_fields.append({pageIdx, (text + QLatin1Char(' ') + hint).toLower(), card});
    return sw;
}

QWidget* SettingsDialog::pageGeneral(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("General"), QStringLiteral("Startup and saving behaviour."), lay);
    auto* f1 = makeGroup(lay, QStringLiteral("Startup"));
    m_chkRestore = regCheck(f1, idx, QStringLiteral("Reopen the request tabs I had open last time"), "restore_tabs");
    m_chkRestoreWeb = regCheck(f1, idx, QStringLiteral("Reopen Web Runner tabs as well"), "web_restore_tabs");
    m_txtHome = new QLineEdit(core::jStr(m_settings, "web_runner_home"));
    regRow(f1, idx, QStringLiteral("Web Runner home page"), m_txtHome);
    auto* f2 = makeGroup(lay, QStringLiteral("Saving"));
    m_chkAutosave = regCheck(f2, idx, QStringLiteral("Auto-save collections after every change"), "auto_save");
    m_chkBackupOnSave = regCheck(f2, idx, QStringLiteral("Create .bak backup copy before overwriting files"), "backup_on_save");
    m_chkConfirmQuit = regCheck(f2, idx, QStringLiteral("Ask before quitting with unsaved tabs"), "confirm_on_quit");
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageAppearance(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Appearance"), QStringLiteral("Applied live — press Apply to preview immediately."), lay);
    auto* f1 = makeGroup(lay, QStringLiteral("Theme"));
    m_cmbTheme = new QComboBox();
    m_cmbTheme->addItems({QStringLiteral("Light"), QStringLiteral("Dark"), QStringLiteral("Follow the system")});
    const QString t = core::jStr(m_settings, "theme", QStringLiteral("dark"));
    m_cmbTheme->setCurrentIndex(t == QLatin1String("light") ? 0 : (t == QLatin1String("system") ? 2 : 1));
    regRow(f1, idx, QStringLiteral("Theme"), m_cmbTheme);

    m_cmbAccent = new QComboBox();
    for (const auto& n : theme::accentNames()) m_cmbAccent->addItem(n.left(1).toUpper() + n.mid(1));
    const int ai = theme::accentNames().indexOf(core::jStr(m_settings, "accent", QStringLiteral("blue")));
    m_cmbAccent->setCurrentIndex(qMax(0, ai));
    regRow(f1, idx, QStringLiteral("Accent colour"), m_cmbAccent);

    m_cmbDensity = new QComboBox();
    for (const auto& n : theme::densityNames()) m_cmbDensity->addItem(n.left(1).toUpper() + n.mid(1));
    const int di = theme::densityNames().indexOf(core::jStr(m_settings, "density", QStringLiteral("normal")));
    m_cmbDensity->setCurrentIndex(qMax(0, di));
    regRow(f1, idx, QStringLiteral("Density"), m_cmbDensity);

    auto* f2 = makeGroup(lay, QStringLiteral("Fonts"));
    m_spnFont = new QSpinBox();
    m_spnFont->setRange(7, 20);
    m_spnFont->setSuffix(QStringLiteral(" pt"));
    m_spnFont->setValue(core::jInt(m_settings, "font_size", 10));
    regRow(f2, idx, QStringLiteral("Interface font size"), m_spnFont);
    m_txtUiFont = new QLineEdit(core::jStr(m_settings, "ui_font"));
    m_txtUiFont->setPlaceholderText(QStringLiteral("Auto (Segoe UI, Inter)"));
    regRow(f2, idx, QStringLiteral("Interface font"), m_txtUiFont);
    m_txtMono = new QLineEdit(core::jStr(m_settings, "mono_font"));
    m_txtMono->setPlaceholderText(QStringLiteral("Auto (Cascadia Mono, JetBrains Mono, Consolas)"));
    regRow(f2, idx, QStringLiteral("Monospace font"), m_txtMono);

    auto* f3 = makeGroup(lay, QStringLiteral("Window"));
    m_cmbTabPos = new QComboBox();
    m_cmbTabPos->addItems({QStringLiteral("top"), QStringLiteral("bottom"), QStringLiteral("left"), QStringLiteral("right")});
    m_cmbTabPos->setCurrentIndex(qMax(0, m_cmbTabPos->findText(core::jStr(m_settings, "tab_position", QStringLiteral("top")).toLower())));
    regRow(f3, idx, QStringLiteral("Tab bar position"), m_cmbTabPos);
    m_chkToolbar = regCheck(f3, idx, QStringLiteral("Show the main toolbar"), "show_toolbar");
    m_chkStatusbar = regCheck(f3, idx, QStringLiteral("Show the status bar"), "show_statusbar");
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageEditor(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Editor"), QStringLiteral("Body, script, and header editors."), lay);
    auto* f = makeGroup(lay, QStringLiteral("Behaviour"));
    m_chkWrap = regCheck(f, idx, QStringLiteral("Wrap long lines"), "editor_word_wrap");
    m_chkLines = regCheck(f, idx, QStringLiteral("Show line numbers"), "editor_line_numbers");
    m_chkPairs = regCheck(f, idx, QStringLiteral("Auto-close brackets and quotes"), "editor_auto_pairs");
    m_chkFormatLoad = regCheck(f, idx, QStringLiteral("Format JSON bodies when a request is opened"), "editor_format_on_load");
    m_spnTab = new QSpinBox();
    m_spnTab->setRange(1, 8);
    m_spnTab->setValue(core::jInt(m_settings, "editor_tab_width", 2));
    regRow(f, idx, QStringLiteral("Indent width"), m_spnTab);
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageRequests(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Requests"), QStringLiteral("Defaults for new requests."), lay);
    auto* f1 = makeGroup(lay, QStringLiteral("Connection"));
    m_spnTimeout = new QDoubleSpinBox();
    m_spnTimeout->setRange(1, 600);
    m_spnTimeout->setDecimals(0);
    m_spnTimeout->setSuffix(QStringLiteral(" s"));
    m_spnTimeout->setValue(core::jDouble(m_settings, "timeout", 30.0));
    regRow(f1, idx, QStringLiteral("Default timeout"), m_spnTimeout);
    m_spnRetries = new QSpinBox();
    m_spnRetries->setRange(0, 10);
    m_spnRetries->setValue(core::jInt(m_settings, "max_retries", 0));
    regRow(f1, idx, QStringLiteral("Retries on failure"), m_spnRetries);
    m_txtProxy = new QLineEdit(core::jStr(m_settings, "proxy"));
    m_txtProxy->setPlaceholderText(QStringLiteral("http://127.0.0.1:8080"));
    regRow(f1, idx, QStringLiteral("Proxy"), m_txtProxy);
    m_chkRedirects = regCheck(f1, idx, QStringLiteral("Follow redirects"), "follow_redirects");
    m_chkVerify = regCheck(f1, idx, QStringLiteral("Verify TLS certificates"), "verify_ssl");
    m_chkHttp2 = regCheck(f1, idx, QStringLiteral("Use HTTP/2 when supported"), "http2");
    m_chkCookies = regCheck(f1, idx, QStringLiteral("Keep a cookie jar between requests"), "send_cookies");

    auto* f2 = makeGroup(lay, QStringLiteral("Responses"));
    m_spnBody = new QSpinBox();
    m_spnBody->setRange(1, 2048);
    m_spnBody->setSuffix(QStringLiteral(" MB"));
    m_spnBody->setValue(core::jInt(m_settings, "max_body_mb", 25));
    regRow(f2, idx, QStringLiteral("Maximum response size"), m_spnBody);

    auto* box = new QGroupBox(QStringLiteral("Default headers sent with new requests"));
    auto* bl = new QVBoxLayout(box);
    m_tblHeaders = new KeyValueTable({QStringLiteral("Header"), QStringLiteral("Value")}, box, false, false, m_dark);
    QList<core::KeyValue> dh;
    if (m_settings.contains("default_headers") && m_settings["default_headers"].is_array()) {
        for (const auto& h : m_settings["default_headers"]) dh.append(core::KeyValue::fromJson(h));
    }
    m_tblHeaders->setItems(dh);
    m_tblHeaders->setMinimumHeight(140);
    bl->addWidget(m_tblHeaders);
    lay->addWidget(box);
    m_fields.append({idx, QStringLiteral("default headers"), m_tblHeaders});
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageScripts(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Scripts & Tests"), QStringLiteral("Pure C++/QJSEngine pm.* JavaScript sandbox with watchdog timer."), lay);
    auto* f = makeGroup(lay, QStringLiteral("Execution"));
    m_spnScriptTimeout = new QSpinBox();
    m_spnScriptTimeout->setRange(1, 120);
    m_spnScriptTimeout->setSuffix(QStringLiteral(" s"));
    m_spnScriptTimeout->setValue(core::jInt(m_settings, "script_timeout", 5));
    regRow(f, idx, QStringLiteral("Script timeout"), m_spnScriptTimeout);
    m_chkStopFail = regCheck(f, idx, QStringLiteral("Stop a collection run at the first failed test"), "stop_on_test_failure");
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageRunner(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Web Runner"), QStringLiteral("Embedded Edge WebView2 Chromium browser."), lay);
    auto* f1 = makeGroup(lay, QStringLiteral("Browsing"));
    m_txtSearchEngine = new QLineEdit(core::jStr(m_settings, "web_runner_search"));
    regRow(f1, idx, QStringLiteral("Search prefix"), m_txtSearchEngine);
    m_cmbSide = new QComboBox();
    m_cmbSide->addItems({QStringLiteral("right"), QStringLiteral("bottom")});
    m_cmbSide->setCurrentIndex(qMax(0, m_cmbSide->findText(core::jStr(m_settings, "devtools_side", QStringLiteral("right")))));
    regRow(f1, idx, QStringLiteral("DevTools position"), m_cmbSide);
    m_spnZoom = new QSpinBox();
    m_spnZoom->setRange(25, 500);
    m_spnZoom->setSuffix(QStringLiteral(" %"));
    m_spnZoom->setValue(core::jInt(m_settings, "web_default_zoom", 100));
    regRow(f1, idx, QStringLiteral("Default page zoom"), m_spnZoom);
    m_txtAgent = new QLineEdit(core::jStr(m_settings, "web_user_agent"));
    m_txtAgent->setPlaceholderText(QStringLiteral("Leave empty for WebView2 default"));
    regRow(f1, idx, QStringLiteral("User agent"), m_txtAgent);
    m_chkBookmarks = regCheck(f1, idx, QStringLiteral("Show the bookmarks bar"), "web_show_bookmarks");
    m_chkCerts = regCheck(f1, idx, QStringLiteral("Accept self-signed certificates on localhost"), "ignore_cert_errors");
    m_chkBlockImages = regCheck(f1, idx, QStringLiteral("Block images"), "web_block_images");
    m_chkNoJs = regCheck(f1, idx, QStringLiteral("Disable JavaScript"), "web_disable_js");

    auto* f2 = makeGroup(lay, QStringLiteral("Live Reload"));
    m_chkLiveReload = regCheck(f2, idx, QStringLiteral("Reload page when files in a folder change"), "web_live_reload");
    auto* rowW = new QWidget();
    auto* rl = new QHBoxLayout(rowW);
    rl->setContentsMargins(0, 0, 0, 0);
    m_txtWatch = new QLineEdit(core::jStr(m_settings, "web_live_reload_path"));
    rl->addWidget(m_txtWatch, 1);
    auto* bBrowse = new QPushButton(QStringLiteral("Browse"), rowW);
    connect(bBrowse, &QPushButton::clicked, this, [this]() {
        const QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose watch folder"), m_txtWatch->text());
        if (!d.isEmpty()) { m_txtWatch->setText(d); m_chkLiveReload->setChecked(true); }
    });
    rl->addWidget(bBrowse);
    regRow(f2, idx, QStringLiteral("Watch folder"), rowW);

    auto* box = new QGroupBox(QStringLiteral("Custom headers added to every Web Runner request"));
    auto* bl = new QVBoxLayout(box);
    m_tblWebHeaders = new KeyValueTable({QStringLiteral("Header"), QStringLiteral("Value")}, box, false, false, m_dark);
    QList<core::KeyValue> wh;
    if (m_settings.contains("web_custom_headers") && m_settings["web_custom_headers"].is_array()) {
        for (const auto& h : m_settings["web_custom_headers"]) wh.append(core::KeyValue::fromJson(h));
    }
    m_tblWebHeaders->setItems(wh);
    m_tblWebHeaders->setMinimumHeight(130);
    bl->addWidget(m_tblWebHeaders);
    lay->addWidget(box);
    m_fields.append({idx, QStringLiteral("web custom headers"), m_tblWebHeaders});
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageRendering(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Rendering"), QStringLiteral("WebView2 GPU and resource options."), lay);
    auto* f1 = makeGroup(lay, QStringLiteral("Graphics"));
    m_cmbGpu = new QComboBox();
    m_cmbGpu->addItems({QStringLiteral("Automatic"), QStringLiteral("Force hardware acceleration"), QStringLiteral("Software only")});
    const QString gm = core::jStr(m_settings, "gpu_mode", QStringLiteral("auto"));
    m_cmbGpu->setCurrentIndex(gm == QLatin1String("gpu") ? 1 : (gm == QLatin1String("software") ? 2 : 0));
    regRow(f1, idx, QStringLiteral("Rendering mode"), m_cmbGpu);
    m_chkSmooth = regCheck(f1, idx, QStringLiteral("Smooth scrolling"), "smooth_scrolling");
    auto* f2 = makeGroup(lay, QStringLiteral("Resources"));
    m_spnCache = new QSpinBox();
    m_spnCache->setRange(32, 4096);
    m_spnCache->setSuffix(QStringLiteral(" MB"));
    m_spnCache->setValue(core::jInt(m_settings, "web_cache_mb", 250));
    regRow(f2, idx, QStringLiteral("Disk cache target"), m_spnCache);
    m_chkFreeze = regCheck(f2, idx, QStringLiteral("Suspend background tabs"), "freeze_background_tabs");
    m_chkMuteBg = regCheck(f2, idx, QStringLiteral("Mute background tabs"), "mute_background_tabs");
    m_chkPersistCookies = regCheck(f2, idx, QStringLiteral("Keep Web Runner cookies between sessions"), "persistent_cookies");
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageData(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Privacy & Data"), QStringLiteral("Local data stored in ~/.api_tester/ (shared format with the Python app)."), lay);
    auto* f = makeGroup(lay, QStringLiteral("History"));
    m_spnHistory = new QSpinBox();
    m_spnHistory->setRange(0, 5000);
    m_spnHistory->setValue(core::jInt(m_settings, "max_history", 300));
    regRow(f, idx, QStringLiteral("Request history entries"), m_spnHistory);
    m_spnWebHistory = new QSpinBox();
    m_spnWebHistory->setRange(0, 5000);
    m_spnWebHistory->setValue(core::jInt(m_settings, "max_browser_history", 500));
    regRow(f, idx, QStringLiteral("Browser history entries"), m_spnWebHistory);

    auto* box = new QGroupBox(QStringLiteral("Stored data"));
    auto* bl = new QVBoxLayout(box);
    const QString dataDir = m_storage ? m_storage->dataDir() : core::dataDirPath();
    auto* lbl = new QLabel(dataDir, box);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bl->addWidget(lbl);
    auto* row = new QHBoxLayout();
    auto* bCopy = new QPushButton(QStringLiteral("Copy path"), box);
    connect(bCopy, &QPushButton::clicked, this, [dataDir]() { QGuiApplication::clipboard()->setText(dataDir); });
    row->addWidget(bCopy);
    auto* bOpen = new QPushButton(QStringLiteral("Open folder"), box);
    connect(bOpen, &QPushButton::clicked, this, [dataDir]() { QDesktopServices::openUrl(QUrl::fromLocalFile(dataDir)); });
    row->addWidget(bOpen);
    row->addStretch();
    bl->addLayout(row);
    lay->addWidget(box);
    lay->addStretch(1);
    return page;
}

QWidget* SettingsDialog::pageShortcuts(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Shortcuts"), QStringLiteral("All registered keyboard shortcuts."), lay);
    auto* tbl = new QTableWidget(0, 3, page);
    tbl->setHorizontalHeaderLabels({QStringLiteral("Where"), QStringLiteral("Keys"), QStringLiteral("Action")});
    tbl->verticalHeader()->setVisible(false);
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->setAlternatingRowColors(true);
    const QList<QStringList> rows = {
        {QStringLiteral("App"), QStringLiteral("Ctrl+T"), QStringLiteral("New request tab")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Shift+T"), QStringLiteral("New WebSocket tab")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Enter"), QStringLiteral("Send request")},
        {QStringLiteral("App"), QStringLiteral("Esc"), QStringLiteral("Cancel in-flight request")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+S"), QStringLiteral("Save request to collection")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+W"), QStringLiteral("Close tab")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Shift+P"), QStringLiteral("Command palette")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+F"), QStringLiteral("Search collections")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+B / Ctrl+Shift+B"), QStringLiteral("Format / minify JSON")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+G"), QStringLiteral("Generate code (14 langs)")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Shift+C"), QStringLiteral("Copy as cURL")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Shift+V"), QStringLiteral("Import from cURL")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+R"), QStringLiteral("Run collection")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+E"), QStringLiteral("Environments & variables")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+,"), QStringLiteral("Settings")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Shift+D"), QStringLiteral("Toggle dark theme")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+\\"), QStringLiteral("Toggle sidebar")},
        {QStringLiteral("App"), QStringLiteral("Ctrl+Shift+R"), QStringLiteral("Toggle Web Runner panel")},
        {QStringLiteral("App"), QStringLiteral("F9"), QStringLiteral("Open Web Runner window")},
        {QStringLiteral("Web Runner"), QStringLiteral("F11 / Esc"), QStringLiteral("Toggle / exit presentation fullscreen")},
        {QStringLiteral("Web Runner"), QStringLiteral("F12 / Ctrl+Shift+I"), QStringLiteral("Toggle DevTools")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+Shift+J"), QStringLiteral("Toggle JS console")},
        {QStringLiteral("Web Runner"), QStringLiteral("F5 / Ctrl+F5"), QStringLiteral("Reload / hard reload")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+F"), QStringLiteral("Find in page")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+D"), QStringLiteral("Bookmark page")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+L"), QStringLiteral("Focus address bar")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+Shift+S"), QStringLiteral("Screenshot")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+P"), QStringLiteral("Save as PDF")},
        {QStringLiteral("Web Runner"), QStringLiteral("Ctrl+1..Ctrl+8"), QStringLiteral("Switch tabs")},
    };
    for (const auto& r : rows) {
        const int i = tbl->rowCount();
        tbl->insertRow(i);
        tbl->setItem(i, 0, new QTableWidgetItem(r[0]));
        tbl->setItem(i, 1, new QTableWidgetItem(r[1]));
        tbl->setItem(i, 2, new QTableWidgetItem(r[2]));
    }
    tbl->resizeColumnsToContents();
    tbl->horizontalHeader()->setStretchLastSection(true);
    tbl->setMinimumHeight(440);
    lay->addWidget(tbl);
    m_fields.append({idx, QStringLiteral("keyboard shortcuts"), tbl});
    return page;
}

QWidget* SettingsDialog::pageAdvanced(int idx) {
    QVBoxLayout* lay = nullptr;
    auto* page = makePage(QStringLiteral("Advanced"), QStringLiteral("Extra Chromium/WebView2 arguments for debugging."), lay);
    auto* f = makeGroup(lay, QStringLiteral("Diagnostics"));
    m_chkVerbose = regCheck(f, idx, QStringLiteral("Verbose browser logging"), "verbose_logging");
    auto* box = new QGroupBox(QStringLiteral("Extra WebView2 browser arguments"));
    auto* bl = new QVBoxLayout(box);
    m_txtFlags = new QPlainTextEdit(core::jStr(m_settings, "extra_chromium_flags"));
    m_txtFlags->setFont(theme::monoFont(9));
    m_txtFlags->setMaximumHeight(90);
    bl->addWidget(m_txtFlags);
    lay->addWidget(box);
    m_fields.append({idx, QStringLiteral("chromium webview2 flags"), m_txtFlags});
    lay->addStretch(1);
    return page;
}

core::OrderedJson SettingsDialog::values() const {
    core::OrderedJson d = m_settings;
    auto saveKvArr = [](KeyValueTable* t) {
        core::OrderedJson arr = core::OrderedJson::array();
        for (const auto& i : t->items()) {
            if (!i.key.isEmpty()) arr.push_back({{"key", i.key.toStdString()}, {"value", i.value.toStdString()}, {"enabled", i.enabled}});
        }
        return arr;
    };
    const QString themes[] = {QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("system")};
    const QString gpus[] = {QStringLiteral("auto"), QStringLiteral("gpu"), QStringLiteral("software")};

    d["restore_tabs"] = m_chkRestore->isChecked();
    d["web_restore_tabs"] = m_chkRestoreWeb->isChecked();
    d["web_runner_home"] = m_txtHome->text().trimmed().toStdString();
    d["auto_save"] = m_chkAutosave->isChecked();
    d["backup_on_save"] = m_chkBackupOnSave->isChecked();
    d["confirm_on_quit"] = m_chkConfirmQuit->isChecked();

    d["theme"] = themes[qBound(0, m_cmbTheme->currentIndex(), 2)].toStdString();
    d["accent"] = theme::accentNames().value(m_cmbAccent->currentIndex(), QStringLiteral("blue")).toStdString();
    d["density"] = theme::densityNames().value(m_cmbDensity->currentIndex(), QStringLiteral("normal")).toStdString();
    d["font_size"] = m_spnFont->value();
    d["ui_font"] = m_txtUiFont->text().trimmed().toStdString();
    d["mono_font"] = m_txtMono->text().trimmed().toStdString();
    d["tab_position"] = m_cmbTabPos->currentText().toStdString();
    d["show_toolbar"] = m_chkToolbar->isChecked();
    d["show_statusbar"] = m_chkStatusbar->isChecked();

    d["editor_word_wrap"] = m_chkWrap->isChecked();
    d["editor_line_numbers"] = m_chkLines->isChecked();
    d["editor_auto_pairs"] = m_chkPairs->isChecked();
    d["editor_format_on_load"] = m_chkFormatLoad->isChecked();
    d["editor_tab_width"] = m_spnTab->value();

    d["timeout"] = m_spnTimeout->value();
    d["max_retries"] = m_spnRetries->value();
    d["proxy"] = m_txtProxy->text().trimmed().toStdString();
    d["follow_redirects"] = m_chkRedirects->isChecked();
    d["verify_ssl"] = m_chkVerify->isChecked();
    d["http2"] = m_chkHttp2->isChecked();
    d["send_cookies"] = m_chkCookies->isChecked();
    d["max_body_mb"] = m_spnBody->value();
    d["default_headers"] = saveKvArr(m_tblHeaders);

    d["script_timeout"] = m_spnScriptTimeout->value();
    d["stop_on_test_failure"] = m_chkStopFail->isChecked();

    d["web_runner_search"] = m_txtSearchEngine->text().trimmed().toStdString();
    d["devtools_side"] = m_cmbSide->currentText().toStdString();
    d["web_default_zoom"] = m_spnZoom->value();
    d["web_user_agent"] = m_txtAgent->text().trimmed().toStdString();
    d["web_show_bookmarks"] = m_chkBookmarks->isChecked();
    d["ignore_cert_errors"] = m_chkCerts->isChecked();
    d["web_block_images"] = m_chkBlockImages->isChecked();
    d["web_disable_js"] = m_chkNoJs->isChecked();
    d["web_live_reload"] = m_chkLiveReload->isChecked();
    d["web_live_reload_path"] = m_txtWatch->text().trimmed().toStdString();
    d["web_custom_headers"] = saveKvArr(m_tblWebHeaders);

    d["gpu_mode"] = gpus[qBound(0, m_cmbGpu->currentIndex(), 2)].toStdString();
    d["smooth_scrolling"] = m_chkSmooth->isChecked();
    d["web_cache_mb"] = m_spnCache->value();
    d["freeze_background_tabs"] = m_chkFreeze->isChecked();
    d["mute_background_tabs"] = m_chkMuteBg->isChecked();
    d["persistent_cookies"] = m_chkPersistCookies->isChecked();

    d["max_history"] = m_spnHistory->value();
    d["max_browser_history"] = m_spnWebHistory->value();

    d["verbose_logging"] = m_chkVerbose->isChecked();
    d["extra_chromium_flags"] = m_txtFlags->toPlainText().trimmed().toStdString();
    return d;
}

void SettingsDialog::loadIntoWidgets(const core::OrderedJson& data) {
    m_settings = data;
    core::mergeDefaultSettings(m_settings);
    m_chkRestore->setChecked(core::jBool(m_settings, "restore_tabs", true));
    m_chkRestoreWeb->setChecked(core::jBool(m_settings, "web_restore_tabs", true));
    m_txtHome->setText(core::jStr(m_settings, "web_runner_home"));
    m_chkAutosave->setChecked(core::jBool(m_settings, "auto_save", true));
    m_chkBackupOnSave->setChecked(core::jBool(m_settings, "backup_on_save", true));
    m_chkConfirmQuit->setChecked(core::jBool(m_settings, "confirm_on_quit", true));

    const QString t = core::jStr(m_settings, "theme", QStringLiteral("dark"));
    m_cmbTheme->setCurrentIndex(t == QLatin1String("light") ? 0 : (t == QLatin1String("system") ? 2 : 1));
    m_cmbAccent->setCurrentIndex(qMax(0, theme::accentNames().indexOf(core::jStr(m_settings, "accent", QStringLiteral("blue")))));
    m_cmbDensity->setCurrentIndex(qMax(0, theme::densityNames().indexOf(core::jStr(m_settings, "density", QStringLiteral("normal")))));
    m_spnFont->setValue(core::jInt(m_settings, "font_size", 10));
    m_txtUiFont->setText(core::jStr(m_settings, "ui_font"));
    m_txtMono->setText(core::jStr(m_settings, "mono_font"));
    m_cmbTabPos->setCurrentIndex(qMax(0, m_cmbTabPos->findText(core::jStr(m_settings, "tab_position", QStringLiteral("top")).toLower())));
    m_chkToolbar->setChecked(core::jBool(m_settings, "show_toolbar", true));
    m_chkStatusbar->setChecked(core::jBool(m_settings, "show_statusbar", true));

    m_chkWrap->setChecked(core::jBool(m_settings, "editor_word_wrap", false));
    m_chkLines->setChecked(core::jBool(m_settings, "editor_line_numbers", true));
    m_chkPairs->setChecked(core::jBool(m_settings, "editor_auto_pairs", true));
    m_chkFormatLoad->setChecked(core::jBool(m_settings, "editor_format_on_load", false));
    m_spnTab->setValue(core::jInt(m_settings, "editor_tab_width", 2));

    m_spnTimeout->setValue(core::jDouble(m_settings, "timeout", 30.0));
    m_spnRetries->setValue(core::jInt(m_settings, "max_retries", 0));
    m_txtProxy->setText(core::jStr(m_settings, "proxy"));
    m_chkRedirects->setChecked(core::jBool(m_settings, "follow_redirects", true));
    m_chkVerify->setChecked(core::jBool(m_settings, "verify_ssl", true));
    m_chkHttp2->setChecked(core::jBool(m_settings, "http2", true));
    m_chkCookies->setChecked(core::jBool(m_settings, "send_cookies", true));
    m_spnBody->setValue(core::jInt(m_settings, "max_body_mb", 25));

    QList<core::KeyValue> dh;
    if (m_settings.contains("default_headers") && m_settings["default_headers"].is_array()) {
        for (const auto& h : m_settings["default_headers"]) dh.append(core::KeyValue::fromJson(h));
    }
    m_tblHeaders->setItems(dh);

    m_spnScriptTimeout->setValue(core::jInt(m_settings, "script_timeout", 5));
    m_chkStopFail->setChecked(core::jBool(m_settings, "stop_on_test_failure", false));

    m_txtSearchEngine->setText(core::jStr(m_settings, "web_runner_search"));
    m_cmbSide->setCurrentIndex(qMax(0, m_cmbSide->findText(core::jStr(m_settings, "devtools_side", QStringLiteral("right")))));
    m_spnZoom->setValue(core::jInt(m_settings, "web_default_zoom", 100));
    m_txtAgent->setText(core::jStr(m_settings, "web_user_agent"));
    m_chkBookmarks->setChecked(core::jBool(m_settings, "web_show_bookmarks", true));
    m_chkCerts->setChecked(core::jBool(m_settings, "ignore_cert_errors", true));
    m_chkBlockImages->setChecked(core::jBool(m_settings, "web_block_images", false));
    m_chkNoJs->setChecked(core::jBool(m_settings, "web_disable_js", false));
    m_chkLiveReload->setChecked(core::jBool(m_settings, "web_live_reload", false));
    m_txtWatch->setText(core::jStr(m_settings, "web_live_reload_path"));

    QList<core::KeyValue> wh;
    if (m_settings.contains("web_custom_headers") && m_settings["web_custom_headers"].is_array()) {
        for (const auto& h : m_settings["web_custom_headers"]) wh.append(core::KeyValue::fromJson(h));
    }
    m_tblWebHeaders->setItems(wh);

    const QString gm = core::jStr(m_settings, "gpu_mode", QStringLiteral("auto"));
    m_cmbGpu->setCurrentIndex(gm == QLatin1String("gpu") ? 1 : (gm == QLatin1String("software") ? 2 : 0));
    m_chkSmooth->setChecked(core::jBool(m_settings, "smooth_scrolling", true));
    m_spnCache->setValue(core::jInt(m_settings, "web_cache_mb", 250));
    m_chkFreeze->setChecked(core::jBool(m_settings, "freeze_background_tabs", true));
    m_chkMuteBg->setChecked(core::jBool(m_settings, "mute_background_tabs", false));
    m_chkPersistCookies->setChecked(core::jBool(m_settings, "persistent_cookies", true));
    m_spnHistory->setValue(core::jInt(m_settings, "max_history", 300));
    m_spnWebHistory->setValue(core::jInt(m_settings, "max_browser_history", 500));
    m_chkVerbose->setChecked(core::jBool(m_settings, "verbose_logging", false));
    m_txtFlags->setPlainText(core::jStr(m_settings, "extra_chromium_flags"));
}

void SettingsDialog::onSearch(const QString& text) {
    const QString q = text.trimmed().toLower();
    for (const auto& f : m_fields) f.widget->setStyleSheet(QString());
    if (q.isEmpty()) { m_lblFound->clear(); return; }

    QSet<int> pages;
    int first = -1, count = 0;
    const QString acc = theme::colors(m_dark ? 1 : 0)["accent"];
    for (const auto& f : m_fields) {
        if (f.label.contains(q)) {
            f.widget->setStyleSheet(QStringLiteral("border: 1px solid %1;").arg(acc));
            pages.insert(f.pageIdx);
            if (first < 0) first = f.pageIdx;
            ++count;
        }
    }
    if (count == 0) { m_lblFound->setText(QStringLiteral("No matching setting")); return; }
    m_nav->setCurrentRow(first);
    m_lblFound->setText(QStringLiteral("%1 match(es)").arg(count));
}

void SettingsDialog::resetPage() {
    auto cur = values();
    const auto defs = core::defaultSettings();
    const QMap<int, QStringList> map = {
        {0, {QStringLiteral("restore_tabs"), QStringLiteral("web_restore_tabs"), QStringLiteral("web_runner_home"), QStringLiteral("auto_save"), QStringLiteral("backup_on_save"), QStringLiteral("confirm_on_quit")}},
        {1, {QStringLiteral("theme"), QStringLiteral("accent"), QStringLiteral("density"), QStringLiteral("font_size"), QStringLiteral("ui_font"), QStringLiteral("mono_font"), QStringLiteral("tab_position"), QStringLiteral("show_toolbar"), QStringLiteral("show_statusbar")}},
        {2, {QStringLiteral("editor_word_wrap"), QStringLiteral("editor_line_numbers"), QStringLiteral("editor_auto_pairs"), QStringLiteral("editor_format_on_load"), QStringLiteral("editor_tab_width")}},
        {3, {QStringLiteral("timeout"), QStringLiteral("max_retries"), QStringLiteral("proxy"), QStringLiteral("follow_redirects"), QStringLiteral("verify_ssl"), QStringLiteral("http2"), QStringLiteral("send_cookies"), QStringLiteral("max_body_mb"), QStringLiteral("default_headers")}},
        {4, {QStringLiteral("script_timeout"), QStringLiteral("stop_on_test_failure")}},
        {5, {QStringLiteral("web_runner_search"), QStringLiteral("devtools_side"), QStringLiteral("web_default_zoom"), QStringLiteral("web_user_agent"), QStringLiteral("web_show_bookmarks"), QStringLiteral("ignore_cert_errors"), QStringLiteral("web_block_images"), QStringLiteral("web_disable_js"), QStringLiteral("web_live_reload"), QStringLiteral("web_live_reload_path"), QStringLiteral("web_custom_headers")}},
        {6, {QStringLiteral("gpu_mode"), QStringLiteral("smooth_scrolling"), QStringLiteral("web_cache_mb"), QStringLiteral("freeze_background_tabs"), QStringLiteral("mute_background_tabs"), QStringLiteral("persistent_cookies")}},
        {7, {QStringLiteral("max_history"), QStringLiteral("max_browser_history")}},
        {9, {QStringLiteral("verbose_logging"), QStringLiteral("extra_chromium_flags")}},
    };
    const auto keys = map.value(m_pages->currentIndex());
    for (const auto& k : keys) {
        const std::string sk = k.toStdString();
        if (defs.contains(sk)) cur[sk] = defs[sk];
    }
    loadIntoWidgets(cur);
}

void SettingsDialog::restoreAll() {
    if (dialogs::question(this, QStringLiteral("Restore defaults"), QStringLiteral("Reset every setting to default?")) != QMessageBox::Yes) return;
    loadIntoWidgets(core::defaultSettings());
    emit applied(m_settings);
}

void SettingsDialog::importJson() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import settings"), {}, QStringLiteral("JSON (*.json)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    try {
        loadIntoWidgets(core::OrderedJson::parse(f.readAll().toStdString()));
    } catch (const std::exception& e) {
        dialogs::warning(this, QStringLiteral("Import failed"), QString::fromUtf8(e.what()));
    }
}

void SettingsDialog::exportJson() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export settings"), QStringLiteral("api-tester-settings.json"), QStringLiteral("JSON (*.json)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(values().dump(2).c_str());
}

} // namespace ui
