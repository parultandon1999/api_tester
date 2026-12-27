#pragma once

#include "core/models.hpp"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>

#include <optional>

namespace ui {

struct SearchHit {
    core::RequestItem item;
    QString collectionId;
    QString pathLabel;   // Collection / Folder
    QString matchedIn;   // name | url | header | param | body | docs
    QString snippet;
};

class GlobalSearchDialog : public QDialog {
    Q_OBJECT
public:
    GlobalSearchDialog(const QList<core::Collection>& collections, QWidget* parent = nullptr, bool dark = true);
    std::optional<SearchHit> selectedHit() const { return m_selected; }

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void indexCollections(const QList<core::Collection>& collections);
    void indexContainer(const QString& colId, const QString& path,
                        const QList<core::Folder>& folders, const QList<core::RequestItem>& requests);
    void runSearch(const QString& query);
    void acceptCurrent();

    bool m_dark = true;
    struct Indexed {
        core::RequestItem item;
        QString collectionId;
        QString pathLabel;
    };
    QList<Indexed> m_index;
    QList<SearchHit> m_results;
    std::optional<SearchHit> m_selected;

    QLineEdit* m_txtQuery = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_lblCount = nullptr;
};

} // namespace ui
