#pragma once

#include <QLineEdit>
#include <QMap>
#include <QString>

#include <functional>
#include <optional>

class QCompleter;
class QStringListModel;

namespace ui {

// QLineEdit subclass that paints subtle color-coded {{variable}} underlines/tints
// (green = resolved, red = undefined), provides inline {{var}} autocomplete,
// and lets the user hover for value or Ctrl+Click / right-click to edit.
class VarLineEdit : public QLineEdit {
    Q_OBJECT
public:
    explicit VarLineEdit(QWidget* parent = nullptr);

    void setDark(bool dark);
    void setLookupFn(std::function<std::optional<QString>(const QString&)> lookup);
    void setVariableNames(const QStringList& names);

signals:
    void variableEdited(const QString& varName, const QString& newValue);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct VarHit {
        QString name;
        int start = 0;
        int length = 0;
        std::optional<QString> value;
    };
    QList<VarHit> findVars() const;
    int hitTestVar(const QPoint& pos) const;
    void editVariablePopup(const VarHit& hit, const QPoint& globalPos);
    void triggerVarCompletion(bool force = false);
    void insertVarCompletion(const QString& completion);

    bool m_dark = true;
    std::function<std::optional<QString>(const QString&)> m_lookup;
    QStringList m_varNames;
    QCompleter* m_completer = nullptr;
    QStringListModel* m_compModel = nullptr;
};

} // namespace ui
