#pragma once

#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace ui {

class ShortcutOverlay final : public QDialog {
public:
    explicit ShortcutOverlay(QWidget* parent = nullptr, bool dark = true)
        : QDialog(parent) {
        setWindowTitle(QStringLiteral("Keyboard Shortcuts"));
        configureSubWindow(this, 560, 520);
        theme::applyNativeWindowStyle(this, dark);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(14, 12, 14, 12);
        root->setSpacing(8);

        auto* hdr = new QLabel(QStringLiteral("Press Ctrl+/ anytime to open this cheat sheet."), this);
        hdr->setProperty("tone", QStringLiteral("dim"));
        root->addWidget(hdr);

        const QList<QPair<QString, QString>> items = {
            {QStringLiteral("Ctrl+Enter"),      QStringLiteral("Send current request")},
            {QStringLiteral("Esc"),             QStringLiteral("Cancel in-flight request / close popup")},
            {QStringLiteral("Ctrl+Space"),      QStringLiteral("Trigger {{var}} / pm.* / GraphQL autocomplete")},
            {QStringLiteral("Ctrl+N"),          QStringLiteral("New request tab")},
            {QStringLiteral("Ctrl+W"),          QStringLiteral("Close current tab")},
            {QStringLiteral("Ctrl+1 … Ctrl+9"), QStringLiteral("Jump to tab 1–9")},
            {QStringLiteral("Alt+Left / Right"),QStringLiteral("Navigate visited tab history")},
            {QStringLiteral("Ctrl+S"),          QStringLiteral("Save request to collection")},
            {QStringLiteral("Ctrl+K"),          QStringLiteral("Global search across all collections")},
            {QStringLiteral("Ctrl+P"),          QStringLiteral("Command palette")},
            {QStringLiteral("Ctrl+G"),          QStringLiteral("Generate code snippet")},
            {QStringLiteral("Ctrl+R"),          QStringLiteral("Run collection")},
            {QStringLiteral("Ctrl+E"),          QStringLiteral("Environments & Globals vault")},
            {QStringLiteral("Ctrl+Shift+K"),    QStringLiteral("Cookie Manager")},
            {QStringLiteral("Ctrl+Shift+J"),    QStringLiteral("JWT Builder / Decoder / Verifier")},
            {QStringLiteral("Ctrl+Shift+M"),    QStringLiteral("Local Mock Server")},
            {QStringLiteral("Ctrl+Shift+T"),    QStringLiteral("New WebSocket / Socket.IO tab")},
            {QStringLiteral("Ctrl+Alt+C"),      QStringLiteral("Toggle global Console & Wire Log drawer")},
            {QStringLiteral("F9"),              QStringLiteral("Open Web Runner")},
            {QStringLiteral("Ctrl+,"),          QStringLiteral("Open Settings")},
            {QStringLiteral("Ctrl+/"),          QStringLiteral("Show this shortcut cheat sheet")},
        };

        auto* tbl = new QTableWidget(items.size(), 2, this);
        tbl->setHorizontalHeaderLabels({QStringLiteral("Shortcut"), QStringLiteral("Action")});
        tbl->verticalHeader()->setVisible(false);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->setSelectionMode(QAbstractItemView::NoSelection);
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        for (int i = 0; i < items.size(); ++i) {
            auto* k = new QTableWidgetItem(items[i].first);
            k->setFont(theme::monoFont(9));
            tbl->setItem(i, 0, k);
            tbl->setItem(i, 1, new QTableWidgetItem(items[i].second));
        }
        root->addWidget(tbl, 1);

        auto* foot = new QHBoxLayout();
        foot->addStretch();
        auto* btnClose = new QPushButton(QStringLiteral("Close"), this);
        btnClose->setObjectName(QStringLiteral("primary"));
        connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);
        foot->addWidget(btnClose);
        root->addLayout(foot);
    }
};

} // namespace ui
