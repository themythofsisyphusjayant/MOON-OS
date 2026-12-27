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

static uint16_t g_tcp_sport = 49152;
static char g_http_url[80] = "http://10.0.2.2:8080/";
static char g_http_status[48] = "Ready (type: GET 10.0.2.2 8080 /)";
static char g_http_body[1024];
static int g_http_bytes = 0;
static int g_http_ok = 0;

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

static void http_strip_html(const char *raw, int rlen, char *out, int max_out) {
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
    if (!body_started) start = 0;
    for (int i = start; i < rlen && p + 1 < max_out; i++) {
        char c = raw[i];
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
    const char *p3 = "\r\nUser-Agent: MOON-OS/23\r\nConnection: close\r\n\r\n";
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

    http_strip_html(raw, rlen, g_http_body, sizeof(g_http_body));
    g_http_bytes = rlen;
    g_http_ok = 1;
    return rlen;
}

static int tcp_http_get(const uint8_t dst_ip[4], uint16_t port, const char *path) {
    return tcp_http_get_host(dst_ip, port, path, "moonos");
}

#endif
