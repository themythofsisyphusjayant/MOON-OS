/* Bare-metal Intel e1000e (82574L / 8086:10D3) Ethernet driver + ARP/IPv4/ICMP/UDP.
 * Zero libc, polled DMA descriptor rings allocated from the UEFI Qasida heap.
 * Works directly with QEMU `-nic user,model=e1000e` (guest 10.0.2.15 -> gw 10.0.2.2).
 */
#ifndef MOONOS_NET_H
#define MOONOS_NET_H

#include <stdint.h>

#define E1000_REG_CTRL  0x0000
#define E1000_REG_STAT  0x0008
#define E1000_REG_IMC   0x00D8
#define E1000_REG_ICR   0x00C0
#define E1000_REG_RCTL  0x0100
#define E1000_REG_TCTL  0x0400
#define E1000_REG_TIPG  0x0410
#define E1000_REG_RDBAL 0x2800
#define E1000_REG_RDBAH 0x2804
#define E1000_REG_RDLEN 0x2808
#define E1000_REG_RDH   0x2810
#define E1000_REG_RDT   0x2818
#define E1000_REG_TDBAL 0x3800
#define E1000_REG_TDBAH 0x3804
#define E1000_REG_TDLEN 0x3808
#define E1000_REG_TDH   0x3810
#define E1000_REG_TDT   0x3818
#define E1000_REG_RAL0  0x5400
#define E1000_REG_RAH0  0x5404

#define E1000_NUM_RX 16
#define E1000_NUM_TX 16

typedef struct __attribute__((packed)) {
    uint64_t addr;
    uint16_t length;
    uint16_t csum;
    uint8_t  status;
    uint8_t  errors;
    uint16_t special;
} E1000RxDesc;

typedef struct __attribute__((packed)) {
    uint64_t addr;
    uint16_t length;
    uint8_t  cso;
    uint8_t  cmd;
    uint8_t  status;
    uint8_t  css;
    uint16_t special;
} E1000TxDesc;

static volatile uint8_t *g_nic_mmio = 0;
static int g_nic_ready = 0;
static uint8_t g_mac[6];
static uint8_t g_my_ip[4] = {10, 0, 2, 15};
static uint8_t g_gw_ip[4] = {10, 0, 2, 2};
static uint8_t g_gw_mac[6];
static int g_arp_resolved = 0;

static volatile E1000RxDesc *g_rx_ring = 0;
static volatile E1000TxDesc *g_tx_ring = 0;
static uint8_t *g_rx_bufs = 0;
static uint8_t *g_tx_bufs = 0;
static uint32_t g_rx_cur = 0, g_tx_cur = 0;
static uint32_t g_net_tx_pkts = 0, g_net_rx_pkts = 0;
static uint16_t g_ping_seq = 1;
static int g_last_ping_ok = 0;
static uint32_t g_last_ping_ms = 0;
static uint8_t g_last_ping_ip[4] = {10, 0, 2, 2};

static inline uint32_t nic_r32(uint32_t reg) {
    return *(volatile uint32_t *)(g_nic_mmio + reg);
}
static inline void nic_w32(uint32_t reg, uint32_t val) {
    *(volatile uint32_t *)(g_nic_mmio + reg) = val;
}
static inline uint16_t net_be16(uint16_t x) {
    return (uint16_t)((x << 8) | (x >> 8));
}
static uint16_t net_ip_csum(const uint8_t *buf, int len) {
    uint32_t sum = 0;
    for (int i = 0; i + 1 < len; i += 2) {
        sum += ((uint32_t)buf[i] << 8) | buf[i + 1];
    }
    if (len & 1) sum += ((uint32_t)buf[len - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)(~sum);
}

static int e1000e_init(uint64_t dma_raw_ptr) {
    g_nic_ready = 0;
    uint64_t bar = 0;
    for (int i = 0; i < g_pci_count; i++) {
        PciDevInfo *d = &g_pci_devs[i];
        if (d->cls == 0x02 && d->sub == 0x00 && d->vendor == 0x8086) {
            uint32_t cmd = pci_read32(d->bus, d->dev, d->fn, 0x04);
            pci_write32(d->bus, d->dev, d->fn, 0x04, cmd | 0x06); /* Mem + BusMaster */
            bar = (uint64_t)(d->bar0 & 0xFFFFFFF0U);
            if ((d->bar0 & 0x6) == 0x4) {
                uint32_t hi = pci_read32(d->bus, d->dev, d->fn, 0x14);
                bar |= ((uint64_t)hi << 32);
            }
            break;
        }
    }
    if (!bar) return -1;

    g_nic_mmio = (volatile uint8_t *)(uintptr_t)bar;
    /* Reset device */
    nic_w32(E1000_REG_IMC, 0xFFFFFFFFU);
    nic_w32(E1000_REG_CTRL, nic_r32(E1000_REG_CTRL) | (1U << 26));
    for (volatile int i = 0; i < 200000; i++) {}
    nic_w32(E1000_REG_IMC, 0xFFFFFFFFU);
    (void)nic_r32(E1000_REG_ICR);

    /* Link up */
    uint32_t ctrl = nic_r32(E1000_REG_CTRL);
    ctrl |= (1U << 6) | (1U << 5); /* SLU | ASDE */
    ctrl &= ~(1U << 31); /* clear PHY_RST */
    nic_w32(E1000_REG_CTRL, ctrl);

    /* Read MAC from RAL0/RAH0 */
    uint32_t ral = nic_r32(E1000_REG_RAL0);
    uint32_t rah = nic_r32(E1000_REG_RAH0);
    g_mac[0] = (uint8_t)(ral & 0xFF);
    g_mac[1] = (uint8_t)((ral >> 8) & 0xFF);
    g_mac[2] = (uint8_t)((ral >> 16) & 0xFF);
    g_mac[3] = (uint8_t)((ral >> 24) & 0xFF);
    g_mac[4] = (uint8_t)(rah & 0xFF);
    g_mac[5] = (uint8_t)((rah >> 8) & 0xFF);

    /* Lay out 4 KB aligned DMA rings + 2 KB packet buffers */
    uint64_t base = align_up(dma_raw_ptr, 4096);
    g_rx_ring = (volatile E1000RxDesc *)(uintptr_t)base;
    g_tx_ring = (volatile E1000TxDesc *)(uintptr_t)(base + 0x1000);
    g_rx_bufs = (uint8_t *)(uintptr_t)(base + 0x2000); /* 16 * 2048 = 32 KB */
    g_tx_bufs = (uint8_t *)(uintptr_t)(base + 0xA000); /* 16 * 2048 = 32 KB */
    for (int i = 0; i < 0x12000; i++) ((uint8_t *)(uintptr_t)base)[i] = 0;

    for (int i = 0; i < E1000_NUM_RX; i++) {
        g_rx_ring[i].addr = (uint64_t)(uintptr_t)(g_rx_bufs + i * 2048);
        g_rx_ring[i].status = 0;
    }
    for (int i = 0; i < E1000_NUM_TX; i++) {
        g_tx_ring[i].addr = (uint64_t)(uintptr_t)(g_tx_bufs + i * 2048);
        g_tx_ring[i].status = 1; /* DD */
    }
    g_rx_cur = 0;
    g_tx_cur = 0;

    /* Program RX ring */
    uint64_t rpa = (uint64_t)(uintptr_t)g_rx_ring;
    nic_w32(E1000_REG_RDBAL, (uint32_t)(rpa & 0xFFFFFFFFULL));
    nic_w32(E1000_REG_RDBAH, (uint32_t)(rpa >> 32));
    nic_w32(E1000_REG_RDLEN, E1000_NUM_RX * sizeof(E1000RxDesc));
    nic_w32(E1000_REG_RDH, 0);
    nic_w32(E1000_REG_RDT, E1000_NUM_RX - 1);
    nic_w32(E1000_REG_RCTL, (1U << 1) | (1U << 3) | (1U << 4) | (1U << 15) | (1U << 26)); /* EN|UPE|MPE|BAM|SECRC */

    /* Program TX ring */
    uint64_t tpa = (uint64_t)(uintptr_t)g_tx_ring;
    nic_w32(E1000_REG_TDBAL, (uint32_t)(tpa & 0xFFFFFFFFULL));
    nic_w32(E1000_REG_TDBAH, (uint32_t)(tpa >> 32));
    nic_w32(E1000_REG_TDLEN, E1000_NUM_TX * sizeof(E1000TxDesc));
    nic_w32(E1000_REG_TDH, 0);
    nic_w32(E1000_REG_TDT, 0);
    nic_w32(E1000_REG_TIPG, 0x0060200AU);
    nic_w32(E1000_REG_TCTL, (1U << 1) | (1U << 3) | (0x10U << 4) | (0x40U << 12)); /* EN|PSP|CT|COLD */

    g_nic_ready = 1;
    return 0;
}

static int net_tx_frame(const uint8_t *frame, uint16_t len) {
    if (!g_nic_ready || len > 1518) return -1;
    uint32_t idx = g_tx_cur;
    uint8_t *buf = g_tx_bufs + idx * 2048;
    for (uint16_t i = 0; i < len; i++) buf[i] = frame[i];
    if (len < 60) {
        for (uint16_t i = len; i < 60; i++) buf[i] = 0;
        len = 60;
    }
    g_tx_ring[idx].length = len;
    g_tx_ring[idx].cmd = (1U << 0) | (1U << 1) | (1U << 3); /* EOP|IFCS|RS */
    g_tx_ring[idx].status = 0;
    __asm__ volatile("mfence" ::: "memory");
    g_tx_cur = (idx + 1) % E1000_NUM_TX;
    nic_w32(E1000_REG_TDT, g_tx_cur);
    for (int t = 0; t < 2000000; t++) {
        if (g_tx_ring[idx].status & 1) {
            g_net_tx_pkts++;
            return 0;
        }
    }
    return -2;
}

static int net_rx_frame(uint8_t *out, uint16_t max_len) {
    if (!g_nic_ready) return 0;
    volatile E1000RxDesc *d = &g_rx_ring[g_rx_cur];
    if (!(d->status & 1)) return 0;
    uint16_t len = d->length;
    if (len > max_len) len = max_len;
    uint8_t *src = g_rx_bufs + g_rx_cur * 2048;
    for (uint16_t i = 0; i < len; i++) out[i] = src[i];
    d->status = 0;
    uint32_t old = g_rx_cur;
    g_rx_cur = (g_rx_cur + 1) % E1000_NUM_RX;
    nic_w32(E1000_REG_RDT, old);
    g_net_rx_pkts++;
    return (int)len;
}

static void net_send_arp(const uint8_t target_ip[4]) {
    uint8_t pkt[42];
    for (int i = 0; i < 6; i++) pkt[i] = 0xFF; /* broadcast */
    for (int i = 0; i < 6; i++) pkt[6 + i] = g_mac[i];
    pkt[12] = 0x08; pkt[13] = 0x06; /* ARP */
    pkt[14] = 0x00; pkt[15] = 0x01; /* Ethernet */
    pkt[16] = 0x08; pkt[17] = 0x00; /* IPv4 */
    pkt[18] = 6; pkt[19] = 4;
    pkt[20] = 0x00; pkt[21] = 0x01; /* Request */
    for (int i = 0; i < 6; i++) pkt[22 + i] = g_mac[i];
    for (int i = 0; i < 4; i++) pkt[28 + i] = g_my_ip[i];
    for (int i = 0; i < 6; i++) pkt[32 + i] = 0;
    for (int i = 0; i < 4; i++) pkt[38 + i] = target_ip[i];
    net_tx_frame(pkt, 42);
}

static int net_resolve_arp(const uint8_t target_ip[4]) {
    if (!g_nic_ready) return -1;
    net_send_arp(target_ip);
    static uint8_t rx[1600];
    for (int t = 0; t < 2000000; t++) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 0x08 && rx[13] == 0x06 && rx[20] == 0x00 && rx[21] == 0x02) {
            if (rx[28] == target_ip[0] && rx[29] == target_ip[1] && rx[30] == target_ip[2] && rx[31] == target_ip[3]) {
                for (int i = 0; i < 6; i++) g_gw_mac[i] = rx[22 + i];
                g_arp_resolved = 1;
                return 0;
            }
        }
    }
    return -2;
}

static int net_ping_ip(const uint8_t dst_ip[4]) {
    if (!g_nic_ready) return -1;
    for (int i = 0; i < 4; i++) g_last_ping_ip[i] = dst_ip[i];
    if (!g_arp_resolved) {
        if (net_resolve_arp(g_gw_ip) != 0) return -2;
    }

    uint8_t pkt[74]; /* 14 Eth + 20 IPv4 + 8 ICMP + 32 payload */
    for (int i = 0; i < 6; i++) pkt[i] = g_gw_mac[i];
    for (int i = 0; i < 6; i++) pkt[6 + i] = g_mac[i];
    pkt[12] = 0x08; pkt[13] = 0x00; /* IPv4 */

    uint8_t *ip = pkt + 14;
    ip[0] = 0x45; ip[1] = 0;
    ip[2] = 0; ip[3] = 60; /* 20 + 40 */
    ip[4] = 0; ip[5] = 1;
    ip[6] = 0x40; ip[7] = 0;
    ip[8] = 64; ip[9] = 1; /* ICMP */
    ip[10] = 0; ip[11] = 0;
    for (int i = 0; i < 4; i++) { ip[12 + i] = g_my_ip[i]; ip[16 + i] = dst_ip[i]; }
    uint16_t ipcs = net_ip_csum(ip, 20);
    ip[10] = (uint8_t)(ipcs >> 8); ip[11] = (uint8_t)(ipcs & 0xFF);

    uint8_t *icmp = ip + 20;
    uint16_t seq = g_ping_seq++;
    icmp[0] = 8; icmp[1] = 0; /* Echo request */
    icmp[2] = 0; icmp[3] = 0;
    icmp[4] = 0x4D; icmp[5] = 0x4F; /* ID "MO" */
    icmp[6] = (uint8_t)(seq >> 8); icmp[7] = (uint8_t)(seq & 0xFF);
    for (int i = 0; i < 32; i++) icmp[8 + i] = (uint8_t)('A' + (i % 26));
    uint16_t iccs = net_ip_csum(icmp, 40);
    icmp[2] = (uint8_t)(iccs >> 8); icmp[3] = (uint8_t)(iccs & 0xFF);

    uint64_t t0 = rdtsc();
    if (net_tx_frame(pkt, 74) != 0) return -3;

    static uint8_t rx[1600];
    for (int t = 0; t < 4000000; t++) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n >= 42 && rx[12] == 0x08 && rx[13] == 0x00 && rx[23] == 1) {
            if (rx[34] == 0) { /* Echo Reply */
                uint64_t dt = rdtsc() - t0;
                g_last_ping_ms = (uint32_t)(dt / 2000000ULL);
                if (g_last_ping_ms == 0) g_last_ping_ms = 1;
                g_last_ping_ok = 1;
                return 0;
            }
        }
    }
    g_last_ping_ok = 0;
    return -4;
}

static int net_send_udp(const uint8_t dst_ip[4], uint16_t src_port, uint16_t dst_port, const uint8_t *data, uint16_t dlen) {
    if (!g_nic_ready || dlen > 512) return -1;
    if (!g_arp_resolved) {
        if (net_resolve_arp(g_gw_ip) != 0) return -2;
    }
    static uint8_t pkt[600];
    uint16_t udp_len = (uint16_t)(8 + dlen);
    uint16_t ip_len = (uint16_t)(20 + udp_len);
    for (int i = 0; i < 6; i++) pkt[i] = g_gw_mac[i];
    for (int i = 0; i < 6; i++) pkt[6 + i] = g_mac[i];
    pkt[12] = 0x08; pkt[13] = 0x00;
    uint8_t *ip = pkt + 14;
    ip[0] = 0x45; ip[1] = 0;
    ip[2] = (uint8_t)(ip_len >> 8); ip[3] = (uint8_t)(ip_len & 0xFF);
    ip[4] = 0; ip[5] = 2;
    ip[6] = 0x40; ip[7] = 0;
    ip[8] = 64; ip[9] = 17; /* UDP */
    ip[10] = 0; ip[11] = 0;
    for (int i = 0; i < 4; i++) { ip[12 + i] = g_my_ip[i]; ip[16 + i] = dst_ip[i]; }
    uint16_t c = net_ip_csum(ip, 20);
    ip[10] = (uint8_t)(c >> 8); ip[11] = (uint8_t)(c & 0xFF);
    uint8_t *udp = ip + 20;
    udp[0] = (uint8_t)(src_port >> 8); udp[1] = (uint8_t)(src_port & 0xFF);
    udp[2] = (uint8_t)(dst_port >> 8); udp[3] = (uint8_t)(dst_port & 0xFF);
    udp[4] = (uint8_t)(udp_len >> 8);  udp[5] = (uint8_t)(udp_len & 0xFF);
    udp[6] = 0; udp[7] = 0; /* checksum optional in IPv4 UDP */
    for (uint16_t i = 0; i < dlen; i++) udp[8 + i] = data[i];
    return net_tx_frame(pkt, (uint16_t)(14 + ip_len));
}

#endif
