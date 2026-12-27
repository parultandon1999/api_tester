#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QString>

#include <functional>

namespace ui {

struct PaletteCommand {
    QString title;
    QString shortcut;
    std::function<void()> callback;
};

int subsequenceScore(const QString& query, const QString& text);

class CommandPalette : public QDialog {
    Q_OBJECT
public:
    CommandPalette(const QList<PaletteCommand>& commands, QWidget* parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void filter(const QString& query);
    void runCurrent();

    QList<PaletteCommand> m_commands;
    QLineEdit* m_txt = nullptr;
    QListWidget* m_list = nullptr;
};

} // namespace ui
