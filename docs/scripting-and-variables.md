# Scripting, Variables, and Secret Vault

## Variable Scopes and Precedence

Variables are referenced using `{{variable_name}}` in URLs, params, headers, auth fields, bodies, GraphQL queries/variables, form-data, and certificate/proxy fields.

Resolution precedence (highest to lowest):
1. **Runtime / Iteration Data** (CSV or JSON rows during Collection Runner execution)
2. **Active Environment** (`environments.json`)
3. **Collection Variables** (defined on the Collection Overview tab)
4. **Global Variables** (`globals.json`)

Recursive nested references are expanded up to 8 levels deep. Unresolved variables are tracked and flagged visually in red inside the URL bar; sending a request with undefined variables in the URL prompts for confirmation.

## Dynamic Variables

| Token | Output |
| --- | --- |
| `{{$uuid}}` / `{{$guid}}` | Random UUID v4 |
| `{{$timestamp}}` | Current Unix epoch seconds |
| `{{$isoTimestamp}}` | Current UTC ISO-8601 timestamp |
| `{{$randomInt}}` | Random integer |
| `{{$randomEmail}}` | Generated sample email address |

## Inline Chips and Autocomplete

- **URL Bar (`VarLineEdit`):** Highlights resolved tokens green and undefined tokens red. Hover to inspect resolved values; `Ctrl+Click` or right-click to edit the variable in the active environment. Type `{{` or press `Ctrl+Space` for autocomplete.
- **Headers / Params / Form-Data Tables:** Value cells provide `{{var}}` `QCompleter` suggestions. Key cells on Headers provide common HTTP header names.
- **Code Editors (`CodeEditor`):** Context-aware inline autocomplete for:
  - `{{var}}` and dynamic tokens in all editors
  - `pm.*` scripting APIs in JavaScript editors
  - GraphQL keywords plus introspected schema types, fields, and arguments in GraphQL query editors

## Windows DPAPI Secret Vault

Variables marked with the **Secret** checkbox in Environment or Global tables are protected in two ways:
1. **Masked UI Display:** Secret values render as bullets (`••••••`). Double-clicking edits the real stored value (with a reveal toggle) and never overwrites secrets with bullet characters.
2. **Encrypted at Rest (Windows DPAPI):** On save, `src/core/secret_vault.cpp` encrypts secret values with Windows `CryptProtectData` (`crypt32.dll`, scoped to the current Windows user account and app entropy) and stores them as `dpapi:<base64>` in `environments.json` and `globals.json`.
   - On load, `dpapi:` entries are transparently decrypted back to memory (`SecureZeroMemory` wipes raw buffers before freeing).
   - Legacy plaintext JSON files continue to load cleanly and migrate to `dpapi:` format on next save.
   - Note: Because DPAPI ties keys to your Windows user profile, copying `environments.json` to another user account or PC will not decrypt those secret values. Use **Environments** export only when sharing non-secret configuration or re-enter secrets on the destination machine.

## JavaScript `pm.*` Scripting Sandbox

Pre-request and post-response test scripts execute in a pure-C++ **Qt `QJSEngine`** sandbox with zero external Python/Node dependency. A background watchdog thread calls `engine.setInterrupted(true)` if execution exceeds `script_timeout` seconds (default `5` s).

### Inherited Scripts

Scripts defined on a **Collection** or parent **Folder** automatically run before a child request's own scripts (`collection -> folder -> subfolder -> request`).

### Globals and Objects

| Object / Function | Description |
| --- | --- |
| `pm.request` | `name`, `method`, `url`, `body`, `headers`, `params`, `addHeader(k, v)`, `removeHeader(k)` (mutable in pre-request scripts) |
| `pm.response` | `code`, `status`, `headers`, `cookies`, `responseTime`, `size`, `url`, `text()`, `json()`, `header(name, def)`, `to.have.status(code)`, `to.have.header(name)`, `to.have.jsonSchema(schema)`, `to.be.ok`, `to.be.json` |
| `pm.environment` | `get(k, def)`, `set(k, v)`, `unset(k)`, `has(k)`, `clear()`, `toObject()` |
| `pm.globals` | Same API as `pm.environment`; changes propagate across all tabs, Runner, and `globals.json` |
| `pm.cookies` | `get(k, def)`, `has(k)`, `all()`, `toObject()`, `set(k, v)`, `upsert(k, v)`, `remove(k)`, `unset(k)`, `clear()`, `jar()` (mutations sync back to the shared cookie jar) |
| `pm.iterationData` | Read-only access to the active CSV/JSON row (`get`, `has`, `toObject`) |
| `pm.info` | `requestName`, `requestId`, `eventName` (`"prerequest"` or `"test"`), `iteration`, `iterationCount` |
| `pm.test(name, fn)` | Records a named PASS/FAIL test assertion (catches thrown errors) |
| `pm.expect(value)` | Chai-style assertions (see below) |
| `pm.sendRequest(urlOrOpts, cb)` | Performs a synchronous HTTP request via libcurl inside a script and invokes `cb(err, res)` |
| `pm.visualizer.set(tpl, data)` | Renders Mustache-style HTML (`{{key}}`, `{{#each list}}...{{/each}}`) into the sandboxed **Visualize** tab |
| `pm.visualizer.clear()` | Clears the **Visualize** tab |
| `data` | Parsed JSON body of the response (or `null` if non-JSON) |
| `console.log/info/warn/error` | Writes output to the response **Console** tab and global Console Drawer |
| `CryptoJS` | `SHA256`, `SHA1`, `MD5`, `HmacSHA256` (each returning `{ toString() }`) |
| `btoa(s)` / `atob(b64)` | Base64 encode and decode |
| `uuid()` | Random UUID v4 string |
| `require(name)` | Sandboxed CommonJS loader for helper `.js` modules in `<dataDir>/scripts/` |

### Chai-Style `pm.expect` Assertions

Chainable language getters: `to`, `be`, `have`, `at`, `been`, `is`, `that`, `which`, `and`, `with`, `of`, `not`, `deep`, `all`, `any`.

Assertions:
- Equality: `equal(v)`, `eq(v)`, `eql(v)` (recursive deep equality)
- Booleans & existence: `ok`, `exist`, `true`, `false`, `null`, `undefined`, `empty`
- Strings & collections: `include(v)` / `includes(v)` / `contain(v)` / `contains(v)` (also chainable with `.members(...)`, `.keys(...)`, `.string(...)`, `.deep`, `.not`), `string(sub)`, `match(regex)`, `lengthOf(n)` / `length(n)`, `members(arr)`, `oneOf(arr)`
- Objects: `property(key[, expectedValue])`, `keys(...)` / `key(...)` (respects `.all` / `.any`)
- Numbers: `above(n)` / `gt(n)`, `least(n)` / `gte(n)`, `below(n)` / `lt(n)`, `most(n)` / `lte(n)`, `within(lo, hi)`, `closeTo(n, delta)`
- Types & custom: `a(type)` / `an(type)`, `satisfy(fn)`, `throws([stringOrRegex])` / `throw(...)`

### Sandboxed `require()` Security Rules

Helper modules placed in `%USERPROFILE%\.api_tester\scripts\` (for example, `auth_helper.js`) can be loaded with `const auth = require("./auth_helper");` and export values via `module.exports` or `exports`.

Enforced restrictions:
- Absolute paths, drive letters (`:`), and parent traversal (`..`) are blocked.
- Canonical path must reside inside the configured scripts directory.
- Maximum module file size is 256 KB.
- Modules are cached per script run and circular `require()` calls throw an error immediately.

### Example Test Script

```javascript
pm.test("Status is 200 and JSON", function () {
    pm.response.to.have.status(200);
    pm.response.to.be.json;
});

pm.test("User object matches contract", function () {
    pm.expect(data).to.have.all.keys("id", "name", "roles");
    pm.expect(data.roles).to.include.members(["admin"]);
    pm.expect(pm.response.responseTime).to.be.below(1000);
});

if (data && data.access_token) {
    pm.environment.set("token", data.access_token);
}

pm.visualizer.set("<h3>User: {{name}}</h3>", data);
```
