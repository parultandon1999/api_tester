#include "ui/env_dialog.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"
#include "ui/validators.hpp"
#include "ui/dialogs.hpp"

#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>

namespace ui {

EnvironmentDialog::EnvironmentDialog(const QList<core::Environment>& environments,
                                     const QList<core::KeyValue>& globals,
                                     QWidget* parent, bool dark, bool singleCollectionMode)
    : QDialog(parent), m_environments(environments), m_globals(globals) {
    setWindowTitle(QStringLiteral("Environments & Variables"));
    configureSubWindow(this, 920, 560);
    theme::applyNativeWindowStyle(this, theme::isDark());

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(10);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    auto* left = new QWidget(splitter);
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(4);
    lv->addWidget(new QLabel(QStringLiteral("Environments"), left));

    m_list = new QListWidget(left);
    connect(m_list, &QListWidget::currentRowChanged, this, &EnvironmentDialog::onSelect);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) { renameEnv(); });
    lv->addWidget(m_list, 1);

    auto* row = new QHBoxLayout();
    row->setSpacing(4);
    auto mkBtn = [&](const QString& iconName, const QString& tip, auto fn) {
        auto* b = new QPushButton(left);
        b->setObjectName(QStringLiteral("flat"));
        b->setIcon(fluentIcon(iconName, dark, 15));
        b->setToolTip(tip);
        b->setFixedSize(30, 28);
        connect(b, &QPushButton::clicked, this, fn);
        row->addWidget(b);
    };
    mkBtn(QStringLiteral("plus"), QStringLiteral("New environment"), [this]() { addEnv(); });
    mkBtn(QStringLiteral("copy"), QStringLiteral("Duplicate"), [this]() { duplicateEnv(); });
    mkBtn(QStringLiteral("sliders"), QStringLiteral("Rename"), [this]() { renameEnv(); });
    mkBtn(QStringLiteral("minus"), QStringLiteral("Delete"), [this]() { deleteEnv(); });
    row->addStretch(1);
    lv->addLayout(row);

    auto* io = new QHBoxLayout();
    io->setSpacing(4);
    auto* bImp = new QPushButton(QStringLiteral("Import…"), left);
    connect(bImp, &QPushButton::clicked, this, &EnvironmentDialog::importEnv);
    io->addWidget(bImp);
    auto* bExp = new QPushButton(QStringLiteral("Export…"), left);
    connect(bExp, &QPushButton::clicked, this, &EnvironmentDialog::exportEnv);
    io->addWidget(bExp);
    lv->addLayout(io);

    auto* right = new QWidget(splitter);
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(4);

    m_lblTitle = new QLabel(QStringLiteral("Variables"), right);
    m_lblTitle->setStyleSheet(QStringLiteral("font-weight: 600;"));
    rv->addWidget(m_lblTitle);

    auto* hint = new QLabel(QStringLiteral(
        "Use anywhere as {{name}}. Precedence: globals < collection < environment < runtime (set by scripts). Toggle Secret to mask values."), right);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: %1;").arg(theme::colors(dark ? 1 : 0)["text_dim"]));
    rv->addWidget(hint);

    m_table = new KeyValueTable({QStringLiteral("Variable"), QStringLiteral("Value"), QStringLiteral("Description")},
                                right, false, true, dark);
    connect(m_table, &KeyValueTable::changed, this, &EnvironmentDialog::saveCurrent);
    rv->addWidget(m_table, 1);

    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setSizes({240, 680});
    lay->addWidget(splitter, 1);

    if (singleCollectionMode) {
        left->setVisible(false);
    }

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(btns, &QDialogButtonBox::accepted, this, [this]() { saveCurrent(); accept(); });
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(btns);

    refreshList(singleCollectionMode ? 1 : 0);
}

void EnvironmentDialog::refreshList(int select) {
    m_list->blockSignals(true);
    m_list->clear();
    m_list->addItem(QStringLiteral("★  Globals"));
    for (const auto& e : m_environments) m_list->addItem(e.name);
    m_list->blockSignals(false);
    const int row = qBound(0, select, m_list->count() - 1);
    m_list->setCurrentRow(row);
    onSelect(row);
}

void EnvironmentDialog::onSelect(int row) {
    m_globalsMode = (row == 0);
    if (m_globalsMode) {
        m_currentIndex = -1;
        m_lblTitle->setText(QStringLiteral("Global variables"));
        m_table->setItems(m_globals);
        return;
    }
    const int idx = row - 1;
    if (idx >= 0 && idx < m_environments.size()) {
        m_currentIndex = idx;
        m_lblTitle->setText(QStringLiteral("Variables — ") + m_environments[idx].name);
        m_table->setItems(m_environments[idx].variables);
    } else {
        m_currentIndex = -1;
        m_table->clearRows();
    }
}

void EnvironmentDialog::saveCurrent() {
    const auto items = m_table->items();
    QStringList badNames;
    for (const auto& kv : items) {
        if (!kv.enabled || kv.key.trimmed().isEmpty()) continue;
        const auto r = validate::varName(kv.key);
        if (!r.valid) badNames << r.message;
    }
    if (!badNames.isEmpty()) {
        m_lblTitle->setToolTip(badNames.join(QLatin1Char('\n')));
        validate::setFieldValid(m_table, validate::Result::fail(badNames.join(QLatin1Char('\n'))));
    } else {
        m_lblTitle->setToolTip(QString());
        validate::setFieldValid(m_table, validate::Result::ok());
    }
    if (m_globalsMode) m_globals = items;
    else if (m_currentIndex >= 0 && m_currentIndex < m_environments.size()) {
        m_environments[m_currentIndex].variables = items;
    }
}

void EnvironmentDialog::addEnv() {
    bool ok = false;
    const QString name = dialogs::getText(this, QStringLiteral("New environment"), QStringLiteral("Name:"), QLineEdit::Normal, QStringLiteral("New Environment"), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    core::Environment env;
    env.name = name;
    m_environments.append(env);
    refreshList(m_environments.size());
}

void EnvironmentDialog::duplicateEnv() {
    if (m_currentIndex < 0 || m_currentIndex >= m_environments.size()) return;
    core::Environment copy = m_environments[m_currentIndex];
    copy.id = core::newId();
    copy.name += QStringLiteral(" copy");
    copy.isActive = false;
    m_environments.append(copy);
    refreshList(m_environments.size());
}

void EnvironmentDialog::renameEnv() {
    if (m_currentIndex < 0 || m_currentIndex >= m_environments.size()) return;
    bool ok = false;
    const QString name = dialogs::getText(this, QStringLiteral("Rename"), QStringLiteral("Name:"), QLineEdit::Normal, m_environments[m_currentIndex].name, &ok).trimmed();
    if (ok && !name.isEmpty()) {
        m_environments[m_currentIndex].name = name;
        refreshList(m_currentIndex + 1);
    }
}

void EnvironmentDialog::deleteEnv() {
    if (m_currentIndex < 0 || m_currentIndex >= m_environments.size()) return;
    const auto& e = m_environments[m_currentIndex];
    if (dialogs::question(this, QStringLiteral("Delete environment"),
                              QStringLiteral("Delete \"%1\" and its %2 variable(s)?").arg(e.name).arg(e.variables.size())) != QMessageBox::Yes) return;
    m_environments.removeAt(m_currentIndex);
    refreshList(qMax(0, m_currentIndex));
}

void EnvironmentDialog::importEnv() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import environment"), {}, QStringLiteral("JSON files (*.json);;All files (*)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    try {
        auto data = core::OrderedJson::parse(f.readAll().toStdString());
        core::Environment env;
        env.name = core::jStr(data, "name", QFileInfo(path).baseName());
        auto raw = data.contains("values") ? data["values"] : (data.contains("variables") ? data["variables"] : core::OrderedJson::array());
        if (raw.is_array()) {
            for (const auto& v : raw) {
                const QString k = core::jStr(v, "key");
                if (!k.isEmpty()) {
                    env.variables.append({k, core::jStr(v, "value"), core::jBool(v, "enabled", true),
                                          core::jStr(v, "description"), QStringLiteral("text"),
                                          core::jStr(v, "type") == QLatin1String("secret")});
                }
            }
        }
        m_environments.append(env);
        refreshList(m_environments.size());
    } catch (const std::exception& e) {
        dialogs::warning(this, QStringLiteral("Import failed"), QString::fromUtf8(e.what()));
    }
}

void EnvironmentDialog::exportEnv() {
    saveCurrent();
    QString name;
    QList<core::KeyValue> vars;
    if (m_globalsMode) { name = QStringLiteral("globals"); vars = m_globals; }
    else if (m_currentIndex >= 0 && m_currentIndex < m_environments.size()) {
        name = m_environments[m_currentIndex].name;
        vars = m_environments[m_currentIndex].variables;
    } else return;

    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export environment"),
                                                      name.toLower().replace(QLatin1Char(' '), QLatin1Char('_')) + QStringLiteral(".postman_environment.json"),
                                                      QStringLiteral("JSON files (*.json)"));
    if (path.isEmpty()) return;
    core::OrderedJson values = core::OrderedJson::array();
    for (const auto& v : vars) {
        values.push_back({{"key", v.key.toStdString()}, {"value", v.value.toStdString()},
                          {"enabled", v.enabled}, {"type", v.secret ? "secret" : "default"}});
    }
    core::OrderedJson payload{
        {"id", core::newId().toStdString()},
        {"name", name.toStdString()},
        {"values", values},
        {"_postman_variable_scope", m_globalsMode ? "globals" : "environment"},
    };
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(payload.dump(2).c_str());
}

} // namespace ui
