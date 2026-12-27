#include "ui/diff_dialog.hpp"
#include "core/models.hpp"
#include "ui/fluent_icons.hpp"
#include "ui/icon.hpp"
#include "ui/theme.hpp"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace ui {

namespace {

enum class OpKind { Equal, Delete, Insert, Modify };

struct DiffRow {
    OpKind kind = OpKind::Equal;
    int leftLine = -1;   // 1-based, -1 = gap
    int rightLine = -1;
    QString leftText;
    QString rightText;
};

// Space-trimmed prefix/suffix stripping + classic DP LCS with safe size guard
// Produces true aligned diffs so inserting a line at the top doesn't flag every line below!
QList<DiffRow> computeDiff(const QStringList& a, const QStringList& b) {
    const int n = a.size();
    const int m = b.size();

    // Trim common prefix & suffix for instant speed on large responses
    int pre = 0;
    while (pre < n && pre < m && a[pre] == b[pre]) ++pre;

    int suf = 0;
    while (suf < (n - pre) && suf < (m - pre) && a[n - 1 - suf] == b[m - 1 - suf]) ++suf;

    QList<DiffRow> rows;
    rows.reserve(std::max(n, m) + 16);

    for (int i = 0; i < pre; ++i) {
        rows.append({OpKind::Equal, i + 1, i + 1, a[i], b[i]});
    }

    const int nMid = n - pre - suf;
    const int mMid = m - pre - suf;

    if (nMid == 0 && mMid == 0) {
        // Identical
    } else if (nMid == 0) {
        for (int j = 0; j < mMid; ++j) {
            rows.append({OpKind::Insert, -1, pre + j + 1, {}, b[pre + j]});
        }
    } else if (mMid == 0) {
        for (int i = 0; i < nMid; ++i) {
            rows.append({OpKind::Delete, pre + i + 1, -1, a[pre + i], {}});
        }
    } else if (static_cast<qint64>(nMid) * mMid <= 2'500'000) {
        // Exact LCS DP table over the differing middle window
        const int W = mMid + 1;
        std::vector<int> dp((static_cast<size_t>(nMid) + 1) * W, 0);
        for (int i = nMid - 1; i >= 0; --i) {
            for (int j = mMid - 1; j >= 0; --j) {
                if (a[pre + i] == b[pre + j]) {
                    dp[i * W + j] = dp[(i + 1) * W + (j + 1)] + 1;
                } else {
                    dp[i * W + j] = std::max(dp[(i + 1) * W + j], dp[i * W + (j + 1)]);
                }
            }
        }

        // Backtrack & pair contiguous delete+insert hunks as side-by-side Modify rows
        int i = 0, j = 0;
        while (i < nMid || j < mMid) {
            if (i < nMid && j < mMid && a[pre + i] == b[pre + j]) {
                rows.append({OpKind::Equal, pre + i + 1, pre + j + 1, a[pre + i], b[pre + j]});
                ++i; ++j;
            } else {
                QList<int> dels, ins;
                while (i < nMid || j < mMid) {
                    if (i < nMid && j < mMid && a[pre + i] == b[pre + j]) break;
                    if (i < nMid && (j >= mMid || dp[(i + 1) * W + j] >= dp[i * W + (j + 1)])) {
                        dels.append(pre + i);
                        ++i;
                    } else if (j < mMid) {
                        ins.append(pre + j);
                        ++j;
                    }
                }
                const int paired = std::min(dels.size(), ins.size());
                for (int k = 0; k < paired; ++k) {
                    rows.append({OpKind::Modify, dels[k] + 1, ins[k] + 1, a[dels[k]], b[ins[k]]});
                }
                for (int k = paired; k < dels.size(); ++k) {
                    rows.append({OpKind::Delete, dels[k] + 1, -1, a[dels[k]], {}});
                }
                for (int k = paired; k < ins.size(); ++k) {
                    rows.append({OpKind::Insert, -1, ins[k] + 1, {}, b[ins[k]]});
                }
            }
        }
    } else {
        // Safety fallback for enormous differing regions (>2.5M cells)
        const int maxMid = std::max(nMid, mMid);
        for (int k = 0; k < maxMid; ++k) {
            const bool hl = k < nMid, hr = k < mMid;
            if (hl && hr) {
                rows.append({a[pre + k] == b[pre + k] ? OpKind::Equal : OpKind::Modify,
                             pre + k + 1, pre + k + 1, a[pre + k], b[pre + k]});
            } else if (hl) {
                rows.append({OpKind::Delete, pre + k + 1, -1, a[pre + k], {}});
            } else {
                rows.append({OpKind::Insert, -1, pre + k + 1, {}, b[pre + k]});
            }
        }
    }

    for (int k = 0; k < suf; ++k) {
        const int ai = n - suf + k;
        const int bi = m - suf + k;
        rows.append({OpKind::Equal, ai + 1, bi + 1, a[ai], b[bi]});
    }
    return rows;
}

// Finds changed span inside a pair of modified lines for inline highlight
void highlightInlineDiff(QTextCursor& curL, QTextCursor& curR,
                         int prefixOffset, const QString& lt, const QString& rt,
                         const QColor& hlDel, const QColor& hlAdd) {
    int p = 0;
    while (p < lt.size() && p < rt.size() && lt[p] == rt[p]) ++p;
    int s = 0;
    while (s < (lt.size() - p) && s < (rt.size() - p) && lt[lt.size() - 1 - s] == rt[rt.size() - 1 - s]) ++s;

    if (p < lt.size() - s) {
        QTextCharFormat f;
        f.setBackground(hlDel);
        curL.movePosition(QTextCursor::StartOfBlock);
        curL.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor, prefixOffset + p);
        curL.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, lt.size() - s - p);
        curL.mergeCharFormat(f);
    }
    if (p < rt.size() - s) {
        QTextCharFormat f;
        f.setBackground(hlAdd);
        curR.movePosition(QTextCursor::StartOfBlock);
        curR.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor, prefixOffset + p);
        curR.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, rt.size() - s - p);
        curR.mergeCharFormat(f);
    }
}

struct JsonDiffEntry {
    QString path;
    QString status; // Added | Removed | Modified | Type Changed
    QString leftVal;
    QString rightVal;
};

void computeJsonDiff(const core::OrderedJson& a, const core::OrderedJson& b,
                     const QString& path, QList<JsonDiffEntry>& out) {
    if (a == b) return;
    if (a.type() != b.type()) {
        out.append({path, QStringLiteral("Type Changed"),
                    QString::fromStdString(a.dump()), QString::fromStdString(b.dump())});
        return;
    }
    if (a.is_object()) {
        QSet<QString> keys;
        for (auto it = a.begin(); it != a.end(); ++it) keys.insert(QString::fromStdString(it.key()));
        for (auto it = b.begin(); it != b.end(); ++it) keys.insert(QString::fromStdString(it.key()));
        QStringList sortedKeys = keys.values();
        sortedKeys.sort();
        for (const QString& k : sortedKeys) {
            const std::string ks = k.toStdString();
            const QString childPath = path + QLatin1Char('.') + k;
            const bool inA = a.contains(ks);
            const bool inB = b.contains(ks);
            if (inA && !inB) {
                out.append({childPath, QStringLiteral("Removed"), QString::fromStdString(a.at(ks).dump()), {}});
            } else if (!inA && inB) {
                out.append({childPath, QStringLiteral("Added"), {}, QString::fromStdString(b.at(ks).dump())});
            } else {
                computeJsonDiff(a.at(ks), b.at(ks), childPath, out);
            }
        }
        return;
    }
    if (a.is_array()) {
        const size_t maxSz = std::max(a.size(), b.size());
        for (size_t i = 0; i < maxSz; ++i) {
            const QString childPath = path + QStringLiteral("[%1]").arg(i);
            if (i >= b.size()) {
                out.append({childPath, QStringLiteral("Removed"), QString::fromStdString(a[i].dump()), {}});
            } else if (i >= a.size()) {
                out.append({childPath, QStringLiteral("Added"), {}, QString::fromStdString(b[i].dump())});
            } else {
                computeJsonDiff(a[i], b[i], childPath, out);
            }
        }
        return;
    }
    out.append({path, QStringLiteral("Modified"),
                QString::fromStdString(a.dump()), QString::fromStdString(b.dump())});
}

} // namespace

ResponseDiffDialog::ResponseDiffDialog(const QString& leftLabel, const QString& leftText,
                                       const QString& rightLabel, const QString& rightText,
                                       QWidget* parent, bool dark)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("Compare Responses (LCS & JSON Semantic Diff)"));
    configureSubWindow(this, 1120, 700);
    theme::applyNativeWindowStyle(this, dark);

    const auto c = theme::colors(dark ? 1 : 0);
    auto* lay = new QVBoxLayout(this);
    lay->setSpacing(6);

    const QList<DiffRow> allRows = computeDiff(leftText.split(QLatin1Char('\n')), rightText.split(QLatin1Char('\n')));
    int added = 0, removed = 0, changed = 0;
    for (const auto& r : allRows) {
        if (r.kind == OpKind::Insert) ++added;
        else if (r.kind == OpKind::Delete) ++removed;
        else if (r.kind == OpKind::Modify) ++changed;
    }

    // Try semantic JSON parsing
    bool jsonOk = false;
    QList<JsonDiffEntry> jsonDiffs;
    try {
        const auto ja = core::OrderedJson::parse(leftText.toStdString());
        const auto jb = core::OrderedJson::parse(rightText.toStdString());
        computeJsonDiff(ja, jb, QStringLiteral("$"), jsonDiffs);
        jsonOk = true;
    } catch (...) {}

    auto* bar = new QHBoxLayout();
    auto* btnTextMode = new QPushButton(QStringLiteral("Text Diff (LCS)"), this);
    btnTextMode->setCheckable(true);
    btnTextMode->setChecked(true);
    auto* btnJsonMode = new QPushButton(QStringLiteral("JSON Semantic (%1)").arg(jsonOk ? QString::number(jsonDiffs.size()) : QStringLiteral("N/A")), this);
    btnJsonMode->setCheckable(true);
    btnJsonMode->setEnabled(jsonOk);
    bar->addWidget(btnTextMode);
    bar->addWidget(btnJsonMode);
    bar->addSpacing(10);

    auto* summary = new QLabel(
        QStringLiteral("%1 changed  ·  %2 added  ·  %3 removed").arg(changed).arg(added).arg(removed), this);
    summary->setProperty("tone", (changed + added + removed) ? QStringLiteral("warn") : QStringLiteral("ok"));
    summary->setStyleSheet(QStringLiteral("font-weight: 600;"));
    bar->addWidget(summary);
    bar->addStretch();

    auto* chkOnly = new QCheckBox(QStringLiteral("Only changes"), this);
    bar->addWidget(chkOnly);
    auto* btnPrev = new QPushButton(QStringLiteral("Prev change"), this);
    btnPrev->setIcon(fluentIcon(QStringLiteral("chevron-up"), dark, 13));
    auto* btnNext = new QPushButton(QStringLiteral("Next change"), this);
    btnNext->setIcon(fluentIcon(QStringLiteral("chevron-down"), dark, 13));
    bar->addWidget(btnPrev);
    bar->addWidget(btnNext);
    lay->addLayout(bar);

    auto* stack = new QStackedWidget(this);
    auto* splitter = new QSplitter(Qt::Horizontal, stack);
    auto makePane = [&](const QString& title) -> QPlainTextEdit* {
        auto* box = new QWidget(splitter);
        auto* vl = new QVBoxLayout(box);
        vl->setContentsMargins(0, 0, 0, 0);
        auto* lbl = new QLabel(title, box);
        lbl->setStyleSheet(QStringLiteral("font-weight: 600;"));
        vl->addWidget(lbl);
        auto* ed = new QPlainTextEdit(box);
        ed->setReadOnly(true);
        ed->setFont(theme::monoFont(9));
        ed->setLineWrapMode(QPlainTextEdit::NoWrap);
        vl->addWidget(ed, 1);
        return ed;
    };

    auto* edL = makePane(leftLabel);
    auto* edR = makePane(rightLabel);
    stack->addWidget(splitter);

    auto* jsonTree = new QTreeWidget(stack);
    jsonTree->setHeaderLabels({QStringLiteral("JSON Path"), QStringLiteral("Status"), leftLabel, rightLabel});
    jsonTree->setAlternatingRowColors(true);
    jsonTree->setFont(theme::monoFont(9));
    jsonTree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    jsonTree->header()->resizeSection(0, 260);
    jsonTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    jsonTree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    jsonTree->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    if (jsonOk) {
        if (jsonDiffs.isEmpty()) {
            auto* it = new QTreeWidgetItem(jsonTree, {QStringLiteral("$"), QStringLiteral("Identical"), QStringLiteral("No semantic differences (key order & whitespace ignored)"), {}});
            it->setForeground(1, QColor(c["ok"]));
        } else {
            for (const auto& d : jsonDiffs) {
                auto* it = new QTreeWidgetItem(jsonTree, {d.path, d.status, d.leftVal.left(400), d.rightVal.left(400)});
                QString col = c["warn"];
                if (d.status == QLatin1String("Added")) col = c["ok"];
                else if (d.status == QLatin1String("Removed")) col = c["error"];
                it->setForeground(1, QColor(col));
                it->setToolTip(2, d.leftVal.left(2000));
                it->setToolTip(3, d.rightVal.left(2000));
            }
        }
    }
    stack->addWidget(jsonTree);
    lay->addWidget(stack, 1);

    connect(btnTextMode, &QPushButton::clicked, this, [=]() {
        btnTextMode->setChecked(true);
        btnJsonMode->setChecked(false);
        stack->setCurrentIndex(0);
        chkOnly->setEnabled(true);
        btnPrev->setEnabled(true);
        btnNext->setEnabled(true);
        summary->setText(QStringLiteral("%1 changed  ·  %2 added  ·  %3 removed").arg(changed).arg(added).arg(removed));
    });
    connect(btnJsonMode, &QPushButton::clicked, this, [=]() {
        btnTextMode->setChecked(false);
        btnJsonMode->setChecked(true);
        stack->setCurrentIndex(1);
        chkOnly->setEnabled(false);
        btnPrev->setEnabled(false);
        btnNext->setEnabled(false);
        summary->setText(QStringLiteral("%1 semantic difference(s) (key order ignored)").arg(jsonDiffs.size()));
    });

    // Bidirectional synchronized vertical & horizontal scrollbars
    auto* syncGuard = new bool(false);
    connect(this, &QObject::destroyed, this, [syncGuard]() { delete syncGuard; });
    auto syncPair = [syncGuard](QScrollBar* a, QScrollBar* b) {
        QObject::connect(a, &QScrollBar::valueChanged, b, [syncGuard, b](int v) {
            if (*syncGuard) return;
            *syncGuard = true;
            b->setValue(v);
            *syncGuard = false;
        });
        QObject::connect(b, &QScrollBar::valueChanged, a, [syncGuard, a](int v) {
            if (*syncGuard) return;
            *syncGuard = true;
            a->setValue(v);
            *syncGuard = false;
        });
    };
    syncPair(edL->verticalScrollBar(), edR->verticalScrollBar());
    syncPair(edL->horizontalScrollBar(), edR->horizontalScrollBar());

    const QColor bgDel(dark ? QStringLiteral("#412226") : QStringLiteral("#fdeaea"));
    const QColor bgAdd(dark ? QStringLiteral("#1d3b2b") : QStringLiteral("#e7f8ee"));
    const QColor bgMod(dark ? QStringLiteral("#3a321a") : QStringLiteral("#fff7dc"));
    const QColor bgGap(dark ? QStringLiteral("#1d2026") : QStringLiteral("#eef0f3"));
    const QColor hlDel(dark ? QStringLiteral("#7a2e36") : QStringLiteral("#f9c3c3"));
    const QColor hlAdd(dark ? QStringLiteral("#256c47") : QStringLiteral("#b7eccd"));

    auto* changeBlocks = new QList<int>();
    auto* curChange = new int(-1);
    connect(this, &QObject::destroyed, this, [changeBlocks, curChange]() { delete changeBlocks; delete curChange; });

    auto renderRows = [=](bool onlyChanges) {
        edL->clear();
        edR->clear();
        changeBlocks->clear();
        *curChange = -1;

        QTextCursor curL(edL->document());
        QTextCursor curR(edR->document());
        curL.beginEditBlock();
        curR.beginEditBlock();

        bool first = true;
        int blockIdx = 0;
        for (int i = 0; i < allRows.size(); ++i) {
            const auto& r = allRows[i];
            if (onlyChanges && r.kind == OpKind::Equal) {
                // Keep 1 line of context around changes
                const bool nearPrev = (i > 0 && allRows[i - 1].kind != OpKind::Equal);
                const bool nearNext = (i + 1 < allRows.size() && allRows[i + 1].kind != OpKind::Equal);
                if (!nearPrev && !nearNext) continue;
            }

            QTextBlockFormat fL, fR;
            switch (r.kind) {
            case OpKind::Delete: fL.setBackground(bgDel); fR.setBackground(bgGap); break;
            case OpKind::Insert: fL.setBackground(bgGap); fR.setBackground(bgAdd); break;
            case OpKind::Modify: fL.setBackground(bgMod); fR.setBackground(bgMod); break;
            case OpKind::Equal:  break;
            }
            if (r.kind != OpKind::Equal) changeBlocks->append(blockIdx);

            if (!first) { curL.insertBlock(fL); curR.insertBlock(fR); }
            else { curL.setBlockFormat(fL); curR.setBlockFormat(fR); first = false; }

            const QString lnL = r.leftLine > 0 ? QStringLiteral("%1").arg(r.leftLine, 4) : QStringLiteral("    ");
            const QString lnR = r.rightLine > 0 ? QStringLiteral("%1").arg(r.rightLine, 4) : QStringLiteral("    ");
            const QString pfxL = lnL + QStringLiteral(" | ");
            const QString pfxR = lnR + QStringLiteral(" | ");
            curL.insertText(pfxL + r.leftText);
            curR.insertText(pfxR + r.rightText);

            if (r.kind == OpKind::Modify) {
                highlightInlineDiff(curL, curR, pfxL.size(), r.leftText, r.rightText, hlDel, hlAdd);
            }
            ++blockIdx;
        }
        curL.endEditBlock();
        curR.endEditBlock();
        btnPrev->setEnabled(!changeBlocks->isEmpty());
        btnNext->setEnabled(!changeBlocks->isEmpty());
    };

    auto jump = [=](int step) {
        if (changeBlocks->isEmpty()) return;
        *curChange = (*curChange + step + changeBlocks->size()) % changeBlocks->size();
        const int targetBlock = (*changeBlocks)[*curChange];
        QTextBlock blkL = edL->document()->findBlockByNumber(targetBlock);
        QTextBlock blkR = edR->document()->findBlockByNumber(targetBlock);
        if (blkL.isValid()) {
            QTextCursor cL(blkL);
            edL->setTextCursor(cL);
            edL->centerCursor();
        }
        if (blkR.isValid()) {
            QTextCursor cR(blkR);
            edR->setTextCursor(cR);
        }
    };

    connect(chkOnly, &QCheckBox::toggled, this, renderRows);
    connect(btnNext, &QPushButton::clicked, this, [jump]() { jump(1); });
    connect(btnPrev, &QPushButton::clicked, this, [jump]() { jump(-1); });

    renderRows(false);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(btns);
}

} // namespace ui
