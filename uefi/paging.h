/* Bare-metal x86_64 Kernel-Owned 4-Level Paging (PML4 -> PDPT -> PD -> PT)
 * Builds MOON-OS's own PML4 covering 0..4 GiB with 2 MiB identity-mapped pages,
 * preserving firmware mappings >= 4 GiB for high RAM / 64-bit PCIe BARs.
 * Splits the 2 MiB page holding g_guard_page into 512 x 4 KiB PTEs and marks
 * the 4 KiB guard page NOT PRESENT (P=0). Switches CR3 live at boot!
 */
#ifndef MOONOS_PAGING_H
#define MOONOS_PAGING_H

#include <stdint.h>

static uint64_t g_k_pml4[512]     __attribute__((aligned(4096)));
static uint64_t g_k_pdpt[512]     __attribute__((aligned(4096)));
static uint64_t g_k_pd[4][512]    __attribute__((aligned(4096)));
static uint64_t g_k_guard_pt[512] __attribute__((aligned(4096)));
static uint8_t  g_guard_page[4096] __attribute__((aligned(4096)));

static int      g_paging_ready = 0;
static uint64_t g_fw_cr3 = 0;
static uint64_t g_k_cr3 = 0;
static uint64_t g_guard_va = 0;
static int      g_guard_unmapped_ok = 0;

/* Walk our active 4-level page table (CR3) for a given virtual address.
 * Returns 1 if mapped Present, 0 if unmapped (P=0). Optionally fills *out_pte. */
static int paging_walk(uint64_t va, uint64_t *out_pte) {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    uint64_t *pml4 = (uint64_t *)(uintptr_t)(cr3 & ~0xFFFULL);
    uint64_t pml4e = pml4[(va >> 39) & 0x1FFU];
    if (!(pml4e & 1ULL)) { if (out_pte) *out_pte = pml4e; return 0; }
    uint64_t *pdpt = (uint64_t *)(uintptr_t)(pml4e & 0x000FFFFFFFFFF000ULL);
    uint64_t pdpte = pdpt[(va >> 30) & 0x1FFU];
    if (!(pdpte & 1ULL)) { if (out_pte) *out_pte = pdpte; return 0; }
    if (pdpte & (1ULL << 7)) { if (out_pte) *out_pte = pdpte; return 1; } /* 1 GiB page */
    uint64_t *pd = (uint64_t *)(uintptr_t)(pdpte & 0x000FFFFFFFFFF000ULL);
    uint64_t pde = pd[(va >> 21) & 0x1FFU];
    if (!(pde & 1ULL)) { if (out_pte) *out_pte = pde; return 0; }
    if (pde & (1ULL << 7)) { if (out_pte) *out_pte = pde; return 1; } /* 2 MiB page */
    uint64_t *pt = (uint64_t *)(uintptr_t)(pde & 0x000FFFFFFFFFF000ULL);
    uint64_t pte = pt[(va >> 12) & 0x1FFU];
    if (out_pte) *out_pte = pte;
    return (pte & 1ULL) ? 1 : 0;
}

static int paging_init_kernel_pml4(void) {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    g_fw_cr3 = cr3 & ~0xFFFULL;
    uint64_t *fw_pml4 = (uint64_t *)(uintptr_t)g_fw_cr3;

    /* Guard against any unexpected high virtual address above 4 GiB */
    g_guard_va = (uint64_t)(uintptr_t)&g_guard_page[0];
    if (g_guard_va >= (4ULL << 30)) return -1;

    /* Copy upper PML4 entries (512 GiB+) from firmware for safety on big laptops */
    for (int i = 0; i < 512; i++) g_k_pml4[i] = fw_pml4[i];

    /* Preserve 4..511 GiB entries from firmware PDPT[0] if present (64-bit PCIe BARs) */
    for (int i = 0; i < 512; i++) g_k_pdpt[i] = 0;
    if (fw_pml4[0] & 1ULL) {
        uint64_t *fw_pdpt = (uint64_t *)(uintptr_t)(fw_pml4[0] & 0x000FFFFFFFFFF000ULL);
        for (int i = 4; i < 512; i++) g_k_pdpt[i] = fw_pdpt[i];
    }

    /* Identity map 0..4 GiB using 2 MiB RW Present huge pages (PS=1) */
    for (int g = 0; g < 4; g++) {
        for (int i = 0; i < 512; i++) {
            uint64_t pa = ((uint64_t)g << 30) | ((uint64_t)i << 21);
            g_k_pd[g][i] = pa | 0x83ULL; /* P | RW | PS */
        }
        g_k_pdpt[g] = ((uint64_t)(uintptr_t)g_k_pd[g]) | 0x03ULL; /* P | RW */
    }

    /* Split the 2 MiB page containing g_guard_page into 512 x 4 KiB pages, unmap guard! */
    uint64_t gd_g  = (g_guard_va >> 30) & 0x3U;
    uint64_t gd_pd = (g_guard_va >> 21) & 0x1FFU;
    uint64_t gd_pt = (g_guard_va >> 12) & 0x1FFU;
    uint64_t base_2m = g_guard_va & ~0x1FFFFFULL;
    for (int i = 0; i < 512; i++) {
        uint64_t pa = base_2m + ((uint64_t)i << 12);
        g_k_guard_pt[i] = (i == (int)gd_pt) ? 0ULL : (pa | 0x03ULL);
    }
    g_k_pd[gd_g][gd_pd] = ((uint64_t)(uintptr_t)g_k_guard_pt) | 0x03ULL;

    g_k_pml4[0] = ((uint64_t)(uintptr_t)g_k_pdpt) | 0x03ULL;
    g_k_cr3 = (uint64_t)(uintptr_t)g_k_pml4;

    /* Live CR3 switch onto MOON-OS kernel-owned 4-level page tables! */
    __asm__ volatile("mov %0, %%cr3" : : "r"(g_k_cr3) : "memory");

    /* Verify live page-table walk: code must be P=1, guard page must be P=0 */
    uint64_t code_pte = 0, guard_pte = 0;
    int code_ok = paging_walk((uint64_t)(uintptr_t)&paging_init_kernel_pml4, &code_pte);
    int guard_p = paging_walk(g_guard_va, &guard_pte);
    g_guard_unmapped_ok = (code_ok == 1 && guard_p == 0 && guard_pte == 0);
    g_paging_ready = 1;
    return g_guard_unmapped_ok ? 0 : -2;
}

static uint64_t g_k_user_pt[2][512] __attribute__((aligned(4096)));
static int      g_k_user_pt_used = 0;

/* Mark ONLY a single 4 KiB page as Ring-3 user-accessible (U/S=1, bit 2).
 * All sibling pages in the same 2 MiB region stay supervisor-only (U/S=0). */
static int paging_mark_user_4k(uint64_t va) {
    if (!g_paging_ready || va >= (4ULL << 30)) return -1;
    uint64_t pml4_i = (va >> 39) & 0x1FFU;
    uint64_t pdpt_i = (va >> 30) & 0x3U;
    uint64_t pd_i   = (va >> 21) & 0x1FFU;
    uint64_t pt_i   = (va >> 12) & 0x1FFU;

    /* Allow user-mode walk through parent tables (child PDE/PTE still enforce U/S=0!) */
    g_k_pml4[pml4_i] |= 0x04ULL;
    g_k_pdpt[pdpt_i] |= 0x04ULL;

    uint64_t pde = g_k_pd[pdpt_i][pd_i];
    uint64_t *pt = 0;
    if (pde & (1ULL << 7)) {
        if (g_k_user_pt_used >= 2) return -2;
        pt = g_k_user_pt[g_k_user_pt_used++];
        uint64_t base_2m = va & ~0x1FFFFFULL;
        for (int i = 0; i < 512; i++) {
            uint64_t pa = base_2m + ((uint64_t)i << 12);
            pt[i] = pa | 0x03ULL; /* Supervisor-only P | RW by default */
        }
        g_k_pd[pdpt_i][pd_i] = ((uint64_t)(uintptr_t)pt) | 0x07ULL; /* P | RW | U/S */
    } else {
        pt = (uint64_t *)(uintptr_t)(pde & 0x000FFFFFFFFFF000ULL);
        g_k_pd[pdpt_i][pd_i] |= 0x04ULL;
    }

    pt[pt_i] |= 0x07ULL; /* P | RW | U/S */
    __asm__ volatile("invlpg (%0)" : : "r"(va) : "memory");
    return 0;
}

#endif
