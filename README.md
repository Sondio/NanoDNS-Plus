# NanoDNS+ v0.4.1
### Optimized and WebUI By Sondio

**NanoDNS+** is a UDP DNS proxy and payload built for **PlayStation 4** and **PlayStation 5**, 
with native support for **Linux (x86 / WSL)** for development, debugging, and testing. 
It forwards DNS queries to upstream resolvers while supporting local domain overrides and exceptions, 
indexed wildcard/glob rules, an in-memory TTL-aware cache, hot configuration reloads, and a local WebUI control panel.

For quick access to the WebUI on **PlayStation 5**, a dedicated `.pkg` shortcut (`PPND10000.pkg`) is provided; on **PlayStation 4** or other platforms, you can open the WebUI directly from a standard web browser using the local address and port `9053` (or your configured `web_port`).

Based on the original NanoDNS v0.4 implementation by Drakmor (`https://github.com/drakmor/nanoDNS`)

### Supported Platforms
- **PlayStation 4 (`PLATFORM_PS4`)** — payload build via `Makefile.ps4`
- **PlayStation 5 (`PLATFORM_PS5`)** — payload build via `Makefile.ps5`
- **Linux x86 / WSL (`PLATFORM_LINUX`)** — native build and test/ThreadSanitizer workflows via `Makefile.linux` and `Makefile.tsan`

## Migration from Original NanoDNS

If you are upgrading from the original NanoDNS implementation by Drakmor:

1. **Stop the original instance manually first.** Close or terminate the running Drakmor NanoDNS process/payload before starting **NanoDNS+** so it does not conflict with the DNS listener or WebUI ports.
2. **Configuration preservation and merge.** Your existing `nanodns.ini` is preserved/backed up and merged with the new configuration format so your existing rules, overrides, exceptions, and upstream settings are kept while adopting the new options (such as caching, reload interval, logging controls, and WebUI settings).
3. **Verify settings after startup.** Review the merged configuration (or open the WebUI on port `9053` / your configured `web_port`) and set `web_token` if you expose the control panel on your local network.

## Executive Summary

NanoDNS v0.4.1 targets PS4 and PS5 payloads (`PLATFORM_PS4` / `PLATFORM_PS5`) and keeps the core of the
original: a UDP DNS proxy with local domain overrides and exceptions. What changes is how it scales and how
it behaves under load:

- rule and exception lists are no longer capped at 128 entries and are looked up through hash indexes
  instead of a linear scan;
- forwarded answers are cached, with correct TTL handling;
- the configuration can be reloaded without restarting the payload (`SIGHUP` or automatic file watching);
- upstream handling is stricter (validated answers, timeout budget shared between servers);
- the code builds with `-std=c11 -Wall -Wextra -Werror`.

Several features of the original are **unchanged** and are not new in this version: dual-stack IPv4/IPv6
listeners with retry, draining of stale upstream data, transaction-ID check, log file with debug mirroring to
stdout/klog, the configuration warning queue, and the PS4/PS5 integration (thread name, previous-instance
termination, privilege elevation, `sceNet` setup, startup notification).

## 1. Rule and Exception Capacity and Lookup

### Original

- Fixed arrays: `MAX_RULES` and `MAX_EXCEPTIONS` were 128 each, stored inline in the config structure
  (each rule held a 256-byte mask buffer).
- Every query scanned all rules and exceptions linearly, using a recursive glob matcher whose worst case is
  exponential for patterns such as `*a*a*a*b`.

### v0.4.1

- **Dynamic heap storage.** Rules and exceptions grow on the heap, up to `MAX_RULES_HARD` (1,000,000
  entries per list). Masks are individual heap strings, so a rule costs a 16-byte record plus its text
  instead of a fixed ~280 bytes.
- **Three-way index** (`ruleset_t`), built once after the lists are loaded:
  - *exact* names (`host.example.com`): FNV-1a hash table, open addressing, load factor kept at or below 50%;
  - *suffix* wildcards (`*.example.com`): a second hash table, probed once per label boundary of the queried
    name, so the most common wildcard form is also O(labels);
  - *glob* masks (`stun.*.playstation.net`, `api??.test`, `[ab]*.lab`, ...): scanned linearly, but each entry
    carries a minimum length and a required literal substring that reject most candidates cheaply.
- **Original priority is preserved.** The first matching rule in the file wins, whichever of the three
  structures it lives in. On duplicate exact masks the earlier rule keeps priority. Exceptions only need a
  yes/no answer, so the search stops at the first hit.
- **Iterative glob matcher.** The recursive matcher was replaced by an iterative O(n·m) one with identical
  semantics, so pathological patterns can no longer stall the resolver.
- **Mask validation.** Masks of 256 characters or more are rejected with a warning instead of being silently
  truncated into a different rule.
- **`include=<path>`.** Large lists can live in separate files and be pulled in from any section
  (nesting depth limit: 4).

Measured on a Linux x86 test machine (not on a console):

| Scenario | Result |
|---|---|
| 1,000,000 exact + `*.domain` rules, load time | about 0.2 s |
| Same list, per-query lookup | 0.05 - 0.75 µs |
| Original linear scan, only 5,000 rules | about 170 µs per query |
| 50,000 pure glob masks in the list | about 0.3 ms per query |

For very large lists, prefer exact names and `*.domain` masks; pure globs remain linear.

## 2. In-Memory DNS Cache

### Original

No cache: every repeated query went to the upstream servers.

### v0.4.1

- **Configurable heap cache** (`cache=<entries>`, default 512, maximum 65536, `0` disables). It is a 2-way
  hash table; entries are allocated on demand rather than as one multi-megabyte block.
- **Key:** lowercase name, query type and whether the request carried EDNS. Only single-question `IN`
  standard queries with RD set are cached. Requests with the DNSSEC `DO` bit bypass the cache.
- **TTL taken from the upstream response.** The minimum TTL over all non-OPT records of the response
  (answer, authority, additional) is used, capped by `cache_ttl_max` (default 300 s). Responses with TTL 0 or
  with no records at all are not cached. Only non-truncated `NOERROR` and `NXDOMAIN` responses are stored.
- **On a hit:**
  - the client's transaction ID is restored;
  - the client's original question section is copied back, so 0x20 case randomisation still matches;
  - every record TTL is reduced by the elapsed seconds;
  - the cached answer is served only if it fits the client's UDP limit (512 bytes without EDNS, otherwise the
    advertised size).
- **Eviction:** an expired or matching entry is reused first, otherwise the one expiring soonest of the two
  candidate slots.
- The cache is flushed on every configuration reload. Hit, miss and store counters are logged at shutdown.
- Locally generated answers (overrides, exceptions' bypass, SERVFAIL) are never cached.

## 3. Configuration, Reload and Logging

### Original

- Configuration read once at start-up; any change required restarting the payload.
- Lines longer than 512 bytes were split in two and misparsed.
- Per-query log lines were always written, each followed by a flush, and the log grew without bound.

### v0.4.1

- **Hot reload, two ways:**
  - `SIGHUP` forces an immediate reload of `nanodns.ini` and of every `include=` file;
  - automatic: every `reload=<seconds>` (default 5, `0` disables) the size and modification time of
    `nanodns.ini` are checked and the file is reloaded when it changed. Editing an included file does not
    change `nanodns.ini`, so it needs `SIGHUP` (or a touch of the main file).
- **Safe swap.** The new configuration is built in a staging structure. If it cannot be loaded, the running
  configuration is kept and the failure is logged. On success the upstream sockets are closed, the cache is
  flushed, the lists are swapped and log settings are re-applied.
- **`bind` / `bind6` changes still require a restart;** a reload keeps the current addresses and says so in
  the log.
- **More robust parser.** Lines of any length (up to about 1 MB), UTF-8 BOM and CRLF line endings are handled.
  The warning queue still holds 128 messages, and a count of suppressed warnings is now reported.
- **New `[general]` keys:** `log_queries` (0/1), `log_max_kb`, `cache`, `cache_ttl_max`, `reload`.
  Existing `nanodns.ini` files work unchanged.
- **Cheaper logging.** The log file is line-buffered with no extra flush. It rotates at `log_max_kb`
  (default 1024 KB) to `<log>.old`. `log_queries=0` skips per-query logging and the parsing of responses for
  the log. At start-up at most 64 rules and 64 exceptions are listed, followed by a summary and the index
  breakdown (exact / suffix / glob).

## 4. Network, Upstream Forwarding and Platform Lifecycle

### Original

Dual-stack listeners with retry (`LISTENER_RETRY_MS`), stale-data draining and ID checking were already
present. The upstream timeout, however, was a single deadline for the whole query: if the first server did not
answer, it consumed the entire budget and the remaining servers were never tried.

### v0.4.1

- **Shared timeout budget.** `timeout_ms` is split among the upstreams still to be tried
  (remaining time / servers left). With two servers and the default 1500 ms, a dead first server delays the
  answer by about 750 ms instead of failing the query.
- **Validated answers.** A reply must carry the right transaction ID, the response (QR) flag and a matching
  question (name, type, class). Unexpected or stale datagrams are ignored while waiting, instead of
  abandoning that upstream.
- **Sockets stay open after a timeout** (late replies are drained before the next send); sockets are closed
  and reopened only on real errors such as `ECONNREFUSED`.
- **Listener tuning.** 256 KB receive buffer, non-blocking sockets, and up to 32 datagrams handled per
  `poll()` wake-up. Packets that are themselves responses (QR=1) are never answered.
- **Monotonic clock** for all timers when available, so wall-clock changes cannot break timeouts or retries.
- **PS5 hardening.** The process-list parser checks record sizes and bounds, and the attempt to terminate a
  previous instance gives up after 10 tries instead of looping forever. `SIGPIPE` is ignored.

## 5. Portability

The source builds with `-std=c11 -Wall -Wextra -Werror` as used by the PS5 payload SDK
(`prospero-clang`). It no longer depends on POSIX extensions that are hidden in strict C11 mode: `getline`,
`strdup` and `inet_ntoa` were replaced, and `clock_gettime`, `MSG_DONTWAIT`, `O_NONBLOCK`, `SIGHUP` and
`SIGPIPE` are used only when the headers provide them (the program degrades gracefully without them).

## 6. WebUI and Module Layout

The code is split into `main.c` (lifecycle and event loop), `network.c` (listeners, upstream forwarding,
cache), `utils.c` (configuration, rule sets, helpers), `debug.c` (thread-safe logger) and `web.c` (control
panel thread on TCP port 9053). The DNS path never waits on the WebUI: the web thread only reads files and
sets atomic request flags (reload, cache flush, listener restart, stop) that the main loop consumes.

Security and robustness of the WebUI:

- **LAN only.** Connections from anything other than loopback, RFC 1918 or link-local addresses are refused.
- **Optional token.** `web_token=<secret>` (max 63 characters) makes every `/api/` call require an `X-Token`
  header, compared in constant time; failed attempts are delayed. The page itself asks for the token and keeps
  it only for the browser session.
- **CSRF and DNS-rebinding protection.** `POST` requests must carry an `X-NanoDNS+` header (which a foreign web
  page cannot add without a CORS preflight), `Origin` must match `Host`, and `Host` must be an IPv4 literal or
  `localhost`.
- **Safe configuration writes.** A `POST /api/config` is applied only if the whole declared body was received
  (a truncated upload used to replace the file with the partial text), empty or binary bodies are refused, and
  the previous version is kept as `nanodns.ini.bak` through a hard link, so the live file is never missing.
- **Bounded requests.** 5-second total deadline per connection (slow clients cannot stall the panel or
  shutdown), 16 KB header limit, 256 KB body limit, `413` for larger declared bodies, no chunked uploads.
- **Browser hardening headers** (`CSP`, `X-Frame-Options: DENY`, `nosniff`) so the panel cannot be framed.
- **Cache diagnostics.** Besides hits, misses and stores, the panel shows how many answers were local
  (overrides), forwarded, not cacheable (DNSSEC `DO` bit, recursion not requested, non-IN class) and rejected
  (truncated, error codes, TTL 0). With a console behind the proxy most traffic is overridden or cached by the
  client itself, so a low hit count is normal; these counters show where queries actually go.
- **Options:** `web=0|1`, `web_port=<port>` and `web_token=<secret>`; they take effect at start-up.
- The log tab follows the configured `log=` path, and the bind retry loop recovers if the port is briefly busy.

Related fixes: the shared flags (`running`, `reload`) are atomic, the logger flags `g_debug_enabled` and
`g_log_queries` are atomic, and a listener restart to an address that cannot be bound falls back to the 
previous address instead of leaving DNS down.

## 7. Verification

Performed on a Linux test machine with stubbed SDK headers and a fake upstream server (not on a console):

- the new matcher was compared with the original recursive glob on 180,000 random cases (including rule
  priority): 0 differences;
- end-to-end tests: override, wildcard, glob, exception bypass, `include=`, cache hit with decreasing TTL,
  case-preserving cache hits, upstream failover (about 750 ms), SERVFAIL when all upstreams time out, reload
  through file change and through `SIGHUP`;
- configuration edge cases: BOM, CRLF, a 5,000-character line, a last line without a trailing newline;
- AddressSanitizer / UndefinedBehaviorSanitizer run with 3,000 random and malformed packets: 0 errors, 0 leaks;
- compiled with `-Wall -Wextra -Werror` for both `PLATFORM_PS4` and `PLATFORM_PS5`;
- WebUI: truncated upload, cross-origin and rebinding requests, missing or wrong token, oversized and empty
  bodies, slow clients, valid save from the page, and clean shutdown; ThreadSanitizer and AddressSanitizer runs
  with concurrent DNS and web traffic: 0 reports.

## 8. Known Limitations

- The server is single-threaded: a slow upstream delays other clients until the timeout. The cache reduces
  the problem, but it does not remove it.
- No TCP fallback: truncated (TC) responses cannot be retried over TCP.
- Pure glob masks are scanned linearly (see the figures above).
- `bind` / `bind6` changes need a restart.
- Edits to `include=` files are picked up only by `SIGHUP` or by changing `nanodns.ini`.
- WebUI options (`web`, `web_port`, `web_token`) and the WebUI log path are read at start-up only.
- Without `web_token`, any device on the local network can use the WebUI. Setting a token is recommended.

## Summary Comparison

| Feature / Aspect | Original NanoDNS | NanoDNS v0.4.1 |
|---|---|---|
| Rule / exception storage | 128 + 128 fixed entries, 256-byte mask each | Heap, up to 1,000,000 per list, one string per mask |
| Lookup | Linear scan, recursive glob | Hash for exact and `*.domain`, filtered scan for other globs; iterative matcher |
| Rule priority | First rule in the file wins | Unchanged (preserved across all indexes) |
| Large lists | Not practical | `include=` files; about 0.2 s to load 1M rules, under 1 µs per lookup |
| DNS cache | None | Optional, default 512 entries, real TTLs (cap 300 s), live TTL decrement, EDNS/DNSSEC aware |
| Config reload | Restart required | `SIGHUP` or automatic every 5 s; failed reload keeps the old config |
| Upstream timeout | One global deadline | Budget shared among upstreams; failover in about 750 ms with two servers |
| Upstream replies | ID and length checks | ID, QR flag and question section checked; stray packets ignored |
| Logging | Always on, flush per line, unbounded | Line-buffered, rotation, `log_queries` switch |
| Config parsing | 512-byte lines, no BOM handling | Any line length, BOM, CRLF, `include=` |
| Build | Not checked against strict C11 | Clean with `-std=c11 -Wall -Wextra -Werror` |
| Control panel | None | LAN-only WebUI with optional token, CSRF/rebinding protection, config backup |

## Build System and ThreadSanitizer Testing

The project uses separate Makefiles depending on target platform and test instrumentation:

| File | Output / Target | Key Flags & Behavior |
|---|---|---|
| `Makefile` | `NanoDNS+_PS5.elf` and `NanoDNS+_PS4.elf` (`all`, `ps5`, `ps4`, `test`, `test-ps5`, `test-ps4`) | Delegates to `Makefile.ps5` and `Makefile.ps4` using SDK paths and host/port settings |
| `Makefile.ps4` | `NanoDNS+_PS4.elf` (`PLATFORM_PS4=1`) | Uses `orbis.mk`, links `-lSceNet -lpthread`, strips symbols if strip tool is present |
| `Makefile.ps5` | `NanoDNS+_PS5.elf` (`PLATFORM_PS5=1`) | Uses `prospero.mk`, links `-lSceNet -lpthread`, strips symbols if strip tool is present |
| `Makefile.linux` | `NanoDNS+_linux` (`PLATFORM_LINUX=1`) | Native Linux/WSL build with `-g -O2 -lpthread`, optional `DATA_DIR` override, and `run` target |
| `Makefile.tsan` | `NanoDNS+_tsan` (`PLATFORM_LINUX=1`) | Linux/WSL concurrency test build; pass `TSAN=1` to enable `-fsanitize=thread -O1` |

### Running the ThreadSanitizer (`TSan`) Test on Linux / WSL

1. Stop any running `NanoDNS+` process and clean previous build artifacts:

```bash
pkill -f NanoDNS+ || true
make -f Makefile.tsan clean
```

2. Build with `TSAN=1` (and an optional `DATA_DIR=...` override if you do not want to use the default):

```bash
make -f Makefile.tsan TSAN=1
```

3. Run `./NanoDNS+_tsan` with `TSAN_OPTIONS` so reports are printed without aborting on the first finding:

```bash
TSAN_OPTIONS="halt_on_error=0:second_deadlock_stack=1:history_size=7" ./NanoDNS+_tsan
```

4. In a second terminal, generate concurrent DNS queries (cached, uncached, and overridden), WebUI traffic, and `SIGHUP` reloads while watching `stderr` on the `TSan` terminal for any race or lock-order warnings:

```bash
printf '%s\n' example.com www.googleadservices.com example.com | xargs -P 8 -I{} dig @127.0.0.1 {} +tries=1 +time=1 > /dev/null
curl -s http://127.0.0.1:9053/ > /dev/null
kill -HUP $(pgrep -n NanoDNS+_tsan)
```
