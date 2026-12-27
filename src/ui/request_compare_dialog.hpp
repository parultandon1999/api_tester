#pragma once

#include "core/models.hpp"

#include <QDialog>
#include <QList>

class QComboBox;
class QLabel;
class QTableWidget;

namespace ui {

class RequestCompareDialog : public QDialog {
    Q_OBJECT
public:
    RequestCompareDialog(const QList<core::RequestItem>& requests,
                         QWidget* parent = nullptr,
                         bool dark = true);

private:
    void refreshDiff();
    void openTextDiff();

    bool m_dark = true;
    QList<core::RequestItem> m_requests;
    QComboBox* m_cmbLeft = nullptr;
    QComboBox* m_cmbRight = nullptr;
    QLabel* m_lblSummary = nullptr;
    QTableWidget* m_tbl = nullptr;
};

} // namespace ui
