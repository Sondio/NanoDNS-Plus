/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#pragma once

#ifndef NANODNS_NETWORK_H
#define NANODNS_NETWORK_H

#include "utils.h"

enum {
  SERVER_LISTENER_IPV4 = 0,
  SERVER_LISTENER_IPV6 = 1,
  SERVER_LISTENER_COUNT = 2,
};

typedef struct {
  int fd;
  int family;
  const char *name;
  bool retry_enabled;
  int64_t retry_at_ms;
} server_listener_t;

typedef struct {
  uint64_t hits;
  uint64_t misses;
  uint64_t stores;
  uint64_t local;      /* answered locally (overrides) */
  uint64_t forwarded;  /* answered by an upstream server */
  uint64_t skipped;    /* forwarded queries that cannot use the cache */
  uint64_t rejected;   /* upstream answers that were not cacheable */
  size_t slots;
} cache_stats_t;

int net_init(void);
void net_fini(void);

/* Cache DNS */
void cache_init(size_t entries);
void cache_reset(void);
void cache_get_stats(cache_stats_t *stats);

/* Listener & Upstream Sockets */
void init_server_listener(server_listener_t *listener, int family, const char *name, bool retry_enabled);
void invalidate_server_listener(server_listener_t *listener);
void log_server_listener_addr(const app_config_t *cfg, const server_listener_t *listener, const char *prefix);
int open_server_listener(const app_config_t *cfg, server_listener_t *listener);
void close_upstream_sockets(int *fds, size_t count);
int server_socket_needs_reopen(int err);
void handle_server_listener_event(const app_config_t *cfg, server_listener_t *listener, int *upstream_fds, short revents);

#endif