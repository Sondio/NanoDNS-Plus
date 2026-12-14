/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#pragma once

#ifndef NANODNS_UTILS_H
#define NANODNS_UTILS_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>

#define APP_NAME "NanoDNS+"
#define APP_VERSION "0.4.1"
//#define APP_COPYRIGHT "(c) Drakmor"
#define APP_COPYRIGHT "Original by Drakmor\nOptimized & WebUI By Sondio"
#ifndef DATA_DIR
#  if defined(PLATFORM_LINUX)
#    define DATA_DIR "./nanodns_data"
#  else
#    define DATA_DIR "/data/nanodns"
#  endif
#endif
#define CONFIG_PATH DATA_DIR "/nanodns.ini"
#define DEFAULT_LOG_PATH DATA_DIR "/nanodns.log"

#define DNS_PORT 53
#define WEB_PORT 9053
#define WEB_TOKEN_MAX 64
#define MAX_DNS_PACKET 4096
#define MAX_UPSTREAMS 8
#define MAX_RULES_HARD 1000000
#define MAX_INCLUDE_DEPTH 4
#define DEFAULT_LOG_MAX_KB 1024
#define DEFAULT_CACHE_ENTRIES 512
#define DEFAULT_CACHE_MAX_TTL 300
#define DEFAULT_RELOAD_S 5
#define MAX_CACHE_ENTRIES 65536
#define MAX_CONFIG_WARNINGS 128
#define MAX_CONFIG_WARNING_LEN 256
#define MAX_DOMAIN_LEN 256
#define MAX_LOG_PATH 256
#define DEFAULT_TIMEOUT_MS 1500
#define LISTENER_RETRY_MS 1000
#define OVERRIDE_TTL 60

typedef struct {
  struct in_addr addr;
  char text[INET_ADDRSTRLEN];
} upstream_t;

typedef struct {
  char *mask;
  struct in_addr addr;
} rule_t;

typedef struct {
  const char *key;
  uint32_t rule;
} hslot_t;

typedef struct {
  hslot_t *slots;
  size_t cap;
  size_t used;
} htab_t;

typedef struct {
  uint32_t rule;
  size_t min_len;
  char *need;
} glob_entry_t;

typedef struct {
  rule_t *items;
  size_t count;
  size_t cap;
  htab_t exact;
  htab_t suffix;
  glob_entry_t *globs;
  size_t glob_count;
  size_t glob_cap;
} ruleset_t;

typedef struct {
  char text[MAX_CONFIG_WARNING_LEN];
} config_warning_t;

typedef struct {
  upstream_t upstreams[MAX_UPSTREAMS];
  size_t upstream_count;
  ruleset_t rules;
  ruleset_t exceptions;
  int timeout_ms;
  int debug_enabled;
  int quiet_enabled;
  int log_queries;
  int log_max_kb;
  int cache_entries;
  int cache_max_ttl;
  int reload_interval_s;
  int web_enabled;
  int web_port;
  char web_token[WEB_TOKEN_MAX];
  struct in_addr bind_addr;
  char bind_text[INET_ADDRSTRLEN];
  bool bind6_enabled;
  struct in6_addr bind6_addr;
  char bind6_text[INET6_ADDRSTRLEN];
  char log_path[MAX_LOG_PATH];
  config_warning_t warnings[MAX_CONFIG_WARNINGS];
  size_t warning_count;
  size_t warnings_dropped;
} app_config_t;

typedef struct {
  char *lines[8192];
  size_t count;
} str_list_t;

typedef struct {
  char *key;
  char *val;
} kv_item_t;

typedef struct {
  kv_item_t *items;
  size_t count;
  size_t cap;
  char *upstreams[MAX_UPSTREAMS];
  size_t upstream_count;
  char *timeout_ms;
  str_list_t overrides;
  str_list_t exceptions;
  str_list_t comments[5];
  int has_upstreams;
} old_cfg_data_t;

/* Time & encoding */
int64_t now_ms(void);
uint16_t read_u16(const uint8_t *ptr);
uint32_t read_u32(const uint8_t *ptr);
void write_u16(uint8_t *ptr, uint16_t value);
void write_u32(uint8_t *ptr, uint32_t value);

/* Strings & File I/O */
char *ltrim(char *s);
void rtrim(char *s);
char *trim(char *s);
void strip_inline_comment(char *s);
void normalize_domain(const char *input, char *output, size_t output_size);
int parse_int_strict(const char *text, int *value);
char *copy_string(const char *s);
uint64_t hash_str(const char *s);
void format_sockaddr(const struct sockaddr *addr, char *ip, size_t ip_len, uint16_t *port);
int ensure_runtime_dir_exists(const char *path);
int ensure_default_config_exists(const char *path);
int ensure_updated_config_exists(const char *path);
long read_line(FILE *fp, char **buf, size_t *cap);
int64_t config_stamp(const char *path);

/* Ruleset & Configuration */
void ruleset_clear(ruleset_t *rs);
long ruleset_match(const ruleset_t *rs, const char *domain, bool first_only);
void config_set_defaults(app_config_t *cfg);
void config_free(app_config_t *cfg);
void config_apply_builtin_upstreams(app_config_t *cfg);
int config_apply_builtin_overrides(app_config_t *cfg);
void config_apply_builtin_exceptions(app_config_t *cfg);
int config_finalize(app_config_t *cfg);
int load_config(const char *path, app_config_t *cfg);

#endif