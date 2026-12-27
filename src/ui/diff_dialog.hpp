#pragma once

#include <QDialog>
#include <QString>

namespace ui {

class ResponseDiffDialog : public QDialog {
    Q_OBJECT
public:
    ResponseDiffDialog(const QString& leftLabel, const QString& leftText,
                       const QString& rightLabel, const QString& rightText,
                       QWidget* parent = nullptr, bool dark = true);
};

} // namespace ui
