/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#include "utils.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

static const char *k_default_config =
    "# " APP_NAME " configuration\n"
    "#\n"
    "# [general]\n"
    "# log=<path>\n"
    "# debug=0|1\n"
    "# quiet=0|1\n"
    "# log_queries=0|1 (log every query/answer, default 1)\n"
    "# log_max_kb=<n> (rotate the log at this size, 0 = never)\n"
    "# cache=<entries> (response cache, 0 = off, default 512)\n"
    "# cache_ttl_max=<seconds> (default 300)\n"
    "# reload=<seconds> (re-read this file when it changes, 0 = off)\n"
    "# web=0|1 (WebUI, default 1; needs a restart to change)\n"
    "# web_port=<port> (default 9053)\n"
    "# web_token=<secret> (if set, the WebUI API asks for it; max 63 chars)\n"
    "# bind=<IPv4>\n"
    "# bind6=<IPv6>|off\n"
    "#\n"
    "# [upstream]\n"
    "# server=<IPv4>\n"
    "# timeout_ms=<integer-total-budget>\n"
    "#\n"
    "# [overrides]\n"
	"# include=/data/nanodns/blocklist_extra.txt\n"
    "# <dns-mask>=<IPv4>\n"
    "#\n"
    "# [exceptions]\n"
    "# One hostname or mask per line; these bypass local overrides\n"
	"# include=/data/nanodns/exceptions_custom.txt\n"
    "\n"
    "[general]\n"
    "log=" DEFAULT_LOG_PATH "\n"
    "debug=0\n"
    "quiet=0\n"
    "bind=127.0.0.1\n"
    "bind6=::1\n"
    "\n"
    "[upstream]\n"
    "server=1.1.1.1\n"
    "server=8.8.8.8\n"
    "server=77.88.8.8\n"
    "timeout_ms=1500\n"
    "\n"
    "[overrides]\n"
    "*.playstation.com=0.0.0.0\n"
    "*.playstation.com.*=0.0.0.0\n"
    "playstation.com=0.0.0.0\n"
    "*.playstation.net=0.0.0.0\n"
    "*.playstation.net.*=0.0.0.0\n"
    "*.psndl.net=0.0.0.0\n"
    "playstation.net=0.0.0.0\n"
    "psndl.net=0.0.0.0\n"
    "#\n"
    "# ad/analytics\n"
    "#\n"
    "*.admob.com=0.0.0.0\n"
    "admob.com=0.0.0.0\n"
    "*.moatads.com=0.0.0.0\n"
    "moatads.com=0.0.0.0\n"
    "*.comscore.com=0.0.0.0\n"
    "*.tune.com=0.0.0.0\n"
    "tune.com=0.0.0.0\n"
    "*.intercom.io=0.0.0.0\n"
    "intercom.io=0.0.0.0\n"
    "*.doubleclick.net=0.0.0.0\n"
    "doubleclick.net=0.0.0.0\n"
    "*.pubmatic.com=0.0.0.0\n"
    "*.adjust.com=0.0.0.0\n"
    "adjust.com=0.0.0.0\n"
    "#\n"
    "# Spotify ads / tracking / crash / event\n"
    "#\n"
    "adeventtracker.spotify.com=0.0.0.0\n"
    "ads-fa.spotify.com=0.0.0.0\n"
    "ads-akp.spotify.com=0.0.0.0\n"
    "ads-sp-lon.cdn.spotify.com=0.0.0.0\n"
    "ads.spotify.com=0.0.0.0\n"
    "adstudio.spotify.com=0.0.0.0\n"
    "ad.audio-ak.cdn.spotify.com=0.0.0.0\n"
    "ad.video-ak.cdn.spotify.com=0.0.0.0\n"
    "adlab.spotify.com=0.0.0.0\n"
    "analytics.spotify.com=0.0.0.0\n"
    "analytics.spotify.net=0.0.0.0\n"
    "audio-ads.spotify.com=0.0.0.0\n"
    "crashdump.spotify.com=0.0.0.0\n"
    "crashdump.ciqe-gslb.spotify.com=0.0.0.0\n"
    "log.spotify.com=0.0.0.0\n"
    "log2.spotify.com=0.0.0.0\n"
    "metadatafeedback.spotify.com=0.0.0.0\n"
    "#\n"
    "# Other ad / tracker / crash analytics\n"
    "#\n"
    "078d9f6a6dc1.cdn4.forter.com=0.0.0.0\n"
    "2qbjhhcl4u87btjbo7dh8vi2n.litix.io=0.0.0.0\n"
    "a.adk2x.com=0.0.0.0\n"
    "ad.atdmt.com=0.0.0.0\n"
    "ad3.adfarm1.adition.com=0.0.0.0\n"
    "ade.googlesyndication.com=0.0.0.0\n"
    "adnxs.com=0.0.0.0\n"
    "ads-twitter.com=0.0.0.0\n"
    "ads-west-colo.adsymptotic.com=0.0.0.0\n"
    "ads.facebook.com=0.0.0.0\n"
    "ads.flurry.com=0.0.0.0\n"
    "ads.linkedin.com=0.0.0.0\n"
    "ads.yahoo.com=0.0.0.0\n"
    "adserver.adtechus.com=0.0.0.0\n"
    "adservice.google.co=0.0.0.0\n"
    "adservice.google.co.uk=0.0.0.0\n"
    "ams1-ib.adnxs.com=0.0.0.0\n"
    "anycast.pixel.adsafeprotected.com=0.0.0.0\n"
    "api.admob.xiaomi.com=0.0.0.0\n"
    "api.branch.io=0.0.0.0\n"
    "api.mixpanel.com=0.0.0.0\n"
    "api.safedk.com=0.0.0.0\n"
    "ar.voicefive.com=0.0.0.0\n"
    "b.scorecardresearch.com=0.0.0.0\n"
    "beacon-ams3.rubiconproject.com=0.0.0.0\n"
    "bounceexchange.com=0.0.0.0\n"
    "branch.io=0.0.0.0\n"
    "bs.serving-sys.com=0.0.0.0\n"
    "cdn.ravenjs.com=0.0.0.0\n"
    "combine.urbanairship.com=0.0.0.0\n"
    "comscore.net=0.0.0.0\n"
    "comscore.org=0.0.0.0\n"
    "comscoredatagems.com=0.0.0.0\n"
    "comscoredatamine.com=0.0.0.0\n"
    "comscoredirect.net=0.0.0.0\n"
    "comscorenetworks.net=0.0.0.0\n"
    "content.bitsontherun.com=0.0.0.0\n"
    "core.insightexpressai.com=0.0.0.0\n"
    "crashlytics.163.com=0.0.0.0\n"
    "crashlytics.com=0.0.0.0\n"
    "crashlytics.twimg.com=0.0.0.0\n"
    "decide.mixpanel.com=0.0.0.0\n"
    "doubleclick.com=0.0.0.0\n"
    "ds.serving-sys.com=0.0.0.0\n"
    "dt.adsafeprotected.com=0.0.0.0\n"
    "e.crashlytics.com=0.0.0.0\n"
    "eu-gmtdmp.gd1.mookie1.com=0.0.0.0\n"
    "event.spotxchange.com=0.0.0.0\n"
    "fw.adsafeprotected.com=0.0.0.0\n"
    "google-analytics.com=0.0.0.0\n"
    "googleadservices.com=0.0.0.0\n"
    "googlesyndication.com=0.0.0.0\n"
    "googletagservices.com=0.0.0.0\n"
    "ib.adnxs.com=0.0.0.0\n"
    "idsync-ext.rlcdn.com=0.0.0.0\n"
    "imagesrv.adition.com=0.0.0.0\n"
    "infoevent.startappservice.com=0.0.0.0\n"
    "links.iterable.com=0.0.0.0\n"
    "litix.io=0.0.0.0\n"
    "media-match.com=0.0.0.0\n"
    "media-router-flurry7.prod.media.wg1.b.yahoo.com=0.0.0.0\n"
    "mixpanel.com=0.0.0.0\n"
    "moat.pxl.ace.advertising.com=0.0.0.0\n"
    "moatads.com.edgekey.net=0.0.0.0\n"
    "mobile.events.data.microsoft.com=0.0.0.0\n"
    "mycomscore.com=0.0.0.0\n"
    "na.gmtdmp.com=0.0.0.0\n"
    "pagead2.googlesyndication.com=0.0.0.0\n"
    "pagead46.l.doubleclick.net=0.0.0.0\n"
    "partner.googleadservices.com=0.0.0.0\n"
    "pixel.admobclick.com=0.0.0.0\n"
    "pixel.quantserve.com=0.0.0.0\n"
    "quantcast584928381.s.moatpixel.com=0.0.0.0\n"
    "region1.app-measurement.com=0.0.0.0\n"
    "reports.crashlytics.com=0.0.0.0\n"
    "rts.mobula.sdk.duapps.com=0.0.0.0\n"
    "s.2mdn.net=0.0.0.0\n"
    "s0.2mdn.net=0.0.0.0\n"
    "sb.scorecardresearch.com=0.0.0.0\n"
    "sb.voicefive.com=0.0.0.0\n"
    "sdkm.w.inmobi.com=0.0.0.0\n"
    "search.spotxchange.com=0.0.0.0\n"
    "secure-gg.imrworldwide.com=0.0.0.0\n"
    "secure.adnxs.com=0.0.0.0\n"
    "secure.insightexpressai.com=0.0.0.0\n"
    "seen-on-screen.thewhizmarketing.com=0.0.0.0\n"
    "sentry.io=0.0.0.0\n"
    "settings.crashlytics.com=0.0.0.0\n"
    "spotxchange.com=0.0.0.0\n"
    "ssl.google-analytics.com=0.0.0.0\n"
    "switchboard.mixpanel.com=0.0.0.0\n"
    "sync.adaptv.advertising.com=0.0.0.0\n"
    "sync.search.spotxchange.com=0.0.0.0\n"
    "t.myvisualiq.net=0.0.0.0\n"
    "tpc.googlesyndication.com=0.0.0.0\n"
    "track.leanlab.co=0.0.0.0\n"
    "tracking.admobsphere.com=0.0.0.0\n"
    "tribpubdfp745347008913.s.moatpixel.com=0.0.0.0\n"
    "udm.scorecardresearch.com=0.0.0.0\n"
    "v.jwpcdn.com=0.0.0.0\n"
    "video-ad-stats.googlesyndication.com=0.0.0.0\n"
    "vt.myvisualiq.net=0.0.0.0\n"
    "wildcard.moatads.com.edgekey.net=0.0.0.0\n"
    "www.api.branch.io=0.0.0.0\n"
    "www.googleadservices.com=0.0.0.0\n"
    "www.googletagservices.com=0.0.0.0\n"
    "www.mixpanel.com=0.0.0.0\n"
    "www.mycomscore.net=0.0.0.0\n"
    "www.spotx.tv=0.0.0.0\n"
    "#\n"
    "\n"
    "[exceptions]\n"
    "feature.api.playstation.com\n"
    "*.stun.playstation.net\n"
    "stun.*.playstation.net\n"
    "ena.net.playstation.net\n"
    "post.net.playstation.net\n"
    "gst.prod.dl.playstation.net\n";

int64_t
now_ms(void) {
#if defined(CLOCK_MONOTONIC)
  struct timespec ts;
  if(clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
  }
#endif
  struct timeval tv;
  if(gettimeofday(&tv, NULL) != 0) {
    return 0;
  }
  return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

uint16_t
read_u16(const uint8_t *ptr) {
  return (uint16_t)(((uint16_t)ptr[0] << 8) | ptr[1]);
}

uint32_t
read_u32(const uint8_t *ptr) {
  return ((uint32_t)ptr[0] << 24) | ((uint32_t)ptr[1] << 16) |
         ((uint32_t)ptr[2] << 8) | ptr[3];
}

void
write_u16(uint8_t *ptr, uint16_t value) {
  ptr[0] = (uint8_t)((value >> 8) & 0xff);
  ptr[1] = (uint8_t)(value & 0xff);
}

void
write_u32(uint8_t *ptr, uint32_t value) {
  ptr[0] = (uint8_t)((value >> 24) & 0xff);
  ptr[1] = (uint8_t)((value >> 16) & 0xff);
  ptr[2] = (uint8_t)((value >> 8) & 0xff);
  ptr[3] = (uint8_t)(value & 0xff);
}

char *
ltrim(char *s) {
  while(*s && isspace((unsigned char)*s)) {
    ++s;
  }
  return s;
}

void
rtrim(char *s) {
  size_t len = strlen(s);
  while(len > 0 && isspace((unsigned char)s[len - 1])) {
    s[--len] = '\0';
  }
}

char *
trim(char *s) {
  s = ltrim(s);
  rtrim(s);
  return s;
}

void
strip_inline_comment(char *s) {
  char *hash = strchr(s, '#');
  char *semi = strchr(s, ';');
  char *cut = NULL;

  if(hash && semi) {
    cut = hash < semi ? hash : semi;
  } else if(hash) {
    cut = hash;
  } else if(semi) {
    cut = semi;
  }

  if(cut) {
    *cut = '\0';
    rtrim(s);
  }
}

void
normalize_domain(const char *input, char *output, size_t output_size) {
  size_t out = 0;

  if(output_size == 0) {
    return;
  }

  for(; *input != '\0' && out + 1 < output_size; ++input) {
    output[out++] = (char)tolower((unsigned char)*input);
  }

  while(out > 0 && output[out - 1] == '.') {
    --out;
  }

  output[out] = '\0';
}

int
parse_int_strict(const char *text, int *value) {
  char *end = NULL;
  long parsed;

  errno = 0;
  parsed = strtol(text, &end, 10);
  if(errno != 0 || end == text || *end != '\0' || parsed < INT_MIN ||
     parsed > INT_MAX) {
    return -1;
  }

  *value = (int)parsed;
  return 0;
}

char *
copy_string(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = malloc(n);

  if(p != NULL) {
    memcpy(p, s, n);
  }
  return p;
}

uint64_t
hash_str(const char *s) {
  uint64_t h = 1469598103934665603ULL;

  while(*s != '\0') {
    h ^= (uint8_t)*s++;
    h *= 1099511628211ULL;
  }

  return h;
}

void
format_sockaddr(const struct sockaddr *addr, char *ip, size_t ip_len,
                uint16_t *port) {
  if(addr->sa_family == AF_INET) {
    const struct sockaddr_in *sin = (const struct sockaddr_in *)addr;
    if(inet_ntop(AF_INET, &sin->sin_addr, ip, ip_len) == NULL) {
      snprintf(ip, ip_len, "<invalid>");
    }
    *port = ntohs(sin->sin_port);
  } else if(addr->sa_family == AF_INET6) {
    const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)addr;
    if(inet_ntop(AF_INET6, &sin6->sin6_addr, ip, ip_len) == NULL) {
      snprintf(ip, ip_len, "<invalid>");
    }
    *port = ntohs(sin6->sin6_port);
  } else {
    snprintf(ip, ip_len, "<unknown>");
    *port = 0;
  }
}

int
ensure_runtime_dir_exists(const char *path) {
  struct stat st;

  if(stat(path, &st) == 0) {
    if(S_ISDIR(st.st_mode)) {
      return 0;
    }
    errno = ENOTDIR;
    return -1;
  }

  if(mkdir(path, 0777) != 0) {
    return -1;
  }

  return 1;
}

int
ensure_default_config_exists(const char *path) {
  struct stat st;
  FILE *fp;

  if(stat(path, &st) == 0) {
    return 0;
  }

  fp = fopen(path, "w");
  if(fp == NULL) {
    return -1;
  }

  if(fputs(k_default_config, fp) == EOF) {
    fclose(fp);
    errno = EIO;
    return -1;
  }

  if(fclose(fp) != 0) {
    return -1;
  }

  return 1;
}

static void
str_list_add_unique(str_list_t *list, const char *s) {
  char *copy;
  if(s == NULL || *s == '\0') {
    return;
  }
  for(size_t i = 0; i < list->count; ++i) {
    if(strcmp(list->lines[i], s) == 0) {
      return;
    }
  }
  if(list->count >= 4096) {
    return;
  }
  copy = copy_string(s);
  if(copy != NULL) {
    list->lines[list->count++] = copy;
  }
}

static void
str_list_free(str_list_t *list) {
  for(size_t i = 0; i < list->count; ++i) {
    free(list->lines[i]);
  }
  list->count = 0;
}

static void
old_cfg_set_kv(old_cfg_data_t *d, const char *k, const char *v) {
  for(size_t i = 0; i < d->count; ++i) {
    if(strcasecmp(d->items[i].key, k) == 0) {
      char *nv = copy_string(v);
      if(nv != NULL) {
        free(d->items[i].val);
        d->items[i].val = nv;
      }
      return;
    }
  }
  if(d->count == d->cap) {
    size_t ncap = d->cap != 0 ? d->cap * 2 : 32;
    kv_item_t *n = realloc(d->items, ncap * sizeof(*n));
    if(n == NULL) {
      return;
    }
    d->items = n;
    d->cap = ncap;
  }
  d->items[d->count].key = copy_string(k);
  d->items[d->count].val = copy_string(v);
  if(d->items[d->count].key != NULL && d->items[d->count].val != NULL) {
    ++d->count;
  } else {
    free(d->items[d->count].key);
    free(d->items[d->count].val);
  }
}

static const char *
old_cfg_get_kv(const old_cfg_data_t *d, const char *k) {
  for(size_t i = 0; i < d->count; ++i) {
    if(strcasecmp(d->items[i].key, k) == 0) {
      return d->items[i].val;
    }
  }
  return NULL;
}

static void
old_cfg_free(old_cfg_data_t *d) {
  for(size_t i = 0; i < d->count; ++i) {
    free(d->items[i].key);
    free(d->items[i].val);
  }
  free(d->items);
  for(size_t i = 0; i < d->upstream_count; ++i) {
    free(d->upstreams[i]);
  }
  free(d->timeout_ms);
  str_list_free(&d->overrides);
  str_list_free(&d->exceptions);
  for(int s = 1; s <= 4; ++s) {
    str_list_free(&d->comments[s]);
  }
  memset(d, 0, sizeof(*d));
}

static int
file_is_legacy_config(const char *path, int *is_legacy) {
  FILE *fp = fopen(path, "r");
  char *line = NULL;
  size_t cap = 0;
  long nread;
  size_t line_no = 0;

  *is_legacy = 0;
  if(fp == NULL) {
    return -1;
  }

  while((nread = read_line(fp, &line, &cap)) >= 0) {
    char *s = line;
    ++line_no;
    if(line_no == 1 && nread >= 3 && (uint8_t)s[0] == 0xEF &&
       (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) {
      s += 3;
    }
    s = trim(s);
    if(*s == '\0') {
      continue;
    }
    if(strcmp(s, "# NanoDNS configuration") == 0) {
      *is_legacy = 1;
    } else if(strncmp(s, "# NanoDNS+ configuration", 24) == 0) {
      *is_legacy = 0;
    }
    break;
  }

  free(line);
  fclose(fp);
  return 0;
}

static int
parse_old_config_for_merge(const char *path, old_cfg_data_t *out) {
  FILE *fp = fopen(path, "r");
  char *line = NULL;
  size_t cap = 0;
  int sec = 0;

  memset(out, 0, sizeof(*out));
  if(fp == NULL) {
    return -1;
  }

  while(read_line(fp, &line, &cap) >= 0) {
    char *s = trim(line);
    if(*s == '\0') {
      continue;
    }
    if(*s == '#' || *s == ';') {
      if(sec >= 1 && sec <= 4) {
        str_list_add_unique(&out->comments[sec], s);
      }
      continue;
    }
    if(*s == '[') {
      char *end = strchr(s, ']');
      if(end != NULL) {
        *end = '\0';
        s = trim(s + 1);
        if(!strcasecmp(s, "general") || !strcasecmp(s, "settings")) {
          sec = 1;
        } else if(!strcasecmp(s, "upstream") || !strcasecmp(s, "upstreams")) {
          sec = 2;
        } else if(!strcasecmp(s, "override") || !strcasecmp(s, "overrides")) {
          sec = 3;
        } else if(!strcasecmp(s, "exception") || !strcasecmp(s, "exceptions")) {
          sec = 4;
        } else {
          sec = 0;
        }
      }
      continue;
    }

    strip_inline_comment(s);
    s = trim(s);
    if(*s == '\0') {
      continue;
    }

    if(sec == 3) {
      char *eq = strchr(s, '=');
      if(eq != NULL) {
        *eq = '\0';
        char *m = trim(s);
        char *ip = trim(eq + 1);
        char norm[MAX_DOMAIN_LEN];
        if(*m != '\0' && *ip != '\0') {
          normalize_domain(m, norm, sizeof(norm));
          char entry[MAX_DOMAIN_LEN + 32];
          snprintf(entry, sizeof(entry), "%s=%s", norm, ip);
          str_list_add_unique(&out->overrides, entry);
        }
      }
    } else if(sec == 4) {
      char *eq = strchr(s, '=');
      if(eq != NULL) {
        *eq = '\0';
      }
      char *m = trim(s);
      char norm[MAX_DOMAIN_LEN];
      if(*m != '\0') {
        normalize_domain(m, norm, sizeof(norm));
        str_list_add_unique(&out->exceptions, norm);
      }
    } else {
      char *eq = strchr(s, '=');
      if(eq != NULL) {
        *eq = '\0';
        char *k = trim(s);
        char *v = trim(eq + 1);
        if(*k != '\0' && *v != '\0') {
          if(sec == 2 && (!strcasecmp(k, "server") || !strcasecmp(k, "dns"))) {
            if(!out->has_upstreams) {
              out->upstream_count = 0;
              out->has_upstreams = 1;
            }
            if(out->upstream_count < MAX_UPSTREAMS) {
              out->upstreams[out->upstream_count++] = copy_string(v);
            }
          } else if(sec == 2 && !strcasecmp(k, "timeout_ms")) {
            free(out->timeout_ms);
            out->timeout_ms = copy_string(v);
          } else {
            old_cfg_set_kv(out, k, v);
          }
        }
      }
    }
  }

  free(line);
  fclose(fp);
  return 0;
}

static int
str_list_contains(const str_list_t *list, const char *s) {
  for(size_t i = 0; i < list->count; ++i) {
    if(strcmp(list->lines[i], s) == 0) {
      return 1;
    }
  }
  return 0;
}

static void
emit_section_comments(FILE *out, const str_list_t *sec_comments,
                      str_list_t *emitted_comments, int *prev_blank) {
  for(size_t i = 0; i < sec_comments->count; ++i) {
    const char *c = sec_comments->lines[i];
    if(!str_list_contains(emitted_comments, c)) {
      fprintf(out, "%s\n", c);
      *prev_blank = 0;
      str_list_add_unique(emitted_comments, c);
    }
  }
}

static void
emit_mandatory_overrides(FILE *out, str_list_t *emitted_overrides,
                       int *prev_blank) {
  static const char *const base_overrides[] = {
      "*.playstation.com=0.0.0.0",
      "*.playstation.com.*=0.0.0.0",
      "playstation.com=0.0.0.0",
      "*.playstation.net=0.0.0.0",
      "*.playstation.net.*=0.0.0.0",
      "*.psndl.net=0.0.0.0",
      "playstation.net=0.0.0.0",
      "psndl.net=0.0.0.0",
  };

  for(size_t i = 0; i < sizeof(base_overrides) / sizeof(base_overrides[0]);
      ++i) {
    if(!str_list_contains(emitted_overrides, base_overrides[i])) {
      fprintf(out, "%s\n", base_overrides[i]);
      *prev_blank = 0;
      str_list_add_unique(emitted_overrides, base_overrides[i]);
    }
  }
}

static void
emit_mandatory_exceptions(FILE *out, str_list_t *emitted_exceptions,
                        int *prev_blank) {
  static const char *const base_exceptions[] = {
      "feature.api.playstation.com",
      "*.stun.playstation.net",
      "stun.*.playstation.net",
      "ena.net.playstation.net",
      "post.net.playstation.net",
      "gst.prod.dl.playstation.net",
  };

  for(size_t i = 0; i < sizeof(base_exceptions) / sizeof(base_exceptions[0]);
      ++i) {
    if(!str_list_contains(emitted_exceptions, base_exceptions[i])) {
      fprintf(out, "%s\n", base_exceptions[i]);
      *prev_blank = 0;
      str_list_add_unique(emitted_exceptions, base_exceptions[i]);
    }
  }
}

static int
write_merged_config(const char *dst_path, const old_cfg_data_t *old) {
  FILE *in = fopen(dst_path, "r");
  char tmp_path[MAX_LOG_PATH + 16];
  FILE *out;
  char *line = NULL;
  size_t cap = 0;
  int sec = 0; /* 1=general, 2=upstream, 3=overrides, 4=exceptions */
  int wrote_upstreams = 0;
  int wrote_overrides = 0;
  int wrote_exceptions = 0;
  int prev_blank = 0;
  int saw_any_section = 0;
  str_list_t emitted_overrides;
  str_list_t emitted_exceptions;
  str_list_t emitted_comments;

  memset(&emitted_overrides, 0, sizeof(emitted_overrides));
  memset(&emitted_exceptions, 0, sizeof(emitted_exceptions));
  memset(&emitted_comments, 0, sizeof(emitted_comments));

  if(in == NULL) {
    return -1;
  }

  snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", dst_path);
  out = fopen(tmp_path, "w");
  if(out == NULL) {
    fclose(in);
    return -1;
  }

#define EMIT_LINE(fmt, ...)                                                    \
  do {                                                                         \
    fprintf(out, (fmt), ##__VA_ARGS__);                                        \
    prev_blank = 0;                                                            \
  } while(0)

#define EMIT_BLANK()                                                           \
  do {                                                                         \
    if(!prev_blank) {                                                          \
      fputc('\n', out);                                                        \
      prev_blank = 1;                                                          \
    }                                                                          \
  } while(0)

  while(read_line(in, &line, &cap) >= 0) {
    char work[2048];
    snprintf(work, sizeof(work), "%s", line);
    rtrim(work);
    char *t = ltrim(work);

    if(*t == '#' || *t == ';') {
      str_list_add_unique(&emitted_comments, t);
      EMIT_LINE("%s\n", t);
      continue;
    }

    if(*t == '[') {
      if(sec == 1) {
        emit_section_comments(out, &old->comments[1], &emitted_comments,
                              &prev_blank);
      } else if(sec == 2) {
        if(old->has_upstreams && !wrote_upstreams) {
          for(size_t i = 0; i < old->upstream_count; ++i) {
            if(old->upstreams[i] != NULL) {
              EMIT_LINE("server=%s\n", old->upstreams[i]);
            }
          }
          if(old->timeout_ms != NULL) {
            EMIT_LINE("timeout_ms=%s\n", old->timeout_ms);
          }
          wrote_upstreams = 1;
        }
        emit_section_comments(out, &old->comments[2], &emitted_comments,
                              &prev_blank);
      } else if(sec == 3) {
        if(!wrote_overrides) {
          for(size_t i = 0; i < old->overrides.count; ++i) {
            if(!str_list_contains(&emitted_overrides,
                                  old->overrides.lines[i])) {
              EMIT_LINE("%s\n", old->overrides.lines[i]);
              str_list_add_unique(&emitted_overrides, old->overrides.lines[i]);
            }
          }
          wrote_overrides = 1;
        }
        emit_section_comments(out, &old->comments[3], &emitted_comments,
                              &prev_blank);
      } else if(sec == 4) {
        if(!wrote_exceptions) {
          for(size_t i = 0; i < old->exceptions.count; ++i) {
            if(!str_list_contains(&emitted_exceptions,
                                  old->exceptions.lines[i])) {
              EMIT_LINE("%s\n", old->exceptions.lines[i]);
              str_list_add_unique(&emitted_exceptions,
                                  old->exceptions.lines[i]);
            }
          }
          wrote_exceptions = 1;
        }
        emit_section_comments(out, &old->comments[4], &emitted_comments,
                              &prev_blank);
      }

      if(saw_any_section) {
        EMIT_BLANK();
      }
      saw_any_section = 1;

      char sname[128];
      snprintf(sname, sizeof(sname), "%s", t + 1);
      char *end = strchr(sname, ']');
      if(end != NULL) {
        *end = '\0';
      }
      char *ns = trim(sname);
      if(!strcasecmp(ns, "general")) {
        sec = 1;
      } else if(!strcasecmp(ns, "upstream")) {
        sec = 2;
      } else if(!strcasecmp(ns, "overrides")) {
        sec = 3;
      } else if(!strcasecmp(ns, "exceptions")) {
        sec = 4;
      } else {
        sec = 0;
      }
      EMIT_LINE("%s\n", t);

      if(sec == 3) {
        emit_mandatory_overrides(out, &emitted_overrides, &prev_blank);
      } else if(sec == 4) {
        emit_mandatory_exceptions(out, &emitted_exceptions, &prev_blank);
      }
      continue;
    }

    if(*t == '\0') {
      if(sec == 0) {
        EMIT_BLANK();
      }
      continue;
    }

    if(sec == 1) {
      char *eq = strchr(work, '=');
      if(eq != NULL) {
        *eq = '\0';
        char *k = trim(ltrim(work));
        const char *ov = old_cfg_get_kv(old, k);
        if(ov != NULL) {
          EMIT_LINE("%s=%s\n", k, ov);
          continue;
        }
      }
    } else if(sec == 2 && old->has_upstreams) {
      if(strncasecmp(t, "server=", 7) == 0 ||
         strncasecmp(t, "timeout_ms=", 11) == 0) {
        continue;
      }
    } else if(sec == 3) {
      char norm[MAX_DOMAIN_LEN];
      char *eq = strchr(t, '=');
      if(eq != NULL) {
        *eq = '\0';
        normalize_domain(trim(t), norm, sizeof(norm));
        *eq = '=';
        char entry[MAX_DOMAIN_LEN + 32];
        snprintf(entry, sizeof(entry), "%s=%s", norm, trim(eq + 1));
        if(str_list_contains(&emitted_overrides, entry)) {
          continue;
        }
        str_list_add_unique(&emitted_overrides, entry);
      }
    } else if(sec == 4) {
      char norm[MAX_DOMAIN_LEN];
      normalize_domain(t, norm, sizeof(norm));
      if(str_list_contains(&emitted_exceptions, norm)) {
        continue;
      }
      str_list_add_unique(&emitted_exceptions, norm);
    }

    EMIT_LINE("%s\n", work);
  }

  if(sec == 1) {
    emit_section_comments(out, &old->comments[1], &emitted_comments,
                          &prev_blank);
  } else if(sec == 2) {
    if(old->has_upstreams && !wrote_upstreams) {
      for(size_t i = 0; i < old->upstream_count; ++i) {
        if(old->upstreams[i] != NULL) {
          EMIT_LINE("server=%s\n", old->upstreams[i]);
        }
      }
      if(old->timeout_ms != NULL) {
        EMIT_LINE("timeout_ms=%s\n", old->timeout_ms);
      }
    }
    emit_section_comments(out, &old->comments[2], &emitted_comments,
                          &prev_blank);
  } else if(sec == 3) {
    if(!wrote_overrides) {
      for(size_t i = 0; i < old->overrides.count; ++i) {
        if(!str_list_contains(&emitted_overrides, old->overrides.lines[i])) {
          EMIT_LINE("%s\n", old->overrides.lines[i]);
          str_list_add_unique(&emitted_overrides, old->overrides.lines[i]);
        }
      }
    }
    emit_section_comments(out, &old->comments[3], &emitted_comments,
                          &prev_blank);
  } else if(sec == 4) {
    if(!wrote_exceptions) {
      for(size_t i = 0; i < old->exceptions.count; ++i) {
        if(!str_list_contains(&emitted_exceptions, old->exceptions.lines[i])) {
          EMIT_LINE("%s\n", old->exceptions.lines[i]);
          str_list_add_unique(&emitted_exceptions, old->exceptions.lines[i]);
        }
      }
    }
    emit_section_comments(out, &old->comments[4], &emitted_comments,
                          &prev_blank);
  }

#undef EMIT_LINE
#undef EMIT_BLANK

  str_list_free(&emitted_comments);
  str_list_free(&emitted_exceptions);
  str_list_free(&emitted_overrides);
  free(line);
  fclose(in);

  if(fflush(out) != 0 || fclose(out) != 0) {
    (void)remove(tmp_path);
    return -1;
  }

  if(rename(tmp_path, dst_path) != 0) {
    (void)remove(tmp_path);
    return -1;
  }

  return 0;
}

int
ensure_updated_config_exists(const char *path) {
  struct stat st;
  int is_legacy = 0;
  char old_path[MAX_LOG_PATH + 16];
  old_cfg_data_t old;

  if(stat(path, &st) != 0) {
    return ensure_default_config_exists(path);
  }

  if(file_is_legacy_config(path, &is_legacy) != 0 || !is_legacy) {
    return 0;
  }

  snprintf(old_path, sizeof(old_path), "%s.old", path);
  (void)remove(old_path);
  if(rename(path, old_path) != 0) {
    return -1;
  }

  if(parse_old_config_for_merge(old_path, &old) != 0) {
    (void)rename(old_path, path);
    return -1;
  }

  if(ensure_default_config_exists(path) < 0) {
    old_cfg_free(&old);
    (void)rename(old_path, path);
    return -1;
  }

  if(write_merged_config(path, &old) != 0) {
    old_cfg_free(&old);
    return -1;
  }

  old_cfg_free(&old);
  return 2;
}

long
read_line(FILE *fp, char **buf, size_t *cap) {
  size_t len = 0;

  if(*buf == NULL || *cap < 2) {
    *cap = 256;
    *buf = malloc(*cap);
    if(*buf == NULL) {
      *cap = 0;
      return -1;
    }
  }

  (*buf)[0] = '\0';
  while(fgets(*buf + len, (int)(*cap - len), fp) != NULL) {
    len += strlen(*buf + len);
    if(len > 0 && (*buf)[len - 1] == '\n') {
      return (long)len;
    }
    if(feof(fp)) {
      return (long)len;
    }

    if(*cap >= (1u << 20)) {
      int c;
      while((c = fgetc(fp)) != EOF && c != '\n') {
      }
      return (long)len;
    }

    char *n = realloc(*buf, *cap * 2);
    if(n == NULL) {
      return len > 0 ? (long)len : -1;
    }
    *buf = n;
    *cap *= 2;
  }

  return len > 0 ? (long)len : -1;
}

int64_t
config_stamp(const char *path) {
  struct stat st;

  if(stat(path, &st) != 0) {
    return -1;
  }

  return (int64_t)st.st_mtime * 1000003LL + (int64_t)st.st_size;
}

/* ------------------------------------------------------------------ */
/* Glob matching & Hash Table                                         */
/* ------------------------------------------------------------------ */

static int
glob_elem_match(const char *p, char c, const char **next) {
  if(*p == '\0') {
    return 0;
  }

  if(*p == '?') {
    *next = p + 1;
    return 1;
  }

  if(*p == '[') {
    bool negate = false;
    bool matched = false;
    const char *q = p + 1;

    if(*q == '!' || *q == '^') {
      negate = true;
      ++q;
    }

    if(*q == ']') {
      matched = c == ']';
      ++q;
    }

    while(*q != '\0' && *q != ']') {
      unsigned char start;
      unsigned char end;

      if(*q == '\\' && q[1] != '\0') {
        start = (unsigned char)q[1];
        q += 2;
      } else {
        start = (unsigned char)*q++;
      }

      end = start;
      if(*q == '-' && q[1] != '\0' && q[1] != ']') {
        ++q;
        if(*q == '\\' && q[1] != '\0') {
          end = (unsigned char)q[1];
          q += 2;
        } else {
          end = (unsigned char)*q++;
        }
      }

      if((unsigned char)c >= start && (unsigned char)c <= end) {
        matched = true;
      }
    }

    if(*q != ']') {
      *next = p + 1;
      return c == '[';
    }

    *next = q + 1;
    return negate ? !matched : matched;
  }

  if(*p == '\\' && p[1] != '\0') {
    *next = p + 2;
    return c == p[1];
  }

  *next = p + 1;
  return c == *p;
}

static int
domain_mask_match(const char *mask, const char *domain) {
  const char *star_mask = NULL;
  const char *star_domain = NULL;

  while(*domain != '\0') {
    const char *next;

    if(*mask == '*') {
      while(*mask == '*') {
        ++mask;
      }
      if(*mask == '\0') {
        return 1;
      }
      star_mask = mask;
      star_domain = domain;
      continue;
    }

    if(glob_elem_match(mask, *domain, &next)) {
      mask = next;
      ++domain;
      continue;
    }

    if(star_mask == NULL) {
      return 0;
    }

    mask = star_mask;
    domain = ++star_domain;
  }

  while(*mask == '*') {
    ++mask;
  }

  return *mask == '\0';
}

static void
htab_place(hslot_t *slots, size_t cap, const char *key, uint32_t rule) {
  size_t mask = cap - 1;
  size_t i = (size_t)hash_str(key) & mask;

  while(slots[i].key != NULL) {
    i = (i + 1) & mask;
  }

  slots[i].key = key;
  slots[i].rule = rule;
}

static int
htab_grow(htab_t *ht, size_t min_cap) {
  size_t cap = ht->cap != 0 ? ht->cap : 16;
  hslot_t *slots;

  while(cap < min_cap) {
    cap <<= 1;
  }

  slots = calloc(cap, sizeof(*slots));
  if(slots == NULL) {
    return -1;
  }

  for(size_t i = 0; i < ht->cap; ++i) {
    if(ht->slots[i].key != NULL) {
      htab_place(slots, cap, ht->slots[i].key, ht->slots[i].rule);
    }
  }

  free(ht->slots);
  ht->slots = slots;
  ht->cap = cap;
  return 0;
}

static int
htab_insert(htab_t *ht, const char *key, uint32_t rule) {
  size_t mask;
  size_t i;

  if((ht->used + 1) * 2 > ht->cap &&
     htab_grow(ht, (ht->used + 1) * 4) != 0) {
    return -1;
  }

  mask = ht->cap - 1;
  i = (size_t)hash_str(key) & mask;
  while(ht->slots[i].key != NULL) {
    if(strcmp(ht->slots[i].key, key) == 0) {
      return 0;
    }
    i = (i + 1) & mask;
  }

  ht->slots[i].key = key;
  ht->slots[i].rule = rule;
  ++ht->used;
  return 0;
}

static uint32_t
htab_find(const htab_t *ht, const char *key) {
  size_t mask;
  size_t i;

  if(ht->cap == 0) {
    return UINT32_MAX;
  }

  mask = ht->cap - 1;
  i = (size_t)hash_str(key) & mask;
  while(ht->slots[i].key != NULL) {
    if(strcmp(ht->slots[i].key, key) == 0) {
      return ht->slots[i].rule;
    }
    i = (i + 1) & mask;
  }

  return UINT32_MAX;
}

/* ------------------------------------------------------------------ */
/* Ruleset                                                            */
/* ------------------------------------------------------------------ */

void
ruleset_clear(ruleset_t *rs) {
  for(size_t i = 0; i < rs->count; ++i) {
    free(rs->items[i].mask);
  }
  for(size_t i = 0; i < rs->glob_count; ++i) {
    free(rs->globs[i].need);
  }
  free(rs->items);
  free(rs->exact.slots);
  free(rs->suffix.slots);
  free(rs->globs);
  memset(rs, 0, sizeof(*rs));
}

static int
ruleset_add(ruleset_t *rs, const char *mask, struct in_addr addr) {
  char *copy;

  if(rs->count >= MAX_RULES_HARD) {
    return -1;
  }

  if(rs->count == rs->cap) {
    size_t ncap = rs->cap != 0 ? rs->cap * 2 : 64;
    rule_t *n = realloc(rs->items, ncap * sizeof(*n));

    if(n == NULL) {
      return -3;
    }
    rs->items = n;
    rs->cap = ncap;
  }

  copy = copy_string(mask);
  if(copy == NULL) {
    return -3;
  }

  rs->items[rs->count].mask = copy;
  rs->items[rs->count].addr = addr;
  ++rs->count;
  return 0;
}

static bool
mask_has_meta(const char *s) {
  return strpbrk(s, "*?[\\") != NULL;
}

static int
ruleset_add_glob(ruleset_t *rs, uint32_t rule) {
  const char *mask = rs->items[rule].mask;
  glob_entry_t *g;
  size_t run = 0;
  size_t run_start = 0;
  size_t best_start = 0;
  size_t best_len = 0;
  size_t min_len = 0;
  bool simple = strpbrk(mask, "[\\") == NULL;

  if(rs->glob_count == rs->glob_cap) {
    size_t ncap = rs->glob_cap != 0 ? rs->glob_cap * 2 : 16;
    glob_entry_t *n = realloc(rs->globs, ncap * sizeof(*n));

    if(n == NULL) {
      return -1;
    }
    rs->globs = n;
    rs->glob_cap = ncap;
  }

  g = &rs->globs[rs->glob_count];
  memset(g, 0, sizeof(*g));
  g->rule = rule;

  if(simple) {
    for(size_t i = 0; mask[i] != '\0'; ++i) {
      if(mask[i] == '*') {
        run = 0;
        run_start = i + 1;
        continue;
      }

      ++min_len;
      if(mask[i] == '?') {
        run = 0;
        run_start = i + 1;
        continue;
      }

      if(++run > best_len) {
        best_len = run;
        best_start = run_start;
      }
    }

    g->min_len = min_len;
    if(best_len > 0) {
      g->need = malloc(best_len + 1);
      if(g->need != NULL) {
        memcpy(g->need, mask + best_start, best_len);
        g->need[best_len] = '\0';
      }
    }
  }

  ++rs->glob_count;
  return 0;
}

static int
ruleset_build(ruleset_t *rs) {
  for(size_t i = 0; i < rs->count; ++i) {
    const char *m = rs->items[i].mask;

    if(!mask_has_meta(m)) {
      if(htab_insert(&rs->exact, m, (uint32_t)i) != 0) {
        return -1;
      }
    } else if(m[0] == '*' && m[1] == '.' && !mask_has_meta(m + 1)) {
      if(htab_insert(&rs->suffix, m + 1, (uint32_t)i) != 0) {
        return -1;
      }
    } else if(ruleset_add_glob(rs, (uint32_t)i) != 0) {
      return -1;
    }
  }

  return 0;
}

long
ruleset_match(const ruleset_t *rs, const char *domain, bool first_only) {
  uint32_t best = UINT32_MAX;
  uint32_t r;
  size_t dlen = strlen(domain);

  r = htab_find(&rs->exact, domain);
  if(r != UINT32_MAX) {
    if(first_only) {
      return (long)r;
    }
    best = r;
  }

  if(rs->suffix.used != 0) {
    for(const char *p = domain; *p != '\0'; ++p) {
      if(*p != '.') {
        continue;
      }

      r = htab_find(&rs->suffix, p);
      if(r < best) {
        if(first_only) {
          return (long)r;
        }
        best = r;
      }
    }
  }

  for(size_t i = 0; i < rs->glob_count; ++i) {
    const glob_entry_t *g = &rs->globs[i];

    if(g->rule >= best) {
      break;
    }
    if(dlen < g->min_len) {
      continue;
    }
    if(g->need != NULL && strstr(domain, g->need) == NULL) {
      continue;
    }
    if(domain_mask_match(rs->items[g->rule].mask, domain)) {
      if(first_only) {
        return (long)g->rule;
      }
      best = g->rule;
      break;
    }
  }

  return best == UINT32_MAX ? -1 : (long)best;
}

/* ------------------------------------------------------------------ */
/* Configuration                                                      */
/* ------------------------------------------------------------------ */

static void
config_add_warning(app_config_t *cfg, const char *fmt, ...) {
  va_list ap;

  if(cfg->warning_count >= MAX_CONFIG_WARNINGS) {
    ++cfg->warnings_dropped;
    return;
  }

  va_start(ap, fmt);
  vsnprintf(cfg->warnings[cfg->warning_count].text, MAX_CONFIG_WARNING_LEN, fmt,
            ap);
  va_end(ap);
  ++cfg->warning_count;
}

static int
config_set_bind_address(app_config_t *cfg, const char *ip) {
  if(inet_pton(AF_INET, ip, &cfg->bind_addr) != 1) {
    return -1;
  }

  snprintf(cfg->bind_text, sizeof(cfg->bind_text), "%s", ip);
  return 0;
}

static int
config_set_bind6_address(app_config_t *cfg, const char *ip) {
  if(inet_pton(AF_INET6, ip, &cfg->bind6_addr) != 1) {
    return -1;
  }

  cfg->bind6_enabled = true;
  snprintf(cfg->bind6_text, sizeof(cfg->bind6_text), "%s", ip);
  return 0;
}

static void
config_disable_bind6_address(app_config_t *cfg) {
  cfg->bind6_enabled = false;
  memset(&cfg->bind6_addr, 0, sizeof(cfg->bind6_addr));
  snprintf(cfg->bind6_text, sizeof(cfg->bind6_text), "off");
}

static bool
config_value_is_disabled(const char *value) {
  return !strcasecmp(value, "off") || !strcasecmp(value, "disabled") ||
         !strcasecmp(value, "none") || !strcasecmp(value, "no") ||
         !strcasecmp(value, "false") || !strcmp(value, "0");
}

void
config_set_defaults(app_config_t *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  cfg->timeout_ms = DEFAULT_TIMEOUT_MS;
  cfg->debug_enabled = 0;
  cfg->quiet_enabled = 0;
  cfg->log_queries = 1;
  cfg->log_max_kb = DEFAULT_LOG_MAX_KB;
  cfg->cache_entries = DEFAULT_CACHE_ENTRIES;
  cfg->cache_max_ttl = DEFAULT_CACHE_MAX_TTL;
  cfg->reload_interval_s = DEFAULT_RELOAD_S;
  cfg->web_enabled = 1;
  cfg->web_port = WEB_PORT;
  (void)config_set_bind_address(cfg, "127.0.0.1");
  (void)config_set_bind6_address(cfg, "::1");
  snprintf(cfg->log_path, sizeof(cfg->log_path), "%s", DEFAULT_LOG_PATH);
}

void
config_free(app_config_t *cfg) {
  ruleset_clear(&cfg->rules);
  ruleset_clear(&cfg->exceptions);
}

static int
config_add_upstream(app_config_t *cfg, const char *ip) {
  upstream_t *upstream;

  if(cfg->upstream_count >= MAX_UPSTREAMS) {
    return -1;
  }

  upstream = &cfg->upstreams[cfg->upstream_count];
  if(inet_pton(AF_INET, ip, &upstream->addr) != 1) {
    return -1;
  }

  snprintf(upstream->text, sizeof(upstream->text), "%s", ip);
  ++cfg->upstream_count;
  return 0;
}

static int
config_add_rule(app_config_t *cfg, const char *mask, const char *ip) {
  struct in_addr addr;
  char norm[MAX_DOMAIN_LEN];

  if(strlen(mask) >= MAX_DOMAIN_LEN) {
    return -4;
  }
  if(inet_pton(AF_INET, ip, &addr) != 1) {
    return -2;
  }

  normalize_domain(mask, norm, sizeof(norm));
  return ruleset_add(&cfg->rules, norm, addr) == 0 ? 0 : -1;
}

static int
config_add_exception(app_config_t *cfg, const char *mask) {
  struct in_addr none;
  char norm[MAX_DOMAIN_LEN];

  if(strlen(mask) >= MAX_DOMAIN_LEN) {
    return -4;
  }

  memset(&none, 0, sizeof(none));
  normalize_domain(mask, norm, sizeof(norm));
  return ruleset_add(&cfg->exceptions, norm, none) == 0 ? 0 : -1;
}

void
config_apply_builtin_exceptions(app_config_t *cfg) {
  static const char *const masks[] = {
      "feature.api.playstation.com", "*.stun.playstation.net",
      "stun.*.playstation.net",      "ena.net.playstation.net",
      "post.net.playstation.net",    "gst.prod.dl.playstation.net",
  };

  ruleset_clear(&cfg->exceptions);
  for(size_t i = 0; i < sizeof(masks) / sizeof(masks[0]); ++i) {
    (void)config_add_exception(cfg, masks[i]);
  }
}

void
config_apply_builtin_upstreams(app_config_t *cfg) {
  cfg->upstream_count = 0;
  (void)config_add_upstream(cfg, "1.1.1.1");
  (void)config_add_upstream(cfg, "8.8.8.8");
  (void)config_add_upstream(cfg, "77.88.8.8");
}

int
config_apply_builtin_overrides(app_config_t *cfg) {
  static const char *const masks[] = {
      "*.playstation.com",   "*.playstation.com.*", "playstation.com",
      "*.playstation.net",   "*.playstation.net.*", "*.psndl.net",
      "playstation.net",     "psndl.net",
  };

  ruleset_clear(&cfg->rules);
  for(size_t i = 0; i < sizeof(masks) / sizeof(masks[0]); ++i) {
    if(config_add_rule(cfg, masks[i], "0.0.0.0") != 0) {
      return -1;
    }
  }

  return 0;
}

int
config_finalize(app_config_t *cfg) {
  if(ruleset_build(&cfg->rules) != 0 ||
     ruleset_build(&cfg->exceptions) != 0) {
    return -1;
  }

  return 0;
}

typedef enum {
  SECTION_NONE = 0,
  SECTION_GENERAL,
  SECTION_UPSTREAM,
  SECTION_OVERRIDES,
  SECTION_EXCEPTIONS,
} config_section_t;

typedef struct {
  bool replace_upstreams;
} load_state_t;

static void
config_parse_int_opt(app_config_t *cfg, const char *path, size_t line_no,
                     const char *key, const char *value, int *dst, int min,
                     int max) {
  int parsed;

  if(parse_int_strict(value, &parsed) == 0 && parsed >= min && parsed <= max) {
    *dst = parsed;
  } else {
    config_add_warning(cfg,
                       "[NanoDNS+] warning: %s:%zu invalid %s value '%s' (allowed %d..%d), keeping %d\n",
                       path, line_no, key, value, min, max, *dst);
  }
}

static int
config_parse_file(app_config_t *cfg, const char *path, int depth,
                  config_section_t section, load_state_t *st) {
  FILE *fp;
  char *line = NULL;
  size_t line_cap = 0;
  long nread;
  size_t line_no = 0;

  fp = fopen(path, "r");
  if(fp == NULL) {
    return -1;
  }

  while((nread = read_line(fp, &line, &line_cap)) >= 0) {
    char *s = line;
    char *eq;
    char *key;
    char *value;
    struct in_addr addr;

    ++line_no;

    if(line_no == 1 && nread >= 3 && (uint8_t)s[0] == 0xEF &&
       (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) {
      s += 3;
    }

    s = trim(s);

    if(*s == '\0' || *s == '#' || *s == ';') {
      continue;
    }

    if(*s == '[') {
      char *end = strchr(s, ']');
      if(end == NULL) {
        continue;
      }

      *end = '\0';
      s = trim(s + 1);

      if(!strcasecmp(s, "general") || !strcasecmp(s, "settings")) {
        section = SECTION_GENERAL;
      } else if(!strcasecmp(s, "upstream") || !strcasecmp(s, "upstreams")) {
        section = SECTION_UPSTREAM;
      } else if(!strcasecmp(s, "override") || !strcasecmp(s, "overrides")) {
        section = SECTION_OVERRIDES;
      } else if(!strcasecmp(s, "exception") || !strcasecmp(s, "exceptions")) {
        section = SECTION_EXCEPTIONS;
      } else {
        section = SECTION_NONE;
      }

      continue;
    }

    strip_inline_comment(s);
    if(*s == '\0') {
      continue;
    }

    eq = strchr(s, '=');

    if(eq != NULL) {
      char saved = *eq;

      *eq = '\0';
      key = trim(s);
      if(!strcasecmp(key, "include")) {
        value = trim(eq + 1);
        if(*value != '\0') {
          if(depth >= MAX_INCLUDE_DEPTH) {
            config_add_warning(cfg,
                               "[NanoDNS+] warning: %s:%zu include depth limit reached, ignoring '%s'\n",
                               path, line_no, value);
          } else if(config_parse_file(cfg, value, depth + 1, section, st) !=
                    0) {
            config_add_warning(cfg,
                               "[NanoDNS+] warning: %s:%zu cannot read include '%s': %s\n",
                               path, line_no, value, strerror(errno));
          }
        }
        continue;
      }
      *eq = saved;
    }

    if(section == SECTION_EXCEPTIONS) {
      if(eq != NULL) {
        *eq = '\0';
      }

      key = trim(s);
      if(*key != '\0') {
        int rc = config_add_exception(cfg, key);
        if(rc == -4) {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu exception mask too long, ignoring\n",
                             path, line_no);
        } else if(rc != 0) {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu cannot add exception '%s' (limit or memory)\n",
                             path, line_no, key);
        }
      }
      continue;
    }

    if(eq == NULL) {
      continue;
    }

    *eq = '\0';
    key = trim(s);
    value = trim(eq + 1);

    if(*key == '\0' || *value == '\0') {
      continue;
    }

    if(section == SECTION_GENERAL ||
       (section == SECTION_NONE &&
        (!strcasecmp(key, "log") || !strcasecmp(key, "debug") ||
         !strcasecmp(key, "quiet") || !strcasecmp(key, "bind") ||
         !strcasecmp(key, "bind6")))) {
      if(!strcasecmp(key, "log")) {
        snprintf(cfg->log_path, sizeof(cfg->log_path), "%s", value);
      } else if(!strcasecmp(key, "debug")) {
        int parsed_debug;
        if(parse_int_strict(value, &parsed_debug) == 0) {
          cfg->debug_enabled = parsed_debug != 0 ? 1 : 0;
        } else {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu invalid debug value '%s', keeping %s\n",
                             path, line_no, value,
                             cfg->debug_enabled ? "enabled" : "disabled");
        }
      } else if(!strcasecmp(key, "quiet")) {
        int parsed_quiet;
        if(parse_int_strict(value, &parsed_quiet) == 0) {
          cfg->quiet_enabled = parsed_quiet != 0 ? 1 : 0;
        } else {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu invalid quiet value '%s', keeping %s\n",
                             path, line_no, value,
                             cfg->quiet_enabled ? "enabled" : "disabled");
        }
      } else if(!strcasecmp(key, "bind")) {
        if(config_set_bind_address(cfg, value) != 0) {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu invalid bind address '%s', keeping %s\n",
                             path, line_no, value, cfg->bind_text);
        }
      } else if(!strcasecmp(key, "bind6")) {
        if(config_value_is_disabled(value)) {
          config_disable_bind6_address(cfg);
        } else if(config_set_bind6_address(cfg, value) != 0) {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu invalid bind6 address '%s', keeping %s\n",
                             path, line_no, value, cfg->bind6_text);
        }
      } else if(!strcasecmp(key, "log_queries")) {
        config_parse_int_opt(cfg, path, line_no, key, value, &cfg->log_queries,
                             0, 1);
      } else if(!strcasecmp(key, "log_max_kb")) {
        config_parse_int_opt(cfg, path, line_no, key, value, &cfg->log_max_kb,
                             0, 1048576);
      } else if(!strcasecmp(key, "cache")) {
        config_parse_int_opt(cfg, path, line_no, key, value,
                             &cfg->cache_entries, 0, MAX_CACHE_ENTRIES);
      } else if(!strcasecmp(key, "cache_ttl_max")) {
        config_parse_int_opt(cfg, path, line_no, key, value,
                             &cfg->cache_max_ttl, 1, 86400);
      } else if(!strcasecmp(key, "reload")) {
        config_parse_int_opt(cfg, path, line_no, key, value,
                             &cfg->reload_interval_s, 0, 86400);
      } else if(!strcasecmp(key, "web")) {
        config_parse_int_opt(cfg, path, line_no, key, value, &cfg->web_enabled,
                             0, 1);
      } else if(!strcasecmp(key, "web_port")) {
        config_parse_int_opt(cfg, path, line_no, key, value, &cfg->web_port, 1,
                             65535);
      } else if(!strcasecmp(key, "web_token")) {
        if(strlen(value) >= WEB_TOKEN_MAX) {
          config_add_warning(cfg,
                             "[nanodns] warning: %s:%zu web_token too long (max %d), ignoring\n",
                             path, line_no, WEB_TOKEN_MAX - 1);
        } else {
          snprintf(cfg->web_token, sizeof(cfg->web_token), "%s", value);
        }
      }
    } else if(section == SECTION_UPSTREAM) {
      if(!strcasecmp(key, "server") || !strcasecmp(key, "dns")) {
        if(!st->replace_upstreams) {
          cfg->upstream_count = 0;
          st->replace_upstreams = true;
        }

        if(inet_pton(AF_INET, value, &addr) != 1) {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu invalid upstream server '%s', ignoring\n",
                             path, line_no, value);
        } else if(config_add_upstream(cfg, value) != 0) {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu too many upstream servers, ignoring '%s'\n",
                             path, line_no, value);
        }
      } else if(!strcasecmp(key, "timeout_ms")) {
        int parsed_timeout;
        if(parse_int_strict(value, &parsed_timeout) == 0 &&
           parsed_timeout > 0) {
          cfg->timeout_ms = parsed_timeout;
        } else {
          config_add_warning(cfg,
                             "[NanoDNS+] warning: %s:%zu invalid timeout_ms '%s', using %d\n",
                             path, line_no, value, DEFAULT_TIMEOUT_MS);
          cfg->timeout_ms = DEFAULT_TIMEOUT_MS;
        }
      }
    } else if(section == SECTION_OVERRIDES) {
      int rc = config_add_rule(cfg, key, value);
      if(rc == -2) {
        config_add_warning(cfg,
                           "[NanoDNS+] warning: %s:%zu invalid override IPv4 '%s' for mask '%s', ignoring\n",
                           path, line_no, value, key);
      } else if(rc == -4) {
        config_add_warning(cfg,
                           "[NanoDNS+] warning: %s:%zu override mask too long, ignoring\n",
                           path, line_no);
      } else if(rc != 0) {
        config_add_warning(cfg,
                           "[NanoDNS+] warning: %s:%zu cannot add override '%s=%s' (limit or memory)\n",
                           path, line_no, key, value);
      }
    }
  }

  free(line);
  fclose(fp);
  return 0;
}

int
load_config(const char *path, app_config_t *cfg) {
  load_state_t st;

  memset(&st, 0, sizeof(st));
  config_set_defaults(cfg);
  config_apply_builtin_upstreams(cfg);

  if(config_parse_file(cfg, path, 0, SECTION_NONE, &st) != 0) {
    config_free(cfg);
    return -1;
  }

  if(cfg->upstream_count == 0) {
    config_apply_builtin_upstreams(cfg);
  }

  if(config_finalize(cfg) != 0) {
    config_free(cfg);
    return -1;
  }

  return 0;
}