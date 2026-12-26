/* Bare-metal NVMe PCIe controller driver.
 *   - PCI enable, controller reset (CC.EN=0 -> CSTS.RDY=0)
 *   - 64-entry Admin Submission Queue (ASQ) & Completion Queue (ACQ)
 *   - Admin IDENTIFY CONTROLLER (opcode 0x06, CNS=1) -> VID, Serial, Model, FW
 *   - Admin IDENTIFY NAMESPACE (opcode 0x06, CNS=0, NSID=1) -> capacity & block size
 *   - Admin CREATE IO CQ (opcode 0x05) & CREATE IO SQ (opcode 0x01) for QID=1
 *   - Live IO READ (opcode 0x02) & IO WRITE (opcode 0x01) on QID=1!
 */
#ifndef MOONOS_NVME_H
#define MOONOS_NVME_H

#include <stdint.h>

typedef struct {
    uint32_t dw[16];
} NvmeSqe;

typedef struct {
    uint32_t dw0;
    uint32_t dw1;
    uint32_t dw2;
    uint32_t dw3;
} NvmeCqe;

static int g_nvme_ready = 0;
static int g_nvme_id_ok = 0;
static int g_nvme_io_ok = 0;
static uint32_t g_nvme_vs_major = 0;
static uint32_t g_nvme_vs_minor = 0;
static uint16_t g_nvme_vid = 0;
static uint32_t g_nvme_nn = 0;
static uint64_t g_nvme_ns_blocks = 0;
static uint32_t g_nvme_block_sz = 512;
static char g_nvme_serial[24];
static char g_nvme_model[44];
static char g_nvme_fw[12];

static uint64_t g_nvme_bar_live = 0;
static uint32_t g_nvme_dstrd = 4;
static uint64_t g_nvme_asq = 0, g_nvme_acq = 0, g_nvme_idb = 0;
static uint64_t g_nvme_iosq = 0, g_nvme_iocq = 0, g_nvme_iobuf = 0;
static uint16_t g_nvme_asq_tail = 0, g_nvme_acq_head = 0, g_nvme_acq_phase = 1;
static uint16_t g_nvme_iosq_tail = 0, g_nvme_iocq_head = 0, g_nvme_iocq_phase = 1;
static uint16_t g_nvme_cid = 1;

static inline uint32_t nvme_r32(uint64_t addr) {
    return *(volatile uint32_t *)(uintptr_t)addr;
}
static inline void nvme_w32(uint64_t addr, uint32_t val) {
    *(volatile uint32_t *)(uintptr_t)addr = val;
}
static inline uint64_t nvme_r64(uint64_t addr) {
    uint64_t lo = *(volatile uint32_t *)(uintptr_t)addr;
    uint64_t hi = *(volatile uint32_t *)(uintptr_t)(addr + 4);
    return lo | (hi << 32);
}
static inline void nvme_w64(uint64_t addr, uint64_t val) {
    *(volatile uint32_t *)(uintptr_t)addr = (uint32_t)(val & 0xFFFFFFFFULL);
    *(volatile uint32_t *)(uintptr_t)(addr + 4) = (uint32_t)(val >> 32);
}

static void nvme_copy_trimmed(char *dst, const uint8_t *src, int len) {
    int end = len;
    while (end > 0 && (src[end - 1] == ' ' || src[end - 1] == 0)) end--;
    int p = 0;
    for (int i = 0; i < end; i++) {
        uint8_t c = src[i];
        dst[p++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    dst[p] = 0;
}

static int nvme_admin_cmd(const NvmeSqe *cmd) {
    volatile NvmeSqe *sq = (volatile NvmeSqe *)(uintptr_t)g_nvme_asq;
    volatile NvmeCqe *cq = (volatile NvmeCqe *)(uintptr_t)g_nvme_acq;
    uint16_t idx = g_nvme_asq_tail;
    for (int i = 0; i < 16; i++) sq[idx].dw[i] = cmd->dw[i];
    sq[idx].dw[0] = (cmd->dw[0] & 0xFFFFU) | ((uint32_t)g_nvme_cid++ << 16);
    g_nvme_asq_tail = (uint16_t)((idx + 1) % 64);

    __asm__ volatile("mfence" ::: "memory");
    nvme_w32(g_nvme_bar_live + 0x1000, g_nvme_asq_tail);

    for (int t = 0; t < 4000000; t++) {
        uint32_t dw3 = cq[g_nvme_acq_head].dw3;
        if (((dw3 >> 16) & 1U) == g_nvme_acq_phase) {
            uint32_t status = (dw3 >> 17) & 0x7FFFU;
            g_nvme_acq_head = (uint16_t)((g_nvme_acq_head + 1) % 64);
            if (g_nvme_acq_head == 0) g_nvme_acq_phase ^= 1U;
            nvme_w32(g_nvme_bar_live + 0x1000 + g_nvme_dstrd, g_nvme_acq_head);
            return status == 0 ? 0 : -(int)status;
        }
    }
    return -100;
}

/* Read or write 1 block (g_nvme_block_sz bytes) on Namespace 1 via IO QID=1. */
static int nvme_rw_lba(uint64_t lba, uint8_t *buf, int is_write) {
    if (!g_nvme_io_ok || !buf) return -1;
    uint32_t bsz = g_nvme_block_sz;
    if (bsz < 512 || bsz > 4096) bsz = 512;

    uint8_t *bounce = (uint8_t *)(uintptr_t)g_nvme_iobuf;
    if (is_write) {
        for (uint32_t i = 0; i < bsz; i++) bounce[i] = buf[i];
    } else {
        for (uint32_t i = 0; i < bsz; i++) bounce[i] = 0;
    }

    volatile NvmeSqe *sq = (volatile NvmeSqe *)(uintptr_t)g_nvme_iosq;
    volatile NvmeCqe *cq = (volatile NvmeCqe *)(uintptr_t)g_nvme_iocq;
    uint16_t idx = g_nvme_iosq_tail;
    for (int i = 0; i < 16; i++) sq[idx].dw[i] = 0;
    sq[idx].dw[0]  = (is_write ? 0x01U : 0x02U) | ((uint32_t)g_nvme_cid++ << 16);
    sq[idx].dw[1]  = 1U; /* NSID = 1 */
    sq[idx].dw[6]  = (uint32_t)(g_nvme_iobuf & 0xFFFFFFFFULL);
    sq[idx].dw[7]  = (uint32_t)(g_nvme_iobuf >> 32);
    sq[idx].dw[10] = (uint32_t)(lba & 0xFFFFFFFFULL);
    sq[idx].dw[11] = (uint32_t)(lba >> 32);
    sq[idx].dw[12] = 0U; /* NLB = 0 -> 1 block */
    g_nvme_iosq_tail = (uint16_t)((idx + 1) % 16);

    __asm__ volatile("mfence" ::: "memory");
    nvme_w32(g_nvme_bar_live + 0x1000 + 2U * g_nvme_dstrd, g_nvme_iosq_tail); /* SQ1TDBL */

    for (int t = 0; t < 4000000; t++) {
        uint32_t dw3 = cq[g_nvme_iocq_head].dw3;
        if (((dw3 >> 16) & 1U) == g_nvme_iocq_phase) {
            uint32_t status = (dw3 >> 17) & 0x7FFFU;
            g_nvme_iocq_head = (uint16_t)((g_nvme_iocq_head + 1) % 16);
            if (g_nvme_iocq_head == 0) g_nvme_iocq_phase ^= 1U;
            nvme_w32(g_nvme_bar_live + 0x1000 + 3U * g_nvme_dstrd, g_nvme_iocq_head); /* CQ1HDBL */
            if (status != 0) return -(int)status;
            if (!is_write) {
                for (uint32_t i = 0; i < bsz; i++) buf[i] = bounce[i];
            }
            return 0;
        }
    }
    return -101;
}

static int nvme_init(uint64_t dma_raw_ptr) {
    g_nvme_ready = 0;
    g_nvme_id_ok = 0;
    g_nvme_io_ok = 0;
    g_nvme_vid = 0;
    g_nvme_nn = 0;
    g_nvme_ns_blocks = 0;
    g_nvme_block_sz = 512;
    g_nvme_serial[0] = 0;
    g_nvme_model[0] = 0;
    g_nvme_fw[0] = 0;
    g_nvme_asq_tail = g_nvme_acq_head = 0; g_nvme_acq_phase = 1;
    g_nvme_iosq_tail = g_nvme_iocq_head = 0; g_nvme_iocq_phase = 1;

    if (!g_has_nvme || !g_nvme_bar) return -1;

    /* Enable PCI Memory Space + Bus Master DMA */
    uint32_t pcmd = pci_read32(g_nvme_bus, g_nvme_dev, g_nvme_fn, 0x04);
    pci_write32(g_nvme_bus, g_nvme_dev, g_nvme_fn, 0x04, pcmd | 0x06);

    uint64_t bar = g_nvme_bar;
    g_nvme_bar_live = bar;
    uint64_t cap = nvme_r64(bar + 0x00);
    g_nvme_dstrd = 4U << ((cap >> 32) & 0xFU);
    uint32_t vs = nvme_r32(bar + 0x08);
    g_nvme_vs_major = (vs >> 16) & 0xFFFFU;
    g_nvme_vs_minor = (vs >> 8) & 0xFFU;

    /* Disable controller (CC.EN = 0) and wait for CSTS.RDY = 0 */
    uint32_t cc = nvme_r32(bar + 0x14);
    if (cc & 1U) nvme_w32(bar + 0x14, cc & ~1U);
    int ok = 0;
    for (int t = 0; t < 4000000; t++) {
        if (!(nvme_r32(bar + 0x1C) & 1U)) { ok = 1; break; }
    }
    if (!ok) return -2;

    /* 24 KB aligned DMA layout inside 64 KB arena */
    uint64_t base = align_up(dma_raw_ptr, 4096);
    for (int i = 0; i < 0x6000; i++) ((uint8_t *)(uintptr_t)base)[i] = 0;
    g_nvme_asq   = base + 0x0000;
    g_nvme_acq   = base + 0x1000;
    g_nvme_idb   = base + 0x2000;
    g_nvme_iosq  = base + 0x3000;
    g_nvme_iocq  = base + 0x4000;
    g_nvme_iobuf = base + 0x5000;

    nvme_w32(bar + 0x24, (63U << 16) | 63U); /* AQA */
    nvme_w64(bar + 0x28, g_nvme_asq);
    nvme_w64(bar + 0x30, g_nvme_acq);
    nvme_w32(bar + 0x14, 0x00460001U);       /* EN=1, IOSQES=6 (64B), IOCQES=4 (16B) */
    ok = 0;
    for (int t = 0; t < 4000000; t++) {
        if (nvme_r32(bar + 0x1C) & 1U) { ok = 1; break; }
    }
    if (!ok) return -3;
    g_nvme_ready = 1;

    /* 1. Admin IDENTIFY CONTROLLER (CNS=1) */
    NvmeSqe cmd;
    for (int i = 0; i < 16; i++) cmd.dw[i] = 0;
    cmd.dw[0] = 0x06U;
    cmd.dw[6] = (uint32_t)(g_nvme_idb & 0xFFFFFFFFULL);
    cmd.dw[7] = (uint32_t)(g_nvme_idb >> 32);
    cmd.dw[10] = 1U;
    if (nvme_admin_cmd(&cmd) != 0) return -4;

    const uint8_t *id = (const uint8_t *)(uintptr_t)g_nvme_idb;
    g_nvme_vid = (uint16_t)(id[0] | ((uint16_t)id[1] << 8));
    nvme_copy_trimmed(g_nvme_serial, id + 4, 20);
    nvme_copy_trimmed(g_nvme_model, id + 24, 40);
    nvme_copy_trimmed(g_nvme_fw, id + 64, 8);
    g_nvme_nn = (uint32_t)id[516] | ((uint32_t)id[517] << 8) |
                ((uint32_t)id[518] << 16) | ((uint32_t)id[519] << 24);
    g_nvme_id_ok = 1;

    /* 2. Admin IDENTIFY NAMESPACE 1 (CNS=0, NSID=1) */
    for (int i = 0; i < 4096; i++) ((uint8_t *)(uintptr_t)g_nvme_idb)[i] = 0;
    for (int i = 0; i < 16; i++) cmd.dw[i] = 0;
    cmd.dw[0] = 0x06U;
    cmd.dw[1] = 1U; /* NSID=1 */
    cmd.dw[6] = (uint32_t)(g_nvme_idb & 0xFFFFFFFFULL);
    cmd.dw[7] = (uint32_t)(g_nvme_idb >> 32);
    cmd.dw[10] = 0U; /* CNS=0 */
    if (nvme_admin_cmd(&cmd) == 0) {
        const uint8_t *ns = (const uint8_t *)(uintptr_t)g_nvme_idb;
        g_nvme_ns_blocks = *(const uint64_t *)(const void *)(ns + 0);
        uint8_t flbas = ns[26] & 0x0FU;
        uint8_t lbads = ns[128 + flbas * 4 + 2];
        if (lbads >= 9 && lbads <= 12) g_nvme_block_sz = (1U << lbads);
    }

    /* 3. Create IO Completion Queue (QID=1, size=16, PC=1) */
    for (int i = 0; i < 16; i++) cmd.dw[i] = 0;
    cmd.dw[0]  = 0x05U;
    cmd.dw[6]  = (uint32_t)(g_nvme_iocq & 0xFFFFFFFFULL);
    cmd.dw[7]  = (uint32_t)(g_nvme_iocq >> 32);
    cmd.dw[10] = (15U << 16) | 1U; /* QSIZE=15 (16 entries), QID=1 */
    cmd.dw[11] = 1U;               /* PC=1 (Physically Contiguous), IEN=0 */
    if (nvme_admin_cmd(&cmd) != 0) return -5;

    /* 4. Create IO Submission Queue (QID=1, CQID=1, size=16, PC=1) */
    for (int i = 0; i < 16; i++) cmd.dw[i] = 0;
    cmd.dw[0]  = 0x01U;
    cmd.dw[6]  = (uint32_t)(g_nvme_iosq & 0xFFFFFFFFULL);
    cmd.dw[7]  = (uint32_t)(g_nvme_iosq >> 32);
    cmd.dw[10] = (15U << 16) | 1U; /* QSIZE=15 (16 entries), QID=1 */
    cmd.dw[11] = (1U << 16) | 1U;  /* CQID=1, PC=1 */
    if (nvme_admin_cmd(&cmd) != 0) return -6;

    g_nvme_io_ok = 1;
    return 0;
}

#endif
