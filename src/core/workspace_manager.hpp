#pragma once

#include "core/models.hpp"

#include <QFileSystemWatcher>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

namespace core {

struct WorkspaceEntry {
    QString id = newId();
    QString name = QStringLiteral("Default");
    QString path; // Directory on disk (for Git-friendly plain-folder sync)

    OrderedJson toJson() const;
    static WorkspaceEntry fromJson(const OrderedJson& j);
};

// Manages multiple local workspaces + plain-folder Git-ready sync + live QFileSystemWatcher auto-reload.
class WorkspaceManager : public QObject {
    Q_OBJECT
public:
    explicit WorkspaceManager(QObject* parent = nullptr);

    QList<WorkspaceEntry> workspaces() const { return m_workspaces; }
    WorkspaceEntry activeWorkspace() const;
    int activeIndex() const { return m_activeIdx; }

    void setActiveIndex(int idx);
    void addWorkspace(const QString& name, const QString& folderPath);
    bool removeWorkspace(int idx);

    // Plain-folder Git sync: collections/<slug>.json, environments/<slug>.json, globals.json
    bool syncToFolder(const QList<Collection>& collections,
                      const QList<Environment>& environments,
                      const QList<KeyValue>& globals,
                      QString* errorOut = nullptr);

    bool loadFromFolder(QList<Collection>* collectionsOut,
                        QList<Environment>* environmentsOut,
                        QList<KeyValue>* globalsOut,
                        QString* errorOut = nullptr) const;

signals:
    void activeWorkspaceChanged(const core::WorkspaceEntry& ws);
    void externalFilesChanged();

private:
    void loadRegistry();
    void saveRegistry() const;
    void rearmWatcher();
    static QString slug(const QString& name);

    QList<WorkspaceEntry> m_workspaces;
    int m_activeIdx = 0;
    QFileSystemWatcher* m_watcher = nullptr;
    QTimer* m_debounce = nullptr;
    bool m_ignoreNextChange = false;
};

} // namespace core
