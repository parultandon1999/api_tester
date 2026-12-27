#pragma once

#include "core/models.hpp"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTreeWidget>
#include <QWidget>

namespace ui {

class Sidebar : public QWidget {
    Q_OBJECT
public:
    explicit Sidebar(QWidget* parent = nullptr, bool dark = true);

    void setCollections(const QList<core::Collection>& collections);
    const QList<core::Collection>& collections() const { return m_collections; }
    QList<core::Collection>& collectionsMutable() { return m_collections; }
    void refreshTree();

    void setEnvironments(const QList<core::Environment>& envs);
    const QList<core::Environment>& environments() const { return m_environments; }
    QList<core::Environment>& environmentsMutable() { return m_environments; }
    core::Environment* activeEnvironment();
    QMap<QString, QString> activeEnvMap() const;
    void updateEnvironment(const QMap<QString, QString>& values);

    void setHistory(const QList<core::HistoryEntry>& history);
    void prependHistory(const core::HistoryEntry& entry);
    void refreshHistory();

    void setDark(bool dark);
    void focusSearch();
    void showTab(int index);
    void selectEnvironmentIndex(int index);
    QStringList environmentNames() const;
    int activeEnvironmentIndex() const;
    void setMockServerState(bool running, quint16 port);
    void setTrashCount(int count);

    core::Collection* newCollection();

signals:
    void openRequest(const core::RequestItem& item, const QString& collectionId);
    void openCollectionOverview(const QString& collectionId, const QString& folderId);
    void openHistory(const core::HistoryEntry& entry);
    void envChanged(const QString& envName);
    void collectionsChanged();
    void itemTrashed(const core::TrashItem& item);
    void runRequested(const QString& title, const QList<core::RequestItem>& items, const QMap<QString, QString>& colVars);
    void editEnvironments();
    void openMockServerRequested();
    void openTrashRequested();
    void importRequested();
    void exportRequested(const QString& collectionId);
    void exportDocsRequested(const QString& collectionId);
    void clearHistoryRequested();

private:
    QWidget* buildCollectionsPage();
    QWidget* buildHistoryPage();
    void addChildren(QTreeWidgetItem* node, const QList<core::Folder>& folders,
                     const QList<core::RequestItem>& requests, const QString& colId);
    void filterTree(const QString& text);
    bool filterItem(QTreeWidgetItem* item, const QString& needle);
    void updateCount();
    void filterHistory();
    void treeMenu(const QPoint& pos);
    void historyMenu(const QPoint& pos);
    void onEnvIndex(int index);
    void rebuildFromTree();
    void readContainer(QTreeWidgetItem* node, QList<core::Folder>& folders, QList<core::RequestItem>& requests, const QString& colId);
    core::Collection* findCol(const QString& colId);
    QString selectedCollectionId() const;

    bool m_dark = true;
    QList<core::Collection> m_collections;
    QList<core::Environment> m_environments;
    QList<core::HistoryEntry> m_history;

    QComboBox* m_cmbEnv = nullptr;
    QTabWidget* m_tabs = nullptr;
    QLineEdit* m_txtSearch = nullptr;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_lblCount = nullptr;

    QLineEdit* m_txtHistSearch = nullptr;
    QComboBox* m_cmbHistMethod = nullptr;
    QComboBox* m_cmbHistStatus = nullptr;
    QListWidget* m_listHistory = nullptr;
    QLabel* m_lblHistCount = nullptr;

    QWidget* m_accEnvBody = nullptr;
    QListWidget* m_accEnvList = nullptr;
    QPushButton* m_btnAccMock = nullptr;
    QPushButton* m_btnAccTrash = nullptr;
    bool m_mockRunning = false;
    quint16 m_mockPort = 0;
    QList<QPair<QPushButton*, QString>> m_hdrIconBtns;
};

} // namespace ui
