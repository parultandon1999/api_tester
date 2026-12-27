# Architecture

API Tester is structured into three clean C++20 layers sharing a single Qt/libcurl core library, with two executable entry points (`APITester.exe` for GUI and `APITesterCLI.exe` for console) plus an automated test executable (`APITesterTests.exe`).

## High-Level Diagram

```mermaid
flowchart TD
    GUI["APITester.exe (src/main.cpp, WIN32)"] --> UI["UI Layer (src/ui/*)"]
    CLI["APITesterCLI.exe (src/cli/main.cpp, CUI)"] --> CLIR["CLI Runner (src/cli/cli_runner.cpp)"]
    TESTS["APITesterTests.exe (tests/test_main.cpp)"] --> CORE["Core Library (src/core/*)"]
    UI --> CORE
    CLIR --> CORE

    CORE --> CURL["libcurl (HTTP/1.1, HTTP/2, HTTP/3, mTLS, SigV4, SSE, gRPC)"]
    CORE --> QJS["Qt QJSEngine (pm.* JS sandbox + watchdog)"]
    CORE --> QNET["Qt Network / SSL (Mock Server, MQTT, OAuth callback)"]
    CORE --> YAML["yaml-cpp + nlohmann::ordered_json"]
    CORE --> DPAPI["Windows DPAPI (crypt32.dll)"]

    UI --> WS["Qt WebSockets (WS / Socket.IO)"]
    UI --> WV2["Edge WebView2 (Web Runner + Sandboxed Preview)"]
    UI --> DWM["Windows DWM / UxTheme (Dark/Light native title bars)"]
```

## Directory Structure

```text
cpp/
  CMakeLists.txt
  README.md
  docs/                  Documentation set (this folder)
  src/
    main.cpp             GUI entry point (startup splash spinner, theme, CLI dispatch)
    cli/
      main.cpp           Dedicated console-subsystem entry point for APITesterCLI.exe
      cli_runner.*       Argument parser, ANSI progress printer, report output
    core/                Zero-widget backend modules (shared across GUI, CLI, Tests)
    ui/                  Qt Widgets desktop UI modules
    resources/           icons.qrc, multi-res app.ico, app.rc
  tests/
    test_main.cpp        Standalone unit and integration test suite
  dist/                  Self-contained portable Windows bundle
  installer/             Inno Setup script, assets, license, and sign.ps1
```

## Core Modules (`src/core/`)

| File | Responsibility |
| --- | --- |
| `models.*` | Data structures (`KeyValue`, `CookieItem`, `RequestItem`, `Folder`, `Collection`, `InheritedContext`, `TrashItem`, `Environment`, `HistoryEntry`), `VariableResolver`, `defaultSettings()`, and atomic `Storage` |
| `secret_vault.*` | Windows DPAPI encryption/decryption (`dpapi:<base64>`) with domain entropy and `SecureZeroMemory` cleanup |
| `auth_tools.*` | RFC 5849 OAuth 1.0 signing (`HMAC-SHA256`, `HMAC-SHA1`, `PLAINTEXT`) and JWT encode/decode/constant-time verify (`HS256`, `HS384`, `HS512`, `none`) |
| `request_engine.*` | Threaded libcurl HTTP engine, timing breakdown, SSE streaming callback, cookie jar (`Max-Age` + `Expires=`), multipart MIME parts, mTLS, proxies, retries, and OAuth 2.0 token/PKCE exchanges |
| `scripts.*` | `QJSEngine` sandbox running `pm.*` pre-request and test scripts, Chai-style `pm.expect`, `pm.cookies`, `pm.info`, `pm.sendRequest`, `pm.visualizer`, `CryptoJS`, sandboxed `require()`, and timeout watchdog thread |
| `codegen.*` | 14 language code generators and multi-shell cURL parser |
| `importers.*` | Auto-detecting parser and importer for Postman v2.1, OpenAPI 3.x / Swagger 2.0 (JSON & YAML), HAR, and Insomnia, plus Postman v2.1 exporter |
| `docs_exporter.*` | Static HTML and Markdown collection documentation generator |
| `json_schema.*` | Draft-07 JSON Schema validator |
| `runner.*` | Off-UI-thread `CollectionRunner`, CSV/JSON data-file loader (RFC 4180), wire snapshot capture, and Text/JSON/JUnit/HTML report formatters |
| `mock_server.*` | Embedded `QTcpServer` mock HTTP server with `:param` / `*` matching, dynamic template variables, delays, custom headers, and CORS preflight handling |
| `load_tester.*` | Multi-threaded libcurl Virtual User load tester with ramp-up, think time, percentile computation (`p50`/`p95`/`p99`), time-series buckets, and CSV/JSON export |
| `request_diff.*` | Normalized request serializer and structured field-by-field diff comparator |
| `monitor.*` | Persistent interval-based `MonitorScheduler` running collections on background `CollectionRunner` threads and saving rolling logs to `monitors.json` |
| `mqtt_client.*` | Native MQTT 3.1.1 / 5.0 wire codec and TCP/TLS client with QoS 0/1/2, retained messages, and keep-alive timer |
| `grpc_client.*` | `.proto` parser, binary Protobuf JSON encoder/decoder, 5-byte gRPC framing, HTTP/2 `h2c`/TLS unary invocation via libcurl, and server reflection helper |
| `openapi_sync.*` | OpenAPI JSON/YAML validator and bi-directional Collection-to-OpenAPI 3.0.3 serializer |
| `workspace_manager.*` | Multi-workspace registry and plain-folder Git workspace synchronization |

## UI Modules (`src/ui/`)

| Group | Modules |
| --- | --- |
| Main Shell | `main_window.*`, `sidebar.*`, `welcome_tab.*`, `collection_tab.*`, `console_drawer.*`, `command_palette.*`, `global_search.*`, `shortcut_overlay.hpp` |
| Request & Response | `request_tab.*`, `response_viewer.*`, `sandboxed_preview.*`, `key_value_table.*`, `var_line_edit.*`, `editor.*`, `diff_dialog.*` |
| Protocols | `websocket_tab.*`, `mqtt_tab.*`, `grpc_tab.*` |
| Tools & Dialogs | `env_dialog.*`, `cookie_dialog.*`, `jwt_dialog.*`, `code_dialog.*`, `mock_server_dialog.*`, `runner_dialog.*`, `load_test_dialog.*`, `request_compare_dialog.*`, `monitor_dialog.*`, `openapi_editor_dialog.*`, `settings_dialog.*` |
| Styling & Controls | `theme.*`, `icon.*`, `fluent_icons.*`, `dialogs.*`, `toggle_switch.*`, `validators.*`, `toast.*`, `loading_overlay.*` |
| Web Runner | `web_runner.*` (dynamically loads `WebView2Loader.dll` with WRL-free COM wrappers) |

## Threading Model

- **UI Thread:** All Qt Widgets, timers, WebView2 callbacks, `QTcpServer` (Mock Server), `MqttClient`, and `WebSocketTab`.
- **Worker Pool (`RequestEngine`):** Asynchronous HTTP requests execute on a `QThreadPool` (up to 16 concurrent threads), emitting `progress`, `streamChunk`, and `finished` signals filtered by unique `requestId`.
- **Script Watchdog:** Each `QJSEngine` evaluation spawns a lightweight timer thread calling `engine.setInterrupted(true)` if the script exceeds `script_timeout` seconds.
- **Collection Runner & Monitors:** Each run executes on a dedicated `QThread` so long multi-iteration runs never freeze the UI.
- **Load Tester:** Spawns a coordinator thread plus one `std::thread` per Virtual User (1-200), aggregating latency samples under a mutex and emitting queued snapshots every 250 ms.

## Native Windows UI & Theme System

- **Centralized QSS (`src/ui/theme.cpp`):** Semantic dynamic properties (`tone`, `pill`, `invalid`) and object names (`#reqNameEdit`, `#respStatus`, `#toneBtn`, `#flat`) keep Light and Dark modes synchronized without hardcoded inline colors.
- **Custom Title Bar & Hit Testing:** `MainWindow` renders a 32 px `#customTitleBar` containing the theme toggle beside Minimize, Maximize, and Close. A global `QAbstractNativeEventFilter` (`MainWindowNcFilter`) ensures edge/corner resize and drag work smoothly even when Qt promotes descendant widgets to native HWNDs for WebView2. Maximized top-right pointer events are clamped by 2 physical pixels inside title-bar height so Fitts's Law holds at fractional DPI (125%/150%) while keeping the Close button `46x32`.
- **DWM / UxTheme Sync:** Secondary dialogs and windows have their title bars synchronized immediately on live theme switches via `dwmapi` and `uxtheme.dll` ordinals (`135`, `133`, `136`, `104`).
- **Sub-window Icons:** Secondary dialogs omit title-bar icons for a clean native look; `MainWindow` uses the app icon and `WebRunnerWindow` uses its own distinct globe icon.

## Storage & Atomicity

- Ordered JSON (`nlohmann::ordered_json`) preserves key ordering for clean diffs in Git workspaces.
- `Storage::saveJsonAtomic()` uses `QSaveFile` (write temp file, then atomic rename) and rotates `.bak` files when `backup_on_save` is enabled.
- Corrupt JSON files are moved aside to `<name>.corrupt` instead of silently discarded.
