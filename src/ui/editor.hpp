#pragma once

#include "core/models.hpp"

#include <QLabel>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QWidget>

#include <functional>

class QCompleter;
class QStringListModel;

namespace ui {

class JsonHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit JsonHighlighter(QTextDocument* doc, bool dark = true);
    void setDark(bool dark);

protected:
    void highlightBlock(const QString& text) override;

private:
    QTextCharFormat m_key, m_str, m_num, m_kw, m_punct, m_var;
};

class ScriptHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit ScriptHighlighter(QTextDocument* doc, bool dark = true);
    void setDark(bool dark);

protected:
    void highlightBlock(const QString& text) override;

private:
    struct Rule { QRegularExpression re; QTextCharFormat fmt; };
    QList<Rule> m_rules;
};

class XmlHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit XmlHighlighter(QTextDocument* doc, bool dark = true);
    void setDark(bool dark);

protected:
    void highlightBlock(const QString& text) override;

private:
    struct Rule { QRegularExpression re; QTextCharFormat fmt; };
    QList<Rule> m_rules;
};

class CodeEditor : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit CodeEditor(const QString& language = {}, QWidget* parent = nullptr, bool dark = true, int fontSize = 10);

    void setLanguage(const QString& language);
    QString language() const { return m_language; }
    void setDark(bool dark);
    void setShowNumbers(bool on);
    void setWordWrap(bool on);
    void setTabWidth(int spaces);
    void setAutoPairs(bool on);
    void setFontSize(int size, const QString& family = {});
    void setVariableResolver(std::function<QString(const QString&)> resolver);
    void setVariableNames(const QStringList& names);
    void setExtraCompletions(const QStringList& items);
    void applySettings(const core::OrderedJson& settings);

    int lineNumberWidth() const;
    void paintLineNumbers(QPaintEvent* event);

protected:
    bool event(QEvent* e) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void updateGutterWidth();
    void updateGutter(const QRect& rect, int dy);
    void highlightCurrentLine();
    QList<QTextEdit::ExtraSelection> bracketSelections() const;
    void indentSelection(int direction);
    void ensureCompleter();
    void updateCompletionList();
    void triggerCompletion(bool force = false);
    void insertCompletion(const QString& completion);
    QString completionPrefix(bool* isVarMode = nullptr) const;

    bool m_dark = true;
    QString m_language;
    QSyntaxHighlighter* m_highlighter = nullptr;
    bool m_showNumbers = true;
    int m_tabWidth = 2;
    bool m_autoPairs = true;
    std::function<QString(const QString&)> m_varResolver;
    QStringList m_varNames;
    QStringList m_extraCompletions;
    QCompleter* m_completer = nullptr;
    QStringListModel* m_compModel = nullptr;
    QWidget* m_gutter = nullptr;
};

class EditorPane : public QWidget {
    Q_OBJECT
public:
    explicit EditorPane(const QString& language = {}, QWidget* parent = nullptr,
                        bool dark = true, int fontSize = 10, bool showStatus = true);

    CodeEditor* editor() const { return m_editor; }
    QString toPlainText() const { return m_editor->toPlainText(); }
    void setPlainText(const QString& text) { m_editor->setPlainText(text); }
    void setPlaceholderText(const QString& text) { m_editor->setPlaceholderText(text); }
    void setReadOnly(bool on) { m_editor->setReadOnly(on); }
    void setLanguage(const QString& language);
    void setDark(bool dark);
    void setWordWrap(bool on) { m_editor->setWordWrap(on); }
    void setShowNumbers(bool on) { m_editor->setShowNumbers(on); }
    void setVariableResolver(std::function<QString(const QString&)> resolver) { m_editor->setVariableResolver(std::move(resolver)); }
    void setVariableNames(const QStringList& names) { m_editor->setVariableNames(names); }
    void setExtraCompletions(const QStringList& items) { m_editor->setExtraCompletions(items); }
    void applySettings(const core::OrderedJson& settings);

    QString formatJson();
    QString minifyJson();

signals:
    void textChanged();

private:
    void updatePos();
    void validate();

    bool m_dark = true;
    CodeEditor* m_editor = nullptr;
    QWidget* m_statusRow = nullptr;
    QLabel* m_lblValidity = nullptr;
    QLabel* m_lblPos = nullptr;
};

} // namespace ui
