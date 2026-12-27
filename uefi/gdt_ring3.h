/* Bare-metal x86_64 Kernel GDT + TSS64 + Real Hardware Ring-3 (CPL=3) Sandbox
 * Replaces UEFI firmware's GDT with MOON-OS's own 64-bit GDT:
 *   0x00 Null
 *   0x08 Kernel Code (64-bit, DPL=0)
 *   0x10 Kernel Data (DPL=0)
 *   0x18 User Data   (DPL=3 -> selector 0x1B)
 *   0x20 User Code   (64-bit, DPL=3 -> selector 0x23)
 *   0x28 TSS64       (16-byte descriptor, RSP0 = 16 KiB kernel syscall stack)
 *
 * Installs IDT vector 0x80 (DPL=3 interrupt gate, 0xEE) and launches a real
 * CPL=3 machine-code payload on U/S=1 4 KiB pages that reads CS & 3 from
 * hardware, passes (magic=42, cpl=3) via `int $0x80`, and cleanly returns
 * to Ring-0!
 */
#ifndef MOONOS_GDT_RING3_H
#define MOONOS_GDT_RING3_H

#include <stdint.h>

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} GdtrPtr;

typedef struct __attribute__((packed)) {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} Tss64;

static uint64_t g_k_gdt[7]          __attribute__((aligned(16)));
static Tss64    g_k_tss             __attribute__((aligned(16)));
static uint8_t  g_r0_int_stack[16384] __attribute__((aligned(16)));
static uint8_t  g_user_code_page[4096]  __attribute__((aligned(4096)));
static uint8_t  g_user_stack_page[4096] __attribute__((aligned(4096)));

static int      g_gdt_ready = 0;
static int      g_ring3_pass = 0;
uint64_t g_r3_syscalls = 0;
uint64_t g_r3_seen_sysno = 0;
uint64_t g_r3_seen_arg = 0;
uint64_t g_r3_seen_cpl = 0;
uint64_t g_r3_saved_rsp = 0;
uint64_t g_r3_saved_rbx = 0;
uint64_t g_r3_saved_rbp = 0;
uint64_t g_r3_saved_r12 = 0;
uint64_t g_r3_saved_r13 = 0;
uint64_t g_r3_saved_r14 = 0;
uint64_t g_r3_saved_r15 = 0;
uint64_t g_r3_saved_rsi = 0;
uint64_t g_r3_saved_rdi = 0;
uint64_t g_r3_return_rip = 0;

void isr_syscall_stub(void);

/* Assembly saves callee-saved kernel regs, enters CPL=3 via iretq,
 * and int 0x80 captures (rax=sysno, rdi=arg0, rsi=cpl) before returning! */
__asm__(
    ".text\n"
    ".globl isr_syscall_stub\n"
    "isr_syscall_stub:\n"
    "  mov %rax, g_r3_seen_sysno(%rip)\n"
    "  mov %rdi, g_r3_seen_arg(%rip)\n"
    "  mov %rsi, g_r3_seen_cpl(%rip)\n"
    "  addq $1, g_r3_syscalls(%rip)\n"
    /* Restore Ring-0 segments & saved kernel execution context */
    "  mov $0x10, %ax\n"
    "  mov %ax, %ds\n"
    "  mov %ax, %es\n"
    "  mov %ax, %ss\n"
    "  mov g_r3_saved_rsp(%rip), %rsp\n"
    "  mov g_r3_saved_rbx(%rip), %rbx\n"
    "  mov g_r3_saved_rbp(%rip), %rbp\n"
    "  mov g_r3_saved_r12(%rip), %r12\n"
    "  mov g_r3_saved_r13(%rip), %r13\n"
    "  mov g_r3_saved_r14(%rip), %r14\n"
    "  mov g_r3_saved_r15(%rip), %r15\n"
    "  mov g_r3_saved_rsi(%rip), %rsi\n"
    "  mov g_r3_saved_rdi(%rip), %rdi\n"
    "  mov g_r3_return_rip(%rip), %rax\n"
    "  jmp *%rax\n"

    ".globl gdt_reload_cs_ds\n"
    "gdt_reload_cs_ds:\n"
    "  pushq $0x08\n"
    "  leaq 1f(%rip), %rax\n"
    "  pushq %rax\n"
    "  lretq\n"
    "1:\n"
    "  mov $0x10, %ax\n"
    "  mov %ax, %ds\n"
    "  mov %ax, %es\n"
    "  mov %ax, %ss\n"
    "  mov %ax, %fs\n"
    "  mov %ax, %gs\n"
    "  ret\n"
);

extern void gdt_reload_cs_ds(void);

static void gdt_tss_init(void) {
    /* Null, Kernel CS (0x08), Kernel DS (0x10), User DS (0x18), User CS (0x20) */
    g_k_gdt[0] = 0x0000000000000000ULL;
    g_k_gdt[1] = 0x00AF9A000000FFFFULL; /* 64-bit code, DPL=0, P=1 */
    g_k_gdt[2] = 0x00CF92000000FFFFULL; /* data,        DPL=0, P=1 */
    g_k_gdt[3] = 0x00CFF2000000FFFFULL; /* data,        DPL=3, P=1 */
    g_k_gdt[4] = 0x00AFFA000000FFFFULL; /* 64-bit code, DPL=3, P=1 */

    /* Zero and configure 64-bit TSS */
    uint8_t *tp = (uint8_t *)&g_k_tss;
    for (uint32_t i = 0; i < sizeof(g_k_tss); i++) tp[i] = 0;
    g_k_tss.rsp0 = ((uint64_t)(uintptr_t)&g_r0_int_stack[sizeof(g_r0_int_stack)]) & ~0xFULL;
    g_k_tss.iomap_base = sizeof(Tss64);

    /* 16-byte TSS64 descriptor at selector 0x28 */
    uint64_t tbase = (uint64_t)(uintptr_t)&g_k_tss;
    uint64_t tlim  = sizeof(Tss64) - 1;
    g_k_gdt[5] = (tlim & 0xFFFFULL) |
                 ((tbase & 0xFFFFFFULL) << 16) |
                 (0x89ULL << 40) | /* Present, 64-bit Available TSS */
                 (((tlim >> 16) & 0xFULL) << 48) |
                 (((tbase >> 24) & 0xFFULL) << 56);
    g_k_gdt[6] = (tbase >> 32) & 0xFFFFFFFFULL;

    GdtrPtr gdtr;
    gdtr.limit = sizeof(g_k_gdt) - 1;
    gdtr.base  = (uint64_t)(uintptr_t)g_k_gdt;
    __asm__ volatile("lgdt %0" : : "m"(gdtr) : "memory");
    gdt_reload_cs_ds();

    uint16_t tr = 0x28;
    __asm__ volatile("ltr %0" : : "r"(tr) : "memory");
    g_gdt_ready = 1;
}

static void ring3_install_syscall_gate(void) {
    /* Must be called AFTER idt_init_and_enable_pit() so vector 0x80 isn't overwritten */
    idt_set_gate(0x80, (uint64_t)(uintptr_t)isr_syscall_stub, 0x08, 0xEE);
}

static int ring3_run_selftest(void) {
    if (!g_gdt_ready || !g_paging_ready) return -1;

    /* Map ONLY g_user_code_page and g_user_stack_page as U/S=1 (supervisor stays U/S=0) */
    uint64_t ucode = (uint64_t)(uintptr_t)&g_user_code_page[0];
    uint64_t ustack_base = (uint64_t)(uintptr_t)&g_user_stack_page[0];
    if (paging_mark_user_4k(ucode) != 0) return -2;
    if (paging_mark_user_4k(ustack_base) != 0) return -3;

    /* Tiny position-independent x86_64 user-mode payload executed at CPL=3:
     *   8C C8          mov %cs, %eax        ; read live hardware CS (must be 0x23)
     *   83 E0 03       and $3, %eax         ; eax = real CPL (3)
     *   89 C6          mov %eax, %esi       ; rsi = real CPL
     *   BF 2A 00 00 00 mov $42, %edi        ; rdi = 42
     *   B8 01 00 00 00 mov $1, %eax         ; rax = 1 (SYS_EXIT_TEST)
     *   CD 80          int $0x80            ; trap back to Ring-0!
     *   EB FE          jmp .                ; unreachable safety spin
     */
    static const uint8_t payload[] = {
        0x8C, 0xC8,
        0x83, 0xE0, 0x03,
        0x89, 0xC6,
        0xBF, 0x2A, 0x00, 0x00, 0x00,
        0xB8, 0x01, 0x00, 0x00, 0x00,
        0xCD, 0x80,
        0xEB, 0xFE
    };
    for (uint32_t i = 0; i < sizeof(payload); i++) g_user_code_page[i] = payload[i];

    g_r3_seen_sysno = 0;
    g_r3_seen_arg   = 0;
    g_r3_seen_cpl   = 0;
    uint64_t ustack_top = (ustack_base + 4096ULL - 16ULL) & ~0xFULL;

    /* Keep IF=0 during the 6-instruction synchronous Ring-3 payload; sti after return */
    __asm__ volatile(
        "cli\n"
        "mov %%rsp, g_r3_saved_rsp(%%rip)\n"
        "mov %%rbx, g_r3_saved_rbx(%%rip)\n"
        "mov %%rbp, g_r3_saved_rbp(%%rip)\n"
        "mov %%r12, g_r3_saved_r12(%%rip)\n"
        "mov %%r13, g_r3_saved_r13(%%rip)\n"
        "mov %%r14, g_r3_saved_r14(%%rip)\n"
        "mov %%r15, g_r3_saved_r15(%%rip)\n"
        "mov %%rsi, g_r3_saved_rsi(%%rip)\n"
        "mov %%rdi, g_r3_saved_rdi(%%rip)\n"
        "leaq 2f(%%rip), %%rax\n"
        "mov %%rax, g_r3_return_rip(%%rip)\n"
        "mov $0x1B, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "pushq $0x1B\n"           /* SS: User Data (RPL=3) */
        "pushq %0\n"              /* RSP: User 4 KiB stack */
        "pushq $0x002\n"          /* RFLAGS: reserved=1, IF=0 */
        "pushq $0x23\n"           /* CS: User Code (RPL=3) */
        "pushq %1\n"              /* RIP: User 4 KiB code */
        "iretq\n"
        "2:\n"
        "sti\n"
        :
        : "r"(ustack_top), "r"(ucode)
        : "rax", "memory", "cc"
    );

    g_ring3_pass = (g_r3_seen_sysno == 1 && g_r3_seen_arg == 42 && g_r3_seen_cpl == 3 && g_r3_syscalls >= 1);
    return g_ring3_pass ? 0 : -4;
}

#endif
