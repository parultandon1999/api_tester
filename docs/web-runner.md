# Web Runner

The Web Runner is an embedded multi-tab **Microsoft Edge WebView2** (Chromium) browser designed for previewing local dev servers, frontend apps, and OAuth login flows alongside your API requests. It opens either as a dedicated window (`F9`) with its own globe icon or docked inside the main window.

## Key Capabilities

- **Smart URL Bar & Dev Server Presets:** Accepts full URLs, shorthand ports (`:3000`, `:5173`), or search queries (`web_runner_search`). Includes preset dev-server shortcuts and a **Scan localhost ports...** detector.
- **Origin / Security Pill:** Displays `LOCAL`, `HTTPS`, `HTTP`, `FILE`, or `PAGE` before the address bar with a quick origin actions menu.
- **2 px Loading Progress Bar:** Subtle progress indicator directly below the toolbar.
- **Multi-Tab Controls:** Tab drag-reordering, elided titles with scroll buttons, `+` button in the corner, **Duplicate tab**, **Pin / Unpin tab** (prevents accidental closing), **Mute / Unmute tab**, **Close others**, and **Reopen closed tab** (`Ctrl+Shift+T`).
- **Force Dark Preview CSS:** Toggle per-tab CSS dark inversion for light-only dev sites.
- **DevTools & Console:** Open Chromium DevTools (`F12`), or use the docked Console panel (`Ctrl+Shift+J`) with level filter (`All`, `Errors`, `Warnings`, `Logs`), text filter, error badge counter, and interactive JavaScript eval input.
- **Device Emulation & Zoom:** Viewport preset selector plus zoom controls (`Ctrl+=`, `Ctrl+-`, `Ctrl+0`) persisted **per host** in `browser.json`.
- **Find Bar (`Ctrl+F`):** Match-case toggle, live `current/total` match count, and prev/next navigation.
- **Downloads Panel:** Tracks download progress, completion/interruption colors, cancel action, and **Open containing folder**.
- **Bookmarks Bar:** Add/remove bookmarks (`Ctrl+D`) synced to `browser.json`.
- **Live-Reload Folder Watcher:** Recursively watches a configured project folder (`web_live_reload_path`, including subdirectories) and auto-reloads on file edits.
- **Auto-Reload Menu:** Interval reload (`Off`, `1s`, `2s`, `5s`, `15s`, `60s`) per tab.
- **Screenshot & PDF Export:** Save PNG screenshot, **Copy screenshot to clipboard**, or **Save page as PDF...**.
- **Send to API Tester Bridge (`Ctrl+Shift+A`):** Opens the active Web Runner URL directly inside a new API Tester request tab.
- **Presentation Fullscreen (`F11` / `Esc`):** Hides chrome for full-screen demos and restores previous geometry cleanly.

## Responsive Layout

The Web Runner window supports resizing cleanly down to **`480 x 360`** without clipping toolbar buttons or collapsing the address bar. Secondary toolbar controls automatically fold away at progressive width breakpoints while remaining accessible inside the overflow menu (`...`):

| Window Width | Behavior |
| --- | --- |
| `< 1180 px` | Zoom buttons and label fold into `... > Zoom` |
| `< 1120 px` | Device combo folds into `... > Viewport / Device` |
| `< 1040 px` | Fullscreen button folds into `...` |
| `< 980 px` | Dev servers preset combo hides |
| `< 920 px` | DevTools button folds into `...` |
| `< 880 px` | Console button folds into `...` |
| `< 760 px` | Home button hides |
| `< 720 px` | Send-to-API button stays in `...` |
| `< 680 px` | Bookmark star folds into `...` |
| `< 620 px` | Origin/security pill hides |
| `< 600 px` | Bookmarks bar hides |

At minimum width (`480 px`), **Back**, **Forward**, **Reload**, the expanding **URL bar**, and the **`...` More menu** remain cleanly visible and interactive.

## Sandboxed Response Preview (`SandboxedPreview`)

Separate from the full Web Runner browser, the Response Viewer's **Preview** and **Visualize** tabs use a hardened `SandboxedPreview` WebView2 control (`src/ui/sandboxed_preview.cpp`):
- JavaScript is **disabled by default** (toggleable via **Allow scripts**).
- Host objects and web messages are disabled.
- External navigations and popup windows are blocked and routed to the OS default browser.
- Large HTML/SVG responses (>1.5 MB) and PDFs automatically spill to temporary files cleaned up on clear/close.
- Gracefully falls back to `QTextBrowser` when WebView2 Runtime is absent.

## WebView2 Lifetime & Safety

- All async WebView2 creation callbacks capture `QPointer<WebTab>` / `QPointer<SandboxedPreview>` to prevent use-after-free crashes if a tab closes during initialization.
- All COM handlers strictly validate `REFIID` in `QueryInterface` and return `E_NOINTERFACE` for unknown interfaces.
- `hardReload()` bypasses browser cache properly.
