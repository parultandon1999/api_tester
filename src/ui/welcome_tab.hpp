#pragma once

#include "core/models.hpp"

#include <QListWidget>
#include <QWidget>

namespace ui {

class WelcomeTab : public QWidget {
    Q_OBJECT
public:
    explicit WelcomeTab(const QList<core::HistoryEntry>& recent, QWidget* parent = nullptr, bool dark = true);
    void setHistory(const QList<core::HistoryEntry>& recent);
    void setDark(bool dark);

signals:
    void newRequestClicked();
    void newWebSocketClicked();
    void importCollectionClicked();
    void importCurlClicked();
    void globalSearchClicked();
    void openWebRunnerClicked();
    void openHistoryEntry(const core::HistoryEntry& entry);

private:
    bool m_dark = true;
    QList<core::HistoryEntry> m_recent;
    QListWidget* m_listRecent = nullptr;
};

} // namespace ui
