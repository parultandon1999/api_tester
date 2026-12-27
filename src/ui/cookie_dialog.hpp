#pragma once

#include "core/models.hpp"
#include "core/request_engine.hpp"

#include <QDialog>
#include <QLineEdit>
#include <QTableWidget>

namespace ui {

class CookieManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit CookieManagerDialog(core::RequestEngine* engine, QWidget* parent = nullptr, bool dark = true);

private:
    void reload();
    void applyFilter();
    void addCookie();
    void deleteSelected();
    void clearAll();
    void saveEdits();

    core::RequestEngine* m_engine = nullptr;
    QList<core::CookieItem> m_cookies;
    QLineEdit* m_filter = nullptr;
    QTableWidget* m_table = nullptr;
    bool m_loading = false;
};

} // namespace ui
