#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"
#include "ui/editor.hpp"
#include "ui/key_value_table.hpp"
#include "ui/response_viewer.hpp"
#include "ui/var_line_edit.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTcpServer>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

namespace ui {

class RequestTab : public QWidget {
    Q_OBJECT
public:
    explicit RequestTab(core::RequestEngine* engine, QWidget* parent = nullptr,
                        bool dark = true, const core::OrderedJson& settings = core::OrderedJson::object());

    void setEnvironment(const QMap<QString, QString>& env);
    void setCollectionVars(const QMap<QString, QString>& vars);
    void setGlobals(const QMap<QString, QString>& globals);
    void setDefaultHeaders(const QList<core::KeyValue>& headers);

    void loadItem(const core::RequestItem& item, const QString& collectionId = {});
    void loadFromRequestData(const core::RequestData& data);
    core::RequestItem toItem(const QString& overrideName = {}) const;
    void bindItem(const QString& itemId, const QString& collectionId, const QString& name);
    void setBreadcrumb(const QString& path);
    void setInheritedContext(const core::InheritedContext& ctx);
    QString boundItemId() const { return m_boundItemId; }
    QString boundCollectionId() const { return m_boundCollectionId; }
    QString itemName() const { return m_itemName; }

    core::RequestData buildRequest(bool resolve = true) const;
    void sendRequest();
    void cancelRequest();
    void formatBody();
    void minifyBody();
    void showCodegen();
    void copyAsCurl();
    void importCurl();

    bool isDirty() const { return m_dirty; }
    void markClean();
    void applySettings(const core::OrderedJson& settings);
    void setLayoutOrientation(Qt::Orientation orientation);
    Qt::Orientation layoutOrientation() const;
    void setDark(bool dark);

    core::OrderedJson sessionState() const { return toItem().toJson(); }

signals:
    void responseReceived(ui::RequestTab* tab, const core::ResponseData& resp);
    void wireLogReady(const core::RequestData& req, const core::ResponseData& resp);
    void snapshotsChanged();
    void titleChanged(ui::RequestTab* tab, const QString& title);
    void dirtyChanged(ui::RequestTab* tab, bool dirty);
    void envVarsUpdated(const QMap<QString, QString>& env);
    void globalsUpdated(const QMap<QString, QString>& globals);
    void saveRequested(ui::RequestTab* tab);
    void saveAsRequested(ui::RequestTab* tab);

private:
    QWidget* buildBodyTab();
    QWidget* buildAuthTab();
    QWidget* buildScriptsTab();
    QWidget* buildSettingsTab();
    QWidget* buildDocsTab();
    void wireDirtyTracking();
    void markDirty();
    void emitTitle();
    void syncUrlToParams();
    void onBodyTypeChanged(const QString& kind);
    void onAuthChanged(const QString& kind);
    void ensureContentType(const QString& value);
    void updateResolvedHint();
    core::VariableResolver resolver() const;
    void setSending(bool sending);
    void fetchOAuthToken();
    void startOAuthPkceFlow(const QString& authUrl, const QString& tokenUrl,
                            const QString& clientId, const QString& clientSecret,
                            const QString& scope, bool ssl, const QString& proxy);
    void cleanupOAuthServer();
    void introspectGraphQlSchema();
    void updateVarPreviews();
    void updateTabBadges();
    void updateSmartHint();
    QList<EditorPane*> allEditors() const;

    core::RequestEngine* m_engine = nullptr;
    bool m_dark = true;
    core::OrderedJson m_settings;
    QMap<QString, QString> m_env;
    QMap<QString, QString> m_colVars;
    QMap<QString, QString> m_globals;

    QString m_boundItemId;
    QString m_boundCollectionId;
    QString m_itemName = QStringLiteral("New Request");
    QString m_binaryPath;
    QString m_pendingId;
    bool m_dirty = false;
    bool m_loading = false;

    QLabel* m_lblBreadcrumb = nullptr;
    QLineEdit* m_txtReqName = nullptr;
    QLabel* m_lblReqTitle = nullptr;
    QPushButton* m_btnSaveReq = nullptr;
    QToolButton* m_btnSaveDrop = nullptr;
    QComboBox* m_cmbMethod = nullptr;
    VarLineEdit* m_txtUrl = nullptr;
    core::RequestData m_lastReq;
    QPushButton* m_btnSend = nullptr;
    QPushButton* m_btnCancel = nullptr;
    QLabel* m_lblResolved = nullptr;
    QProgressBar* m_progress = nullptr;
    QSplitter* m_splitter = nullptr;

    QTabWidget* m_reqTabs = nullptr;
    KeyValueTable* m_tblParams = nullptr;
    KeyValueTable* m_tblHeaders = nullptr;

    // Body
    QComboBox* m_cmbBodyType = nullptr;
    QPushButton* m_btnFormat = nullptr;
    QPushButton* m_btnMinify = nullptr;
    QPushButton* m_btnPickBinary = nullptr;
    QLabel* m_lblBinary = nullptr;
    QWidget* m_gqlWidget = nullptr;
    EditorPane* m_edGqlQuery = nullptr;
    EditorPane* m_edGqlVars = nullptr;
    KeyValueTable* m_tblForm = nullptr;
    EditorPane* m_edBody = nullptr;
    QLabel* m_lblBodyHint = nullptr;

    // Auth
    QFormLayout* m_authForm = nullptr;
    QComboBox* m_cmbAuth = nullptr;
    QWidget* m_rowToken = nullptr;
    QLineEdit* m_txtToken = nullptr;
    QLineEdit* m_txtUser = nullptr;
    QLineEdit* m_txtPass = nullptr;
    QLineEdit* m_txtKeyName = nullptr;
    QLineEdit* m_txtKeyValue = nullptr;
    QComboBox* m_cmbKeyIn = nullptr;
    // AWS SigV4
    QLineEdit* m_txtAwsKey = nullptr;
    QLineEdit* m_txtAwsSecret = nullptr;
    QLineEdit* m_txtAwsRegion = nullptr;
    QLineEdit* m_txtAwsService = nullptr;
    QLineEdit* m_txtAwsToken = nullptr;
    // OAuth 1.0 (RFC 5849)
    QLineEdit* m_txtOauth1ConsumerKey = nullptr;
    QLineEdit* m_txtOauth1ConsumerSecret = nullptr;
    QLineEdit* m_txtOauth1Token = nullptr;
    QLineEdit* m_txtOauth1TokenSecret = nullptr;
    QComboBox* m_cmbOauth1SigMethod = nullptr;
    QComboBox* m_cmbOauth1AddTo = nullptr;
    QLineEdit* m_txtOauth1Realm = nullptr;
    // OAuth 2.0
    QLineEdit* m_txtOauthAuthUrl = nullptr;
    QLineEdit* m_txtOauthUrl = nullptr;
    QLineEdit* m_txtOauthClientId = nullptr;
    QLineEdit* m_txtOauthSecret = nullptr;
    QLineEdit* m_txtOauthScope = nullptr;
    QComboBox* m_cmbOauthGrant = nullptr;
    QPushButton* m_btnFetchOauth = nullptr;
    QCheckBox* m_chkOauthWebView = nullptr;
    QPointer<QDialog> m_oauthDialog;
    QTcpServer* m_oauthServer = nullptr;
    QTimer* m_oauthTimeout = nullptr;
    QLabel* m_lblAuthHint = nullptr;

    // Scripts
    EditorPane* m_edPrereq = nullptr;
    EditorPane* m_edTests = nullptr;

    // Settings
    QSpinBox* m_spinTimeout = nullptr;
    QSpinBox* m_spinRetries = nullptr;
    QCheckBox* m_chkRedirects = nullptr;
    QCheckBox* m_chkSsl = nullptr;
    QCheckBox* m_chkHttp2 = nullptr;
    QCheckBox* m_chkHttp3 = nullptr;
    QCheckBox* m_chkCookies = nullptr;
    QCheckBox* m_chkStreamSse = nullptr;
    QLineEdit* m_txtProxy = nullptr;
    QLineEdit* m_txtClientCert = nullptr;
    QLineEdit* m_txtClientKey = nullptr;
    QLineEdit* m_txtClientPass = nullptr;
    QLineEdit* m_txtCaCert = nullptr;
    core::InheritedContext m_inherited;

    // Docs & Response
    QWidget* m_smartBar = nullptr;
    QLabel* m_lblSmartHint = nullptr;
    QPushButton* m_btnSmartFix = nullptr;
    QString m_smartFixCt;
    EditorPane* m_edDocs = nullptr;
    ResponseViewer* m_respViewer = nullptr;
};

} // namespace ui
