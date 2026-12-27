#pragma once

#include <QLineEdit>
#include <QString>
#include <QWidget>
#include <functional>

namespace ui::validate {

struct Result {
    bool valid = true;
    QString message;
    static Result ok() { return {true, {}}; }
    static Result fail(const QString& msg) { return {false, msg}; }
};

bool hasControlChars(const QString& s, bool allowNewlines = false);
bool hasTemplateVars(const QString& s);

Result httpUrl(const QString& raw, bool allowEmpty = false, bool allowVars = true);
Result wsUrl(const QString& raw, bool allowSocketIoHttp = false);
Result proxyUrl(const QString& raw);
Result searchUrlTemplate(const QString& raw);
Result headerName(const QString& raw);
Result headerValue(const QString& raw);
Result cookieName(const QString& raw);
Result cookieDomain(const QString& raw);
Result mockPath(const QString& raw);
Result varName(const QString& raw);
Result filePath(const QString& raw, bool allowEmpty = true, bool expectDir = false);
Result jsonText(const QString& raw, bool allowEmpty = true);
Result extraFlags(const QString& raw);

// Marks a widget valid/invalid using dynamic property "invalid" (auto Light/Dark via global QSS)
// and swaps its tooltip to show the exact reason when invalid.
void setFieldValid(QWidget* widget, const Result& res);

// Attaches non-blocking live validation to a QLineEdit.
void attach(QLineEdit* edit, std::function<Result(const QString&)> fn);

} // namespace ui::validate
