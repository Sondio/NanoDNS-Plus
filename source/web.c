/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#include "web.h"
#include "debug.h"
#include "network.h"
#include "utils.h"

#include <errno.h>
#include <strings.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

#define WEB_MAX_BODY (256 * 1024)
#define WEB_MAX_HEADER (16 * 1024)
#define WEB_CLIENT_DEADLINE_MS 5000
#define WEB_LOG_TAIL_BYTES 8192

static pthread_t g_web_thread;
static bool g_web_thread_started = false;
static web_control_t g_ctrl;
static atomic_bool g_web_stop = false;

static const char *k_html_page =
    "<!DOCTYPE html>\n"
    "<html lang=\"it\">\n"
    "<head>\n"
    "<meta charset=\"UTF-8\">\n"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
    "<title>" APP_NAME " Control Panel</title>\n"
    "<style>\n"
    "  :root { --bg: #0f172a; --card: #1e293b; --text: #f8fafc; --muted: #94a3b8; --accent: #38bdf8; --ok: #22c55e; --warn: #f59e0b; --danger: #ef4444; --border: #334155; }\n"
    "  * { box-sizing: border-box; font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, monospace; }\n"
    "  body { background: var(--bg); color: var(--text); margin: 0; padding: 16px 16px 68px 16px; display: flex; justify-content: center; min-height: 100vh; overflow-x: hidden; }\n"
    "  .container { width: 100%; max-width: 1200px; min-width: 0; }\n"
    "  header { display: flex; justify-content: space-between; align-items: center; gap: 10px; border-bottom: 1px solid var(--border); padding-bottom: 10px; margin-bottom: 10px; }\n"
    "  h1 { margin: 0; font-size: clamp(1.15rem, 2.5vw, 1.4rem); color: var(--accent); }\n"
    "  .badge { background: var(--card); border: 1px solid var(--border); padding: 4px 10px; border-radius: 6px; font-size: 0.85rem; color: var(--muted); white-space: nowrap; }\n"
    "  .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(130px, 1fr)); gap: 10px; margin-bottom: 10px; }\n"
    "  .stat { background: var(--card); border: 1px solid var(--border); border-radius: 8px; padding: 10px; min-width: 0; }\n"
    "  .stat-label { display: flex; align-items: center; justify-content: space-between; gap: 6px; font-size: 0.75rem; color: var(--muted); text-transform: uppercase; }\n"
    "  .stat-val { font-weight: bold; font-size: clamp(1rem, 2vw, 1.2rem); margin-top: 2px; }\n"
    "  .info-wrap { position: relative; display: inline-flex; align-items: center; flex-shrink: 0; }\n"
    "  .info-icon { display: inline-flex; align-items: center; justify-content: center; width: 18px; height: 18px; color: var(--accent); font-size: 1.2rem; line-height: 1; cursor: help; user-select: none; transition: color .15s; }\n"
    "  .info-icon:hover, .info-icon:focus { color: #facc15; outline: none; }\n"
    "  .info-tip { display: none; position: fixed; z-index: 10000; width: max-content; max-width: min(280px, calc(100vw - 24px)); background: #0b1120; color: var(--text); border: 1px solid var(--accent); border-radius: 6px; padding: 8px 10px; font-size: 0.78rem; font-weight: normal; text-transform: none; letter-spacing: normal; line-height: 1.4; box-shadow: 0 10px 25px rgba(0, 0, 0, 0.55); pointer-events: none; white-space: normal; }\n"
    "  .toolbar { display: flex; flex-wrap: wrap; gap: 8px; margin-bottom: 10px; justify-content: space-between; }\n"
    "  button { cursor: pointer; border-radius: 6px; padding: 10px 12px; font-weight: 600; font-size: 0.85rem; transition: background-color .15s, color .15s, border-color .15s; flex: 1 1 auto; text-align: center; background: transparent; }\n"
    "  .btn-primary { border: 1px solid var(--accent); color: var(--accent); background: rgba(56, 189, 248, 0.04); }\n"
    "  .btn-primary:hover { background: rgba(56, 189, 248, 0.18); }\n"
    "  .btn-primary:active { background: var(--accent); color: #0f172a; }\n"
    "  .btn-ok { border: 1px solid var(--ok); color: var(--ok); background: rgba(34, 197, 94, 0.04); }\n"
    "  .btn-ok:hover { background: rgba(34, 197, 94, 0.18); }\n"
    "  .btn-ok:active { background: var(--ok); color: #0f172a; }\n"
    "  .btn-warn { border: 1px solid var(--warn); color: var(--warn); background: rgba(245, 158, 11, 0.04); }\n"
    "  .btn-warn:hover { background: rgba(245, 158, 11, 0.18); }\n"
    "  .btn-warn:active { background: var(--warn); color: #0f172a; }\n"
    "  .btn-danger { border: 1px solid var(--danger); color: var(--danger); background: rgba(239, 68, 68, 0.04); }\n"
    "  .btn-danger:hover { background: rgba(239, 68, 68, 0.18); }\n"
    "  .btn-danger:active { background: var(--danger); color: #fff; }\n"
    "  .card { background: var(--card); border: 1px solid var(--border); border-radius: 8px; padding: 14px; margin-bottom: 10px; min-width: 0; max-width: 100%; overflow: hidden; }\n"
    "  .card-head { display: flex; justify-content: space-between; align-items: center; gap: 10px; margin-bottom: 10px; }\n"
    "  .card.is-collapsed .card-head { margin-bottom: 0; }\n"
    "  .card.is-collapsed .card-body { display: none; }\n"
    "  .card h2 { margin: 0; font-size: clamp(0.95rem, 1.8vw, 1.05rem); color: var(--muted); word-break: break-word; }\n"
    "  .card-actions { display: flex; align-items: center; gap: 8px; flex-shrink: 0; }\n"
    "  .btn-sm { padding: 4px 10px; font-size: 0.75rem; flex: 0 0 auto; }\n"
    "  .card-body { width: 100%; min-width: 0; max-width: 100%; overflow: hidden; }\n"
    "  textarea { display: block; width: 100%; max-width: 100%; height: clamp(220px, 38vh, 420px); overflow: auto; resize: none; background: #0b1120; color: #e2e8f0; border: 1px solid var(--border); border-radius: 6px; padding: 12px; font-size: 0.9rem; line-height: 1.45; white-space: pre; }\n"
    "  pre { display: block; width: 100%; max-width: 100%; height: clamp(240px, 45vh, 520px); overflow: auto; resize: none; background: #0b1120; color: #cbd5e1; border: 1px solid var(--border); border-radius: 6px; padding: 12px; font-size: 0.85rem; line-height: 1.45; white-space: pre; margin: 0; }\n"
    "  footer { position: fixed; bottom: 0; left: 0; width: 100%; text-align: center; color: var(--muted); background: rgba(15, 23, 42, 0.94); border-top: 1px solid var(--border); font-size: 0.78rem; padding: 8px 12px; white-space: pre-line; z-index: 9990; }\n"
    "  #toast { position: fixed; top: 20px; left: 50%; transform: translateX(-50%); background: var(--card); border: 1px solid var(--accent); padding: 12px 18px; border-radius: 8px; display: none; box-shadow: 0 10px 25px rgba(0,0,0,0.5); z-index: 9999; max-width: 90vw; }\n"
    "  @media (max-width: 600px) {\n"
    "    body { padding: 10px 10px 72px 10px; }\n"
    "    .card { padding: 10px; }\n"
    "    .toolbar button { flex: 1 1 calc(50% - 8px); }\n"
    "    .card-head { flex-wrap: wrap; }\n"
    "  }\n"
    "</style>\n"
    "</head>\n"
    "<body>\n"
    "<div class=\"container\">\n"
    "  <header>\n"
    "    <h1>" APP_NAME "</h1>\n"
    "    <span class=\"badge\">v" APP_VERSION "</span>\n"
    "  </header>\n"
    "  <div class=\"grid\">\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Cache Hits</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Cacheable queries answered directly from valid cached responses.</span></span></div><div class=\"stat-val\" id=\"s-hits\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Cache Misses</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Cacheable queries that had no valid (or fitting) entry in the cache.</span></span></div><div class=\"stat-val\" id=\"s-misses\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Cache Stores</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Upstream responses successfully written into the DNS cache.</span></span></div><div class=\"stat-val\" id=\"s-stores\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Cache Slots</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Total allocated entry slots in the DNS cache table.</span></span></div><div class=\"stat-val\" id=\"s-slots\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Override</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Queries resolved locally via matching override rules (and not bypassed by exceptions).</span></span></div><div class=\"stat-val\" id=\"s-local\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Forwarded</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Queries sent to upstream DNS servers that returned a valid response.</span></span></div><div class=\"stat-val\" id=\"s-forwarded\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Not cacheable</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Queries that cannot use the cache (e.g., non-IN class, DO bit set, or multiple questions).</span></span></div><div class=\"stat-val\" id=\"s-skipped\">-</div></div>\n"
    "    <div class=\"stat\"><div class=\"stat-label\"><span>Rejected</span><span class=\"info-wrap\"><span class=\"info-icon\" tabindex=\"0\">&#9432;</span><span class=\"info-tip\">Upstream responses not stored in cache (e.g., truncated, non-NOERROR/NXDOMAIN rcode, or TTL 0).</span></span></div><div class=\"stat-val\" id=\"s-rejected\">-</div></div>\n"
    "  </div>\n"
    "  <div class=\"toolbar\">\n"
    "    <button class=\"btn-ok\" onclick=\"saveConfig()\">Save &amp; Apply INI</button>\n"
    "    <button class=\"btn-primary\" onclick=\"sendCmd('reload')\">Reload Config</button>\n"
    "    <button class=\"btn-warn\" onclick=\"sendCmd('flush')\">Flush Cache</button>\n"
    "    <button class=\"btn-warn\" onclick=\"sendCmd('restart')\">Restart Service</button>\n"
    "    <button class=\"btn-danger\" onclick=\"sendCmd('stop')\">Close</button>\n"
    "  </div>\n"
    "  <div class=\"card is-collapsed\" id=\"card-config\">\n"
    "    <div class=\"card-head\">\n"
    "      <h2>Configuration (" CONFIG_PATH ")</h2>\n"
    "      <div class=\"card-actions\">\n"
    "        <button class=\"btn-primary btn-sm\" id=\"toggle-config\" onclick=\"toggleCard('card-config', 'toggle-config')\">Show</button>\n"
    "      </div>\n"
    "    </div>\n"
    "    <div class=\"card-body\">\n"
    "      <textarea id=\"ini-editor\" spellcheck=\"false\">Loading...</textarea>\n"
    "    </div>\n"
    "  </div>\n"
    "  <div class=\"card\" id=\"card-logs\">\n"
    "    <div class=\"card-head\">\n"
    "      <h2>Recents Log</h2>\n"
    "      <div class=\"card-actions\">\n"
    "        <button class=\"btn-primary btn-sm\" onclick=\"loadLogs()\">Refresh Log</button>\n"
    "        <button class=\"btn-primary btn-sm\" id=\"toggle-logs\" onclick=\"toggleCard('card-logs', 'toggle-logs')\">Hide</button>\n"
    "      </div>\n"
    "    </div>\n"
    "    <div class=\"card-body\">\n"
    "      <pre id=\"log-view\">Loading log...</pre>\n"
    "    </div>\n"
    "  </div>\n"
    "</div>\n"
    "<footer>" APP_COPYRIGHT "</footer>\n"
    "<div id=\"toast\"></div>\n"
    "<script>\n"
    "let TOKEN = sessionStorage.getItem('nd_token') || '';\n"
    "async function api(path, opts) {\n"
    "  opts = opts || {};\n"
    "  opts.headers = Object.assign({'X-NanoDNS+': '1'}, opts.headers || {});\n"
    "  if (TOKEN) opts.headers['X-Token'] = TOKEN;\n"
    "  let r = await fetch(path, opts);\n"
    "  if (r.status === 401) {\n"
    "    const t = prompt('WebUI token:');\n"
    "    if (t === null) return r;\n"
    "    TOKEN = t; sessionStorage.setItem('nd_token', t);\n"
    "    opts.headers['X-Token'] = TOKEN;\n"
    "    r = await fetch(path, opts);\n"
    "    if (r.status === 401) { TOKEN = ''; sessionStorage.removeItem('nd_token'); }\n"
    "  }\n"
    "  return r;\n"
    "}\n"
    "function notify(msg) {\n"
    "  const t = document.getElementById('toast');\n"
    "  t.textContent = msg;\n"
    "  t.style.display = 'block';\n"
    "  setTimeout(() => t.style.display = 'none', 3200);\n"
    "}\n"
    "function toggleCard(cardId, btnId) {\n"
    "  const card = document.getElementById(cardId);\n"
    "  const btn = document.getElementById(btnId);\n"
    "  if (!card || !btn) return;\n"
    "  const collapsed = card.classList.toggle('is-collapsed');\n"
    "  btn.textContent = collapsed ? 'Show' : 'Hide';\n"
    "}\n"
    "async function loadConfig() {\n"
    "  const r = await api('/api/config');\n"
    "  if (r.ok) document.getElementById('ini-editor').value = await r.text();\n"
    "}\n"
    "async function saveConfig() {\n"
    "  const body = document.getElementById('ini-editor').value;\n"
    "  const r = await api('/api/config', { method: 'POST', body });\n"
    "  notify(r.ok ? 'Configuration saved and reloaded!' : 'Error saving: ' + (await r.text()));\n"
    "  setTimeout(loadStats, 400);\n"
    "}\n"
    "async function sendCmd(cmd) {\n"
    "  if ((cmd === 'stop' || cmd === 'restart') && !confirm('Confirm command: ' + cmd + '?')) return;\n"
    "  const r = await api('/api/cmd?action=' + cmd, { method: 'POST' });\n"
    "  notify(r.ok ? 'Command executed!' : 'Command error: ' + (await r.text()));\n"
    "  setTimeout(loadStats, 400);\n"
    "}\n"
    "async function loadStats() {\n"
    "  try {\n"
    "    const r = await api('/api/stats');\n"
    "    if (!r.ok) return;\n"
    "    const s = await r.json();\n"
    "    document.getElementById('s-hits').textContent = s.hits;\n"
    "    document.getElementById('s-misses').textContent = s.misses;\n"
    "    document.getElementById('s-stores').textContent = s.stores;\n"
    "    document.getElementById('s-slots').textContent = s.slots;\n"
    "    document.getElementById('s-local').textContent = s.local;\n"
    "    document.getElementById('s-forwarded').textContent = s.forwarded;\n"
    "    document.getElementById('s-skipped').textContent = s.skipped;\n"
    "    document.getElementById('s-rejected').textContent = s.rejected;\n"
    "  } catch(e) {}\n"
    "}\n"
    "async function loadLogs() {\n"
    "  try {\n"
    "    const r = await api('/api/logs');\n"
    "    if (r.ok) {\n"
    "      const el = document.getElementById('log-view');\n"
    "      el.textContent = await r.text();\n"
    "      el.scrollTop = el.scrollHeight;\n"
    "    }\n"
    "  } catch(e) {}\n"
    "}\n"
    "let activeTip = null;\n"
    "let activeIcon = null;\n"
    "function positionTip(icon, tip) {\n"
    "  const r = icon.getBoundingClientRect();\n"
    "  tip.style.display = 'block';\n"
    "  tip.style.left = '0px';\n"
    "  tip.style.top = '0px';\n"
    "  const tr = tip.getBoundingClientRect();\n"
    "  const gap = 10;\n"
    "  let left;\n"
    "  if (r.right + gap + tr.width <= window.innerWidth - 12) {\n"
    "    left = r.right + gap;\n"
    "  } else if (r.left - gap - tr.width >= 12) {\n"
    "    left = r.left - gap - tr.width;\n"
    "  } else {\n"
    "    left = Math.max(12, Math.min(r.right + gap, window.innerWidth - tr.width - 12));\n"
    "  }\n"
    "  let top = r.top + r.height / 2 - tr.height / 2;\n"
    "  top = Math.max(12, Math.min(top, window.innerHeight - tr.height - 12));\n"
    "  tip.style.left = Math.round(left) + 'px';\n"
    "  tip.style.top = Math.round(top) + 'px';\n"
    "}\n"
    "function showTip(icon) {\n"
    "  const tip = icon.parentElement && icon.parentElement.querySelector('.info-tip');\n"
    "  if (!tip) return;\n"
    "  hideTip();\n"
    "  activeIcon = icon;\n"
    "  activeTip = tip;\n"
    "  positionTip(icon, tip);\n"
    "}\n"
    "function hideTip() {\n"
    "  if (activeTip) {\n"
    "    activeTip.style.display = 'none';\n"
    "    activeTip = null;\n"
    "    activeIcon = null;\n"
    "  }\n"
    "}\n"
    "document.addEventListener('mouseover', (e) => {\n"
    "  const icon = e.target.closest('.info-icon');\n"
    "  if (icon) showTip(icon);\n"
    "});\n"
    "document.addEventListener('mouseout', (e) => {\n"
    "  if (!activeIcon) return;\n"
    "  const related = e.relatedTarget;\n"
    "  if (!related || (!activeIcon.contains(related) && !(activeTip && activeTip.contains(related)))) {\n"
    "    hideTip();\n"
    "  }\n"
    "});\n"
    "document.addEventListener('focusin', (e) => {\n"
    "  const icon = e.target.closest('.info-icon');\n"
    "  if (icon) showTip(icon);\n"
    "});\n"
    "document.addEventListener('focusout', (e) => {\n"
    "  if (activeIcon && !activeIcon.contains(e.relatedTarget)) hideTip();\n"
    "});\n"
    "window.addEventListener('scroll', () => {\n"
    "  if (activeIcon && activeTip) positionTip(activeIcon, activeTip);\n"
    "}, true);\n"
    "window.addEventListener('resize', () => {\n"
    "  if (activeIcon && activeTip) positionTip(activeIcon, activeTip);\n"
    "});\n"
    "loadConfig(); loadStats(); loadLogs();\n"
    "setInterval(loadStats, 3000);\n"
    "</script>\n"
    "</body>\n"
    "</html>\n";

/* ------------------------------------------------------------------ */
/* HTTP helpers                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
  char method[8];
  char path[256];
  char query[256];
  char host[128];
  char origin[256];
  char token[WEB_TOKEN_MAX + 8];
  bool has_csrf_header;
  bool chunked;
  size_t content_length;
} http_req_t;

static void
send_all(int fd, const void *buf, size_t len, int64_t deadline_ms) {
  const uint8_t *p = (const uint8_t *)buf;
  size_t sent = 0;

  while(sent < len) {
    struct pollfd pfd;
    int64_t left = deadline_ms - now_ms();
    ssize_t n;

    if(left <= 0) {
      return;
    }

    pfd.fd = fd;
    pfd.events = POLLOUT;
    pfd.revents = 0;
    if(poll(&pfd, 1, (int)left) <= 0) {
      return;
    }

    n = send(fd, p + sent, len - sent, 0);
    if(n < 0 && (errno == EINTR || errno == EAGAIN)) {
      continue;
    }
    if(n <= 0) {
      return;
    }
    sent += (size_t)n;
  }
}

static void
http_send_response(int fd, int status, const char *status_text,
                   const char *content_type, const void *body, size_t body_len) {
  char header[1024];
  int64_t deadline = now_ms() + WEB_CLIENT_DEADLINE_MS;
  int hlen = snprintf(
      header, sizeof(header),
      "HTTP/1.1 %d %s\r\n"
	  "X-Powered-By: NanoDNS+ by Sondio\r\n"
      "Content-Type: %s\r\n"
      "Content-Length: %zu\r\n"
      "Cache-Control: no-store\r\n"
      "X-Content-Type-Options: nosniff\r\n"
      "X-Frame-Options: DENY\r\n"
      "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
      "script-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'\r\n"
      "Connection: close\r\n\r\n",
      status, status_text, content_type, body_len);

  if(hlen > 0 && (size_t)hlen < sizeof(header)) {
    send_all(fd, header, (size_t)hlen, deadline);
  }
  if(body != NULL && body_len > 0) {
    send_all(fd, body, body_len, deadline);
  }
}

static void
http_error(int fd, int status, const char *status_text, const char *msg) {
  http_send_response(fd, status, status_text, "text/plain; charset=utf-8", msg,
                     strlen(msg));
}

/* Reads up to cap bytes, giving up at the absolute deadline. */
static ssize_t
recv_deadline(int fd, void *buf, size_t cap, int64_t deadline_ms) {
  for(;;) {
    struct pollfd pfd;
    int64_t left = deadline_ms - now_ms();
    int rc;
    ssize_t n;

    if(left <= 0) {
      return -2;
    }

    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    rc = poll(&pfd, 1, (int)left);
    if(rc == 0) {
      return -2;
    }
    if(rc < 0) {
      if(errno == EINTR) {
        continue;
      }
      return -1;
    }

    n = recv(fd, buf, cap, 0);
    if(n < 0 && (errno == EINTR || errno == EAGAIN)) {
      continue;
    }
    return n;
  }
}

/* LAN-only: loopback, RFC1918 and link-local sources. */
static bool
is_private_ipv4(const struct sockaddr_in *a) {
  uint32_t ip = ntohl(a->sin_addr.s_addr);

  return (ip >> 24) == 10 || (ip >> 24) == 127 || (ip >> 20) == 0xAC1 ||
         (ip >> 16) == 0xC0A8 || (ip >> 16) == 0xA9FE;
}

/* Constant-time comparison, so response timing does not leak the token. */
static bool
token_equal(const char *a, const char *b) {
  size_t la = strlen(a);
  size_t lb = strlen(b);
  unsigned char diff = (unsigned char)(la ^ lb);

  for(size_t i = 0; i < lb; ++i) {
    unsigned char ca = i < la ? (unsigned char)a[i] : 0;

    diff |= (unsigned char)(ca ^ (unsigned char)b[i]);
  }

  return diff == 0;
}

/* Host must be an IPv4 literal (or localhost): blocks DNS-rebinding. */
static bool
host_header_ok(const char *host) {
  char name[128];
  struct in_addr tmp;
  char *colon;

  snprintf(name, sizeof(name), "%s", host);
  colon = strchr(name, ':');
  if(colon != NULL) {
    *colon = '\0';
  }

  return strcasecmp(name, "localhost") == 0 ||
         inet_pton(AF_INET, name, &tmp) == 1;
}

/* Browsers always send Origin on cross-site POSTs: it must match Host. */
static bool
origin_ok(const http_req_t *rq) {
  if(rq->origin[0] == '\0') {
    return true;
  }

  return strncasecmp(rq->origin, "http://", 7) == 0 &&
         strcasecmp(rq->origin + 7, rq->host) == 0;
}

/* returns 0 or an HTTP status code */
static int
parse_request(char *buf, http_req_t *rq) {
  char *line = buf;
  char *next;
  char target[256];
  char *q;

  memset(rq, 0, sizeof(*rq));

  next = strstr(line, "\r\n");
  if(next != NULL) {
    *next = '\0';
    next += 2;
  }

  if(sscanf(line, "%7s %255s", rq->method, target) != 2) {
    return 400;
  }

  q = strchr(target, '?');
  if(q != NULL) {
    *q++ = '\0';
    snprintf(rq->query, sizeof(rq->query), "%s", q);
  }
  snprintf(rq->path, sizeof(rq->path), "%s", target);

  line = next;
  while(line != NULL && *line != '\0') {
    char *colon;

    next = strstr(line, "\r\n");
    if(next != NULL) {
      *next = '\0';
      next += 2;
    }

    colon = strchr(line, ':');
    if(colon != NULL) {
      char *value;

      *colon = '\0';
      value = trim(colon + 1);

      if(strcasecmp(line, "Content-Length") == 0) {
        char *end = NULL;
        unsigned long long v;

        if(*value < '0' || *value > '9') {
          return 400;
        }
        v = strtoull(value, &end, 10);
        if(end == NULL || *end != '\0') {
          return 400;
        }
        if(v > WEB_MAX_BODY) {
          return 413;
        }
        rq->content_length = (size_t)v;
      } else if(strcasecmp(line, "Host") == 0) {
        snprintf(rq->host, sizeof(rq->host), "%s", value);
      } else if(strcasecmp(line, "Origin") == 0) {
        snprintf(rq->origin, sizeof(rq->origin), "%s", value);
      } else if(strcasecmp(line, "X-Token") == 0) {
        snprintf(rq->token, sizeof(rq->token), "%s", value);
      } else if(strcasecmp(line, "X-NanoDNS+") == 0) {
        rq->has_csrf_header = true;
      } else if(strcasecmp(line, "Transfer-Encoding") == 0) {
        rq->chunked = true;
      }
    }

    line = next;
  }

  return 0;
}

/* ------------------------------------------------------------------ */
/* Files                                                               */
/* ------------------------------------------------------------------ */

static char *
read_file_content(const char *path, size_t *out_len, size_t max_tail) {
  FILE *fp = fopen(path, "rb");
  long size;
  size_t read_len;
  size_t skip = 0;
  char *buf;

  if(fp == NULL) {
    return NULL;
  }

  if(fseek(fp, 0, SEEK_END) != 0 || (size = ftell(fp)) < 0) {
    fclose(fp);
    return NULL;
  }

  read_len = (size_t)size;
  if(max_tail > 0 && read_len > max_tail) {
    skip = read_len - max_tail;
    read_len = max_tail;
  }

  if(fseek(fp, (long)skip, SEEK_SET) != 0) {
    fclose(fp);
    return NULL;
  }

  buf = malloc(read_len + 1);
  if(buf == NULL) {
    fclose(fp);
    return NULL;
  }

  *out_len = fread(buf, 1, read_len, fp);
  buf[*out_len] = '\0';
  fclose(fp);

  if(skip > 0) {
    /* the tail starts mid-line: drop the partial first line */
    char *nl = memchr(buf, '\n', *out_len);

    if(nl != NULL) {
      size_t cut = (size_t)(nl - buf) + 1;

      memmove(buf, buf + cut, *out_len - cut + 1);
      *out_len -= cut;
    }
  }

  return buf;
}

/* Writes via a temp file and keeps the previous version as <path>.bak. */
static int
write_file_with_backup(const char *path, const char *data, size_t len) {
  char tmp_path[MAX_LOG_PATH + 16];
  char bak_path[MAX_LOG_PATH + 16];
  FILE *fp;

  snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
  snprintf(bak_path, sizeof(bak_path), "%s.bak", path);

  fp = fopen(tmp_path, "wb");
  if(fp == NULL) {
    return -1;
  }

  if(len > 0 && fwrite(data, 1, len, fp) != len) {
    fclose(fp);
    unlink(tmp_path);
    return -1;
  }

  if(fflush(fp) != 0 || fclose(fp) != 0) {
    unlink(tmp_path);
    return -1;
  }

  /* Keep the previous version as .bak with a hard link, so the live file is
   * never missing: the final rename() replaces it atomically. */
  (void)unlink(bak_path);
  if(link(path, bak_path) != 0 && errno != ENOENT) {
    log_printf("[NanoDNS+] cannot create %s: %s\n", bak_path, strerror(errno));
  }

  if(rename(tmp_path, path) != 0) {
    unlink(tmp_path);
    return -1;
  }

  return 0;
}

/* ------------------------------------------------------------------ */
/* Request handling                                                    */
/* ------------------------------------------------------------------ */

static const char *
query_action(const char *query) {
  const char *p = query;

  while(*p != '\0') {
    if(strncmp(p, "action=", 7) == 0) {
      return p + 7;
    }
    p = strchr(p, '&');
    if(p == NULL) {
      break;
    }
    ++p;
  }

  return NULL;
}

static void
handle_api_command(int fd, const char *query) {
  const char *action = query_action(query);

  if(action == NULL) {
    http_error(fd, 400, "Bad Request", "Missing action");
  } else if(strncmp(action, "reload", 6) == 0 &&
            (action[6] == '\0' || action[6] == '&')) {
    log_printf("[NanoDNS+] reload requested via WebUI\n");
    atomic_store(g_ctrl.reload_requested, true);
    http_error(fd, 200, "OK", "Reloading");
  } else if(strncmp(action, "flush", 5) == 0 &&
            (action[5] == '\0' || action[5] == '&')) {
    log_printf("[NanoDNS+] cache flush requested via WebUI\n");
    atomic_store(g_ctrl.flush_cache_requested, true);
    http_error(fd, 200, "OK", "Flushed");
  } else if(strncmp(action, "restart", 7) == 0 &&
            (action[7] == '\0' || action[7] == '&')) {
    log_printf("[NanoDNS+] listener restart requested via WebUI\n");
    atomic_store(g_ctrl.restart_requested, true);
    http_error(fd, 200, "OK", "Restarting");
  } else if(strncmp(action, "stop", 4) == 0 &&
            (action[4] == '\0' || action[4] == '&')) {
    log_printf("[NanoDNS+] shutdown requested via WebUI\n");
    http_error(fd, 200, "OK", "Stopping");
    atomic_store(g_ctrl.running, false);
  } else {
    http_error(fd, 400, "Bad Request", "Unknown action");
  }
}

static void
handle_http_client(int client_fd, const struct sockaddr_in *peer) {
  int64_t deadline = now_ms() + WEB_CLIENT_DEADLINE_MS;
  size_t cap = 8192;
  size_t total = 0;
  size_t hdr_len = 0;
  char *req = malloc(cap + 1);
  char *hdr_end = NULL;
  http_req_t rq;
  int perr;
  bool is_api;

  if(req == NULL) {
    return;
  }

  if(!is_private_ipv4(peer)) {
    http_error(client_fd, 403, "Forbidden", "LAN access only");
    free(req);
    return;
  }

  /* 1) headers (bounded size, bounded time) */
  for(;;) {
    ssize_t n;

    if(total >= cap) {
      char *bigger;

      if(cap >= WEB_MAX_HEADER + WEB_MAX_BODY) {
        break;
      }
      cap *= 2;
      bigger = realloc(req, cap + 1);
      if(bigger == NULL) {
        free(req);
        return;
      }
      req = bigger;
    }

    n = recv_deadline(client_fd, req + total, cap - total, deadline);
    if(n <= 0) {
      break;
    }
    total += (size_t)n;
    req[total] = '\0';

    hdr_end = strstr(req, "\r\n\r\n");
    if(hdr_end != NULL) {
      break;
    }
    if(total > WEB_MAX_HEADER) {
      http_error(client_fd, 431, "Request Header Fields Too Large", "Headers too large");
      free(req);
      return;
    }
  }

  if(hdr_end == NULL) {
    free(req);
    return;
  }

  hdr_len = (size_t)(hdr_end - req) + 4;
  *hdr_end = '\0';
  perr = parse_request(req, &rq);
  if(perr == 413) {
    http_error(client_fd, 413, "Payload Too Large", "Body too large");
    free(req);
    return;
  }
  if(perr != 0 || rq.chunked) {
    http_error(client_fd, perr != 0 ? 400 : 501,
               perr != 0 ? "Bad Request" : "Not Implemented",
               "Bad request");
    free(req);
    return;
  }

  /* 2) anti-rebinding / anti-CSRF */
  if(!host_header_ok(rq.host) || !origin_ok(&rq)) {
    http_error(client_fd, 403, "Forbidden", "Forbidden origin");
    free(req);
    return;
  }

  is_api = strncmp(rq.path, "/api/", 5) == 0;

  if(is_api && strcmp(rq.method, "POST") == 0 && !rq.has_csrf_header) {
    http_error(client_fd, 403, "Forbidden", "Missing X-NanoDNS+ header");
    free(req);
    return;
  }

  if(is_api && g_ctrl.token[0] != '\0' &&
     !token_equal(rq.token, g_ctrl.token)) {
    struct pollfd none;

    log_printf("[NanoDNS+] WebUI: rejected request without a valid token\n");
    memset(&none, 0, sizeof(none));
    none.fd = -1;
    (void)poll(&none, 1, 300); /* slows down guessing */
    http_error(client_fd, 401, "Unauthorized", "Token required");
    free(req);
    return;
  }

  /* 3) body: it must be complete, otherwise nothing is written */
  if(strcmp(rq.method, "POST") == 0 && rq.content_length > 0) {
    size_t need = hdr_len + rq.content_length;

    if(need + 1 > cap) {
      char *bigger = realloc(req, need + 1);

      if(bigger == NULL) {
        free(req);
        return;
      }
      req = bigger;
      cap = need;
    }

    while(total < need) {
      ssize_t n = recv_deadline(client_fd, req + total, need - total, deadline);

      if(n <= 0) {
        break;
      }
      total += (size_t)n;
    }

    if(total < need) {
      http_error(client_fd, 400, "Bad Request", "Incomplete body");
      free(req);
      return;
    }
    req[need] = '\0';
  }

  {
    const char *body = req + hdr_len;
    size_t body_len = rq.content_length;

    if(strcmp(rq.method, "GET") == 0 && strcmp(rq.path, "/") == 0) {
      http_send_response(client_fd, 200, "OK", "text/html; charset=utf-8",
                         k_html_page, strlen(k_html_page));
    } else if(strcmp(rq.method, "GET") == 0 &&
              strcmp(rq.path, "/api/config") == 0) {
      size_t len = 0;
      char *data = read_file_content(CONFIG_PATH, &len, 0);

      if(data != NULL) {
        http_send_response(client_fd, 200, "OK", "text/plain; charset=utf-8",
                           data, len);
        free(data);
      } else {
        http_error(client_fd, 500, "Internal Server Error", "Cannot read config");
      }
    } else if(strcmp(rq.method, "POST") == 0 &&
              strcmp(rq.path, "/api/config") == 0) {
      if(body_len == 0) {
        http_error(client_fd, 400, "Bad Request", "Empty configuration refused");
      } else if(memchr(body, '\0', body_len) != NULL) {
        http_error(client_fd, 400, "Bad Request", "Binary data refused");
      } else if(write_file_with_backup(CONFIG_PATH, body, body_len) == 0) {
        log_printf("[NanoDNS+] config updated via WebUI (%zu bytes, previous kept as .bak)\n",
                   body_len);
        atomic_store(g_ctrl.reload_requested, true);
        http_error(client_fd, 200, "OK", "Saved");
      } else {
        http_error(client_fd, 500, "Internal Server Error", "Write failed");
      }
    } else if(strcmp(rq.method, "GET") == 0 &&
              strcmp(rq.path, "/api/stats") == 0) {
      cache_stats_t st;
      char json[384];
      int jlen;

      cache_get_stats(&st);
      jlen = snprintf(json, sizeof(json),
                      "{\"hits\":%llu,\"misses\":%llu,\"stores\":%llu,\"slots\":%zu,"
                      "\"local\":%llu,\"forwarded\":%llu,\"skipped\":%llu,\"rejected\":%llu}",
                      (unsigned long long)st.hits, (unsigned long long)st.misses,
                      (unsigned long long)st.stores, st.slots,
                      (unsigned long long)st.local,
                      (unsigned long long)st.forwarded,
                      (unsigned long long)st.skipped,
                      (unsigned long long)st.rejected);
      http_send_response(client_fd, 200, "OK", "application/json", json,
                         jlen > 0 ? (size_t)jlen : 0);
    } else if(strcmp(rq.method, "GET") == 0 &&
              strcmp(rq.path, "/api/logs") == 0) {
      size_t len = 0;
      char *data = read_file_content(g_ctrl.log_path, &len, WEB_LOG_TAIL_BYTES);

      if(data != NULL) {
        http_send_response(client_fd, 200, "OK", "text/plain; charset=utf-8",
                           data, len);
        free(data);
      } else {
        http_error(client_fd, 200, "OK", "Log not available");
      }
    } else if(strcmp(rq.method, "POST") == 0 &&
              strcmp(rq.path, "/api/cmd") == 0) {
      handle_api_command(client_fd, rq.query);
    } else {
      http_error(client_fd, 404, "Not Found", "Not Found");
    }
  }

  free(req);
}

/* ------------------------------------------------------------------ */
/* Thread                                                              */
/* ------------------------------------------------------------------ */

static bool
web_should_run(void) {
  return !atomic_load(&g_web_stop) && atomic_load(g_ctrl.running);
}

static int
web_open_listener(void) {
  struct sockaddr_in addr;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  int reuse = 1;

  if(fd < 0) {
    return -1;
  }

  (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons((uint16_t)g_ctrl.port);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);

  if(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
     listen(fd, 8) != 0) {
    int saved = errno;

    close(fd);
    errno = saved;
    return -1;
  }

  return fd;
}

static void *
web_ui_thread_main(void *arg) {
  int server_fd = -1;
  bool bind_failure_logged = false;

  (void)arg;

  /* the port may still be held by a previous instance: keep retrying */
  while(web_should_run() && server_fd < 0) {
    server_fd = web_open_listener();
    if(server_fd < 0) {
      if(!bind_failure_logged) {
        log_printf("[NanoDNS+] WebUI bind(0.0.0.0:%d) failed: %s (retrying)\n",
                   g_ctrl.port, strerror(errno));
        bind_failure_logged = true;
      }
      (void)poll(NULL, 0, 2000);
    }
  }

  if(server_fd < 0) {
    return NULL;
  }

  log_printf("[NanoDNS+] WebUI listening on http://0.0.0.0:%d (LAN only%s)\n",
             g_ctrl.port, g_ctrl.token[0] != '\0' ? ", token required" : "");

  while(web_should_run()) {
    struct pollfd pfd;
    int rc;

    pfd.fd = server_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    rc = poll(&pfd, 1, 500);
    if(rc <= 0) {
      continue;
    }

    if((pfd.revents & POLLIN) != 0) {
      struct sockaddr_in peer;
      socklen_t peer_len = sizeof(peer);
      int client_fd =
          accept(server_fd, (struct sockaddr *)&peer, &peer_len);

      if(client_fd >= 0) {
        handle_http_client(client_fd, &peer);
        close(client_fd);
      }
    }
  }

  close(server_fd);
  log_printf("[NanoDNS+] WebUI stopped\n");
  return NULL;
}

int
web_ui_start(const web_control_t *ctrl) {
  if(g_web_thread_started) {
    return 0;
  }

  g_ctrl = *ctrl;
  atomic_store(&g_web_stop, false);
  if(pthread_create(&g_web_thread, NULL, web_ui_thread_main, NULL) != 0) {
    log_errno("pthread_create(web-ui)");
    return -1;
  }

  g_web_thread_started = true;
  return 0;
}

void
web_ui_stop(void) {
  if(g_web_thread_started) {
    atomic_store(&g_web_stop, true);
    pthread_join(g_web_thread, NULL);
    g_web_thread_started = false;
  }
}
