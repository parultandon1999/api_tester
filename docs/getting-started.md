# Getting Started

This guide covers installing API Tester, launching it for the first time, organizing workspaces, and understanding where user data is stored.

## System Requirements

- **OS:** Windows 10 (64-bit) or Windows 11 (64-bit).
- **No developer tools required:** Neither GCC, Ninja, Qt, Python, nor the Visual C++ Redistributable needs to be installed on end-user machines.
- **Microsoft Edge WebView2 Runtime:** Pre-installed on Windows 11 and most updated Windows 10 PCs. Used by the **Web Runner** and the **Sandboxed Chromium Response Preview**. If missing, the HTTP/WS/MQTT/gRPC client continues to work normally and the preview falls back to `QTextBrowser`. The installer checks the registry and downloads Microsoft's Evergreen Bootstrapper only when missing.

## Installation Options

### Windows Installer (Recommended)

Run `installer/API-Tester-Setup-4.0.exe`.

The setup wizard provides:
- License agreement (`LICENSE.txt`) and release/quick-start notes.
- Installation directory selection (defaults to `C:\Program Files\API Tester`).
- Optional Desktop shortcut.
- Optional automatic download and visible installation of Microsoft Edge WebView2 Runtime if not detected.
- Optional addition of the install directory to the system `PATH` so `APITesterCLI.exe` can be called from any terminal.
- Both `APITester.exe` (GUI) and `APITesterCLI.exe` (console CLI) installed side by side.
- Uninstaller prompt before removing user data in `%USERPROFILE%\.api_tester\` (defaults to No to prevent accidental data loss).

### Portable Distribution

1. Copy or zip the entire `dist/` directory.
2. Extract it anywhere on the target Windows PC.
3. Run `APITester.exe` (or call `APITesterCLI.exe` from CMD/PowerShell).

Do not copy `APITester.exe` alone; it requires the Qt, libcurl, OpenSSL, nghttp2/3/tcp2, and `WebView2Loader.dll` files plus plugin folders (`platforms/`, `tls/`, `imageformats/`, `iconengines/`, `styles/`, `networkinformation/`, `generic/`) inside `dist/`.

## First Launch Overview

On startup, a brief centered loading spinner fades out as your saved session, collections, environments, and monitors load.

The main window contains:
- **Custom Title Bar:** Application icon, title, live Sun/Moon theme toggle button, and Minimize / Maximize / Close caption buttons.
- **Top Header Bar:** Menus (`File`, `Edit`, `Request`, `View`, `Tools`, `Help`), global search bar (`Ctrl+K`), Workspace selector, Environment switcher, and Settings button.
- **Left Navigation Rail:** Quick access to Collections, History, Runner, Environments, Cookies, WebSocket, Mock Server, Web Runner, and Settings.
- **Sidebar:** Searchable collection tree (with folders, requests, and nested overview access), History tab (filterable by method, status class, and text), and collapsible bottom accordions for Environments, Mock Server status, and recoverable Trash.
- **Tab Workspace:** Multi-tab area supporting HTTP requests, Collection/Folder Overview tabs, WebSocket tabs, MQTT tabs, gRPC tabs, and the Welcome tab.
- **Collapsible Bottom Console Drawer:** Global live wire log and script console output (`Ctrl+Alt+C`).
- **Status Bar:** Live toggles for Console Drawer, Trash count, status text, and Mock Server running port indicator.

## Workspaces

API Tester supports two workspace modes via the workspace dropdown in the header bar:
1. **Default Local Workspace:** Stored in `%USERPROFILE%\.api_tester\`.
2. **Plain-Folder Git Workspaces:** Map a workspace to any directory on disk. Collections, environments, and globals are written as clean human-readable JSON files suitable for committing to Git.

Switching workspaces reloads collections, environments, and globals from the selected location.

## Data Directory Layout

By default, user data is stored in `%USERPROFILE%\.api_tester\`:

| Path | Contents |
| --- | --- |
| `collections.json` | Saved collections, folders, requests, scripts, and collection variables |
| `environments.json` | Environments and variables (`secret = true` values encrypted via DPAPI `dpapi:`) |
| `globals.json` | Global variables (`secret = true` values encrypted via DPAPI `dpapi:`) |
| `history.json` | Request execution history (capped by `max_history`) |
| `cookies.json` | Shared HTTP cookie jar |
| `mocks.json` | Local Mock Server routes |
| `monitors.json` | Scheduled collection monitors and rolling run logs |
| `trash.json` | Soft-deleted requests, folders, and collections (up to 100 items) |
| `session.json` | Open tabs, active collection bindings, and unsaved draft flags |
| `settings.json` | Application preferences, window geometry, and splitter sizes |
| `browser.json` | Web Runner bookmarks, history, open tabs, per-host zoom, and window geometry |
| `response_snapshots.json` | Pinned response snapshots keyed by request |
| `scripts/` | Local CommonJS helper modules loaded by `require()` in `pm.*` scripts |
| `webview2/` | Persistent WebView2 browser profile (when `persistent_cookies` is enabled) |
| `webview2_preview/` | Dedicated profile for Sandboxed Response Preview |

All primary JSON files are written atomically using `QSaveFile`. When `backup_on_save` is enabled, `.bak` backups are rotated before overwriting `collections.json`, `environments.json`, `globals.json`, and `settings.json`.

## Recoverable Trash

Deleting a collection, folder, or request moves it into `trash.json` instead of permanently erasing it. Open **Tools > Recoverable Trash...** or click **Trash** in the status bar to inspect or restore deleted items.

## Next Steps

- Configure requests and auth in [HTTP Client and Authentication](http-and-auth.md).
- Set up environments, encrypted secrets, and `pm.*` scripts in [Scripting, Variables, and Secret Vault](scripting-and-variables.md).
- Explore [Keyboard Shortcuts and Settings](settings-and-shortcuts.md).
