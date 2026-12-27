#pragma once

#include "core/request_engine.hpp"
#include "ui/editor.hpp"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>

#include <optional>

namespace ui {

class CodeGenDialog : public QDialog {
    Q_OBJECT
public:
    CodeGenDialog(const core::RequestData& req, QWidget* parent = nullptr, bool dark = true);

private:
    void render(const QString& language);
    void copyCurrent();
    void copyAll();
    void saveAs();

    core::RequestData m_req;
    QComboBox* m_cmbLang = nullptr;
    CodeEditor* m_editor = nullptr;
    QLabel* m_lblStatus = nullptr;
};

class CurlImportDialog : public QDialog {
    Q_OBJECT
public:
    CurlImportDialog(QWidget* parent = nullptr, bool dark = true);
    std::optional<core::RequestData> result() const { return m_result; }

private:
    void pasteClipboard();
    void updatePreview();
    void onAccept();

    std::optional<core::RequestData> m_result;
    CodeEditor* m_editor = nullptr;
    QLabel* m_lblPreview = nullptr;
    QPushButton* m_okBtn = nullptr;
};

} // namespace ui
