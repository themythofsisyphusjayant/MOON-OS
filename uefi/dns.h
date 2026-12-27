/* Bare-metal RFC 1035 UDP DNS A-record resolver over Intel e1000e (net.h).
 * Zero libc. Supports label encoding, 0xC0xx compression-pointer decoding,
 * 4-entry cache, and deterministic wire-codec self-test (dns_selftest).
 */
#ifndef MOONOS_DNS_H
#define MOONOS_DNS_H

#include <stdint.h>

#define DNS_CACHE_MAX 4
#define DNS_PORT      53

typedef struct {
    char     host[64];
    uint8_t  ip[4];
    uint32_t ttl;
    uint8_t  valid;
} DnsCacheEntry;

static uint8_t g_dns_server[4] = { 10, 0, 2, 3 }; /* QEMU slirp built-in DNS */
static uint16_t g_dns_txid = 0x4D4F; /* "MO" */
static DnsCacheEntry g_dns_cache[DNS_CACHE_MAX];
static int g_dns_cache_next = 0;
static int g_dns_frame_pass = 0;
static uint32_t g_dns_queries = 0;
static uint32_t g_dns_replies = 0;

static int dns_ci_eq(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
    }
    return (*a == 0 && *b == 0);
}

/* Encode dotted hostname into RFC 1035 QNAME labels. Returns bytes written or <0. */
static int dns_encode_name(const char *host, uint8_t *out, int max_len) {
    if (!host || !host[0] || !out || max_len < 4) return -1;
    int pos = 0;
    int i = 0;
    while (host[i]) {
        int len_pos = pos++;
        if (pos >= max_len) return -2;
        int llen = 0;
        while (host[i] && host[i] != '.') {
            if (llen >= 63 || pos >= max_len) return -3;
            out[pos++] = (uint8_t)host[i++];
            llen++;
        }
        if (llen == 0) return -4; /* empty label (e.g. "..") */
        out[len_pos] = (uint8_t)llen;
        if (host[i] == '.') i++;
    }
    if (pos >= max_len) return -5;
    out[pos++] = 0x00;
    return pos;
}

/* Safely skip an RFC 1035 domain name (handling 0xC0xx compression pointers).
 * Returns next offset right after the name in the wire message, or <0 on error.
 */
static int dns_skip_name(const uint8_t *msg, int msg_len, int off) {
    if (!msg || off < 0 || off >= msg_len) return -1;
    int guard = 0;
    while (off < msg_len && guard++ < 64) {
        uint8_t len = msg[off];
        if (len == 0) return off + 1;
        if ((len & 0xC0U) == 0xC0U) {
            if (off + 1 >= msg_len) return -2;
            uint16_t ptr = (uint16_t)(((uint16_t)(len & 0x3FU) << 8) | msg[off + 1]);
            if (ptr >= (uint16_t)msg_len) return -3;
            return off + 2;
        }
        if (len & 0xC0U) return -4; /* invalid label bits */
        off += 1 + (int)len;
        if (off > msg_len) return -5;
    }
    return -6;
}

/* Build an RFC 1035 Type-A IN recursion-desired query. Returns total bytes or <0. */
static int dns_build_query(uint16_t txid, const char *host, uint8_t *out, int max_len) {
    if (!out || max_len < 18) return -1;
    out[0] = (uint8_t)(txid >> 8); out[1] = (uint8_t)(txid & 0xFF);
    out[2] = 0x01; out[3] = 0x00; /* RD=1 */
    out[4] = 0x00; out[5] = 0x01; /* QDCOUNT=1 */
    out[6] = 0x00; out[7] = 0x00; /* ANCOUNT=0 */
    out[8] = 0x00; out[9] = 0x00; /* NSCOUNT=0 */
    out[10] = 0x00; out[11] = 0x00; /* ARCOUNT=0 */
    int qn = dns_encode_name(host, out + 12, max_len - 16);
    if (qn < 0) return qn;
    int off = 12 + qn;
    out[off++] = 0x00; out[off++] = 0x01; /* QTYPE = A */
    out[off++] = 0x00; out[off++] = 0x01; /* QCLASS = IN */
    return off;
}

/* Parse RFC 1035 response for matching txid and first IPv4 A record.
 * Returns 0 on success, <0 on malformed/error/NXDOMAIN/no-A.
 */
static int dns_parse_response(const uint8_t *msg, int msg_len, uint16_t expect_txid,
                              uint8_t out_ip[4], uint32_t *out_ttl) {
    if (!msg || msg_len < 12 || !out_ip) return -1;
    uint16_t txid = (uint16_t)(((uint16_t)msg[0] << 8) | msg[1]);
    if (txid != expect_txid) return -2;
    uint16_t flags = (uint16_t)(((uint16_t)msg[2] << 8) | msg[3]);
    if (!(flags & 0x8000U)) return -3; /* not a response (QR=0) */
    uint8_t rcode = (uint8_t)(flags & 0x000FU);
    if (rcode != 0) return -(10 + (int)rcode); /* e.g. -13 = NXDOMAIN */
    uint16_t qdcount = (uint16_t)(((uint16_t)msg[4] << 8) | msg[5]);
    uint16_t ancount = (uint16_t)(((uint16_t)msg[6] << 8) | msg[7]);
    int off = 12;
    for (uint16_t q = 0; q < qdcount; q++) {
        off = dns_skip_name(msg, msg_len, off);
        if (off < 0 || off + 4 > msg_len) return -4;
        off += 4; /* QTYPE + QCLASS */
    }
    for (uint16_t a = 0; a < ancount; a++) {
        off = dns_skip_name(msg, msg_len, off);
        if (off < 0 || off + 10 > msg_len) return -5;
        uint16_t rtype = (uint16_t)(((uint16_t)msg[off] << 8) | msg[off + 1]);
        uint16_t rclass = (uint16_t)(((uint16_t)msg[off + 2] << 8) | msg[off + 3]);
        uint32_t ttl = ((uint32_t)msg[off + 4] << 24) | ((uint32_t)msg[off + 5] << 16) |
                       ((uint32_t)msg[off + 6] << 8) | (uint32_t)msg[off + 7];
        uint16_t rdlen = (uint16_t)(((uint16_t)msg[off + 8] << 8) | msg[off + 9]);
        off += 10;
        if (off + (int)rdlen > msg_len) return -6;
        if (rtype == 1 && rclass == 1 && rdlen == 4) {
            out_ip[0] = msg[off];
            out_ip[1] = msg[off + 1];
            out_ip[2] = msg[off + 2];
            out_ip[3] = msg[off + 3];
            if (out_ttl) *out_ttl = ttl;
            return 0;
        }
        off += (int)rdlen;
    }
    return -7; /* no A record found */
}

static void dns_cache_put(const char *host, const uint8_t ip[4], uint32_t ttl) {
    DnsCacheEntry *e = &g_dns_cache[g_dns_cache_next % DNS_CACHE_MAX];
    g_dns_cache_next = (g_dns_cache_next + 1) % DNS_CACHE_MAX;
    int i = 0;
    while (host[i] && i < 63) { e->host[i] = host[i]; i++; }
    e->host[i] = 0;
    for (int k = 0; k < 4; k++) e->ip[k] = ip[k];
    e->ttl = ttl;
    e->valid = 1;
}

static int dns_cache_get(const char *host, uint8_t out_ip[4], uint32_t *out_ttl) {
    for (int i = 0; i < DNS_CACHE_MAX; i++) {
        if (g_dns_cache[i].valid && dns_ci_eq(g_dns_cache[i].host, host)) {
            for (int k = 0; k < 4; k++) out_ip[k] = g_dns_cache[i].ip[k];
            if (out_ttl) *out_ttl = g_dns_cache[i].ttl;
            return 0;
        }
    }
    return -1;
}

/* Deterministic RFC 1035 wire-format self-test (no network needed).
 * Verifies query encoding, 0xC00C compression pointer decode, TTL + A extraction,
 * and NXDOMAIN (RCODE=3) rejection.
 */
static int dns_selftest(void) {
    uint8_t q[128];
    int qlen = dns_build_query(0x1234, "moon.os", q, sizeof(q));
    if (qlen != 25) { g_dns_frame_pass = 0; return -1; } /* 12 + (1+4+1+2+1=9) + 4 */
    if (q[12] != 4 || q[13] != 'm' || q[17] != 2 || q[18] != 'o' || q[20] != 0) {
        g_dns_frame_pass = 0; return -2;
    }
    /* Synthesize RFC 1035 response with 0xC00C pointer back to offset 12 ("moon.os") */
    uint8_t r[128];
    for (int i = 0; i < qlen; i++) r[i] = q[i];
    r[2] = 0x81; r[3] = 0x80; /* QR=1 RD=1 RA=1 RCODE=0 */
    r[6] = 0x00; r[7] = 0x01; /* ANCOUNT=1 */
    int o = qlen;
    r[o++] = 0xC0; r[o++] = 0x0C; /* compressed name ptr -> 12 */
    r[o++] = 0x00; r[o++] = 0x01; /* TYPE A */
    r[o++] = 0x00; r[o++] = 0x01; /* CLASS IN */
    r[o++] = 0x00; r[o++] = 0x00; r[o++] = 0x01; r[o++] = 0x2C; /* TTL=300 */
    r[o++] = 0x00; r[o++] = 0x04; /* RDLENGTH=4 */
    r[o++] = 93; r[o++] = 184; r[o++] = 216; r[o++] = 34;

    uint8_t ip[4] = {0,0,0,0};
    uint32_t ttl = 0;
    if (dns_parse_response(r, o, 0x1234, ip, &ttl) != 0) { g_dns_frame_pass = 0; return -3; }
    if (ip[0] != 93 || ip[1] != 184 || ip[2] != 216 || ip[3] != 34 || ttl != 300) {
        g_dns_frame_pass = 0; return -4;
    }
    /* Verify NXDOMAIN (RCODE=3) is rejected cleanly */
    r[3] = 0x83;
    if (dns_parse_response(r, o, 0x1234, ip, &ttl) != -13) { g_dns_frame_pass = 0; return -5; }
    g_dns_frame_pass = 1;
    return 0;
}

/* Send real UDP DNS A-record query via Intel e1000e to g_dns_server:53.
 * Returns 0 on cache hit or valid reply (out_hit=1 if cache), <0 on error/timeout.
 */
static int dns_resolve(const char *host, uint8_t out_ip[4], uint32_t *out_ttl, int *out_cached) {
    if (out_cached) *out_cached = 0;
    if (dns_cache_get(host, out_ip, out_ttl) == 0) {
        if (out_cached) *out_cached = 1;
        return 0;
    }
    if (!g_nic_ready) return -1;
    uint16_t txid = g_dns_txid++;
    uint16_t sport = (uint16_t)(49152U + (txid & 0x0FFFU));
    uint8_t q[256];
    int qlen = dns_build_query(txid, host, q, sizeof(q));
    if (qlen < 0) return -2;

    g_dns_queries++;
    if (net_send_udp(g_dns_server, sport, DNS_PORT, q, (uint16_t)qlen) != 0) return -3;

    static uint8_t rx[1600];
    for (int t = 0; t < 4000000; t++) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n < 14 + 20 + 8 + 12) continue;
        if (rx[12] != 0x08 || rx[13] != 0x00) continue; /* IPv4 */
        uint8_t ihl = (uint8_t)((rx[14] & 0x0FU) * 4U);
        if (ihl < 20 || 14 + ihl + 8 + 12 > n) continue;
        if (rx[23] != 17) continue; /* UDP */
        const uint8_t *udp = rx + 14 + ihl;
        uint16_t u_src = (uint16_t)(((uint16_t)udp[0] << 8) | udp[1]);
        uint16_t u_dst = (uint16_t)(((uint16_t)udp[2] << 8) | udp[3]);
        uint16_t u_len = (uint16_t)(((uint16_t)udp[4] << 8) | udp[5]);
        if (u_src != DNS_PORT || u_dst != sport || u_len < 20) continue;
        int dlen = (int)u_len - 8;
        if (14 + ihl + 8 + dlen > n) dlen = n - (14 + ihl + 8);
        uint32_t ttl = 0;
        int prc = dns_parse_response(udp + 8, dlen, txid, out_ip, &ttl);
        if (prc == 0) {
            g_dns_replies++;
            dns_cache_put(host, out_ip, ttl);
            if (out_ttl) *out_ttl = ttl;
            return 0;
        }
        if (prc <= -10) return prc; /* RCODE error (e.g. NXDOMAIN) */
    }
    return -4; /* timeout / no reply */
}

#endif
