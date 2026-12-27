#include "core/mock_server.hpp"
#include "ui/jwt_dialog.hpp"
#include "ui/response_viewer.hpp"
#include "core/json_schema.hpp"
#include "ui/diff_dialog.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"
#include "ui/toast.hpp"
#include "ui/dialogs.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QRegularExpression>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>
#include <QXmlStreamReader>

#include <algorithm>

namespace ui {

namespace {

QString guessLanguage(const QString& ct, const QString& body) {
    const QString l = ct.toLower();
    if (l.contains(QLatin1String("json"))) return QStringLiteral("json");
    if (l.contains(QLatin1String("xml")) || l.contains(QLatin1String("html"))) return QStringLiteral("xml");
    const QString s = body.trimmed();
    if (s.startsWith(QLatin1Char('{')) || s.startsWith(QLatin1Char('['))) return QStringLiteral("json");
    if (s.startsWith(QLatin1Char('<'))) return QStringLiteral("xml");
    return {};
}

QString prettyXml(const QString& text) {
    QString out;
    QXmlStreamReader reader(text);
    int indent = 0;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            out += QString(indent * 2, QLatin1Char(' ')) + QLatin1Char('<') + reader.name().toString();
            for (const auto& a : reader.attributes()) {
                out += QLatin1Char(' ') + a.name().toString() + QStringLiteral("=\"") + a.value().toString() + QLatin1Char('"');
            }
            out += QStringLiteral(">\n");
            ++indent;
        } else if (reader.isEndElement()) {
            indent = qMax(0, indent - 1);
            out += QString(indent * 2, QLatin1Char(' ')) + QStringLiteral("</") + reader.name().toString() + QStringLiteral(">\n");
        } else if (reader.isCharacters() && !reader.isWhitespace()) {
            out += QString(indent * 2, QLatin1Char(' ')) + reader.text().toString().trimmed() + QLatin1Char('\n');
        }
    }
    return reader.hasError() || out.isEmpty() ? text : out.trimmed();
}

// JSONPath evaluator supporting $.a.b[0].c, [*], and .*
QList<const core::OrderedJson*> resolveJsonPathAll(const core::OrderedJson& root, const QString& expr) {
    QString p = expr.trimmed();
    if (p.startsWith(QLatin1Char('$'))) p.remove(0, 1);
    if (p.startsWith(QLatin1Char('.'))) p.remove(0, 1);
    QList<const core::OrderedJson*> current = {&root};
    if (p.isEmpty()) return current;

    int i = 0;
    while (i < p.size() && !current.isEmpty()) {
        if (p[i] == QLatin1Char('.')) { ++i; continue; }
        QList<const core::OrderedJson*> next;
        if (p[i] == QLatin1Char('[')) {
            const int end = p.indexOf(QLatin1Char(']'), i + 1);
            if (end < 0) return {};
            QString inner = p.mid(i + 1, end - i - 1).trimmed();
            inner.remove(QLatin1Char('"')).remove(QLatin1Char('\''));
            if (inner == QLatin1String("*")) {
                for (const auto* cur : current) {
                    if (cur->is_array()) {
                        for (size_t k = 0; k < cur->size(); ++k) next.append(&(*cur)[k]);
                    } else if (cur->is_object()) {
                        for (auto it = cur->begin(); it != cur->end(); ++it) next.append(&it.value());
                    }
                }
            } else {
                bool ok = false;
                const int idx = inner.toInt(&ok);
                for (const auto* cur : current) {
                    if (ok && cur->is_array() && idx >= 0 && idx < static_cast<int>(cur->size())) {
                        next.append(&(*cur)[static_cast<size_t>(idx)]);
                    } else if (cur->is_object() && cur->contains(inner.toStdString())) {
                        next.append(&(*cur)[inner.toStdString()]);
                    }
                }
            }
            i = end + 1;
        } else {
            int j = i;
            while (j < p.size() && p[j] != QLatin1Char('.') && p[j] != QLatin1Char('[')) ++j;
            const QString seg = p.mid(i, j - i);
            if (seg == QLatin1String("*")) {
                for (const auto* cur : current) {
                    if (cur->is_object()) {
                        for (auto it = cur->begin(); it != cur->end(); ++it) next.append(&it.value());
                    } else if (cur->is_array()) {
                        for (size_t k = 0; k < cur->size(); ++k) next.append(&(*cur)[k]);
                    }
                }
            } else {
                const std::string key = seg.toStdString();
                for (const auto* cur : current) {
                    if (cur->is_object() && cur->contains(key)) next.append(&(*cur)[key]);
                }
            }
            i = j;
        }
        current = next;
    }
    return current;
}

} // namespace

// ---------------------------------------------------------------------------
// JsonTree
// ---------------------------------------------------------------------------
JsonTree::JsonTree(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(3);

    auto* row = new QHBoxLayout();
    row->setContentsMargins(4, 4, 4, 0);
    m_txtFilter = new QLineEdit(this);
    m_txtFilter->setPlaceholderText(QStringLiteral("Filter keys and values…"));
    m_txtFilter->setClearButtonEnabled(true);
    connect(m_txtFilter, &QLineEdit::textChanged, this, &JsonTree::applyFilter);
    row->addWidget(m_txtFilter, 2);

    m_txtPath = new QLineEdit(this);
    m_txtPath->setPlaceholderText(QStringLiteral("JSONPath: $.data.items[*].id"));
    m_txtPath->setClearButtonEnabled(true);
    connect(m_txtPath, &QLineEdit::returnPressed, this, &JsonTree::evaluateJsonPath);
    row->addWidget(m_txtPath, 2);

    auto* btnEval = new QPushButton(QStringLiteral("Query"), this);
    connect(btnEval, &QPushButton::clicked, this, &JsonTree::evaluateJsonPath);
    row->addWidget(btnEval);

    auto* bExp = new QPushButton(QStringLiteral("Expand"), this);
    connect(bExp, &QPushButton::clicked, this, [this]() { m_tree->expandAll(); });
    row->addWidget(bExp);
    auto* bCol = new QPushButton(QStringLiteral("Collapse"), this);
    connect(bCol, &QPushButton::clicked, this, [this]() { m_tree->collapseAll(); });
    row->addWidget(bCol);
    lay->addLayout(row);

    m_lblPathResult = new QLabel(this);
    m_lblPathResult->setContentsMargins(6, 0, 6, 0);
    m_lblPathResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_lblPathResult->setVisible(false);
    lay->addWidget(m_lblPathResult);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderLabels({QStringLiteral("Key"), QStringLiteral("Value"), QStringLiteral("Type")});
    m_tree->setAlternatingRowColors(true);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_tree->header()->resizeSection(0, 230);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &JsonTree::showContextMenu);
    m_tree->setFont(theme::monoFont(9));
    lay->addWidget(m_tree, 1);
}

void JsonTree::setDark(bool dark) {
    m_dark = dark;
    if (m_hasData) load(m_data);
}

void JsonTree::clear() {
    m_hasData = false;
    m_data = nullptr;
    m_tree->clear();
    m_lblPathResult->setVisible(false);
}

void JsonTree::load(const core::OrderedJson& data) {
    m_data = data;
    m_hasData = true;
    m_tree->clear();
    addNode(m_tree->invisibleRootItem(), QStringLiteral("root"), data, QStringLiteral("$"));
    for (int i = 0; i < qMin(3, m_tree->topLevelItemCount()); ++i) {
        m_tree->topLevelItem(i)->setExpanded(true);
    }
    if (!m_txtPath->text().trimmed().isEmpty()) evaluateJsonPath();
}

void JsonTree::addNode(QTreeWidgetItem* parent, const QString& key, const core::OrderedJson& value, const QString& path) {
    const auto c = theme::colors(m_dark ? 1 : 0);
    if (value.is_object()) {
        auto* node = new QTreeWidgetItem(parent, {key, QStringLiteral("{%1}").arg(value.size()), QStringLiteral("object")});
        node->setForeground(1, QColor(c["text_dim"]));
        node->setData(0, Qt::UserRole, path);
        for (auto it = value.begin(); it != value.end(); ++it) {
            const QString k = QString::fromStdString(it.key());
            addNode(node, k, it.value(), path + QLatin1Char('.') + k);
        }
    } else if (value.is_array()) {
        auto* node = new QTreeWidgetItem(parent, {key, QStringLiteral("[%1]").arg(value.size()), QStringLiteral("array")});
        node->setForeground(1, QColor(c["text_dim"]));
        node->setData(0, Qt::UserRole, path);
        for (size_t i = 0; i < value.size(); ++i) {
            addNode(node, QStringLiteral("[%1]").arg(i), value[i], path + QStringLiteral("[%1]").arg(i));
        }
    } else {
        QString txt, kind, col;
        if (value.is_null()) { txt = QStringLiteral("null"); kind = QStringLiteral("null"); col = c["syn_kw"]; }
        else if (value.is_boolean()) { txt = value.get<bool>() ? QStringLiteral("true") : QStringLiteral("false"); kind = QStringLiteral("bool"); col = c["syn_kw"]; }
        else if (value.is_number()) { txt = QString::fromStdString(value.dump()); kind = QStringLiteral("number"); col = c["syn_num"]; }
        else { txt = QString::fromStdString(value.get<std::string>()); kind = QStringLiteral("string"); col = c["syn_str"]; }
        auto* node = new QTreeWidgetItem(parent, {key, txt, kind});
        node->setForeground(1, QColor(col));
        node->setData(0, Qt::UserRole, path);
        node->setToolTip(1, txt.left(2000));
    }
}

void JsonTree::applyFilter(const QString& text) {
    const QString needle = text.trimmed().toLower();
    std::function<bool(QTreeWidgetItem*)> visit = [&](QTreeWidgetItem* item) -> bool {
        bool match = needle.isEmpty() || item->text(0).toLower().contains(needle) || item->text(1).toLower().contains(needle);
        bool childMatch = false;
        for (int i = 0; i < item->childCount(); ++i) {
            if (visit(item->child(i))) childMatch = true;
        }
        const bool vis = match || childMatch;
        item->setHidden(!vis);
        if (childMatch && !needle.isEmpty()) item->setExpanded(true);
        return vis;
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) visit(m_tree->topLevelItem(i));
}

void JsonTree::evaluateJsonPath() {
    const QString expr = m_txtPath->text().trimmed();
    if (expr.isEmpty() || !m_hasData) { m_lblPathResult->setVisible(false); return; }
    const auto c = theme::colors(m_dark ? 1 : 0);
    const auto hits = resolveJsonPathAll(m_data, expr);
    if (!hits.isEmpty()) {
        if (hits.size() == 1 && !expr.contains(QLatin1Char('*'))) {
            const QString txt = QString::fromStdString(hits.first()->dump());
            m_lblPathResult->setText(QStringLiteral("%1  =  %2").arg(expr, txt.left(400)));
        } else {
            core::OrderedJson arr = core::OrderedJson::array();
            for (const auto* h : hits) arr.push_back(*h);
            const QString txt = QString::fromStdString(arr.dump());
            m_lblPathResult->setText(QStringLiteral("%1  (%2 matches)  =  %3").arg(expr).arg(hits.size()).arg(txt.left(400)));
        }
        m_lblPathResult->setProperty("tone", QStringLiteral("ok"));
    } else {
        m_lblPathResult->setText(QStringLiteral("No match for %1").arg(expr));
        m_lblPathResult->setProperty("tone", QStringLiteral("warn"));
    }
    if (auto* st = m_lblPathResult->style()) { st->unpolish(m_lblPathResult); st->polish(m_lblPathResult); }
    m_lblPathResult->setVisible(true);
}

void JsonTree::showContextMenu(const QPoint& pos) {
    auto* item = m_tree->itemAt(pos);
    if (!item) return;
    const QString key = item->text(0);
    const QString val = item->text(1);
    const QString path = item->data(0, Qt::UserRole).toString();
    const QString kind = item->text(2);
    const bool isScalar = (kind != QLatin1String("object") && kind != QLatin1String("array"));

    QMenu menu(this);
    menu.addAction(QStringLiteral("Copy value"), [val]() { QApplication::clipboard()->setText(val); });
    menu.addAction(QStringLiteral("Copy key"), [key]() { QApplication::clipboard()->setText(key); });
    menu.addAction(QStringLiteral("Copy path"), [path]() { QApplication::clipboard()->setText(path); });
    if (isScalar) {
        static const QRegularExpression reJwt(QStringLiteral(R"(^(?:Bearer\s+)?eyJ[A-Za-z0-9_-]+\.eyJ[A-Za-z0-9_-]+\.[A-Za-z0-9_-]*$)"));
        if (reJwt.match(val.trimmed()).hasMatch()) {
            menu.addSeparator();
            menu.addAction(QStringLiteral("Inspect JWT…"), [this, val]() {
                JwtDialog dlg(val.trimmed(), this, m_dark);
                dlg.exec();
            });
        }
        menu.addSeparator();
        auto suggestName = [&]() {
            QString s = key;
            static const QRegularExpression nonIdent(QStringLiteral("[^a-zA-Z0-9_]"));
            s.replace(nonIdent, QStringLiteral("_"));
            if (s.isEmpty() || s == QLatin1String("root") || s[0].isDigit()) s.prepend(QStringLiteral("var_"));
            return s;
        };
        menu.addAction(QStringLiteral("Set as Environment Variable…"), [this, val, path, suggestName]() {
            bool ok = false;
            const QString name = dialogs::getText(this, QStringLiteral("Save to Environment"),
                QStringLiteral("Variable name for %1:\nValue: %2").arg(path, val.left(80)),
                QLineEdit::Normal, suggestName(), &ok).trimmed();
            if (ok && !name.isEmpty()) emit setVarRequested(name, val, path, false);
        });
        menu.addAction(QStringLiteral("Set as Global Variable…"), [this, val, path, suggestName]() {
            bool ok = false;
            const QString name = dialogs::getText(this, QStringLiteral("Save to Globals"),
                QStringLiteral("Global variable name for %1:\nValue: %2").arg(path, val.left(80)),
                QLineEdit::Normal, suggestName(), &ok).trimmed();
            if (ok && !name.isEmpty()) emit setVarRequested(name, val, path, true);
        });
    }
    menu.addSeparator();
    menu.addAction(QStringLiteral("Expand all"), [this]() { m_tree->expandAll(); });
    menu.addAction(QStringLiteral("Collapse all"), [this]() { m_tree->collapseAll(); });
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

// ---------------------------------------------------------------------------
// SearchableTable
// ---------------------------------------------------------------------------
SearchableTable::SearchableTable(const QString& col1, const QString& col2, QWidget* parent)
    : QWidget(parent) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(3);

    m_txtFilter = new QLineEdit(this);
    m_txtFilter->setPlaceholderText(QStringLiteral("Filter…"));
    m_txtFilter->setClearButtonEnabled(true);
    connect(m_txtFilter, &QLineEdit::textChanged, this, &SearchableTable::filter);
    lay->addWidget(m_txtFilter);

    m_table = new QTableWidget(0, 2, this);
    m_table->setHorizontalHeaderLabels({col1, col2});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->resizeSection(0, 240);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QWidget::customContextMenuRequested, this, &SearchableTable::showMenu);
    lay->addWidget(m_table, 1);
}

void SearchableTable::setRows(const QList<QPair<QString, QString>>& rows) {
    m_table->setRowCount(0);
    for (const auto& [k, v] : rows) {
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        m_table->setItem(r, 0, new QTableWidgetItem(k));
        m_table->setItem(r, 1, new QTableWidgetItem(v));
    }
    filter(m_txtFilter->text());
}

void SearchableTable::clear() { m_table->setRowCount(0); }

void SearchableTable::filter(const QString& text) {
    const QString needle = text.trimmed().toLower();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QString k = m_table->item(r, 0) ? m_table->item(r, 0)->text().toLower() : QString();
        const QString v = m_table->item(r, 1) ? m_table->item(r, 1)->text().toLower() : QString();
        m_table->setRowHidden(r, !needle.isEmpty() && !k.contains(needle) && !v.contains(needle));
    }
}

void SearchableTable::showMenu(const QPoint& pos) {
    auto* item = m_table->itemAt(pos);
    QMenu menu(this);
    if (item) {
        const int r = item->row();
        const QString k = m_table->item(r, 0)->text();
        const QString v = m_table->item(r, 1)->text();
        menu.addAction(QStringLiteral("Copy value"), [v]() { QApplication::clipboard()->setText(v); });
        menu.addAction(QStringLiteral("Copy Key: Value"), [k, v]() { QApplication::clipboard()->setText(k + QStringLiteral(": ") + v); });
    }
    menu.addAction(QStringLiteral("Copy all"), [this]() { copyAll(); });
    menu.exec(m_table->viewport()->mapToGlobal(pos));
}

void SearchableTable::copyAll() {
    QStringList lines;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (m_table->isRowHidden(r)) continue;
        lines << (m_table->item(r, 0)->text() + QStringLiteral(": ") + m_table->item(r, 1)->text());
    }
    QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}

// ---------------------------------------------------------------------------
// ResponseViewer
// ---------------------------------------------------------------------------
ResponseViewer::ResponseViewer(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto* statusFrame = new QFrame(this);
    statusFrame->setObjectName(QStringLiteral("responseMetaBar"));
    statusFrame->setAttribute(Qt::WA_StyledBackground, true);
    auto* srow = new QHBoxLayout(statusFrame);
    srow->setContentsMargins(8, 5, 8, 5);
    srow->setSpacing(6);

    m_lblStatus = new QLabel(QStringLiteral("—"), statusFrame);
    m_lblStatus->setObjectName(QStringLiteral("respStatus"));
    m_lblTime = new QLabel(statusFrame);
    m_lblSize = new QLabel(statusFrame);
    m_lblVersion = new QLabel(statusFrame);
    m_lblFormat = new QLabel(statusFrame);
    m_lblTests = new QLabel(statusFrame);
    for (auto* w : {m_lblStatus, m_lblTime, m_lblSize, m_lblVersion, m_lblFormat, m_lblTests}) srow->addWidget(w);
    srow->addStretch();

    m_btnPin = new QPushButton(QStringLiteral("Pin"), statusFrame);
    m_btnPin->setObjectName(QStringLiteral("flat"));
    m_btnPin->setFixedHeight(26);
    m_btnPin->setIcon(fluentIcon(QStringLiteral("pin"), dark, 13));
    m_btnPin->setToolTip(QStringLiteral("Pin this response as a named example/snapshot to diff against later"));
    m_btnPin->setEnabled(false);
    connect(m_btnPin, &QPushButton::clicked, this, &ResponseViewer::pinCurrentSnapshot);
    srow->addWidget(m_btnPin);

    const QIcon chevIcon(QStringLiteral(":/icons/arrow_down_%1.png").arg(dark ? QStringLiteral("dark") : QStringLiteral("light")));
    m_btnSnapshots = new QPushButton(QStringLiteral("Examples"), statusFrame);
    m_btnSnapshots->setObjectName(QStringLiteral("flat"));
    m_btnSnapshots->setFixedHeight(26);
    m_btnSnapshots->setIcon(chevIcon);
    m_btnSnapshots->setIconSize(QSize(11, 11));
    m_btnSnapshots->setLayoutDirection(Qt::RightToLeft);
    m_btnSnapshots->setToolTip(QStringLiteral("Load, compare, or delete saved response snapshots"));
    connect(m_btnSnapshots, &QPushButton::clicked, this, &ResponseViewer::showSnapshotsMenu);
    srow->addWidget(m_btnSnapshots);

    m_btnDiff = new QPushButton(QStringLiteral("Diff"), statusFrame);
    m_btnDiff->setObjectName(QStringLiteral("flat"));
    m_btnDiff->setFixedHeight(26);
    m_btnDiff->setToolTip(QStringLiteral("Compare current response with the previous response"));
    m_btnDiff->setEnabled(false);
    connect(m_btnDiff, &QPushButton::clicked, this, &ResponseViewer::openDiffDialog);
    srow->addWidget(m_btnDiff);

    m_btnCopy = new QToolButton(statusFrame);
    m_btnCopy->setObjectName(QStringLiteral("flat"));
    m_btnCopy->setFixedHeight(26);
    m_btnCopy->setText(QStringLiteral("Copy"));
    m_btnCopy->setIcon(chevIcon);
    m_btnCopy->setIconSize(QSize(11, 11));
    m_btnCopy->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_btnCopy->setLayoutDirection(Qt::RightToLeft);
    m_btnCopy->setPopupMode(QToolButton::InstantPopup);
    auto* cm = new QMenu(m_btnCopy);
    cm->setLayoutDirection(Qt::LeftToRight);
    cm->addAction(QStringLiteral("Copy pretty body"), [this]() { copyText(m_pretty); });
    cm->addAction(QStringLiteral("Copy raw body"), [this]() { copyText(m_response.body); });
    cm->addAction(QStringLiteral("Copy headers"), [this]() {
        QStringList l;
        for (auto it = m_response.headers.constBegin(); it != m_response.headers.constEnd(); ++it)
            l << (it.key() + QStringLiteral(": ") + it.value());
        copyText(l.join(QLatin1Char('\n')));
    });
    cm->addAction(QStringLiteral("Copy status line"), [this]() {
        copyText(QStringLiteral("%1 %2 — %3 ms — %4").arg(m_response.statusCode).arg(m_response.reason).arg(m_response.elapsedMs, 0, 'f', 0).arg(m_response.sizeLabel()));
    });
    m_btnCopy->setMenu(cm);
    srow->addWidget(m_btnCopy);

    m_btnSave = new QPushButton(QStringLiteral("Save"), statusFrame);
    m_btnSave->setObjectName(QStringLiteral("flat"));
    m_btnSave->setFixedHeight(26);
    m_btnSave->setIcon(fluentIcon(QStringLiteral("save"), dark, 13));
    connect(m_btnSave, &QPushButton::clicked, this, &ResponseViewer::saveToFile);
    srow->addWidget(m_btnSave);

    auto* btnFindToggle = new QPushButton(statusFrame);
    btnFindToggle->setObjectName(QStringLiteral("flat"));
    btnFindToggle->setIcon(fluentIcon(QStringLiteral("search"), dark, 14));
    btnFindToggle->setCheckable(true);
    btnFindToggle->setFixedSize(26, 26);
    btnFindToggle->setToolTip(QStringLiteral("Search in response body"));
    srow->addWidget(btnFindToggle);
    lay->addWidget(statusFrame);

    // Collapsible search strip (hidden by default so the workspace stays calm & uncluttered!)
    auto* searchWrap = new QWidget(this);
    auto* srow2 = new QHBoxLayout(searchWrap);
    srow2->setContentsMargins(8, 5, 8, 5);
    srow2->setSpacing(6);
    m_txtSearch = new QLineEdit(searchWrap);
    m_txtSearch->setPlaceholderText(QStringLiteral("Search in body…"));
    m_txtSearch->setClearButtonEnabled(true);
    connect(m_txtSearch, &QLineEdit::textChanged, this, &ResponseViewer::searchChanged);
    connect(m_txtSearch, &QLineEdit::returnPressed, this, [this]() { jumpMatch(1); });
    srow2->addWidget(m_txtSearch, 1);

    m_lblMatches = new QLabel(searchWrap);
    m_lblMatches->setMinimumWidth(64);
    srow2->addWidget(m_lblMatches);
    auto* bPrev = new QPushButton(searchWrap);
    bPrev->setIcon(fluentIcon(QStringLiteral("chevron-up"), dark, 14));
    bPrev->setFixedWidth(28);
    connect(bPrev, &QPushButton::clicked, this, [this]() { jumpMatch(-1); });
    auto* bNext = new QPushButton(searchWrap);
    bNext->setIcon(fluentIcon(QStringLiteral("chevron-down"), dark, 14));
    bNext->setFixedWidth(28);
    connect(bNext, &QPushButton::clicked, this, [this]() { jumpMatch(1); });
    srow2->addWidget(bPrev);
    srow2->addWidget(bNext);

    m_chkRegex = new QCheckBox(QStringLiteral("Regex"), searchWrap);
    connect(m_chkRegex, &QCheckBox::toggled, this, [this]() { searchChanged(m_txtSearch->text()); });
    srow2->addWidget(m_chkRegex);
    m_chkWrap = new QCheckBox(QStringLiteral("Wrap"), searchWrap);
    m_chkWrap->setChecked(true);
    connect(m_chkWrap, &QCheckBox::toggled, this, &ResponseViewer::toggleWrap);
    srow2->addWidget(m_chkWrap);
    searchWrap->setVisible(false);
    connect(btnFindToggle, &QPushButton::toggled, this, [this, searchWrap](bool on) {
        searchWrap->setVisible(on);
        if (on) { m_txtSearch->setFocus(); m_txtSearch->selectAll(); }
    });
    lay->addWidget(searchWrap);

    m_viewStack = new QStackedWidget(this);

    // Page 0: Calm Postman-style empty Response state (no 10 dead tabs or line "1" box before sending!)
    auto* emptyPage = new QWidget(m_viewStack);
    auto* empLay = new QVBoxLayout(emptyPage);
    empLay->setContentsMargins(16, 20, 16, 20);
    empLay->addStretch(1);
    auto* empTitle = new QLabel(QStringLiteral("Click Send to get a response"), emptyPage);
    empTitle->setAlignment(Qt::AlignCenter);
    empTitle->setObjectName(QStringLiteral("respEmptyTitle"));
    auto* empHint = new QLabel(QStringLiteral("Press Ctrl+Enter to send  ·  Pinned snapshots appear under Examples"), emptyPage);
    empHint->setAlignment(Qt::AlignCenter);
    empHint->setObjectName(QStringLiteral("respEmptyHint"));
    empLay->addWidget(empTitle);
    empLay->addSpacing(4);
    empLay->addWidget(empHint);
    empLay->addStretch(2);
    m_viewStack->addWidget(emptyPage);

    // Page 1: Full Response Tabs (shown as soon as a request is sent or received!)
    m_tabs = new QTabWidget(m_viewStack);
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideRight);

    m_prettyEd = new EditorPane(QStringLiteral("json"), m_tabs, dark, 10, false);
    m_prettyEd->setReadOnly(true);
    m_tabs->addTab(m_prettyEd, QStringLiteral("Pretty"));

    m_tree = new JsonTree(m_tabs, dark);
    connect(m_tree, &JsonTree::setVarRequested, this, &ResponseViewer::setVarRequested);
    m_tabs->addTab(m_tree, QStringLiteral("Tree"));

    m_raw = new QPlainTextEdit(m_tabs);
    m_raw->setReadOnly(true);
    m_raw->setFont(theme::monoFont(10));
    m_tabs->addTab(m_raw, QStringLiteral("Raw"));

    auto* streamPage = new QWidget(m_tabs);
    auto* streamLay = new QVBoxLayout(streamPage);
    streamLay->setContentsMargins(0, 2, 0, 0);
    streamLay->setSpacing(3);
    auto* streamBar = new QHBoxLayout();
    auto* btnSseCards = new QPushButton(QStringLiteral("Formatted Events"), streamPage);
    btnSseCards->setCheckable(true);
    btnSseCards->setChecked(true);
    auto* btnSseRaw = new QPushButton(QStringLiteral("Raw Chunks"), streamPage);
    btnSseRaw->setCheckable(true);
    m_lblStreamCount = new QLabel(QStringLiteral("0 events"), streamPage);
    m_lblStreamCount->setObjectName(QStringLiteral("hint"));
    auto* btnSseClear = new QPushButton(QStringLiteral("Clear"), streamPage);
    connect(btnSseClear, &QPushButton::clicked, this, &ResponseViewer::clearStream);
    streamBar->addWidget(btnSseCards);
    streamBar->addWidget(btnSseRaw);
    streamBar->addSpacing(8);
    streamBar->addWidget(m_lblStreamCount);
    streamBar->addStretch();
    streamBar->addWidget(btnSseClear);
    streamLay->addLayout(streamBar);

    m_streamStack = new QStackedWidget(streamPage);
    m_sseCards = new QListWidget(m_streamStack);
    m_sseCards->setWordWrap(true);
    m_sseCards->setSpacing(4);
    m_sseCards->setFont(theme::monoFont(9));
    m_sseCards->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sseCards, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (auto* it = m_sseCards->itemAt(pos)) {
            QMenu menu(this);
            menu.addAction(QStringLiteral("Copy event"), [it]() { QApplication::clipboard()->setText(it->text()); });
            menu.addAction(QStringLiteral("Copy data"), [it]() { QApplication::clipboard()->setText(it->data(Qt::UserRole).toString()); });
            menu.exec(m_sseCards->viewport()->mapToGlobal(pos));
        }
    });
    m_stream = new QPlainTextEdit(m_streamStack);
    m_stream->setReadOnly(true);
    m_stream->setFont(theme::monoFont(9));
    m_stream->setPlaceholderText(QStringLiteral("Live SSE / streaming chunks appear here when \"Stream SSE\" is enabled."));
    m_streamStack->addWidget(m_sseCards);
    m_streamStack->addWidget(m_stream);
    streamLay->addWidget(m_streamStack, 1);

    connect(btnSseCards, &QPushButton::clicked, this, [this, btnSseCards, btnSseRaw]() {
        btnSseCards->setChecked(true);
        btnSseRaw->setChecked(false);
        m_streamStack->setCurrentIndex(0);
    });
    connect(btnSseRaw, &QPushButton::clicked, this, [this, btnSseCards, btnSseRaw]() {
        btnSseCards->setChecked(false);
        btnSseRaw->setChecked(true);
        m_streamStack->setCurrentIndex(1);
    });
    m_tabs->addTab(streamPage, QStringLiteral("Stream"));

    m_preview = new SandboxedPreview(m_tabs, dark, false);
    m_tabs->addTab(m_preview, QStringLiteral("Preview"));

    // Visualize tab (powered by pm.visualizer.set(template, data)!)
    m_visualizer = new SandboxedPreview(m_tabs, dark, false);
    m_visualizer->setPlaceholderText(QStringLiteral("Use pm.visualizer.set(htmlTemplate, data) in a test script to render custom HTML tables or summaries here."));
    m_visTabIdx = m_tabs->addTab(m_visualizer, QStringLiteral("Visualize"));

    // JSON Schema validation tab
    auto* schemaPage = new QWidget(m_tabs);
    auto* schLay = new QVBoxLayout(schemaPage);
    schLay->setContentsMargins(6, 6, 6, 6);
    schLay->setSpacing(6);
    auto* schBar = new QHBoxLayout();
    auto* btnLoadSch = new QPushButton(QStringLiteral("Load Schema File…"), schemaPage);
    connect(btnLoadSch, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Load JSON Schema"), {}, QStringLiteral("JSON (*.json);;All files (*)"));
        if (p.isEmpty()) return;
        QFile f(p);
        if (f.open(QIODevice::ReadOnly)) m_schemaEd->setPlainText(QString::fromUtf8(f.readAll()));
    });
    auto* btnValSch = new QPushButton(QStringLiteral("Validate Response"), schemaPage);
    btnValSch->setObjectName(QStringLiteral("primary"));
    connect(btnValSch, &QPushButton::clicked, this, [this]() {
        const auto res = core::validateJsonSchemaText(m_response.body, m_schemaEd->toPlainText());
        const auto c = theme::colors(m_dark ? 1 : 0);
        m_schemaErrors->clear();
        if (res.valid) {
            m_lblSchemaResult->setText(QStringLiteral("PASS — Response matches JSON Schema."));
            m_lblSchemaResult->setProperty("tone", QStringLiteral("ok"));
        } else {
            m_lblSchemaResult->setText(QStringLiteral("FAIL — %1 validation error(s):").arg(res.errors.size()));
            m_lblSchemaResult->setProperty("tone", QStringLiteral("error"));
            for (const auto& e : res.errors) m_schemaErrors->addItem(e);
        }
        if (auto* st = m_lblSchemaResult->style()) { st->unpolish(m_lblSchemaResult); st->polish(m_lblSchemaResult); }
    });
    m_lblSchemaResult = new QLabel(QStringLiteral("Paste a Draft-07 JSON Schema and click Validate."), schemaPage);
    m_lblSchemaResult->setObjectName(QStringLiteral("hint"));
    schBar->addWidget(btnLoadSch);
    schBar->addWidget(btnValSch);
    schBar->addSpacing(8);
    schBar->addWidget(m_lblSchemaResult, 1);
    schLay->addLayout(schBar);
    m_schemaEd = new QPlainTextEdit(schemaPage);
    m_schemaEd->setFont(theme::monoFont(9));
    m_schemaEd->setPlaceholderText(QStringLiteral("{\n  \"type\": \"object\",\n  \"required\": [\"id\"],\n  \"properties\": {\n    \"id\": { \"type\": \"integer\" }\n  }\n}"));
    schLay->addWidget(m_schemaEd, 2);
    m_schemaErrors = new QListWidget(schemaPage);
    m_schemaErrors->setFont(theme::monoFont(9));
    m_schemaErrors->setMaximumHeight(120);
    schLay->addWidget(m_schemaErrors, 1);
    m_tabs->addTab(schemaPage, QStringLiteral("Schema"));

    m_headersTable = new SearchableTable(QStringLiteral("Header"), QStringLiteral("Value"), m_tabs);
    m_tabs->addTab(m_headersTable, QStringLiteral("Headers"));

    m_cookiesTable = new SearchableTable(QStringLiteral("Cookie"), QStringLiteral("Value"), m_tabs);
    m_tabs->addTab(m_cookiesTable, QStringLiteral("Cookies"));

    m_testsList = new QListWidget(m_tabs);
    m_testsList->setFont(theme::monoFont(9));
    m_testsList->setAlternatingRowColors(true);
    m_tabs->addTab(m_testsList, QStringLiteral("Tests"));

    auto* timingPage = new QWidget(m_tabs);
    auto* tl = new QVBoxLayout(timingPage);
    tl->setContentsMargins(10, 10, 10, 10);
    m_lblTiming = new QLabel(QStringLiteral("No request sent yet."), timingPage);
    m_lblTiming->setTextFormat(Qt::RichText);
    m_lblTiming->setAlignment(Qt::AlignTop);
    m_lblTiming->setWordWrap(true);
    tl->addWidget(m_lblTiming);
    tl->addStretch();
    m_tabs->addTab(timingPage, QStringLiteral("Timing"));

    m_logs = new QPlainTextEdit(m_tabs);
    m_logs->setReadOnly(true);
    m_logs->setFont(theme::monoFont(9));
    m_tabs->addTab(m_logs, QStringLiteral("Console"));

    m_viewStack->addWidget(m_tabs);
    lay->addWidget(m_viewStack, 1);
    m_viewStack->setCurrentIndex(0);
    toggleWrap(true);
    showPlaceholder();
}

void ResponseViewer::setDark(bool dark) {
    m_dark = dark;
    m_prettyEd->setDark(dark);
    m_tree->setDark(dark);
    if (m_preview) m_preview->setDark(dark);
    if (m_visualizer) m_visualizer->setDark(dark);
    const QIcon chevIcon(QStringLiteral(":/icons/arrow_down_%1.png").arg(dark ? QStringLiteral("dark") : QStringLiteral("light")));
    if (m_btnSnapshots) m_btnSnapshots->setIcon(chevIcon);
    if (m_btnCopy) m_btnCopy->setIcon(chevIcon);
    if (m_btnSave) m_btnSave->setIcon(fluentIcon(QStringLiteral("save"), dark, 13));
    if (m_btnPin) m_btnPin->setIcon(fluentIcon(QStringLiteral("pin"), dark, 13));
    if (m_hasResponse) paintStatus(m_response);
    else showPlaceholder();
}

void ResponseViewer::showPlaceholder() {
    m_lblStatus->setText(QStringLiteral("Ready"));
    m_lblStatus->setProperty("pill", QVariant());
    m_lblStatus->setProperty("tone", QStringLiteral("dim"));
    m_lblStatus->style()->unpolish(m_lblStatus);
    m_lblStatus->style()->polish(m_lblStatus);
    m_lblTime->clear();
    m_lblSize->clear();
    m_lblVersion->clear();
    if (m_lblFormat) {
        m_lblFormat->clear();
        m_lblFormat->setProperty("pill", QVariant());
        m_lblFormat->style()->unpolish(m_lblFormat);
        m_lblFormat->style()->polish(m_lblFormat);
    }
    m_lblTests->clear();
}

void ResponseViewer::clear() {
    if (m_hasResponse && !m_pretty.isEmpty()) {
        m_prevPretty = m_pretty;
        m_prevLabel = QStringLiteral("Previous (%1 %2 · %3 ms)")
            .arg(m_response.statusCode).arg(m_response.reason).arg(m_response.elapsedMs, 0, 'f', 0);
        m_hasPrevResponse = true;
    }
    m_hasResponse = false;
    m_pretty.clear();
    m_btnPin->setEnabled(false);
    m_prettyEd->setPlainText({});
    m_raw->clear();
    clearStream();
    m_tree->clear();
    m_headersTable->clear();
    m_cookiesTable->clear();
    m_testsList->clear();
    m_logs->clear();
    m_lblTiming->setText(QStringLiteral("Waiting for a response…"));
    m_preview->clear();
    if (m_visualizer) m_visualizer->clear();
    if (m_viewStack) m_viewStack->setCurrentIndex(0);
    showPlaceholder();
}

void ResponseViewer::setSending(qint64 bytesReceived) {
    if (m_viewStack) m_viewStack->setCurrentIndex(1);
    m_lblStatus->setText(QStringLiteral("Sending…"));
    m_lblStatus->setProperty("pill", QVariant());
    m_lblStatus->setProperty("tone", QStringLiteral("accent"));
    m_lblStatus->style()->unpolish(m_lblStatus);
    m_lblStatus->style()->polish(m_lblStatus);
    if (bytesReceived > 0) {
        m_lblSize->setText(QStringLiteral("%1 KB received").arg(bytesReceived / 1024.0, 0, 'f', 1));
    }
}

void ResponseViewer::clearStream() {
    m_sseBuffer.clear();
    m_sseEventCount = 0;
    if (m_sseCards) m_sseCards->clear();
    if (m_stream) m_stream->clear();
    if (m_lblStreamCount) m_lblStreamCount->setText(QStringLiteral("0 events"));
}

void ResponseViewer::addSseEventCard(const QString& eventName, const QString& eventId, const QString& data) {
    ++m_sseEventCount;
    const auto c = theme::colors(m_dark ? 1 : 0);
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    QString formattedData = data;
    try {
        auto parsed = core::OrderedJson::parse(data.toStdString());
        formattedData = QString::fromStdString(parsed.dump(2));
    } catch (...) {}

    QString header = QStringLiteral("[%1]  event: %2").arg(ts, eventName.isEmpty() ? QStringLiteral("message") : eventName);
    if (!eventId.isEmpty()) header += QStringLiteral("  ·  id: %1").arg(eventId);
    auto* item = new QListWidgetItem(header + QLatin1Char('\n') + formattedData, m_sseCards);
    item->setData(Qt::UserRole, data);
    if (eventName.contains(QLatin1String("err"), Qt::CaseInsensitive)) {
        item->setForeground(QColor(c["error"]));
    } else if (eventName.isEmpty() || eventName == QLatin1String("message")) {
        item->setForeground(QColor(c["text"]));
    } else {
        item->setForeground(QColor(c["accent"]));
    }
    m_sseCards->scrollToBottom();
    m_lblStreamCount->setText(QStringLiteral("%1 event(s)").arg(m_sseEventCount));
}

void ResponseViewer::flushSseBuffer(bool flushPartial) {
    m_sseBuffer.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    while (true) {
        const int sep = m_sseBuffer.indexOf(QStringLiteral("\n\n"));
        if (sep < 0) break;
        const QString block = m_sseBuffer.left(sep);
        m_sseBuffer.remove(0, sep + 2);
        QString evName, evId;
        QStringList dataLines;
        for (const QString& line : block.split(QLatin1Char('\n'))) {
            if (line.startsWith(QLatin1Char(':')) || line.isEmpty()) continue;
            if (line.startsWith(QStringLiteral("event:"))) evName = line.mid(6).trimmed();
            else if (line.startsWith(QStringLiteral("id:"))) evId = line.mid(3).trimmed();
            else if (line.startsWith(QStringLiteral("data:"))) {
                QString d = line.mid(5);
                if (d.startsWith(QLatin1Char(' '))) d.remove(0, 1);
                dataLines.append(d);
            } else {
                dataLines.append(line);
            }
        }
        if (!dataLines.isEmpty() || !evName.isEmpty() || !evId.isEmpty()) {
            addSseEventCard(evName, evId, dataLines.join(QLatin1Char('\n')));
        }
    }
    if (flushPartial && !m_sseBuffer.trimmed().isEmpty()) {
        addSseEventCard(QStringLiteral("chunk"), QString(), m_sseBuffer.trimmed());
        m_sseBuffer.clear();
    }
}

void ResponseViewer::appendStreamChunk(const QString& chunk) {
    m_stream->moveCursor(QTextCursor::End);
    m_stream->insertPlainText(chunk);
    m_stream->ensureCursorVisible();
    m_sseBuffer.append(chunk);
    flushSseBuffer(false);
}

void ResponseViewer::showResponse(const core::ResponseData& resp) {
    m_response = resp;
    m_hasResponse = true;
    if (m_viewStack) m_viewStack->setCurrentIndex(1);
    flushSseBuffer(true);
    paintStatus(resp);
    m_btnDiff->setEnabled(m_hasPrevResponse);
    m_btnPin->setEnabled(!resp.body.isEmpty() || resp.statusCode > 0);

    if (!resp.error.isEmpty() && resp.statusCode == 0) {
        m_pretty = resp.error;
        m_prettyEd->setLanguage({});
        m_prettyEd->setPlainText(resp.error);
        m_raw->setPlainText(resp.error);
        m_tree->clear();
        m_preview->setHtml(QStringLiteral("<pre style='color:#f2706b'>%1</pre>").arg(resp.error.toHtmlEscaped()));
        renderTiming(resp);
        renderTests(resp);
        renderLogs(resp);
        return;
    }

    const QString lang = guessLanguage(resp.contentType, resp.body);
    m_pretty = resp.body;
    bool parsedOk = false;
    core::OrderedJson parsedJson;
    if (lang == QLatin1String("json")) {
        try {
            parsedJson = core::OrderedJson::parse(resp.body.toStdString());
            m_pretty = QString::fromStdString(parsedJson.dump(2));
            parsedOk = true;
        } catch (...) {}
    } else if (lang == QLatin1String("xml")) {
        m_pretty = prettyXml(resp.body);
    }

    m_prettyEd->setLanguage(lang);
    m_prettyEd->setPlainText(m_pretty);
    m_raw->setPlainText(resp.body);
    if (parsedOk) m_tree->load(parsedJson);
    else m_tree->clear();

    renderPreview(resp);
    if (m_visualizer) {
        if (!resp.visualizerHtml.trimmed().isEmpty()) {
            m_visualizer->setHtml(resp.visualizerHtml);
            if (m_visTabIdx >= 0) m_tabs->setTabText(m_visTabIdx, QStringLiteral("Visualize •"));
        } else {
            m_visualizer->clear();
            if (m_visTabIdx >= 0) m_tabs->setTabText(m_visTabIdx, QStringLiteral("Visualize"));
        }
    }

    QList<QPair<QString, QString>> hRows;
    for (auto it = resp.headers.constBegin(); it != resp.headers.constEnd(); ++it) hRows.append({it.key(), it.value()});
    m_headersTable->setRows(hRows);

    QList<QPair<QString, QString>> cRows;
    for (auto it = resp.cookies.constBegin(); it != resp.cookies.constEnd(); ++it) cRows.append({it.key(), it.value()});
    m_cookiesTable->setRows(cRows);

    renderTests(resp);
    renderTiming(resp);
    renderLogs(resp);
    searchChanged(m_txtSearch->text());
}

void ResponseViewer::paintStatus(const core::ResponseData& resp) {
    auto applyProps = [](QLabel* lbl, const QString& pill, const QString& tone = {}) {
        if (!lbl) return;
        lbl->setProperty("pill", pill);
        lbl->setProperty("tone", tone);
        if (auto* st = lbl->style()) { st->unpolish(lbl); st->polish(lbl); }
    };

    if (resp.cancelled) {
        m_lblStatus->setText(QStringLiteral("Cancelled"));
        applyProps(m_lblStatus, QStringLiteral("status"), QStringLiteral("warn"));
    } else if (!resp.error.isEmpty() && resp.statusCode == 0) {
        m_lblStatus->setText(resp.error.left(80));
        applyProps(m_lblStatus, QStringLiteral("status"), QStringLiteral("error"));
    } else {
        m_lblStatus->setText(QStringLiteral("%1 %2").arg(resp.statusCode).arg(resp.reason).trimmed());
        const QString tone = (resp.statusCode >= 200 && resp.statusCode < 300) ? QStringLiteral("ok")
            : (resp.statusCode >= 300 && resp.statusCode < 400) ? QStringLiteral("warn")
            : (resp.statusCode >= 400) ? QStringLiteral("error") : QStringLiteral("dim");
        applyProps(m_lblStatus, QStringLiteral("status"), tone);
    }
    m_lblTime->setText(resp.elapsedMs > 0 ? QStringLiteral("%1 ms").arg(resp.elapsedMs, 0, 'f', 0) : QString());
    applyProps(m_lblTime, resp.elapsedMs > 0 ? QStringLiteral("meta") : QString());
    m_lblSize->setText(resp.sizeBytes > 0 ? resp.sizeLabel() : QString());
    applyProps(m_lblSize, resp.sizeBytes > 0 ? QStringLiteral("meta") : QString());
    m_lblVersion->setText(resp.httpVersion);
    applyProps(m_lblVersion, !resp.httpVersion.isEmpty() ? QStringLiteral("meta") : QString());
    if (m_lblFormat) {
        const QString ct = resp.contentType.toLower();
        QString fmt;
        if (ct.contains(QLatin1String("event-stream"))) fmt = QStringLiteral("SSE");
        else if (ct.contains(QLatin1String("json")) || resp.body.trimmed().startsWith(QLatin1Char('{')) || resp.body.trimmed().startsWith(QLatin1Char('['))) fmt = QStringLiteral("JSON");
        else if (ct.contains(QLatin1String("html"))) fmt = QStringLiteral("HTML");
        else if (ct.contains(QLatin1String("xml"))) fmt = QStringLiteral("XML");
        else if (!resp.body.trimmed().isEmpty()) fmt = QStringLiteral("TEXT");
        m_lblFormat->setText(fmt);
        applyProps(m_lblFormat, !fmt.isEmpty() ? QStringLiteral("meta") : QString());
    }

    if (!resp.testResults.isEmpty()) {
        int passed = 0;
        for (const auto& t : resp.testResults) if (t.second) ++passed;
        const int total = resp.testResults.size();
        m_lblTests->setText(QStringLiteral("Tests %1/%2").arg(passed).arg(total));
        applyProps(m_lblTests, QStringLiteral("status"), passed == total ? QStringLiteral("ok") : QStringLiteral("error"));
    } else {
        m_lblTests->clear();
        applyProps(m_lblTests, QString(), QString());
    }
}

void ResponseViewer::renderPreview(const core::ResponseData& resp) {
    if (!m_preview) return;
    const QString ct = resp.contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
    if (ct.contains(QLatin1String("html"))) {
        m_preview->setHtml(resp.body);
        return;
    }
    if (resp.isBinary && !ct.startsWith(QLatin1String("image/")) && !ct.contains(QLatin1String("pdf")) && !resp.bodyBytes.startsWith("%PDF-")) {
        m_preview->setHtml(QStringLiteral("<p style='padding:16px;font-family:Segoe UI,sans-serif'>Binary response — %1 (%2). Use <b>Save…</b> to write to disk.</p>")
            .arg(resp.sizeLabel().toHtmlEscaped(), ct.toHtmlEscaped()));
        return;
    }
    m_preview->setContent(resp.bodyBytes, ct, m_pretty);
}

void ResponseViewer::renderTests(const core::ResponseData& resp) {
    m_testsList->clear();
    const auto c = theme::colors(m_dark ? 1 : 0);
    if (resp.testResults.isEmpty()) {
        auto* it = new QListWidgetItem(QStringLiteral("No tests defined for this request."), m_testsList);
        it->setForeground(QColor(c["text_dim"]));
        return;
    }
    for (const auto& [name, passed] : resp.testResults) {
        QString text = QStringLiteral("%1   %2").arg(passed ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name);
        const QString det = resp.testDetails.value(name);
        if (!passed && !det.isEmpty()) text += QStringLiteral("\n         ") + det;
        auto* it = new QListWidgetItem(text, m_testsList);
        it->setForeground(QColor(c[passed ? "ok" : "error"]));
    }
}

void ResponseViewer::renderTiming(const core::ResponseData& resp) {
    const auto c = theme::colors(m_dark ? 1 : 0);
    const double total = qMax(0.001, resp.elapsedMs);
    auto bar = [&](const QString& label, double val, const QString& col) {
        const double pct = qBound(0.5, val / total * 100.0, 100.0);
        return QStringLiteral(
            "<tr><td style='padding:4px 10px 4px 0;white-space:nowrap'>%1</td>"
            "<td style='padding:4px 10px 4px 0;text-align:right;white-space:nowrap'>%2 ms</td>"
            "<td style='width:100%'><div style='background:%3;height:11px;width:%4%;border-radius:2px'></div></td></tr>")
            .arg(label).arg(val, 0, 'f', 1).arg(col).arg(pct, 0, 'f', 1);
    };

    const double accounted = resp.dnsMs + resp.connectMs + resp.tlsMs + resp.ttfbMs + resp.downloadMs;
    const double other = qMax(0.0, total - accounted);
    QString html = QStringLiteral("<table style='border-collapse:collapse;width:100%'>") +
        bar(QStringLiteral("DNS Lookup"), resp.dnsMs, QStringLiteral("#7c8cff")) +
        bar(QStringLiteral("TCP Connect"), resp.connectMs, QStringLiteral("#f0a83c")) +
        bar(QStringLiteral("TLS Handshake"), resp.tlsMs, QStringLiteral("#c084fc")) +
        bar(QStringLiteral("Waiting (TTFB)"), resp.ttfbMs, c["accent"]) +
        bar(QStringLiteral("Content Download"), resp.downloadMs, c["ok"]) +
        bar(QStringLiteral("Other / Overhead"), other, c["text_dim"]) +
        QStringLiteral("</table><p style='margin-top:10px'><b>Total: %1 ms</b></p>").arg(total, 0, 'f', 1);

    if (!resp.redirects.isEmpty()) {
        html += QStringLiteral("<p><b>Redirect chain (%1)</b><br>").arg(resp.redirects.size());
        for (const auto& u : resp.redirects) html += QStringLiteral("→ ") + u.toHtmlEscaped() + QStringLiteral("<br>");
        html += QStringLiteral("</p>");
    }
    if (resp.attempts > 1) html += QStringLiteral("<p>Succeeded after <b>%1</b> attempts.</p>").arg(resp.attempts);
    if (resp.truncated) html += QStringLiteral("<p style='color:%1'>Body truncated at size cap.</p>").arg(c["warn"]);
    if (!resp.url.isEmpty()) html += QStringLiteral("<p style='color:%1'>Final URL: %2</p>").arg(c["text_dim"], resp.url.toHtmlEscaped());
    m_lblTiming->setText(html);
}

void ResponseViewer::renderLogs(const core::ResponseData& resp) {
    m_logs->setPlainText(resp.scriptLogs.isEmpty() ? QStringLiteral("(no script output)") : resp.scriptLogs.join(QLatin1Char('\n')));
}

void ResponseViewer::appendScriptLog(const QString& title, const QStringList& lines) {
    if (lines.isEmpty()) return;
    if (m_logs->toPlainText().trimmed() == QLatin1String("(no script output)")) m_logs->clear();
    m_logs->appendPlainText(QStringLiteral("── %1 ──").arg(title));
    for (const auto& l : lines) m_logs->appendPlainText(l);
}

QPlainTextEdit* ResponseViewer::activeEditor() const {
    if (m_tabs->currentWidget() == m_raw) return m_raw;
    if (m_tabs->currentWidget() == m_stream) return m_stream;
    return m_prettyEd->editor();
}

void ResponseViewer::searchChanged(const QString& text) {
    auto* ed = activeEditor();
    m_matches.clear();
    m_matchIndex = 0;
    if (text.isEmpty()) {
        ed->setExtraSelections({});
        m_lblMatches->clear();
        return;
    }
    const QString pat = m_chkRegex->isChecked() ? text : QRegularExpression::escape(text);
    const QRegularExpression re(pat, QRegularExpression::CaseInsensitiveOption);
    if (!re.isValid()) {
        m_lblMatches->setText(QStringLiteral("bad regex"));
        return;
    }
    const auto c = theme::colors(m_dark ? 1 : 0);
    QTextCharFormat fmt;
    fmt.setBackground(QColor(c["warn"]));
    fmt.setForeground(QColor(Qt::black));

    QList<QTextEdit::ExtraSelection> sels;
    const QString content = ed->toPlainText();
    auto it = re.globalMatch(content);
    while (it.hasNext() && sels.size() < 5000) {
        auto m = it.next();
        if (m.capturedLength() == 0) continue;
        QTextEdit::ExtraSelection sel;
        sel.format = fmt;
        QTextCursor cur(ed->document());
        cur.setPosition(m.capturedStart());
        cur.setPosition(m.capturedEnd(), QTextCursor::KeepAnchor);
        sel.cursor = cur;
        sels.append(sel);
        m_matches.append(m.capturedStart());
    }
    ed->setExtraSelections(sels);
    m_lblMatches->setText(m_matches.isEmpty() ? QStringLiteral("no match") : QStringLiteral("%1 found").arg(m_matches.size()));
    if (!m_matches.isEmpty()) goToMatch(0);
}

void ResponseViewer::jumpMatch(int step) {
    if (m_matches.isEmpty()) return;
    m_matchIndex = (m_matchIndex + step + m_matches.size()) % m_matches.size();
    goToMatch(m_matchIndex);
}

void ResponseViewer::goToMatch(int index) {
    auto* ed = activeEditor();
    QTextCursor cur = ed->textCursor();
    cur.setPosition(m_matches[index]);
    ed->setTextCursor(cur);
    ed->ensureCursorVisible();
    m_lblMatches->setText(QStringLiteral("%1/%2").arg(index + 1).arg(m_matches.size()));
}

void ResponseViewer::toggleWrap(bool on) {
    m_prettyEd->setWordWrap(on);
    m_raw->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    m_stream->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
}

void ResponseViewer::copyText(const QString& text) {
    if (!text.isEmpty()) {
        QApplication::clipboard()->setText(text);
        Toast::success(this, QStringLiteral("Copied to clipboard."));
    }
}

namespace {
QString snapshotsFilePath() {
    return QDir::homePath() + QStringLiteral("/.api_tester/response_snapshots.json");
}

core::OrderedJson loadAllSnapshots() {
    QFile f(snapshotsFilePath());
    if (!f.open(QIODevice::ReadOnly)) return core::OrderedJson::object();
    try {
        auto j = core::OrderedJson::parse(f.readAll().toStdString());
        if (j.is_object()) return j;
    } catch (...) {}
    return core::OrderedJson::object();
}

void saveAllSnapshots(const core::OrderedJson& root) {
    QDir().mkpath(QDir::homePath() + QStringLiteral("/.api_tester"));
    QFile f(snapshotsFilePath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(root.dump(2).c_str());
    }
}
} // namespace

void ResponseViewer::setSnapshotKey(const QString& key) {
    m_snapshotKey = key.trimmed();
}

void ResponseViewer::pinCurrentSnapshot() {
    if (!m_hasResponse) return;
    const QString key = !m_snapshotKey.isEmpty() ? m_snapshotKey : m_response.sentUrl;
    if (key.isEmpty()) {
        Toast::warning(this, QStringLiteral("Send or save a request first to pin a snapshot."));
        return;
    }
    const QString defaultName = QStringLiteral("%1 %2 · %3")
        .arg(m_response.statusCode).arg(m_response.reason)
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("MMM d HH:mm")));
    bool ok = false;
    const QString name = dialogs::getText(this, QStringLiteral("Pin Response Snapshot"),
                                               QStringLiteral("Snapshot name:"), QLineEdit::Normal, defaultName, &ok).trimmed();
    if (!ok || name.isEmpty()) return;

    auto root = loadAllSnapshots();
    const std::string ks = key.toStdString();
    if (!root.contains(ks) || !root[ks].is_array()) root[ks] = core::OrderedJson::array();
    root[ks].push_back({
        {"name", name.toStdString()},
        {"status", m_response.statusCode},
        {"reason", m_response.reason.toStdString()},
        {"content_type", m_response.contentType.toStdString()},
        {"elapsed_ms", m_response.elapsedMs},
        {"body", (m_pretty.isEmpty() ? m_response.body : m_pretty).toStdString()},
        {"saved_at", QDateTime::currentDateTime().toString(Qt::ISODate).toStdString()},
    });
    saveAllSnapshots(root);
    emit snapshotsChanged();
    Toast::success(this, QStringLiteral("Pinned snapshot \"%1\".").arg(name));
}

void ResponseViewer::showSnapshotsMenu() {
    const QString key = !m_snapshotKey.isEmpty() ? m_snapshotKey : m_response.sentUrl;
    auto root = loadAllSnapshots();
    const std::string ks = key.toStdString();
    QMenu menu(this);
    if (key.isEmpty() || !root.contains(ks) || !root[ks].is_array() || root[ks].empty()) {
        auto* act = menu.addAction(QStringLiteral("(No pinned snapshots for this request)"));
        act->setEnabled(false);
        menu.exec(m_btnSnapshots->mapToGlobal(QPoint(0, m_btnSnapshots->height())));
        return;
    }

    const auto& arr = root[ks];
    for (size_t i = 0; i < arr.size(); ++i) {
        const auto& snap = arr[i];
        const QString name = core::jStr(snap, "name", QStringLiteral("Snapshot"));
        const QString body = core::jStr(snap, "body");
        const int status = core::jInt(snap, "status", 200);
        const QString reason = core::jStr(snap, "reason");
        const QString ct = core::jStr(snap, "content_type", QStringLiteral("application/json"));

        auto* sub = menu.addMenu(QStringLiteral("%1  (%2)").arg(name).arg(status));
        if (m_hasResponse) {
            sub->addAction(QStringLiteral("Diff current vs. this snapshot"), [this, name, body]() {
                const QString curLabel = QStringLiteral("Current (%1 %2 · %3 ms)")
                    .arg(m_response.statusCode).arg(m_response.reason).arg(m_response.elapsedMs, 0, 'f', 0);
                ResponseDiffDialog dlg(QStringLiteral("Snapshot: ") + name, body, curLabel, m_pretty, this, m_dark);
                dlg.exec();
            });
        }
        sub->addAction(QStringLiteral("View in response pane"), [this, name, body, status, reason, ct]() {
            core::ResponseData fake;
            fake.statusCode = status;
            fake.reason = reason.isEmpty() ? QStringLiteral("Snapshot") : reason;
            fake.contentType = ct;
            fake.body = body;
            fake.bodyBytes = body.toUtf8();
            fake.sizeBytes = fake.bodyBytes.size();
            showResponse(fake);
            Toast::info(this, QStringLiteral("Viewing snapshot \"%1\".").arg(name));
        });
        sub->addAction(QStringLiteral("Create Mock Route from Snapshot"), [this, name, body, status, ct]() {
            core::MockRoute route;
            route.method = QStringLiteral("GET");
            const QUrl u(m_response.sentUrl);
            route.path = u.path().isEmpty() ? QStringLiteral("/api/mock") : u.path();
            route.statusCode = status;
            route.contentType = ct;
            route.body = body;
            auto routes = core::MockServer::loadRoutes();
            routes.append(route);
            core::MockServer::saveRoutes(routes);
            Toast::success(this, QStringLiteral("Saved mock route %1 %2 from snapshot \"%3\".")
                .arg(route.method, route.path, name));
        });
        sub->addSeparator();
        sub->addAction(QStringLiteral("Delete snapshot"), [this, ks, i, name]() {
            auto r2 = loadAllSnapshots();
            if (r2.contains(ks) && r2[ks].is_array() && i < r2[ks].size()) {
                r2[ks].erase(r2[ks].begin() + static_cast<long>(i));
                saveAllSnapshots(r2);
                emit snapshotsChanged();
                Toast::info(this, QStringLiteral("Deleted snapshot \"%1\".").arg(name));
            }
        });
    }
    menu.exec(m_btnSnapshots->mapToGlobal(QPoint(0, m_btnSnapshots->height())));
}

void ResponseViewer::openDiffDialog() {
    if (!m_hasPrevResponse || !m_hasResponse) return;
    const QString curLabel = QStringLiteral("Current (%1 %2 · %3 ms)")
        .arg(m_response.statusCode).arg(m_response.reason).arg(m_response.elapsedMs, 0, 'f', 0);
    ResponseDiffDialog dlg(m_prevLabel, m_prevPretty, curLabel, m_pretty, this, m_dark);
    dlg.exec();
}

void ResponseViewer::saveToFile() {
    if (!m_hasResponse) return;
    const QString ct = m_response.contentType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
    QString ext = QStringLiteral(".txt");
    if (ct == QLatin1String("application/json")) ext = QStringLiteral(".json");
    else if (ct == QLatin1String("text/html")) ext = QStringLiteral(".html");
    else if (ct == QLatin1String("image/png")) ext = QStringLiteral(".png");
    else if (ct == QLatin1String("image/jpeg")) ext = QStringLiteral(".jpg");
    else if (ct == QLatin1String("application/pdf")) ext = QStringLiteral(".pdf");

    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save response"),
                                                      QDir::homePath() + QStringLiteral("/response") + ext);
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        dialogs::warning(this, QStringLiteral("Could not save"), f.errorString());
        return;
    }
    if (m_response.isBinary) f.write(m_response.bodyBytes);
    else f.write((m_pretty.isEmpty() ? m_response.body : m_pretty).toUtf8());
    Toast::success(this, QStringLiteral("Saved response to %1").arg(QFileInfo(path).fileName()));
}

} // namespace ui
