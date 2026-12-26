/* Bare-metal USB 3.0 xHCI multi-slot host controller driver.
 * Enumerates up to 4 simultaneous USB devices (e.g. HID Boot Keyboard +
 * HID Boot Mouse, and ready for USB Bluetooth HCI dongles):
 *   - PCI enable, HCRST reset, DCBAA, Command/Event rings, ERST, RS=1
 *   - NOOP Command TRB + per-port reset
 *   - ENABLE_SLOT -> ADDRESS_DEVICE -> GET_DESCRIPTOR(Device & Config)
 *   - SET_CONFIGURATION -> CONFIGURE_ENDPOINT (Interrupt-IN) -> SET_PROTOCOL(0)
 *   - Non-blocking xhci_poll_hid(on_char, on_mouse) dispatching live KBD & MOUSE!
 */
#ifndef MOONOS_XHCI_H
#define MOONOS_XHCI_H

#include <stdint.h>

#define XHCI_MAX_DEVS 4

typedef struct {
    uint64_t param;
    uint32_t status;
    uint32_t control;
} XhciTrb;

typedef struct {
    uint64_t base;
    uint32_t size;
    uint32_t rsv;
} XhciErstEntry;

typedef struct {
    int active;
    int ready;
    uint32_t slot_id;
    uint32_t port_id;
    uint32_t speed;
    uint16_t usb_bcd;
    uint8_t  dev_class;
    uint8_t  max_pkt0;
    uint16_t vid;
    uint16_t pid;
    uint8_t  cfg_val;
    uint8_t  if_class;
    uint8_t  if_proto; /* 1=Boot KBD, 2=Boot MOUSE */
    uint8_t  ep_addr;
    uint16_t ep_maxpkt;
    uint32_t dci;
    int desc_ok, cfg_ok, setcfg_ok, intep_ok, setproto_ok;
    uint32_t events;
    uint64_t devctx;
    uint64_t ep0ring;
    uint64_t intrng;
    uint64_t intbuf;
    uint32_t ep0_idx;
    uint32_t int_idx;
    uint32_t int_cyc;
    uint8_t  prev_keys[6];
} XhciDev;

static XhciDev g_xhci_devs[XHCI_MAX_DEVS];
static int g_xhci_dev_count = 0;

static int g_xhci_ready = 0;
static int g_xhci_noop_ok = 0;
static uint32_t g_xhci_version = 0;
static uint32_t g_xhci_max_slots = 0;
static uint32_t g_xhci_max_ports = 0;
static uint32_t g_xhci_connected = 0;

/* Aggregate / primary-slot convenience globals */
static uint32_t g_xhci_slot_id = 0;
static int g_xhci_addr_ok = 0;
static int g_xhci_desc_ok = 0;
static int g_xhci_cfg_ok = 0;
static int g_xhci_setcfg_ok = 0;
static int g_xhci_intep_ok = 0;
static int g_xhci_setproto_ok = 0;
static int g_xhci_hid_ready = 0;
static int g_xhci_kbd_ready = 0;
static int g_xhci_mouse_ready = 0;
static uint32_t g_xhci_port_id = 0;
static uint32_t g_xhci_port_speed = 0;
static uint16_t g_xhci_vid = 0;
static uint16_t g_xhci_pid = 0;
static uint8_t  g_xhci_if_class = 0;
static uint8_t  g_xhci_if_proto = 0;
static uint8_t  g_xhci_ep_addr = 0;
static uint32_t g_xhci_hid_events = 0;
static uint32_t g_xhci_kbd_events = 0;
static uint32_t g_xhci_mouse_events = 0;

static uint64_t g_xhci_evtr_rt = 0;
static uint64_t g_xhci_ir0_rt = 0;
static uint64_t g_xhci_db_rt = 0;
static uint32_t g_xhci_ev_idx_rt = 0;
static uint32_t g_xhci_ev_cyc_rt = 1;

static inline uint32_t xhci_r32(uint64_t addr) {
    return *(volatile uint32_t *)(uintptr_t)addr;
}
static inline void xhci_w32(uint64_t addr, uint32_t val) {
    *(volatile uint32_t *)(uintptr_t)addr = val;
}
static inline void xhci_w64(uint64_t addr, uint64_t val) {
    *(volatile uint32_t *)(uintptr_t)addr = (uint32_t)(val & 0xFFFFFFFFULL);
    *(volatile uint32_t *)(uintptr_t)(addr + 4) = (uint32_t)(val >> 32);
}

static void xhci_zero(uint64_t addr, uint32_t nbytes) {
    uint8_t *p = (uint8_t *)(uintptr_t)addr;
    for (uint32_t i = 0; i < nbytes; i++) p[i] = 0;
}

static void xhci_arm_dev_trb(XhciDev *d) {
    XhciTrb *ir = (XhciTrb *)(uintptr_t)d->intrng;
    uint32_t idx = d->int_idx;
    uint32_t maxp = d->ep_maxpkt ? d->ep_maxpkt : 8U;
    if (maxp > 64U) maxp = 64U;
    ir[idx].param   = d->intbuf;
    ir[idx].status  = maxp;
    ir[idx].control = (1U << 10) | (1U << 5) | (1U << 2) | (d->int_cyc & 1U); /* NORMAL, IOC, ISP */
    d->int_idx++;
    if (d->int_idx >= 60) {
        ir[60].param   = d->intrng;
        ir[60].status  = 0;
        ir[60].control = (6U << 10) | (1U << 1) | (d->int_cyc & 1U); /* LINK, TC=1 */
        d->int_idx = 0;
        d->int_cyc ^= 1U;
    }
    __asm__ volatile("mfence" ::: "memory");
    xhci_w32(g_xhci_db_rt + d->slot_id * 4U, d->dci);
}

static int xhci_wait_event_type(uint32_t want_type, uint32_t *out_cc, uint32_t *out_slot, int max_loops) {
    volatile XhciTrb *er = (volatile XhciTrb *)(uintptr_t)g_xhci_evtr_rt;
    for (int t = 0; t < max_loops; t++) {
        uint32_t ctrl = er[g_xhci_ev_idx_rt].control;
        if ((ctrl & 1U) == (g_xhci_ev_cyc_rt & 1U)) {
            uint32_t trb_type = (ctrl >> 10) & 0x3FU;
            uint32_t cc       = (er[g_xhci_ev_idx_rt].status >> 24) & 0xFFU;
            uint32_t sid      = (ctrl >> 24) & 0xFFU;
            g_xhci_ev_idx_rt++;
            if (g_xhci_ev_idx_rt >= 64) {
                g_xhci_ev_idx_rt = 0;
                g_xhci_ev_cyc_rt ^= 1U;
            }
            xhci_w64(g_xhci_ir0_rt + 0x18,
                     (g_xhci_evtr_rt + (uint64_t)g_xhci_ev_idx_rt * sizeof(XhciTrb)) | (1ULL << 3));
            if (trb_type == want_type) {
                if (out_cc) *out_cc = cc;
                if (out_slot) *out_slot = sid;
                return 0;
            }
        }
    }
    return -1;
}

static char xhci_hid_usage_to_ascii(uint8_t u, int shift) {
    if (u >= 0x04 && u <= 0x1D) {
        char base = shift ? 'A' : 'a';
        return (char)(base + (u - 0x04));
    }
    static const char dig_n[] = "1234567890";
    static const char dig_s[] = "!@#$%^&*()";
    if (u >= 0x1E && u <= 0x27) return shift ? dig_s[u - 0x1E] : dig_n[u - 0x1E];
    switch (u) {
        case 0x28: return '\n';
        case 0x2A: return '\b';
        case 0x2C: return ' ';
        case 0x2D: return shift ? '_' : '-';
        case 0x2E: return shift ? '+' : '=';
        case 0x33: return shift ? ':' : ';';
        case 0x34: return shift ? '"' : '\'';
        case 0x36: return shift ? '<' : ',';
        case 0x37: return shift ? '>' : '.';
        case 0x38: return shift ? '?' : '/';
        default:   return 0;
    }
}

/* Non-blocking USB xHCI HID poller: dispatches live KBD & MOUSE reports. */
static void xhci_poll_hid(void (*on_char)(char), void (*on_mouse)(int dx, int dy, int btn)) {
    if (!g_xhci_hid_ready || !g_xhci_evtr_rt) return;
    volatile XhciTrb *er = (volatile XhciTrb *)(uintptr_t)g_xhci_evtr_rt;
    for (int guard = 0; guard < 32; guard++) {
        uint32_t ctrl = er[g_xhci_ev_idx_rt].control;
        if ((ctrl & 1U) != (g_xhci_ev_cyc_rt & 1U)) break;
        uint32_t trb_type  = (ctrl >> 10) & 0x3FU;
        uint32_t ep_id     = (ctrl >> 16) & 0x1FU;
        uint32_t slot_id   = (ctrl >> 24) & 0xFFU;
        uint32_t comp_code = (er[g_xhci_ev_idx_rt].status >> 24) & 0xFFU;

        g_xhci_ev_idx_rt++;
        if (g_xhci_ev_idx_rt >= 64) {
            g_xhci_ev_idx_rt = 0;
            g_xhci_ev_cyc_rt ^= 1U;
        }
        xhci_w64(g_xhci_ir0_rt + 0x18,
                 (g_xhci_evtr_rt + (uint64_t)g_xhci_ev_idx_rt * sizeof(XhciTrb)) | (1ULL << 3));

        if (trb_type != 32) continue;
        for (int k = 0; k < g_xhci_dev_count; k++) {
            XhciDev *d = &g_xhci_devs[k];
            if (!d->ready || d->slot_id != slot_id || d->dci != ep_id) continue;
            if (comp_code == 1 || comp_code == 13) {
                const uint8_t *rep = (const uint8_t *)(uintptr_t)d->intbuf;
                d->events++;
                g_xhci_hid_events++;
                if (d->if_proto == 1) { /* Boot Keyboard (8 bytes) */
                    g_xhci_kbd_events++;
                    int shift = (rep[0] & 0x22U) != 0;
                    for (int i = 0; i < 6; i++) {
                        uint8_t u = rep[2 + i];
                        if (u == 0) continue;
                        int seen = 0;
                        for (int j = 0; j < 6; j++) if (d->prev_keys[j] == u) { seen = 1; break; }
                        if (!seen && on_char) {
                            char ch = xhci_hid_usage_to_ascii(u, shift);
                            if (ch) on_char(ch);
                        }
                    }
                    for (int i = 0; i < 6; i++) d->prev_keys[i] = rep[2 + i];
                } else if (d->if_proto == 2) { /* Boot Mouse (3-4 bytes) */
                    g_xhci_mouse_events++;
                    int btn = (int)(rep[0] & 0x07U);
                    int dx  = (int)(int8_t)rep[1];
                    int dy  = (int)(int8_t)rep[2]; /* USB HID: +Y = down */
                    if (on_mouse) on_mouse(dx, dy, btn);
                }
            }
            xhci_arm_dev_trb(d);
            break;
        }
    }
}

static int xhci_ep0_xfer(XhciDev *d, uint64_t setup_pkt, int dir_in, uint64_t data_buf, uint32_t data_len) {
    XhciTrb *ep0r = (XhciTrb *)(uintptr_t)d->ep0ring;
    uint32_t trt = (data_len == 0) ? 0U : (dir_in ? 3U : 2U);

    ep0r[d->ep0_idx].param   = setup_pkt;
    ep0r[d->ep0_idx].status  = 8U;
    ep0r[d->ep0_idx].control = (trt << 16) | (2U << 10) | (1U << 6) | 1U;
    d->ep0_idx++;

    if (data_len > 0) {
        ep0r[d->ep0_idx].param   = data_buf;
        ep0r[d->ep0_idx].status  = data_len;
        ep0r[d->ep0_idx].control = ((dir_in ? 1U : 0U) << 16) | (3U << 10) | 1U;
        d->ep0_idx++;
    }

    uint32_t stat_dir = (data_len > 0 && dir_in) ? 0U : 1U;
    ep0r[d->ep0_idx].param   = 0;
    ep0r[d->ep0_idx].status  = 0;
    ep0r[d->ep0_idx].control = (stat_dir << 16) | (4U << 10) | (1U << 5) | 1U;
    d->ep0_idx++;

    __asm__ volatile("mfence" ::: "memory");
    xhci_w32(g_xhci_db_rt + d->slot_id * 4U, 1U);

    uint32_t cc = 0;
    if (xhci_wait_event_type(32, &cc, 0, 4000000) != 0) return -1;
    return (cc == 1 || cc == 13) ? 0 : -(int)cc;
}

static int xhci_init(uint64_t dma_raw_ptr) {
    g_xhci_dev_count = 0;
    g_xhci_ready = g_xhci_noop_ok = 0;
    g_xhci_connected = g_xhci_slot_id = 0;
    g_xhci_addr_ok = g_xhci_desc_ok = g_xhci_cfg_ok = 0;
    g_xhci_setcfg_ok = g_xhci_intep_ok = g_xhci_setproto_ok = 0;
    g_xhci_hid_ready = g_xhci_kbd_ready = g_xhci_mouse_ready = 0;
    g_xhci_port_id = g_xhci_port_speed = 0;
    g_xhci_vid = g_xhci_pid = 0;
    g_xhci_if_class = g_xhci_if_proto = g_xhci_ep_addr = 0;
    g_xhci_hid_events = g_xhci_kbd_events = g_xhci_mouse_events = 0;
    for (int k = 0; k < XHCI_MAX_DEVS; k++) {
        uint8_t *p = (uint8_t *)&g_xhci_devs[k];
        for (uint32_t i = 0; i < sizeof(XhciDev); i++) p[i] = 0;
    }
    if (!g_has_xhci || !g_xhci_bar) return -1;

    uint32_t pcmd = pci_read32(g_xhci_bus, g_xhci_dev, g_xhci_fn, 0x04);
    pci_write32(g_xhci_bus, g_xhci_dev, g_xhci_fn, 0x04, pcmd | 0x06);

    uint64_t cap = g_xhci_bar;
    uint32_t cv = xhci_r32(cap);
    uint8_t caplen = (uint8_t)(cv & 0xFF);
    g_xhci_version = (cv >> 16) & 0xFFFF;
    uint32_t hcs1 = xhci_r32(cap + 0x04);
    uint32_t hccp1 = xhci_r32(cap + 0x10);
    uint32_t ctx_sz = (hccp1 & (1U << 2)) ? 64U : 32U;
    uint32_t dboff = xhci_r32(cap + 0x14) & ~0x3U;
    uint32_t rtsoff = xhci_r32(cap + 0x18) & ~0x1FU;
    g_xhci_max_slots = hcs1 & 0xFF;
    g_xhci_max_ports = (hcs1 >> 24) & 0xFF;

    uint64_t op = cap + caplen;
    uint64_t rt = cap + rtsoff;
    uint64_t db = cap + dboff;

    uint32_t cmd = xhci_r32(op + 0x00);
    xhci_w32(op + 0x00, cmd & ~1U);
    for (int t = 0; t < 1000000; t++) if (xhci_r32(op + 0x04) & 1U) break;

    xhci_w32(op + 0x00, 1U << 1); /* HCRST */
    for (int t = 0; t < 2000000; t++) {
        if (!(xhci_r32(op + 0x00) & (1U << 1)) && !(xhci_r32(op + 0x04) & (1U << 11))) break;
    }

    uint32_t use_slots = g_xhci_max_slots > 16 ? 16 : g_xhci_max_slots;
    xhci_w32(op + 0x38, use_slots);

    /* 96 KB aligned DMA layout inside 128 KB arena */
    uint64_t base = align_up(dma_raw_ptr, 4096);
    xhci_zero(base, 0x18000);
    uint64_t dcbaa   = base + 0x0000;
    uint64_t cmdr    = base + 0x1000;
    uint64_t evtr    = base + 0x2000;
    uint64_t erst    = base + 0x3000;
    uint64_t inctx   = base + 0x4000;
    uint64_t cfgctx  = base + 0x5000;
    uint64_t descbuf = base + 0x6000;
    uint64_t cfgbuf  = base + 0x7000;

    xhci_w64(op + 0x30, dcbaa);
    xhci_w64(op + 0x18, cmdr | 1ULL);

    XhciErstEntry *ee = (XhciErstEntry *)(uintptr_t)erst;
    ee[0].base = evtr;
    ee[0].size = 64;
    ee[0].rsv = 0;
    uint64_t ir0 = rt + 0x20;
    xhci_w32(ir0 + 0x08, 1);
    xhci_w64(ir0 + 0x18, evtr | 8ULL);
    xhci_w64(ir0 + 0x10, erst);

    g_xhci_evtr_rt = evtr;
    g_xhci_ir0_rt  = ir0;
    g_xhci_db_rt   = db;
    g_xhci_ev_idx_rt = 0;
    g_xhci_ev_cyc_rt = 1;

    xhci_w32(op + 0x00, 1U); /* RS = 1 */
    for (int t = 0; t < 1000000; t++) if (!(xhci_r32(op + 0x04) & 1U)) break;
    g_xhci_ready = 1;

    XhciTrb *cr = (XhciTrb *)(uintptr_t)cmdr;
    uint32_t cr_idx = 0;

    /* 1. NOOP Command TRB */
    cr[cr_idx].param = 0; cr[cr_idx].status = 0; cr[cr_idx].control = (23U << 10) | 1U;
    cr_idx++;
    __asm__ volatile("mfence" ::: "memory");
    xhci_w32(db, 0);
    uint32_t cc = 0;
    if (xhci_wait_event_type(33, &cc, 0, 2000000) == 0 && cc == 1) g_xhci_noop_ok = 1;
    if (!g_xhci_noop_ok) return 0;

    /* 2. Discover & enumerate up to XHCI_MAX_DEVS connected root hub ports */
    uint32_t ports[XHCI_MAX_DEVS];
    uint32_t speeds[XHCI_MAX_DEVS];
    int nfound = 0;
    for (uint32_t p = 0; p < g_xhci_max_ports; p++) {
        uint64_t preg = op + 0x400 + p * 0x10;
        uint32_t portsc = xhci_r32(preg);
        if (portsc & 1U) {
            g_xhci_connected++;
            if (nfound < XHCI_MAX_DEVS) {
                if (!(portsc & 2U)) {
                    xhci_w32(preg, (portsc & 0x0E000200U) | (1U << 4) | (1U << 9));
                    for (int t = 0; t < 4000000; t++) {
                        uint32_t ps = xhci_r32(preg);
                        if ((ps & (1U << 21)) || ((ps & 2U) && !(ps & (1U << 4)))) break;
                    }
                    portsc = xhci_r32(preg);
                }
                ports[nfound] = p + 1;
                speeds[nfound] = (portsc >> 10) & 0xFU;
                nfound++;
            }
        }
    }

    for (int k = 0; k < nfound && cr_idx < 50; k++) {
        XhciDev *d = &g_xhci_devs[k];
        uint64_t slot_arena = base + 0x8000ULL + (uint64_t)k * 0x4000ULL;
        d->active  = 1;
        d->port_id = ports[k];
        d->speed   = speeds[k];
        d->devctx  = slot_arena + 0x0000;
        d->ep0ring = slot_arena + 0x1000;
        d->intrng  = slot_arena + 0x2000;
        d->intbuf  = slot_arena + 0x3000;
        d->ep0_idx = 0;
        d->int_idx = 0;
        d->int_cyc = 1;

        /* ENABLE_SLOT */
        cr[cr_idx].param = 0; cr[cr_idx].status = 0; cr[cr_idx].control = (9U << 10) | 1U;
        cr_idx++;
        __asm__ volatile("mfence" ::: "memory");
        xhci_w32(db, 0);
        uint32_t sid = 0;
        if (xhci_wait_event_type(33, &cc, &sid, 2000000) != 0 || cc != 1 || sid == 0) continue;
        d->slot_id = sid;

        /* ADDRESS_DEVICE */
        xhci_zero(inctx, 4096);
        uint32_t max_pkt = (d->speed == 2U) ? 8U : ((d->speed == 4U) ? 512U : 64U);
        ((volatile uint64_t *)(uintptr_t)dcbaa)[sid] = d->devctx;
        uint32_t *icc = (uint32_t *)(uintptr_t)inctx;
        uint32_t *sc  = (uint32_t *)(uintptr_t)(inctx + ctx_sz);
        uint32_t *ep0 = (uint32_t *)(uintptr_t)(inctx + 2U * ctx_sz);
        icc[1] = 0x03U;
        sc[0]  = (d->speed << 20) | (1U << 27);
        sc[1]  = (d->port_id << 16);
        ep0[1] = (3U << 1) | (4U << 3) | (max_pkt << 16);
        ep0[2] = (uint32_t)((d->ep0ring & 0xFFFFFFFFULL) | 1ULL);
        ep0[3] = (uint32_t)(d->ep0ring >> 32);
        ep0[4] = 8U;

        cr[cr_idx].param = inctx; cr[cr_idx].status = 0;
        cr[cr_idx].control = (sid << 24) | (11U << 10) | 1U;
        cr_idx++;
        __asm__ volatile("mfence" ::: "memory");
        xhci_w32(db, 0);
        if (xhci_wait_event_type(33, &cc, 0, 4000000) != 0 || cc != 1) continue;

        /* GET_DESCRIPTOR (Device, 18 B) */
        xhci_zero(descbuf, 64);
        if (xhci_ep0_xfer(d, 0x0012000001000680ULL, 1, descbuf, 18U) == 0) {
            const uint8_t *dbuf = (const uint8_t *)(uintptr_t)descbuf;
            if (dbuf[0] >= 18 && dbuf[1] == 1) {
                d->usb_bcd   = (uint16_t)(dbuf[2] | ((uint16_t)dbuf[3] << 8));
                d->dev_class = dbuf[4];
                d->max_pkt0  = dbuf[7];
                d->vid       = (uint16_t)(dbuf[8] | ((uint16_t)dbuf[9] << 8));
                d->pid       = (uint16_t)(dbuf[10] | ((uint16_t)dbuf[11] << 8));
                d->desc_ok   = 1;
            }
        }
        if (!d->desc_ok) continue;

        /* GET_DESCRIPTOR (Config, 64 B) */
        xhci_zero(cfgbuf, 128);
        if (xhci_ep0_xfer(d, 0x0040000002000680ULL, 1, cfgbuf, 64U) == 0) {
            const uint8_t *c = (const uint8_t *)(uintptr_t)cfgbuf;
            if (c[0] >= 9 && c[1] == 2) {
                uint16_t tot = (uint16_t)(c[2] | ((uint16_t)c[3] << 8));
                if (tot > 64) tot = 64;
                d->cfg_val = c[5];
                uint16_t off = 0;
                while (off + 2 <= tot && c[off] >= 2) {
                    uint8_t dlen = c[off];
                    uint8_t dtype = c[off + 1];
                    if (dtype == 4 && dlen >= 9) {
                        d->if_class = c[off + 5];
                        d->if_proto = c[off + 7];
                    } else if (dtype == 5 && dlen >= 7 && !d->ep_addr) {
                        uint8_t ea = c[off + 2];
                        uint8_t attr = c[off + 3];
                        if ((ea & 0x80U) && ((attr & 3U) == 3U)) {
                            d->ep_addr = ea;
                            d->ep_maxpkt = (uint16_t)(c[off + 4] | ((uint16_t)c[off + 5] << 8));
                        }
                    }
                    off = (uint16_t)(off + dlen);
                }
                d->cfg_ok = 1;
            }
        }

        /* SET_CONFIGURATION */
        if (d->cfg_ok && d->cfg_val > 0) {
            uint64_t pkt = 0x0900ULL | ((uint64_t)d->cfg_val << 16);
            if (xhci_ep0_xfer(d, pkt, 0, 0, 0) == 0) d->setcfg_ok = 1;
        }

        /* CONFIGURE_ENDPOINT (Interrupt-IN) */
        if (d->setcfg_ok && d->ep_addr) {
            uint32_t ep_num = d->ep_addr & 0x0FU;
            d->dci = ep_num * 2U + 1U;
            xhci_zero(cfgctx, 4096);
            uint32_t *cicc = (uint32_t *)(uintptr_t)cfgctx;
            uint32_t *csc  = (uint32_t *)(uintptr_t)(cfgctx + ctx_sz);
            uint32_t *cepc = (uint32_t *)(uintptr_t)(cfgctx + (1U + d->dci) * ctx_sz);
            cicc[1] = (1U << 0) | (1U << d->dci);
            csc[0]  = (d->speed << 20) | (d->dci << 27);
            csc[1]  = (d->port_id << 16);
            uint32_t maxp = d->ep_maxpkt ? d->ep_maxpkt : 8U;
            cepc[0] = (6U << 16); /* safe ~8ms interval */
            cepc[1] = (3U << 1) | (7U << 3) | (maxp << 16); /* Interrupt IN */
            cepc[2] = (uint32_t)((d->intrng & 0xFFFFFFFFULL) | 1ULL);
            cepc[3] = (uint32_t)(d->intrng >> 32);
            cepc[4] = maxp;

            cr[cr_idx].param = cfgctx; cr[cr_idx].status = 0;
            cr[cr_idx].control = (sid << 24) | (12U << 10) | 1U;
            cr_idx++;
            __asm__ volatile("mfence" ::: "memory");
            xhci_w32(db, 0);
            if (xhci_wait_event_type(33, &cc, 0, 4000000) == 0 && cc == 1) d->intep_ok = 1;
        }

        /* SET_PROTOCOL(0=Boot) + arm Interrupt-IN ring for HID KBD (1) or MOUSE (2) */
        if (d->intep_ok && d->if_class == 3 && (d->if_proto == 1 || d->if_proto == 2)) {
            if (xhci_ep0_xfer(d, 0x0000000000000B21ULL, 0, 0, 0) == 0) d->setproto_ok = 1;
            d->ready = 1;
            if (d->if_proto == 1) g_xhci_kbd_ready = 1;
            if (d->if_proto == 2) g_xhci_mouse_ready = 1;
            g_xhci_hid_ready = 1;
            xhci_arm_dev_trb(d);
        }

        if (k == 0) {
            g_xhci_slot_id     = d->slot_id;
            g_xhci_port_id     = d->port_id;
            g_xhci_port_speed  = d->speed;
            g_xhci_addr_ok     = 1;
            g_xhci_desc_ok     = d->desc_ok;
            g_xhci_vid         = d->vid;
            g_xhci_pid         = d->pid;
            g_xhci_cfg_ok      = d->cfg_ok;
            g_xhci_if_class    = d->if_class;
            g_xhci_if_proto    = d->if_proto;
            g_xhci_ep_addr     = d->ep_addr;
            g_xhci_setcfg_ok   = d->setcfg_ok;
            g_xhci_intep_ok    = d->intep_ok;
            g_xhci_setproto_ok = d->setproto_ok;
        }
        g_xhci_dev_count = k + 1;
    }
    return 0;
}

#endif
