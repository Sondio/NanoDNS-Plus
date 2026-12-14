/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#pragma once

#ifndef NANODNS_WEB_H
#define NANODNS_WEB_H

#include "utils.h"

#include <stdatomic.h>

typedef struct {
  atomic_bool *running;
  atomic_bool *reload_requested;
  atomic_bool *flush_cache_requested;
  atomic_bool *restart_requested;
  int port;                        /* TCP port of the WebUI */
  char token[WEB_TOKEN_MAX];       /* empty = no token required */
  char log_path[MAX_LOG_PATH];     /* log file shown by /api/logs */
} web_control_t;

int web_ui_start(const web_control_t *ctrl);
void web_ui_stop(void);

#endif
