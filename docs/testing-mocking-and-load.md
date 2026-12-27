# Testing, Mocking, Load Testing, and Monitors

## Interactive Collection Runner (`Ctrl+R`)

Open via the left rail (**Runner**), **Request > Run Collection**, or right-clicking any collection or folder in the sidebar.

### Features
- **Iterations & Delay:** Run 1 to 500 iterations with configurable per-request delay (ms) and **Stop on failure** toggle.
- **Data-Driven Runs (CSV / JSON):** Click **Data file (CSV/JSON)...** to load an RFC-4180 CSV file or JSON array of objects. Each row runs as one iteration and exposes columns as `{{column}}` variables and `pm.iterationData.get("column")`.
- **Progress Bar & Live Filters:** Visual progress bar plus live **`All` / `Passed` / `Failed`** filter buttons with running counts.
- **Timing Bar Chart:** Compact `QPainter` bar chart showing per-request response time colored by pass/fail status.
- **Clickable Wire Inspector:** Select any row to inspect three tabs below the table:
  - **Tests & Console:** Assertion pass/fail results, failure details, and `console.log()` output.
  - **Sent Request:** Exact resolved method, URL, headers, and body sent.
  - **Response Wire:** HTTP status, elapsed time, bytes, response headers, and body.
- **Variable Chaining:** `pm.environment.set()` and `pm.globals.set()` changes made during a run persist and propagate back to the main window on completion.
- **Report Export:** Save results as **HTML**, **JSON**, **JUnit XML**, or **Text**.

## JSON Schema Validation

Available in two places:
1. **Response Viewer > Schema tab:** Paste or load a Draft-07 JSON Schema file and click **Validate Response** to check required fields, types, nesting, and constraints.
2. **Test Scripts:** Call `pm.response.to.have.jsonSchema(schemaObjOrString)` inside `pm.test(...)`.

## Local Mock Server (`Ctrl+Shift+M`)

Open via **Tools > Local Mock Server...**, the left rail (`Mock`), or the status-bar indicator.

- Embedded `QTcpServer` listening on `127.0.0.1:<port>` (persisted in `mocks.json`).
- Supports HTTP methods or `ANY`, exact paths, path parameters (`/api/users/:id`), and trailing wildcard prefixes (`/api/*`).
- Response body templates expand `{{param}}`, `{{$method}}`, `{{$path}}`, `{{$timestamp}}`, and `{{$isoTimestamp}}`.
- Configurable status code, `Content-Type`, custom headers (including `Set-Cookie`), simulated latency delay (ms), and automatic CORS preflight (`OPTIONS` -> `204`).
- Live request log showing timestamp, method, path, status, and matched route.
- Create routes rapidly from any pinned response snapshot via **Examples > Create Mock Route from Snapshot**.

## Performance / VU Load Tester

Open via **Tools > Performance / Load Tester...**.

Multi-threaded load testing engine powered by libcurl (`src/core/load_tester.cpp`).

### Configuration
- **Target Request:** Current active request tab or any saved request across all collections.
- **Virtual Users (VUs):** 1 to 200 concurrent worker threads.
- **Duration (s):** 1 to 3600 seconds.
- **Ramp-up (s):** Linearly staggers VU startup across the ramp-up window.
- **Think Time (ms):** Optional pause between iterations per VU.
- **Max Requests:** Optional total request cap (`0` = unlimited until duration ends).

### Live Metrics and Chart
- KPI cards updated every 250 ms: **Requests**, **RPS**, **Error Rate (%)**, **Avg (ms)**, **p50 (ms)**, **p95 (ms)**, and **p99 (ms)**.
- Custom `QPainter` chart displaying **avg latency** (green line), **p95 latency** (amber line), and **requests/second / error bars**.
- HTTP status code distribution table (including Network/Timeout errors as `0`).
- **Export JSON...** and **Export CSV...** buttons save full metrics and per-second timeline buckets.

## Scheduled Collection Monitors

Open via **Tools > Scheduled Monitors...**.

- Persists monitor jobs and up to 50 recent run logs per job in `monitors.json`.
- Select any collection, optional environment, interval (10 seconds to 7 days), and enable/disable toggle.
- Runs automatically in the background while API Tester is open; emits toast notifications on pass or failure.
- Supports immediate **Run Now** execution and per-job pass/fail history review.

## Request-vs-Request Diff

Open via **Tools > Compare Requests...**.

- Select any two saved requests (**A** and **B**) with a one-click swap button.
- Displays a structured color-coded table of every difference across **General** (method, URL), **Auth**, **Params**, **Headers** (secret values masked), **Body** / GraphQL / form-data, **Scripts**, and **Settings**.
- Click **Open Side-by-Side LCS Diff...** to launch the full line-by-line LCS diff viewer with synchronized scrolling and prev/next change navigation.

## Response Snapshots and Diff

- Click **Pin** in the Response Viewer to save the current response into `response_snapshots.json`.
- Open the **Examples** dropdown to:
  - **Diff current vs. this snapshot** (LCS side-by-side comparison).
  - **View in response pane** (inspect saved snapshot without re-sending).
  - **Create Mock Route from Snapshot** (saves directly to `mocks.json`).
  - **Delete snapshot**.
