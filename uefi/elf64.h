/* Minimal freestanding ELF64 x86_64 executable loader for MOON-OS Ring-3.
 * Validates ELF magic, 64-bit little-endian, ET_EXEC/ET_DYN, EM_X86_64,
 * parses PT_LOAD segments, and copies segment bytes into the isolated
 * 4 KiB U/S=1 user page (with strict bounds checks so no kernel overwrite!).
 */
#ifndef MOONOS_ELF64_H
#define MOONOS_ELF64_H

#include <stdint.h>

typedef struct __attribute__((packed)) {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf64Ehdr;

typedef struct __attribute__((packed)) {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} Elf64Phdr;

/* Loads a single-page PT_LOAD ELF64 image into dst_page[dst_size].
 * Returns 0 on success and sets *out_entry_off to the entry offset inside dst_page.
 * Strict validation rejects malformed headers, wrong arch, or oversized segments. */
static int elf64_load_into_user_page(
    const uint8_t *raw, uint32_t raw_len,
    uint8_t *dst_page, uint32_t dst_size,
    uint32_t *out_entry_off, uint32_t *out_loaded_bytes
) {
    if (!raw || raw_len < sizeof(Elf64Ehdr)) return -1;
    const Elf64Ehdr *eh = (const Elf64Ehdr *)raw;
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L'  || eh->e_ident[3] != 'F') return -2;
    if (eh->e_ident[4] != 2) return -3;        /* ELFCLASS64 */
    if (eh->e_ident[5] != 1) return -4;        /* ELFDATA2LSB */
    if (eh->e_machine != 0x3E) return -5;      /* EM_X86_64 */
    if (eh->e_type != 2 && eh->e_type != 3) return -6; /* ET_EXEC / ET_DYN */
    if (eh->e_phnum == 0 || eh->e_phentsize < sizeof(Elf64Phdr)) return -7;
    if (eh->e_phoff + (uint64_t)eh->e_phnum * eh->e_phentsize > raw_len) return -8;

    for (uint32_t i = 0; i < dst_size; i++) dst_page[i] = 0;

    uint32_t loaded = 0;
    int found_load = 0;
    uint64_t base_vaddr = 0;
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        const Elf64Phdr *ph = (const Elf64Phdr *)(raw + eh->e_phoff + (uint64_t)i * eh->e_phentsize);
        if (ph->p_type != 1) continue; /* PT_LOAD */
        if (ph->p_offset + ph->p_filesz > raw_len) return -9;
        if (ph->p_memsz > dst_size || ph->p_filesz > ph->p_memsz) return -10;
        if (!found_load) { base_vaddr = ph->p_vaddr; found_load = 1; }
        uint64_t dst_off = ph->p_vaddr - base_vaddr;
        if (dst_off + ph->p_memsz > dst_size) return -11;
        for (uint64_t b = 0; b < ph->p_filesz; b++) {
            dst_page[dst_off + b] = raw[ph->p_offset + b];
        }
        loaded += (uint32_t)ph->p_filesz;
    }
    if (!found_load) return -12;
    if (eh->e_entry < base_vaddr || (eh->e_entry - base_vaddr) >= dst_size) return -13;
    *out_entry_off = (uint32_t)(eh->e_entry - base_vaddr);
    *out_loaded_bytes = loaded;
    return 0;
}

#endif
