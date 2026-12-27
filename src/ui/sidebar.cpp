#include "ui/sidebar.hpp"
#include "core/codegen.hpp"
#include "core/importers.hpp"
#include "core/runner.hpp"
#include "ui/env_dialog.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"
#include "ui/dialogs.hpp"

#include <QAbstractItemView>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

namespace ui {

namespace {
constexpr int kRoleKind = Qt::UserRole;       // "collection" | "folder" | "request"
constexpr int kRoleId = Qt::UserRole + 1;     // object id
constexpr int kRoleColId = Qt::UserRole + 2;  // owning collection id
}

Sidebar::Sidebar(QWidget* parent, bool dark)
    : QWidget(parent), m_dark(dark) {
    setObjectName(QStringLiteral("sidebarPane"));
    setAttribute(Qt::WA_StyledBackground, true);
    setMinimumWidth(180);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // Hidden backend combo so existing env signals & API stay intact while the visible combo lives in the top header
    m_cmbEnv = new QComboBox(this);
    m_cmbEnv->setVisible(false);
    connect(m_cmbEnv, qOverload<int>(&QComboBox::currentIndexChanged), this, &Sidebar::onEnvIndex);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->tabBar()->hide(); // Switched via the Postman-style left activity rail
    m_tabs->addTab(buildCollectionsPage(), QStringLiteral("Collections"));
    m_tabs->addTab(buildHistoryPage(), QStringLiteral("History"));
    lay->addWidget(m_tabs, 1);

    // Postman-style collapsible bottom accordion sections in Sidebar
    auto* accWrap = new QWidget(this);
    accWrap->setObjectName(QStringLiteral("sidebarAccordion"));
    auto* accLay = new QVBoxLayout(accWrap);
    accLay->setContentsMargins(0, 0, 0, 0);
    accLay->setSpacing(0);

    auto mkAccBtn = [&](const QString& text) {
        auto* b = new QPushButton(text, accWrap);
        b->setObjectName(QStringLiteral("sidebarAccBtn"));
        b->setFixedHeight(28);
        return b;
    };

    auto* btnAccEnv = mkAccBtn(QStringLiteral("▸  ENVIRONMENTS"));
    m_accEnvBody = new QWidget(accWrap);
    auto* envBodyLay = new QVBoxLayout(m_accEnvBody);
    envBodyLay->setContentsMargins(6, 4, 6, 4);
    envBodyLay->setSpacing(2);
    m_accEnvList = new QListWidget(m_accEnvBody);
    m_accEnvList->setMaximumHeight(120);
    connect(m_accEnvList, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        if (it) selectEnvironmentIndex(it->data(Qt::UserRole).toInt());
    });
    connect(m_accEnvList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) { emit editEnvironments(); });
    envBodyLay->addWidget(m_accEnvList);
    auto* btnManageEnv = new QPushButton(QStringLiteral("Manage environments…"), m_accEnvBody);
    btnManageEnv->setFixedHeight(22);
    connect(btnManageEnv, &QPushButton::clicked, this, &Sidebar::editEnvironments);
    envBodyLay->addWidget(btnManageEnv);
    m_accEnvBody->setVisible(false);
    btnAccEnv->setIcon(QIcon(QStringLiteral(":/icons/arrow_right_%1.png").arg(m_dark ? QStringLiteral("dark") : QStringLiteral("light"))));
    btnAccEnv->setIconSize(QSize(10, 10));
    btnAccEnv->setText(QStringLiteral("  ENVIRONMENTS"));
    connect(btnAccEnv, &QPushButton::clicked, this, [this, btnAccEnv]() {
        const bool vis = !m_accEnvBody->isVisible();
        m_accEnvBody->setVisible(vis);
        btnAccEnv->setIcon(QIcon(QStringLiteral(":/icons/%1_%2.png")
            .arg(vis ? QStringLiteral("arrow_down") : QStringLiteral("arrow_right"),
                 m_dark ? QStringLiteral("dark") : QStringLiteral("light"))));
    });
    accLay->addWidget(btnAccEnv);
    accLay->addWidget(m_accEnvBody);

    m_btnAccMock = mkAccBtn(QStringLiteral("●  MOCK SERVER  (stopped)"));
    connect(m_btnAccMock, &QPushButton::clicked, this, &Sidebar::openMockServerRequested);
    accLay->addWidget(m_btnAccMock);

    m_btnAccTrash = mkAccBtn(QStringLiteral("🗑  TRASH"));
    m_btnAccTrash->setText(QStringLiteral("TRASH  (0)"));
    connect(m_btnAccTrash, &QPushButton::clicked, this, &Sidebar::openTrashRequested);
    accLay->addWidget(m_btnAccTrash);
    lay->addWidget(accWrap);
}

QWidget* Sidebar::buildCollectionsPage() {
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(8, 6, 8, 6);
    v->setSpacing(6);

    auto* hdr = new QWidget(page);
    hdr->setObjectName(QStringLiteral("sidebarHeader"));
    hdr->setFixedHeight(32);
    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(2, 0, 0, 4);
    hl->setSpacing(4);
    auto* title = new QLabel(QStringLiteral("COLLECTIONS"), hdr);
    title->setObjectName(QStringLiteral("sidebarTitle"));
    hl->addWidget(title);
    hl->addStretch();

    auto mkIconAction = [&](const QString& iconName, const QString& tip, auto fn) {
        auto* b = new QPushButton(hdr);
        b->setObjectName(QStringLiteral("flat"));
        b->setIcon(fluentIcon(iconName, m_dark, 14));
        b->setIconSize(QSize(14, 14));
        b->setFixedSize(26, 26);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, fn);
        hl->addWidget(b);
        m_hdrIconBtns.append({b, iconName});
    };
    mkIconAction(QStringLiteral("plus"), QStringLiteral("New collection"), [this]() { newCollection(); });
    mkIconAction(QStringLiteral("download"), QStringLiteral("Import collection (Ctrl+I)"), [this]() { emit importRequested(); });
    mkIconAction(QStringLiteral("popout"), QStringLiteral("Export collection"), [this]() { emit exportRequested(selectedCollectionId()); });
    v->addWidget(hdr);

    m_txtSearch = new QLineEdit(page);
    m_txtSearch->setFixedHeight(28);
    m_txtSearch->setPlaceholderText(QStringLiteral("Filter collections…"));
    m_txtSearch->setClearButtonEnabled(true);
    connect(m_txtSearch, &QLineEdit::textChanged, this, &Sidebar::filterTree);
    v->addWidget(m_txtSearch);

    m_tree = new QTreeWidget(page);
    m_tree->setHeaderHidden(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setExpandsOnDoubleClick(false);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &Sidebar::treeMenu);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const QString kind = item->data(0, kRoleKind).toString();
        const QString cid = item->data(0, kRoleColId).toString();
        const QString rid = item->data(0, kRoleId).toString();
        if (kind == QLatin1String("request") || kind == QLatin1String("example")) {
            if (auto* col = findCol(cid)) {
                if (auto* req = col->findRequestById(rid)) emit openRequest(*req, cid);
            }
        } else {
            item->setExpanded(!item->isExpanded());
        }
    });
    connect(m_tree->model(), &QAbstractItemModel::rowsMoved, this, [this]() { rebuildFromTree(); });
    v->addWidget(m_tree, 1);

    m_lblCount = new QLabel(page);
    m_lblCount->setStyleSheet(QStringLiteral("color: %1;").arg(theme::colors(m_dark ? 1 : 0)["text_dim"]));
    v->addWidget(m_lblCount);
    return page;
}

QWidget* Sidebar::buildHistoryPage() {
    auto* page = new QWidget();
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(8, 6, 8, 6);
    v->setSpacing(6);

    auto* hdr = new QWidget(page);
    hdr->setObjectName(QStringLiteral("sidebarHeader"));
    hdr->setFixedHeight(32);
    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(2, 0, 0, 4);
    auto* title = new QLabel(QStringLiteral("HISTORY"), hdr);
    title->setObjectName(QStringLiteral("sidebarTitle"));
    hl->addWidget(title);
    hl->addStretch();
    v->addWidget(hdr);

    m_txtHistSearch = new QLineEdit(page);
    m_txtHistSearch->setFixedHeight(28);
    m_txtHistSearch->setPlaceholderText(QStringLiteral("Filter history…"));
    m_txtHistSearch->setClearButtonEnabled(true);
    connect(m_txtHistSearch, &QLineEdit::textChanged, this, &Sidebar::filterHistory);
    v->addWidget(m_txtHistSearch);

    auto* filterRow = new QHBoxLayout();
    filterRow->setSpacing(4);
    m_cmbHistMethod = new QComboBox(page);
    m_cmbHistMethod->addItems({QStringLiteral("All methods"), QStringLiteral("GET"), QStringLiteral("POST"),
                               QStringLiteral("PUT"), QStringLiteral("PATCH"), QStringLiteral("DELETE")});
    connect(m_cmbHistMethod, &QComboBox::currentTextChanged, this, &Sidebar::filterHistory);
    filterRow->addWidget(m_cmbHistMethod, 1);

    m_cmbHistStatus = new QComboBox(page);
    m_cmbHistStatus->addItems({QStringLiteral("All status"), QStringLiteral("2xx"), QStringLiteral("3xx"),
                               QStringLiteral("4xx"), QStringLiteral("5xx"), QStringLiteral("ERR")});
    connect(m_cmbHistStatus, &QComboBox::currentTextChanged, this, &Sidebar::filterHistory);
    filterRow->addWidget(m_cmbHistStatus, 1);
    v->addLayout(filterRow);

    m_listHistory = new QListWidget(page);
    m_listHistory->setFont(theme::monoFont(8));
    m_listHistory->setUniformItemSizes(true);
    m_listHistory->setContextMenuPolicy(Qt::CustomContextMenu);
    // Custom delegate renders color-coded HTTP method badges + URL + right-aligned status pill
    class HistoryDelegate final : public QStyledItemDelegate {
    public:
        explicit HistoryDelegate(bool* darkPtr, const QList<core::HistoryEntry>* hist, QObject* parent = nullptr)
            : QStyledItemDelegate(parent), m_dark(darkPtr), m_hist(hist) {}
        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
            return QSize(220, 28);
        }
        void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
            p->save();
            p->setRenderHint(QPainter::Antialiasing, true);
            const bool dark = m_dark && *m_dark;
            const auto c = theme::colors(dark ? 1 : 0);
            if (option.state & QStyle::State_Selected) p->fillRect(option.rect, QColor(c["accent_soft"]));
            else if (option.state & QStyle::State_MouseOver) p->fillRect(option.rect, QColor(c["surface_raised"]));

            const int hi = index.data(Qt::UserRole).toInt();
            if (!m_hist || hi < 0 || hi >= m_hist->size()) { p->restore(); return; }
            const auto& e = (*m_hist)[hi];
            const QRect r = option.rect.adjusted(6, 3, -6, -3);

            // Method badge
            const QString method = e.method.toUpper();
            const QColor mc(theme::methodColor(method, dark));
            QColor mbg = mc; mbg.setAlpha(dark ? 42 : 28);
            const QRect mr(r.left(), r.top() + 2, 46, r.height() - 4);
            p->setPen(Qt::NoPen);
            p->setBrush(mbg);
            p->drawRoundedRect(mr, 3, 3);
            QFont mf = theme::uiFont(7);
            mf.setBold(true);
            p->setFont(mf);
            p->setPen(mc);
            p->drawText(mr, Qt::AlignCenter, method.left(6));

            // Right-aligned status badge
            const QString statTxt = e.error.isEmpty() ? QString::number(e.statusCode) : QStringLiteral("ERR");
            const QColor sc(e.error.isEmpty() ? theme::statusColor(e.statusCode, dark) : c["error"]);
            const int sw = 34;
            const QRect sr(r.right() - sw, r.top() + 2, sw, r.height() - 4);
            QFont sf = theme::monoFont(7);
            sf.setBold(true);
            p->setFont(sf);
            p->setPen(sc);
            p->drawText(sr, Qt::AlignVCenter | Qt::AlignRight, statTxt);

            // URL / name in middle
            const int tx = mr.right() + 7;
            const QRect tr(tx, r.top(), qMax(10, sr.left() - tx - 4), r.height());
            QString label = e.url;
            if (label.startsWith(QLatin1String("http://"))) label.remove(0, 7);
            if (label.startsWith(QLatin1String("https://"))) label.remove(0, 8);
            if (label.isEmpty()) label = e.name;
            p->setFont(theme::uiFont(8));
            p->setPen(QColor(c["text"]));
            p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft,
                        p->fontMetrics().elidedText(label, Qt::ElideRight, tr.width()));
            p->restore();
        }
    private:
        bool* m_dark = nullptr;
        const QList<core::HistoryEntry>* m_hist = nullptr;
    };
    m_listHistory->setItemDelegate(new HistoryDelegate(&m_dark, &m_history, m_listHistory));
    connect(m_listHistory, &QWidget::customContextMenuRequested, this, &Sidebar::historyMenu);
    connect(m_listHistory, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        const int idx = item->data(Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_history.size()) emit openHistory(m_history[idx]);
    });
    v->addWidget(m_listHistory, 1);

    auto* row = new QHBoxLayout();
    m_lblHistCount = new QLabel(page);
    m_lblHistCount->setStyleSheet(QStringLiteral("color: %1;").arg(theme::colors(m_dark ? 1 : 0)["text_dim"]));
    row->addWidget(m_lblHistCount, 1);
    auto* btnClear = new QPushButton(QStringLiteral("Clear"), page);
    connect(btnClear, &QPushButton::clicked, this, &Sidebar::clearHistoryRequested);
    row->addWidget(btnClear);
    v->addLayout(row);
    return page;
}

core::Collection* Sidebar::findCol(const QString& colId) {
    for (auto& c : m_collections) if (c.id == colId) return &c;
    return nullptr;
}

QString Sidebar::selectedCollectionId() const {
    auto* it = m_tree->currentItem();
    if (!it) return m_collections.isEmpty() ? QString() : m_collections.first().id;
    return it->data(0, kRoleColId).toString();
}

void Sidebar::setCollections(const QList<core::Collection>& collections) {
    m_collections = collections;
    refreshTree();
}

void Sidebar::refreshTree() {
    QSet<QString> expanded;
    std::function<void(QTreeWidgetItem*)> grab = [&](QTreeWidgetItem* n) {
        if (n->isExpanded()) expanded.insert(n->data(0, kRoleId).toString());
        for (int i = 0; i < n->childCount(); ++i) grab(n->child(i));
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) grab(m_tree->topLevelItem(i));

    m_tree->blockSignals(true);
    m_tree->clear();
    for (const auto& col : m_collections) {
        auto* node = new QTreeWidgetItem(m_tree, {col.name});
        QFont f = node->font(0); f.setBold(true); node->setFont(0, f);
        node->setData(0, kRoleKind, QStringLiteral("collection"));
        node->setData(0, kRoleId, col.id);
        node->setData(0, kRoleColId, col.id);
        node->setFlags((node->flags() | Qt::ItemIsDropEnabled) & ~Qt::ItemIsDragEnabled);
        addChildren(node, col.folders, col.requests, col.id);
        node->setExpanded(expanded.isEmpty() || expanded.contains(col.id));
    }
    m_tree->blockSignals(false);
    updateCount();
    filterTree(m_txtSearch->text());
}

void Sidebar::addChildren(QTreeWidgetItem* node, const QList<core::Folder>& folders,
                          const QList<core::RequestItem>& requests, const QString& colId) {
    for (const auto& fld : folders) {
        auto* child = new QTreeWidgetItem(node, {fld.name});
        QFont f = child->font(0); f.setBold(true); child->setFont(0, f);
        child->setData(0, kRoleKind, QStringLiteral("folder"));
        child->setData(0, kRoleId, fld.id);
        child->setData(0, kRoleColId, colId);
        child->setFlags(child->flags() | Qt::ItemIsDropEnabled | Qt::ItemIsDragEnabled);
        addChildren(child, fld.folders, fld.requests, colId);
    }
    // Load saved response snapshots so Examples appear nested under matching requests!
    core::OrderedJson snaps = core::OrderedJson::object();
    {
        QFile sf(QDir::homePath() + QStringLiteral("/.api_tester/response_snapshots.json"));
        if (sf.open(QIODevice::ReadOnly)) {
            try { snaps = core::OrderedJson::parse(sf.readAll().toStdString()); } catch (...) {}
        }
    }
    for (const auto& req : requests) {
        QString shortM = req.method.toUpper();
        if (shortM == QLatin1String("DELETE")) shortM = QStringLiteral("DEL");
        else if (shortM == QLatin1String("OPTIONS")) shortM = QStringLiteral("OPT");
        else if (shortM == QLatin1String("PATCH")) shortM = QStringLiteral("PAT");
        auto* child = new QTreeWidgetItem(node, {shortM.leftJustified(4) + QStringLiteral("  ") + req.name});
        QFont rf = theme::uiFont(9);
        child->setFont(0, rf);
        child->setData(0, kRoleKind, QStringLiteral("request"));
        child->setData(0, kRoleId, req.id);
        child->setData(0, kRoleColId, colId);
        child->setForeground(0, QColor(theme::methodColor(req.method, m_dark)));
        child->setToolTip(0, req.method + QLatin1Char(' ') + (req.url.isEmpty() ? req.name : req.url));
        child->setFlags((child->flags() | Qt::ItemIsDragEnabled) & ~Qt::ItemIsDropEnabled);

        const std::string key = req.id.toStdString();
        if (snaps.is_object() && snaps.contains(key) && snaps[key].is_array()) {
            for (const auto& sn : snaps[key]) {
                const QString snName = core::jStr(sn, "name", QStringLiteral("Example"));
                const int code = core::jInt(sn, "status", 200);
                auto* exItem = new QTreeWidgetItem(child, {QStringLiteral("EX  %1 (%2)").arg(snName).arg(code)});
                QFont ef = theme::uiFont(8);
                exItem->setFont(0, ef);
                exItem->setData(0, kRoleKind, QStringLiteral("example"));
                exItem->setData(0, kRoleId, req.id);
                exItem->setData(0, kRoleColId, colId);
                exItem->setForeground(0, QColor(theme::colors(m_dark ? 1 : 0)["text_dim"]));
                exItem->setToolTip(0, QStringLiteral("Saved example response for %1").arg(req.name));
                exItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            }
        }
    }
}

void Sidebar::updateCount() {
    int total = 0;
    for (const auto& c : m_collections) total += c.requestCount();
    m_lblCount->setText(QStringLiteral("%1 collection(s) · %2 request(s)").arg(m_collections.size()).arg(total));
}

void Sidebar::filterTree(const QString& text) {
    const QString needle = text.trimmed().toLower();
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) filterItem(m_tree->topLevelItem(i), needle);
}

bool Sidebar::filterItem(QTreeWidgetItem* item, const QString& needle) {
    const bool match = needle.isEmpty() || item->text(0).toLower().contains(needle) || item->toolTip(0).toLower().contains(needle);
    bool childMatch = false;
    for (int i = 0; i < item->childCount(); ++i) if (filterItem(item->child(i), needle)) childMatch = true;
    const bool vis = match || childMatch;
    item->setHidden(!vis);
    if (!needle.isEmpty() && childMatch) item->setExpanded(true);
    return vis;
}

core::Collection* Sidebar::newCollection() {
    bool ok = false;
    const QString name = dialogs::getText(this, QStringLiteral("New collection"), QStringLiteral("Name:"), QLineEdit::Normal, QStringLiteral("New Collection"), &ok).trimmed();
    if (!ok || name.isEmpty()) return nullptr;
    core::Collection col;
    col.name = name;
    m_collections.append(col);
    refreshTree();
    emit collectionsChanged();
    return &m_collections.last();
}

void Sidebar::treeMenu(const QPoint& pos) {
    auto* item = m_tree->itemAt(pos);
    QMenu menu(this);
    if (!item) {
        menu.addAction(QStringLiteral("New collection"), [this]() { newCollection(); });
        menu.addAction(QStringLiteral("Import…"), this, &Sidebar::importRequested);
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
        return;
    }
    m_tree->setCurrentItem(item);
    const QString kind = item->data(0, kRoleKind).toString();
    const QString id = item->data(0, kRoleId).toString();
    const QString colId = item->data(0, kRoleColId).toString();
    auto* col = findCol(colId);
    if (!col) return;

    if (kind == QLatin1String("request")) {
        auto* req = col->findRequestById(id);
        if (!req) return;
        menu.addAction(QStringLiteral("Open"), [this, r = *req, colId]() { emit openRequest(r, colId); });
        menu.addAction(QStringLiteral("Rename…"), [this, req]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("Rename"), QStringLiteral("Name:"), QLineEdit::Normal, req->name, &ok).trimmed();
            if (ok && !n.isEmpty()) { req->name = n; req->updated = core::nowEpochSeconds(); refreshTree(); emit collectionsChanged(); }
        });
        menu.addAction(QStringLiteral("Duplicate"), [this, col, r = *req]() {
            col->requests.append(r.clone());
            refreshTree();
            emit collectionsChanged();
        });
        menu.addAction(QStringLiteral("Copy as cURL"), [this, r = *req, col]() {
            core::VariableResolver res(activeEnvMap(), core::kvToMap(col->variables));
            QGuiApplication::clipboard()->setText(core::generateCurl(core::itemToRequestData(r, res)));
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Move to Trash"), [this, col, id, nm = req->name]() {
            if (auto* reqPtr = col->findRequestById(id)) {
                core::TrashItem ti;
                ti.kind = QStringLiteral("request");
                ti.name = nm;
                ti.collectionId = col->id;
                ti.collectionName = col->name;
                ti.payload = reqPtr->toJson();
                emit itemTrashed(ti);
            }
            col->removeRequestById(id);
            refreshTree();
            emit collectionsChanged();
        });
    } else if (kind == QLatin1String("folder")) {
        auto* fld = col->findFolderById(id);
        if (!fld) return;
        menu.addAction(QStringLiteral("Overview / Edit folder…"), [this, colId, id]() { emit openCollectionOverview(colId, id); });
        menu.addSeparator();
        menu.addAction(QStringLiteral("New request here"), [this, fld, colId]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("New request"), QStringLiteral("Name:"), QLineEdit::Normal, QStringLiteral("New Request"), &ok).trimmed();
            if (!ok || n.isEmpty()) return;
            core::RequestItem r; r.name = n;
            fld->requests.append(r);
            refreshTree(); emit collectionsChanged(); emit openRequest(r, colId);
        });
        menu.addAction(QStringLiteral("New sub-folder"), [this, fld]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("New folder"), QStringLiteral("Name:"), QLineEdit::Normal, QStringLiteral("New Folder"), &ok).trimmed();
            if (!ok || n.isEmpty()) return;
            core::Folder f; f.name = n;
            fld->folders.append(f);
            refreshTree(); emit collectionsChanged();
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Run this folder"), [this, fld, col]() {
            QList<core::RequestItem> list;
            fld->collectRequests(list);
            emit runRequested(fld->name, list, core::kvToMap(col->variables));
        });
        menu.addAction(QStringLiteral("Export folder…"), [this, fld]() {
            core::Collection wrapped;
            wrapped.name = fld->name;
            wrapped.folders = fld->folders;
            wrapped.requests = fld->requests;
            const QString defName = fld->name.toLower().replace(QLatin1Char(' '), QLatin1Char('_')) + QStringLiteral(".postman_collection.json");
            const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export folder"), defName,
                                                              QStringLiteral("Postman v2.1 (*.json)"));
            if (path.isEmpty()) return;
            QFile f(path);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(core::exportPostman({wrapped}).dump(2).c_str());
            } else {
                dialogs::warning(this, QStringLiteral("Export failed"), f.errorString());
            }
        });
        menu.addAction(QStringLiteral("Rename…"), [this, fld]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("Rename"), QStringLiteral("Name:"), QLineEdit::Normal, fld->name, &ok).trimmed();
            if (ok && !n.isEmpty()) { fld->name = n; refreshTree(); emit collectionsChanged(); }
        });
        menu.addAction(QStringLiteral("Move to Trash"), [this, col, id, nm = fld->name]() {
            if (auto* fPtr = col->findFolderById(id)) {
                core::TrashItem ti;
                ti.kind = QStringLiteral("folder");
                ti.name = nm;
                ti.collectionId = col->id;
                ti.collectionName = col->name;
                ti.payload = fPtr->toJson();
                emit itemTrashed(ti);
            }
            col->removeFolderById(id);
            refreshTree();
            emit collectionsChanged();
        });
    } else {
        menu.addAction(QStringLiteral("Overview / Edit collection…"), [this, colId]() { emit openCollectionOverview(colId, QString()); });
        menu.addSeparator();
        menu.addAction(QStringLiteral("New request"), [this, col, colId]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("New request"), QStringLiteral("Name:"), QLineEdit::Normal, QStringLiteral("New Request"), &ok).trimmed();
            if (!ok || n.isEmpty()) return;
            core::RequestItem r; r.name = n;
            col->requests.append(r);
            refreshTree(); emit collectionsChanged(); emit openRequest(r, colId);
        });
        menu.addAction(QStringLiteral("New folder"), [this, col]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("New folder"), QStringLiteral("Name:"), QLineEdit::Normal, QStringLiteral("New Folder"), &ok).trimmed();
            if (!ok || n.isEmpty()) return;
            core::Folder f; f.name = n;
            col->folders.append(f);
            refreshTree(); emit collectionsChanged();
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Run collection"), [this, col]() {
            QList<core::RequestItem> list;
            col->collectRequests(list);
            emit runRequested(col->name, list, core::kvToMap(col->variables));
        });
        menu.addAction(QStringLiteral("Edit collection variables…"), [this, col]() {
            core::Environment proxy;
            proxy.id = col->id;
            proxy.name = col->name;
            proxy.variables = col->variables;
            EnvironmentDialog dlg({proxy}, {}, this, m_dark, true);
            dlg.setWindowTitle(QStringLiteral("Collection variables — ") + col->name);
            if (dlg.exec() == QDialog::Accepted && !dlg.environments().isEmpty()) {
                col->variables = dlg.environments().first().variables;
                emit collectionsChanged();
            }
        });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Rename…"), [this, col]() {
            bool ok = false;
            const QString n = dialogs::getText(this, QStringLiteral("Rename"), QStringLiteral("Name:"), QLineEdit::Normal, col->name, &ok).trimmed();
            if (ok && !n.isEmpty()) { col->name = n; refreshTree(); emit collectionsChanged(); }
        });
        menu.addAction(QStringLiteral("Duplicate"), [this, col]() {
            core::Collection copy = *col;
            copy.id = core::newId();
            copy.name += QStringLiteral(" copy");
            m_collections.append(copy);
            refreshTree(); emit collectionsChanged();
        });
        menu.addAction(QStringLiteral("Export…"), [this, colId]() { emit exportRequested(colId); });
        menu.addAction(QStringLiteral("Export docs (HTML / Markdown)…"), [this, colId]() { emit exportDocsRequested(colId); });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Move to Trash"), [this, colId, nm = col->name]() {
            for (int i = 0; i < m_collections.size(); ++i) {
                if (m_collections[i].id == colId) {
                    core::TrashItem ti;
                    ti.kind = QStringLiteral("collection");
                    ti.name = nm;
                    ti.collectionId = colId;
                    ti.collectionName = nm;
                    ti.payload = m_collections[i].toJson();
                    emit itemTrashed(ti);
                    m_collections.removeAt(i);
                    break;
                }
            }
            refreshTree(); emit collectionsChanged();
        });
    }
    menu.addSeparator();
    menu.addAction(QStringLiteral("Expand all"), m_tree, &QTreeWidget::expandAll);
    menu.addAction(QStringLiteral("Collapse all"), m_tree, &QTreeWidget::collapseAll);
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void Sidebar::rebuildFromTree() {
    // Index existing folders/requests by ID to preserve full data during drag-drop
    QMap<QString, core::Folder> allFolders;
    QMap<QString, core::RequestItem> allReqs;
    std::function<void(const QList<core::Folder>&, const QList<core::RequestItem>&)> idx =
        [&](const QList<core::Folder>& fs, const QList<core::RequestItem>& rs) {
            for (const auto& r : rs) allReqs.insert(r.id, r);
            for (const auto& f : fs) {
                core::Folder bare; bare.id = f.id; bare.name = f.name;
                allFolders.insert(f.id, bare);
                idx(f.folders, f.requests);
            }
        };
    for (const auto& c : m_collections) idx(c.folders, c.requests);

    // Collect every seen ID so a bad drop (e.g. item dropped at root level) never deletes data
    QSet<QString> seenFolders, seenReqs;
    std::function<void(QTreeWidgetItem*, QList<core::Folder>&, QList<core::RequestItem>&, const QString&, QSet<QString>&)> build =
        [&](QTreeWidgetItem* node, QList<core::Folder>& fs, QList<core::RequestItem>& rs, const QString& colId, QSet<QString>& ancestors) {
            for (int i = 0; i < node->childCount(); ++i) {
                auto* ch = node->child(i);
                const QString k = ch->data(0, kRoleKind).toString();
                const QString id = ch->data(0, kRoleId).toString();
                ch->setData(0, kRoleColId, colId);
                if (k == QLatin1String("folder") && allFolders.contains(id) && !ancestors.contains(id)) {
                    core::Folder f = allFolders[id];
                    seenFolders.insert(id);
                    ancestors.insert(id);
                    build(ch, f.folders, f.requests, colId, ancestors);
                    ancestors.remove(id);
                    fs.append(f);
                } else if (k == QLatin1String("request") && allReqs.contains(id)) {
                    seenReqs.insert(id);
                    rs.append(allReqs[id]);
                }
            }
        };

    // Snapshot before clearing so we can roll back if anything disappeared unexpectedly
    const auto backup = m_collections;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        auto* top = m_tree->topLevelItem(i);
        if (auto* col = findCol(top->data(0, kRoleId).toString())) {
            col->folders.clear();
            col->requests.clear();
            QSet<QString> ancestors;
            build(top, col->folders, col->requests, col->id, ancestors);
        }
    }
    if (seenFolders.size() != allFolders.size() || seenReqs.size() != allReqs.size()) {
        // Restore safely if Qt dropped an item outside a collection
        m_collections = backup;
    }
    refreshTree();
    emit collectionsChanged();
}

void Sidebar::setEnvironments(const QList<core::Environment>& envs) {
    m_environments = envs;
    const QString prev = m_cmbEnv->currentText();
    m_cmbEnv->blockSignals(true);
    m_cmbEnv->clear();
    m_cmbEnv->addItem(QStringLiteral("No environment"));
    for (const auto& e : m_environments) m_cmbEnv->addItem(e.name);
    int idx = m_cmbEnv->findText(prev);
    if (idx < 0) {
        idx = 0;
        for (int i = 0; i < m_environments.size(); ++i) {
            if (m_environments[i].isActive) { idx = i + 1; break; }
        }
    }
    m_cmbEnv->setCurrentIndex(idx);
    m_cmbEnv->blockSignals(false);
    if (m_accEnvList) {
        m_accEnvList->clear();
        auto* noneItem = new QListWidgetItem(QStringLiteral("No environment"), m_accEnvList);
        noneItem->setData(Qt::UserRole, 0);
        for (int i = 0; i < m_environments.size(); ++i) {
            auto* it = new QListWidgetItem(m_environments[i].name, m_accEnvList);
            it->setData(Qt::UserRole, i + 1);
        }
        m_accEnvList->setCurrentRow(qBound(0, idx, m_accEnvList->count() - 1));
    }
    onEnvIndex(idx);
}

void Sidebar::onEnvIndex(int index) {
    for (int i = 0; i < m_environments.size(); ++i) {
        m_environments[i].isActive = (i == index - 1);
    }
    if (m_accEnvList && index >= 0 && index < m_accEnvList->count()) {
        m_accEnvList->setCurrentRow(index);
    }
    auto* env = activeEnvironment();
    emit envChanged(env ? env->name : QString());
}

void Sidebar::setMockServerState(bool running, quint16 port) {
    m_mockRunning = running;
    m_mockPort = port;
    if (!m_btnAccMock) return;
    const auto c = theme::colors(m_dark ? 1 : 0);
    m_btnAccMock->setText(running
        ? QStringLiteral("●  MOCK SERVER  (:%1)").arg(port)
        : QStringLiteral("●  MOCK SERVER  (stopped)"));
    m_btnAccMock->setStyleSheet(running
        ? QStringLiteral("color: %1;").arg(c["ok"])
        : QString());
}

void Sidebar::setTrashCount(int count) {
    if (!m_btnAccTrash) return;
    m_btnAccTrash->setText(QStringLiteral("TRASH  (%1)").arg(count));
}

core::Environment* Sidebar::activeEnvironment() {
    const int idx = m_cmbEnv->currentIndex() - 1;
    if (idx >= 0 && idx < m_environments.size()) return &m_environments[idx];
    return nullptr;
}

QMap<QString, QString> Sidebar::activeEnvMap() const {
    const int idx = m_cmbEnv->currentIndex() - 1;
    if (idx >= 0 && idx < m_environments.size()) return m_environments[idx].asMap();
    return {};
}

void Sidebar::updateEnvironment(const QMap<QString, QString>& values) {
    auto* env = activeEnvironment();
    if (!env) return;
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) env->set(it.key(), it.value());
}

void Sidebar::setHistory(const QList<core::HistoryEntry>& history) {
    m_history = history;
    refreshHistory();
}

void Sidebar::prependHistory(const core::HistoryEntry& entry) {
    m_history.prepend(entry);
    refreshHistory();
}

void Sidebar::refreshHistory() {
    m_listHistory->clear();
    const auto c = theme::colors(m_dark ? 1 : 0);
    for (int i = 0; i < m_history.size(); ++i) {
        const auto& e = m_history[i];
        auto* item = new QListWidgetItem(e.label(), m_listHistory);
        item->setData(Qt::UserRole, i);
        const QString col = e.error.isEmpty() ? theme::statusColor(e.statusCode, m_dark) : c["error"];
        item->setForeground(QColor(col));
        item->setToolTip(QStringLiteral("%1 %2\n%3 · %4 ms · %5 bytes")
            .arg(e.method, e.url, e.error.isEmpty() ? QString::number(e.statusCode) : e.error)
            .arg(e.elapsedMs, 0, 'f', 0).arg(e.sizeBytes));
    }
    filterHistory();
}

void Sidebar::filterHistory() {
    const QString needle = m_txtHistSearch->text().trimmed().toLower();
    const QString meth = m_cmbHistMethod->currentText();
    const QString stat = m_cmbHistStatus->currentText();
    int shown = 0;
    for (int i = 0; i < m_listHistory->count(); ++i) {
        auto* item = m_listHistory->item(i);
        const auto& e = m_history[item->data(Qt::UserRole).toInt()];
        bool hide = false;
        if (!needle.isEmpty() && !item->text().toLower().contains(needle)) hide = true;
        if (meth != QLatin1String("All methods") && e.method.compare(meth, Qt::CaseInsensitive) != 0) hide = true;
        if (stat == QLatin1String("2xx") && !(e.statusCode >= 200 && e.statusCode < 300)) hide = true;
        if (stat == QLatin1String("3xx") && !(e.statusCode >= 300 && e.statusCode < 400)) hide = true;
        if (stat == QLatin1String("4xx") && !(e.statusCode >= 400 && e.statusCode < 500)) hide = true;
        if (stat == QLatin1String("5xx") && !(e.statusCode >= 500 && e.statusCode < 600)) hide = true;
        if (stat == QLatin1String("ERR") && e.error.isEmpty()) hide = true;
        item->setHidden(hide);
        if (!hide) ++shown;
    }
    m_lblHistCount->setText(QStringLiteral("%1 of %2 entr(ies)").arg(shown).arg(m_history.size()));
}

void Sidebar::historyMenu(const QPoint& pos) {
    auto* item = m_listHistory->itemAt(pos);
    QMenu menu(this);
    if (item) {
        const auto& e = m_history[item->data(Qt::UserRole).toInt()];
        menu.addAction(QStringLiteral("Open in new tab"), [this, e]() { emit openHistory(e); });
        menu.addAction(QStringLiteral("Copy URL"), [url = e.url]() { QGuiApplication::clipboard()->setText(url); });
        menu.addSeparator();
    }
    menu.addAction(QStringLiteral("Clear history"), this, &Sidebar::clearHistoryRequested);
    menu.exec(m_listHistory->viewport()->mapToGlobal(pos));
}

void Sidebar::setDark(bool dark) {
    m_dark = dark;
    const QString dim = theme::colors(dark ? 1 : 0)["text_dim"];
    m_lblCount->setStyleSheet(QStringLiteral("color: %1;").arg(dim));
    m_lblHistCount->setStyleSheet(QStringLiteral("color: %1;").arg(dim));
    for (const auto& [btn, iconName] : m_hdrIconBtns) {
        if (btn) btn->setIcon(fluentIcon(iconName, dark, 14));
    }
    setMockServerState(m_mockRunning, m_mockPort);
    refreshTree();
    refreshHistory();
}

void Sidebar::focusSearch() {
    m_tabs->setCurrentIndex(0);
    m_txtSearch->setFocus();
    m_txtSearch->selectAll();
}

void Sidebar::showTab(int index) {
    if (m_tabs && index >= 0 && index < m_tabs->count()) {
        m_tabs->setCurrentIndex(index);
    }
}

void Sidebar::selectEnvironmentIndex(int index) {
    if (m_cmbEnv && index >= 0 && index < m_cmbEnv->count()) {
        m_cmbEnv->setCurrentIndex(index);
    }
}

QStringList Sidebar::environmentNames() const {
    QStringList out;
    if (!m_cmbEnv) return out;
    for (int i = 0; i < m_cmbEnv->count(); ++i) out << m_cmbEnv->itemText(i);
    return out;
}

int Sidebar::activeEnvironmentIndex() const {
    return m_cmbEnv ? m_cmbEnv->currentIndex() : 0;
}

} // namespace ui
