# API Tester Documentation

Complete reference documentation for **API Tester 4.0 (C++20 / Qt 6)**.

## Index

1. [Getting Started](getting-started.md) — Installer vs portable deployment, prerequisites, first launch, workspaces, and data directory structure.
2. [Architecture](architecture.md) — Module layout (`core/`, `ui/`, `cli/`, `tests/`), component diagram, threading model, atomic storage, and native Windows UI integration.
3. [HTTP Client and Authentication](http-and-auth.md) — HTTP/1.1/2/3 engine, request body modes, multipart uploads, GraphQL, SSE streaming, mTLS, cookies, all auth modes (including OAuth 1.0 and OAuth 2.0 PKCE), and JWT Builder/Decoder/Verifier.
4. [Scripting, Variables, and Secret Vault](scripting-and-variables.md) — Variable scopes and resolution order, dynamic variables, inline autocomplete, Windows DPAPI Secret Vault, and complete `pm.*` JavaScript API reference.
5. [Additional Protocols (WebSocket, MQTT, gRPC)](protocols.md) — WebSocket / Socket.IO, native MQTT 3.1.1/5.0 client, and native gRPC / Protobuf client with `.proto` parsing and reflection.
6. [Testing, Mocking, Load Testing, and Monitors](testing-mocking-and-load.md) — Interactive Collection Runner dashboard, CSV/JSON data-driven runs, Draft-07 JSON Schema validation, Local Mock Server, VU Load Tester, Scheduled Monitors, Request-vs-Request Diff, and Response Snapshots.
7. [OpenAPI Sync, Import/Export, and Code Generation](openapi-codegen-and-import.md) — Live split-pane OpenAPI Editor with bi-directional Collection sync, import/export formats, HTML/Markdown docs export, cURL parser, and 14 code generators.
8. [Web Runner](web-runner.md) — Embedded Edge WebView2 Chromium browser, tabs, responsive layout breakpoints, DevTools, console filtering, find bar, downloads, bookmarks, device emulation, live reload, screenshot, and PDF export.
9. [Headless CLI and CI Integration](cli-and-ci.md) — Dedicated `APITesterCLI.exe` console binary, flags, report formats, exit codes, ANSI colors, and CI pipeline examples.
10. [Settings and Keyboard Shortcuts](settings-and-shortcuts.md) — Complete `settings.json` key reference and keyboard shortcut tables.
11. [Building, Testing, and Packaging](building-testing-and-packaging.md) — MSYS2 UCRT64 toolchain, CMake/Ninja build, `APITesterTests` (`ctest`), DLL closure verification, Inno Setup installer, and code signing guide.

Return to the project overview: [../README.md](../README.md).
