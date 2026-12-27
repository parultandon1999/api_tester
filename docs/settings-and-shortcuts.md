# Settings and Keyboard Shortcuts

## Configuration File (`settings.json`)

Preferences are stored in `%USERPROFILE%\.api_tester\settings.json` and edited through **Settings** (`Ctrl+,`). Reset/Restore Defaults reloads both widget values and editable header tables (`default_headers` and `web_custom_headers`).

### Appearance

| Key | Default | Description |
| --- | --- | --- |
| `theme` | `"dark"` | `"dark"` or `"light"` (synced live across title bars and all open windows) |
| `accent` | `"blue"` | Accent color preset |
| `density` | `"normal"` | UI density mode |
| `font_size` | `10` | Base editor font size (pt) |
| `mono_font` | `""` | Custom monospace font family override |
| `ui_font` | `""` | Custom UI font family override |
| `show_toolbar` | `true` | Show/hide toolbar |
| `show_statusbar` | `true` | Show/hide docked bottom status/utility bar |
| `tab_position` | `"top"` | Tab bar position: `"top"`, `"bottom"`, `"left"`, or `"right"` |
| `layout_orientation` | `"vertical"` | Request/Response split: `"vertical"` (Top/Bottom) or `"horizontal"` (Side-by-Side) |

### Editor

| Key | Default | Description |
| --- | --- | --- |
| `editor_word_wrap` | `false` | Wrap long lines in code editors |
| `editor_line_numbers` | `true` | Show line number gutter |
| `editor_tab_width` | `2` | Spaces per Tab indentation |
| `editor_auto_pairs` | `true` | Auto-close `{`, `[`, `(`, and `"` |
| `editor_format_on_load` | `false` | Pretty-print JSON bodies when opening saved requests |

### Requests and Scripting

| Key | Default | Description |
| --- | --- | --- |
| `timeout` | `30` | Default request timeout (seconds) |
| `follow_redirects` | `true` | Follow HTTP redirects by default |
| `verify_ssl` | `true` | Verify TLS certificates by default |
| `http2` | `true` | Enable HTTP/2 by default |
| `send_cookies` | `true` | Send/store cookies from shared jar |
| `proxy` | `""` | Default proxy URL |
| `max_retries` | `0` | Default retry count for transient failures |
| `max_body_mb` | `25` | Response body truncation cap (MB) |
| `default_headers` | `[]` | Default headers applied to new requests |
| `script_timeout` | `5` | `pm.*` JavaScript watchdog timeout (seconds) |
| `stop_on_test_failure` | `false` | Default Collection Runner bail setting |

### Web Runner (WebView2)

| Key | Default | Description |
| --- | --- | --- |
| `web_runner_home` | `"http://localhost:3000"` | Default home URL for new tabs |
| `web_runner_search` | `"https://duckduckgo.com/?q="` | Search engine prefix for non-URL queries |
| `devtools_side` | `"right"` | Dock side for console panel (`"right"` or `"bottom"`) |
| `ignore_cert_errors` | `true` | Hook `ServerCertificateErrorDetected` to allow localhost self-signed certs |
| `persistent_cookies` | `true` | Use persistent `webview2/` profile directory |
| `web_cache_mb` | `250` | Disk cache cap passed via WebView2 environment options |
| `gpu_mode` | `"auto"` | GPU acceleration mode passed via Chromium args |
| `smooth_scrolling` | `true` | Smooth scrolling Chromium flag |
| `freeze_background_tabs` | `true` | Suspend background Web Runner tabs |
| `mute_background_tabs` | `false` | Mute audio in background Web Runner tabs |
| `web_default_zoom` | `100` | Default zoom percentage |
| `web_block_images` | `false` | Intercept and block image requests in WebView2 |
| `web_disable_js` | `false` | Disable JavaScript in WebView2 |
| `web_user_agent` | `""` | Custom User-Agent override |
| `web_custom_headers` | `[]` | Custom headers injected into WebView2 requests |
| `web_restore_tabs` | `true` | Restore previously open Web Runner tabs on launch |
| `web_show_bookmarks` | `true` | Show/hide bookmarks bar |
| `web_live_reload_path` | `""` | Folder watched recursively for live reload |
| `web_live_reload` | `false` | Enable/disable live reload watcher |
| `extra_chromium_flags` | `""` | Extra command-line flags passed to WebView2 |
| `verbose_logging` | `false` | Enable verbose Chromium logging |

### Data and Persistence

| Key | Default | Description |
| --- | --- | --- |
| `auto_save` | `true` | Automatically save dirty state |
| `restore_tabs` | `true` | Restore open request tabs and unsaved drafts from `session.json` |
| `max_history` | `300` | Maximum entries retained in `history.json` |
| `max_browser_history` | `500` | Maximum Web Runner history entries |
| `confirm_on_quit` | `true` | Prompt before quitting with unsaved request tabs |
| `backup_on_save` | `true` | Rotate `.bak` backups on atomic writes |

Window state keys (`window_geometry`, `window_maximized`, `splitter_sizes`) are also saved automatically on exit.

## Keyboard Shortcuts

Press **`Ctrl+/`** inside the main window anytime to display the interactive cheat-sheet overlay.

### Main Window

| Shortcut | Action |
| --- | --- |
| `Ctrl+Enter` | Send current request |
| `Esc` | Cancel in-flight request or close popup |
| `Ctrl+Space` | Trigger `{{var}}` / `pm.*` / GraphQL autocomplete |
| `Ctrl+N` | New request tab |
| `Ctrl+W` | Close current tab |
| `Ctrl+1` ... `Ctrl+9` | Switch to tab 1-9 |
| `Alt+Left` / `Alt+Right` | Navigate visited tab history |
| `Ctrl+S` | Save request to collection |
| `Ctrl+K` | Global search across all collections |
| `Ctrl+P` | Command palette |
| `Ctrl+G` | Generate code snippet |
| `Ctrl+R` | Run collection |
| `Ctrl+E` | Environments & Globals vault |
| `Ctrl+Shift+K` | Cookie Manager |
| `Ctrl+Shift+J` | JWT Builder / Decoder / Verifier |
| `Ctrl+Shift+M` | Local Mock Server |
| `Ctrl+Shift+T` | New WebSocket / Socket.IO tab |
| `Ctrl+Alt+C` | Toggle global Console & Wire Log drawer |
| `F9` | Open Web Runner window |
| `Ctrl+,` | Open Settings |
| `Ctrl+/` | Open Keyboard Shortcut Cheat Sheet |
| `F1` | Open Settings Shortcuts page |

### Web Runner

| Shortcut | Action |
| --- | --- |
| `Alt+Left` / `Alt+Right` | Back / Forward |
| `F5` / `Ctrl+F5` | Reload / Hard reload (bypass cache) |
| `Ctrl+T` | New tab |
| `Ctrl+Shift+T` | Reopen closed tab |
| `Ctrl+D` | Toggle bookmark |
| `Ctrl+F` | Toggle find bar |
| `Ctrl+Shift+A` | Send current URL to API Tester |
| `Ctrl+Shift+J` | Toggle console panel |
| `F12` | Open Chromium DevTools |
| `F11` / `Esc` | Enter / exit presentation fullscreen |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | Zoom in / out / reset |
