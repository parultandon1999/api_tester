#include "ui/editor.hpp"
#include "ui/theme.hpp"

#include <QAbstractItemView>
#include <QCompleter>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QStringListModel>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextOption>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>

namespace ui {

namespace {

QTextCharFormat makeFmt(const QString& hex, bool bold = false, bool italic = false) {
    QTextCharFormat f;
    f.setForeground(QColor(hex));
    if (bold) f.setFontWeight(QFont::Bold);
    f.setFontItalic(italic);
    return f;
}

class LineNumbersWidget : public QWidget {
public:
    explicit LineNumbersWidget(CodeEditor* ed) : QWidget(ed), m_ed(ed) {}
    QSize sizeHint() const override { return QSize(m_ed->lineNumberWidth(), 0); }

protected:
    void paintEvent(QPaintEvent* event) override { m_ed->paintLineNumbers(event); }

private:
    CodeEditor* m_ed;
};

} // namespace

// ---------------------------------------------------------------------------
// Highlighters
// ---------------------------------------------------------------------------
JsonHighlighter::JsonHighlighter(QTextDocument* doc, bool dark)
    : QSyntaxHighlighter(doc) {
    setDark(dark);
}

void JsonHighlighter::setDark(bool dark) {
    const auto c = theme::colors(dark ? 1 : 0);
    m_key = makeFmt(c["syn_key"]);
    m_str = makeFmt(c["syn_str"]);
    m_num = makeFmt(c["syn_num"]);
    m_kw = makeFmt(c["syn_kw"], true);
    m_punct = makeFmt(c["syn_punct"]);
    m_var = makeFmt(c["accent"], true);
    rehighlight();
}

void JsonHighlighter::highlightBlock(const QString& text) {
    static const QRegularExpression reNum(QStringLiteral(R"(-?\d+(\.\d+)?([eE][+-]?\d+)?)"));
    static const QRegularExpression reKw(QStringLiteral(R"((true|false|null)\b)"));
    static const QRegularExpression reVar(QStringLiteral(R"(\{\{[^}]{1,80}\}\})"));

    int i = 0;
    const int n = text.size();
    while (i < n) {
        const QChar ch = text[i];
        if (ch == QLatin1Char('"')) {
            int j = i + 1;
            while (j < n) {
                if (text[j] == QLatin1Char('\\')) { j += 2; continue; }
                if (text[j] == QLatin1Char('"')) break;
                ++j;
            }
            const int end = std::min(j + 1, n);
            int k = end;
            while (k < n && (text[k] == QLatin1Char(' ') || text[k] == QLatin1Char('\t'))) ++k;
            const bool isKey = (k < n && text[k] == QLatin1Char(':'));
            setFormat(i, end - i, isKey ? m_key : m_str);
            i = end;
            continue;
        }
        if (ch.isDigit() || (ch == QLatin1Char('-') && i + 1 < n && text[i + 1].isDigit())) {
            auto m = reNum.match(text, i, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
            if (m.hasMatch()) {
                setFormat(i, m.capturedLength(), m_num);
                i += m.capturedLength();
                continue;
            }
        }
        if (ch == QLatin1Char('t') || ch == QLatin1Char('f') || ch == QLatin1Char('n')) {
            auto m = reKw.match(text, i, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
            if (m.hasMatch()) {
                setFormat(i, m.capturedLength(), m_kw);
                i += m.capturedLength();
                continue;
            }
        }
        if (ch == QLatin1Char('{') || ch == QLatin1Char('}') || ch == QLatin1Char('[') ||
            ch == QLatin1Char(']') || ch == QLatin1Char(',') || ch == QLatin1Char(':')) {
            setFormat(i, 1, m_punct);
        }
        ++i;
    }

    auto vit = reVar.globalMatch(text);
    while (vit.hasNext()) {
        auto m = vit.next();
        setFormat(m.capturedStart(), m.capturedLength(), m_var);
    }
}

ScriptHighlighter::ScriptHighlighter(QTextDocument* doc, bool dark)
    : QSyntaxHighlighter(doc) {
    setDark(dark);
}

void ScriptHighlighter::setDark(bool dark) {
    const auto c = theme::colors(dark ? 1 : 0);
    m_rules.clear();
    const auto kw = makeFmt(c["syn_kw"], true);
    m_rules.append({QRegularExpression(QStringLiteral(R"(\b(const|let|var|function|return|if|else|for|while|do|switch|case|break|continue|try|catch|finally|throw|new|typeof|instanceof|true|false|null|undefined|async|await|import|from|export|class|def|and|or|not|in|is|None|True|False)\b)")), kw});
    m_rules.append({QRegularExpression(QStringLiteral(R"(\b(pm|response|request|environment|globals|console|CryptoJS|data|Math|JSON|Date|String|Number|Array|Object)\b)")), makeFmt(c["syn_key"], true)});
    m_rules.append({QRegularExpression(QStringLiteral(R"(\b(test|expect|log|uuid|btoa|atob|set|get|unset|addHeader|removeHeader|to|have|be|status|equal|eql|below|above|include|property)\b)")), makeFmt(c["syn_tag"])});
    m_rules.append({QRegularExpression(QStringLiteral(R"(\b-?\d+(\.\d+)?\b)")), makeFmt(c["syn_num"])});
    m_rules.append({QRegularExpression(QStringLiteral(R"('[^'\\]*(?:\\.[^'\\]*)*'|"[^"\\]*(?:\\.[^"\\]*)*")")), makeFmt(c["syn_str"])});
    m_rules.append({QRegularExpression(QStringLiteral(R"(//[^\n]*|#[^\n]*)")), makeFmt(c["syn_comment"], false, true)});
    rehighlight();
}

void ScriptHighlighter::highlightBlock(const QString& text) {
    for (const auto& rule : m_rules) {
        auto it = rule.re.globalMatch(text);
        while (it.hasNext()) {
            auto m = it.next();
            setFormat(m.capturedStart(), m.capturedLength(), rule.fmt);
        }
    }
}

XmlHighlighter::XmlHighlighter(QTextDocument* doc, bool dark)
    : QSyntaxHighlighter(doc) {
    setDark(dark);
}

void XmlHighlighter::setDark(bool dark) {
    const auto c = theme::colors(dark ? 1 : 0);
    m_rules.clear();
    m_rules.append({QRegularExpression(QStringLiteral(R"(</?[\w:.-]+)")), makeFmt(c["syn_tag"], true)});
    m_rules.append({QRegularExpression(QStringLiteral(R"(\b[\w:.-]+(?=\=))")), makeFmt(c["syn_attr"])});
    m_rules.append({QRegularExpression(QStringLiteral(R"("[^"]*"|'[^']*')")), makeFmt(c["syn_str"])});
    m_rules.append({QRegularExpression(QStringLiteral(R"(<!--.*?-->)")), makeFmt(c["syn_comment"], false, true)});
    m_rules.append({QRegularExpression(QStringLiteral(R"(/?>)")), makeFmt(c["syn_punct"])});
    rehighlight();
}

void XmlHighlighter::highlightBlock(const QString& text) {
    for (const auto& rule : m_rules) {
        auto it = rule.re.globalMatch(text);
        while (it.hasNext()) {
            auto m = it.next();
            setFormat(m.capturedStart(), m.capturedLength(), rule.fmt);
        }
    }
}

// ---------------------------------------------------------------------------
// CodeEditor
// ---------------------------------------------------------------------------
CodeEditor::CodeEditor(const QString& language, QWidget* parent, bool dark, int fontSize)
    : QPlainTextEdit(parent), m_dark(dark), m_language(language) {
    setFont(theme::monoFont(fontSize));
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setWordWrapMode(QTextOption::NoWrap);
    setTabWidth(2);

    m_gutter = new LineNumbersWidget(this);
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this](int) { updateGutterWidth(); });
    connect(this, &QPlainTextEdit::updateRequest, this, &CodeEditor::updateGutter);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::highlightCurrentLine);

    setLanguage(language);
    updateGutterWidth();
    highlightCurrentLine();
}

void CodeEditor::setLanguage(const QString& language) {
    m_language = language.toLower();
    if (m_highlighter) {
        m_highlighter->setDocument(nullptr);
        delete m_highlighter;
        m_highlighter = nullptr;
    }
    if (m_language == QLatin1String("json")) {
        m_highlighter = new JsonHighlighter(document(), m_dark);
    } else if (m_language == QLatin1String("javascript") || m_language == QLatin1String("python") ||
               m_language == QLatin1String("graphql") || m_language == QLatin1String("bash")) {
        m_highlighter = new ScriptHighlighter(document(), m_dark);
    } else if (m_language == QLatin1String("xml") || m_language == QLatin1String("html")) {
        m_highlighter = new XmlHighlighter(document(), m_dark);
    }
    updateCompletionList();
}

void CodeEditor::setDark(bool dark) {
    m_dark = dark;
    if (auto* j = qobject_cast<JsonHighlighter*>(m_highlighter)) j->setDark(dark);
    else if (auto* s = qobject_cast<ScriptHighlighter*>(m_highlighter)) s->setDark(dark);
    else if (auto* x = qobject_cast<XmlHighlighter*>(m_highlighter)) x->setDark(dark);
    highlightCurrentLine();
    if (m_gutter) m_gutter->update();
}

void CodeEditor::setShowNumbers(bool on) {
    m_showNumbers = on;
    if (m_gutter) m_gutter->setVisible(on);
    updateGutterWidth();
}

void CodeEditor::setWordWrap(bool on) {
    setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    setWordWrapMode(on ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
}

void CodeEditor::setTabWidth(int spaces) {
    m_tabWidth = std::clamp(spaces, 1, 8);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * m_tabWidth);
}

void CodeEditor::setAutoPairs(bool on) {
    m_autoPairs = on;
}

void CodeEditor::setFontSize(int size, const QString& family) {
    setFont(theme::monoFont(size, family));
    setTabWidth(m_tabWidth);
    updateGutterWidth();
}

void CodeEditor::setVariableResolver(std::function<QString(const QString&)> resolver) {
    m_varResolver = std::move(resolver);
}

void CodeEditor::setVariableNames(const QStringList& names) {
    m_varNames = names;
    m_varNames.removeDuplicates();
    m_varNames.sort(Qt::CaseInsensitive);
    updateCompletionList();
}

void CodeEditor::setExtraCompletions(const QStringList& items) {
    m_extraCompletions = items;
    m_extraCompletions.removeDuplicates();
    m_extraCompletions.sort(Qt::CaseInsensitive);
    updateCompletionList();
}

void CodeEditor::ensureCompleter() {
    if (m_completer) return;
    m_compModel = new QStringListModel(this);
    m_completer = new QCompleter(m_compModel, this);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setFilterMode(Qt::MatchContains);
    connect(m_completer, QOverload<const QString&>::of(&QCompleter::activated),
            this, &CodeEditor::insertCompletion);
}

void CodeEditor::updateCompletionList() {
    // Built dynamically based on cursor context ({{var}} vs JS pm.* vs GraphQL vs extra completions)
}

QString CodeEditor::completionPrefix(bool* isVarMode) const {
    const QTextCursor tc = textCursor();
    const QString line = tc.block().text().left(tc.positionInBlock());
    const int open = line.lastIndexOf(QStringLiteral("{{"));
    if (open >= 0 && line.indexOf(QStringLiteral("}}"), open) < 0) {
        if (isVarMode) *isVarMode = true;
        return line.mid(open + 2).trimmed();
    }
    if (isVarMode) *isVarMode = false;
    static const QRegularExpression reTok(QStringLiteral(R"(([A-Za-z_][A-Za-z0-9_.]*)$)"));
    const auto m = reTok.match(line);
    return m.hasMatch() ? m.captured(1) : QString();
}

void CodeEditor::triggerCompletion(bool force) {
    if (isReadOnly()) return;
    bool varMode = false;
    const QString prefix = completionPrefix(&varMode);

    QStringList pool;
    if (varMode) {
        pool = m_varNames;
    } else if (m_language == QLatin1String("javascript") || m_language == QLatin1String("js")) {
        static const QStringList kPmApi = {
            QStringLiteral("pm.test"), QStringLiteral("pm.expect"), QStringLiteral("pm.log"),
            QStringLiteral("pm.sendRequest"), QStringLiteral("pm.request.method"),
            QStringLiteral("pm.request.url"), QStringLiteral("pm.request.body"),
            QStringLiteral("pm.request.headers"), QStringLiteral("pm.request.addHeader"),
            QStringLiteral("pm.request.removeHeader"),
            QStringLiteral("pm.response.code"), QStringLiteral("pm.response.status"),
            QStringLiteral("pm.response.responseTime"), QStringLiteral("pm.response.size"),
            QStringLiteral("pm.response.text()"), QStringLiteral("pm.response.json()"),
            QStringLiteral("pm.response.header"), QStringLiteral("pm.response.headers"),
            QStringLiteral("pm.response.cookies.get"), QStringLiteral("pm.response.cookies.has"),
            QStringLiteral("pm.response.to.have.status"), QStringLiteral("pm.response.to.have.header"),
            QStringLiteral("pm.response.to.have.jsonSchema"),
            QStringLiteral("pm.response.to.be.ok"), QStringLiteral("pm.response.to.be.json"),
            QStringLiteral("pm.environment.get"), QStringLiteral("pm.environment.set"),
            QStringLiteral("pm.environment.unset"), QStringLiteral("pm.environment.has"),
            QStringLiteral("pm.environment.clear"), QStringLiteral("pm.environment.toObject"),
            QStringLiteral("pm.globals.get"), QStringLiteral("pm.globals.set"),
            QStringLiteral("pm.globals.unset"), QStringLiteral("pm.globals.has"),
            QStringLiteral("pm.globals.clear"), QStringLiteral("pm.globals.toObject"),
            QStringLiteral("pm.cookies.get"), QStringLiteral("pm.cookies.set"),
            QStringLiteral("pm.cookies.upsert"), QStringLiteral("pm.cookies.has"),
            QStringLiteral("pm.cookies.remove"), QStringLiteral("pm.cookies.clear"),
            QStringLiteral("pm.cookies.all"), QStringLiteral("pm.cookies.toObject"),
            QStringLiteral("pm.iterationData.get"), QStringLiteral("pm.iterationData.has"),
            QStringLiteral("pm.info.requestName"), QStringLiteral("pm.info.requestId"),
            QStringLiteral("pm.info.eventName"), QStringLiteral("pm.info.iteration"),
            QStringLiteral("pm.info.iterationCount"),
            QStringLiteral("pm.visualizer.set"), QStringLiteral("pm.visualizer.clear"),
            QStringLiteral("CryptoJS.SHA256"), QStringLiteral("CryptoJS.SHA1"),
            QStringLiteral("CryptoJS.MD5"), QStringLiteral("CryptoJS.HmacSHA256"),
            QStringLiteral("require"), QStringLiteral("console.log"),
            QStringLiteral("btoa"), QStringLiteral("atob"), QStringLiteral("uuid()"),
            QStringLiteral("JSON.parse"), QStringLiteral("JSON.stringify"),
        };
        pool = kPmApi;
        pool.append(m_extraCompletions);
    } else if (m_language == QLatin1String("graphql")) {
        static const QStringList kGql = {
            QStringLiteral("query"), QStringLiteral("mutation"), QStringLiteral("subscription"),
            QStringLiteral("fragment"), QStringLiteral("on"), QStringLiteral("true"),
            QStringLiteral("false"), QStringLiteral("null"), QStringLiteral("ID"),
            QStringLiteral("String"), QStringLiteral("Int"), QStringLiteral("Float"),
            QStringLiteral("Boolean"), QStringLiteral("__schema"), QStringLiteral("__type"),
        };
        pool = kGql;
        pool.append(m_extraCompletions);
    } else {
        pool = m_extraCompletions;
        if (force && pool.isEmpty()) pool = m_varNames;
    }

    if (pool.isEmpty()) return;
    if (!force && !varMode) {
        const bool dotTrigger = prefix.contains(QLatin1Char('.')) && prefix.size() >= 3;
        if (!dotTrigger && prefix.size() < 2) {
            if (m_completer && m_completer->popup()) m_completer->popup()->hide();
            return;
        }
    }

    ensureCompleter();
    pool.removeDuplicates();
    m_compModel->setStringList(pool);
    m_completer->setCompletionPrefix(prefix);
    if (m_completer->completionCount() == 0) {
        if (m_completer->popup()) m_completer->popup()->hide();
        return;
    }
    if (m_completer->completionCount() == 1 && m_completer->currentCompletion() == prefix && !force) {
        if (m_completer->popup()) m_completer->popup()->hide();
        return;
    }

    QRect cr = cursorRect();
    cr.setWidth(qMax(240, m_completer->popup()->sizeHintForColumn(0) + 32));
    m_completer->complete(cr);
}

void CodeEditor::insertCompletion(const QString& completion) {
    bool varMode = false;
    const QString prefix = completionPrefix(&varMode);
    QTextCursor tc = textCursor();
    if (varMode) {
        const QString line = tc.block().text().left(tc.positionInBlock());
        const int open = line.lastIndexOf(QStringLiteral("{{"));
        if (open >= 0) {
            const int del = tc.positionInBlock() - open;
            tc.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, del);
        }
        tc.insertText(QStringLiteral("{{") + completion + QStringLiteral("}}"));
    } else {
        tc.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, prefix.size());
        tc.insertText(completion);
    }
    setTextCursor(tc);
}

bool CodeEditor::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip && m_varResolver) {
        auto* he = static_cast<QHelpEvent*>(e);
        const QTextCursor cur = cursorForPosition(he->pos());
        const QString line = cur.block().text();
        const int col = cur.positionInBlock();
        static const QRegularExpression reVar(QStringLiteral(R"(\{\{[^}]{1,80}\}\})"));
        auto it = reVar.globalMatch(line);
        while (it.hasNext()) {
            const auto m = it.next();
            if (col >= m.capturedStart() && col <= m.capturedEnd()) {
                const QString token = m.captured(0);
                const QString resolved = m_varResolver(token);
                QToolTip::showText(he->globalPos(),
                    resolved == token
                        ? QStringLiteral("%1  →  (undefined)").arg(token)
                        : QStringLiteral("%1  →  %2").arg(token, resolved),
                    this);
                return true;
            }
        }
        QToolTip::hideText();
    }
    return QPlainTextEdit::event(e);
}

void CodeEditor::applySettings(const core::OrderedJson& settings) {
    setTabWidth(core::jInt(settings, "editor_tab_width", 2));
    setAutoPairs(core::jBool(settings, "editor_auto_pairs", true));
    setWordWrap(core::jBool(settings, "editor_word_wrap", false));
    setShowNumbers(core::jBool(settings, "editor_line_numbers", true));
    setFontSize(core::jInt(settings, "font_size", 10), core::jStr(settings, "mono_font"));
}

int CodeEditor::lineNumberWidth() const {
    if (!m_showNumbers) return 0;
    const int digits = std::max(2, static_cast<int>(QString::number(std::max(1, blockCount())).size()));
    return 12 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void CodeEditor::updateGutterWidth() {
    setViewportMargins(lineNumberWidth(), 0, 0, 0);
}

void CodeEditor::updateGutter(const QRect& rect, int dy) {
    if (!m_gutter) return;
    if (dy) m_gutter->scroll(0, dy);
    else m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
    if (rect.contains(viewport()->rect())) updateGutterWidth();
}

void CodeEditor::resizeEvent(QResizeEvent* event) {
    QPlainTextEdit::resizeEvent(event);
    const QRect cr = contentsRect();
    if (m_gutter) m_gutter->setGeometry(QRect(cr.left(), cr.top(), lineNumberWidth(), cr.height()));
}

void CodeEditor::paintLineNumbers(QPaintEvent* event) {
    if (!m_showNumbers || !m_gutter) return;
    const auto c = theme::colors(m_dark ? 1 : 0);
    QPainter painter(m_gutter);
    painter.fillRect(event->rect(), QColor(c["surface_alt"]));
    painter.setPen(QColor(c["border"]));
    painter.drawLine(event->rect().topRight(), event->rect().bottomRight());

    QTextBlock block = firstVisibleBlock();
    int number = block.blockNumber();
    double top = blockBoundingGeometry(block).translated(contentOffset()).top();
    double bottom = top + blockBoundingRect(block).height();
    const int current = textCursor().blockNumber();

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            painter.setPen(QColor(number == current ? c["text"] : c["text_dim"]));
            painter.drawText(0, static_cast<int>(top), m_gutter->width() - 6, fontMetrics().height(),
                             Qt::AlignRight, QString::number(number + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + blockBoundingRect(block).height();
        ++number;
    }
}

void CodeEditor::highlightCurrentLine() {
    const auto c = theme::colors(m_dark ? 1 : 0);
    QList<QTextEdit::ExtraSelection> extras;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection sel;
        QColor line(c["surface_alt"]);
        line.setAlpha(m_dark ? 140 : 200);
        sel.format.setBackground(line);
        sel.format.setProperty(QTextFormat::FullWidthSelection, true);
        sel.cursor = textCursor();
        sel.cursor.clearSelection();
        extras.append(sel);
    }
    extras.append(bracketSelections());
    setExtraSelections(extras);
}

QList<QTextEdit::ExtraSelection> CodeEditor::bracketSelections() const {
    const QString text = toPlainText();
    if (text.isEmpty()) return {};
    const int pos = textCursor().position();

    auto matchFor = [](QChar c) -> QPair<QChar, int> {
        if (c == QLatin1Char('{')) return {QLatin1Char('}'), 1};
        if (c == QLatin1Char('[')) return {QLatin1Char(']'), 1};
        if (c == QLatin1Char('(')) return {QLatin1Char(')'), 1};
        if (c == QLatin1Char('}')) return {QLatin1Char('{'), -1};
        if (c == QLatin1Char(']')) return {QLatin1Char('['), -1};
        if (c == QLatin1Char(')')) return {QLatin1Char('('), -1};
        return {QChar(), 0};
    };

    int target = -1;
    QPair<QChar, int> m{QChar(), 0};
    if (pos < text.size() && matchFor(text[pos]).second == 1) {
        target = pos;
        m = matchFor(text[pos]);
    } else if (pos > 0 && matchFor(text[pos - 1]).second == -1) {
        target = pos - 1;
        m = matchFor(text[pos - 1]);
    }
    if (target < 0) return {};

    const QChar opening = text[target];
    int depth = 0;
    int i = target;
    while (i >= 0 && i < text.size()) {
        if (text[i] == opening) ++depth;
        else if (text[i] == m.first) --depth;
        if (depth == 0) break;
        i += m.second;
    }
    if (depth != 0 || i < 0 || i >= text.size()) return {};

    const auto c = theme::colors(m_dark ? 1 : 0);
    QTextCharFormat fmt;
    fmt.setBackground(QColor(c["selection"]));
    fmt.setForeground(QColor(c["accent"]));
    fmt.setFontWeight(QFont::Bold);

    QList<QTextEdit::ExtraSelection> out;
    for (int p : {target, i}) {
        QTextEdit::ExtraSelection sel;
        sel.format = fmt;
        QTextCursor cur = textCursor();
        cur.setPosition(p);
        cur.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        sel.cursor = cur;
        out.append(sel);
    }
    return out;
}

void CodeEditor::indentSelection(int direction) {
    QTextCursor cur = textCursor();
    const int start = cur.selectionStart();
    const int end = cur.selectionEnd();
    cur.setPosition(start);
    const int first = cur.blockNumber();
    cur.setPosition(end);
    const int last = cur.blockNumber();

    cur.beginEditBlock();
    QTextBlock block = document()->findBlockByNumber(first);
    for (int b = first; b <= last && block.isValid(); ++b, block = block.next()) {
        QTextCursor c(block);
        if (direction > 0) {
            c.insertText(QString(m_tabWidth, QLatin1Char(' ')));
        } else {
            const QString txt = block.text();
            int lead = 0;
            while (lead < txt.size() && txt[lead] == QLatin1Char(' ')) ++lead;
            const int strip = std::min(m_tabWidth, lead);
            if (strip > 0) {
                c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, strip);
                c.removeSelectedText();
            }
        }
    }
    cur.endEditBlock();
}

void CodeEditor::keyPressEvent(QKeyEvent* event) {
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
        triggerCompletion(true);
        return;
    }
    const int key = event->key();
    if (key == Qt::Key_Tab && event->modifiers() == Qt::NoModifier) {
        if (textCursor().hasSelection()) { indentSelection(1); return; }
        textCursor().insertText(QString(m_tabWidth, QLatin1Char(' ')));
        return;
    }
    if (key == Qt::Key_Backtab) {
        indentSelection(-1);
        return;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        const QString line = textCursor().block().text();
        int indent = 0;
        while (indent < line.size() && line[indent] == QLatin1Char(' ')) ++indent;
        const QString trimmed = line.trimmed();
        const int extra = (!trimmed.isEmpty() && (trimmed.endsWith(QLatin1Char('{')) || trimmed.endsWith(QLatin1Char('[')) ||
                                                  trimmed.endsWith(QLatin1Char('(')) || trimmed.endsWith(QLatin1Char(':'))))
            ? m_tabWidth : 0;
        QPlainTextEdit::keyPressEvent(event);
        textCursor().insertText(QString(indent + extra, QLatin1Char(' ')));
        return;
    }
    if (m_autoPairs && !isReadOnly() && !textCursor().hasSelection() && event->text().size() == 1) {
        const QChar ch = event->text()[0];
        QChar close;
        if (ch == QLatin1Char('{')) close = QLatin1Char('}');
        else if (ch == QLatin1Char('[')) close = QLatin1Char(']');
        else if (ch == QLatin1Char('(')) close = QLatin1Char(')');
        else if (ch == QLatin1Char('"')) close = QLatin1Char('"');
        if (!close.isNull()) {
            QPlainTextEdit::keyPressEvent(event);
            QTextCursor c = textCursor();
            c.insertText(close);
            c.movePosition(QTextCursor::PreviousCharacter);
            setTextCursor(c);
            triggerCompletion(false);
            return;
        }
    }
    QPlainTextEdit::keyPressEvent(event);
    if (!event->text().isEmpty() && (event->text()[0].isLetterOrNumber() ||
        event->text()[0] == QLatin1Char('_') || event->text()[0] == QLatin1Char('.') ||
        event->text()[0] == QLatin1Char('{'))) {
        triggerCompletion(false);
    } else if (m_completer && m_completer->popup() && m_completer->popup()->isVisible()) {
        m_completer->popup()->hide();
    }
}

// ---------------------------------------------------------------------------
// EditorPane
// ---------------------------------------------------------------------------
EditorPane::EditorPane(const QString& language, QWidget* parent, bool dark, int fontSize, bool showStatus)
    : QWidget(parent), m_dark(dark) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    m_editor = new CodeEditor(language, this, dark, fontSize);
    lay->addWidget(m_editor, 1);

    m_statusRow = new QWidget(this);
    auto* row = new QHBoxLayout(m_statusRow);
    row->setContentsMargins(6, 2, 6, 2);
    m_lblValidity = new QLabel(m_statusRow);
    m_lblPos = new QLabel(QStringLiteral("Ln 1, Col 1"), m_statusRow);
    row->addWidget(m_lblValidity, 1);
    row->addWidget(m_lblPos);
    m_statusRow->setVisible(showStatus);
    lay->addWidget(m_statusRow);

    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        validate();
        emit textChanged();
    });
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &EditorPane::updatePos);
    updatePos();
}

void EditorPane::setLanguage(const QString& language) {
    m_editor->setLanguage(language);
    validate();
}

void EditorPane::setDark(bool dark) {
    m_dark = dark;
    m_editor->setDark(dark);
    validate();
}

void EditorPane::applySettings(const core::OrderedJson& settings) {
    m_editor->applySettings(settings);
}

void EditorPane::updatePos() {
    const QTextCursor c = m_editor->textCursor();
    m_lblPos->setText(QStringLiteral("Ln %1, Col %2").arg(c.blockNumber() + 1).arg(c.columnNumber() + 1));
}

void EditorPane::validate() {
    const auto c = theme::colors(m_dark ? 1 : 0);
    if (m_editor->language() != QLatin1String("json")) {
        m_lblValidity->clear();
        return;
    }
    const QString txt = toPlainText().trimmed();
    if (txt.isEmpty()) {
        m_lblValidity->clear();
        return;
    }
    if (txt.contains(QStringLiteral("{{"))) {
        m_lblValidity->setText(QStringLiteral("contains {{variables}}"));
        m_lblValidity->setStyleSheet(QStringLiteral("color: %1;").arg(c["text_dim"]));
        return;
    }
    try {
        auto parsed = core::OrderedJson::parse(txt.toStdString());
        Q_UNUSED(parsed);
        m_lblValidity->setText(QStringLiteral("valid JSON"));
        m_lblValidity->setStyleSheet(QStringLiteral("color: %1;").arg(c["ok"]));
    } catch (const std::exception& e) {
        m_lblValidity->setText(QString::fromUtf8(e.what()).left(90));
        m_lblValidity->setStyleSheet(QStringLiteral("color: %1;").arg(c["error"]));
    }
}

QString EditorPane::formatJson() {
    const QString txt = toPlainText().trimmed();
    if (txt.isEmpty()) return {};
    try {
        const auto j = core::OrderedJson::parse(txt.toStdString());
        setPlainText(QString::fromStdString(j.dump(2)));
        return {};
    } catch (const std::exception& e) {
        return QString::fromUtf8(e.what());
    }
}

QString EditorPane::minifyJson() {
    const QString txt = toPlainText().trimmed();
    if (txt.isEmpty()) return {};
    try {
        const auto j = core::OrderedJson::parse(txt.toStdString());
        setPlainText(QString::fromStdString(j.dump()));
        return {};
    } catch (const std::exception& e) {
        return QString::fromUtf8(e.what());
    }
}

} // namespace ui
