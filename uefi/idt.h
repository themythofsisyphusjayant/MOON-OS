/* Bare-metal x86_64 64-bit IDT + 8259 PIC remap + PIT 100 Hz Timer IRQ0.
 * Uses pure inline assembly ISR stubs (independent of MS/SysV ABI quirks).
 * Keeps only IRQ0 (timer) unmasked so PS/2 polling stays deterministic.
 */
#ifndef MOONOS_IDT_H
#define MOONOS_IDT_H

#include <stdint.h>

typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t zero;
} IdtEntry;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} IdtPtr;

static IdtEntry g_idt[256] __attribute__((aligned(16)));
static volatile uint64_t g_pit_ticks = 0;
static volatile uint64_t g_cpu_exceptions = 0;
static volatile uint32_t g_last_exc_vec = 0;
static int g_idt_ready = 0;

static void idt_set_gate(int vec, uint64_t handler, uint16_t cs, uint8_t attr) {
    g_idt[vec].offset_low  = (uint16_t)(handler & 0xFFFF);
    g_idt[vec].selector    = cs;
    g_idt[vec].ist         = 0;
    g_idt[vec].type_attr   = attr;
    g_idt[vec].offset_mid  = (uint16_t)((handler >> 16) & 0xFFFF);
    g_idt[vec].offset_high = (uint32_t)((handler >> 32) & 0xFFFFFFFFULL);
    g_idt[vec].zero        = 0;
}

static inline void idt_outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline void idt_io_wait(void) {
    __asm__ volatile("outb %%al, $0x80" : : "a"((uint8_t)0));
}

/* C body called from IRQ0 asm stub (SysV/MS safe: zero args!) */
void isr_timer_c(void) {
    g_pit_ticks++;
#ifdef MOONOS_SCHED_H
    sched_irq_tick();
#endif
    /* Send EOI to master PIC */
    idt_outb(0x20, 0x20);
}

void isr_exc_c(void) {
    g_cpu_exceptions++;
    g_last_exc_vec = 13;
}

/* Pure x86_64 naked interrupt stubs — save caller-saved regs, align stack, iretq */
extern void isr_timer_stub(void);
extern void isr_exc_stub(void);
extern void isr_default_stub(void);

__asm__(
    ".text\n"
    ".globl isr_timer_stub\n"
    "isr_timer_stub:\n"
    "  push %rax\n"
    "  push %rcx\n"
    "  push %rdx\n"
    "  push %r8\n"
    "  push %r9\n"
    "  push %r10\n"
    "  push %r11\n"
    "  sub $32, %rsp\n"
    "  call isr_timer_c\n"
    "  add $32, %rsp\n"
    "  pop %r11\n"
    "  pop %r10\n"
    "  pop %r9\n"
    "  pop %r8\n"
    "  pop %rdx\n"
    "  pop %rcx\n"
    "  pop %rax\n"
    "  iretq\n"
    ".globl isr_exc_stub\n"
    "isr_exc_stub:\n"
    "  push %rax\n"
    "  push %rcx\n"
    "  push %rdx\n"
    "  push %r8\n"
    "  push %r9\n"
    "  push %r10\n"
    "  push %r11\n"
    "  sub $32, %rsp\n"
    "  call isr_exc_c\n"
    "  add $32, %rsp\n"
    "  pop %r11\n"
    "  pop %r10\n"
    "  pop %r9\n"
    "  pop %r8\n"
    "  pop %rdx\n"
    "  pop %rcx\n"
    "  pop %rax\n"
    "  iretq\n"
    ".globl isr_default_stub\n"
    "isr_default_stub:\n"
    "  iretq\n"
);

static void idt_init_and_enable_pit(void) {
    uint16_t cs = 0;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs));

    for (int i = 0; i < 256; i++) {
        idt_set_gate(i, (uint64_t)(uintptr_t)isr_default_stub, cs, 0x8E);
    }
    /* Key CPU exceptions */
    idt_set_gate(0,  (uint64_t)(uintptr_t)isr_exc_stub, cs, 0x8E); /* #DE */
    idt_set_gate(6,  (uint64_t)(uintptr_t)isr_exc_stub, cs, 0x8E); /* #UD */
    idt_set_gate(8,  (uint64_t)(uintptr_t)isr_exc_stub, cs, 0x8E); /* #DF */
    idt_set_gate(13, (uint64_t)(uintptr_t)isr_exc_stub, cs, 0x8E); /* #GP */
    idt_set_gate(14, (uint64_t)(uintptr_t)isr_exc_stub, cs, 0x8E); /* #PF */

    /* IRQ0 timer mapped to vector 0x20 */
    idt_set_gate(0x20, (uint64_t)(uintptr_t)isr_timer_stub, cs, 0x8E);

    /* Remap 8259 PIC: master 0x20..0x27, slave 0x28..0x2F */
    idt_outb(0x20, 0x11); idt_io_wait();
    idt_outb(0xA0, 0x11); idt_io_wait();
    idt_outb(0x21, 0x20); idt_io_wait();
    idt_outb(0xA1, 0x28); idt_io_wait();
    idt_outb(0x21, 0x04); idt_io_wait();
    idt_outb(0xA1, 0x02); idt_io_wait();
    idt_outb(0x21, 0x01); idt_io_wait();
    idt_outb(0xA1, 0x01); idt_io_wait();
    /* Unmask ONLY IRQ0 (timer); keep keyboard/mouse polled cleanly */
    idt_outb(0x21, 0xFE); idt_io_wait();
    idt_outb(0xA1, 0xFF); idt_io_wait();

    /* Program PIT Channel 0 to 100 Hz (1193182 / 100 = 11932) */
    uint16_t div = 11932;
    idt_outb(0x43, 0x36);
    idt_outb(0x40, (uint8_t)(div & 0xFF));
    idt_outb(0x40, (uint8_t)(div >> 8));

    IdtPtr idtr;
    idtr.limit = sizeof(g_idt) - 1;
    idtr.base = (uint64_t)(uintptr_t)g_idt;
    __asm__ volatile("lidt %0" : : "m"(idtr));
    __asm__ volatile("sti");
    g_idt_ready = 1;
}

#endif
