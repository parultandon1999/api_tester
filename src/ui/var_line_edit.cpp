#include "ui/var_line_edit.hpp"
#include "ui/theme.hpp"
#include "ui/dialogs.hpp"

#include <QAbstractItemView>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QStringListModel>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QToolTip>

namespace ui {

VarLineEdit::VarLineEdit(QWidget* parent)
    : QLineEdit(parent) {
    setMouseTracking(true);
    m_compModel = new QStringListModel(this);
    m_completer = new QCompleter(m_compModel, this);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setFilterMode(Qt::MatchContains);
    connect(m_completer, QOverload<const QString&>::of(&QCompleter::activated),
            this, &VarLineEdit::insertVarCompletion);
    connect(this, &QLineEdit::textChanged, this, [this]() { update(); });
}

void VarLineEdit::setVariableNames(const QStringList& names) {
    m_varNames = names;
    m_varNames.removeDuplicates();
    m_varNames.sort(Qt::CaseInsensitive);
    if (m_compModel) m_compModel->setStringList(m_varNames);
}

void VarLineEdit::triggerVarCompletion(bool force) {
    if (!m_completer || m_varNames.isEmpty()) return;
    const int cur = cursorPosition();
    const QString left = text().left(cur);
    const int open = left.lastIndexOf(QStringLiteral("{{"));
    if (open < 0 || left.indexOf(QStringLiteral("}}"), open) >= 0) {
        if (!force) {
            if (m_completer->popup()) m_completer->popup()->hide();
            return;
        }
    }
    const QString prefix = (open >= 0 && left.indexOf(QStringLiteral("}}"), open) < 0)
        ? left.mid(open + 2).trimmed()
        : QString();
    m_completer->setCompletionPrefix(prefix);
    if (m_completer->completionCount() == 0) {
        if (m_completer->popup()) m_completer->popup()->hide();
        return;
    }
    QRect cr = cursorRect();
    cr.setWidth(qMax(220, m_completer->popup()->sizeHintForColumn(0) + 32));
    m_completer->complete(cr);
}

void VarLineEdit::insertVarCompletion(const QString& completion) {
    const int cur = cursorPosition();
    const QString full = text();
    const QString left = full.left(cur);
    const QString right = full.mid(cur);
    const int open = left.lastIndexOf(QStringLiteral("{{"));
    QString newLeft, newRight = right;
    if (open >= 0 && left.indexOf(QStringLiteral("}}"), open) < 0) {
        newLeft = left.left(open) + QStringLiteral("{{") + completion + QStringLiteral("}}");
        if (newRight.startsWith(QStringLiteral("}}"))) newRight.remove(0, 2);
    } else {
        newLeft = left + QStringLiteral("{{") + completion + QStringLiteral("}}");
    }
    setText(newLeft + newRight);
    setCursorPosition(newLeft.size());
}

void VarLineEdit::keyPressEvent(QKeyEvent* event) {
    if (m_completer && m_completer->popup() && m_completer->popup()->isVisible()) {
        switch (event->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Escape:
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            event->ignore();
            return;
        default:
            break;
        }
    }
    if ((event->modifiers() & Qt::ControlModifier) && event->key() == Qt::Key_Space) {
        triggerVarCompletion(true);
        return;
    }
    QLineEdit::keyPressEvent(event);
    triggerVarCompletion(false);
}

void VarLineEdit::setDark(bool dark) {
    m_dark = dark;
    update();
}

void VarLineEdit::setLookupFn(std::function<std::optional<QString>(const QString&)> lookup) {
    m_lookup = std::move(lookup);
    update();
}

QList<VarLineEdit::VarHit> VarLineEdit::findVars() const {
    QList<VarHit> out;
    const QString t = text();
    if (!t.contains(QStringLiteral("{{"))) return out;
    static const QRegularExpression re(QStringLiteral(R"(\{\{\s*([^{}\s]+)\s*\}\})"));
    auto it = re.globalMatch(t);
    while (it.hasNext()) {
        const auto m = it.next();
        VarHit h;
        h.name = m.captured(1);
        h.start = static_cast<int>(m.capturedStart());
        h.length = static_cast<int>(m.capturedLength());
        if (m_lookup) h.value = m_lookup(h.name);
        out.append(h);
    }
    return out;
}

void VarLineEdit::paintEvent(QPaintEvent* event) {
    QLineEdit::paintEvent(event);
    const auto vars = findVars();
    if (vars.isEmpty()) return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    QStyleOptionFrame opt;
    initStyleOption(&opt);
    const QRect contents = style()->subElementRect(QStyle::SE_LineEditContents, &opt, this);
    const QFontMetrics fm = fontMetrics();
    const QString t = text();

    // Compute approximate horizontal text origin using cursorRect when possible
    const int savedCursor = cursorPosition();
    Q_UNUSED(savedCursor);
    const int leftBase = contents.left() + textMargins().left() + 2;
    p.setClipRect(contents);

    const auto c = theme::colors(m_dark ? 1 : 0);
    const QColor okCol(c["ok"]);
    const QColor errCol(c["error"]);

    // Account for scroll offset using current cursorPosition()
    const int curX = cursorRect().center().x();
    const int logicalCurX = fm.horizontalAdvance(t.left(cursorPosition()));
    const int scrollShift = curX - logicalCurX - leftBase;

    for (const auto& v : vars) {
        const int x1 = leftBase + scrollShift + fm.horizontalAdvance(t.left(v.start));
        const int w = fm.horizontalAdvance(t.mid(v.start, v.length));
        const QRect chip(x1 - 1, contents.top() + 3, w + 2, contents.height() - 6);
        if (!chip.intersects(contents)) continue;

        const QColor base = v.value.has_value() ? okCol : errCol;
        QColor fill = base;
        fill.setAlpha(m_dark ? 42 : 28);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(chip, 3, 3);

        QColor line = base;
        line.setAlpha(m_dark ? 185 : 170);
        p.setPen(QPen(line, 1.5));
        p.drawLine(chip.left() + 1, chip.bottom(), chip.right() - 1, chip.bottom());
    }
}

int VarLineEdit::hitTestVar(const QPoint& pos) const {
    const auto vars = findVars();
    if (vars.isEmpty()) return -1;
    QStyleOptionFrame opt;
    initStyleOption(&opt);
    const QRect contents = style()->subElementRect(QStyle::SE_LineEditContents, &opt, this);
    const QFontMetrics fm = fontMetrics();
    const QString t = text();
    const int leftBase = contents.left() + textMargins().left() + 2;
    const int curX = cursorRect().center().x();
    const int scrollShift = curX - fm.horizontalAdvance(t.left(cursorPosition())) - leftBase;

    for (int i = 0; i < vars.size(); ++i) {
        const auto& v = vars[i];
        const int x1 = leftBase + scrollShift + fm.horizontalAdvance(t.left(v.start));
        const int w = fm.horizontalAdvance(t.mid(v.start, v.length));
        const QRect chip(x1 - 1, contents.top(), w + 2, contents.height());
        if (chip.contains(pos)) return i;
    }
    return -1;
}

void VarLineEdit::mouseMoveEvent(QMouseEvent* event) {
    QLineEdit::mouseMoveEvent(event);
    const auto vars = findVars();
    const int idx = hitTestVar(event->pos());
    if (idx >= 0) {
        const auto& v = vars[idx];
        const QString tip = v.value.has_value()
            ? QStringLiteral("{{%1}}  =  %2\n(Ctrl+Click to edit)").arg(v.name, v.value->left(200))
            : QStringLiteral("{{%1}} is undefined\n(Ctrl+Click to set value)").arg(v.name);
        QToolTip::showText(event->globalPosition().toPoint(), tip, this);
    }
}

void VarLineEdit::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier)) {
        const auto vars = findVars();
        const int idx = hitTestVar(event->pos());
        if (idx >= 0) {
            editVariablePopup(vars[idx], event->globalPosition().toPoint());
            return;
        }
    }
    QLineEdit::mousePressEvent(event);
}

void VarLineEdit::contextMenuEvent(QContextMenuEvent* event) {
    const auto vars = findVars();
    const int idx = hitTestVar(event->pos());
    if (idx >= 0) {
        QMenu* menu = createStandardContextMenu();
        menu->addSeparator();
        const auto hit = vars[idx];
        menu->addAction(hit.value.has_value()
            ? QStringLiteral("Edit variable {{%1}}…").arg(hit.name)
            : QStringLiteral("Set value for {{%1}}…").arg(hit.name),
            [this, hit, gp = event->globalPos()]() { editVariablePopup(hit, gp); });
        menu->exec(event->globalPos());
        delete menu;
        return;
    }
    QLineEdit::contextMenuEvent(event);
}

void VarLineEdit::editVariablePopup(const VarHit& hit, const QPoint& globalPos) {
    Q_UNUSED(globalPos);
    bool ok = false;
    const QString cur = hit.value.value_or(QString());
    const QString nv = dialogs::getText(this, QStringLiteral("Edit Variable"),
        QStringLiteral("Value for {{%1}} (saved to active environment):").arg(hit.name),
        QLineEdit::Normal, cur, &ok);
    if (ok) {
        emit variableEdited(hit.name, nv);
        update();
    }
}

} // namespace ui
