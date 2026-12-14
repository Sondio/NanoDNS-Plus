/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#include "debug.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(PLATFORM_PS4)
#include <ps4/klog.h>
#elif defined(PLATFORM_PS5)
#include <ps5/klog.h>
#endif

atomic_int g_debug_enabled = 1;
atomic_int g_log_queries = 1;

static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;
static FILE *g_log_file = NULL;
static char g_log_path[MAX_LOG_PATH];
static size_t g_log_bytes = 0;
static size_t g_log_max_bytes = 0;

static void
log_rotate_locked(void) {
  char old_path[MAX_LOG_PATH + 8];

  if(g_log_file != NULL) {
    fclose(g_log_file);
    g_log_file = NULL;
  }

  snprintf(old_path, sizeof(old_path), "%s.old", g_log_path);
  (void)rename(g_log_path, old_path);

  g_log_bytes = 0;
  g_log_file = fopen(g_log_path, "w");
  if(g_log_file != NULL) {
    setvbuf(g_log_file, NULL, _IOLBF, 0);
  }
}

static void
log_emit_direct(const char *buf, int to_debug) {
  pthread_mutex_lock(&g_log_mutex);

  if(g_log_file != NULL) {
    fputs(buf, g_log_file);
    g_log_bytes += strlen(buf);
    if(g_log_max_bytes != 0 && g_log_bytes >= g_log_max_bytes) {
      log_rotate_locked();
    }
  }

  if(to_debug) {
    fputs(buf, stdout);
    fflush(stdout);
    #ifndef PLATFORM_LINUX
	  klog_printf("%s", buf);
	#endif
  }

  pthread_mutex_unlock(&g_log_mutex);
}

void
logger_apply_config(const app_config_t *cfg) {
  pthread_mutex_lock(&g_log_mutex);
  g_debug_enabled = cfg->debug_enabled ? 1 : 0;
  g_log_queries = cfg->log_queries ? 1 : 0;
  g_log_max_bytes = cfg->log_max_kb > 0 ? (size_t)cfg->log_max_kb * 1024u : 0;
  if(g_log_file == NULL) {
    g_debug_enabled = 1;
  }
  pthread_mutex_unlock(&g_log_mutex);
}

int
logger_init(const app_config_t *cfg) {
  char buf[512];

  pthread_mutex_lock(&g_log_mutex);
  if(g_log_file != NULL) {
    fclose(g_log_file);
    g_log_file = NULL;
  }

  snprintf(g_log_path, sizeof(g_log_path), "%s", cfg->log_path);
  g_log_bytes = 0;
  g_log_file = fopen(g_log_path, "w");

  g_debug_enabled = cfg->debug_enabled ? 1 : 0;
  g_log_queries = cfg->log_queries ? 1 : 0;
  g_log_max_bytes = cfg->log_max_kb > 0 ? (size_t)cfg->log_max_kb * 1024u : 0;

  if(g_log_file == NULL) {
    g_debug_enabled = 1;
    pthread_mutex_unlock(&g_log_mutex);
    snprintf(buf, sizeof(buf), "[NanoDNS+] failed to open log file %s: %s\n",
             cfg->log_path, strerror(errno));
    log_emit_direct(buf, 1);
    return -1;
  }

  setvbuf(g_log_file, NULL, _IOLBF, 0);
  pthread_mutex_unlock(&g_log_mutex);
  return 0;
}

void
logger_fini(void) {
  pthread_mutex_lock(&g_log_mutex);
  if(g_log_file != NULL) {
    fclose(g_log_file);
    g_log_file = NULL;
  }
  pthread_mutex_unlock(&g_log_mutex);
}

bool
logger_has_file(void) {
  pthread_mutex_lock(&g_log_mutex);
  bool has = (g_log_file != NULL);
  pthread_mutex_unlock(&g_log_mutex);
  return has;
}

void
log_printf(const char *fmt, ...) {
  char buf[1024];
  va_list ap;
  int written;

  va_start(ap, fmt);
  written = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);

  if(written < 0) {
    return;
  }

  log_emit_direct(buf, g_debug_enabled);
}

void
log_errno(const char *what) {
  log_printf("[NanoDNS+] %s: %s\n", what, strerror(errno));
}

void
print_banner(void) {
  log_printf("============================================================\n");
  log_printf("%s v%s\n", APP_NAME, APP_VERSION);
  log_printf("Build: %s %s\n", __DATE__, __TIME__);
  log_printf("%s\n", APP_COPYRIGHT);
  log_printf("============================================================\n");
}

void
log_config_summary(const app_config_t *cfg) {
  log_printf("[NanoDNS+] config loaded: %zu upstream(s), %zu rule(s), %zu exception(s), timeout=%dms, cache=%d, reload=%ds\n",
             cfg->upstream_count, cfg->rules.count, cfg->exceptions.count,
             cfg->timeout_ms, cfg->cache_entries, cfg->reload_interval_s);
  log_printf("[NanoDNS+] rule index: %zu exact, %zu suffix, %zu glob; exceptions: %zu exact, %zu suffix, %zu glob\n",
             cfg->rules.exact.used, cfg->rules.suffix.used,
             cfg->rules.glob_count, cfg->exceptions.exact.used,
             cfg->exceptions.suffix.used, cfg->exceptions.glob_count);
}

void
log_config_warnings(const app_config_t *cfg) {
  for(size_t i = 0; i < cfg->warning_count; ++i) {
    log_printf("%s", cfg->warnings[i].text);
  }
  if(cfg->warnings_dropped != 0) {
    log_printf("[NanoDNS+] warning: %zu more config warning(s) suppressed\n",
               cfg->warnings_dropped);
  }
}
/*
void
log_listed_rules(const app_config_t *cfg) {
  const size_t limit = 64;

  for(size_t i = 0; i < cfg->upstream_count; ++i) {
    log_printf("[NanoDNS+] upstream[%zu] = %s\n", i, cfg->upstreams[i].text);
  }

  for(size_t i = 0; i < cfg->rules.count && i < limit; ++i) {
    char ip_text[INET_ADDRSTRLEN];
    if(inet_ntop(AF_INET, &cfg->rules.items[i].addr, ip_text,
                 sizeof(ip_text)) == NULL) {
      ip_text[0] = '\0';
    }
    log_printf("[NanoDNS+] rule[%zu] = %s -> %s\n", i, cfg->rules.items[i].mask,
               ip_text);
  }
  if(cfg->rules.count > limit) {
    log_printf("[NanoDNS+] ... and %zu more rule(s)\n", cfg->rules.count - limit);
  }

  for(size_t i = 0; i < cfg->exceptions.count && i < limit; ++i) {
    log_printf("[NanoDNS+] exception[%zu] = %s\n", i,
               cfg->exceptions.items[i].mask);
  }
  if(cfg->exceptions.count > limit) {
    log_printf("[NanoDNS+] ... and %zu more exception(s)\n",
               cfg->exceptions.count - limit);
  }
}
*/