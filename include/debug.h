/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#pragma once

#ifndef NANODNS_DEBUG_H
#define NANODNS_DEBUG_H

#include "utils.h"

#include <stdatomic.h>

/* read by every thread, written on reload: atomic */
extern atomic_int g_debug_enabled;
extern atomic_int g_log_queries;

#define QLOG(...)                                                              \
  do {                                                                         \
    if(g_log_queries) {                                                        \
      log_printf(__VA_ARGS__);                                                 \
    }                                                                          \
  } while(0)

int logger_init(const app_config_t *cfg);
void logger_apply_config(const app_config_t *cfg);
void logger_fini(void);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void log_errno(const char *what);
void print_banner(void);
void log_config_summary(const app_config_t *cfg);
void log_config_warnings(const app_config_t *cfg);
//void log_listed_rules(const app_config_t *cfg);
bool logger_has_file(void);

#endif