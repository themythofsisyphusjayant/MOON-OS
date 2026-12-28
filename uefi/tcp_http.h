/* Minimal real TCP + HTTP/1.0 client + HTML text renderer over Intel e1000e.
 * Zero libc. Performs full 3-way handshake (SYN -> SYN-ACK -> ACK), sends
 * HTTP/1.0 GET request, receives response payload, strips HTML tags into
 * readable text lines for the macOS Browser window, and closes with FIN+ACK.
 */
#ifndef MOONOS_TCP_HTTP_H
#define MOONOS_TCP_HTTP_H

#include <stdint.h>

#define TCP_FLAG_FIN 0x01
#define TCP_FLAG_SYN 0x02
#define TCP_FLAG_RST 0x04
#define TCP_FLAG_PSH 0x08
#define TCP_FLAG_ACK 0x10

extern long long q_http_parse_status(long long b0, long long b1, long long b2);
extern long long q_http_is_redirect(long long code);

static uint16_t g_tcp_sport = 49152;
static char g_http_url[80] = "http://10.0.2.2:8080/";
static char g_http_status[48] = "Ready (type: GET 10.0.2.2 8080 /)";
static char g_http_body[1024];
static int g_http_bytes = 0;
static int g_http_ok = 0;
static int g_http_code = 0;
static char g_http_location[128];
static char g_http_ctype[64];
static char g_http_server[64];

static int http_hdr_match(const char *s, int rem, const char *pfx) {
    int i = 0;
    while (pfx[i]) {
        if (i >= rem) return 0;
        char a = s[i], b = pfx[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
        i++;
    }
    return 1;
}

static void http_hdr_copy(const char *s, int rem, char *out, int max_out) {
    int i = 0, p = 0;
    while (i < rem && (s[i] == ' ' || s[i] == '\t')) i++;
    while (i < rem && s[i] != '\r' && s[i] != '\n' && p + 1 < max_out) {
        out[p++] = s[i++];
    }
    out[p] = 0;
}

static uint16_t tcp_csum(const uint8_t src_ip[4], const uint8_t dst_ip[4], const uint8_t *seg, uint16_t tcp_len) {
    uint32_t sum = 0;
    sum += ((uint32_t)src_ip[0] << 8) | src_ip[1];
    sum += ((uint32_t)src_ip[2] << 8) | src_ip[3];
    sum += ((uint32_t)dst_ip[0] << 8) | dst_ip[1];
    sum += ((uint32_t)dst_ip[2] << 8) | dst_ip[3];
    sum += 6; /* IPPROTO_TCP */
    sum += tcp_len;
    for (int i = 0; i + 1 < tcp_len; i += 2) {
        sum += ((uint32_t)seg[i] << 8) | seg[i + 1];
    }
    if (tcp_len & 1) sum += ((uint32_t)seg[tcp_len - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

static int tcp_send_seg(const uint8_t dst_ip[4], uint16_t sport, uint16_t dport,
                        uint32_t seq, uint32_t ack, uint8_t flags,
                        const uint8_t *payload, uint16_t plen) {
    if (!g_nic_ready || plen > 1000) return -1;
    if (!g_arp_resolved) {
        if (net_resolve_arp(g_gw_ip) != 0) return -2;
    }
    static uint8_t pkt[1200];
    uint16_t tcp_len = (uint16_t)(20 + plen);
    uint16_t ip_len = (uint16_t)(20 + tcp_len);

    for (int i = 0; i < 6; i++) pkt[i] = g_gw_mac[i];
    for (int i = 0; i < 6; i++) pkt[6 + i] = g_mac[i];
    pkt[12] = 0x08; pkt[13] = 0x00;

    uint8_t *ip = pkt + 14;
    ip[0] = 0x45; ip[1] = 0;
    ip[2] = (uint8_t)(ip_len >> 8); ip[3] = (uint8_t)(ip_len & 0xFF);
    ip[4] = 0; ip[5] = 7;
    ip[6] = 0x40; ip[7] = 0;
    ip[8] = 64; ip[9] = 6; /* TCP */
    ip[10] = 0; ip[11] = 0;
    for (int i = 0; i < 4; i++) { ip[12 + i] = g_my_ip[i]; ip[16 + i] = dst_ip[i]; }
    uint16_t ipc = net_ip_csum(ip, 20);
    ip[10] = (uint8_t)(ipc >> 8); ip[11] = (uint8_t)(ipc & 0xFF);

    uint8_t *tcp = ip + 20;
    tcp[0] = (uint8_t)(sport >> 8); tcp[1] = (uint8_t)(sport & 0xFF);
    tcp[2] = (uint8_t)(dport >> 8); tcp[3] = (uint8_t)(dport & 0xFF);
    tcp[4] = (uint8_t)(seq >> 24);  tcp[5] = (uint8_t)(seq >> 16);
    tcp[6] = (uint8_t)(seq >> 8);   tcp[7] = (uint8_t)(seq & 0xFF);
    tcp[8] = (uint8_t)(ack >> 24);  tcp[9] = (uint8_t)(ack >> 16);
    tcp[10] = (uint8_t)(ack >> 8);  tcp[11] = (uint8_t)(ack & 0xFF);
    tcp[12] = 0x50; /* data offset = 5 words (20 bytes) */
    tcp[13] = flags;
    tcp[14] = 0x40; tcp[15] = 0x00; /* window 16384 */
    tcp[16] = 0; tcp[17] = 0;
    tcp[18] = 0; tcp[19] = 0;
    for (uint16_t i = 0; i < plen; i++) tcp[20 + i] = payload[i];
    uint16_t tc = tcp_csum(g_my_ip, dst_ip, tcp, tcp_len);
    tcp[16] = (uint8_t)(tc >> 8); tcp[17] = (uint8_t)(tc & 0xFF);

    return net_tx_frame(pkt, (uint16_t)(14 + ip_len));
}

extern long long q_http_hex_val(long long ch);

static int http_is_chunked(const char *raw, int hdr_end) {
    for (int i = 0; i + 26 < hdr_end; i++) {
        if (i > 0 && raw[i - 1] != '\n') continue;
        if (http_hdr_match(raw + i, hdr_end - i, "Transfer-Encoding:")) {
            for (int k = i + 18; k + 7 <= hdr_end && raw[k] != '\r' && raw[k] != '\n'; k++) {
                if (http_hdr_match(raw + k, hdr_end - k, "chunked")) return 1;
            }
        }
    }
    return 0;
}

static int http_dechunk(const char *in, int len, char *out, int max_out) {
    int p = 0, op = 0;
    while (p < len && op + 1 < max_out) {
        int sz = 0, digits = 0;
        while (p < len && in[p] != '\r' && in[p] != '\n' && in[p] != ';') {
            int v = (int)q_http_hex_val((unsigned char)in[p]);
            if (v < 0) break;
            sz = (sz << 4) | v;
            digits++;
            p++;
        }
        while (p < len && in[p] != '\n') p++;
        if (p < len && in[p] == '\n') p++;
        if (digits == 0 || sz <= 0) break;
        for (int k = 0; k < sz && p < len && op + 1 < max_out; k++) {
            out[op++] = in[p++];
        }
        if (p < len && in[p] == '\r') p++;
        if (p < len && in[p] == '\n') p++;
    }
    out[op] = 0;
    return op;
}

static void http_strip_html(const char *raw, int rlen, char *out, int max_out) {
    static char dechunked[16384];
    int in_tag = 0, in_skip = 0, p = 0, body_started = 0;
    int tag_len = 0;
    char tag_buf[12];
    /* Skip HTTP headers (\r\n\r\n) */
    int start = 0;
    for (int i = 0; i + 3 < rlen; i++) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            start = i + 4;
            body_started = 1;
            break;
        }
    }
    const char *src = raw;
    int slen = rlen;
    if (body_started && http_is_chunked(raw, start)) {
        slen = http_dechunk(raw + start, rlen - start, dechunked, sizeof(dechunked));
        src = dechunked;
        start = 0;
    } else if (!body_started) {
        start = 0;
    }
    for (int i = start; i < slen && p + 1 < max_out; i++) {
        char c = src[i];
        if (c == '<') { in_tag = 1; tag_len = 0; continue; }
        if (c == '>') {
            in_tag = 0;
            tag_buf[tag_len < 11 ? tag_len : 11] = 0;
            if ((tag_buf[0] == 's' && tag_buf[1] == 't' && tag_buf[2] == 'y') ||
                (tag_buf[0] == 's' && tag_buf[1] == 'c' && tag_buf[2] == 'r')) {
                in_skip = 1;
            } else if (tag_buf[0] == '/' &&
                       ((tag_buf[1] == 's' && tag_buf[2] == 't' && tag_buf[3] == 'y') ||
                        (tag_buf[1] == 's' && tag_buf[2] == 'c' && tag_buf[3] == 'r'))) {
                in_skip = 0;
            }
            int is_nl = (tag_buf[0] == '/' && (tag_buf[1] == 'h' || tag_buf[1] == 'p' || tag_buf[1] == 'd' || tag_buf[1] == 'l' || tag_buf[1] == 't')) ||
                        (tag_buf[0] == 'b' && tag_buf[1] == 'r');
            if (!in_skip && is_nl) {
                if (p > 0 && out[p - 1] != '\n') out[p++] = '\n';
            }
            continue;
        }
        if (in_tag) {
            if (tag_len < 11) tag_buf[tag_len++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
            continue;
        }
        if (in_skip) continue;
        if (c == '\r') continue;
        if (c == '\n') {
            if (p > 0 && out[p - 1] != '\n') out[p++] = '\n';
        } else if (c >= 32 && c < 127) {
            out[p++] = c;
        }
    }
    out[p] = 0;
}

/* Performs a real TCP 3-way handshake + HTTP/1.0 GET (with Host:) + FIN close.
 * Returns number of raw HTTP bytes received, or negative error code.
 */
static int tcp_http_get_host(const uint8_t dst_ip[4], uint16_t port, const char *path, const char *host_hdr) {
    g_http_ok = 0;
    g_http_bytes = 0;
    g_http_body[0] = 0;
    if (!g_nic_ready) return -1;
    if (!g_arp_resolved) {
        if (net_resolve_arp(g_gw_ip) != 0) return -2;
    }

    uint16_t sport = g_tcp_sport++;
    if (g_tcp_sport > 60000) g_tcp_sport = 49152;
    uint32_t seq = 0x10002000U + (uint32_t)sport;
    uint32_t ack = 0;

    /* 1. Send SYN */
    if (tcp_send_seg(dst_ip, sport, port, seq, 0, TCP_FLAG_SYN, 0, 0) != 0) return -3;
    seq++;

    static uint8_t rx[1600];
    int got_synack = 0;
    for (int t = 0; t < 4000000; t++) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n < 54) continue;
        if (rx[12] != 0x08 || rx[13] != 0x00 || rx[23] != 6) continue;
        uint8_t ihl = (uint8_t)((rx[14] & 0x0F) * 4);
        uint8_t *tcp = rx + 14 + ihl;
        uint16_t r_sport = (uint16_t)((tcp[0] << 8) | tcp[1]);
        uint16_t r_dport = (uint16_t)((tcp[2] << 8) | tcp[3]);
        uint8_t flags = tcp[13];
        if (r_sport == port && r_dport == sport && (flags & (TCP_FLAG_SYN | TCP_FLAG_ACK)) == (TCP_FLAG_SYN | TCP_FLAG_ACK)) {
            uint32_t sseq = ((uint32_t)tcp[4] << 24) | ((uint32_t)tcp[5] << 16) |
                            ((uint32_t)tcp[6] << 8) | tcp[7];
            ack = sseq + 1;
            got_synack = 1;
            break;
        }
        if (r_sport == port && r_dport == sport && (flags & TCP_FLAG_RST)) return -4;
    }
    if (!got_synack) return -5;

    /* 2. Complete 3-way handshake with ACK */
    tcp_send_seg(dst_ip, sport, port, seq, ack, TCP_FLAG_ACK, 0, 0);

    /* 3. Send HTTP/1.0 GET request with real Host: header */
    char req[256];
    int rp = 0;
    const char *p1 = "GET ";
    while (*p1) req[rp++] = *p1++;
    while (*path && rp < 110) req[rp++] = *path++;
    const char *p2 = " HTTP/1.0\r\nHost: ";
    while (*p2 && rp < 140) req[rp++] = *p2++;
    const char *hh = (host_hdr && host_hdr[0]) ? host_hdr : "moonos";
    while (*hh && rp < 200) req[rp++] = *hh++;
    const char *p3 = "\r\nUser-Agent: MOON-OS/32\r\nConnection: close\r\n\r\n";
    while (*p3 && rp < 254) req[rp++] = *p3++;
    req[rp] = 0;
    tcp_send_seg(dst_ip, sport, port, seq, ack, TCP_FLAG_PSH | TCP_FLAG_ACK, (const uint8_t *)req, (uint16_t)rp);
    seq += (uint32_t)rp;

    /* 4. Collect response payload until FIN or idle timeout */
    static char raw[2048];
    int rlen = 0;
    int idle = 0;
    while (idle < 3000000 && rlen < 2040) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n < 54) { idle++; continue; }
        if (rx[12] != 0x08 || rx[13] != 0x00 || rx[23] != 6) continue;
        uint8_t ihl = (uint8_t)((rx[14] & 0x0F) * 4);
        uint16_t ip_tot = (uint16_t)((rx[16] << 8) | rx[17]);
        uint8_t *tcp = rx + 14 + ihl;
        uint16_t r_sport = (uint16_t)((tcp[0] << 8) | tcp[1]);
        uint16_t r_dport = (uint16_t)((tcp[2] << 8) | tcp[3]);
        if (r_sport != port || r_dport != sport) continue;
        uint8_t thl = (uint8_t)(((tcp[12] >> 4) & 0x0F) * 4);
        uint8_t flags = tcp[13];
        int dlen = (int)ip_tot - (int)ihl - (int)thl;
        if (dlen > 0) {
            uint8_t *data = tcp + thl;
            for (int i = 0; i < dlen && rlen < 2040; i++) raw[rlen++] = (char)data[i];
            ack += (uint32_t)dlen;
            tcp_send_seg(dst_ip, sport, port, seq, ack, TCP_FLAG_ACK, 0, 0);
            idle = 0;
        }
        if (flags & TCP_FLAG_FIN) {
            ack++;
            tcp_send_seg(dst_ip, sport, port, seq, ack, TCP_FLAG_FIN | TCP_FLAG_ACK, 0, 0);
            break;
        }
        if (flags & TCP_FLAG_RST) break;
    }
    raw[rlen] = 0;
    if (rlen <= 0) return -6;

    /* Extract status line (first line) */
    int sp = 0;
    for (int i = 0; i < rlen && raw[i] != '\r' && raw[i] != '\n' && sp < 46; i++) {
        g_http_status[sp++] = raw[i];
    }
    g_http_status[sp] = 0;

    /* Extract real HTTP status code + Location/Content-Type/Server headers */
    g_http_code = 0;
    g_http_location[0] = 0;
    g_http_ctype[0] = 0;
    g_http_server[0] = 0;
    for (int i = 0; i + 11 < sp; i++) {
        if (g_http_status[i] == ' ') {
            g_http_code = (int)q_http_parse_status(
                (unsigned char)g_http_status[i + 1],
                (unsigned char)g_http_status[i + 2],
                (unsigned char)g_http_status[i + 3]);
            break;
        }
    }
    for (int i = 0; i + 3 < rlen; i++) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') break;
        if (i > 0 && raw[i - 1] != '\n') continue;
        /* Case-insensitive prefix match for Location:, Content-Type:, Server: */
        if (http_hdr_match(raw + i, rlen - i, "Location:")) {
            http_hdr_copy(raw + i + 9, rlen - i - 9, g_http_location, sizeof(g_http_location));
        } else if (http_hdr_match(raw + i, rlen - i, "Content-Type:")) {
            http_hdr_copy(raw + i + 13, rlen - i - 13, g_http_ctype, sizeof(g_http_ctype));
        } else if (http_hdr_match(raw + i, rlen - i, "Server:")) {
            http_hdr_copy(raw + i + 7, rlen - i - 7, g_http_server, sizeof(g_http_server));
        }
    }

    http_strip_html(raw, rlen, g_http_body, sizeof(g_http_body));
    if (q_http_is_redirect(g_http_code) || !g_http_body[0]) {
        int bp = 0;
        const char *hdr = "REAL HTTP RESPONSE HEADERS:\n";
        while (*hdr && bp < 980) g_http_body[bp++] = *hdr++;
        if (g_http_location[0]) {
            const char *l1 = "Location: ";
            while (*l1 && bp < 980) g_http_body[bp++] = *l1++;
            for (int k = 0; g_http_location[k] && bp < 980; k++) g_http_body[bp++] = g_http_location[k];
            if (bp < 980) g_http_body[bp++] = '\n';
        }
        if (g_http_ctype[0]) {
            const char *c1 = "Type: ";
            while (*c1 && bp < 980) g_http_body[bp++] = *c1++;
            for (int k = 0; g_http_ctype[k] && bp < 980; k++) g_http_body[bp++] = g_http_ctype[k];
            if (bp < 980) g_http_body[bp++] = '\n';
        }
        if (g_http_server[0]) {
            const char *s1 = "Server: ";
            while (*s1 && bp < 980) g_http_body[bp++] = *s1++;
            for (int k = 0; g_http_server[k] && bp < 980; k++) g_http_body[bp++] = g_http_server[k];
            if (bp < 980) g_http_body[bp++] = '\n';
        }
        if (g_http_location[0] == 'h' && g_http_location[1] == 't' && g_http_location[2] == 't' &&
            g_http_location[3] == 'p' && g_http_location[4] == 's' && g_http_location[5] == ':') {
            const char *t1 = "\n[HTTPS/TLS 1.3 REQUIRED]\nHKDF-SHA256 + X25519 + ChaCha20: READY\nNext: TLS 1.3 handshake + X.509";
            while (*t1 && bp < 1015) g_http_body[bp++] = *t1++;
        }
        g_http_body[bp] = 0;
    }
    g_http_bytes = rlen;
    g_http_ok = 1;
    return rlen;
}

static int tcp_http_get(const uint8_t dst_ip[4], uint16_t port, const char *path) {
    return tcp_http_get_host(dst_ip, port, path, "moonos");
}

#endif
