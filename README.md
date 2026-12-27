# API Tester (C++20 / Qt 6)

API Tester is a native Windows desktop API client built with **C++20**, **Qt 6.12.1**, **libcurl**, **QJSEngine**, **Qt WebSockets**, **yaml-cpp**, and **Microsoft Edge WebView2**. It provides a self-contained portable package and a full Windows installer with no GCC, Ninja, Qt, Python, or Visual C++ Redistributable required on target machines.

## Highlights

- **HTTP Client:** HTTP/1.1, HTTP/2, and HTTP/3 (QUIC) via libcurl with exact timing breakdown (DNS, TCP, TLS, TTFB, download), retries with exponential backoff, abortable requests, mTLS client certificates (`.pem`/`.crt`/`.key`/`.pfx`), custom CA bundles, proxies, and live SSE streaming.
- **Authentication & Security:** Inherit from parent, Bearer, Basic, Digest, API Key, NTLM, AWS SigV4, OAuth 1.0 (RFC 5849), OAuth 2.0 (Client Credentials, Password, Authorization Code + PKCE with optional WebView2 login), JWT Builder/Decoder/Verifier (`Ctrl+Shift+J`), and Windows DPAPI Secret Vault (`CryptProtectData`) encrypting secrets at rest.
- **Scripting & Variables:** Pure-C++ `QJSEngine` sandbox running Postman-compatible JavaScript `pm.*` pre-request and test scripts (`pm.test`, `pm.expect` with Chai chains, `pm.cookies`, `pm.info`, `pm.sendRequest`, `pm.response.to.have.jsonSchema`, `pm.visualizer.set`, `CryptoJS`, and sandboxed `require()`), inline color-coded `{{var}}` chips, and autocomplete popups across URL bar, tables, scripts, and GraphQL editors.
- **Additional Protocols:** WebSocket / Socket.IO tab, native MQTT 3.1.1 / 5.0 client (TCP/TLS, QoS 0/1/2, retained, keep-alive), and native gRPC / Protobuf client (`.proto` parser, binary wire JSON codec, HTTP/2 `h2c`/TLS, metadata, server reflection).
- **Testing, Mocking & Performance:** Interactive Collection Runner dashboard (CSV/JSON data-driven runs, All/Passed/Failed filters, per-request timing chart, wire inspector, HTML/JSON/JUnit/Text export), Draft-07 JSON Schema validation, Local Mock Server, multi-VU Load Tester (`p50`/`p95`/`p99` + live chart), Scheduled Collection Monitors, Request-vs-Request Diff, and Response Snapshots (with Create Mock Route from Snapshot).
- **Design, Import & Codegen:** Live split-pane OpenAPI Editor with bi-directional Collection sync, import/export for OpenAPI 3.x / Swagger 2.0 (JSON + YAML), Postman v2.1, HAR, and Insomnia, static HTML/Markdown documentation export, cURL parser, and 14 code generators.
- **Response Preview & Web Runner:** Sandboxed WebView2 Chromium preview and visualizer (JavaScript disabled by default with toggle) plus a standalone multi-tab, responsive Web Runner (`F9`, usable down to `480x360`) with DevTools, console filtering, find bar, downloads, bookmarks, device emulation, live-reload watcher, screenshot, and PDF export.
- **Headless CLI:** Dedicated Windows console-subsystem binary `APITesterCLI.exe` with native stdout/stderr, ANSI progress output, `--no-color`, and CI-ready exit codes.
- **Native Windows UI:** Light/Dark themes with live DWM title bar sync, custom frameless title bar with theme toggle, tear-off request tabs, persistent unsaved drafts, recoverable Trash, multiple Git-friendly folder workspaces, command palette (`Ctrl+P`), global search (`Ctrl+K`), and keyboard shortcut overlay (`Ctrl+/`).

## Quick Start

### Option A: Windows Installer

Run `installer/API-Tester-Setup-4.0.exe` (32.52 MB). It installs both `APITester.exe` and `APITesterCLI.exe`, creates Start Menu and optional Desktop shortcuts, optionally adds the install folder to system `PATH`, and downloads Microsoft Edge WebView2 Runtime if it is missing on the target PC.

### Option B: Portable Folder

Copy the entire `dist/` directory to any Windows 10/11 PC and run:

```powershell
.\dist\APITester.exe
```

### Headless CLI Usage

```powershell
.\dist\APITesterCLI.exe --run collection.json --env prod.json --data rows.csv --format junit --out report.xml
```

See [docs/cli-and-ci.md](docs/cli-and-ci.md) for all flags, exit codes, and CI examples.

## Building & Testing

Requires MSYS2 UCRT64 (`g++`, CMake, Ninja, Qt 6 with WebSockets and QML, libcurl, nlohmann-json, yaml-cpp, WebView2 headers).

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH="C:/msys64/ucrt64" `
  -DCMAKE_CXX_COMPILER="C:/msys64/ucrt64/bin/g++.exe"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Targets produced in `build/`:
- `APITester.exe` — Windows GUI desktop application
- `APITesterCLI.exe` — Windows console-subsystem CLI runner
- `APITesterTests.exe` — Automated unit and integration test suite (237 assertions)

## Documentation

Full documentation lives in the [docs/](docs/README.md) directory:

| Document | Contents |
| --- | --- |
| [docs/README.md](docs/README.md) | Documentation index |
| [docs/getting-started.md](docs/getting-started.md) | Installation, first launch, workspaces, and data directory layout |
| [docs/architecture.md](docs/architecture.md) | Source layout, module architecture, threading, storage, and UI system |
| [docs/http-and-auth.md](docs/http-and-auth.md) | HTTP engine, body types, SSE, mTLS, auth modes, OAuth 1.0/2.0, and JWT tool |
| [docs/scripting-and-variables.md](docs/scripting-and-variables.md) | Variables, autocomplete, DPAPI Secret Vault, and full `pm.*` JS API reference |
| [docs/protocols.md](docs/protocols.md) | WebSocket / Socket.IO, MQTT 3.1.1/5.0, and gRPC / Protobuf |
| [docs/testing-mocking-and-load.md](docs/testing-mocking-and-load.md) | Collection Runner, JSON Schema, Mock Server, Load Tester, Monitors, Diff, and Snapshots |
| [docs/openapi-codegen-and-import.md](docs/openapi-codegen-and-import.md) | Live OpenAPI Editor & sync, importers/exporters, cURL parser, and 14 code generators |
| [docs/web-runner.md](docs/web-runner.md) | Edge WebView2 Web Runner, responsive layout, DevTools, console, and live reload |
| [docs/cli-and-ci.md](docs/cli-and-ci.md) | `APITesterCLI.exe` flags, output formats, exit codes, and CI integration |
| [docs/settings-and-shortcuts.md](docs/settings-and-shortcuts.md) | All `settings.json` keys and complete keyboard shortcut reference |
| [docs/building-testing-and-packaging.md](docs/building-testing-and-packaging.md) | Build setup, CTest suite, `dist/` DLL audit, Inno Setup installer, and code signing |

## License

See [installer/LICENSE.txt](installer/LICENSE.txt) for licensing terms.
