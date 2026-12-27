# HTTP Client and Authentication

API Tester uses **libcurl** for HTTP transport, supporting HTTP/1.1, HTTP/2, HTTP/3 (QUIC), TLS/mTLS, proxies, retries, cookies, and Server-Sent Events (SSE).

## Request Builder

Each request tab contains:
- **Breadcrumb & Inline Rename:** Shows `Collection / Folder / Request` above the URL bar with inline editing.
- **Method Selector:** `GET`, `POST`, `PUT`, `PATCH`, `DELETE`, `HEAD`, `OPTIONS`, `TRACE` (color-coded).
- **URL Bar (`VarLineEdit`):** Inline color-coded `{{variable}}` chips (green = resolved, red = undefined), hover preview tooltip, `Ctrl+Click` quick edit, and `{{var}}` autocomplete popup (`Ctrl+Space` or type `{{`).
- **Split Send Button:** `Send` (`Ctrl+Enter`) plus quick menu (Save, Generate Code, Extract `?query` from URL, Import/Copy cURL, Format/Minify JSON, Clear response).
- **Layout Toggle:** Switch request/response panes between Top/Bottom and Side-by-Side.
- **Detach Tab:** Right-click any request tab and choose **Open in Separate Window**.

## Request Body Modes

| Mode | Description |
| --- | --- |
| `none` | No request body |
| `json` | JSON editor with syntax highlighting, validation, Format, and Minify; auto-adds `Content-Type: application/json` |
| `raw` | Plain text or arbitrary payload (`text/plain; charset=utf-8` default) |
| `x-www-form-urlencoded` | Key-value table encoded as form query data |
| `form-data` | Multipart upload table with text/file rows, multi-file **Add files...** picker, `[FILE] name (size)` display badges, and optional per-part **Content-Type** column (MIME autocomplete) mapped directly to `curl_mime_type()` |
| `graphql` | Split Query + Variables JSON editors with **Introspect Schema** explorer (types, fields, args, docs, double-click to insert, and feeds GraphQL editor autocomplete) |
| `binary` | Sends a chosen local file verbatim as the request body with auto-detected MIME type |

## Per-Request Transport Settings

Located on the **Settings** tab inside each request:
- **Timeout:** 1 to 3600 seconds.
- **Retries:** 0 to 10 automatic retries with exponential backoff (250 ms base, capped at 2000 ms) for network failures.
- **Follow Redirects:** Toggle redirect following (up to 20 hops); full redirect chain is recorded in the **Timing** tab.
- **Verify TLS Certificates:** Enable/disable peer and host verification.
- **HTTP/2:** Use `CURL_HTTP_VERSION_2TLS` (on by default).
- **HTTP/3 (QUIC):** Use `CURL_HTTP_VERSION_3` (falls back gracefully if the server does not support HTTP/3).
- **Send and Store Cookies:** Sends matching cookies from the shared jar and stores `Set-Cookie` responses (supports both `Max-Age` and `Expires=` dates).
- **Stream SSE:** Adds `Accept: text/event-stream` and streams chunks live into the **Stream** tab as formatted event cards (`event:`, `id:`, `data:`) or raw chunks.
- **Proxy:** Per-request proxy URL override (validated live).
- **Client Certificates (mTLS):** Client certificate (`.pem`/`.crt`/`.pfx`/`.p12`), private key (`.key`), optional passphrase, and custom CA bundle path.

## Live Input Validation

URL, proxy, certificate path, and header name/value fields run live non-blocking validation. Invalid fields display a subtle red outline and tooltip explaining the issue before sending.

## Authentication Modes

Set authentication per request, or configure once on a Collection or Folder and choose `inherit`:

| Mode | Details |
| --- | --- |
| `inherit` | Walks up parent folders to the collection root to inherit auth and chain pre-request/test scripts |
| `none` | No authentication applied |
| `bearer` | Adds `Authorization: Bearer <token>`. Includes Show/Hide toggle and **JWT Tool...** button |
| `basic` | HTTP Basic authentication via libcurl |
| `digest` | HTTP Digest challenge/response via libcurl |
| `ntlm` | NTLM authentication via libcurl |
| `api-key` | Adds custom key/value as either an HTTP header or query parameter |
| `aws-sigv4` | Native libcurl `CURLOPT_AWS_SIGV4` signing with Access Key, Secret Key, Region, Service, and optional Session Token |
| `oauth1` | RFC 5849 signing (`HMAC-SHA256`, `HMAC-SHA1`, or `PLAINTEXT`) placed in `Authorization` header or query parameters with optional realm |
| `oauth2` | Supports `client_credentials`, `password`, and `authorization_code_pkce` (local `127.0.0.1` callback listener with optional built-in WebView2 login window that auto-closes on callback). Exchanges and applies token as Bearer auth |

## JWT Builder / Decoder / Verifier

Open via **JWT Tool...** beside the Bearer token field, **Tools > JWT Builder / Decoder...** (`Ctrl+Shift+J`), or by right-clicking any JWT-shaped string in the **JSON Tree** response viewer and selecting **Inspect JWT...**.

Capabilities:
- Live decode of Header and Payload JSON (automatically strips leading `Bearer ` prefix).
- Standard claim summary: `iss`, `sub`, `aud`, `jti`, `iat`, `nbf`, `exp` (with expiration status).
- Build and sign tokens using `HS256`, `HS384`, `HS512`, or unsigned `none`.
- Constant-time HMAC signature verification with live claim time validation.
- One-click **Apply as Bearer Token** when opened from a request tab.

## Response Viewer

- **Status Pills:** Status code/reason, elapsed ms, response size, HTTP version, detected format (`JSON`/`HTML`/`XML`/`SSE`/`TEXT`), and test pass count.
- **Tabs:**
  - **Pretty:** Syntax-highlighted editor with regex highlight-all search, wrap toggle, and `{{var}}` hover preview.
  - **Tree:** Collapsible JSON tree with filter, JSONPath query (supports `$.items[0].id` and `[*]` wildcards), right-click **Set as Environment/Global Variable**, and **Inspect JWT...**.
  - **Raw:** Unformatted raw text.
  - **Stream:** Live SSE formatted event cards and raw chunk view.
  - **Preview:** Sandboxed Edge WebView2 Chromium preview for HTML, CSS, SVG, PDF, and images (JavaScript disabled by default; toggle via **Allow scripts**, zoom controls, and **Open in browser**).
  - **Visualize:** Sandboxed preview rendering HTML generated by `pm.visualizer.set()`.
  - **Schema:** Interactive Draft-07 JSON Schema validator.
  - **Headers / Cookies:** Searchable tables.
  - **Tests:** Ordered PASS/FAIL assertion list with failure details.
  - **Timing:** Exact libcurl timing breakdown chart (DNS Lookup, TCP Connect, TLS Handshake, TTFB, Content Download, Overhead), redirect chain, retry count, and final URL.
  - **Console:** Script `console.log()` output and errors.
- **Diff & Snapshots:** Pin responses under **Examples**, compare against the previous response or any snapshot using LCS side-by-side Diff, or create a Mock Server route directly from a snapshot.
