/* SDK Copyright (C) 2023 John Törnblom
 * Payload Copyright (C) 2026 : 
 *            Original work by Drakmor
 *      Optimized and WebUI by Sondio
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program comes with ABSOLUTELY NO WARRANTY.
 * See <https://www.gnu.org/licenses/gpl-3.0.html> for details. */
#include "network.h"
#include "debug.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RECV_BURST 32
#if !defined(MSG_DONTWAIT)
#define MSG_DONTWAIT 0
#define NANODNS_NO_BURST 1
#endif

int sceNetInit(void);
int sceNetPoolCreate(const char *name, int size, int flags);
int sceNetPoolDestroy(int memid);
int sceNetTerm(void);

typedef struct {
  uint16_t id;
  uint16_t flags;
  uint16_t qdcount;
  uint16_t ancount;
  uint16_t nscount;
  uint16_t arcount;
  size_t qname_offset;
  size_t question_end;
  char qname[MAX_DOMAIN_LEN];
  uint16_t qtype;
  uint16_t qclass;
} dns_question_t;

typedef struct {
  bool has_edns;
  bool do_bit;
  uint16_t udp_size;
} req_info_t;

typedef struct {
  char *qname;
  uint8_t *data;
  uint64_t hash;
  int64_t stored_ms;
  int64_t expires_ms;
  uint16_t len;
  uint16_t qlen;
  uint16_t qtype;
  uint8_t edns;
} cache_entry_t;

#ifndef PLATFORM_LINUX
static int g_libnet_mem_id = -1;
#endif
static cache_entry_t *g_cache = NULL;
static atomic_size_t g_cache_slots = 0;
static atomic_uint_fast64_t g_cache_hits = 0;
static atomic_uint_fast64_t g_cache_misses = 0;
static atomic_uint_fast64_t g_cache_stores = 0;
static atomic_uint_fast64_t g_stat_local = 0;
static atomic_uint_fast64_t g_stat_forwarded = 0;
static atomic_uint_fast64_t g_stat_skipped = 0;
static atomic_uint_fast64_t g_stat_rejected = 0;

int
net_init(void) {
#if defined(PLATFORM_LINUX)
  return 0;
#else
  if(sceNetInit() != 0) {
    errno = EIO;
    log_errno("sceNetInit");
    return -1;
  }

  g_libnet_mem_id = sceNetPoolCreate("nanodns", 64 * 1024, 0);
  if(g_libnet_mem_id < 0) {
    errno = EIO;
    log_errno("sceNetPoolCreate");
    if(sceNetTerm() != 0) {
      errno = EIO;
      log_errno("sceNetTerm");
    }
    return -1;
  }

  return 0;
#endif
}

void
net_fini(void) {
#if defined(PLATFORM_LINUX)
  return;
#else
  if(g_libnet_mem_id >= 0) {
    if(sceNetPoolDestroy(g_libnet_mem_id) != 0) {
      errno = EIO;
      log_errno("sceNetPoolDestroy");
    }
    g_libnet_mem_id = -1;
  }

  if(sceNetTerm() != 0) {
    errno = EIO;
    log_errno("sceNetTerm");
  }
#endif
}

void
cache_get_stats(cache_stats_t *stats) {
  stats->hits = atomic_load(&g_cache_hits);
  stats->misses = atomic_load(&g_cache_misses);
  stats->stores = atomic_load(&g_cache_stores);
  stats->local = atomic_load(&g_stat_local);
  stats->forwarded = atomic_load(&g_stat_forwarded);
  stats->skipped = atomic_load(&g_stat_skipped);
  stats->rejected = atomic_load(&g_stat_rejected);
  stats->slots = atomic_load(&g_cache_slots);
}

/* ------------------------------------------------------------------ */
/* DNS Parsing & Serialization                                        */
/* ------------------------------------------------------------------ */

static const char *
dns_type_to_string(uint16_t qtype) {
  switch(qtype) {
  case 1:   return "A";
  case 2:   return "NS";
  case 5:   return "CNAME";
  case 6:   return "SOA";
  case 12:  return "PTR";
  case 15:  return "MX";
  case 16:  return "TXT";
  case 28:  return "AAAA";
  case 33:  return "SRV";
  case 41:  return "OPT";
  case 255: return "ANY";
  default:  return "OTHER";
  }
}

static const char *
dns_rcode_to_string(uint16_t rcode) {
  switch(rcode) {
  case 0:  return "NOERROR";
  case 1:  return "FORMERR";
  case 2:  return "SERVFAIL";
  case 3:  return "NXDOMAIN";
  case 4:  return "NOTIMP";
  case 5:  return "REFUSED";
  default: return "OTHER";
  }
}

static int
dns_expand_name(const uint8_t *packet, size_t packet_len, size_t *offset,
                char *output, size_t output_len) {
  size_t cursor = *offset;
  size_t end_offset = (size_t)-1;
  size_t out = 0;
  int jumps = 0;

  if(output_len == 0) {
    return -1;
  }

  while(cursor < packet_len) {
    uint8_t len = packet[cursor];

    if((len & 0xc0) == 0xc0) {
      uint16_t ptr;
      if(cursor + 1 >= packet_len) {
        return -1;
      }
      ptr = (uint16_t)(((len & 0x3f) << 8) | packet[cursor + 1]);
      if(ptr >= packet_len || ++jumps > 16) {
        return -1;
      }
      if(end_offset == (size_t)-1) {
        end_offset = cursor + 2;
      }
      cursor = ptr;
      continue;
    }

    if((len & 0xc0) != 0) {
      return -1;
    }

    ++cursor;
    if(len == 0) {
      output[out] = '\0';
      *offset = end_offset == (size_t)-1 ? cursor : end_offset;
      return 0;
    }

    if(cursor + len > packet_len) {
      return -1;
    }

    if(out != 0) {
      if(out + 1 >= output_len) {
        return -1;
      }
      output[out++] = '.';
    }

    if(out + len >= output_len) {
      return -1;
    }

    memcpy(&output[out], &packet[cursor], len);
    out += len;
    cursor += len;
  }

  return -1;
}

static int
dns_parse_question(const uint8_t *packet, size_t packet_len, dns_question_t *q) {
  size_t offset = 12;
  char normalized[MAX_DOMAIN_LEN];

  if(packet_len < 12) {
    return -1;
  }

  memset(q, 0, sizeof(*q));
  q->id = read_u16(&packet[0]);
  q->flags = read_u16(&packet[2]);
  q->qdcount = read_u16(&packet[4]);
  q->ancount = read_u16(&packet[6]);
  q->nscount = read_u16(&packet[8]);
  q->arcount = read_u16(&packet[10]);
  q->qname_offset = offset;

  if(q->qdcount == 0) {
    return -1;
  }

  if(dns_expand_name(packet, packet_len, &offset, q->qname, sizeof(q->qname)) !=
     0) {
    return -1;
  }

  if(offset + 4 > packet_len) {
    return -1;
  }

  q->qtype = read_u16(&packet[offset]);
  q->qclass = read_u16(&packet[offset + 2]);
  q->question_end = offset + 4;

  normalize_domain(q->qname, normalized, sizeof(normalized));
  snprintf(q->qname, sizeof(q->qname), "%s", normalized);

  return 0;
}

static int
build_error_response(const uint8_t *request, size_t request_len,
                     const dns_question_t *question, uint16_t rcode,
                     uint8_t *response, size_t response_cap,
                     size_t *response_len) {
  size_t question_len;

  if(response_cap < question->question_end) {
    return -1;
  }

  question_len = question->question_end - 12;
  memcpy(response, request, question->question_end);
  write_u16(&response[2],
            (uint16_t)(0x8000 | (question->flags & 0x0100) | 0x0080 |
                       (rcode & 0x000f)));
  write_u16(&response[4], 1);
  write_u16(&response[6], 0);
  write_u16(&response[8], 0);
  write_u16(&response[10], 0);
  *response_len = 12 + question_len;

  (void)request_len;
  return 0;
}

static int
build_nodata_response(const uint8_t *request, size_t request_len,
                      const dns_question_t *question, uint8_t *response,
                      size_t response_cap, size_t *response_len) {
  return build_error_response(request, request_len, question, 0, response,
                              response_cap, response_len);
}

static int
build_override_response(const uint8_t *request, const dns_question_t *question,
                        const struct in_addr *addr, uint8_t *response,
                        size_t response_cap, size_t *response_len) {
  size_t question_len = question->question_end - 12;
  size_t offset;

  if(response_cap < question->question_end + 16) {
    return -1;
  }

  memcpy(response, request, question->question_end);
  write_u16(&response[2],
            (uint16_t)(0x8000 | (question->flags & 0x0100) | 0x0080));
  write_u16(&response[4], 1);
  write_u16(&response[6], 1);
  write_u16(&response[8], 0);
  write_u16(&response[10], 0);

  offset = 12 + question_len;
  write_u16(&response[offset], 0xc00c);
  offset += 2;
  write_u16(&response[offset], 1);
  offset += 2;
  write_u16(&response[offset], 1);
  offset += 2;
  write_u32(&response[offset], OVERRIDE_TTL);
  offset += 4;
  write_u16(&response[offset], 4);
  offset += 2;
  memcpy(&response[offset], &addr->s_addr, 4);
  offset += 4;

  *response_len = offset;
  return 0;
}

static void
log_dns_query(const dns_question_t *question, const struct sockaddr *client) {
  char client_ip[INET6_ADDRSTRLEN];
  uint16_t client_port;

  format_sockaddr(client, client_ip, sizeof(client_ip), &client_port);

  log_printf("[NanoDNS+] query from=%s%s%s:%u id=0x%04x qname=%s qtype=%s(%u) qclass=%u\n",
             client->sa_family == AF_INET6 ? "[" : "", client_ip,
             client->sa_family == AF_INET6 ? "]" : "", client_port,
             question->id, question->qname[0] ? question->qname : ".",
             dns_type_to_string(question->qtype), question->qtype,
             question->qclass);
}

static void
log_answer_record(const uint8_t *packet, size_t packet_len, size_t *offset,
                  size_t index) {
  char name[MAX_DOMAIN_LEN];
  char target[MAX_DOMAIN_LEN];
  uint16_t type;
  uint16_t klass;
  uint16_t rdlength;
  uint32_t ttl;
  size_t rdata_offset;
  char ipbuf[INET6_ADDRSTRLEN];

  if(dns_expand_name(packet, packet_len, offset, name, sizeof(name)) != 0) {
    log_printf("[NanoDNS+]   answer[%zu] <invalid owner name>\n", index);
    *offset = packet_len;
    return;
  }

  if(*offset + 10 > packet_len) {
    log_printf("[NanoDNS+]   answer[%zu] <truncated rr header>\n", index);
    *offset = packet_len;
    return;
  }

  type = read_u16(&packet[*offset]);
  klass = read_u16(&packet[*offset + 2]);
  ttl = read_u32(&packet[*offset + 4]);
  rdlength = read_u16(&packet[*offset + 8]);
  *offset += 10;

  if(*offset + rdlength > packet_len) {
    log_printf("[NanoDNS+]   answer[%zu] <truncated rr data>\n", index);
    *offset = packet_len;
    return;
  }

  rdata_offset = *offset;

  if(type == 1 && rdlength == 4 &&
     inet_ntop(AF_INET, &packet[rdata_offset], ipbuf, sizeof(ipbuf)) != NULL) {
    log_printf("[NanoDNS+]   answer[%zu] name=%s type=A ttl=%u class=%u data=%s\n",
               index, name[0] ? name : ".", ttl, klass, ipbuf);
  } else if(type == 28 && rdlength == 16 &&
            inet_ntop(AF_INET6, &packet[rdata_offset], ipbuf,
                      sizeof(ipbuf)) != NULL) {
    log_printf("[NanoDNS+]   answer[%zu] name=%s type=AAAA ttl=%u class=%u data=%s\n",
               index, name[0] ? name : ".", ttl, klass, ipbuf);
  } else if((type == 2 || type == 5 || type == 12) &&
            dns_expand_name(packet, packet_len, &rdata_offset, target,
                            sizeof(target)) == 0) {
    log_printf("[NanoDNS+]   answer[%zu] name=%s type=%s ttl=%u class=%u data=%s\n",
               index, name[0] ? name : ".", dns_type_to_string(type), ttl, klass,
               target[0] ? target : ".");
  } else {
    log_printf("[NanoDNS+]   answer[%zu] name=%s type=%s(%u) ttl=%u class=%u rdlen=%u\n",
               index, name[0] ? name : ".", dns_type_to_string(type), type, ttl,
               klass, rdlength);
  }

  *offset += rdlength;
}

static void
log_dns_response(const uint8_t *packet, size_t packet_len, const char *via) {
  dns_question_t question;
  uint16_t flags;
  uint16_t rcode;
  size_t offset;

  if(dns_parse_question(packet, packet_len, &question) != 0) {
    log_printf("[NanoDNS+] response via=%s <failed to parse>\n", via);
    return;
  }

  flags = read_u16(&packet[2]);
  rcode = (uint16_t)(flags & 0x000f);

  log_printf("[NanoDNS+] response via=%s id=0x%04x qname=%s qtype=%s(%u) rcode=%s(%u) answers=%u authority=%u additional=%u\n",
             via, question.id, question.qname[0] ? question.qname : ".",
             dns_type_to_string(question.qtype), question.qtype,
             dns_rcode_to_string(rcode), rcode, read_u16(&packet[6]),
             read_u16(&packet[8]), read_u16(&packet[10]));

  offset = question.question_end;
  for(size_t i = 0; i < question.ancount && offset < packet_len; ++i) {
    log_answer_record(packet, packet_len, &offset, i);
  }
}

/* ------------------------------------------------------------------ */
/* Cache DNS                                                          */
/* ------------------------------------------------------------------ */

static int
dns_skip_name(const uint8_t *p, size_t len, size_t *off) {
  size_t c = *off;

  while(c < len) {
    uint8_t l = p[c];

    if((l & 0xc0) == 0xc0) {
      if(c + 1 >= len) {
        return -1;
      }
      *off = c + 2;
      return 0;
    }

    if((l & 0xc0) != 0) {
      return -1;
    }

    ++c;
    if(l == 0) {
      *off = c;
      return 0;
    }

    if(c + l > len) {
      return -1;
    }
    c += l;
  }

  return -1;
}

static int
dns_walk_ttls(uint8_t *pkt, size_t len, uint32_t sub, uint32_t *min_ttl) {
  uint16_t qd;
  uint32_t total;
  uint32_t mn = UINT32_MAX;
  size_t off = 12;

  if(len < 12) {
    return -1;
  }

  qd = read_u16(&pkt[4]);
  total = (uint32_t)read_u16(&pkt[6]) + read_u16(&pkt[8]) + read_u16(&pkt[10]);

  for(uint16_t i = 0; i < qd; ++i) {
    if(dns_skip_name(pkt, len, &off) != 0 || off + 4 > len) {
      return -1;
    }
    off += 4;
  }

  for(uint32_t i = 0; i < total; ++i) {
    uint16_t type;
    uint32_t ttl;
    uint16_t rdlen;

    if(dns_skip_name(pkt, len, &off) != 0 || off + 10 > len) {
      return -1;
    }

    type = read_u16(&pkt[off]);
    ttl = read_u32(&pkt[off + 4]);
    rdlen = read_u16(&pkt[off + 8]);
    if(off + 10 + rdlen > len) {
      return -1;
    }

    if(type != 41) {
      if(ttl < mn) {
        mn = ttl;
      }
      if(sub != 0) {
        write_u32(&pkt[off + 4], ttl > sub ? ttl - sub : 0);
      }
    }

    off += 10 + rdlen;
  }

  if(min_ttl != NULL) {
    *min_ttl = mn;
  }
  return 0;
}

static void
dns_request_info(const uint8_t *req, size_t len, const dns_question_t *q,
                 req_info_t *ri) {
  size_t off = q->question_end;
  uint32_t before_ar = (uint32_t)q->ancount + q->nscount;
  uint32_t total = before_ar + q->arcount;

  memset(ri, 0, sizeof(*ri));

  for(uint32_t i = 0; i < total; ++i) {
    uint16_t type;
    uint16_t klass;
    uint32_t ttl;
    uint16_t rdlen;

    if(dns_skip_name(req, len, &off) != 0 || off + 10 > len) {
      return;
    }

    type = read_u16(&req[off]);
    klass = read_u16(&req[off + 2]);
    ttl = read_u32(&req[off + 4]);
    rdlen = read_u16(&req[off + 8]);
    if(off + 10 + rdlen > len) {
      return;
    }

    if(i >= before_ar && type == 41) {
      ri->has_edns = true;
      ri->udp_size = klass;
      ri->do_bit = (ttl & 0x8000) != 0;
    }

    off += 10 + rdlen;
  }
}

static uint64_t
cache_hash(const char *qname, uint16_t qtype, uint8_t edns) {
  uint64_t h = hash_str(qname);

  h ^= ((uint64_t)qtype << 8) | edns;
  h *= 1099511628211ULL;
  h ^= h >> 29;
  return h;
}

static void
cache_free_entry(cache_entry_t *e) {
  free(e->qname);
  free(e->data);
  memset(e, 0, sizeof(*e));
}

void
cache_reset(void) {
  size_t slots = atomic_load(&g_cache_slots);
  for(size_t i = 0; i < slots; ++i) {
    cache_free_entry(&g_cache[i]);
  }
  free(g_cache);
  g_cache = NULL;
  atomic_store(&g_cache_slots, 0);
}

void
cache_init(size_t entries) {
  size_t slots = 2;

  cache_reset();
  if(entries == 0) {
    return;
  }

  while(slots < entries && slots < MAX_CACHE_ENTRIES) {
    slots <<= 1;
  }

  g_cache = calloc(slots, sizeof(*g_cache));
  if(g_cache != NULL) {
    atomic_store(&g_cache_slots, slots);
  }
}

static cache_entry_t *
cache_find(const dns_question_t *q, uint8_t edns, uint64_t hash, int64_t now) {
  size_t slots = atomic_load(&g_cache_slots);
  size_t base = (size_t)hash & (slots - 1);

  for(size_t k = 0; k < 2; ++k) {
    cache_entry_t *e = &g_cache[base ^ k];

    if(e->data == NULL || e->hash != hash) {
      continue;
    }
    if(e->expires_ms <= now) {
      cache_free_entry(e);
      continue;
    }
    if(e->qtype == q->qtype && e->edns == edns &&
       strcmp(e->qname, q->qname) == 0) {
      return e;
    }
  }

  return NULL;
}

static bool
cache_lookup(const dns_question_t *q, const req_info_t *ri,
             const uint8_t *request, uint8_t *out, size_t out_cap,
             size_t *out_len) {
  uint64_t hash;
  cache_entry_t *e;
  int64_t now;
  size_t limit;
  uint32_t elapsed;

  if(g_cache == NULL) {
    return false;
  }

  now = now_ms();
  hash = cache_hash(q->qname, q->qtype, ri->has_edns ? 1 : 0);
  e = cache_find(q, ri->has_edns ? 1 : 0, hash, now);
  if(e == NULL) {
    atomic_fetch_add(&g_cache_misses, 1);
    return false;
  }

  limit = ri->has_edns ? (ri->udp_size > 512 ? ri->udp_size : 512) : 512;
  if(e->len > limit || e->len > out_cap ||
     e->qlen != q->question_end - 12) {
    atomic_fetch_add(&g_cache_misses, 1);
    return false;
  }

  memcpy(out, e->data, e->len);
  memcpy(&out[0], &request[0], 2);
  memcpy(&out[12], &request[12], e->qlen);

  elapsed = (uint32_t)((now - e->stored_ms) / 1000);
  if(elapsed != 0 && dns_walk_ttls(out, e->len, elapsed, NULL) != 0) {
    atomic_fetch_add(&g_cache_misses, 1);
    return false;
  }

  *out_len = e->len;
  atomic_fetch_add(&g_cache_hits, 1);
  return true;
}

static void
cache_store(const app_config_t *cfg, const dns_question_t *q,
            const req_info_t *ri, const uint8_t *resp, size_t len) {
  uint8_t tmp[MAX_DNS_PACKET];
  uint16_t flags;
  uint32_t min_ttl;
  uint8_t edns = ri->has_edns ? 1 : 0;
  uint64_t hash;
  size_t base;
  size_t slots = atomic_load(&g_cache_slots);
  cache_entry_t *victim = NULL;
  int64_t now;
  char *qname;
  uint8_t *data;

  if(g_cache == NULL || slots == 0 || len < 12 || len > sizeof(tmp)) {
    return;
  }

  flags = read_u16(&resp[2]);
  if((flags & 0x8000) == 0 || (flags & 0x0200) != 0 ||
     ((flags & 0x000f) != 0 && (flags & 0x000f) != 3) ||
     read_u16(&resp[4]) != 1) {
    atomic_fetch_add(&g_stat_rejected, 1); /* truncated, SERVFAIL, ... */
    return;
  }

  memcpy(tmp, resp, len);
  if(dns_walk_ttls(tmp, len, 0, &min_ttl) != 0 || min_ttl == UINT32_MAX ||
     min_ttl == 0) {
    atomic_fetch_add(&g_stat_rejected, 1); /* no records or TTL 0 */
    return;
  }
  if(min_ttl > (uint32_t)cfg->cache_max_ttl) {
    min_ttl = (uint32_t)cfg->cache_max_ttl;
  }

  qname = copy_string(q->qname);
  data = malloc(len);
  if(qname == NULL || data == NULL) {
    free(qname);
    free(data);
    return;
  }
  memcpy(data, resp, len);

  now = now_ms();
  hash = cache_hash(q->qname, q->qtype, edns);
  base = (size_t)hash & (slots - 1);

  for(size_t k = 0; k < 2; ++k) {
    cache_entry_t *e = &g_cache[base ^ k];

    if(e->data == NULL || e->expires_ms <= now ||
       (e->hash == hash && e->qtype == q->qtype && e->edns == edns &&
        strcmp(e->qname, q->qname) == 0)) {
      victim = e;
      break;
    }
    if(victim == NULL || e->expires_ms < victim->expires_ms) {
      victim = e;
    }
  }

  cache_free_entry(victim);
  victim->qname = qname;
  victim->data = data;
  victim->hash = hash;
  victim->stored_ms = now;
  victim->expires_ms = now + (int64_t)min_ttl * 1000;
  victim->len = (uint16_t)len;
  victim->qlen = (uint16_t)(q->question_end - 12);
  victim->qtype = q->qtype;
  victim->edns = edns;
  atomic_fetch_add(&g_cache_stores, 1);
}

/* ------------------------------------------------------------------ */
/* Upstream & Listener Management                                     */
/* ------------------------------------------------------------------ */

static int
open_upstream_socket(const upstream_t *upstream) {
  struct sockaddr_in upstream_addr;
  int fd;

  memset(&upstream_addr, 0, sizeof(upstream_addr));
  upstream_addr.sin_family = AF_INET;
  upstream_addr.sin_port = htons(DNS_PORT);
  upstream_addr.sin_addr = upstream->addr;

  fd = socket(AF_INET, SOCK_DGRAM, 0);
  if(fd < 0) {
    log_printf("[NanoDNS+] upstream %s socket failed: %s\n", upstream->text,
               strerror(errno));
    return -1;
  }

  if(connect(fd, (struct sockaddr *)&upstream_addr, sizeof(upstream_addr)) !=
     0) {
    log_printf("[NanoDNS+] upstream %s connect failed: %s\n", upstream->text,
               strerror(errno));
    close(fd);
    return -1;
  }

  return fd;
}

static void
close_upstream_socket(int *fd) {
  if(*fd >= 0) {
    close(*fd);
    *fd = -1;
  }
}

void
close_upstream_sockets(int *fds, size_t count) {
  for(size_t i = 0; i < count; ++i) {
    close_upstream_socket(&fds[i]);
  }
}

void
init_server_listener(server_listener_t *listener, int family,
                     const char *name, bool retry_enabled) {
  listener->fd = -1;
  listener->family = family;
  listener->name = name;
  listener->retry_enabled = retry_enabled;
  listener->retry_at_ms = 0;
}

void
invalidate_server_listener(server_listener_t *listener) {
  if(listener->fd >= 0) {
    close(listener->fd);
    listener->fd = -1;
  }
  listener->retry_at_ms = now_ms() + LISTENER_RETRY_MS;
}

void
log_server_listener_addr(const app_config_t *cfg, const server_listener_t *listener,
                         const char *prefix) {
  if(listener->family == AF_INET6) {
    log_printf("[NanoDNS+] %s [%s]:%d\n", prefix, cfg->bind6_text, DNS_PORT);
  } else {
    log_printf("[NanoDNS+] %s %s:%d\n", prefix, cfg->bind_text, DNS_PORT);
  }
}

static void
tune_server_socket(int fd) {
  int rcvbuf = 256 * 1024;
  int flags = fcntl(fd, F_GETFL, 0);

  (void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
#if defined(O_NONBLOCK)
  if(flags >= 0) {
    (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  }
#else
  (void)flags;
#endif
}

static int
open_server_socket4(const app_config_t *cfg) {
  struct sockaddr_in listen_addr;
  int fd;
  int reuse = 1;

  fd = socket(AF_INET, SOCK_DGRAM, 0);
  if(fd < 0) {
    log_errno("socket(server-ipv4)");
    return -1;
  }

  if(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0) {
    log_errno("setsockopt(SO_REUSEADDR)");
  }

  memset(&listen_addr, 0, sizeof(listen_addr));
  listen_addr.sin_family = AF_INET;
  listen_addr.sin_port = htons(DNS_PORT);
  listen_addr.sin_addr = cfg->bind_addr;

  if(bind(fd, (struct sockaddr *)&listen_addr, sizeof(listen_addr)) != 0) {
    log_printf("[NanoDNS+] bind(%s:%d) failed: %s\n", cfg->bind_text, DNS_PORT,
               strerror(errno));
    close(fd);
    return -1;
  }

  tune_server_socket(fd);
  return fd;
}

static int
open_server_socket6(const app_config_t *cfg) {
  struct sockaddr_in6 listen_addr;
  int fd;
  int reuse = 1;

  if(!cfg->bind6_enabled) {
    return -1;
  }

  fd = socket(AF_INET6, SOCK_DGRAM, 0);
  if(fd < 0) {
    log_printf("[NanoDNS+] warning: IPv6 listener unavailable: %s\n",
               strerror(errno));
    return -1;
  }

  if(setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) != 0) {
    log_printf("[NanoDNS+] warning: setsockopt(SO_REUSEADDR, ipv6): %s\n",
               strerror(errno));
  }

#ifdef IPV6_V6ONLY
  if(setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &reuse, sizeof(reuse)) != 0) {
    log_printf("[NanoDNS+] warning: setsockopt(IPV6_V6ONLY): %s\n",
               strerror(errno));
  }
#endif

  memset(&listen_addr, 0, sizeof(listen_addr));
  listen_addr.sin6_family = AF_INET6;
  listen_addr.sin6_port = htons(DNS_PORT);
  listen_addr.sin6_addr = cfg->bind6_addr;

  if(bind(fd, (struct sockaddr *)&listen_addr, sizeof(listen_addr)) != 0) {
    log_printf("[NanoDNS+] warning: IPv6 bind([%s]:%d) failed: %s\n",
               cfg->bind6_text, DNS_PORT, strerror(errno));
    close(fd);
    return -1;
  }

  tune_server_socket(fd);
  return fd;
}

int
open_server_listener(const app_config_t *cfg, server_listener_t *listener) {
  int fd;

  fd = listener->family == AF_INET6 ? open_server_socket6(cfg) :
                                      open_server_socket4(cfg);
  if(fd < 0) {
    if(listener->retry_enabled) {
      listener->retry_at_ms = now_ms() + LISTENER_RETRY_MS;
    }
    return -1;
  }

  listener->fd = fd;
  listener->retry_enabled = true;
  listener->retry_at_ms = 0;
  return 0;
}

static int
drain_upstream_socket(int fd) {
  uint8_t discard[MAX_DNS_PACKET];
  struct pollfd pfd;

  pfd.fd = fd;
  pfd.events = POLLIN;

  while(true) {
    ssize_t nread;

    pfd.revents = 0;
    if(poll(&pfd, 1, 0) <= 0) {
      return 0;
    }

    if((pfd.revents & POLLIN) == 0) {
      return (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) == 0 ? 0 : -1;
    }

    nread = recv(fd, discard, sizeof(discard), 0);
    if(nread <= 0) {
      return -1;
    }
  }
}

int
server_socket_needs_reopen(int err) {
  switch(err) {
  case EBADF:
  case EINVAL:
  case ENOTSOCK:
    return 1;
  default:
    return 0;
  }
}

static bool
upstream_response_valid(const uint8_t *resp, size_t len, uint16_t id,
                        const dns_question_t *q) {
  dns_question_t rq;
  uint16_t flags;

  if(len < 12 || read_u16(resp) != id) {
    return false;
  }

  flags = read_u16(&resp[2]);
  if((flags & 0x8000) == 0) {
    return false;
  }

  if(read_u16(&resp[4]) == 0) {
    uint16_t rc = flags & 0x000f;
    return rc == 1 || rc == 2 || rc == 4 || rc == 5;
  }

  if(q->qdcount != 1) {
    return true;
  }

  if(dns_parse_question(resp, len, &rq) != 0) {
    return false;
  }

  return rq.qtype == q->qtype && rq.qclass == q->qclass &&
         strcmp(rq.qname, q->qname) == 0;
}

static int
forward_query_to_upstream(const app_config_t *cfg, const uint8_t *request,
                          size_t request_len, const dns_question_t *question,
                          int *upstream_fds, uint8_t *response,
                          size_t response_cap, size_t *response_len, char *via,
                          size_t via_len) {
  int64_t deadline_ms = now_ms() + cfg->timeout_ms;

  for(size_t i = 0; i < cfg->upstream_count; ++i) {
    struct pollfd pfd;
    int64_t start = now_ms();
    int64_t remaining = deadline_ms - start;
    int64_t slice_end;
    int fd;

    if(remaining <= 0) {
      break;
    }

    slice_end = start + remaining / (int64_t)(cfg->upstream_count - i);
    if(slice_end <= start) {
      slice_end = start + 1;
    }

    fd = upstream_fds[i];
    if(fd < 0) {
      fd = open_upstream_socket(&cfg->upstreams[i]);
      if(fd < 0) {
        continue;
      }
      upstream_fds[i] = fd;
    }

    if(drain_upstream_socket(fd) != 0) {
      log_printf("[NanoDNS+] upstream %s drain failed, reconnecting\n",
                 cfg->upstreams[i].text);
      close_upstream_socket(&upstream_fds[i]);
      fd = open_upstream_socket(&cfg->upstreams[i]);
      if(fd < 0) {
        continue;
      }
      upstream_fds[i] = fd;
    }

    if(send(fd, request, request_len, 0) < 0) {
      log_printf("[NanoDNS+] upstream %s send failed: %s\n",
                 cfg->upstreams[i].text, strerror(errno));
      close_upstream_socket(&upstream_fds[i]);
      continue;
    }

    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    while(true) {
      int64_t wait_ms = slice_end - now_ms();
      int poll_rc;

      if(wait_ms <= 0) {
        log_printf("[NanoDNS+] upstream %s timed out\n", cfg->upstreams[i].text);
        break;
      }

      poll_rc = poll(&pfd, 1, (int)wait_ms);
      if(poll_rc == 0) {
        log_printf("[NanoDNS+] upstream %s timed out\n", cfg->upstreams[i].text);
        break;
      }

      if(poll_rc < 0) {
        if(errno == EINTR) {
          continue;
        }
        log_printf("[NanoDNS+] upstream %s poll failed: %s\n",
                   cfg->upstreams[i].text, strerror(errno));
        close_upstream_socket(&upstream_fds[i]);
        break;
      }

      if((pfd.revents & POLLIN) != 0) {
        ssize_t nread = recv(fd, response, response_cap, 0);

        if(nread < 0) {
          if(errno == EINTR || errno == EAGAIN) {
            pfd.revents = 0;
            continue;
          }
          log_printf("[NanoDNS+] upstream %s recv failed: %s\n",
                     cfg->upstreams[i].text, strerror(errno));
          close_upstream_socket(&upstream_fds[i]);
          break;
        }

        if(!upstream_response_valid(response, (size_t)nread, question->id,
                                    question)) {
          QLOG("[NanoDNS+] upstream %s: ignoring unexpected packet (%zd bytes)\n",
               cfg->upstreams[i].text, nread);
          pfd.revents = 0;
          continue;
        }

        *response_len = (size_t)nread;
        snprintf(via, via_len, "%s", cfg->upstreams[i].text);
        return 0;
      } else if((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
        log_printf("[NanoDNS+] upstream %s poll events=0x%x\n",
                   cfg->upstreams[i].text, pfd.revents);
        close_upstream_socket(&upstream_fds[i]);
        break;
      }

      pfd.revents = 0;
    }
  }

  return -1;
}

static void
send_dns_response_to_client(int server_fd, const uint8_t *response,
                            size_t response_len,
                            const struct sockaddr *client_addr,
                            socklen_t client_len, const char *via,
                            const char *error_context) {
  if(sendto(server_fd, response, response_len, 0, client_addr, client_len) <
     0) {
    log_errno(error_context);
  } else {
    if(g_log_queries) {
      log_dns_response(response, response_len, via);
    }
  }
}

static void
handle_dns_request(const app_config_t *cfg, int server_fd, int *upstream_fds,
                   uint8_t *request, size_t request_len,
                   const struct sockaddr *client_addr, socklen_t client_len) {
  uint8_t response[MAX_DNS_PACKET];
  dns_question_t question;
  req_info_t ri;
  size_t response_len = 0;
  bool cacheable;

  if(dns_parse_question(request, request_len, &question) != 0) {
    log_printf("[NanoDNS+] received malformed DNS packet (%zu bytes)\n",
               request_len);
    return;
  }

  if((question.flags & 0x8000) != 0) {
    return;
  }

  if(g_log_queries) {
    log_dns_query(&question, client_addr);
  }

  if(question.qdcount == 1 && question.qclass == 1) {
    const rule_t *rule = NULL;
    long idx;

    if(ruleset_match(&cfg->exceptions, question.qname, true) >= 0) {
      QLOG("[NanoDNS+] exception matched, bypassing override for %s\n",
           question.qname);
    } else {
      idx = ruleset_match(&cfg->rules, question.qname, false);
      if(idx >= 0) {
        rule = &cfg->rules.items[idx];
      }
    }

    if(rule != NULL) {
      int build_rc;
      const char *response_via;

      if(g_log_queries) {
        char ip_text[INET_ADDRSTRLEN];
        if(inet_ntop(AF_INET, &rule->addr, ip_text, sizeof(ip_text)) == NULL) {
          ip_text[0] = '\0';
        }
        log_printf("[NanoDNS+] override matched %s -> %s for %s\n", rule->mask,
                   ip_text, question.qname);
      }

      if(question.qtype == 1 || question.qtype == 255) {
        build_rc = build_override_response(request, &question, &rule->addr,
                                           response, sizeof(response),
                                           &response_len);
        response_via = "override";
      } else {
        build_rc = build_nodata_response(request, request_len, &question,
                                         response, sizeof(response),
                                         &response_len);
        response_via = "override-nodata";
      }

      if(build_rc == 0) {
        atomic_fetch_add(&g_stat_local, 1);
        send_dns_response_to_client(
            server_fd, response, response_len, client_addr, client_len,
            response_via, "sendto(client, override-local)");
        return;
      }

      if(build_error_response(request, request_len, &question, 2, response,
                              sizeof(response), &response_len) == 0) {
        send_dns_response_to_client(
            server_fd, response, response_len, client_addr, client_len,
            "override-servfail", "sendto(client, override-servfail)");
        return;
      }

      log_printf("[NanoDNS+] failed to build override response for %s\n",
                 question.qname);
    }
  }

  cacheable = cfg->cache_entries > 0 && g_cache != NULL &&
              question.qdcount == 1 && question.qclass == 1 &&
              question.ancount == 0 && question.nscount == 0 &&
              (question.flags & 0x7800) == 0 && (question.flags & 0x0100) != 0;
  memset(&ri, 0, sizeof(ri));
  if(cacheable) {
    dns_request_info(request, request_len, &question, &ri);
    if(ri.do_bit) {
      cacheable = false;
    }
  }

  if(!cacheable) {
    atomic_fetch_add(&g_stat_skipped, 1);
  }

  if(cacheable &&
     cache_lookup(&question, &ri, request, response, sizeof(response),
                  &response_len)) {
    send_dns_response_to_client(server_fd, response, response_len, client_addr,
                                client_len, "cache", "sendto(client, cache)");
    return;
  }

  {
    char via[INET_ADDRSTRLEN];

    if(forward_query_to_upstream(cfg, request, request_len, &question,
                                 upstream_fds, response, sizeof(response),
                                 &response_len, via, sizeof(via)) == 0) {
      atomic_fetch_add(&g_stat_forwarded, 1);
      if(cacheable) {
        cache_store(cfg, &question, &ri, response, response_len);
      }
      send_dns_response_to_client(server_fd, response, response_len,
                                  client_addr, client_len, via,
                                  "sendto(client, upstream)");
      return;
    }
  }

  log_printf("[NanoDNS+] all upstreams failed for %s\n", question.qname);
  if(build_error_response(request, request_len, &question, 2, response,
                          sizeof(response), &response_len) == 0) {
    send_dns_response_to_client(server_fd, response, response_len, client_addr,
                                client_len, "local-servfail",
                                "sendto(client, servfail)");
  }
}

void
handle_server_listener_event(const app_config_t *cfg,
                             server_listener_t *listener, int *upstream_fds,
                             short revents) {
  uint8_t request[MAX_DNS_PACKET];

  if((revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
    log_printf("[NanoDNS+] %s listening socket poll events=0x%x, recreating\n",
               listener->name, revents);
    invalidate_server_listener(listener);
    return;
  }

  if((revents & POLLIN) == 0) {
    return;
  }

  for(int n = 0; n < RECV_BURST; ++n) {
    struct sockaddr_storage client_addr;
    socklen_t client_len = sizeof(client_addr);
    ssize_t received;

    memset(&client_addr, 0, sizeof(client_addr));
    received = recvfrom(listener->fd, request, sizeof(request), MSG_DONTWAIT,
                        (struct sockaddr *)&client_addr, &client_len);
    if(received < 0) {
      if(errno == EINTR) {
        continue;
      }
      if(errno == EAGAIN) {
        return;
      }

      log_errno("recvfrom(client)");
      if(server_socket_needs_reopen(errno)) {
        invalidate_server_listener(listener);
      }
      return;
    }

    handle_dns_request(cfg, listener->fd, upstream_fds, request,
                       (size_t)received, (const struct sockaddr *)&client_addr,
                       client_len);
#if defined(NANODNS_NO_BURST)
    return;
#endif
  }
}