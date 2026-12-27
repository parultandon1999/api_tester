#pragma once

#include <QLineEdit>
#include <QMessageBox>
#include <QString>
#include <QStringList>
#include <QWidget>

namespace ui::dialogs {

// Drop-in replacements for QInputDialog / QMessageBox that ALWAYS strip Qt::WindowSystemMenuHint
// BEFORE CreateWindowEx so Windows creates Qt6QWindow (NO icon slot, title text flush left, fixed size).
QString getText(QWidget* parent, const QString& title, const QString& label,
                QLineEdit::EchoMode mode = QLineEdit::Normal,
                const QString& text = {}, bool* ok = nullptr);

QString getItem(QWidget* parent, const QString& title, const QString& label,
                const QStringList& items, int current = 0, bool editable = true,
                bool* ok = nullptr);

QMessageBox::StandardButton information(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons = QMessageBox::Ok,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

QMessageBox::StandardButton warning(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons = QMessageBox::Ok,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

QMessageBox::StandardButton question(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);

void about(QWidget* parent, const QString& title, const QString& text);

} // namespace ui::dialogs
