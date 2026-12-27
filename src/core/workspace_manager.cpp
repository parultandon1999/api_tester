#include "core/workspace_manager.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace core {

OrderedJson WorkspaceEntry::toJson() const {
    return OrderedJson{
        {"id", id.toStdString()},
        {"name", name.toStdString()},
        {"path", path.toStdString()},
    };
}

WorkspaceEntry WorkspaceEntry::fromJson(const OrderedJson& j) {
    WorkspaceEntry e;
    if (!j.is_object()) return e;
    e.id = jStr(j, "id", newId());
    e.name = jStr(j, "name", QStringLiteral("Workspace"));
    e.path = jStr(j, "path");
    return e;
}

WorkspaceManager::WorkspaceManager(QObject* parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_debounce(new QTimer(this)) {
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(350);
    connect(m_debounce, &QTimer::timeout, this, [this]() {
        if (m_ignoreNextChange) {
            m_ignoreNextChange = false;
            return;
        }
        rearmWatcher();
        emit externalFilesChanged();
    });
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString&) {
        if (!m_ignoreNextChange) m_debounce->start();
    });
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        if (!m_ignoreNextChange) m_debounce->start();
    });

    loadRegistry();
    rearmWatcher();
}

QString WorkspaceManager::slug(const QString& name) {
    QString s = name.toLower().trimmed();
    static const QRegularExpression re(QStringLiteral("[^a-z0-9_-]+"));
    s.replace(re, QStringLiteral("-"));
    while (s.startsWith(QLatin1Char('-'))) s.remove(0, 1);
    while (s.endsWith(QLatin1Char('-'))) s.chop(1);
    return s.isEmpty() ? QStringLiteral("item") : s;
}

void WorkspaceManager::loadRegistry() {
    m_workspaces.clear();
    const QString regPath = QDir(dataDirPath()).filePath(QStringLiteral("workspaces.json"));
    QFile f(regPath);
    if (f.open(QIODevice::ReadOnly)) {
        try {
            auto root = OrderedJson::parse(f.readAll().toStdString());
            if (root.is_object() && root.contains("workspaces") && root["workspaces"].is_array()) {
                for (const auto& j : root["workspaces"]) m_workspaces.append(WorkspaceEntry::fromJson(j));
            }
            m_activeIdx = qBound(0, jInt(root, "active_index", 0), qMax(0, m_workspaces.size() - 1));
        } catch (...) {}
    }
    if (m_workspaces.isEmpty()) {
        WorkspaceEntry def;
        def.name = QStringLiteral("Default");
        def.path = dataDirPath();
        m_workspaces.append(def);
        m_activeIdx = 0;
        saveRegistry();
    }
}

void WorkspaceManager::saveRegistry() const {
    QDir().mkpath(dataDirPath());
    OrderedJson arr = OrderedJson::array();
    for (const auto& ws : m_workspaces) arr.push_back(ws.toJson());
    OrderedJson root{
        {"active_index", m_activeIdx},
        {"workspaces", arr},
    };
    const QString regPath = QDir(dataDirPath()).filePath(QStringLiteral("workspaces.json"));
    QFile f(regPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(root.dump(2).c_str());
    }
}

WorkspaceEntry WorkspaceManager::activeWorkspace() const {
    if (m_activeIdx >= 0 && m_activeIdx < m_workspaces.size()) return m_workspaces[m_activeIdx];
    WorkspaceEntry def;
    def.path = dataDirPath();
    return def;
}

void WorkspaceManager::setActiveIndex(int idx) {
    if (idx < 0 || idx >= m_workspaces.size() || idx == m_activeIdx) return;
    m_activeIdx = idx;
    saveRegistry();
    rearmWatcher();
    emit activeWorkspaceChanged(m_workspaces[m_activeIdx]);
}

void WorkspaceManager::addWorkspace(const QString& name, const QString& folderPath) {
    QDir().mkpath(folderPath);
    WorkspaceEntry ws;
    ws.name = name.trimmed().isEmpty() ? QFileInfo(folderPath).fileName() : name.trimmed();
    ws.path = QDir::cleanPath(folderPath);
    m_workspaces.append(ws);
    m_activeIdx = m_workspaces.size() - 1;
    saveRegistry();
    rearmWatcher();
    emit activeWorkspaceChanged(ws);
}

bool WorkspaceManager::removeWorkspace(int idx) {
    if (idx <= 0 || idx >= m_workspaces.size()) return false; // Preserve Default workspace
    m_workspaces.removeAt(idx);
    if (m_activeIdx >= m_workspaces.size()) m_activeIdx = m_workspaces.size() - 1;
    saveRegistry();
    rearmWatcher();
    emit activeWorkspaceChanged(m_workspaces[m_activeIdx]);
    return true;
}

void WorkspaceManager::rearmWatcher() {
    if (!m_watcher->files().isEmpty()) m_watcher->removePaths(m_watcher->files());
    if (!m_watcher->directories().isEmpty()) m_watcher->removePaths(m_watcher->directories());
    const QString root = activeWorkspace().path;
    if (root.isEmpty() || !QDir(root).exists()) return;

    m_watcher->addPath(root);
    for (const QString& sub : {QStringLiteral("collections"), QStringLiteral("environments")}) {
        const QString p = QDir(root).filePath(sub);
        if (QDir(p).exists()) {
            m_watcher->addPath(p);
            for (const QFileInfo& fi : QDir(p).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
                m_watcher->addPath(fi.absoluteFilePath());
            }
        }
    }
    const QString globs = QDir(root).filePath(QStringLiteral("globals.json"));
    if (QFile::exists(globs)) m_watcher->addPath(globs);
}

bool WorkspaceManager::syncToFolder(const QList<Collection>& collections,
                                    const QList<Environment>& environments,
                                    const QList<KeyValue>& globals,
                                    QString* errorOut) {
    const QString root = activeWorkspace().path;
    if (root.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Workspace folder path is empty.");
        return false;
    }
    m_ignoreNextChange = true;
    QDir().mkpath(QDir(root).filePath(QStringLiteral("collections")));
    QDir().mkpath(QDir(root).filePath(QStringLiteral("environments")));

    // Write each collection as its own Git-friendly JSON file
    QSet<QString> colFiles;
    for (const auto& c : collections) {
        const QString fn = slug(c.name) + QStringLiteral(".json");
        colFiles.insert(fn);
        QFile f(QDir(root).filePath(QStringLiteral("collections/") + fn));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (errorOut) *errorOut = f.errorString();
            m_ignoreNextChange = false;
            return false;
        }
        f.write(c.toJson().dump(2).c_str());
    }
    // Write each environment as its own Git-friendly JSON file
    for (const auto& e : environments) {
        const QString fn = slug(e.name) + QStringLiteral(".json");
        QFile f(QDir(root).filePath(QStringLiteral("environments/") + fn));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(e.toJson().dump(2).c_str());
        }
    }
    // Write globals.json
    {
        OrderedJson arr = OrderedJson::array();
        for (const auto& g : globals) arr.push_back(g.toJson());
        QFile f(QDir(root).filePath(QStringLiteral("globals.json")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(arr.dump(2).c_str());
    }

    rearmWatcher();
    QTimer::singleShot(600, this, [this]() { m_ignoreNextChange = false; });
    return true;
}

bool WorkspaceManager::loadFromFolder(QList<Collection>* collectionsOut,
                                      QList<Environment>* environmentsOut,
                                      QList<KeyValue>* globalsOut,
                                      QString* errorOut) const {
    const QString root = activeWorkspace().path;
    if (root.isEmpty() || !QDir(root).exists()) {
        if (errorOut) *errorOut = QStringLiteral("Workspace folder does not exist.");
        return false;
    }

    if (collectionsOut) {
        collectionsOut->clear();
        const QDir cDir(QDir(root).filePath(QStringLiteral("collections")));
        if (cDir.exists()) {
            for (const QFileInfo& fi : cDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
                QFile f(fi.absoluteFilePath());
                if (f.open(QIODevice::ReadOnly)) {
                    try {
                        auto j = OrderedJson::parse(f.readAll().toStdString());
                        if (j.is_object()) collectionsOut->append(Collection::fromJson(j));
                    } catch (...) {}
                }
            }
        }
    }

    if (environmentsOut) {
        environmentsOut->clear();
        const QDir eDir(QDir(root).filePath(QStringLiteral("environments")));
        if (eDir.exists()) {
            for (const QFileInfo& fi : eDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
                QFile f(fi.absoluteFilePath());
                if (f.open(QIODevice::ReadOnly)) {
                    try {
                        auto j = OrderedJson::parse(f.readAll().toStdString());
                        if (j.is_object()) environmentsOut->append(Environment::fromJson(j));
                    } catch (...) {}
                }
            }
        }
    }

    if (globalsOut) {
        globalsOut->clear();
        QFile f(QDir(root).filePath(QStringLiteral("globals.json")));
        if (f.open(QIODevice::ReadOnly)) {
            try {
                auto arr = OrderedJson::parse(f.readAll().toStdString());
                if (arr.is_array()) {
                    for (const auto& j : arr) globalsOut->append(KeyValue::fromJson(j));
                }
            } catch (...) {}
        }
    }
    return true;
}

} // namespace core
