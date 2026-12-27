#pragma once

#include <QString>

namespace core {

// Encrypts/decrypts secret values at rest using Windows DPAPI (CryptProtectData /
// CryptUnprotectData, scoped to the current Windows user account).
// Encrypted strings carry the "dpapi:" prefix so plaintext legacy JSON files load
// cleanly and transparently migrate to encrypted-at-rest format on save.
namespace vault {

inline constexpr const char* kPrefix = "dpapi:";

bool isSupported();
bool isEncrypted(const QString& value);

// Encrypts plaintext to "dpapi:<base64>". Returns original value if empty,
// already encrypted, or if DPAPI is unavailable / fails.
QString protect(const QString& plaintext);

// Decrypts a "dpapi:<base64>" value back to plaintext. Returns original value
// if not encrypted. Sets *ok = false if ciphertext is corrupt or belongs to
// another Windows user/machine.
QString unprotect(const QString& stored, bool* ok = nullptr);

} // namespace vault

} // namespace core
