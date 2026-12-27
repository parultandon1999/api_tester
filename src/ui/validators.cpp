#include "ui/validators.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QStyle>
#include <QUrl>

namespace ui::validate {

bool hasControlChars(const QString& s, bool allowNewlines) {
    for (const QChar ch : s) {
        const ushort u = ch.unicode();
        if (allowNewlines && (u == '\n' || u == '\r' || u == '\t')) continue;
        if (u < 0x20 || u == 0x7F) return true;
    }
    return false;
}

bool hasTemplateVars(const QString& s) {
    return s.contains(QLatin1String("{{")) && s.contains(QLatin1String("}}"));
}

static QString stripVarsForCheck(QString s) {
    static const QRegularExpression re(QStringLiteral("\\{\\{[^}]*\\}\\}"));
    return s.replace(re, QStringLiteral("placeholder"));
}

Result httpUrl(const QString& raw, bool allowEmpty, bool allowVars) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return allowEmpty ? Result::ok() : Result::fail(QStringLiteral("URL is required."));
    if (hasControlChars(s)) return Result::fail(QStringLiteral("URL must not contain control characters or line breaks."));
    if (s.contains(QLatin1Char(' '))) return Result::fail(QStringLiteral("URL must not contain spaces (encode spaces as %20)."));

    const bool templated = hasTemplateVars(s);
    if (templated && !allowVars) return Result::fail(QStringLiteral("Template variables are not allowed in this URL field."));

    const QString check = templated ? stripVarsForCheck(s) : s;
    // Allow starting with "{{var}}" directly (e.g. {{baseUrl}}/users)
    if (templated && s.startsWith(QLatin1String("{{"))) {
        return Result::ok();
    }
    // Check explicit scheme
    const int colonSlash = check.indexOf(QLatin1String("://"));
    if (colonSlash >= 0) {
        const QString scheme = check.left(colonSlash).toLower();
        if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
            return Result::fail(QStringLiteral("Scheme must be http:// or https:// (got %1://).").arg(scheme));
        }
    }
    const QUrl u(colonSlash >= 0 ? check : (QStringLiteral("http://") + check));
    if (!u.isValid() || u.host().isEmpty()) {
        return Result::fail(QStringLiteral("Enter a valid URL with a hostname (e.g. https://api.example.com)."));
    }
    if (u.port() != -1 && (u.port() < 1 || u.port() > 65535)) {
        return Result::fail(QStringLiteral("Port must be between 1 and 65535."));
    }
    return Result::ok();
}

Result wsUrl(const QString& raw, bool allowSocketIoHttp) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::fail(QStringLiteral("WebSocket URL is required."));
    if (hasControlChars(s)) return Result::fail(QStringLiteral("URL must not contain control characters."));
    if (s.contains(QLatin1Char(' '))) return Result::fail(QStringLiteral("URL must not contain spaces."));
    if (hasTemplateVars(s) && s.startsWith(QLatin1String("{{"))) return Result::ok();

    const QString check = hasTemplateVars(s) ? stripVarsForCheck(s) : s;
    const QUrl u(check);
    const QString sch = u.scheme().toLower();
    const bool validScheme = (sch == QLatin1String("ws") || sch == QLatin1String("wss")) ||
                             (allowSocketIoHttp && (sch == QLatin1String("http") || sch == QLatin1String("https")));
    if (!validScheme) {
        return Result::fail(allowSocketIoHttp
            ? QStringLiteral("URL must start with ws://, wss://, http://, or https://.")
            : QStringLiteral("WebSocket URL must start with ws:// or wss://."));
    }
    if (!u.isValid() || u.host().isEmpty()) {
        return Result::fail(QStringLiteral("Enter a valid WebSocket host."));
    }
    if (u.port() != -1 && (u.port() < 1 || u.port() > 65535)) {
        return Result::fail(QStringLiteral("Port must be between 1 and 65535."));
    }
    return Result::ok();
}

Result proxyUrl(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::ok();
    if (hasControlChars(s) || s.contains(QLatin1Char(' '))) {
        return Result::fail(QStringLiteral("Proxy URL must not contain spaces or control characters."));
    }
    if (hasTemplateVars(s) && s.startsWith(QLatin1String("{{"))) return Result::ok();
    const QString check = hasTemplateVars(s) ? stripVarsForCheck(s) : s;
    const QUrl u(check.contains(QLatin1String("://")) ? check : (QStringLiteral("http://") + check));
    const QString sch = u.scheme().toLower();
    if (sch != QLatin1String("http") && sch != QLatin1String("https") &&
        sch != QLatin1String("socks4") && sch != QLatin1String("socks5") && sch != QLatin1String("socks5h")) {
        return Result::fail(QStringLiteral("Proxy scheme must be http, https, socks4, or socks5."));
    }
    if (!u.isValid() || u.host().isEmpty()) {
        return Result::fail(QStringLiteral("Enter a valid proxy host (e.g. http://127.0.0.1:8080)."));
    }
    if (u.port() != -1 && (u.port() < 1 || u.port() > 65535)) {
        return Result::fail(QStringLiteral("Proxy port must be between 1 and 65535."));
    }
    return Result::ok();
}

Result searchUrlTemplate(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::ok();
    if (hasControlChars(s) || s.contains(QLatin1Char(' '))) {
        return Result::fail(QStringLiteral("Search URL prefix must not contain spaces or control characters."));
    }
    const QUrl u(s);
    const QString sch = u.scheme().toLower();
    if ((sch != QLatin1String("http") && sch != QLatin1String("https")) || !u.isValid() || u.host().isEmpty()) {
        return Result::fail(QStringLiteral("Must be a valid http(s):// search URL prefix."));
    }
    return Result::ok();
}

Result headerName(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::ok();
    if (hasControlChars(s)) return Result::fail(QStringLiteral("Header name contains control characters."));
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9!#$%&'*+\\-.^_`|~]+$"));
    if (!re.match(s).hasMatch()) {
        return Result::fail(QStringLiteral("Invalid HTTP header name \"%1\" (no spaces, colons, or special delimiters).").arg(s));
    }
    return Result::ok();
}

Result headerValue(const QString& raw) {
    if (hasControlChars(raw)) {
        return Result::fail(QStringLiteral("Header value must not contain CR/LF or control characters."));
    }
    return Result::ok();
}

Result cookieName(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::fail(QStringLiteral("Cookie name cannot be empty."));
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9!#$%&'*+\\-.^_`|~]+$"));
    if (!re.match(s).hasMatch()) {
        return Result::fail(QStringLiteral("Invalid cookie name \"%1\" (no spaces, ';', '=', or control characters).").arg(s));
    }
    return Result::ok();
}

Result cookieDomain(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::fail(QStringLiteral("Cookie domain cannot be empty."));
    if (hasControlChars(s) || s.contains(QLatin1Char(' ')) || s.contains(QLatin1Char('/')) || s.contains(QLatin1Char(':'))) {
        return Result::fail(QStringLiteral("Invalid cookie domain \"%1\" (hostname only, e.g. localhost or example.com).").arg(s));
    }
    return Result::ok();
}

Result mockPath(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::fail(QStringLiteral("Route path is required (e.g. /api/users)."));
    if (!s.startsWith(QLatin1Char('/'))) return Result::fail(QStringLiteral("Route path must start with '/'."));
    if (hasControlChars(s) || s.contains(QLatin1Char(' '))) {
        return Result::fail(QStringLiteral("Route path must not contain spaces or control characters."));
    }
    return Result::ok();
}

Result varName(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return Result::ok();
    if (hasControlChars(s) || s.contains(QLatin1Char(' ')) || s.contains(QLatin1Char('{')) || s.contains(QLatin1Char('}'))) {
        return Result::fail(QStringLiteral("Variable name \"%1\" should not contain spaces or braces.").arg(s));
    }
    return Result::ok();
}

Result filePath(const QString& raw, bool allowEmpty, bool expectDir) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return allowEmpty ? Result::ok() : Result::fail(QStringLiteral("Path is required."));
    if (hasControlChars(s)) return Result::fail(QStringLiteral("Path contains invalid control characters."));
    if (hasTemplateVars(s)) return Result::ok();
    const QFileInfo fi(s);
    if (!fi.exists()) {
        return Result::fail(expectDir ? QStringLiteral("Folder does not exist: %1").arg(s)
                                      : QStringLiteral("File does not exist: %1").arg(s));
    }
    if (expectDir && !fi.isDir()) return Result::fail(QStringLiteral("Expected a folder, not a file."));
    if (!expectDir && !fi.isFile()) return Result::fail(QStringLiteral("Expected a file, not a folder."));
    return Result::ok();
}

Result jsonText(const QString& raw, bool allowEmpty) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return allowEmpty ? Result::ok() : Result::fail(QStringLiteral("JSON cannot be empty."));
    QJsonParseError err{};
    QJsonDocument::fromJson(s.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError) {
        return Result::fail(QStringLiteral("Invalid JSON at byte %1: %2").arg(err.offset).arg(err.errorString()));
    }
    return Result::ok();
}

Result extraFlags(const QString& raw) {
    if (hasControlChars(raw, true)) {
        return Result::fail(QStringLiteral("Flags contain invalid control characters."));
    }
    return Result::ok();
}

void setFieldValid(QWidget* widget, const Result& res) {
    if (!widget) return;
    if (!widget->property("hasBaseTooltip").toBool()) {
        widget->setProperty("hasBaseTooltip", true);
        widget->setProperty("baseTooltip", widget->toolTip());
    }
    const bool prevInvalid = widget->property("invalid").toBool();
    const bool nowInvalid = !res.valid;
    widget->setProperty("invalid", nowInvalid);
    if (nowInvalid) {
        widget->setToolTip(res.message);
    } else {
        widget->setToolTip(widget->property("baseTooltip").toString());
    }
    if (prevInvalid != nowInvalid) {
        if (auto* st = widget->style()) {
            st->unpolish(widget);
            st->polish(widget);
        }
        widget->update();
    }
}

void attach(QLineEdit* edit, std::function<Result(const QString&)> fn) {
    if (!edit || !fn) return;
    auto run = [edit, fn]() {
        setFieldValid(edit, fn(edit->text()));
    };
    QObject::connect(edit, &QLineEdit::textChanged, edit, [run](const QString&) { run(); });
    QObject::connect(edit, &QLineEdit::editingFinished, edit, [run]() { run(); });
    run();
}

} // namespace ui::validate
