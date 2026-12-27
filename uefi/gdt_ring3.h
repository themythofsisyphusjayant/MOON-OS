/* Bare-metal x86_64 Kernel GDT + TSS64 + Real Ring-3 Multi-Syscall & #PF Isolation
 * Replaces UEFI firmware's GDT with MOON-OS's own 64-bit GDT:
 *   0x00 Null
 *   0x08 Kernel Code (64-bit, DPL=0)
 *   0x10 Kernel Data (DPL=0)
 *   0x18 User Data   (DPL=3 -> selector 0x1B)
 *   0x20 User Code   (64-bit, DPL=3 -> selector 0x23)
 *   0x28 TSS64       (16-byte descriptor, RSP0 = 16 KiB kernel interrupt stack)
 *
 * Syscall ABI (IDT vector 0x80, DPL=3 gate 0xEE):
 *   RAX=1  SYS_EXIT(code=RDI, cpl=RSI)  -> unwinds Ring-3 task cleanly to Ring-0
 *   RAX=2  SYS_GET_TICKS()              -> returns live g_pit_ticks in RAX via iretq
 *   RAX=3  SYS_PUT_VAL(val=RDI)         -> saves user value, returns 0 via iretq
 *
 * Hardware #PF (IDT vector 14) catches illegal Ring-3 accesses to U/S=0 kernel pages,
 * captures real CR2 + error code, kills ONLY the offending task, and keeps OS alive!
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

static uint64_t g_k_gdt[7]              __attribute__((aligned(16)));
static Tss64    g_k_tss                 __attribute__((aligned(16)));
static uint8_t  g_r0_int_stack[16384]   __attribute__((aligned(16)));
static uint8_t  g_user_code_page[4096]  __attribute__((aligned(4096)));
static uint8_t  g_user_stack_page[4096] __attribute__((aligned(4096)));

static int g_gdt_ready = 0;
static int g_ring3_pass = 0;
static int g_r3_multi_pass = 0;
static int g_r3_pf_pass = 0;

/* Non-static globals referenced directly from naked x86_64 stubs under -O2 */
uint64_t g_r3_syscalls = 0;
uint64_t g_r3_seen_sysno = 0;
uint64_t g_r3_seen_arg = 0;
uint64_t g_r3_seen_cpl = 0;
uint64_t g_r3_seen_ticks = 0;
uint64_t g_r3_user_val = 0;
uint64_t g_r3_fault_mode = 0;
uint64_t g_r3_write_ptr = 0;
uint64_t g_r3_write_len = 0;
uint64_t g_r3_write_ok = 0;
uint64_t g_r3_write_denied = 0;
char     g_r3_write_buf[64];
int      g_r3_write_pending = 0;
uint64_t g_pf_count = 0;
uint64_t g_pf_cr2 = 0;
uint64_t g_pf_err = 0;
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

/* Strict Ring-3 user-pointer bounds check for SYS_WRITE (prevents kernel memory leak!) */
int64_t r3_sys_write_c(void) {
    uint64_t p = g_r3_write_ptr;
    uint64_t n = g_r3_write_len;
    if (n > 60) n = 60;
    uint64_t c0 = (uint64_t)(uintptr_t)&g_user_code_page[0];
    uint64_t s0 = (uint64_t)(uintptr_t)&g_user_stack_page[0];
    int in_code  = (p >= c0 && p + n <= c0 + 4096ULL && p + n >= p);
    int in_stack = (p >= s0 && p + n <= s0 + 4096ULL && p + n >= p);
    if (!in_code && !in_stack) {
        g_r3_write_denied++;
        return -1; /* EFAULT: rejected kernel/out-of-bounds pointer! */
    }
    const char *src = (const char *)(uintptr_t)p;
    for (uint64_t i = 0; i < n; i++) g_r3_write_buf[i] = src[i];
    g_r3_write_buf[n] = 0;
    g_r3_write_pending = 1;
    g_r3_write_ok++;
    return (int64_t)n;
}

extern void isr_syscall_stub(void);
extern void isr_pf_stub(void);
extern void gdt_reload_cs_ds(void);

__asm__(
    ".text\n"
    /* Multi-syscall int 0x80 stub: RAX=1 exit, 2=get_ticks, 3=put_val, 4=write(ptr,len) */
    ".globl isr_syscall_stub\n"
    "isr_syscall_stub:\n"
    "  addq $1, g_r3_syscalls(%rip)\n"
    "  cmpq $2, %rax\n"
    "  je 10f\n"
    "  cmpq $3, %rax\n"
    "  je 20f\n"
    "  cmpq $4, %rax\n"
    "  je 30f\n"
    /* Default / SYS_EXIT (RAX=1): unwind Ring-3 task cleanly back to Ring-0 */
    "  mov %rax, g_r3_seen_sysno(%rip)\n"
    "  mov %rdi, g_r3_seen_arg(%rip)\n"
    "  mov %rsi, g_r3_seen_cpl(%rip)\n"
    "  jmp 99f\n"
    "10:\n" /* SYS_GET_TICKS: return live g_pit_ticks in RAX to CPL=3! */
    "  mov g_pit_ticks(%rip), %rax\n"
    "  mov %rax, g_r3_seen_ticks(%rip)\n"
    "  iretq\n"
    "20:\n" /* SYS_PUT_VAL(val=RDI): store user value, return 0 to CPL=3! */
    "  mov %rdi, g_r3_user_val(%rip)\n"
    "  xor %eax, %eax\n"
    "  iretq\n"
    "30:\n" /* SYS_WRITE(ptr=RDI, len=RSI): strict user-buffer copy -> return len or -1 */
    "  mov %rdi, g_r3_write_ptr(%rip)\n"
    "  mov %rsi, g_r3_write_len(%rip)\n"
    "  push %rcx\n"
    "  push %rdx\n"
    "  push %rsi\n"
    "  push %rdi\n"
    "  push %r8\n"
    "  push %r9\n"
    "  push %r10\n"
    "  push %r11\n"
    "  mov $0x10, %ax\n"
    "  mov %ax, %ds\n"
    "  mov %ax, %es\n"
    "  sub $32, %rsp\n"
    "  call r3_sys_write_c\n"
    "  add $32, %rsp\n"
    "  mov $0x1B, %cx\n"
    "  mov %cx, %ds\n"
    "  mov %cx, %es\n"
    "  pop %r11\n"
    "  pop %r10\n"
    "  pop %r9\n"
    "  pop %r8\n"
    "  pop %rdi\n"
    "  pop %rsi\n"
    "  pop %rdx\n"
    "  pop %rcx\n"
    "  iretq\n"

    /* Hardware #PF (vector 14) stub: pops CPU error code, reads real CR2 */
    ".globl isr_pf_stub\n"
    "isr_pf_stub:\n"
    "  popq g_pf_err(%rip)\n"
    "  push %rax\n"
    "  mov %cr2, %rax\n"
    "  mov %rax, g_pf_cr2(%rip)\n"
    "  pop %rax\n"
    "  addq $1, g_pf_count(%rip)\n"
    "  cmpq $1, g_r3_fault_mode(%rip)\n"
    "  je 99f\n"
    /* Unexpected non-sandbox fault: increment counter and return */
    "  addq $1, g_cpu_exceptions(%rip)\n"
    "  iretq\n"

    /* Shared Ring-0 task teardown trampoline */
    "99:\n"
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

static void gdt_tss_init(void) {
    g_k_gdt[0] = 0x0000000000000000ULL;
    g_k_gdt[1] = 0x00AF9A000000FFFFULL; /* 64-bit code, DPL=0, P=1 */
    g_k_gdt[2] = 0x00CF92000000FFFFULL; /* data,        DPL=0, P=1 */
    g_k_gdt[3] = 0x00CFF2000000FFFFULL; /* data,        DPL=3, P=1 */
    g_k_gdt[4] = 0x00AFFA000000FFFFULL; /* 64-bit code, DPL=3, P=1 */

    uint8_t *tp = (uint8_t *)&g_k_tss;
    for (uint32_t i = 0; i < sizeof(g_k_tss); i++) tp[i] = 0;
    g_k_tss.rsp0 = ((uint64_t)(uintptr_t)&g_r0_int_stack[sizeof(g_r0_int_stack)]) & ~0xFULL;
    g_k_tss.iomap_base = sizeof(Tss64);

    uint64_t tbase = (uint64_t)(uintptr_t)&g_k_tss;
    uint64_t tlim  = sizeof(Tss64) - 1;
    g_k_gdt[5] = (tlim & 0xFFFFULL) |
                 ((tbase & 0xFFFFFFULL) << 16) |
                 (0x89ULL << 40) |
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

static void ring3_install_gates(void) {
    /* Must run AFTER idt_init_and_enable_pit() so gates 14 and 0x80 stay installed */
    idt_set_gate(14,   (uint64_t)(uintptr_t)isr_pf_stub,      0x08, 0x8E); /* #PF */
    idt_set_gate(0x80, (uint64_t)(uintptr_t)isr_syscall_stub, 0x08, 0xEE); /* DPL=3 syscall */
}

static int ring3_ensure_pages(void) {
    static int mapped = 0;
    if (mapped) return 0;
    if (paging_mark_user_4k((uint64_t)(uintptr_t)&g_user_code_page[0]) != 0) return -1;
    if (paging_mark_user_4k((uint64_t)(uintptr_t)&g_user_stack_page[0]) != 0) return -2;
    mapped = 1;
    return 0;
}

static void ring3_exec_user(const uint8_t *code, uint32_t len, uint64_t fault_mode) {
    for (uint32_t i = 0; i < len; i++) g_user_code_page[i] = code[i];
    uint64_t ucode = (uint64_t)(uintptr_t)&g_user_code_page[0];
    uint64_t ustack_top = ((uint64_t)(uintptr_t)&g_user_stack_page[0] + 4096ULL - 16ULL) & ~0xFULL;
    g_r3_fault_mode = fault_mode;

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
        "pushq $0x1B\n"
        "pushq %0\n"
        "pushq $0x002\n"
        "pushq $0x23\n"
        "pushq %1\n"
        "iretq\n"
        "2:\n"
        "sti\n"
        :
        : "r"(ustack_top), "r"(ucode)
        : "rax", "memory", "cc"
    );
    g_r3_fault_mode = 0;
}

static void ring3_exec_entry_at(uint32_t entry_off) {
    uint64_t ucode = (uint64_t)(uintptr_t)&g_user_code_page[entry_off];
    uint64_t ustack_top = ((uint64_t)(uintptr_t)&g_user_stack_page[0] + 4096ULL - 16ULL) & ~0xFULL;
    g_r3_fault_mode = 1; /* Catch accidental/malicious Ring-3 faults safely */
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
        "pushq $0x1B\n"
        "pushq %0\n"
        "pushq $0x002\n"
        "pushq $0x23\n"
        "pushq %1\n"
        "iretq\n"
        "2:\n"
        "sti\n"
        :
        : "r"(ustack_top), "r"(ucode)
        : "rax", "memory", "cc"
    );
    g_r3_fault_mode = 0;
}

/* Multi-syscall Ring-3 program:
 *   1. SYS_GET_TICKS (RAX=2) -> returns live g_pit_ticks to CPL=3 in RAX
 *   2. Adds 7 in user-mode (CPL=3)
 *   3. SYS_PUT_VAL   (RAX=3) -> passes (ticks + 7) to Ring-0
 *   4. Reads hardware CS & 3 (must be 3)
 *   5. SYS_EXIT(42, cpl=3) (RAX=1)
 */
static int ring3_run_selftest(void) {
    if (!g_gdt_ready || !g_paging_ready) return -1;
    if (ring3_ensure_pages() != 0) return -2;

    static const uint8_t payload[] = {
        0xB8, 0x02, 0x00, 0x00, 0x00, /* mov $2, %eax (SYS_GET_TICKS) */
        0xCD, 0x80,                   /* int $0x80 */
        0x48, 0x89, 0xC7,             /* mov %rax, %rdi */
        0x48, 0x83, 0xC7, 0x07,       /* add $7, %rdi */
        0xB8, 0x03, 0x00, 0x00, 0x00, /* mov $3, %eax (SYS_PUT_VAL) */
        0xCD, 0x80,                   /* int $0x80 */
        0x8C, 0xC8,                   /* mov %cs, %eax */
        0x83, 0xE0, 0x03,             /* and $3, %eax */
        0x89, 0xC6,                   /* mov %eax, %esi */
        0xBF, 0x2A, 0x00, 0x00, 0x00, /* mov $42, %edi */
        0xB8, 0x01, 0x00, 0x00, 0x00, /* mov $1, %eax (SYS_EXIT) */
        0xCD, 0x80,                   /* int $0x80 */
        0xEB, 0xFE                    /* jmp . */
    };
    g_r3_seen_sysno = g_r3_seen_arg = g_r3_seen_cpl = 0;
    g_r3_seen_ticks = g_r3_user_val = 0;
    uint64_t before = g_r3_syscalls;
    ring3_exec_user(payload, (uint32_t)sizeof(payload), 0);

    uint64_t delta = g_r3_syscalls - before;
    g_ring3_pass = (g_r3_seen_sysno == 1 && g_r3_seen_arg == 42 && g_r3_seen_cpl == 3);
    g_r3_multi_pass = (g_ring3_pass && delta == 3 && g_r3_user_val == g_r3_seen_ticks + 7);
    return g_r3_multi_pass ? 0 : -4;
}

/* Real hardware #PF containment test:
 * Rogue CPL=3 task tries to read a supervisor-only kernel page (U/S=0).
 * CPU must fire vector 14 (#PF) with CR2 == target and ERR & 0x5 == 0x5 (P=1, U=1).
 * Kernel kills ONLY the rogue task and continues running normally! */
static int ring3_run_pf_probe(void) {
    if (!g_gdt_ready || !g_paging_ready) return -1;
    if (ring3_ensure_pages() != 0) return -2;

    uint64_t ktarget = (uint64_t)(uintptr_t)&paging_init_kernel_pml4;
    uint8_t payload[27];
    /* 48 B8 <imm64> movabs $ktarget, %rax */
    payload[0] = 0x48; payload[1] = 0xB8;
    for (int i = 0; i < 8; i++) payload[2 + i] = (uint8_t)((ktarget >> (i * 8)) & 0xFFU);
    /* 48 8B 00      mov (%rax), %rax  -> MUST trigger #PF (U/S=0 violation!) */
    payload[10] = 0x48; payload[11] = 0x8B; payload[12] = 0x00;
    /* Unreachable if hardware isolation works: SYS_EXIT(0x99) */
    payload[13] = 0xBF; payload[14] = 0x99; payload[15] = 0x00; payload[16] = 0x00; payload[17] = 0x00;
    payload[18] = 0xB8; payload[19] = 0x01; payload[20] = 0x00; payload[21] = 0x00; payload[22] = 0x00;
    payload[23] = 0xCD; payload[24] = 0x80; payload[25] = 0xEB; payload[26] = 0xFE;

    g_r3_seen_arg = 0;
    uint64_t pf_before = g_pf_count;
    ring3_exec_user(payload, (uint32_t)sizeof(payload), 1);

    /* Must have caught real #PF with P=1 (bit 0) and U/S=1 (bit 2) and CR2 == ktarget */
    g_r3_pf_pass = (g_pf_count == pf_before + 1 &&
                    g_pf_cr2 == ktarget &&
                    (g_pf_err & 0x5ULL) == 0x5ULL &&
                    g_r3_seen_arg != 0x99);
    return g_r3_pf_pass ? 0 : -5;
}

#endif
