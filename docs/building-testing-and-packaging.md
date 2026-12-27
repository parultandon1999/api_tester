# Building, Testing, and Packaging

## Build Toolchain

API Tester is built on Windows using **MSYS2 UCRT64**:
- Compiler: `g++` (C++20)
- Build system: CMake (>= 3.24) + Ninja
- Libraries: Qt 6 (`Core`, `Gui`, `Widgets`, `Network`, `WebSockets`, `Qml`, `Concurrent`), `libcurl` (with OpenSSL, nghttp2, nghttp3, ngtcp2), `nlohmann-json` (>= 3.11), `yaml-cpp` (optional, enables YAML OpenAPI import/export), WebView2 headers (optional, dynamic loader via `WebView2Loader.dll`)
- Windows system libraries: `ole32`, `oleaut32`, `uuid`, `shlwapi`, `user32`, `gdi32`, `shell32`, `dwmapi`, `crypt32`
- Installer: Inno Setup 6 (`ISCC.exe`)

## Configuring and Building

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
cd d:\repair_apps\api_tester\cpp

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="C:/msys64/ucrt64" `
  -DCMAKE_CXX_COMPILER="C:/msys64/ucrt64/bin/g++.exe"

cmake --build build --parallel
```

CMake builds three targets:
- `build/APITester.exe` — Windows GUI subsystem (`WIN32_EXECUTABLE ON`)
- `build/APITesterCLI.exe` — Windows Console subsystem (`WIN32_EXECUTABLE OFF`)
- `build/APITesterTests.exe` — Automated unit and integration test runner (controlled by `-DBUILD_TESTS=ON|OFF`)

## Running Automated Tests

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
ctest --test-dir build --output-on-failure
```

To print exact assertion totals:

```powershell
.\build\APITesterTests.exe
# APITesterTests: 237 passed, 0 failed.
```

### What `tests/test_main.cpp` Covers

- `VariableResolver` precedence, dynamic tokens, and unresolved tracking
- Windows DPAPI Secret Vault (`protect`/`unprotect`, idempotency, legacy plaintext passthrough, corrupt ciphertext handling, encrypted-at-rest `environments.json` / `globals.json` round-trip)
- OAuth 1.0 RFC 5849 percent-encoding, official HMAC-SHA1 test vector, HMAC-SHA256 query placement, and PLAINTEXT
- JWT encode, decode, constant-time verify, tamper detection, and expiration checks (`HS256`, `HS384`, `HS512`, `none`)
- Draft-07 JSON Schema validation
- Importers & exporters (Postman v2.1 round-trip, OpenAPI JSON + YAML, HAR hostname grouping, Insomnia v4)
- `pm.*` JavaScript scripting (`pm.test`, `pm.expect` deep Chai chains, `pm.cookies`, `pm.info`, `iterationData`, `jsonSchema`, `pm.visualizer.set`, watchdog timeout, sandboxed `require()` caching & path-traversal blocking)
- Multipart form-data `content_type` JSON round-trip and live wire-level header verification
- `LoadTester` percentile math and live multi-VU run against `MockServer` plus CSV/JSON export
- `RequestDiff` structured comparison and normalized diff formatting
- `MonitorScheduler` execution and `monitors.json` persistence reload
- MQTT remaining-length codec, MQTT 3.1.1/5.0 PUBLISH round-trip, and live loopback broker pub/sub
- gRPC `.proto` parser, Protobuf binary JSON round-trip, and 5-byte gRPC message framing
- OpenAPI validation and bi-directional Collection-to-OpenAPI YAML round-trip
- `MockServer`, `RequestEngine` cookie storage, `CollectionRunner` CSV data-driven runs, `globalsUpdated`, report formats, and `resolveInheritedContext`

## Updating `dist/` and Verifying DLL Closure

Copy fresh binaries into `dist/`:

```powershell
Copy-Item build\APITester.exe dist\APITester.exe -Force
Copy-Item build\APITesterCLI.exe dist\APITesterCLI.exe -Force
```

Verify standalone execution without MSYS2 on `PATH`:

```powershell
$env:PATH = "C:\Windows\System32;C:\Windows"
.\dist\APITesterCLI.exe --version
.\dist\APITesterCLI.exe --help
```

### Trimmed Installer Payload Note

`installer/APITester.iss` excludes unused Qt Quick/QML tooling files to save roughly 11 MB uncompressed (~3 MB compressed):
- Excluded: `qml\*`, `qmltooling\*`, `Qt6QmlMeta.dll`, `Qt6QmlModels.dll`, `Qt6QmlWorkerScript.dll`, `Qt6Quick.dll`, `Qt6Quick3DUtils.dll`.
- **Required and kept:** `Qt6Qml.dll` (directly imported by `APITester.exe`, `APITesterCLI.exe`, and `APITesterTests.exe` for `QJSEngine`).

Transitive dependency verification (`objdump -p` against trimmed payload + `C:\Windows\System32`) passes with `0` missing DLLs across 78 installed files.

## Building the Windows Installer

```powershell
& "C:\Users\parul\AppData\Local\Programs\Inno Setup 6\ISCC.exe" "d:\repair_apps\api_tester\cpp\installer\APITester.iss"
```

Output: `installer/API-Tester-Setup-4.0.exe` (32.52 MB).

Installer assets live in `installer/assets/` (`wizard_sidebar.bmp`, `wizard_header.bmp`, `wizard_header_dark.bmp`), alongside `LICENSE.txt`, `INFO_BEFORE.txt`, and `INFO_AFTER.txt`.

## Code Signing (Authenticode)

Release binaries are currently unsigned because no CA-issued code-signing certificate or `signtool.exe` is installed on the build machine.

Options:
- **Paid OV/EV Certificate (standalone `.exe` installer):** Run `installer/sign.ps1` once you have a trusted `.pfx` certificate and `signtool.exe` (signs `dist\APITester.exe`, rebuilds `APITester.iss`, and signs `API-Tester-Setup-4.0.exe` with SHA-256 + DigiCert timestamping).
- **Free for Closed-Source / Indie Apps:** Register a free individual developer account on the **Microsoft Store**, package the app as **MSIX**, and let Microsoft sign it automatically upon certification.
- **Free for Open-Source Projects:** Apply to **SignPath Foundation** for HSM-backed CI signing.
- **Self-Signed Certificates:** Useful only for internal testing; external Windows PCs still show SmartScreen warnings unless users manually trust your root certificate.
