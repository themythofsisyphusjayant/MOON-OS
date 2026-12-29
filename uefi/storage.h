/* Bare-metal PCI scanner + AHCI SATA DMA + FAT32 persistent storage driver.
 * Zero libc, works on Intel ICH9 / AMD FCH AHCI controllers & QEMU q35.
 *
 * Automatically scans all SATA ports for a FAT32 volume labeled "MOONDATA"
 * so it NEVER accidentally modifies the EFI boot volume ("MOONOS").
 */
#ifndef MOONOS_STORAGE_H
#define MOONOS_STORAGE_H

#include <stdint.h>

static inline void st_outl(uint16_t port, uint32_t val) {
    __asm__ volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint32_t st_inl(uint16_t port) {
    uint32_t ret;
    __asm__ volatile("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                    ((uint32_t)fn << 8) | (off & 0xFC);
    st_outl(0xCF8, addr);
    return st_inl(0xCFC);
}

static void pci_write32(uint8_t bus, uint8_t dev, uint8_t fn, uint8_t off, uint32_t val) {
    uint32_t addr = 0x80000000U | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                    ((uint32_t)fn << 8) | (off & 0xFC);
    st_outl(0xCF8, addr);
    st_outl(0xCFC, val);
}

/* ---- Discovered PCI inventory ---- */
#define PCI_MAX_DEVS 16
typedef struct {
    uint8_t bus, dev, fn;
    uint16_t vendor, device;
    uint8_t cls, sub, progif;
    uint32_t bar0, bar5;
} PciDevInfo;

static PciDevInfo g_pci_devs[PCI_MAX_DEVS];
static int g_pci_count = 0;
static int g_has_ahci = 0, g_has_nvme = 0, g_has_xhci = 0, g_has_nic = 0, g_has_ac97 = 0;
static uint64_t g_ahci_abar = 0;
static uint8_t g_xhci_bus = 0, g_xhci_dev = 0, g_xhci_fn = 0;
static uint64_t g_xhci_bar = 0;
static uint8_t g_nvme_bus = 0, g_nvme_dev = 0, g_nvme_fn = 0;
static uint64_t g_nvme_bar = 0;
static uint8_t g_ac97_bus = 0, g_ac97_dev = 0, g_ac97_fn = 0;
static uint16_t g_ac97_nam = 0, g_ac97_nabm = 0;

static void pci_scan_all(void) {
    g_pci_count = 0;
    g_has_ahci = g_has_nvme = g_has_xhci = g_has_nic = g_has_ac97 = 0;
    g_ahci_abar = 0;
    g_xhci_bar = 0;
    g_nvme_bar = 0;
    g_ac97_nam = g_ac97_nabm = 0;

    for (int bus = 0; bus < 8; bus++) {
        for (int dev = 0; dev < 32; dev++) {
            uint32_t id0 = pci_read32((uint8_t)bus, (uint8_t)dev, 0, 0x00);
            if ((id0 & 0xFFFF) == 0xFFFF) continue;
            uint8_t hdr = (uint8_t)((pci_read32((uint8_t)bus, (uint8_t)dev, 0, 0x0C) >> 16) & 0xFF);
            int max_fn = (hdr & 0x80) ? 8 : 1;
            for (int fn = 0; fn < max_fn; fn++) {
                uint32_t id = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x00);
                uint16_t vendor = (uint16_t)(id & 0xFFFF);
                if (vendor == 0xFFFF) continue;
                uint16_t device = (uint16_t)(id >> 16);
                uint32_t cl = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x08);
                uint8_t progif = (uint8_t)((cl >> 8) & 0xFF);
                uint8_t sub = (uint8_t)((cl >> 16) & 0xFF);
                uint8_t cls = (uint8_t)((cl >> 24) & 0xFF);
                uint32_t bar0 = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x10);
                uint32_t bar5 = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x24);

                if (g_pci_count < PCI_MAX_DEVS && (cls == 1 || cls == 2 || cls == 3 || cls == 4 || cls == 0x0C)) {
                    PciDevInfo *d = &g_pci_devs[g_pci_count++];
                    d->bus = (uint8_t)bus; d->dev = (uint8_t)dev; d->fn = (uint8_t)fn;
                    d->vendor = vendor; d->device = device;
                    d->cls = cls; d->sub = sub; d->progif = progif;
                    d->bar0 = bar0; d->bar5 = bar5;
                }
                if (cls == 0x01 && sub == 0x06 && progif == 0x01 && !g_has_ahci) {
                    g_has_ahci = 1;
                    g_ahci_abar = (uint64_t)(bar5 & 0xFFFFFFF0U);
                    uint32_t cmd = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04);
                    cmd |= 0x06; /* Enable Memory Space + Bus Master DMA */
                    pci_write32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x04, cmd);
                }
                if (cls == 0x01 && sub == 0x08 && progif == 0x02 && !g_has_nvme) {
                    g_has_nvme = 1;
                    g_nvme_bus = (uint8_t)bus; g_nvme_dev = (uint8_t)dev; g_nvme_fn = (uint8_t)fn;
                    uint64_t b = (uint64_t)(bar0 & 0xFFFFFFF0U);
                    if ((bar0 & 0x6) == 0x4) {
                        uint32_t bar1 = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x14);
                        b |= ((uint64_t)bar1 << 32);
                    }
                    g_nvme_bar = b;
                }
                if (cls == 0x0C && sub == 0x03 && progif == 0x30 && !g_has_xhci) {
                    g_has_xhci = 1;
                    g_xhci_bus = (uint8_t)bus; g_xhci_dev = (uint8_t)dev; g_xhci_fn = (uint8_t)fn;
                    uint64_t b = (uint64_t)(bar0 & 0xFFFFFFF0U);
                    if ((bar0 & 0x6) == 0x4) {
                        uint32_t bar1 = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x14);
                        b |= ((uint64_t)bar1 << 32);
                    }
                    g_xhci_bar = b;
                }
                if (cls == 0x02 && sub == 0x00) g_has_nic = 1;
                if (cls == 0x04 && sub == 0x01 && !g_has_ac97) {
                    g_has_ac97 = 1;
                    g_ac97_bus = (uint8_t)bus; g_ac97_dev = (uint8_t)dev; g_ac97_fn = (uint8_t)fn;
                    uint32_t b1 = pci_read32((uint8_t)bus, (uint8_t)dev, (uint8_t)fn, 0x14);
                    g_ac97_nam = (uint16_t)(bar0 & 0xFFFCU);
                    g_ac97_nabm = (uint16_t)(b1 & 0xFFFCU);
                }
            }
        }
    }
}

/* ---- AHCI Registers ---- */
typedef volatile struct {
    uint32_t clb, clbu;
    uint32_t fb, fbu;
    uint32_t is, ie;
    uint32_t cmd, rsv0;
    uint32_t tfd, sig;
    uint32_t ssts, sctl, serr, sact;
    uint32_t ci, sntf, fbs;
    uint32_t rsv1[11];
    uint32_t vendor[4];
} HbaPort;

typedef volatile struct {
    uint32_t cap, ghc, is, pi, vs;
    uint32_t ccc_ctl, ccc_pts, em_loc, em_ctl, cap2, bohc;
    uint8_t  rsv[0xA0 - 0x2C];
    uint8_t  vendor[0x100 - 0xA0];
    HbaPort  ports[32];
} HbaMem;

typedef struct {
    uint8_t  cfl:5;
    uint8_t  a:1;
    uint8_t  w:1;
    uint8_t  p:1;
    uint8_t  r:1;
    uint8_t  b:1;
    uint8_t  c:1;
    uint8_t  rsv0:1;
    uint8_t  pmp:4;
    uint16_t prdtl;
    volatile uint32_t prdbc;
    uint32_t ctba, ctbau;
    uint32_t rsv1[4];
} HbaCmdHeader;

typedef struct {
    uint32_t dba, dbau, rsv0;
    uint32_t dbc:22;
    uint32_t rsv1:9;
    uint32_t i:1;
} HbaPrdtEntry;

typedef struct {
    uint8_t cfis[64];
    uint8_t acmd[16];
    uint8_t rsv[48];
    HbaPrdtEntry prdt[1];
} HbaCmdTbl;

typedef struct {
    uint8_t fis_type;
    uint8_t pmport:4;
    uint8_t rsv0:3;
    uint8_t c:1;
    uint8_t command;
    uint8_t featurel;
    uint8_t lba0, lba1, lba2, device;
    uint8_t lba3, lba4, lba5, featureh;
    uint8_t countl, counth, icc, control;
    uint8_t rsv1[4];
} FisRegH2D;

static HbaMem *g_abar = 0;
static int g_data_port = -1;
static uint8_t *g_ahci_dma = 0; /* 16 KB aligned workspace: clb, fb, ctba, sector buf */
static uint64_t g_disk_sectors = 0;
static char g_disk_model[44];

/* Active FAT32 geometry for data disk */
static int g_fat_ready = 0;
static uint32_t g_fat_bps = 512;
static uint32_t g_fat_spc = 1;
static uint32_t g_fat_rsvd = 0;
static uint32_t g_fat_nfats = 2;
static uint32_t g_fat_sz = 0;
static uint32_t g_fat_root_clus = 2;
static uint32_t g_fat_lba = 0;
static uint32_t g_data_lba = 0;
static uint32_t g_total_clusters = 0;
static char g_fat_label[16];

static uint64_t align_up(uint64_t v, uint64_t a) {
    return (v + a - 1) & ~(a - 1);
}

static void ahci_stop_port(HbaPort *port) {
    port->cmd &= ~0x0001U; /* ST */
    port->cmd &= ~0x0010U; /* FRE */
    for (int t = 0; t < 1000000; t++) {
        if (!(port->cmd & 0x4000U) && !(port->cmd & 0x8000U)) break;
    }
}

static void ahci_start_port(HbaPort *port) {
    for (int t = 0; t < 1000000; t++) {
        if (!(port->cmd & 0x8000U)) break;
    }
    port->cmd |= 0x0010U; /* FRE */
    port->cmd |= 0x0001U; /* ST */
}

static int ahci_setup_port(int p) {
    HbaPort *port = &g_abar->ports[p];
    ahci_stop_port(port);
    uint64_t clb = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0000);
    uint64_t fb  = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0400);
    uint64_t ct  = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0800);
    for (int i = 0; i < 0x1000; i++) g_ahci_dma[i] = 0;

    port->clb = (uint32_t)(clb & 0xFFFFFFFFULL);
    port->clbu = (uint32_t)(clb >> 32);
    port->fb = (uint32_t)(fb & 0xFFFFFFFFULL);
    port->fbu = (uint32_t)(fb >> 32);
    port->is = 0xFFFFFFFFU;
    port->serr = 0xFFFFFFFFU;

    HbaCmdHeader *hdr = (HbaCmdHeader *)(uintptr_t)clb;
    hdr[0].ctba = (uint32_t)(ct & 0xFFFFFFFFULL);
    hdr[0].ctbau = (uint32_t)(ct >> 32);
    hdr[0].prdtl = 1;
    ahci_start_port(port);
    return 1;
}

static int ahci_rw_sector(int p, uint64_t lba, uint16_t count, void *buf, int is_write) {
    if (!g_abar || p < 0) return -1;
    HbaPort *port = &g_abar->ports[p];
    port->is = 0xFFFFFFFFU;

    for (int t = 0; t < 1000000; t++) {
        if (!(port->tfd & 0x88U)) break;
    }

    uint64_t clb = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0000);
    uint64_t ct  = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0800);
    uint8_t *sec_buf = g_ahci_dma + 0x1000; /* DMA-safe bounce buffer (up to 4 KB) */
    uint32_t bytes = (uint32_t)count * 512U;
    if (bytes > 4096U) return -2;
    if (is_write) {
        const uint8_t *s = (const uint8_t *)buf;
        for (uint32_t i = 0; i < bytes; i++) sec_buf[i] = s[i];
    }

    HbaCmdHeader *hdr = (HbaCmdHeader *)(uintptr_t)clb;
    hdr[0].cfl = sizeof(FisRegH2D) / 4;
    hdr[0].w = is_write ? 1 : 0;
    hdr[0].prdtl = 1;
    hdr[0].prdbc = 0;

    HbaCmdTbl *tbl = (HbaCmdTbl *)(uintptr_t)ct;
    for (int i = 0; i < (int)sizeof(HbaCmdTbl); i++) ((uint8_t *)tbl)[i] = 0;

    uint64_t dma_addr = (uint64_t)(uintptr_t)sec_buf;
    tbl->prdt[0].dba = (uint32_t)(dma_addr & 0xFFFFFFFFULL);
    tbl->prdt[0].dbau = (uint32_t)(dma_addr >> 32);
    tbl->prdt[0].dbc = bytes - 1;
    tbl->prdt[0].i = 1;

    FisRegH2D *fis = (FisRegH2D *)&tbl->cfis[0];
    fis->fis_type = 0x27; /* REG_H2D */
    fis->c = 1;
    fis->command = is_write ? 0x35 : 0x25; /* WRITE/READ DMA EXT */
    fis->lba0 = (uint8_t)(lba & 0xFF);
    fis->lba1 = (uint8_t)((lba >> 8) & 0xFF);
    fis->lba2 = (uint8_t)((lba >> 16) & 0xFF);
    fis->device = 1 << 6; /* LBA mode */
    fis->lba3 = (uint8_t)((lba >> 24) & 0xFF);
    fis->lba4 = (uint8_t)((lba >> 32) & 0xFF);
    fis->lba5 = (uint8_t)((lba >> 40) & 0xFF);
    fis->countl = (uint8_t)(count & 0xFF);
    fis->counth = (uint8_t)((count >> 8) & 0xFF);

    port->ci = 1;
    for (int t = 0; t < 2000000; t++) {
        if (!(port->ci & 1)) break;
        if (port->is & (1U << 30)) return -3; /* Task file error */
    }
    if (port->ci & 1) return -4;

    if (!is_write) {
        uint8_t *d = (uint8_t *)buf;
        for (uint32_t i = 0; i < bytes; i++) d[i] = sec_buf[i];
    } else {
        /* Flush cache ext (0xEA) so real disks & QEMU commit immediately */
        port->is = 0xFFFFFFFFU;
        for (int i = 0; i < 64; i++) tbl->cfis[i] = 0;
        hdr[0].w = 0; hdr[0].prdtl = 0;
        fis->fis_type = 0x27; fis->c = 1; fis->command = 0xEA;
        port->ci = 1;
        for (int t = 0; t < 2000000; t++) {
            if (!(port->ci & 1)) break;
        }
    }
    return 0;
}

static int ahci_identify(int p) {
    if (!g_abar || p < 0) return -1;
    HbaPort *port = &g_abar->ports[p];
    port->is = 0xFFFFFFFFU;
    uint64_t clb = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0000);
    uint64_t ct  = (uint64_t)(uintptr_t)(g_ahci_dma + 0x0800);
    uint8_t *sec = g_ahci_dma + 0x1000;
    for (int i = 0; i < 512; i++) sec[i] = 0;

    HbaCmdHeader *hdr = (HbaCmdHeader *)(uintptr_t)clb;
    hdr[0].cfl = sizeof(FisRegH2D) / 4;
    hdr[0].w = 0;
    hdr[0].prdtl = 1;
    hdr[0].prdbc = 0;

    HbaCmdTbl *tbl = (HbaCmdTbl *)(uintptr_t)ct;
    for (int i = 0; i < (int)sizeof(HbaCmdTbl); i++) ((uint8_t *)tbl)[i] = 0;
    uint64_t dma = (uint64_t)(uintptr_t)sec;
    tbl->prdt[0].dba = (uint32_t)(dma & 0xFFFFFFFFULL);
    tbl->prdt[0].dbau = (uint32_t)(dma >> 32);
    tbl->prdt[0].dbc = 511;
    tbl->prdt[0].i = 1;

    FisRegH2D *fis = (FisRegH2D *)&tbl->cfis[0];
    fis->fis_type = 0x27; fis->c = 1; fis->command = 0xEC; /* IDENTIFY DEVICE */
    port->ci = 1;
    for (int t = 0; t < 2000000; t++) {
        if (!(port->ci & 1)) break;
    }
    if (port->ci & 1) return -2;

    uint16_t *w = (uint16_t *)sec;
    g_disk_sectors = (uint64_t)w[100] | ((uint64_t)w[101] << 16) |
                     ((uint64_t)w[102] << 32) | ((uint64_t)w[103] << 48);
    if (g_disk_sectors == 0) g_disk_sectors = (uint64_t)w[60] | ((uint64_t)w[61] << 16);
    int k = 0;
    for (int i = 27; i <= 46; i++) {
        g_disk_model[k++] = (char)(w[i] >> 8);
        g_disk_model[k++] = (char)(w[i] & 0xFF);
    }
    g_disk_model[k] = 0;
    while (k > 0 && (g_disk_model[k - 1] == ' ' || g_disk_model[k - 1] == 0)) g_disk_model[--k] = 0;
    return 0;
}

static int g_fat_backend = 0; /* 0=none, 1=AHCI, 2=NVMe */
static int (*g_nvme_rw_fn)(uint64_t lba, uint8_t *buf, int is_write) = 0;

static int disk_rw_sector(uint64_t lba, void *buf, int is_write) {
    if (g_fat_backend == 2 && g_nvme_rw_fn) {
        return g_nvme_rw_fn(lba, (uint8_t *)buf, is_write);
    }
    return ahci_rw_sector(g_data_port, lba, 1, buf, is_write);
}

static int fat32_parse_bpb(const uint8_t *bpb, const char *want_label) {
    if (bpb[510] != 0x55 || bpb[511] != 0xAA) return -2;
    uint16_t bps = (uint16_t)(bpb[11] | (bpb[12] << 8));
    uint8_t  spc = bpb[13];
    uint16_t rsvd = (uint16_t)(bpb[14] | (bpb[15] << 8));
    uint8_t  nfats = bpb[16];
    uint32_t fatsz = (uint32_t)bpb[36] | ((uint32_t)bpb[37] << 8) |
                     ((uint32_t)bpb[38] << 16) | ((uint32_t)bpb[39] << 24);
    uint32_t rootc = (uint32_t)bpb[44] | ((uint32_t)bpb[45] << 8) |
                     ((uint32_t)bpb[46] << 16) | ((uint32_t)bpb[47] << 24);
    uint32_t tot32 = (uint32_t)bpb[32] | ((uint32_t)bpb[33] << 8) |
                     ((uint32_t)bpb[34] << 16) | ((uint32_t)bpb[35] << 24);
    if (bps != 512 || spc == 0 || fatsz == 0) return -3;

    char lbl[12];
    for (int i = 0; i < 11; i++) lbl[i] = (char)bpb[71 + i];
    lbl[11] = 0;
    int len = 11;
    while (len > 0 && lbl[len - 1] == ' ') lbl[--len] = 0;

    if (want_label) {
        int match = 1;
        int i = 0;
        while (want_label[i] && lbl[i]) {
            if (want_label[i] != lbl[i]) { match = 0; break; }
            i++;
        }
        if (want_label[i] != 0 || lbl[i] != 0) match = 0;
        if (!match) return -4;
    }

    g_fat_bps = bps;
    g_fat_spc = spc;
    g_fat_rsvd = rsvd;
    g_fat_nfats = nfats;
    g_fat_sz = fatsz;
    g_fat_root_clus = rootc;
    g_fat_lba = rsvd;
    g_data_lba = rsvd + nfats * fatsz;
    g_total_clusters = (tot32 > g_data_lba) ? (tot32 - g_data_lba) / spc : 0;
    for (int i = 0; i < 12; i++) g_fat_label[i] = lbl[i];
    g_fat_ready = 1;
    return 0;
}

static int fat32_mount_port(int p, const char *want_label) {
    static uint8_t bpb[512];
    if (ahci_rw_sector(p, 0, 1, bpb, 0) != 0) return -1;
    int rc = fat32_parse_bpb(bpb, want_label);
    if (rc == 0) g_fat_backend = 1;
    return rc;
}

static int fat32_mount_nvme(const char *want_label) {
    if (!g_nvme_rw_fn) return -1;
    static uint8_t bpb[512];
    if (g_nvme_rw_fn(0, bpb, 0) != 0) return -1;
    int rc = fat32_parse_bpb(bpb, want_label);
    if (rc == 0) g_fat_backend = 2;
    return rc;
}

static uint32_t fat32_clus_to_lba(uint32_t clus) {
    return g_data_lba + (clus - 2) * g_fat_spc;
}

static uint32_t fat32_get_entry(uint32_t clus) {
    static uint8_t sec[512];
    uint32_t off = clus * 4;
    uint32_t lba = g_fat_lba + (off / 512);
    if (disk_rw_sector(lba, sec, 0) != 0) return 0x0FFFFFFF;
    uint32_t idx = off % 512;
    uint32_t val = (uint32_t)sec[idx] | ((uint32_t)sec[idx + 1] << 8) |
                   ((uint32_t)sec[idx + 2] << 16) | ((uint32_t)sec[idx + 3] << 24);
    return val & 0x0FFFFFFF;
}

static int fat32_set_entry(uint32_t clus, uint32_t val) {
    static uint8_t sec[512];
    uint32_t off = clus * 4;
    uint32_t rel = off / 512;
    uint32_t idx = off % 512;
    for (uint32_t f = 0; f < g_fat_nfats; f++) {
        uint32_t lba = g_fat_lba + f * g_fat_sz + rel;
        if (disk_rw_sector(lba, sec, 0) != 0) return -1;
        uint32_t old = (uint32_t)sec[idx] | ((uint32_t)sec[idx + 1] << 8) |
                       ((uint32_t)sec[idx + 2] << 16) | ((uint32_t)sec[idx + 3] << 24);
        uint32_t nw = (old & 0xF0000000U) | (val & 0x0FFFFFFF);
        sec[idx + 0] = (uint8_t)(nw & 0xFF);
        sec[idx + 1] = (uint8_t)((nw >> 8) & 0xFF);
        sec[idx + 2] = (uint8_t)((nw >> 16) & 0xFF);
        sec[idx + 3] = (uint8_t)((nw >> 24) & 0xFF);
        if (disk_rw_sector(lba, sec, 1) != 0) return -2;
    }
    return 0;
}

static uint32_t fat32_alloc_cluster(void) {
    for (uint32_t c = 3; c < g_total_clusters + 2; c++) {
        if (fat32_get_entry(c) == 0) {
            if (fat32_set_entry(c, 0x0FFFFFFF) == 0) return c;
        }
    }
    return 0;
}

static void fat32_make_83(const char *name, char out[11]) {
    for (int i = 0; i < 11; i++) out[i] = ' ';
    int p = 0, i = 0;
    while (name[i] && name[i] != '.' && p < 8) {
        char ch = name[i++];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        out[p++] = ch;
    }
    while (name[i] && name[i] != '.') i++;
    if (name[i] == '.') {
        i++; p = 8;
        while (name[i] && p < 11) {
            char ch = name[i++];
            if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
            out[p++] = ch;
        }
    }
}

static void fat32_decode_83(const uint8_t ent[32], char out[16]) {
    int p = 0;
    for (int i = 0; i < 8; i++) {
        if (ent[i] == ' ') break;
        out[p++] = (char)ent[i];
    }
    if (ent[8] != ' ') {
        out[p++] = '.';
        for (int i = 8; i < 11; i++) {
            if (ent[i] == ' ') break;
            out[p++] = (char)ent[i];
        }
    }
    out[p] = 0;
}

static int fat32_init(uint64_t dma_raw_ptr) {
    g_ahci_dma = (uint8_t *)(uintptr_t)align_up(dma_raw_ptr, 4096);
    g_fat_ready = 0;
    g_data_port = -1;
    if (!g_has_ahci || !g_ahci_abar) return -1;

    g_abar = (HbaMem *)(uintptr_t)g_ahci_abar;
    g_abar->ghc |= (1U << 31); /* AE: AHCI Enable */
    uint32_t pi = g_abar->pi;

    for (int p = 0; p < 32; p++) {
        if (!(pi & (1U << p))) continue;
        uint32_t ssts = g_abar->ports[p].ssts;
        if ((ssts & 0x0FU) != 3 || ((ssts >> 8) & 0x0FU) != 1) continue;
        if (g_abar->ports[p].sig != 0x00000101U) continue; /* SATA drive only */
        ahci_setup_port(p);
        if (fat32_mount_port(p, "MOONDATA") == 0) {
            g_data_port = p;
            ahci_identify(p);
            return 0;
        }
    }
    return -2;
}

static int fat32_read_file(const char *name, char *out_buf, int max_len) {
    if (!g_fat_ready) return -1;
    char target[11];
    fat32_make_83(name, target);
    static uint8_t sec[512];

    uint32_t clus = g_fat_root_clus;
    while (clus >= 2 && clus < 0x0FFFFFF8) {
        uint32_t lba = fat32_clus_to_lba(clus);
        for (uint32_t s = 0; s < g_fat_spc; s++) {
            if (disk_rw_sector(lba + s, sec, 0) != 0) return -2;
            for (int off = 0; off < 512; off += 32) {
                uint8_t *e = &sec[off];
                if (e[0] == 0x00) return -3;
                if (e[0] == 0xE5 || e[11] == 0x0F || (e[11] & 0x18)) continue;
                int match = 1;
                for (int i = 0; i < 11; i++) if ((char)e[i] != target[i]) { match = 0; break; }
                if (!match) continue;

                uint32_t hi = (uint32_t)(e[20] | (e[21] << 8));
                uint32_t lo = (uint32_t)(e[26] | (e[27] << 8));
                uint32_t fclus = (hi << 16) | lo;
                uint32_t fsize = (uint32_t)e[28] | ((uint32_t)e[29] << 8) |
                                 ((uint32_t)e[30] << 16) | ((uint32_t)e[31] << 24);
                if (fsize >= (uint32_t)max_len) fsize = (uint32_t)(max_len - 1);
                uint32_t got = 0;
                while (fclus >= 2 && fclus < 0x0FFFFFF8 && got < fsize) {
                    uint32_t flba = fat32_clus_to_lba(fclus);
                    for (uint32_t fs = 0; fs < g_fat_spc && got < fsize; fs++) {
                        if (disk_rw_sector(flba + fs, sec, 0) != 0) return -4;
                        for (int b = 0; b < 512 && got < fsize; b++) out_buf[got++] = (char)sec[b];
                    }
                    fclus = fat32_get_entry(fclus);
                }
                out_buf[got] = 0;
                return (int)got;
            }
        }
        clus = fat32_get_entry(clus);
    }
    return -3;
}

static void fat32_free_chain(uint32_t start_clus) {
    uint32_t cur = start_clus;
    for (int guard = 0; guard < 1024 && cur >= 2 && cur < 0x0FFFFFF8; guard++) {
        uint32_t nxt = fat32_get_entry(cur);
        fat32_set_entry(cur, 0);
        cur = nxt;
    }
}

static int fat32_write_chain(uint32_t first_clus, const char *data, uint32_t len) {
    static uint8_t dbuf[512];
    uint32_t written = 0;
    uint32_t cur = first_clus;
    for (int guard = 0; guard < 64; guard++) {
        uint32_t lba = fat32_clus_to_lba(cur);
        for (uint32_t s = 0; s < g_fat_spc; s++) {
            for (int i = 0; i < 512; i++) dbuf[i] = 0;
            uint32_t chunk = (len > written) ? (len - written) : 0;
            if (chunk > 512) chunk = 512;
            for (uint32_t i = 0; i < chunk; i++) dbuf[i] = (uint8_t)data[written + i];
            if (disk_rw_sector(lba + s, dbuf, 1) != 0) return -4;
            written += chunk;
            if (written >= len) break;
        }
        if (written >= len) {
            uint32_t tail = fat32_get_entry(cur);
            if (fat32_set_entry(cur, 0x0FFFFFFF) != 0) return -5;
            if (tail >= 2 && tail < 0x0FFFFFF8) fat32_free_chain(tail);
            return 0;
        }
        uint32_t nxt = fat32_get_entry(cur);
        if (nxt < 2 || nxt >= 0x0FFFFFF8) {
            nxt = fat32_alloc_cluster();
            if (nxt < 2) return -6;
            if (fat32_set_entry(cur, nxt) != 0) return -7;
        }
        cur = nxt;
    }
    return -8;
}

static int fat32_write_file(const char *name, const char *data, uint32_t len) {
    if (!g_fat_ready) return -1;
    if (len > 4096) len = 4096; /* multi-sector / multi-cluster up to 4 KiB */
    char target[11];
    fat32_make_83(name, target);
    static uint8_t sec[512];

    uint32_t clus = g_fat_root_clus;
    int free_lba = -1, free_off = -1;
    while (clus >= 2 && clus < 0x0FFFFFF8) {
        uint32_t lba = fat32_clus_to_lba(clus);
        for (uint32_t s = 0; s < g_fat_spc; s++) {
            if (disk_rw_sector(lba + s, sec, 0) != 0) return -2;
            for (int off = 0; off < 512; off += 32) {
                uint8_t *e = &sec[off];
                if (e[0] == 0x00 || e[0] == 0xE5) {
                    if (free_lba < 0) { free_lba = (int)(lba + s); free_off = off; }
                    if (e[0] == 0x00) goto create_new;
                    continue;
                }
                if (e[11] == 0x0F || (e[11] & 0x18)) continue;
                int match = 1;
                for (int i = 0; i < 11; i++) if ((char)e[i] != target[i]) { match = 0; break; }
                if (match) {
                    uint32_t hi = (uint32_t)(e[20] | (e[21] << 8));
                    uint32_t lo = (uint32_t)(e[26] | (e[27] << 8));
                    uint32_t fclus = (hi << 16) | lo;
                    if (fclus < 2) fclus = fat32_alloc_cluster();
                    if (fclus < 2) return -3;
                    int wr = fat32_write_chain(fclus, data, len);
                    if (wr != 0) return wr;
                    if (disk_rw_sector(lba + s, sec, 0) != 0) return -9;
                    e[20] = (uint8_t)((fclus >> 16) & 0xFF);
                    e[21] = (uint8_t)((fclus >> 24) & 0xFF);
                    e[26] = (uint8_t)(fclus & 0xFF);
                    e[27] = (uint8_t)((fclus >> 8) & 0xFF);
                    e[28] = (uint8_t)(len & 0xFF);
                    e[29] = (uint8_t)((len >> 8) & 0xFF);
                    e[30] = (uint8_t)((len >> 16) & 0xFF);
                    e[31] = (uint8_t)((len >> 24) & 0xFF);
                    return disk_rw_sector(lba + s, sec, 1);
                }
            }
        }
        clus = fat32_get_entry(clus);
    }

create_new:
    if (free_lba < 0) return -5;
    uint32_t new_clus = fat32_alloc_cluster();
    if (new_clus < 2) return -6;
    int wr = fat32_write_chain(new_clus, data, len);
    if (wr != 0) return wr;
    if (disk_rw_sector((uint64_t)free_lba, sec, 0) != 0) return -8;
    uint8_t *e = &sec[free_off];
    for (int i = 0; i < 32; i++) e[i] = 0;
    for (int i = 0; i < 11; i++) e[i] = (uint8_t)target[i];
    e[11] = 0x20; /* ARCHIVE */
    e[20] = (uint8_t)((new_clus >> 16) & 0xFF);
    e[21] = (uint8_t)((new_clus >> 24) & 0xFF);
    e[26] = (uint8_t)(new_clus & 0xFF);
    e[27] = (uint8_t)((new_clus >> 8) & 0xFF);
    e[28] = (uint8_t)(len & 0xFF);
    e[29] = (uint8_t)((len >> 8) & 0xFF);
    e[30] = (uint8_t)((len >> 16) & 0xFF);
    e[31] = (uint8_t)((len >> 24) & 0xFF);
    return disk_rw_sector((uint64_t)free_lba, sec, 1);
}

static int fat32_delete_file(const char *name) {
    if (!g_fat_ready) return -1;
    char target[11];
    fat32_make_83(name, target);
    static uint8_t sec[512];
    uint32_t clus = g_fat_root_clus;
    while (clus >= 2 && clus < 0x0FFFFFF8) {
        uint32_t lba = fat32_clus_to_lba(clus);
        for (uint32_t s = 0; s < g_fat_spc; s++) {
            if (disk_rw_sector(lba + s, sec, 0) != 0) return -2;
            for (int off = 0; off < 512; off += 32) {
                uint8_t *e = &sec[off];
                if (e[0] == 0x00) return -3;
                if (e[0] == 0xE5 || e[11] == 0x0F || (e[11] & 0x18)) continue;
                int match = 1;
                for (int i = 0; i < 11; i++) if ((char)e[i] != target[i]) { match = 0; break; }
                if (!match) continue;
                uint32_t hi = (uint32_t)(e[20] | (e[21] << 8));
                uint32_t lo = (uint32_t)(e[26] | (e[27] << 8));
                uint32_t fclus = (hi << 16) | lo;
                e[0] = 0xE5;
                if (disk_rw_sector(lba + s, sec, 1) != 0) return -4;
                if (fclus >= 2 && fclus < 0x0FFFFFF8) fat32_free_chain(fclus);
                return 0;
            }
        }
        clus = fat32_get_entry(clus);
    }
    return -3;
}

typedef struct {
    char name[16];
    uint32_t size;
    uint8_t attr;
} Fat32Entry;

static int fat32_list_root(Fat32Entry *out, int max_entries) {
    if (!g_fat_ready || !out || max_entries <= 0) return 0;
    static uint8_t sec[512];
    int count = 0;
    uint32_t clus = g_fat_root_clus;
    while (clus >= 2 && clus < 0x0FFFFFF8 && count < max_entries) {
        uint32_t lba = fat32_clus_to_lba(clus);
        for (uint32_t s = 0; s < g_fat_spc && count < max_entries; s++) {
            if (disk_rw_sector(lba + s, sec, 0) != 0) return count;
            for (int off = 0; off < 512 && count < max_entries; off += 32) {
                uint8_t *e = &sec[off];
                if (e[0] == 0x00) return count;
                if (e[0] == 0xE5 || e[11] == 0x0F || (e[11] & 0x08)) continue;
                int p = 0;
                for (int i = 0; i < 8 && e[i] != ' '; i++) out[count].name[p++] = (char)e[i];
                if (e[8] != ' ') {
                    out[count].name[p++] = '.';
                    for (int i = 8; i < 11 && e[i] != ' '; i++) out[count].name[p++] = (char)e[i];
                }
                out[count].name[p] = 0;
                out[count].attr = e[11];
                out[count].size = (uint32_t)e[28] | ((uint32_t)e[29] << 8) |
                                  ((uint32_t)e[30] << 16) | ((uint32_t)e[31] << 24);
                count++;
            }
        }
        clus = fat32_get_entry(clus);
    }
    return count;
}

#endif
