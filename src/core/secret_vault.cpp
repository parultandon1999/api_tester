#include "core/secret_vault.hpp"

#include <QByteArray>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace core::vault {

namespace {
// Optional domain separation entropy so ciphertext is app-scoped.
const char kEntropy[] = "APITester.SecretVault.v1";
} // namespace

bool isSupported() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool isEncrypted(const QString& value) {
    return value.startsWith(QLatin1String(kPrefix));
}

QString protect(const QString& plaintext) {
    if (plaintext.isEmpty() || isEncrypted(plaintext)) return plaintext;
#ifdef Q_OS_WIN
    const QByteArray raw = plaintext.toUtf8();
    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(raw.constData()));
    inBlob.cbData = static_cast<DWORD>(raw.size());

    DATA_BLOB entropyBlob{};
    entropyBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy));
    entropyBlob.cbData = static_cast<DWORD>(sizeof(kEntropy) - 1);

    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, L"API Tester Secret", &entropyBlob, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return plaintext;
    }
    const QByteArray cipher(reinterpret_cast<const char*>(outBlob.pbData),
                            static_cast<qsizetype>(outBlob.cbData));
    LocalFree(outBlob.pbData);
    return QString::fromLatin1(kPrefix) + QString::fromLatin1(cipher.toBase64());
#else
    return plaintext;
#endif
}

QString unprotect(const QString& stored, bool* ok) {
    if (!isEncrypted(stored)) {
        if (ok) *ok = true;
        return stored;
    }
#ifdef Q_OS_WIN
    const QByteArray cipher = QByteArray::fromBase64(
        stored.mid(static_cast<qsizetype>(qstrlen(kPrefix))).toLatin1());
    if (cipher.isEmpty()) {
        if (ok) *ok = false;
        return {};
    }
    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(cipher.constData()));
    inBlob.cbData = static_cast<DWORD>(cipher.size());

    DATA_BLOB entropyBlob{};
    entropyBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy));
    entropyBlob.cbData = static_cast<DWORD>(sizeof(kEntropy) - 1);

    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, &entropyBlob, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        if (ok) *ok = false;
        return {};
    }
    const QString plain = QString::fromUtf8(reinterpret_cast<const char*>(outBlob.pbData),
                                            static_cast<qsizetype>(outBlob.cbData));
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    if (ok) *ok = true;
    return plain;
#else
    if (ok) *ok = false;
    return {};
#endif
}

} // namespace core::vault
