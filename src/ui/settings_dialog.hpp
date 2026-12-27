#pragma once

#include "core/models.hpp"
#include "ui/key_value_table.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace ui {

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const core::OrderedJson& settings, QWidget* parent = nullptr,
                   bool dark = true, core::Storage* storage = nullptr);

    void selectPage(const QString& title);
    core::OrderedJson values() const;

signals:
    void applied(const core::OrderedJson& values);

private:
    static QWidget* scrollable(QWidget* w);
    QWidget* makePage(const QString& title, const QString& subtitle, QVBoxLayout*& outLay);
    QVBoxLayout* makeGroup(QVBoxLayout* lay, const QString& title);
    QWidget* regRow(QVBoxLayout* sectionLay, int pageIdx, const QString& label, QWidget* w,
                    const QString& hint = {}, const QString& iconName = {});
    QCheckBox* regCheck(QVBoxLayout* sectionLay, int pageIdx, const QString& text, const char* key,
                        const QString& hint = {}, const QString& iconName = {});

    QWidget* pageGeneral(int idx);
    QWidget* pageAppearance(int idx);
    QWidget* pageEditor(int idx);
    QWidget* pageRequests(int idx);
    QWidget* pageScripts(int idx);
    QWidget* pageRunner(int idx);
    QWidget* pageRendering(int idx);
    QWidget* pageData(int idx);
    QWidget* pageShortcuts(int idx);
    QWidget* pageAdvanced(int idx);

    void loadIntoWidgets(const core::OrderedJson& data);
    void onSearch(const QString& text);
    void resetPage();
    void restoreAll();
    void importJson();
    void exportJson();

    core::OrderedJson m_settings;
    core::Storage* m_storage = nullptr;
    bool m_dark = true;

    struct SearchField { int pageIdx; QString label; QWidget* widget; };
    QList<SearchField> m_fields;

    QLineEdit* m_txtSearch = nullptr;
    QListWidget* m_nav = nullptr;
    QLabel* m_lblFound = nullptr;
    QStackedWidget* m_pages = nullptr;

    // General
    QCheckBox* m_chkRestore = nullptr;
    QCheckBox* m_chkRestoreWeb = nullptr;
    QLineEdit* m_txtHome = nullptr;
    QCheckBox* m_chkAutosave = nullptr;
    QCheckBox* m_chkBackupOnSave = nullptr;
    QCheckBox* m_chkConfirmQuit = nullptr;

    // Appearance
    QComboBox* m_cmbTheme = nullptr;
    QComboBox* m_cmbAccent = nullptr;
    QComboBox* m_cmbDensity = nullptr;
    QSpinBox* m_spnFont = nullptr;
    QLineEdit* m_txtUiFont = nullptr;
    QLineEdit* m_txtMono = nullptr;
    QComboBox* m_cmbTabPos = nullptr;
    QCheckBox* m_chkToolbar = nullptr;
    QCheckBox* m_chkStatusbar = nullptr;

    // Editor
    QCheckBox* m_chkWrap = nullptr;
    QCheckBox* m_chkLines = nullptr;
    QCheckBox* m_chkPairs = nullptr;
    QCheckBox* m_chkFormatLoad = nullptr;
    QSpinBox* m_spnTab = nullptr;

    // Requests
    QDoubleSpinBox* m_spnTimeout = nullptr;
    QSpinBox* m_spnRetries = nullptr;
    QLineEdit* m_txtProxy = nullptr;
    QCheckBox* m_chkRedirects = nullptr;
    QCheckBox* m_chkVerify = nullptr;
    QCheckBox* m_chkHttp2 = nullptr;
    QCheckBox* m_chkCookies = nullptr;
    QSpinBox* m_spnBody = nullptr;
    KeyValueTable* m_tblHeaders = nullptr;

    // Scripts
    QSpinBox* m_spnScriptTimeout = nullptr;
    QCheckBox* m_chkStopFail = nullptr;

    // Web Runner
    QLineEdit* m_txtSearchEngine = nullptr;
    QComboBox* m_cmbSide = nullptr;
    QSpinBox* m_spnZoom = nullptr;
    QLineEdit* m_txtAgent = nullptr;
    QCheckBox* m_chkBookmarks = nullptr;
    QCheckBox* m_chkCerts = nullptr;
    QCheckBox* m_chkBlockImages = nullptr;
    QCheckBox* m_chkNoJs = nullptr;
    QCheckBox* m_chkLiveReload = nullptr;
    QLineEdit* m_txtWatch = nullptr;
    KeyValueTable* m_tblWebHeaders = nullptr;

    // Rendering
    QComboBox* m_cmbGpu = nullptr;
    QCheckBox* m_chkSmooth = nullptr;
    QSpinBox* m_spnCache = nullptr;
    QCheckBox* m_chkFreeze = nullptr;
    QCheckBox* m_chkMuteBg = nullptr;
    QCheckBox* m_chkPersistCookies = nullptr;

    // Data
    QSpinBox* m_spnHistory = nullptr;
    QSpinBox* m_spnWebHistory = nullptr;

    // Advanced
    QCheckBox* m_chkVerbose = nullptr;
    QPlainTextEdit* m_txtFlags = nullptr;
};

} // namespace ui
