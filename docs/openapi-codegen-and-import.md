# OpenAPI Sync, Import/Export, and Code Generation

## Live Split-Pane OpenAPI Editor and Bi-Directional Sync

Open via **Tools > OpenAPI Live Editor & Sync...**.

Provides a split-pane YAML/JSON specification editor paired with live validation and collection synchronization:
- **Debounced Live Validation:** Parses JSON or YAML (via `yaml-cpp`) as you type, checks required `openapi` (3.x) / `swagger` (2.0), `info`, and `paths` fields, and lists errors and warnings.
- **Live Endpoint Preview Tree:** Displays every parsed HTTP method and path with color-coded method badges.
- **Pull <- Collection:** Generates a clean OpenAPI 3.0.3 YAML specification from any existing collection (including query params, JSON/raw request body examples, descriptions, and server URL from `base_url`/`host` collection variables).
- **Sync -> Collection:** Imports/updates the target collection in the sidebar (matching by name, preserving the workspace immediately).
- **Open / Save File:** Read or write `.yaml`, `.yml`, or `.json` specs directly on disk.

## Import Formats

Import via **File > Import**, the sidebar import action, or by **dragging and dropping** `.json`, `.yaml`, `.yml`, or `.har` files directly onto the main window.

Auto-detected formats:
- **API Tester Collection JSON** (single collection object or array)
- **Postman Collection v2.1** (folders, requests, headers, query params, bodies, GraphQL, auth, and `prerequest`/`test` JavaScript events)
- **OpenAPI 3.x / Swagger 2.0** (JSON and YAML)
- **HAR (HTTP Archive)** (groups requests into folders by hostname, skips pseudo-headers and hop-by-hop headers)
- **Insomnia v4 Export** (workspaces, folders, requests, headers, params, bodies)

## Export Formats

- **Postman Collection v2.1 JSON** (`File > Export` or sidebar collection context menu)
- **API Documentation (HTML / Markdown)** (sidebar collection menu -> **Export Documentation...**)
- **Full Workspace Backup** (`collections`, `environments`, `globals`, `settings`, `browser`, and `cookies` in one JSON bundle with Export/Restore)

## cURL Parser

Open **Import cURL...** from the request tab Send dropdown or Welcome tab.

Supports:
- POSIX backslash (`\`) continuations
- Windows CMD caret (`^`) continuations
- PowerShell backtick (`` ` ``) continuations
- ANSI-C quoting (`$'...'`)
- Methods, headers (`-H`), query/URL, JSON/raw/form-data (`-d`, `--data-raw`, `-F`), basic auth (`-u`), and proxy (`-x`)

## Code Generators (14 Languages)

Open via **Generate Code** (`Ctrl+G`) in any request tab:

1. `cURL` (supports Basic, Digest, NTLM, AWS SigV4, proxy, form-data, `-k`, `-L`, `--max-time`)
2. `C++ (libcurl)`
3. `HTTPie`
4. `Python (requests)`
5. `Python (httpx)`
6. `JavaScript (fetch)`
7. `JavaScript (axios)`
8. `Go (net/http)`
9. `Java (HttpClient)`
10. `C# (HttpClient)`
11. `PHP (cURL)`
12. `Ruby (net/http)`
13. `Rust (reqwest)`
14. `PowerShell`
