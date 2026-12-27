#include "ui/dialogs.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QInputDialog>

namespace ui::dialogs {

namespace {

constexpr Qt::WindowFlags kNoIconDialogFlags =
    Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint
    | Qt::WindowCloseButtonHint | Qt::MSWindowsFixedSizeDialogHint;

void prepare(QDialog& dlg) {
    dlg.setWindowFlags(kNoIconDialogFlags);
    dlg.setWindowIcon(QIcon());
    theme::applyNativeWindowStyle(&dlg, theme::isDark(), false);
}

QMessageBox::StandardButton execBox(QMessageBox::Icon icon, QWidget* parent,
                                    const QString& title, const QString& text,
                                    QMessageBox::StandardButtons buttons,
                                    QMessageBox::StandardButton defaultButton) {
    QMessageBox box(icon, title, text, buttons, parent, kNoIconDialogFlags);
    box.setWindowIcon(QIcon());
    if (defaultButton != QMessageBox::NoButton) box.setDefaultButton(defaultButton);
    theme::applyNativeWindowStyle(&box, theme::isDark(), false);
    const int ret = box.exec();
    return static_cast<QMessageBox::StandardButton>(ret);
}

} // namespace

QString getText(QWidget* parent, const QString& title, const QString& label,
                QLineEdit::EchoMode mode, const QString& text, bool* ok) {
    QInputDialog dlg(parent, kNoIconDialogFlags);
    dlg.setWindowTitle(title);
    dlg.setLabelText(label);
    dlg.setTextEchoMode(mode);
    dlg.setTextValue(text);
    dlg.setWindowIcon(QIcon());
    prepare(dlg);
    const bool accepted = (dlg.exec() == QDialog::Accepted);
    if (ok) *ok = accepted;
    return accepted ? dlg.textValue() : QString();
}

QString getItem(QWidget* parent, const QString& title, const QString& label,
                const QStringList& items, int current, bool editable, bool* ok) {
    QInputDialog dlg(parent, kNoIconDialogFlags);
    dlg.setWindowTitle(title);
    dlg.setLabelText(label);
    dlg.setComboBoxItems(items);
    if (current >= 0 && current < items.size()) dlg.setTextValue(items[current]);
    dlg.setComboBoxEditable(editable);
    dlg.setWindowIcon(QIcon());
    prepare(dlg);
    const bool accepted = (dlg.exec() == QDialog::Accepted);
    if (ok) *ok = accepted;
    return accepted ? dlg.textValue() : QString();
}

QMessageBox::StandardButton information(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons, QMessageBox::StandardButton defaultButton) {
    return execBox(QMessageBox::Information, parent, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton warning(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons, QMessageBox::StandardButton defaultButton) {
    return execBox(QMessageBox::Warning, parent, title, text, buttons, defaultButton);
}

QMessageBox::StandardButton question(
    QWidget* parent, const QString& title, const QString& text,
    QMessageBox::StandardButtons buttons, QMessageBox::StandardButton defaultButton) {
    return execBox(QMessageBox::Question, parent, title, text, buttons, defaultButton);
}

void about(QWidget* parent, const QString& title, const QString& text) {
    execBox(QMessageBox::NoIcon, parent, title, text, QMessageBox::Ok, QMessageBox::Ok);
}

} // namespace ui::dialogs
