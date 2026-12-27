# Headless CLI and CI Integration

API Tester ships a dedicated Windows **console-subsystem** executable, **`APITesterCLI.exe`**, sharing the exact same core engine, importers, `pm.*` JavaScript sandbox, and report formatters as the GUI app.

Because it is compiled as a true `Windows CUI` executable (`WIN32_EXECUTABLE OFF`), stdout, stderr, ANSI colors, pipes, and exit codes behave natively in CMD, PowerShell, and CI/CD runners.

## Basic Usage

```powershell
APITesterCLI.exe --run collection.json
```

## Command-Line Options

| Flag | Description |
| --- | --- |
| `-h`, `--help` | Print command-line usage and exit `0` |
| `-v`, `--version` | Print application version (`APITester 4.0`) and exit `0` |
| `--run <file>` | Required. Path to collection file (API Tester JSON, Postman v2.1, OpenAPI JSON/YAML, HAR, Insomnia) |
| `--env <file>` | Optional path to environment JSON file (API Tester, Postman `values`, or flat key-value object) |
| `--globals <file>` | Optional path to globals JSON array |
| `--data <file>` | Optional path to CSV (RFC 4180) or JSON array iteration data file for data-driven runs |
| `--format <fmt>` | Report format: `text` (default), `json`, `junit`, or `html` |
| `--out <file>` | Write report output to a file instead of stdout |
| `--bail` | Stop executing on the first failed request or test |
| `--timeout <sec>` | Default request timeout in seconds (default `30`) |
| `--no-color` | Disable ANSI color codes in terminal output |

Note: ANSI colors are enabled automatically when `stdout` is an interactive TTY and disabled when writing to `--out` or redirected pipes.

## Exit Codes

| Code | Meaning |
| --- | --- |
| `0` | All requests and test assertions passed |
| `1` | One or more requests or test assertions failed |
| `2` | Invalid arguments, missing file, parse error, or empty collection |

## Examples

### Data-Driven Run with JUnit XML Report

```powershell
APITesterCLI.exe `
  --run tests/users.postman_collection.json `
  --env tests/staging.env.json `
  --data tests/users.csv `
  --bail `
  --format junit `
  --out artifacts/junit.xml
```

### JSON Output in Pipelines

```powershell
APITesterCLI.exe --run api.yaml --format json --out artifacts/report.json --no-color
```

### GitHub Actions Example

```yaml
- name: Run API tests
  shell: pwsh
  run: |
    .\APITesterCLI.exe --run ./tests/api_collection.json --env ./tests/ci_env.json --format junit --out ./results/api-tests.xml
```

## Note on `APITester.exe --run`

The GUI executable (`APITester.exe`) also accepts `--run` flags for backwards compatibility, but prefer `APITesterCLI.exe` for interactive terminals, pipes, and CI/CD because `APITester.exe` uses the Windows GUI subsystem.
