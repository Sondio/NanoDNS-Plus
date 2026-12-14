/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#include "debug.h"
#include "network.h"
#include "utils.h"
#include "web.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#ifndef PLATFORM_LINUX
#include <sys/sysctl.h>
#endif
#include <unistd.h>

#if defined(PLATFORM_PS4)
#include <ps4/kernel.h>
#define PAYLOAD_EXEC_NAME "NanoDNS+_PS4.elf"
#elif defined(PLATFORM_PS5)
#include <ps5/kernel.h>
#define PAYLOAD_EXEC_NAME "NanoDNS+_PS5.elf"
#elif defined(PLATFORM_LINUX)
#define PAYLOAD_EXEC_NAME "NanoDNS+_linux"
#else
#error "Define PLATFORM_PS4, PLATFORM_PS5, or PLATFORM_LINUX"
#endif

#define PRIVILEGED_AUTHID 0x4801000000000013L
#define KI_PID_OFFSET 72
#define KI_TDNAME_OFFSET 447

int sceKernelSendNotificationRequest(int, void *, size_t, int);

typedef struct notify_request {
  char useless1[45];
  char message[3075];
} notify_request_t;

static atomic_bool g_running = true;
static atomic_bool g_reload_requested = false;
static atomic_bool g_flush_cache_requested = false;
static atomic_bool g_restart_requested = false;

static void
on_signal(int signo) {
#if defined(SIGHUP)
  if(signo == SIGHUP) {
    atomic_store(&g_reload_requested, true);
    return;
  }
#endif
  atomic_store(&g_running, false);
}

#if defined(PLATFORM_PS5)
static int
find_pid(const char *name) {
  int mib[4] = {1, 14, 8, 0};
  pid_t mypid = getpid();
  pid_t pid = -1;
  size_t buf_size;
  uint8_t *buf;

  if(sysctl(mib, 4, NULL, &buf_size, NULL, 0) != 0) {
    return -1;
  }

  buf = malloc(buf_size);
  if(buf == NULL) {
    return -1;
  }

  if(sysctl(mib, 4, buf, &buf_size, NULL, 0) != 0) {
    free(buf);
    return -1;
  }

  for(uint8_t *ptr = buf; ptr < (buf + buf_size);) {
    int ki_structsize = *(int *)ptr;

    if(ki_structsize <= KI_TDNAME_OFFSET ||
       ptr + ki_structsize > buf + buf_size) {
      break;
    }
    pid_t ki_pid = *(pid_t *)&ptr[KI_PID_OFFSET];
    char *ki_tdname = (char *)&ptr[KI_TDNAME_OFFSET];

    ptr += ki_structsize;
    if(!strcmp(name, ki_tdname) && ki_pid != mypid) {
      pid = ki_pid;
    }
  }

  free(buf);
  return pid;
}

static int
terminate_existing_instances(const char *name) {
  pid_t pid;
  int attempts = 0;

  while((pid = find_pid(name)) > 0) {
    if(++attempts > 10) {
      log_printf("[NanoDNS+] previous instance pid=%d does not exit\n", pid);
      return -1;
    }

    log_printf("[NanoDNS+] terminating previous instance pid=%d name=%s\n", pid,
               name);
    if(kill(pid, SIGKILL) != 0) {
      log_errno("kill(previous instance)");
      return -1;
    }

    sleep(1);
  }

  return 0;
}
#endif

static int
elevate_privileges(void) {
  pid_t pid = getpid();

#if defined(PLATFORM_PS4) || defined(PLATFORM_LINUX)
  (void)pid;
  return 0;
#else
  if(kernel_set_ucred_authid(pid, PRIVILEGED_AUTHID) != 0) {
    log_printf("[NanoDNS+] unable to change AuthID for pid %d\n", pid);
    return -1;
  }

  log_printf("[NanoDNS+] AuthID updated for pid %d\n", pid);
  return 0;
#endif
}

static int
send_startup_notification(const app_config_t *cfg, bool ipv4_listening,
                          bool ipv6_listening) {
#if defined(PLATFORM_LINUX)
  (void)cfg;
  (void)ipv4_listening;
  (void)ipv6_listening;
  return 0;
#else
  notify_request_t req;
  char web_line[48];
  int rc;

  memset(&req, 0, sizeof(req));
  if(cfg->web_enabled) {
    snprintf(web_line, sizeof(web_line), "\nWebUI: :%d", cfg->web_port);
  } else {
    web_line[0] = '\0';
  }
  if(ipv4_listening && ipv6_listening) {
    rc = snprintf(req.message, sizeof(req.message),
                  "%s v%s\n%s\nListening on %s:%d and [%s]:%d%s",
                  APP_NAME, APP_VERSION, APP_COPYRIGHT, cfg->bind_text, DNS_PORT,
                  cfg->bind6_text, DNS_PORT, web_line);
  } else if(ipv6_listening) {
    rc = snprintf(req.message, sizeof(req.message),
                  "%s v%s\n%s\nListening on [%s]:%d%s", APP_NAME,
                  APP_VERSION, APP_COPYRIGHT, cfg->bind6_text, DNS_PORT,
                  web_line);
  } else if(ipv4_listening) {
    rc = snprintf(req.message, sizeof(req.message),
                  "%s v%s\n%s\nListening on %s:%d%s", APP_NAME,
                  APP_VERSION, APP_COPYRIGHT, cfg->bind_text, DNS_PORT,
                  web_line);
  } else {
    rc = snprintf(req.message, sizeof(req.message),
                  "%s v%s\n%s\nNo DNS listener active", APP_NAME, APP_VERSION,
                  APP_COPYRIGHT);
  }
  if(rc < 0 || (size_t)rc >= sizeof(req.message)) {
    log_printf("[NanoDNS+] failed to build startup notification message\n");
    return -1;
  }

  rc = sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
  if(rc != 0) {
    log_printf("[NanoDNS+] sceKernelSendNotificationRequest failed: %d\n", rc);
    return -1;
  }

  return 0;
#endif
}

static void
reload_config_if_changed(app_config_t **cfg_ptr, int *upstream_fds,
                         server_listener_t *listeners, int64_t *stamp,
                         bool force, bool allow_rebind) {
  app_config_t *old = *cfg_ptr;
  app_config_t *fresh;
  int64_t cur = config_stamp(CONFIG_PATH);

  if(!force && !allow_rebind && (cur < 0 || cur == *stamp)) {
    return;
  }

  *stamp = cur;

  fresh = calloc(1, sizeof(*fresh));
  if(fresh == NULL) {
    log_printf("[NanoDNS+] reload: out of memory, keeping current config\n");
    return;
  }

  if(load_config(CONFIG_PATH, fresh) != 0) {
    log_printf("[NanoDNS+] reload: cannot load %s, keeping current config\n",
               CONFIG_PATH);
    free(fresh);
    return;
  }

  log_printf("[NanoDNS+] reloading %s\n", CONFIG_PATH);
  log_config_warnings(fresh);

  bool bind_changed =
      (fresh->bind_addr.s_addr != old->bind_addr.s_addr ||
       fresh->bind6_enabled != old->bind6_enabled ||
       memcmp(&fresh->bind6_addr, &old->bind6_addr, sizeof(old->bind6_addr)) !=
           0);

  if(bind_changed) {
    if(allow_rebind) {
      log_printf("[NanoDNS+] restarting DNS listeners on new bind addresses\n");
      for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
        invalidate_server_listener(&listeners[i]);
        listeners[i].retry_enabled = (i == SERVER_LISTENER_IPV4);
        (void)open_server_listener(fresh, &listeners[i]);
        if(listeners[i].fd >= 0) {
          log_server_listener_addr(fresh, &listeners[i], "listening on");
        }
      }

      if(listeners[SERVER_LISTENER_IPV4].fd < 0) {
        log_printf("[NanoDNS+] cannot bind the new address, falling back to %s\n",
                   old->bind_text);
        fresh->bind_addr = old->bind_addr;
        memcpy(fresh->bind_text, old->bind_text, sizeof(fresh->bind_text));
        fresh->bind6_enabled = old->bind6_enabled;
        fresh->bind6_addr = old->bind6_addr;
        memcpy(fresh->bind6_text, old->bind6_text, sizeof(fresh->bind6_text));
        for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
          invalidate_server_listener(&listeners[i]);
          listeners[i].retry_enabled = (i == SERVER_LISTENER_IPV4);
          (void)open_server_listener(fresh, &listeners[i]);
          if(listeners[i].fd >= 0) {
            log_server_listener_addr(fresh, &listeners[i], "listening on");
          }
        }
      }
    } else {
      log_printf("[NanoDNS+] reload: bind/bind6 changes need a service restart, keeping current addresses\n");
      fresh->bind_addr = old->bind_addr;
      memcpy(fresh->bind_text, old->bind_text, sizeof(fresh->bind_text));
      fresh->bind6_enabled = old->bind6_enabled;
      fresh->bind6_addr = old->bind6_addr;
      memcpy(fresh->bind6_text, old->bind6_text, sizeof(fresh->bind6_text));
    }
  }

  logger_apply_config(fresh);
  close_upstream_sockets(upstream_fds, MAX_UPSTREAMS);
  cache_init((size_t)fresh->cache_entries);

  *cfg_ptr = fresh;
  config_free(old);
  free(old);

  log_config_summary(fresh);
}

int
main(void) {
  app_config_t *cfg;
  int upstream_fds[MAX_UPSTREAMS];
  server_listener_t listeners[SERVER_LISTENER_COUNT];
  struct pollfd pfds[SERVER_LISTENER_COUNT];
  size_t poll_listener_index[SERVER_LISTENER_COUNT];
  int config_state;
  int config_errno = 0;
  int config_loaded = 0;
  int data_dir_state;
  int data_dir_errno = 0;
  int64_t config_stamp_value;
  int64_t next_reload_ms;

  cfg = calloc(1, sizeof(*cfg));
  if(cfg == NULL) {
    return EXIT_FAILURE;
  }

  for(size_t i = 0; i < MAX_UPSTREAMS; ++i) {
    upstream_fds[i] = -1;
  }

  init_server_listener(&listeners[SERVER_LISTENER_IPV4], AF_INET, "IPv4",
                       true);
  init_server_listener(&listeners[SERVER_LISTENER_IPV6], AF_INET6, "IPv6",
                       false);

#if defined(PLATFORM_PS5)
  (void)syscall(SYS_thr_set_name, -1, PAYLOAD_EXEC_NAME);
#endif

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
#if defined(SIGHUP)
  signal(SIGHUP, on_signal);
#endif
#if defined(SIGPIPE)
  signal(SIGPIPE, SIG_IGN);
#endif

  data_dir_state = ensure_runtime_dir_exists(DATA_DIR);
  if(data_dir_state < 0) {
    data_dir_errno = errno;
  }

  config_state = ensure_updated_config_exists(CONFIG_PATH);
  if(config_state < 0) {
    config_errno = errno;
  }

  config_stamp_value = config_stamp(CONFIG_PATH);

  if(load_config(CONFIG_PATH, cfg) != 0) {
    config_set_defaults(cfg);
    config_apply_builtin_upstreams(cfg);
    (void)config_apply_builtin_overrides(cfg);
    config_apply_builtin_exceptions(cfg);
    (void)config_finalize(cfg);
  } else {
    config_loaded = 1;
  }

  (void)logger_init(cfg);
  print_banner();
  if(config_state == 1) {
    log_printf("[NanoDNS+] created default config at %s\n", CONFIG_PATH);
  } else if(config_state == 2) {
    log_printf("[NanoDNS+] migrated legacy config to %s (backup saved as %s.old)\n",
               CONFIG_PATH, CONFIG_PATH);
  } else if(config_state < 0) {
    log_printf("[NanoDNS+] could not create/update %s: %s\n", CONFIG_PATH,
               strerror(config_errno));
  }
  log_config_warnings(cfg);

  if(data_dir_state == 1) {
    log_printf("[NanoDNS+] created runtime directory %s\n", DATA_DIR);
  } else if(data_dir_state < 0) {
    log_printf("[NanoDNS+] could not create %s: %s\n", DATA_DIR,
               strerror(data_dir_errno));
  }

  if(config_state == 1) {
    log_printf("[NanoDNS+] created default config at %s\n", CONFIG_PATH);
  } else if(config_state < 0) {
    log_printf("[NanoDNS+] could not create %s: %s\n", CONFIG_PATH,
               strerror(config_errno));
  }

  if(!config_loaded) {
    log_printf("[NanoDNS+] could not fully load %s, using fallback defaults\n",
               CONFIG_PATH);
  }

  if(logger_has_file()) {
    log_printf("[NanoDNS+] log file: %s\n", cfg->log_path);
  }
  log_printf("[NanoDNS+] debug output: %s\n",
             cfg->debug_enabled ? "enabled" : "disabled");
  log_printf("[NanoDNS+] quiet mode: %s\n",
             cfg->quiet_enabled ? "enabled" : "disabled");
  log_printf("[NanoDNS+] bind IPv4: %s:%d\n", cfg->bind_text, DNS_PORT);
  if(cfg->bind6_enabled) {
    log_printf("[NanoDNS+] bind IPv6: [%s]:%d\n", cfg->bind6_text, DNS_PORT);
  } else {
    log_printf("[NanoDNS+] bind IPv6: disabled\n");
  }
  log_config_summary(cfg);
  //log_listed_rules(cfg);

#if defined(PLATFORM_PS5)
  if(terminate_existing_instances(PAYLOAD_EXEC_NAME) != 0) {
    close_upstream_sockets(upstream_fds, MAX_UPSTREAMS);
    logger_fini();
    config_free(cfg);
    free(cfg);
    return EXIT_FAILURE;
  }
#endif

  if(elevate_privileges() != 0) {
    close_upstream_sockets(upstream_fds, MAX_UPSTREAMS);
    logger_fini();
    config_free(cfg);
    free(cfg);
    return EXIT_FAILURE;
  }

  if(net_init() != 0) {
    close_upstream_sockets(upstream_fds, MAX_UPSTREAMS);
    logger_fini();
    config_free(cfg);
    free(cfg);
    return 1;
  }

  cache_init((size_t)cfg->cache_entries);

  for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
    (void)open_server_listener(cfg, &listeners[i]);
  }

  if(listeners[SERVER_LISTENER_IPV4].fd < 0 &&
     listeners[SERVER_LISTENER_IPV6].fd < 0) {
    close_upstream_sockets(upstream_fds, MAX_UPSTREAMS);
    cache_reset();
    net_fini();
    logger_fini();
    config_free(cfg);
    free(cfg);
    return 1;
  }

  for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
    if(listeners[i].fd >= 0) {
      log_server_listener_addr(cfg, &listeners[i], "listening on");
    }
  }
  if(!cfg->bind6_enabled) {
    log_printf("[NanoDNS+] IPv6 listener disabled by config\n");
  } else if(listeners[SERVER_LISTENER_IPV6].fd < 0) {
    log_printf("[NanoDNS+] continuing without IPv6 listener\n");
  }

  /* Start thread WebUI on port 9053 */
  if(cfg->web_enabled) {
    web_control_t web_ctrl;

    memset(&web_ctrl, 0, sizeof(web_ctrl));
    web_ctrl.running = &g_running;
    web_ctrl.reload_requested = &g_reload_requested;
    web_ctrl.flush_cache_requested = &g_flush_cache_requested;
    web_ctrl.restart_requested = &g_restart_requested;
    web_ctrl.port = cfg->web_port;
    snprintf(web_ctrl.token, sizeof(web_ctrl.token), "%s", cfg->web_token);
    snprintf(web_ctrl.log_path, sizeof(web_ctrl.log_path), "%s", cfg->log_path);
    (void)web_ui_start(&web_ctrl);
  } else {
    log_printf("[NanoDNS+] WebUI disabled by config\n");
  }

  if(!cfg->quiet_enabled) {
    (void)send_startup_notification(
        cfg, listeners[SERVER_LISTENER_IPV4].fd >= 0,
        listeners[SERVER_LISTENER_IPV6].fd >= 0);
  }

  next_reload_ms = now_ms() + (int64_t)cfg->reload_interval_s * 1000;

  while(atomic_load(&g_running)) {
    nfds_t poll_count = 0;
    int64_t current_ms = now_ms();
    int poll_rc;

    if(atomic_exchange(&g_restart_requested, false)) {
      log_printf("[NanoDNS+] applying configuration and re-binding listeners\n");
      reload_config_if_changed(&cfg, upstream_fds, listeners, &config_stamp_value,
                               true, true);
      next_reload_ms = current_ms + (int64_t)cfg->reload_interval_s * 1000;
    } else if(atomic_exchange(&g_reload_requested, false)) {
      log_printf("[NanoDNS+] reload requested, reloading config\n");
      reload_config_if_changed(&cfg, upstream_fds, listeners, &config_stamp_value,
                               true, false);
      next_reload_ms = current_ms + (int64_t)cfg->reload_interval_s * 1000;
    } else if(cfg->reload_interval_s > 0 && current_ms >= next_reload_ms) {
      reload_config_if_changed(&cfg, upstream_fds, listeners, &config_stamp_value,
                               false, false);
      next_reload_ms = current_ms + (int64_t)cfg->reload_interval_s * 1000;
    }

    if(atomic_exchange(&g_flush_cache_requested, false)) {
      log_printf("[NanoDNS+] flushing DNS cache\n");
      cache_init((size_t)cfg->cache_entries);
    }

    for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
      if(listeners[i].fd < 0 && listeners[i].retry_enabled &&
         current_ms >= listeners[i].retry_at_ms) {
        log_server_listener_addr(cfg, &listeners[i],
                                 "attempting to restore listening socket on");
        if(open_server_listener(cfg, &listeners[i]) == 0) {
          log_server_listener_addr(cfg, &listeners[i],
                                   "listening socket restored on");
        }
      }
    }

    if(listeners[SERVER_LISTENER_IPV4].fd < 0 &&
       listeners[SERVER_LISTENER_IPV6].fd < 0) {
      sleep(1);
      continue;
    }

    for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
      if(listeners[i].fd < 0) {
        continue;
      }

      poll_listener_index[poll_count] = i;
      pfds[poll_count].fd = listeners[i].fd;
      pfds[poll_count].events = POLLIN;
      pfds[poll_count].revents = 0;
      ++poll_count;
    }

    poll_rc = poll(pfds, poll_count, 500);
    if(poll_rc == 0) {
      continue;
    }

    if(poll_rc < 0) {
      if(errno == EINTR) {
        continue;
      }

      log_errno("poll(server)");
      if(server_socket_needs_reopen(errno)) {
        for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
          invalidate_server_listener(&listeners[i]);
        }
      }
      continue;
    }

    for(nfds_t i = 0; i < poll_count; ++i) {
      handle_server_listener_event(cfg, &listeners[poll_listener_index[i]],
                                   upstream_fds, pfds[i].revents);
    }
  }

  web_ui_stop();

  cache_stats_t final_stats;
  cache_get_stats(&final_stats);
  log_printf("[NanoDNS+] shutting down (cache: %llu hit(s), %llu miss(es), %llu store(s))\n",
             (unsigned long long)final_stats.hits,
             (unsigned long long)final_stats.misses,
             (unsigned long long)final_stats.stores);

  for(size_t i = 0; i < SERVER_LISTENER_COUNT; ++i) {
    invalidate_server_listener(&listeners[i]);
  }
  close_upstream_sockets(upstream_fds, MAX_UPSTREAMS);
  cache_reset();
  net_fini();
  logger_fini();
  config_free(cfg);
  free(cfg);
  return 0;
}