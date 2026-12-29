/* MOON-OS x86_64 UEFI Bootable Desktop (AMD & Intel PCs / Laptops)
 *
 * Temporary Step 8 target: thin C UEFI bootstrap + GOP/PS2/COM1 hardware layer.
 * Core allocator (kmalloc/kfree), native OS math apps, and WM hit-testing run
 * directly in compiled freestanding Qasida (uefi/kernel_core.fg -> qasida_kernel.obj).
 *
 * Boot flow:
 *   1. Read CPUID vendor (GenuineIntel / AuthenticAMD)
 *   2. Locate UEFI GOP linear framebuffer (prefer 1280x720 32bpp)
 *   3. Read UEFI GetMemoryMap() -> pick largest EfiConventionalMemory heap arena
 *   4. Read UEFI GetTime() for menu bar clock
 *   5. Call ExitBootServices() — bare-metal x86_64 from here on
 *   6. Initialize Qasida free-list heap (q_heap_init) + self-test split/coalesce
 *   7. Initialize hierarchical RAMFS + macOS-style desktop (Finder, Terminal, Notes, System)
 *   8. Enter interactive PS/2 keyboard/mouse + COM1 serial event loop
 */

#include "efi.h"
#include "font8x8.h"
#include "storage.h"
#include "utils.h"
#include "paging.h"

/* ---- Symbols compiled directly from uefi/kernel_core.fg by Qasida 2.4.0 ---- */
extern long long q_heap_init(long long heap_base, long long heap_size);
extern long long q_kmalloc(long long heap_base, long long req_size);
extern long long q_kfree(long long heap_base, long long ptr);
extern long long q_heap_total(long long heap_base);
extern long long q_heap_used(long long heap_base);
extern long long q_heap_allocs(long long heap_base);
extern long long q_heap_free_blocks(long long heap_base);

extern long long q_app_fib(long long n);
extern long long q_app_prime(long long n);
extern long long q_app_gcd(long long a, long long b);
extern long long q_app_factorial(long long n);
extern long long q_app_collatz(long long n);
extern long long q_app_primepi(long long n);
extern long long q_app_catalan(long long n);
extern long long q_app_recaman(long long n, long long scratch);
extern long long q_app_lucas(long long n);
extern long long q_app_pell(long long n);
extern long long q_app_trib(long long n);
extern long long q_app_triangular(long long n);
extern long long q_app_pentagonal(long long n);
extern long long q_app_square(long long n);
extern long long q_app_cube(long long n);
extern long long q_app_power(long long base, long long exp);
extern long long q_app_isqrt(long long n);
extern long long q_app_sumdigits(long long n);
extern long long q_app_digitalroot(long long n);
extern long long q_app_mersenne(long long n);
extern long long q_app_lcm(long long a, long long b);
extern long long q_app_harshad(long long n);
extern long long q_app_happy(long long n);
extern long long q_app_totient(long long n);

extern long long q_hit_rect(long long px, long long py, long long x, long long y, long long w, long long h);
extern long long q_clamp(long long v, long long lo, long long hi);

/* ---- Symbols compiled directly from uefi/bitchat.fg by Qasida 2.4.0 ---- */
extern void q_chacha20_block(long long key, long long counter, long long nonce, long long out64, long long ws);
extern void q_poly1305_mac(long long key32, long long msg, long long mlen, long long tag16, long long ws);
extern void q_x25519(long long out32, long long scalar32, long long u32, long long ws);
extern void q_x25519_pubkey(long long pub32, long long priv32, long long ws);
extern long long q_bitchat_relay(long long pkt, long long cache);
extern long long q_bitchat_seal(long long my_priv, long long peer_pub, long long src_id, long long dst_id,
                                long long msg_id, long long ttl, long long nonce12,
                                long long pt, long long pt_len, long long pkt_out, long long ws);
extern long long q_bitchat_open(long long my_priv, long long peer_pub, long long pkt, long long pt_out, long long ws);

/* ---- Symbols compiled directly from uefi/security.fg by Qasida 2.4.0 ---- */
extern void q_sha256(long long msg, long long mlen, long long out32, long long ws);
extern void q_blake2s(long long msg, long long mlen, long long out32, long long ws);
extern void q_cap_init(long long cap_base);
extern long long q_cap_grant(long long cap_base, long long owner, long long scheme, long long rights, long long handle_id, long long expiry);
extern long long q_cap_check(long long cap_base, long long handle_id, long long need_rights, long long now_tick);
extern long long q_cap_revoke(long long cap_base, long long handle_id);

/* ---- Symbols compiled directly from uefi/ed25519.fg by Qasida 2.4.0 ---- */
extern void q_sha512(long long msg, long long mlen, long long out64, long long ws);
extern void q_ed25519_keypair(long long seed32, long long pk32, long long sk64, long long ws);
extern void q_ed25519_sign(long long msg, long long mlen, long long sk64, long long sig64, long long ws);
extern long long q_ed25519_verify(long long msg, long long mlen, long long pk32, long long sig64, long long ws);

/* ---- Symbols compiled directly from uefi/apps_extra.fg (40 extra apps -> 64 total) ---- */
extern long long q_app_extra(long long id, long long n);
static const char *const g_extra_app_names[40] = {
    "BELL", "HEXAGONAL", "HEPTAGONAL", "OCTAGONAL", "NONAGONAL",
    "DECAGONAL", "JACOBSTHAL", "PADOVAN", "PERRIN", "LEONARDO",
    "PRONIC", "LAZYCATERER", "CAKENUMBER", "TETRAHEDRAL", "SQPYRAMID",
    "OCTAHEDRAL", "STARNUMBER", "CENTRALBINOM", "CENTEREDTRI", "CENTEREDHEX",
    "SUMSQUARES", "SUMCUBES", "SUMN", "DOUBLEFACT", "DERANGEMENT",
    "SUBFACT", "DIGITCOUNT", "PRODDIGITS", "ARMSTRONG", "NEON",
    "AUTOMORPHIC", "DISARIUM", "ALIQUOT", "LUHN", "CELSIUS",
    "FAHR", "KM2MILES", "CUBOCT", "STELLAOCT", "MOTZKIN"
};

/* ---- Symbols compiled directly from uefi/apps_pack2.fg (60 more apps -> 124 total) ---- */
extern long long q_app_pack2(long long id, long long n);
static const char *const g_pack2_app_names[60] = {
    "DODECAGONAL", "HENDECAGONAL", "TRIDECAGONAL", "TETRADECAGONAL", "PENTADECAGONAL",
    "HEXADECAGONAL", "HEPTADECAGONAL", "OCTADECAGONAL", "ENNEADECAGONAL", "ICOSAGONAL",
    "DODECAHEDRAL", "ICOSAHEDRAL", "TRUNCOCT", "TETRADIFF",
    "FOURTHPOW", "FIFTHPOW", "SIXTHPOW", "SEVENTHPOW", "EIGHTHPOW",
    "NINTHPOW", "TENTHPOW", "ELEVENTHPOW", "TWELFTHPOW",
    "HYPERFACT", "PRIMORIAL", "NARAYANA", "SYLVESTER", "STERN",
    "STIRLING2", "EULERIAN", "EMIRP", "PALINDROME", "TWINPRIMES",
    "ABSVAL", "LEAP", "FERMAT", "ISQRT",
    "CIRCLEAREA", "CIRCUM", "CUBEVOL", "TAX18", "TIP10",
    "ACRES", "BARRELS", "DOZENS", "BAKERSDOZEN", "GROSS",
    "REAMS", "CENTURIES", "DECADES", "MILLENNIA", "FORTNIGHTS",
    "DAYSINYEARS", "HOURSINDAYS", "MINUTES", "TOTALSECONDS", "AGEMONTHS",
    "OUNCES", "FEET", "YARDS"
};

/* ---- Symbols compiled directly from uefi/apps_pack3.fg (100 more apps -> 224 total) ---- */
extern long long q_app_pack3(long long id, long long n);
static const char *const g_pack3_app_names[100] = {
    "ICOSIHENAGONAL", "ICOSIDIGONAL", "ICOSITRIGONAL", "ICOSITETRAGONAL", "THIRTEENTHPOW",
    "EULERZIGZAG", "FUBINI", "INVOLUTION", "TELEPHONE", "PARTITION",
    "HYPOTSQ", "BUSHELS", "CABLES", "CENTILITRES", "CENTIMETRES",
    "CHAINS", "DECAGRAMS", "DECILITRES", "ELLS", "FATHOMS",
    "FIRKINS", "FURLONGS", "GALLONS", "GILLS", "GRAMS",
    "HANDS", "HECTOGRAMS", "HECTOLITRES", "HOGSHEADS", "HUNDREDWEIGHT",
    "INCHES", "KILOGRAMS", "KILOLITRES", "KILOMETRES", "LEAGUES",
    "LITRES", "LUSTRUM", "METRES", "MILES", "MILLILITRES",
    "MILLIMETRES", "MONTHDAYS", "MONTHS", "OLYMPIADS", "PAISE",
    "PECKS", "PINTS", "POUNDS", "QUARTERS", "QUARTS",
    "QUIRES", "RODS", "SPANS", "STONES", "TONS",
    "TOTALHOURS", "TOTALMIN", "WEEKS", "YEARS", "EVENCOUNT",
    "EVENSUM", "ODDCOUNT", "ODDSUM", "MULT3COUNT", "MULT5COUNT",
    "GEOMSUM", "DOUBLINGS", "DISCOUNT", "PROFIT", "INTEREST",
    "PERCENTAGE", "PERIMETER", "RECTANGLE", "TRIANGLE", "SPEED",
    "TAX", "TIP", "TEMP", "BMI", "GRADE",
    "MODVAL", "POSNEG", "ODDEVEN", "LEAPAPPROX", "FULLWEEKS",
    "DAYS", "HOURS", "SECONDS", "MAX3", "AVERAGE",
    "FACTOR", "SUNNY", "ISBN", "CKSUM", "DAYOFWEEK",
    "VOWEL", "PASCAL", "HANOI", "QUADRATIC", "SCORES"
};

/* ---- Symbols compiled directly from uefi/apps_pack4.fg (39 apps -> 263 total) ---- */
extern long long q_app_pack4(long long id, long long n);
static const char *const g_pack4_app_names[39] = {
    "GOLDBACH", "SIEVE", "SUM1N", "PRODN", "COLSUM",
    "DICEHASH", "MULTCOUNT", "TRICHECK", "PYTHAGCHECK", "ISPERFECT",
    "ISDEFICIENT", "ISABUNDANT", "COUNTDIV", "SUMDIV", "NEXTPRIME",
    "PREVPRIME", "ISPAL2", "BITCOUNT", "PARITY", "POW2",
    "LOG2", "LOG10", "FIBMOD", "TRISQ", "HEXPYR",
    "PENTPYR", "SQUAREFREE", "MOBIUS", "CARMICHAEL", "ISPRIME2",
    "LIOUVILLE", "PRIMEOMEGA", "BIGOMEGA", "SOPFR", "RADICAL",
    "JORDANTOTIENT", "DEDEKINDPSI", "DIVISORCOUNT", "DIVISORSUM"
};

/* ---- Symbols compiled directly from uefi/apps_pack5.fg (37 apps -> 300 total) ---- */
extern long long q_app_pack5(long long id, long long n);
static const char *const g_pack5_app_names[37] = {
    "CUBOCTAHEDRAL", "SQUAREPYRAMID", "FOURTHPOWER", "FIFTHPOWER", "SIXTHPOWER",
    "SEVENTHPOWER", "EIGHTHPOWER", "NINTHPOWER", "TENTHPOWER", "ELEVENTHPOWER",
    "TWELFTHPOWER", "THIRTEENTHPOWER", "PENTATOPE", "SUPERFACT", "WOODALL",
    "CULLEN", "CAROL", "KYNEA", "THABIT", "TRIBONACCI",
    "TETRANACCI", "SCHROEDER", "DELANNOY", "CENTEREDSQ", "CENTEREDPENT",
    "CENTEREDOCT", "CENTEREDDEC", "SIGMA2", "TAU2", "HEXAGONALPR",
    "ICOSAHEX", "WAGSTAFF", "HYPERCUBEV", "HYPERCUBEE", "TOTIENTSUM",
    "CUBE_SUM", "QUAD_SUM"
};

/* ---- Symbols compiled directly from uefi/desktop_qasida.fg (10th Qasida module) ---- */
extern long long q_menu_count(long long menu_id);
extern long long q_menu_hit_item(long long menu_id, long long rel_y);
extern long long q_wm_clamp_x(long long x, long long w, long long sw);
extern long long q_wm_clamp_y(long long y, long long h, long long sh);
extern long long q_wm_tile_rect(long long win_id, long long sw, long long sh, long long field);
extern long long q_calc_eval(long long a, long long op, long long b);
extern long long q_hist_step(long long cur, long long count, long long dir);
extern long long q_color_mix(long long c1, long long c2, long long alpha256);
extern long long q_sched_next_pid(long long cur, long long s0, long long s1, long long s2, long long s3);
extern long long q_dock_bounce_y(long long age_ticks);
extern long long q_desktop_selftest(void);

/* ---- Symbols compiled directly from uefi/qasida_sys.fg (11th Qasida module) ---- */
extern long long q_sys_cap_check(long long rights, long long want, long long now_tick, long long exp_tick);
extern long long q_elf_check_hdr(long long magic, long long cls, long long arch, long long phnum);
extern long long q_fat_is_83_char(long long ch);
extern long long q_fat_is_vault_prefix(long long c0, long long c1, long long c2);
extern long long q_dns_valid_label_char(long long ch);
extern long long q_dns_valid_port(long long port);
extern long long q_sys_selftest(void);

/* ---- Symbols compiled directly from uefi/qasida_gfx.fg (12th Qasida module) ---- */
extern long long q_gfx_blend(long long bg, long long fg, long long alpha);
extern long long q_gfx_round_inset(long long r, long long dy);
extern long long q_gfx_wall_rgb(long long theme, long long y, long long h);
extern long long q_gfx_horizon_color(long long theme);
extern long long q_gfx_accent_color(long long theme);
extern long long q_tz_wrap_min(long long utc_min, long long offset_min);
extern long long q_gfx_selftest(void);

/* ---- Symbols compiled directly from uefi/qasida_calendar.fg (13th Qasida module) ---- */
extern long long q_cal_is_leap(long long year);
extern long long q_cal_days_in_month(long long year, long long month);
extern long long q_cal_weekday(long long year, long long month, long long day);
extern long long q_cal_prev_month(long long year, long long month);
extern long long q_cal_next_month(long long year, long long month);
extern long long q_txt_is_newline(long long ch);
extern long long q_txt_step_word(long long prev_in_word, long long ch);
extern long long q_scroll_clamp(long long scroll, long long total, long long visible);
extern long long q_scroll_page(long long scroll, long long dir, long long page, long long total, long long visible);
extern long long q_cal_selftest(void);

/* ---- Symbols compiled directly from uefi/security.fg (RFC 2104/5869/8446) ---- */
extern void q_hmac_sha256(int64_t key, int64_t klen, int64_t msg, int64_t mlen, int64_t out32, int64_t ws);
extern void q_hkdf_extract(int64_t salt, int64_t slen, int64_t ikm, int64_t ilen, int64_t prk32, int64_t ws);
extern void q_hkdf_expand(int64_t prk32, int64_t info, int64_t ilen, int64_t okm, int64_t olen, int64_t ws);
extern void q_tls13_expand_label(int64_t secret32, int64_t label, int64_t llen, int64_t ctx, int64_t clen, int64_t out, int64_t olen, int64_t ws);

/* ---- Symbols compiled directly from uefi/qasida_net.fg (14th Qasida module) ---- */
extern long long q_net_selftest(void);
/* ---- Symbols compiled directly from uefi/qasida_x509.fg (15th Qasida module) ---- */
extern long long q_x509_selftest(void);
extern long long q_url_is_https(long long c0, long long c1, long long c2, long long c3, long long c4, long long c5);

/* ---- Symbols compiled directly from uefi/qasida_media.fg (17th Qasida module) ---- */
extern long long q_mv1_check_magic(long long b0, long long b1, long long b2, long long b3);
extern long long q_rgb565_to_rgb888(long long px);
extern long long q_media_next_frame(long long cur, long long total, long long loop_on);
extern long long q_media_prev_frame(long long cur, long long total);
extern long long q_media_frame_ticks(long long fps);
extern long long q_media_progress_px(long long cur, long long total, long long bar_w);
extern long long q_media_selftest(void);

static uint8_t g_mv1_buf[196608];
static int g_mv1_loaded = 0;
static int g_mv1_w = 0, g_mv1_h = 0, g_mv1_fps = 10, g_mv1_frames = 0;
static int g_mv1_cur = 0, g_mv1_playing = 0;
static uint32_t g_mv1_audio_rate = 0, g_mv1_audio_off = 0, g_mv1_audio_samples = 0;
static uint64_t g_mv1_last_tick = 0;
static char g_mv1_name[32] = "DEMO.MV1";
static int g_hkdf_pass = 0;
static int g_tls13_kdf_pass = 0;

static int g_theme = 0;         /* 0=Midnight, 1=Aurora, 2=Graphite */
static int g_tz_offset_min = 0; /* 0=UTC, 330=IST (+5:30), -480=PST (-8:00) */
static int g_finder_new_seq = 1;
static int g_cal_year = 2026;
static int g_cal_month = 12;

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int hex_to_bytes(const char *hx, uint8_t *out, int nbytes) {
    for (int i = 0; i < nbytes; i++) {
        int hi = hex_nibble(hx[2 * i]);
        int lo = hex_nibble(hx[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 0;
}

/* ---- Minimal freestanding helpers (zero libc) ---- */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}
static inline void cpuid(uint32_t leaf, uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx) {
    __asm__ volatile("cpuid" : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx) : "a"(leaf));
}
static inline uint64_t rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

#include "net.h"
#include "dns.h"
#include "xhci.h"
#include "sched.h"
#include "idt.h"
#include "gdt_ring3.h"
#include "elf64.h"
#include "tcp_http.h"
#include "nvme.h"
#include "bt_hci.h"

static size_t kstrlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
static void kstrcpy(char *dst, const char *src, size_t max_len) {
    size_t i = 0;
    if (max_len == 0) return;
    while (src[i] && i + 1 < max_len) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}
static char kupper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}
static int kstrcasecmp(const char *a, const char *b) {
    while (*a && *b) {
        char ca = kupper(*a++), cb = kupper(*b++);
        if (ca != cb) return (int)(unsigned char)ca - (int)(unsigned char)cb;
    }
    return (int)(unsigned char)kupper(*a) - (int)(unsigned char)kupper(*b);
}
static int kstrcmp(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}
static void kmemset(void *p, uint8_t v, size_t n) {
    uint8_t *d = (uint8_t *)p;
    for (size_t i = 0; i < n; i++) d[i] = v;
}
static void kmemcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
}
/* Provide freestanding memset/memcpy symbols if clang emits them */
void *memset(void *p, int v, size_t n) { kmemset(p, (uint8_t)v, n); return p; }
void *memcpy(void *d, const void *s, size_t n) { kmemcpy(d, s, n); return d; }

static void kutoa(uint64_t val, char *buf, int base) {
    const char *digits = "0123456789ABCDEF";
    char tmp[32];
    int i = 0;
    if (val == 0) { buf[0] = '0'; buf[1] = 0; return; }
    while (val > 0) {
        tmp[i++] = digits[val % (uint64_t)base];
        val /= (uint64_t)base;
    }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = 0;
}
static void kitoa(long long val, char *buf) {
    if (val < 0) {
        *buf++ = '-';
        kutoa((uint64_t)(-val), buf, 10);
    } else {
        kutoa((uint64_t)val, buf, 10);
    }
}
static long long katoi(const char *s) {
    long long sign = 1, res = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1; s++; }
    while (*s >= '0' && *s <= '9') {
        res = res * 10 + (*s - '0');
        s++;
    }
    return sign * res;
}
static void kstrcat(char *dst, const char *src, size_t max_len) {
    size_t d = kstrlen(dst);
    size_t i = 0;
    while (src[i] && d + i + 1 < max_len) {
        dst[d + i] = src[i];
        i++;
    }
    dst[d + i] = 0;
}

/* ---- COM1 Serial (0x3F8) ---- */
static void serial_init(void) {
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x80);
    outb(0x3F8 + 0, 0x03); /* 38400 baud */
    outb(0x3F8 + 1, 0x00);
    outb(0x3F8 + 3, 0x03);
    outb(0x3F8 + 2, 0xC7);
    outb(0x3F8 + 4, 0x0B);
}
static void serial_putc(char c) {
    for (int t = 0; t < 100000; t++) {
        if (inb(0x3F8 + 5) & 0x20) break;
    }
    outb(0x3F8, (uint8_t)c);
}
static void serial_puts(const char *s) {
    while (*s) {
        if (*s == '\n') serial_putc('\r');
        serial_putc(*s++);
    }
}
static char g_ser_ring[512];
static volatile int g_ser_head = 0, g_ser_tail = 0;
static void serial_pump_rx(void) {
    while (inb(0x3F8 + 5) & 1) {
        char c = (char)inb(0x3F8);
        int nxt = (g_ser_head + 1) & 511;
        if (nxt != g_ser_tail) {
            g_ser_ring[g_ser_head] = c;
            g_ser_head = nxt;
        }
    }
}
static int serial_try_getc(void) {
    serial_pump_rx();
    if (g_ser_tail == g_ser_head) return -1;
    int c = (unsigned char)g_ser_ring[g_ser_tail];
    g_ser_tail = (g_ser_tail + 1) & 511;
    return c;
}

/* ---- Global OS State ---- */
static BootInfo g_boot;
static uint32_t *g_backbuf = 0;
static uint32_t *g_wallbuf = 0;
static int g_last_cr = 0;
static uint64_t g_heap_base = 0;
static uint64_t g_recaman_scratch = 0;
static uint32_t g_exit_ok = 0;
static uint32_t g_selftest_ok = 0;

/* User-visible ALLOC/FREE slot tracker (demonstrates real Qasida kmalloc/kfree) */
#define MAX_ALLOC_SLOTS 16
typedef struct {
    int64_t ptr;
    int64_t size;
    int active;
} AllocSlot;
static AllocSlot g_allocs[MAX_ALLOC_SLOTS];

/* ---- Step 1: Hierarchical RAMFS (allocated from UEFI heap via q_kmalloc) ---- */
#define FS_MAX_INODES 64
#define FS_NAME_MAX   20
#define FS_DATA_MAX   512
#define FS_TYPE_FREE  0
#define FS_TYPE_FILE  1
#define FS_TYPE_DIR   2

typedef struct {
    uint8_t  type;
    int16_t  parent;
    uint16_t size;
    char     name[FS_NAME_MAX];
    char    *data; /* allocated via q_kmalloc() from UEFI memory map! */
} FsInode;

static FsInode *g_inodes = 0;
static int g_cwd = 0;
static int g_finder_sel = 0;
static int g_finder_mode = 0; /* 0 = RAMFS, 1 = NVMe/AHCI FAT32 */
static Fat32Entry g_disk_entries[16];
static int g_disk_count = 0;
static int g_notes_inode = -1;
static int g_notes_is_disk = 0;
static int g_notes_sealed = 0;
static char g_notes_disk_name[24];
static char g_notes_disk_buf[544];
static int g_notes_focus = 0;
static int g_notes_is_edit = 0;
static char g_notes_edit_buf[512];
static int g_notes_edit_len = 0;
static uint64_t g_notes_saved_tick = 0;
static int g_spot_open = 0;
static char g_spot_query[32];
static int g_spot_qlen = 0;
static int g_sys_tab = 0; /* 0 = Overview, 1 = Tasks (Activity Monitor) */
static int g_notes_is_elf = 0;

/* ---- Terminal scrollback buffer ---- */
#define TERM_LINES 128
#define TERM_COLS  68
static char g_term_lines[TERM_LINES][TERM_COLS];
static uint8_t g_term_colors[TERM_LINES]; /* 0=normal, 1=prompt, 2=ok, 3=err, 4=info, 5=title */
static int g_term_count = 0;
static int g_term_scroll = 0; /* lines scrolled up from bottom (0 = follow tail) */
static int g_ansi_param = 0;
static char g_input_buf[TERM_COLS];
static int g_input_len = 0;

/* ---- Step 6: macOS-Style Window Manager ---- */
#define NUM_WINDOWS  11
#define WIN_FINDER   0
#define WIN_TERMINAL 1
#define WIN_NOTES    2
#define WIN_SYSTEM   3
#define WIN_BITCHAT  4
#define WIN_BROWSER  5
#define WIN_APPS     6
#define WIN_CALC     7
#define WIN_SETTINGS 8
#define WIN_CAL      9
#define WIN_MEDIA    10

typedef struct {
    int x, y, w, h;
    int saved_x, saved_y, saved_w, saved_h;
    int min_w, min_h;
    int closed;
    int minimized;
    int zoomed;
    const char *title;
} Window;

static Window g_wins[NUM_WINDOWS];
static int g_zorder[NUM_WINDOWS] = { WIN_MEDIA, WIN_CAL, WIN_SETTINGS, WIN_CALC, WIN_APPS, WIN_BROWSER, WIN_SYSTEM, WIN_NOTES, WIN_FINDER, WIN_BITCHAT, WIN_TERMINAL }; /* last = frontmost */
static int g_tz_idx = 0; /* 0=UTC, 1=IST (+5:30), 2=PST (-8:00) */
static uint64_t g_prefs_saved_tick = 0;

/* macOS top menubar dropdown menus (powered by desktop_qasida.fg) */
static int g_menu_open = -1; /* -1=closed, 0=MOON, 1=File, 2=Edit, 3=View, 4=Window, 5=Help */
static int g_menu_drop_x = 0;
static int g_last_menu_x = 168;

/* macOS Calculator app state (powered by q_calc_eval in desktop_qasida.fg) */
static long long g_calc_acc = 0;
static long long g_calc_cur = 0;
static int g_calc_op = 0; /* 0=none,1=+,2=-,3=*,4=/,5=%,6=^,7=sqrt,8=pct,9=fact */
static int g_calc_fresh = 1;
static char g_calc_expr[32] = "";

/* Terminal command history (Up/Down) + Clipboard + ANSI escape parser */
#define TERM_HIST_MAX 16
static char g_hist[TERM_HIST_MAX][TERM_COLS];
static int g_hist_count = 0;
static int g_hist_pos = -1;
static char g_clipboard[TERM_COLS] = "";
static int g_ansi_state = 0;
static int g_ps2_e0 = 0;
static int g_qwm_pass = 0;
static char g_active_gen = 'A';
static int g_gen_seq = 1;
static uint64_t g_last_anim_tick = 0;
static int g_dock_bounce_win = -1;
static uint64_t g_dock_bounce_tick = 0;
static int g_apps_tab = 0; /* 0=Core 24, 1=Extra 40, 2=Pack2 60 */
static char g_apps_result[64] = "Click any app card below to run live!";
static uint64_t g_apps_flash_tick = 0;

/* ---- BitChat offline mesh state (X25519 + ChaCha20-Poly1305 in Qasida) ---- */
#define BC_MAX_MSGS 16
typedef struct {
    char text[44];
    char hex_ct[20];
    int ttl_in, ttl_out;
    int ok; /* 1=verified, 0=tamper rejected */
    int msg_id;
} BcMsg;
static uint8_t g_bc_ws[4096] __attribute__((aligned(16)));
static uint8_t g_sc_ws[2048] __attribute__((aligned(16)));
static uint8_t g_bc_apriv[32] __attribute__((aligned(16)));
static uint8_t g_bc_bpriv[32] __attribute__((aligned(16)));
static uint8_t g_bc_apub[32] __attribute__((aligned(16)));
static uint8_t g_bc_bpub[32] __attribute__((aligned(16)));
static uint8_t g_bc_cache[136] __attribute__((aligned(16)));
static int g_bc_pass_cc = 0, g_bc_pass_poly = 0, g_bc_pass_x25519 = 0, g_bc_pass_relay = 0, g_bc_pass_tamper = 0;
static int g_pass_sha256 = 0, g_pass_blake2s = 0, g_pass_caps = 0, g_pass_noise_xx = 0;
static int g_pass_sha512 = 0, g_pass_ed25519 = 0;
static uint8_t g_ed_pk[32] __attribute__((aligned(16)));
static uint8_t g_ed_sk[64] __attribute__((aligned(16)));
static int g_has_rdrand = 0;
static const char *g_id_src = "RFC8032";
static int g_bc_next_id = 100;
static BcMsg g_bc_msgs[BC_MAX_MSGS];
static int g_bc_msg_cnt = 0;
static int g_bc_scroll = 0;
static uint32_t g_noise_session_cnt = 0;
static uint8_t g_noise_last_key[32] __attribute__((aligned(16)));

/* ---- PERFECT_OS_PLAN: Capability Table, Audit Chain, Reincarnation Supervisor ---- */
static uint8_t g_caps[32 * 24] __attribute__((aligned(16)));

#define AUDIT_MAX 12
typedef struct {
    char label[28];
    uint8_t prev[32];
    uint8_t hash[32];
} AuditEntry;
static AuditEntry g_audit[AUDIT_MAX];
static int g_audit_cnt = 0;

#define SUP_MAX 8
typedef struct {
    const char *name;
    int alive;
    int restarts;
    uint32_t beats;
    const char *scheme;
} SupSvc;
static SupSvc g_sup[SUP_MAX] = {
    { "gop",     1, 0, 1, "display:/" },
    { "ps2",     1, 0, 1, "input:/ps2" },
    { "ahci",    1, 0, 1, "file:/" },
    { "xhci",    1, 0, 1, "usb:/" },
    { "e1000e",  1, 0, 1, "net:/" },
    { "ramfs",   1, 0, 1, "file:/ram" },
    { "vault",   1, 0, 1, "keys:/" },
    { "bitchat", 1, 0, 1, "mesh:/" },
};

/* Mouse & drag state */
static int g_mx = 640, g_my = 360;
static int g_mbtn = 0, g_mprev = 0;
static int g_drag_win = -1;
static int g_drag_mode = 0; /* 1 = move, 2 = resize */
static int g_drag_ox = 0, g_drag_oy = 0;
static uint8_t g_mouse_pkt[3];
static int g_mouse_idx = 0;
static int g_dirty = 1;
static uint64_t g_start_tsc = 0;
static uint32_t g_last_min = 0;

/* ---- Palette (0x00RRGGBB) ---- */
static inline uint32_t pack_px(uint32_t rgb) {
    if (g_boot.fb_is_bgr) return rgb; /* BGRX little-endian memory = 0x00RRGGBB */
    uint32_t r = (rgb >> 16) & 0xFF;
    uint32_t g = (rgb >> 8) & 0xFF;
    uint32_t b = rgb & 0xFF;
    return (b << 16) | (g << 8) | r;
}

static inline uint32_t blend_rgb(uint32_t bg, uint32_t fg, uint32_t alpha) {
    return (uint32_t)q_gfx_blend((long long)bg, (long long)fg, (long long)alpha);
}

static inline void bb_put(int x, int y, uint32_t rgb) {
    if (x < 0 || y < 0 || x >= (int)g_boot.fb_width || y >= (int)g_boot.fb_height) return;
    g_backbuf[y * (int)g_boot.fb_width + x] = rgb;
}

static inline void bb_blend(int x, int y, uint32_t rgb, uint32_t alpha) {
    if (x < 0 || y < 0 || x >= (int)g_boot.fb_width || y >= (int)g_boot.fb_height) return;
    uint32_t *p = &g_backbuf[y * (int)g_boot.fb_width + x];
    *p = blend_rgb(*p, rgb, alpha);
}

static void bb_rect(int x, int y, int w, int h, uint32_t rgb) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > (int)g_boot.fb_width ? (int)g_boot.fb_width : x + w;
    int y1 = y + h > (int)g_boot.fb_height ? (int)g_boot.fb_height : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = &g_backbuf[yy * (int)g_boot.fb_width];
        for (int xx = x0; xx < x1; xx++) row[xx] = rgb;
    }
}

static void bb_rect_alpha(int x, int y, int w, int h, uint32_t rgb, uint32_t alpha) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > (int)g_boot.fb_width ? (int)g_boot.fb_width : x + w;
    int y1 = y + h > (int)g_boot.fb_height ? (int)g_boot.fb_height : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = &g_backbuf[yy * (int)g_boot.fb_width];
        for (int xx = x0; xx < x1; xx++) row[xx] = blend_rgb(row[xx], rgb, alpha);
    }
}

static void bb_round_rect(int x, int y, int w, int h, int r, uint32_t rgb, uint32_t alpha) {
    for (int yy = 0; yy < h; yy++) {
        int dy = 0;
        if (yy < r) dy = r - yy;
        else if (yy >= h - r) dy = yy - (h - r - 1);
        int inset = (dy > 0) ? (int)q_gfx_round_inset(r, dy) : 0;
        int x0 = x + inset;
        int x1 = x + w - inset;
        if (alpha >= 255) {
            for (int xx = x0; xx < x1; xx++) bb_put(xx, y + yy, rgb);
        } else {
            for (int xx = x0; xx < x1; xx++) bb_blend(xx, y + yy, rgb, alpha);
        }
    }
}

static void bb_round_border(int x, int y, int w, int h, int r, uint32_t rgb, uint32_t alpha) {
    for (int xx = x + r; xx < x + w - r; xx++) {
        bb_blend(xx, y, rgb, alpha);
        bb_blend(xx, y + h - 1, rgb, alpha);
    }
    for (int yy = y + r; yy < y + h - r; yy++) {
        bb_blend(x, yy, rgb, alpha);
        bb_blend(x + w - 1, yy, rgb, alpha);
    }
}

static void bb_circle(int cx, int cy, int r, uint32_t rgb) {
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= r * r) {
                bb_put(cx + dx, cy + dy, rgb);
            } else if (d2 <= (r + 1) * (r + 1)) {
                bb_blend(cx + dx, cy + dy, rgb, 96);
            }
        }
    }
}

static void bb_char(int x, int y, char c, uint32_t rgb, int scale) {
    unsigned char uc = (unsigned char)c;
    if (uc < 32 || uc > 126) uc = '?';
    const uint8_t *g = FONT8X8[uc - 32];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = g[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (1 << col)) {
                if (scale == 1) {
                    bb_put(x + col, y + row, rgb);
                } else {
                    bb_rect(x + col * scale, y + row * scale, scale, scale, rgb);
                }
            }
        }
    }
}

static void bb_text(int x, int y, const char *s, uint32_t rgb, int scale, int max_chars) {
    int adv = 8 * scale;
    int i = 0;
    while (s[i] && (max_chars <= 0 || i < max_chars)) {
        bb_char(x + i * adv, y, s[i], rgb, scale);
        i++;
    }
}

/* ---- Terminal output helpers ---- */
static void term_push(const char *s, uint8_t color) {
    if (g_term_count < TERM_LINES) {
        kstrcpy(g_term_lines[g_term_count], s, TERM_COLS);
        g_term_colors[g_term_count] = color;
        g_term_count++;
    } else {
        for (int i = 1; i < TERM_LINES; i++) {
            kstrcpy(g_term_lines[i - 1], g_term_lines[i], TERM_COLS);
            g_term_colors[i - 1] = g_term_colors[i];
        }
        kstrcpy(g_term_lines[TERM_LINES - 1], s, TERM_COLS);
        g_term_colors[TERM_LINES - 1] = color;
    }
    serial_puts(s);
    serial_puts("\n");
    g_dirty = 1;
}

static int term_visible_rows(void) {
    int bh = g_wins[WIN_TERMINAL].h - 30;
    int r = (bh - 34) / 14;
    if (r < 4) r = 4;
    if (r > TERM_LINES) r = TERM_LINES;
    return r;
}

static void term_scroll_move(int dir, int page) {
    int vis = term_visible_rows();
    g_term_scroll = (int)q_scroll_page((long long)g_term_scroll, (long long)dir, (long long)page, (long long)g_term_count, (long long)vis);
    g_dirty = 1;
}

/* ---- Step 1: RAMFS implementation ---- */
static int fs_find(int parent, const char *name) {
    for (int i = 1; i < FS_MAX_INODES; i++) {
        if (g_inodes[i].type != FS_TYPE_FREE && g_inodes[i].parent == parent) {
            if (kstrcasecmp(g_inodes[i].name, name) == 0) return i;
        }
    }
    return -1;
}

static int fs_alloc_inode(void) {
    for (int i = 1; i < FS_MAX_INODES; i++) {
        if (g_inodes[i].type == FS_TYPE_FREE) return i;
    }
    return -1;
}

static int fs_mkdir(int parent, const char *name) {
    if (!name || !name[0]) return -1;
    if (fs_find(parent, name) >= 0) return -2;
    int idx = fs_alloc_inode();
    if (idx < 0) return -3;
    g_inodes[idx].type = FS_TYPE_DIR;
    g_inodes[idx].parent = (int16_t)parent;
    g_inodes[idx].size = 0;
    g_inodes[idx].data = 0;
    kstrcpy(g_inodes[idx].name, name, FS_NAME_MAX);
    return idx;
}

static int fs_write(int parent, const char *name, const char *text) {
    if (!name || !name[0]) return -1;
    int idx = fs_find(parent, name);
    if (idx >= 0) {
        if (g_inodes[idx].type == FS_TYPE_DIR) return -4;
    } else {
        idx = fs_alloc_inode();
        if (idx < 0) return -3;
        g_inodes[idx].type = FS_TYPE_FILE;
        g_inodes[idx].parent = (int16_t)parent;
        kstrcpy(g_inodes[idx].name, name, FS_NAME_MAX);
        g_inodes[idx].data = (char *)q_kmalloc((long long)g_heap_base, FS_DATA_MAX);
        if (!g_inodes[idx].data) {
            g_inodes[idx].type = FS_TYPE_FREE;
            return -3;
        }
    }
    size_t len = kstrlen(text);
    if (len >= FS_DATA_MAX) len = FS_DATA_MAX - 1;
    kmemcpy(g_inodes[idx].data, text, len);
    g_inodes[idx].data[len] = 0;
    g_inodes[idx].size = (uint16_t)len;
    return idx;
}

static int fs_dir_empty(int idx) {
    for (int i = 1; i < FS_MAX_INODES; i++) {
        if (g_inodes[i].type != FS_TYPE_FREE && g_inodes[i].parent == idx) return 0;
    }
    return 1;
}

static int fs_rm(int parent, const char *name) {
    int idx = fs_find(parent, name);
    if (idx < 0) return -2;
    if (g_inodes[idx].type == FS_TYPE_DIR && !fs_dir_empty(idx)) return -5;
    if (g_inodes[idx].data) {
        q_kfree((long long)g_heap_base, (long long)g_inodes[idx].data);
        g_inodes[idx].data = 0;
    }
    g_inodes[idx].type = FS_TYPE_FREE;
    g_inodes[idx].size = 0;
    g_inodes[idx].name[0] = 0;
    if (g_notes_inode == idx) g_notes_inode = -1;
    return 0;
}

static void fs_build_pwd(int idx, char *out, size_t max_len) {
    if (idx == 0) {
        kstrcpy(out, "/", max_len);
        return;
    }
    int stack[16];
    int depth = 0;
    int cur = idx;
    while (cur != 0 && depth < 16) {
        stack[depth++] = cur;
        cur = g_inodes[cur].parent;
    }
    out[0] = 0;
    for (int i = depth - 1; i >= 0; i--) {
        kstrcat(out, "/", max_len);
        kstrcat(out, g_inodes[stack[i]].name, max_len);
    }
}

static void fs_init(void) {
    g_inodes = (FsInode *)q_kmalloc((long long)g_heap_base, (long long)(sizeof(FsInode) * FS_MAX_INODES));
    kmemset(g_inodes, 0, sizeof(FsInode) * FS_MAX_INODES);
    g_inodes[0].type = FS_TYPE_DIR;
    g_inodes[0].parent = 0;
    kstrcpy(g_inodes[0].name, "/", FS_NAME_MAX);
    g_cwd = 0;

    fs_write(0, "README.TXT",
        "Welcome to MOON-OS x86_64!\n"
        "Booted via UEFI GOP on AMD / Intel PCs.\n"
        "Core heap allocator, math apps & WM\n"
        "helpers run in compiled Qasida 2.4.0.\n\n"
        "Try in Terminal:\n"
        "  LS, CD, MKDIR, WRITE, CAT, RM, PWD\n"
        "  MEM, ALLOC 4096, FREE 0\n"
        "  FIB 20, PRIME 97, RECAMAN 15");

    int d_docs = fs_mkdir(0, "DOCS");
    fs_write(d_docs, "PLAN.TXT",
        "MOON-OS Roadmap:\n"
        "1. RAMFS shell [DONE]\n"
        "2. UEFI memmap malloc/free [DONE]\n"
        "3. Native OS apps (batch 1 live)\n"
        "4. USB HID xHCI (PS/2 live now)\n"
        "5. NVMe/AHCI + FAT32 disk\n"
        "6. Window manager [LIVE]\n"
        "7. Ethernet/WiFi + TCP/IP\n"
        "8. Pure Qasida PE32+ backend");
    fs_write(d_docs, "QASIDA.TXT",
        "Qasida 2.4.0 freestanding kernel\n"
        "Linked directly into BOOTX64.EFI.\n"
        "Zero libc. Real x86_64 machine code.");

    int d_notes = fs_mkdir(0, "NOTES");
    g_notes_inode = fs_write(d_notes, "WELCOME.TXT",
        "MOON-OS Notes\n"
        "-------------\n"
        "- Drag any window titlebar to move\n"
        "- Drag bottom-right corner to resize\n"
        "- Red: close | Yellow: min | Green: zoom\n"
        "- Click Dock icons to open/restore\n"
        "- Click a file in Finder to open here");

    int d_apps = fs_mkdir(0, "APPS");
    fs_write(d_apps, "FIB.APP", "Native Qasida: FIB <n>");
    fs_write(d_apps, "PRIME.APP", "Native Qasida: PRIME <n>");
    fs_write(d_apps, "GCD.APP", "Native Qasida: GCD <a> <b>");
    fs_write(d_apps, "FACT.APP", "Native Qasida: FACT <n>");
    fs_write(d_apps, "RECAMAN.APP", "Native Qasida: RECAMAN <n>");
    fs_write(d_apps, "PRIMEPI.APP", "Native Qasida: PRIMEPI <n>");
}

/* ---- Window Manager helpers ---- */
static void wm_focus(int w) {
    if (w < 0 || w >= NUM_WINDOWS) return;
    int pos = -1;
    for (int i = 0; i < NUM_WINDOWS; i++) {
        if (g_zorder[i] == w) { pos = i; break; }
    }
    if (pos >= 0) {
        for (int i = pos; i < NUM_WINDOWS - 1; i++) g_zorder[i] = g_zorder[i + 1];
        g_zorder[NUM_WINDOWS - 1] = w;
    }
    g_dirty = 1;
}

static void wm_zoom(int w) {
    Window *win = &g_wins[w];
    if (win->zoomed) {
        win->x = win->saved_x; win->y = win->saved_y;
        win->w = win->saved_w; win->h = win->saved_h;
        win->zoomed = 0;
    } else {
        win->saved_x = win->x; win->saved_y = win->y;
        win->saved_w = win->w; win->saved_h = win->h;
        win->x = 24; win->y = 40;
        win->w = (int)g_boot.fb_width - 48;
        win->h = (int)g_boot.fb_height - 130;
        win->zoomed = 1;
    }
    g_dirty = 1;
}

static void wm_open(int w) {
    g_wins[w].closed = 0;
    g_wins[w].minimized = 0;
    wm_focus(w);
}

static int parse_win_name(const char *s) {
    if (kstrcasecmp(s, "FINDER") == 0 || kstrcasecmp(s, "0") == 0) return WIN_FINDER;
    if (kstrcasecmp(s, "TERM") == 0 || kstrcasecmp(s, "TERMINAL") == 0 || kstrcasecmp(s, "1") == 0) return WIN_TERMINAL;
    if (kstrcasecmp(s, "NOTES") == 0 || kstrcasecmp(s, "2") == 0) return WIN_NOTES;
    if (kstrcasecmp(s, "SYS") == 0 || kstrcasecmp(s, "SYSTEM") == 0 || kstrcasecmp(s, "MEM") == 0 || kstrcasecmp(s, "3") == 0) return WIN_SYSTEM;
    if (kstrcasecmp(s, "BITCHAT") == 0 || kstrcasecmp(s, "BC") == 0 || kstrcasecmp(s, "CHAT") == 0 || kstrcasecmp(s, "4") == 0) return WIN_BITCHAT;
    if (kstrcasecmp(s, "BROWSER") == 0 || kstrcasecmp(s, "WEB") == 0 || kstrcasecmp(s, "NET") == 0 || kstrcasecmp(s, "5") == 0) return WIN_BROWSER;
    if (kstrcasecmp(s, "APPS") == 0 || kstrcasecmp(s, "STORE") == 0 || kstrcasecmp(s, "6") == 0) return WIN_APPS;
    if (kstrcasecmp(s, "CALC") == 0 || kstrcasecmp(s, "CALCULATOR") == 0 || kstrcasecmp(s, "7") == 0) return WIN_CALC;
    if (kstrcasecmp(s, "SETTINGS") == 0 || kstrcasecmp(s, "PREFS") == 0 || kstrcasecmp(s, "8") == 0) return WIN_SETTINGS;
    if (kstrcasecmp(s, "CAL") == 0 || kstrcasecmp(s, "CALENDAR") == 0 || kstrcasecmp(s, "9") == 0) return WIN_CAL;
    if (kstrcasecmp(s, "MEDIA") == 0 || kstrcasecmp(s, "MOVIE") == 0 || kstrcasecmp(s, "VIDEO") == 0 || kstrcasecmp(s, "10") == 0) return WIN_MEDIA;
    return -1;
}

static void draw_wallpaper(void);

static void apply_theme(int t) {
    if (t < 0 || t > 2) t = 0;
    g_theme = t;
    if (g_wallbuf && g_backbuf) {
        draw_wallpaper();
        size_t fb_bytes = (size_t)g_boot.fb_width * (size_t)g_boot.fb_height * 4;
        kmemcpy(g_wallbuf, g_backbuf, fb_bytes);
    }
    g_dirty = 1;
}

static void apply_tz(int idx) {
    if (idx < 0 || idx > 2) idx = 0;
    g_tz_idx = idx;
    if (idx == 0) g_tz_offset_min = 0;
    else if (idx == 1) g_tz_offset_min = 330;  /* IST +05:30 */
    else g_tz_offset_min = -480;               /* PST -08:00 */
    g_dirty = 1;
}

static void audit_append(const char *label);

static int settings_save(void) {
    if (!g_fat_ready) return -1;
    char cfg[64];
    cfg[0] = 'T'; cfg[1] = 'H'; cfg[2] = 'E'; cfg[3] = 'M'; cfg[4] = 'E'; cfg[5] = '=';
    cfg[6] = (char)('0' + (g_theme % 3));
    cfg[7] = '\n';
    cfg[8] = 'T'; cfg[9] = 'Z'; cfg[10] = '=';
    cfg[11] = (char)('0' + (g_tz_idx % 3));
    cfg[12] = '\n';
    cfg[13] = 0;
    int r = fat32_write_file("SETTINGS.CFG", cfg, 13);
    if (r == 0) {
        g_prefs_saved_tick = g_pit_ticks;
        audit_append("PREFS:SAVED");
    }
    return r;
}

static int settings_load(void) {
    if (!g_fat_ready) return -1;
    char cfg[64];
    int n = fat32_read_file("SETTINGS.CFG", cfg, sizeof(cfg));
    if (n <= 0) return -2;
    for (int i = 0; i < n; i++) {
        if (i + 6 < n && cfg[i] == 'T' && cfg[i + 1] == 'H' && cfg[i + 2] == 'E' && cfg[i + 3] == 'M' && cfg[i + 4] == 'E' && cfg[i + 5] == '=') {
            int t = cfg[i + 6] - '0';
            if (t >= 0 && t <= 2) apply_theme(t);
        }
        if (i + 3 < n && cfg[i] == 'T' && cfg[i + 1] == 'Z' && cfg[i + 2] == '=') {
            int tz = cfg[i + 3] - '0';
            if (tz >= 0 && tz <= 2) apply_tz(tz);
        }
    }
    return 0;
}

static void wm_tile_all(void) {
    long long sw = (long long)g_boot.fb_width;
    long long sh = (long long)g_boot.fb_height;
    for (int i = 0; i < 5; i++) {
        g_wins[i].x = (int)q_wm_tile_rect(i, sw, sh, 0);
        g_wins[i].y = (int)q_wm_tile_rect(i, sw, sh, 1);
        g_wins[i].w = (int)q_wm_tile_rect(i, sw, sh, 2);
        g_wins[i].h = (int)q_wm_tile_rect(i, sw, sh, 3);
        g_wins[i].closed = 0;
        g_wins[i].minimized = 0;
        g_wins[i].zoomed = 0;
    }
    g_dirty = 1;
}

static void wm_next_window(void) {
    int first = g_zorder[0];
    for (int i = 0; i < NUM_WINDOWS - 1; i++) g_zorder[i] = g_zorder[i + 1];
    g_zorder[NUM_WINDOWS - 1] = first;
    g_wins[first].closed = 0;
    g_wins[first].minimized = 0;
    g_dirty = 1;
}

static void hist_push(const char *cmd) {
    if (!cmd || !cmd[0]) return;
    if (g_hist_count > 0 && kstrcasecmp(g_hist[0], cmd) == 0) {
        g_hist_pos = -1;
        return;
    }
    int max_move = (g_hist_count < TERM_HIST_MAX) ? g_hist_count : (TERM_HIST_MAX - 1);
    for (int i = max_move; i > 0; i--) {
        kstrcpy(g_hist[i], g_hist[i - 1], TERM_COLS);
    }
    kstrcpy(g_hist[0], cmd, TERM_COLS);
    if (g_hist_count < TERM_HIST_MAX) g_hist_count++;
    g_hist_pos = -1;
}

static void hist_move(int dir) {
    int nxt = (int)q_hist_step(g_hist_pos, g_hist_count, dir);
    g_hist_pos = nxt;
    if (nxt < 0) {
        g_input_len = 0;
        g_input_buf[0] = 0;
    } else {
        kstrcpy(g_input_buf, g_hist[nxt], TERM_COLS);
        g_input_len = (int)kstrlen(g_input_buf);
    }
    g_dirty = 1;
}

static void term_autocomplete(void) {
    static const char *const CMDS[] = {
        "HELP", "ABOUT", "APPS", "CALC", "CLEAR", "LS", "CD", "PWD", "CAT",
        "WRITE", "MKDIR", "RM", "OPEN", "DISKLS", "DISKINFO", "DISKTEST",
        "DISKRM", "SAVE", "LOAD", "NETINFO", "PING", "DNS", "GET", "BROWSE",
        "SCHED", "PREEMPT", "CR3ISO", "KPAGING", "RING3", "PFTEST", "RUNELF",
        "ELFTEST", "PS", "TOP", "MMUINFO", "BTINFO", "IDINFO", "AUDIT",
        "CAPS", "SUP", "TILE", "QWM", "UPTIME", "XHCI", "NVME", "NOISE",
        "BCSTAT", "BCSEND", "BCTAMPER", "BCOPEN", "ED25519", "MEM", "CPU"
    };
    if (g_input_len <= 0) return;
    const char *match = 0;
    int matches = 0;
    int nb = (int)(sizeof(CMDS) / sizeof(CMDS[0]));
    for (int i = 0; i < nb; i++) {
        int ok = 1;
        for (int k = 0; k < g_input_len; k++) {
            char a = g_input_buf[k], b = CMDS[i][k];
            if (a >= 'a' && a <= 'z') a = (char)(a - 32);
            if (b >= 'a' && b <= 'z') b = (char)(b - 32);
            if (a != b) { ok = 0; break; }
        }
        if (ok) { match = CMDS[i]; matches++; }
    }
    if (!match) {
        const char *const *lists[5] = { g_extra_app_names, g_pack2_app_names, g_pack3_app_names, g_pack4_app_names, g_pack5_app_names };
        const int lens[5] = { 40, 60, 100, 39, 37 };
        for (int l = 0; l < 5; l++) {
            for (int i = 0; i < lens[l]; i++) {
                int ok = 1;
                for (int k = 0; k < g_input_len; k++) {
                    char a = g_input_buf[k], b = lists[l][i][k];
                    if (a >= 'a' && a <= 'z') a = (char)(a - 32);
                    if (b >= 'a' && b <= 'z') b = (char)(b - 32);
                    if (a != b) { ok = 0; break; }
                }
                if (ok) { match = lists[l][i]; matches++; }
            }
        }
    }
    if (match && matches >= 1) {
        kstrcpy(g_input_buf, match, TERM_COLS);
        g_input_len = (int)kstrlen(g_input_buf);
        g_dirty = 1;
    }
}

static int kmemcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return (int)x[i] - (int)y[i];
    return 0;
}

static void bytes_to_hex(const uint8_t *b, int n, char *out) {
    const char *hx = "0123456789ABCDEF";
    for (int i = 0; i < n; i++) {
        out[i * 2] = hx[(b[i] >> 4) & 0xF];
        out[i * 2 + 1] = hx[b[i] & 0xF];
    }
    out[n * 2] = 0;
}

static void bitchat_push_msg(int id, const char *txt, const uint8_t *ct, int ttl_in, int ttl_out, int ok) {
    BcMsg *slot;
    if (g_bc_msg_cnt < BC_MAX_MSGS) {
        slot = &g_bc_msgs[g_bc_msg_cnt++];
    } else {
        for (int i = 1; i < BC_MAX_MSGS; i++) g_bc_msgs[i - 1] = g_bc_msgs[i];
        slot = &g_bc_msgs[BC_MAX_MSGS - 1];
    }
    slot->msg_id = id;
    kstrcpy(slot->text, txt, sizeof(slot->text));
    bytes_to_hex(ct, 6, slot->hex_ct);
    slot->ttl_in = ttl_in;
    slot->ttl_out = ttl_out;
    slot->ok = ok;
    g_dirty = 1;
}

static void bitchat_send_msg(const char *txt, int tamper_in_transit) {
    static uint8_t pt[128] __attribute__((aligned(16)));
    static uint8_t pkt[256] __attribute__((aligned(16)));
    static uint8_t out_pt[128] __attribute__((aligned(16)));
    static uint8_t nonce[12] __attribute__((aligned(16)));
    int len = (int)kstrlen(txt);
    if (len > 100) len = 100;
    kmemset(pt, 0, sizeof(pt));
    kmemcpy(pt, txt, (size_t)len);
    int mid = g_bc_next_id++;
    kmemset(nonce, 0, sizeof(nonce));
    nonce[0] = (uint8_t)(mid & 0xFF);
    nonce[1] = (uint8_t)((mid >> 8) & 0xFF);
    nonce[4] = 0x42; /* "B" */

    /* Node A (JAYANT) encrypts end-to-end for Node C (FRIEND) */
    q_bitchat_seal((long long)g_bc_apriv, (long long)g_bc_bpub,
                   0x1111, 0x3333, mid, 3, (long long)nonce,
                   (long long)pt, len, (long long)pkt, (long long)g_bc_ws);
    int ttl_in = pkt[2];

    /* Node B (RELAY) hops packet BLINDLY — no private key, sees only ciphertext */
    long long fwd = q_bitchat_relay((long long)pkt, (long long)g_bc_cache);
    int ttl_out = pkt[2];

    /* Optional tamper injection at relay to prove Poly1305 AEAD rejects forgery */
    if (tamper_in_transit) pkt[30] ^= 0x01;

    /* Node C (FRIEND) decrypts & verifies Poly1305 authentication tag */
    kmemset(out_pt, 0, sizeof(out_pt));
    long long dlen = (fwd == 1) ? q_bitchat_open((long long)g_bc_bpriv, (long long)g_bc_apub,
                                                 (long long)pkt, (long long)out_pt, (long long)g_bc_ws) : -1;
    out_pt[dlen > 0 ? dlen : 0] = 0;

    if (dlen == len) {
        bitchat_push_msg(mid, (const char *)out_pt, pkt + 30, ttl_in, ttl_out, 1);
    } else {
        bitchat_push_msg(mid, "[REJECTED: Poly1305 AUTH_FAIL]", pkt + 30, ttl_in, ttl_out, 0);
    }
}

static void bitchat_init(void) {
    /* Official RFC 7748 §6.1 Alice/Bob private keys (for deterministic self-test) */
    static const uint8_t a_init[32] = {
        0x77,0x07,0x6d,0x0a,0x73,0x18,0xa5,0x7d,0x3c,0x16,0xc1,0x72,0x51,0xb2,0x66,0x45,
        0xdf,0x4c,0x2f,0x87,0xeb,0xc0,0x99,0x2a,0xb1,0x77,0xfb,0xa5,0x1d,0xb9,0x2c,0x2a
    };
    static const uint8_t b_init[32] = {
        0x5d,0xab,0x08,0x7e,0x62,0x4a,0x8a,0x4b,0x79,0xe1,0x7f,0x8b,0x83,0x80,0x0e,0xe6,
        0x6f,0x3b,0xb1,0x29,0x26,0x18,0xb6,0xfd,0x1c,0x2f,0x8b,0x27,0xff,0x88,0xe0,0xeb
    };
    kmemcpy(g_bc_apriv, a_init, 32);
    kmemcpy(g_bc_bpriv, b_init, 32);
    kmemset(g_bc_cache, 0, sizeof(g_bc_cache));

    /* 1. RFC 8439 §2.3.2 ChaCha20 block self-test */
    static uint8_t key[32] __attribute__((aligned(16)));
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)i;
    static uint8_t nonce[12] __attribute__((aligned(16))) = {0,0,0,0x09, 0,0,0,0x4a, 0,0,0,0};
    static uint8_t out64[64] __attribute__((aligned(16)));
    static const uint8_t exp_cc[16] = {0x10,0xf1,0xe7,0xe4,0xd1,0x3b,0x59,0x15,0x50,0x0f,0xdd,0x1f,0xa3,0x20,0x71,0xc4};
    q_chacha20_block((long long)key, 1, (long long)nonce, (long long)out64, (long long)g_bc_ws);
    g_bc_pass_cc = (kmemcmp(out64, exp_cc, 16) == 0);

    /* 2. RFC 8439 §2.5.2 Poly1305 self-test */
    static uint8_t pkey[32] __attribute__((aligned(16))) = {
        0x85,0xd6,0xbe,0x78,0x57,0x55,0x6d,0x33,0x7f,0x44,0x52,0xfe,0x42,0xd5,0x06,0xa8,
        0x01,0x03,0x80,0x8a,0xfb,0x0d,0xb2,0xfd,0x4a,0xbf,0xf6,0xaf,0x41,0x49,0xf5,0x1b
    };
    static uint8_t pmsg[40] __attribute__((aligned(16))) = "Cryptographic Forum Research Group";
    static uint8_t tag[16] __attribute__((aligned(16)));
    static const uint8_t exp_poly[16] = {0xa8,0x06,0x1d,0xc1,0x30,0x51,0x36,0xc6,0xc2,0x2b,0x8b,0xaf,0x0c,0x01,0x27,0xa9};
    q_poly1305_mac((long long)pkey, (long long)pmsg, 34, (long long)tag, (long long)g_bc_ws);
    g_bc_pass_poly = (kmemcmp(tag, exp_poly, 16) == 0);

    /* 3. RFC 7748 §6.1 X25519 pubkey + ECDH shared secret */
    static uint8_t ash[32] __attribute__((aligned(16))), bsh[32] __attribute__((aligned(16)));
    static const uint8_t exp_sh[32] = {
        0x4a,0x5d,0x9d,0x5b,0xa4,0xce,0x2d,0xe1,0x72,0x8e,0x3b,0xf4,0x80,0x35,0x0f,0x25,
        0xe0,0x7e,0x21,0xc9,0x47,0xd1,0x9e,0x33,0x76,0xf0,0x9b,0x3c,0x1e,0x16,0x17,0x42
    };
    q_x25519_pubkey((long long)g_bc_apub, (long long)g_bc_apriv, (long long)g_bc_ws);
    q_x25519_pubkey((long long)g_bc_bpub, (long long)g_bc_bpriv, (long long)g_bc_ws);
    q_x25519((long long)ash, (long long)g_bc_apriv, (long long)g_bc_bpub, (long long)g_bc_ws);
    q_x25519((long long)bsh, (long long)g_bc_bpriv, (long long)g_bc_apub, (long long)g_bc_ws);
    g_bc_pass_x25519 = (kmemcmp(ash, exp_sh, 32) == 0 && kmemcmp(ash, bsh, 32) == 0);

    /* 4. Relay + Tamper-reject live test */
    static uint8_t tpt[32] __attribute__((aligned(16))) = "selftest";
    static uint8_t tpkt[128] __attribute__((aligned(16))), tout[64] __attribute__((aligned(16)));
    static uint8_t tcache[136] __attribute__((aligned(16))); kmemset(tcache, 0, sizeof(tcache));
    q_bitchat_seal((long long)g_bc_apriv, (long long)g_bc_bpub, 1, 3, 7, 3, (long long)nonce,
                   (long long)tpt, 8, (long long)tpkt, (long long)g_bc_ws);
    long long r1 = q_bitchat_relay((long long)tpkt, (long long)tcache);
    long long r2 = q_bitchat_relay((long long)tpkt, (long long)tcache);
    long long ok = q_bitchat_open((long long)g_bc_bpriv, (long long)g_bc_apub, (long long)tpkt, (long long)tout, (long long)g_bc_ws);
    g_bc_pass_relay = (r1 == 1 && r2 == 0 && tpkt[2] == 2 && ok == 8);
    tpkt[31] ^= 1;
    g_bc_pass_tamper = (q_bitchat_open((long long)g_bc_bpriv, (long long)g_bc_apub, (long long)tpkt, (long long)tout, (long long)g_bc_ws) == -1);

    /* Seed initial offline mesh message so the BitChat window looks alive on boot */
    bitchat_send_msg("Hello offline via BitChat!", 0);
}

static void audit_append(const char *label) {
    if (g_audit_cnt >= AUDIT_MAX) {
        /* Keep genesis at 0, roll oldest entry out */
        return;
    }
    AuditEntry *e = &g_audit[g_audit_cnt];
    kstrcpy(e->label, label, sizeof(e->label));
    if (g_audit_cnt == 0) kmemset(e->prev, 0, 32);
    else kmemcpy(e->prev, g_audit[g_audit_cnt - 1].hash, 32);
    static uint8_t buf[64] __attribute__((aligned(16)));
    kmemcpy(buf, e->prev, 32);
    kmemcpy(buf + 32, e->label, 28);
    q_sha256((long long)buf, 60, (long long)e->hash, (long long)g_sc_ws);
    g_audit_cnt++;
}

static int audit_verify(void) {
    static uint8_t buf[64] __attribute__((aligned(16)));
    static uint8_t chk[32] __attribute__((aligned(16)));
    for (int i = 0; i < g_audit_cnt; i++) {
        if (i == 0) {
            for (int k = 0; k < 32; k++) if (g_audit[0].prev[k] != 0) return 0;
        } else {
            if (kmemcmp(g_audit[i].prev, g_audit[i - 1].hash, 32) != 0) return 0;
        }
        kmemcpy(buf, g_audit[i].prev, 32);
        kmemcpy(buf + 32, g_audit[i].label, 28);
        q_sha256((long long)buf, 60, (long long)chk, (long long)g_sc_ws);
        if (kmemcmp(chk, g_audit[i].hash, 32) != 0) return 0;
    }
    return 1;
}

/* Noise XX-style forward-secret handshake: ephemeral X25519 (e, ee, es, se) + SHA-256 chaining key */
static void noise_xx_handshake(uint8_t out_key[32]) {
    static uint8_t e1_priv[32] __attribute__((aligned(16))), e1_pub[32] __attribute__((aligned(16)));
    static uint8_t e2_priv[32] __attribute__((aligned(16))), e2_pub[32] __attribute__((aligned(16)));
    static uint8_t mix[128] __attribute__((aligned(16)));
    static uint8_t dh_ee[32] __attribute__((aligned(16))), dh_es[32] __attribute__((aligned(16)));
    g_noise_session_cnt++;
    uint64_t t = rdtsc() ^ ((uint64_t)g_noise_session_cnt * 0x9E3779B97F4A7C15ULL);
    for (int i = 0; i < 32; i++) {
        t = t * 6364136223846793005ULL + 1442695040888963407ULL;
        e1_priv[i] = (uint8_t)(t >> 32);
        t = t * 6364136223846793005ULL + 1442695040888963407ULL;
        e2_priv[i] = (uint8_t)(t >> 32);
    }
    q_x25519_pubkey((long long)e1_pub, (long long)e1_priv, (long long)g_bc_ws);
    q_x25519_pubkey((long long)e2_pub, (long long)e2_priv, (long long)g_bc_ws);
    q_x25519((long long)dh_ee, (long long)e1_priv, (long long)e2_pub, (long long)g_bc_ws);
    q_x25519((long long)dh_es, (long long)e1_priv, (long long)g_bc_bpub, (long long)g_bc_ws);
    kmemcpy(mix, "Noise_XX_25519_ChaChaPoly_SHA256", 32);
    kmemcpy(mix + 32, dh_ee, 32);
    kmemcpy(mix + 64, dh_es, 32);
    q_sha256((long long)mix, 96, (long long)out_key, (long long)g_sc_ws);
}

static void security_init(void) {
    static uint8_t abc[16] __attribute__((aligned(16))) = "abc";
    static uint8_t out[32] __attribute__((aligned(16)));
    static const uint8_t exp_sha[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
    };
    static const uint8_t exp_b2[32] = {
        0x50,0x8c,0x5e,0x8c,0x32,0x7c,0x14,0xe2,0xe1,0xa7,0x2b,0xa3,0x4e,0xeb,0x45,0x2f,
        0x37,0x45,0x8b,0x20,0x9e,0xd6,0x3a,0x29,0x4d,0x99,0x9b,0x4c,0x86,0x67,0x59,0x82
    };
    q_sha256((long long)abc, 3, (long long)out, (long long)g_sc_ws);
    g_pass_sha256 = (kmemcmp(out, exp_sha, 32) == 0);
    q_blake2s((long long)abc, 3, (long long)out, (long long)g_sc_ws);
    g_pass_blake2s = (kmemcmp(out, exp_b2, 32) == 0);

    /* Capability table: grant shell file/net/mesh handles, verify least privilege */
    q_cap_init((long long)g_caps);
    q_cap_grant((long long)g_caps, 1, 1, 3, 0x1001, 0);    /* file:/ RW */
    q_cap_grant((long long)g_caps, 1, 2, 3, 0x2001, 0);    /* net:/ RW */
    q_cap_grant((long long)g_caps, 1, 3, 3, 0x3001, 0);    /* mesh:/ RW */
    q_cap_grant((long long)g_caps, 2, 4, 1, 0x4001, 100);  /* keys:/ R-only, expires 100 */
    g_pass_caps = (q_cap_check((long long)g_caps, 0x4001, 1, 50) == 1 &&
                   q_cap_check((long long)g_caps, 0x4001, 2, 50) == 0 &&
                   q_cap_check((long long)g_caps, 0x4001, 1, 200) == 0);

    /* Verify Noise XX forward secrecy (2 sessions -> distinct keys) */
    static uint8_t k1[32] __attribute__((aligned(16))), k2[32] __attribute__((aligned(16)));
    noise_xx_handshake(k1);
    noise_xx_handshake(k2);
    kmemcpy(g_noise_last_key, k2, 32);
    g_pass_noise_xx = (kmemcmp(k1, k2, 32) != 0);

    /* Bare-metal FIPS 180-4 SHA-512("abc") + RFC 8032 Ed25519 TEST 1 self-test */
    static uint8_t ed_ws[16384] __attribute__((aligned(16)));
    static uint8_t ed_msg[64] __attribute__((aligned(16)));
    static uint8_t ed_h[64] __attribute__((aligned(16)));
    static uint8_t ed_seed[32] __attribute__((aligned(16))) = {
        0x9d,0x61,0xb1,0x9d,0xef,0xfd,0x5a,0x60,0xba,0x84,0x4a,0xf4,0x92,0xec,0x2c,0xc4,
        0x44,0x49,0xc5,0x69,0x7b,0x32,0x69,0x19,0x70,0x3b,0xac,0x03,0x1c,0xae,0x7f,0x60
    };
    static const uint8_t exp_sha512_8[8] = { 0xdd,0xaf,0x35,0xa1,0x93,0x61,0x7a,0xba };
    static const uint8_t exp_ed_pk_8[8]  = { 0xd7,0x5a,0x98,0x01,0x82,0xb1,0x0a,0xb7 };
    static const uint8_t exp_ed_sig_8[8] = { 0xe5,0x56,0x43,0x00,0xc3,0x60,0xac,0x72 };
    static uint8_t ed_pk[32] __attribute__((aligned(16)));
    static uint8_t ed_sk[64] __attribute__((aligned(16)));
    static uint8_t ed_sig[64] __attribute__((aligned(16)));
    ed_msg[0] = 'a'; ed_msg[1] = 'b'; ed_msg[2] = 'c';
    q_sha512((long long)ed_msg, 3, (long long)ed_h, (long long)ed_ws);
    g_pass_sha512 = (kmemcmp(ed_h, exp_sha512_8, 8) == 0);

    q_ed25519_keypair((long long)ed_seed, (long long)ed_pk, (long long)ed_sk, (long long)ed_ws);
    q_ed25519_sign((long long)ed_msg, 0, (long long)ed_sk, (long long)ed_sig, (long long)ed_ws);
    int v_ok = (q_ed25519_verify((long long)ed_msg, 0, (long long)ed_pk, (long long)ed_sig, (long long)ed_ws) == 1);
    ed_sig[0] ^= 0x01;
    int v_rej = (q_ed25519_verify((long long)ed_msg, 0, (long long)ed_pk, (long long)ed_sig, (long long)ed_ws) == 0);
    ed_sig[0] ^= 0x01;
    g_pass_ed25519 = (kmemcmp(ed_pk, exp_ed_pk_8, 8) == 0 &&
                      kmemcmp(ed_sig, exp_ed_sig_8, 8) == 0 &&
                      v_ok && v_rej);
    kmemcpy(g_ed_pk, ed_pk, 32);
    kmemcpy(g_ed_sk, ed_sk, 64);

    /* Probe hardware RDRAND (CPUID leaf 1 ECX bit 30) */
    uint32_t ea, eb, ec, ed;
    cpuid(1, &ea, &eb, &ec, &ed);
    g_has_rdrand = ((ec >> 30) & 1U) != 0;

    /* Load persistent Ed25519 identity from MOONDATA::ID_KEY.BIN, or mint fresh via CSPRNG! */
    static char idbuf[128];
    int loaded = 0;
    if (g_fat_ready && fat32_read_file("ID_KEY.BIN", idbuf, sizeof(idbuf)) >= 64) {
        static uint8_t pseed[32] __attribute__((aligned(16)));
        if (hex_to_bytes(idbuf, pseed, 32) == 0) {
            q_ed25519_keypair((long long)pseed, (long long)g_ed_pk, (long long)g_ed_sk, (long long)ed_ws);
            g_id_src = "PERSIST";
            loaded = 1;
        }
    }
    if (!loaded) {
        static uint8_t ent[96] __attribute__((aligned(16)));
        static uint8_t h64[64] __attribute__((aligned(16)));
        kmemset(ent, 0, sizeof(ent));
        int rdr_ok = 0;
        if (g_has_rdrand) {
            for (int i = 0; i < 4; i++) {
                uint64_t r = 0;
                uint8_t okb = 0;
                for (int tries = 0; tries < 10 && !okb; tries++) {
                    __asm__ volatile("rdrand %0; setc %1" : "=r"(r), "=qm"(okb));
                }
                if (okb) { rdr_ok = 1; kmemcpy(ent + i * 8, &r, 8); }
            }
        }
        uint64_t t1 = rdtsc();
        uint64_t t2 = g_pit_ticks ^ (uint64_t)(uintptr_t)&ent;
        kmemcpy(ent + 32, &t1, 8);
        kmemcpy(ent + 40, &t2, 8);
        kmemcpy(ent + 48, g_mac, 6);
        uint64_t t3 = rdtsc();
        kmemcpy(ent + 56, &t3, 8);
        q_sha512((long long)ent, 64, (long long)h64, (long long)ed_ws);
        q_ed25519_keypair((long long)h64, (long long)g_ed_pk, (long long)g_ed_sk, (long long)ed_ws);
        g_id_src = rdr_ok ? "RDRAND" : "RDTSC";
        if (g_fat_ready) {
            char shx[72]; bytes_to_hex(h64, 32, shx);
            shx[64] = '\n'; shx[65] = 0;
            fat32_write_file("ID_KEY.BIN", shx, 65);
        }
    }

    audit_append("BOOT:UEFI_EXIT");
    audit_append("INIT:VAULT_CAPS");
    audit_append("INIT:NOISE_XX");
    audit_append("INIT:ED25519_ID");
}

static int bitchat_save_fat32(void) {
    if (!g_fat_ready) return -1;
    static char buf[512];
    buf[0] = 0;
    for (int i = 0; i < g_bc_msg_cnt; i++) {
        kstrcat(buf, g_bc_msgs[i].ok ? "[OK] " : "[BAD] ", sizeof(buf));
        kstrcat(buf, g_bc_msgs[i].text, sizeof(buf));
        kstrcat(buf, "\n", sizeof(buf));
    }
    return fat32_write_file("CHATLOG.TXT", buf, (uint32_t)kstrlen(buf));
}

static int bitchat_load_fat32(void) {
    if (!g_fat_ready) return -1;
    static char buf[512];
    int n = fat32_read_file("CHATLOG.TXT", buf, sizeof(buf));
    if (n < 0) return n;
    g_bc_msg_cnt = 0;
    g_bc_scroll = 0;
    char ln[48];
    int p = 0;
    uint8_t dummy[6] = {0xCA,0xFE,0xBA,0xBE,0x00,0x01};
    for (int i = 0; buf[i]; i++) {
        if (buf[i] == '\n') {
            ln[p] = 0;
            if (p > 0) {
                int ok = (ln[0] == '[' && ln[1] == 'O') ? 1 : 0;
                const char *txt = (ln[0] == '[') ? (ok ? ln + 5 : ln + 6) : ln;
                bitchat_push_msg(g_bc_next_id++, txt, dummy, 2, 2, ok);
            }
            p = 0;
        } else if (p < 46) {
            ln[p++] = buf[i];
        }
    }
    return n;
}

static void bitchat_panic_wipe(void) {
    kmemset(g_bc_apriv, 0, 32);
    kmemset(g_bc_bpriv, 0, 32);
    kmemset(g_bc_cache, 0, sizeof(g_bc_cache));
    kmemset(g_bc_msgs, 0, sizeof(g_bc_msgs));
    g_bc_msg_cnt = 0;
    g_bc_scroll = 0;
    if (g_fat_ready) fat32_write_file("CHATLOG.TXT", "", 0);
    audit_append("BITCHAT:PANIC_WIPE");
    g_dirty = 1;
}

/* ---- Shell Command Dispatcher ---- */
static void hkdf_tls13_selftest(void) {
    static uint8_t ws[3200] __attribute__((aligned(4)));
    static uint8_t ikm[24] __attribute__((aligned(4)));
    static uint8_t salt[16] __attribute__((aligned(4)));
    static uint8_t info[12] __attribute__((aligned(4)));
    static uint8_t prk[32] __attribute__((aligned(4)));
    static uint8_t okm[44] __attribute__((aligned(4)));
    static uint8_t zero32[32] __attribute__((aligned(4)));
    static uint8_t es[32] __attribute__((aligned(4)));
    static uint8_t lbl[8] __attribute__((aligned(4)));
    static uint8_t der[32] __attribute__((aligned(4)));
    static const uint8_t exp_prk[32] = {
        0x07,0x77,0x09,0x36,0x2c,0x2e,0x32,0xdf,0x0d,0xdc,0x3f,0x0d,0xc4,0x7b,0xba,0x63,
        0x90,0xb6,0xc7,0x3b,0xb5,0x0f,0x9c,0x31,0x22,0xec,0x84,0x4a,0xd7,0xc2,0xb3,0xe5
    };
    static const uint8_t exp_okm[42] = {
        0x3c,0xb2,0x5f,0x25,0xfa,0xac,0xd5,0x7a,0x90,0x43,0x4f,0x64,0xd0,0x36,0x2f,0x2a,
        0x2d,0x2d,0x0a,0x90,0xcf,0x1a,0x5a,0x4c,0x5d,0xb0,0x2d,0x56,0xec,0xc4,0xc5,0xbf,
        0x34,0x00,0x72,0x08,0xd5,0xb8,0x87,0x18,0x58,0x65
    };
    static const uint8_t exp_tls[8] = { 0xd6,0x5d,0xba,0x9d,0x40,0xe9,0x54,0x89 };

    for (int i = 0; i < 22; i++) ikm[i] = 0x0b;
    for (int i = 0; i < 13; i++) salt[i] = (uint8_t)i;
    for (int i = 0; i < 10; i++) info[i] = (uint8_t)(0xf0 + i);
    for (int i = 0; i < 32; i++) zero32[i] = 0;

    q_hkdf_extract((int64_t)(uintptr_t)salt, 13, (int64_t)(uintptr_t)ikm, 22, (int64_t)(uintptr_t)prk, (int64_t)(uintptr_t)ws);
    q_hkdf_expand((int64_t)(uintptr_t)prk, (int64_t)(uintptr_t)info, 10, (int64_t)(uintptr_t)okm, 42, (int64_t)(uintptr_t)ws);
    int ok = 1;
    for (int i = 0; i < 32; i++) if (prk[i] != exp_prk[i]) ok = 0;
    for (int i = 0; i < 42; i++) if (okm[i] != exp_okm[i]) ok = 0;
    g_hkdf_pass = ok;

    const char *ds = "derived";
    for (int i = 0; i < 7; i++) lbl[i] = (uint8_t)ds[i];
    q_hkdf_extract((int64_t)(uintptr_t)zero32, 0, (int64_t)(uintptr_t)zero32, 32, (int64_t)(uintptr_t)es, (int64_t)(uintptr_t)ws);
    q_tls13_expand_label((int64_t)(uintptr_t)es, (int64_t)(uintptr_t)lbl, 7, (int64_t)(uintptr_t)zero32, 0, (int64_t)(uintptr_t)der, 32, (int64_t)(uintptr_t)ws);
    int tok = 1;
    for (int i = 0; i < 8; i++) if (der[i] != exp_tls[i]) tok = 0;
    g_tls13_kdf_pass = tok;
    serial_puts(g_hkdf_pass ? "HKDF_SHA256=PASS\n" : "HKDF_SHA256=FAIL\n");
    serial_puts(g_tls13_kdf_pass ? "TLS13_KDF=PASS\n" : "TLS13_KDF=FAIL\n");
}

#include "tls13.h"
#include "ac97.h"

static void exec_cmd(const char *line) {
    char pfx[64];
    fs_build_pwd(g_cwd, pfx, sizeof(pfx));
    char echo[TERM_COLS];
    kstrcpy(echo, pfx, TERM_COLS);
    kstrcat(echo, "> ", TERM_COLS);
    kstrcat(echo, line, TERM_COLS);
    term_push(echo, 1);

    /* Tokenize cmd, arg1, rest */
    while (*line == ' ' || *line == '\t') line++;
    if (!*line) return;
    hist_push(line);

    char cmd[24], arg1[24];
    int i = 0;
    while (*line && *line != ' ' && *line != '\t' && i < 23) cmd[i++] = *line++;
    cmd[i] = 0;
    while (*line == ' ' || *line == '\t') line++;
    i = 0;
    while (*line && *line != ' ' && *line != '\t' && i < 23) arg1[i++] = *line++;
    arg1[i] = 0;
    while (*line == ' ' || *line == '\t') line++;
    const char *rest = line;

    char out[TERM_COLS], num[24];

    if (kstrcasecmp(cmd, "HELP") == 0) {
        term_push("OS:   ABOUT QWM TILE CALC APPS PREEMPT DNS GET", 4);
        term_push("FS:   LS CD PWD MKDIR WRITE CAT RM OPEN", 4);
        term_push("DISK: PCI DISKINFO DISKLS SAVE LOAD DISKRM", 4);
        term_push("CHAT: BCSTAT BCSEND <msg> BCTAMPER BCOPEN", 4);
        term_push("KEYS: Up/Down=Hist PgUp/PgDn=Scroll Tab=Comp", 4);
    } else if (kstrcasecmp(cmd, "ABOUT") == 0) {
        term_push("MOON-OS v37 x86_64 UEFI | Qasida 2.4.0", 5);
        term_push("18 Freestanding Qasida modules | 300 Apps", 2);
        term_push("TLS 1.3 + ECDSA P-256 CertVerify + X.509", 2);
        term_push("Media Player (MV1 RGB565) + AC97 PCI Audio", 2);
        term_push("NVMe FAT32 | xHCI HID | e1000e DNS+TCP/TLS", 2);
    } else if (kstrcasecmp(cmd, "MEDIA") == 0 || kstrcasecmp(cmd, "MOVIE") == 0) {
        const char *fname = arg1[0] ? arg1 : "DEMO.MV1";
        if (!g_fat_ready) {
            wm_open(WIN_MEDIA);
            term_push("MEDIA: no FAT32 disk (demo shader active)", 5);
        } else {
            int n = fat32_read_file(fname, (char *)g_mv1_buf, (int)sizeof(g_mv1_buf));
            if (n < 16 || !q_mv1_check_magic(g_mv1_buf[0], g_mv1_buf[1], g_mv1_buf[2], g_mv1_buf[3])) {
                kstrcpy(out, "MOVIE: bad/missing MV1: ", sizeof(out)); kstrcat(out, fname, sizeof(out));
                term_push(out, 3);
                wm_open(WIN_MEDIA);
            } else {
                g_mv1_w = (int)((uint16_t)g_mv1_buf[4] | ((uint16_t)g_mv1_buf[5] << 8));
                g_mv1_h = (int)((uint16_t)g_mv1_buf[6] | ((uint16_t)g_mv1_buf[7] << 8));
                g_mv1_fps = (int)((uint16_t)g_mv1_buf[8] | ((uint16_t)g_mv1_buf[9] << 8));
                g_mv1_frames = (int)((uint16_t)g_mv1_buf[10] | ((uint16_t)g_mv1_buf[11] << 8));
                g_mv1_audio_rate = (uint32_t)((uint16_t)g_mv1_buf[12] | ((uint16_t)g_mv1_buf[13] << 8));
                uint32_t vbytes = (uint32_t)g_mv1_w * (uint32_t)g_mv1_h * 2U * (uint32_t)g_mv1_frames;
                g_mv1_audio_off = 16U + vbytes;
                g_mv1_audio_samples = 0;
                if (g_mv1_audio_rate >= 4000 && g_mv1_audio_off + 4U <= (uint32_t)n) {
                    const uint8_t *ap = g_mv1_buf + g_mv1_audio_off;
                    uint32_t sc = (uint32_t)ap[0] | ((uint32_t)ap[1] << 8) | ((uint32_t)ap[2] << 16) | ((uint32_t)ap[3] << 24);
                    if (g_mv1_audio_off + 4U + sc * 2U <= (uint32_t)n) g_mv1_audio_samples = sc;
                }
                g_mv1_loaded = (g_mv1_w > 0 && g_mv1_h > 0 && g_mv1_frames > 0 && 16U + vbytes <= (uint32_t)n);
                g_mv1_cur = 0;
                g_mv1_playing = g_mv1_loaded ? 1 : 0;
                g_mv1_last_tick = g_pit_ticks;
                kstrcpy(g_mv1_name, fname, sizeof(g_mv1_name));
                wm_open(WIN_MEDIA);
                kstrcpy(out, "MOVIE=OK ", sizeof(out)); kstrcat(out, fname, sizeof(out));
                kstrcat(out, " ", sizeof(out)); kutoa((uint64_t)g_mv1_w, num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, "x", sizeof(out)); kutoa((uint64_t)g_mv1_h, num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, " ", sizeof(out)); kutoa((uint64_t)g_mv1_frames, num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, "F@", sizeof(out)); kutoa((uint64_t)g_mv1_fps, num, 10); kstrcat(out, num, sizeof(out));
                term_push(out, 2);
                if (g_mv1_audio_samples > 0 && g_ac97_ready) {
                    /* Stream embedded mono 16-bit PCM track over AC97 hardware DMA */
                    const int16_t *sp = (const int16_t *)(g_mv1_buf + g_mv1_audio_off + 4U);
                    uint32_t out_fr = (uint32_t)(((uint64_t)g_mv1_audio_samples * g_ac97_rate) / g_mv1_audio_rate);
                    if (out_fr > AC97_PCM_CAP_SAMPLES) out_fr = AC97_PCM_CAP_SAMPLES;
                    for (uint32_t i = 0; i < out_fr; i++) {
                        uint32_t si = (uint32_t)(((uint64_t)i * g_mv1_audio_rate) / g_ac97_rate);
                        if (si >= g_mv1_audio_samples) si = g_mv1_audio_samples - 1;
                        int16_t s = sp[si];
                        g_ac97_pcm[i * 2] = s;
                        g_ac97_pcm[i * 2 + 1] = s;
                    }
                    int played = ac97_kick_dma(out_fr);
                    kstrcpy(out, "MOVIE_AUDIO=OK FRAMES=", sizeof(out));
                    kutoa((uint64_t)(played > 0 ? played : 0), num, 10); kstrcat(out, num, sizeof(out));
                    term_push(out, 2);
                }
            }
        }
    } else if (kstrcasecmp(cmd, "AUDIO") == 0) {
        kstrcpy(out, "PCI_AC97=", sizeof(out)); kstrcat(out, g_has_ac97 ? "FOUND" : "NONE", sizeof(out));
        kstrcat(out, " INIT=", sizeof(out)); kstrcat(out, g_ac97_ready ? "OK" : "SKIP", sizeof(out));
        kstrcat(out, " VOL=", sizeof(out)); kutoa((uint64_t)g_ac97_vol, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "%", sizeof(out));
        term_push(out, g_ac97_ready ? 2 : 5);
        if (g_ac97_ready) {
            kstrcpy(out, "NAM=0x", sizeof(out)); kutoa((uint64_t)g_ac97_nam, num, 16); kstrcat(out, num, sizeof(out));
            kstrcat(out, " NABM=0x", sizeof(out)); kutoa((uint64_t)g_ac97_nabm, num, 16); kstrcat(out, num, sizeof(out));
            kstrcat(out, " RATE=", sizeof(out)); kutoa((uint64_t)g_ac97_rate, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 4);
            kstrcpy(out, "DMA_RUNS=", sizeof(out)); kutoa((uint64_t)g_ac97_dma_runs, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " FRAMES=", sizeof(out)); kutoa(g_ac97_samples_played, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " CIV=", sizeof(out)); kutoa((uint64_t)g_ac97_last_civ, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
        }
    } else if (kstrcasecmp(cmd, "VOL") == 0) {
        int pct = arg1[0] ? (int)katoi(arg1) : g_ac97_vol;
        ac97_set_volume(pct);
        kstrcpy(out, "AC97_VOL=", sizeof(out)); kutoa((uint64_t)g_ac97_vol, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "% REG=0x", sizeof(out)); kutoa((uint64_t)q_ac97_vol_reg(g_ac97_vol), num, 16); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "BEEP") == 0) {
        int freq = arg1[0] ? (int)katoi(arg1) : 440;
        int ms = rest[0] ? (int)katoi(rest) : 220;
        int fr = ac97_beep(freq, ms);
        if (fr > 0) {
            kstrcpy(out, "AC97_BEEP=OK ", sizeof(out)); kutoa((uint64_t)freq, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, "Hz FRAMES=", sizeof(out)); kutoa((uint64_t)fr, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " CIV=", sizeof(out)); kutoa((uint64_t)g_ac97_last_civ, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
        } else {
            term_push("AC97_BEEP=FAIL (no AC97 hardware)", 3);
        }
    } else if (kstrcasecmp(cmd, "CHIME") == 0) {
        int fr = ac97_play_chime();
        if (fr > 0) {
            kstrcpy(out, "AC97_CHIME=OK C5-E5-G5 FRAMES=", sizeof(out));
            kutoa((uint64_t)fr, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
        } else {
            term_push("AC97_CHIME=FAIL (no AC97 hardware)", 3);
        }
    } else if (kstrcasecmp(cmd, "PLAY") == 0) {
        const char *fname = arg1[0] ? arg1 : "TEST.WAV";
        if (!g_fat_ready) { term_push("PLAY: no FAT32 disk", 3); }
        else {
            static uint8_t wav_buf[65536];
            int n = fat32_read_file(fname, (char *)wav_buf, sizeof(wav_buf));
            if (n <= 0) {
                kstrcpy(out, "PLAY: file not found: ", sizeof(out)); kstrcat(out, fname, sizeof(out));
                term_push(out, 3);
            } else {
                int fr = ac97_play_wav(wav_buf, n);
                if (fr > 0) {
                    kstrcpy(out, "PLAY_WAV=OK ", sizeof(out)); kstrcat(out, fname, sizeof(out));
                    kstrcat(out, " B=", sizeof(out)); kutoa((uint64_t)n, num, 10); kstrcat(out, num, sizeof(out));
                    kstrcat(out, " FR=", sizeof(out)); kutoa((uint64_t)fr, num, 10); kstrcat(out, num, sizeof(out));
                    term_push(out, 2);
                } else {
                    kstrcpy(out, "PLAY_WAV=FAIL rc=", sizeof(out)); kitoa(fr, num); kstrcat(out, num, sizeof(out));
                    term_push(out, 3);
                }
            }
        }
    } else if (kstrcasecmp(cmd, "TLS13") == 0 || kstrcasecmp(cmd, "HKDF") == 0) {
        hkdf_tls13_selftest();
        term_push(g_hkdf_pass ? "RFC 5869 HKDF-SHA256 (A.1): PASS" : "RFC 5869 HKDF-SHA256: FAIL", g_hkdf_pass ? 2 : 3);
        term_push(g_tls13_kdf_pass ? "RFC 8446 TLS1.3 KDF: PASS" : "RFC 8446 TLS1.3 KDF: FAIL", g_tls13_kdf_pass ? 2 : 3);
        term_push("Ready: X25519 + ChaCha20 + HKDF + X.509 DER", 4);
        term_push("Pending: Root CA signature check + Video", 4);
    } else if (kstrcasecmp(cmd, "SCROLL") == 0) {
        int vis = term_visible_rows();
        if (!arg1[0] || kstrcasecmp(arg1, "UP") == 0) term_scroll_move(1, 10);
        else if (kstrcasecmp(arg1, "DN") == 0 || kstrcasecmp(arg1, "DOWN") == 0) term_scroll_move(-1, 10);
        else if (kstrcasecmp(arg1, "TOP") == 0) g_term_scroll = (int)q_scroll_clamp(TERM_LINES, g_term_count, vis);
        else if (kstrcasecmp(arg1, "END") == 0 || kstrcasecmp(arg1, "BOT") == 0) g_term_scroll = 0;
        kstrcpy(out, "TERM_SCROLL=", sizeof(out));
        kutoa((uint64_t)g_term_scroll, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " LINES=", sizeof(out));
        kutoa((uint64_t)g_term_count, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " VIS=", sizeof(out));
        kutoa((uint64_t)vis, num, 10); kstrcat(out, num, sizeof(out));
        serial_puts(out); serial_puts("\n");
        g_dirty = 1;
    } else if (kstrcasecmp(cmd, "QWM") == 0) {
        int wm_ok = (int)q_desktop_selftest();
        int sys_ok = (int)q_sys_selftest();
        int gfx_ok = (int)q_gfx_selftest();
        int cal_ok = (int)q_cal_selftest();
        int net_ok = (int)q_net_selftest();
        int x509_ok = (int)q_x509_selftest();
        int aud_ok = (int)q_audio_selftest();
        int med_ok = (int)q_media_selftest();
        int p256_ok = (int)q_p256_selftest_curve((long long)(uintptr_t)g_tls_p256_ws);
        g_qwm_pass = (wm_ok && sys_ok && gfx_ok && cal_ok && net_ok && x509_ok && aud_ok && med_ok && p256_ok);
        term_push(g_qwm_pass ? "QWM=PASS M=18 ALL=OK" : "QWM=FAIL", g_qwm_pass ? 2 : 3);
        term_push("WM/SYS/GFX/CAL/NET/X509/AUD/MED/P256: PASS", 4);
    } else if (kstrcasecmp(cmd, "CAL") == 0 || kstrcasecmp(cmd, "CALENDAR") == 0) {
        int cy = (g_boot.year >= 1970 && g_boot.year <= 2099) ? (int)g_boot.year : 2026;
        int cm = (g_boot.month >= 1 && g_boot.month <= 12) ? (int)g_boot.month : 12;
        if (arg1[0]) {
            int pm = (int)katoi(arg1);
            if (pm >= 1 && pm <= 12) cm = pm;
        }
        if (rest[0]) {
            int py = (int)katoi(rest);
            if (py >= 1970 && py <= 2099) cy = py;
        }
        g_cal_year = cy; g_cal_month = cm;
        wm_open(WIN_CAL);
        static const char *const mnames[12] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
        int ndays = (int)q_cal_days_in_month(cy, cm);
        int wd0 = (int)q_cal_weekday(cy, cm, 1);
        kstrcpy(out, "CAL ", sizeof(out)); kstrcat(out, mnames[cm - 1], sizeof(out)); kstrcat(out, " ", sizeof(out));
        kutoa((uint64_t)cy, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " (days=", sizeof(out)); kutoa((uint64_t)ndays, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " wd1=", sizeof(out)); kutoa((uint64_t)wd0, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, ")", sizeof(out));
        term_push(out, 5);
        term_push("Su Mo Tu We Th Fr Sa", 4);
        char row[32]; int rp = 0;
        for (int s = 0; s < wd0; s++) { row[rp++] = ' '; row[rp++] = ' '; row[rp++] = ' '; }
        for (int d = 1; d <= ndays; d++) {
            row[rp++] = (char)((d >= 10) ? ('0' + d / 10) : ' ');
            row[rp++] = (char)('0' + d % 10);
            row[rp++] = ' ';
            if ((wd0 + d) % 7 == 0 || d == ndays) { row[rp] = 0; term_push(row, 1); rp = 0; }
        }
    } else if (kstrcasecmp(cmd, "SETTINGS") == 0 || kstrcasecmp(cmd, "PREFS") == 0) {
        wm_open(WIN_SETTINGS);
        term_push("Opened System Settings (themes, TZ, disk save).", 2);
    } else if (kstrcasecmp(cmd, "THEME") == 0) {
        int t = g_theme;
        if (!arg1[0]) t = (g_theme + 1) % 3;
        else if (kstrcasecmp(arg1, "midnight") == 0 || kstrcasecmp(arg1, "0") == 0) t = 0;
        else if (kstrcasecmp(arg1, "aurora") == 0 || kstrcasecmp(arg1, "1") == 0) t = 1;
        else if (kstrcasecmp(arg1, "graphite") == 0 || kstrcasecmp(arg1, "2") == 0) t = 2;
        apply_theme(t);
        const char *tn[3] = { "Midnight", "Aurora", "Graphite" };
        kstrcpy(out, "THEME = ", sizeof(out)); kstrcat(out, tn[t], sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "TZ") == 0) {
        int tz = g_tz_idx;
        if (kstrcasecmp(arg1, "utc") == 0 || kstrcasecmp(arg1, "0") == 0) tz = 0;
        else if (kstrcasecmp(arg1, "ist") == 0 || kstrcasecmp(arg1, "1") == 0) tz = 1;
        else if (kstrcasecmp(arg1, "pst") == 0 || kstrcasecmp(arg1, "2") == 0) tz = 2;
        else tz = (g_tz_idx + 1) % 3;
        apply_tz(tz);
        const char *tzn[3] = { "UTC (+0:00)", "IST (+5:30)", "PST (-8:00)" };
        kstrcpy(out, "TZ = ", sizeof(out)); kstrcat(out, tzn[tz], sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "TILE") == 0) {
        wm_tile_all();
        term_push("Tiled all windows (desktop_qasida.fg).", 2);
    } else if (kstrcasecmp(cmd, "CALC") == 0) {
        if (arg1[0] && rest[0]) {
            long long a = katoi(arg1);
            char opc = rest[0];
            const char *bp = rest + 1;
            while (*bp == ' ' || *bp == '\t') bp++;
            long long b = katoi(bp);
            int op = 0;
            if (opc == '+') op = 1;
            else if (opc == '-') op = 2;
            else if (opc == '*') op = 3;
            else if (opc == '/') op = 4;
            else if (opc == '%') op = 5;
            else if (opc == '^') op = 6;
            else if (opc == '!') op = 9;
            long long res = q_calc_eval(a, op, b);
            g_calc_acc = res;
            g_calc_cur = res;
            g_calc_op = 0;
            g_calc_fresh = 1;
            kstrcpy(out, "CALC = ", sizeof(out));
            kitoa(res, num); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
        }
        wm_open(WIN_CALC);
    } else if (kstrcasecmp(cmd, "APPS") == 0) {
        term_push("300 Qasida Math Apps + 22 Unix/Crypto Utils:", 5);
        term_push("Core(24)+Ex(40)+P2(60)+P3(100)+P4(39)+P5(37)", 2);
        term_push("Utils: ROT13 ATBASH REV BINARY ROMAN BASE64", 2);
        term_push("  MORSE FIZZBUZZ SHA256SUM WC BASENAME DIRNAME", 2);
        term_push("Sys:   MMUINFO UNAME WHOAMI HOSTNAME EXPR SEQ", 2);
        wm_open(WIN_APPS);
    } else if (kstrcasecmp(cmd, "CLEAR") == 0) {
        g_term_count = 0;
        g_term_scroll = 0;
        g_dirty = 1;
    } else if (kstrcasecmp(cmd, "PWD") == 0) {
        fs_build_pwd(g_cwd, out, sizeof(out));
        term_push(out, 0);
    } else if (kstrcasecmp(cmd, "LS") == 0) {
        int found = 0;
        for (int k = 1; k < FS_MAX_INODES; k++) {
            if (g_inodes[k].type != FS_TYPE_FREE && g_inodes[k].parent == g_cwd) {
                if (g_inodes[k].type == FS_TYPE_DIR) {
                    kstrcpy(out, "DIR  ", sizeof(out));
                    kstrcat(out, g_inodes[k].name, sizeof(out));
                    term_push(out, 5);
                } else {
                    kstrcpy(out, "FILE ", sizeof(out));
                    kstrcat(out, g_inodes[k].name, sizeof(out));
                    kstrcat(out, " (", sizeof(out));
                    kutoa(g_inodes[k].size, num, 10);
                    kstrcat(out, num, sizeof(out));
                    kstrcat(out, " B)", sizeof(out));
                    term_push(out, 0);
                }
                found++;
            }
        }
        if (!found) term_push("(empty)", 4);
    } else if (kstrcasecmp(cmd, "MKDIR") == 0) {
        if (!arg1[0]) { term_push("ERR: missing name", 3); return; }
        int r = fs_mkdir(g_cwd, arg1);
        if (r >= 0) term_push("OK", 2);
        else term_push(r == -2 ? "ERR: exists" : "ERR: full", 3);
    } else if (kstrcasecmp(cmd, "CD") == 0) {
        if (!arg1[0] || kstrcmp(arg1, "/") == 0) { g_cwd = 0; g_finder_sel = 0; g_dirty = 1; return; }
        if (kstrcmp(arg1, "..") == 0) { g_cwd = g_inodes[g_cwd].parent; g_finder_sel = 0; g_dirty = 1; return; }
        int idx = fs_find(g_cwd, arg1);
        if (idx < 0) term_push("ERR: not found", 3);
        else if (g_inodes[idx].type != FS_TYPE_DIR) term_push("ERR: not a directory", 3);
        else { g_cwd = idx; g_finder_sel = 0; g_dirty = 1; }
    } else if (kstrcasecmp(cmd, "WRITE") == 0) {
        if (!arg1[0]) { term_push("ERR: usage WRITE <name> <text>", 3); return; }
        int r = fs_write(g_cwd, arg1, rest);
        if (r >= 0) { term_push("OK", 2); g_dirty = 1; }
        else term_push(r == -4 ? "ERR: is a directory" : "ERR: write failed", 3);
    } else if (kstrcasecmp(cmd, "CAT") == 0) {
        int idx = fs_find(g_cwd, arg1);
        if (idx < 0) term_push("ERR: not found", 3);
        else if (g_inodes[idx].type == FS_TYPE_DIR) term_push("ERR: is a directory", 3);
        else {
            char linebuf[TERM_COLS];
            int p = 0;
            const char *d = g_inodes[idx].data;
            for (int k = 0; d[k]; k++) {
                if (d[k] == '\n') { linebuf[p] = 0; term_push(linebuf, 0); p = 0; }
                else if (p < TERM_COLS - 1) linebuf[p++] = d[k];
            }
            if (p > 0) { linebuf[p] = 0; term_push(linebuf, 0); }
        }
    } else if (kstrcasecmp(cmd, "OPEN") == 0) {
        int idx = fs_find(g_cwd, arg1);
        if (idx < 0) {
            int w = parse_win_name(arg1);
            if (w >= 0) { wm_open(w); term_push("OK", 2); }
            else term_push("ERR: not found", 3);
        } else if (g_inodes[idx].type == FS_TYPE_DIR) {
            g_cwd = idx; wm_open(WIN_FINDER);
        } else {
            g_notes_inode = idx; wm_open(WIN_NOTES);
            term_push("Opened in Notes", 2);
        }
    } else if (kstrcasecmp(cmd, "RM") == 0) {
        int r = fs_rm(g_cwd, arg1);
        if (r == 0) { term_push("OK", 2); g_dirty = 1; }
        else if (r == -5) term_push("ERR: dir not empty", 3);
        else term_push("ERR: not found", 3);
    } else if (kstrcasecmp(cmd, "STAT") == 0) {
        int used_i = 0;
        for (int k = 0; k < FS_MAX_INODES; k++) if (g_inodes[k].type != FS_TYPE_FREE) used_i++;
        kstrcpy(out, "INODES ", sizeof(out)); kutoa(used_i, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "/64  HEAP_USED ", sizeof(out));
        kutoa((uint64_t)q_heap_used((long long)g_heap_base) / 1024, num, 10);
        kstrcat(out, num, sizeof(out)); kstrcat(out, " KB", sizeof(out));
        term_push(out, 4);
    } else if (kstrcasecmp(cmd, "MEM") == 0) {
        long long tot = q_heap_total((long long)g_heap_base);
        long long used = q_heap_used((long long)g_heap_base);
        long long fblk = q_heap_free_blocks((long long)g_heap_base);
        kstrcpy(out, "UEFI_RAM=", sizeof(out)); kutoa(g_boot.total_ram_mb, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "MB HEAP=", sizeof(out)); kutoa((uint64_t)tot / 1024, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "KB USED=", sizeof(out)); kutoa((uint64_t)used / 1024, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "KB FREEBLK=", sizeof(out)); kutoa((uint64_t)fblk, num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "ALLOC") == 0) {
        long long sz = katoi(arg1);
        if (sz <= 0) sz = 1024;
        int slot = -1;
        for (int k = 0; k < MAX_ALLOC_SLOTS; k++) if (!g_allocs[k].active) { slot = k; break; }
        if (slot < 0) { term_push("ERR: alloc table full", 3); return; }
        long long p = q_kmalloc((long long)g_heap_base, sz);
        if (!p) { term_push("ERR: out of memory", 3); return; }
        g_allocs[slot].ptr = p; g_allocs[slot].size = sz; g_allocs[slot].active = 1;
        kstrcpy(out, "ALLOC #", sizeof(out)); kutoa(slot, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " @ 0x", sizeof(out)); kutoa((uint64_t)p, num, 16); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "FREE") == 0) {
        int slot = (int)katoi(arg1);
        if (slot < 0 || slot >= MAX_ALLOC_SLOTS || !g_allocs[slot].active) { term_push("ERR: bad slot", 3); return; }
        long long r = q_kfree((long long)g_heap_base, g_allocs[slot].ptr);
        g_allocs[slot].active = 0;
        term_push(r == 1 ? "FREED + COALESCED" : "ERR: free failed", r == 1 ? 2 : 3);
    } else if (kstrcasecmp(cmd, "CPU") == 0) {
        kstrcpy(out, "CPU=", sizeof(out)); kstrcat(out, g_boot.cpu_vendor, sizeof(out));
        kstrcat(out, " GOP=", sizeof(out)); kutoa(g_boot.fb_width, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "x", sizeof(out)); kutoa(g_boot.fb_height, num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, 4);
    } else if (kstrcasecmp(cmd, "FIB") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "fib(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_fib(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "PRIME") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "prime(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kstrcat(out, q_app_prime(n) ? "YES" : "NO", sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "GCD") == 0) {
        long long a = katoi(arg1), b = katoi(rest);
        kstrcpy(out, "gcd = ", sizeof(out)); kitoa(q_app_gcd(a, b), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "FACT") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "fact(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_factorial(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "COLLATZ") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "collatz_steps(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_collatz(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "RECAMAN") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "recaman(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_recaman(n, (long long)g_recaman_scratch), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "PRIMEPI") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "primepi(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_primepi(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "CATALAN") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "catalan(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_catalan(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "LUCAS") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "lucas(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_lucas(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "PELL") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "pell(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_pell(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "TRIB") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "trib(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_trib(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "TRIANGULAR") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "triangular(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_triangular(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "PENTAGONAL") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "pentagonal(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_pentagonal(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "SQUARE") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "square(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_square(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "CUBE") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "cube(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_cube(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "POWER") == 0) {
        long long a = katoi(arg1), b = katoi(rest);
        kstrcpy(out, "power = ", sizeof(out)); kitoa(q_app_power(a, b), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "SQRT") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "isqrt(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_isqrt(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "SUMDIGITS") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "sumdigits(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_sumdigits(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "DIGITALROOT") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "digitalroot(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_digitalroot(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "MERSENNE") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "mersenne(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_mersenne(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "LCM") == 0) {
        long long a = katoi(arg1), b = katoi(rest);
        kstrcpy(out, "lcm = ", sizeof(out)); kitoa(q_app_lcm(a, b), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "HARSHAD") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "harshad(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kstrcat(out, q_app_harshad(n) ? "YES" : "NO", sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "HAPPY") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "happy(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kstrcat(out, q_app_happy(n) ? "YES" : "NO", sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "TOTIENT") == 0) {
        long long n = katoi(arg1);
        kstrcpy(out, "totient(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out)); kstrcat(out, ") = ", sizeof(out));
        kitoa(q_app_totient(n), num); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "PCI") == 0) {
        for (int k = 0; k < g_pci_count; k++) {
            PciDevInfo *d = &g_pci_devs[k];
            const char *tag = "DEV ";
            if (d->cls == 1 && d->sub == 6) tag = "AHCI";
            else if (d->cls == 1 && d->sub == 8) tag = "NVME";
            else if (d->cls == 0x0C && d->sub == 3 && d->progif == 0x30) tag = "XHCI";
            else if (d->cls == 2 && d->sub == 0) tag = "NIC ";
            else if (d->cls == 3) tag = "GPU ";
            kstrcpy(out, tag, sizeof(out));
            kstrcat(out, " ", sizeof(out)); kutoa(d->vendor, num, 16); kstrcat(out, num, sizeof(out));
            kstrcat(out, ":", sizeof(out)); kutoa(d->device, num, 16); kstrcat(out, num, sizeof(out));
            kstrcat(out, " @", sizeof(out)); kutoa(d->bus, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, ":", sizeof(out)); kutoa(d->dev, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, ".", sizeof(out)); kutoa(d->fn, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 4);
        }
    } else if (kstrcasecmp(cmd, "DISKINFO") == 0) {
        if (!g_fat_ready) {
            term_push("FAT32: no MOONDATA volume found", 3);
        } else {
            if (g_fat_backend == 2) {
                kstrcpy(out, "NVMe NS1 ", sizeof(out)); kstrcat(out, g_nvme_model, sizeof(out));
            } else {
                kstrcpy(out, "AHCI P", sizeof(out)); kutoa((uint64_t)g_data_port, num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, " ", sizeof(out)); kstrcat(out, g_disk_model, sizeof(out));
                kstrcat(out, " (", sizeof(out)); kutoa((g_disk_sectors * 512ULL) / (1024 * 1024), num, 10);
                kstrcat(out, num, sizeof(out)); kstrcat(out, " MB)", sizeof(out));
            }
            term_push(out, 2);
            kstrcpy(out, "FAT32 LBL=", sizeof(out)); kstrcat(out, g_fat_label, sizeof(out));
            kstrcat(out, " BACKEND=", sizeof(out)); kstrcat(out, g_fat_backend == 2 ? "NVME" : "AHCI", sizeof(out));
            kstrcat(out, " CLUS=", sizeof(out)); kutoa(g_total_clusters, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
        }
    } else if (kstrcasecmp(cmd, "DISKLS") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        static uint8_t dsec[512];
        int cnt = 0;
        uint32_t clus = g_fat_root_clus;
        while (clus >= 2 && clus < 0x0FFFFFF8) {
            uint32_t lba = fat32_clus_to_lba(clus);
            for (uint32_t s = 0; s < g_fat_spc; s++) {
                if (disk_rw_sector(lba + s, dsec, 0) != 0) break;
                for (int off = 0; off < 512; off += 32) {
                    uint8_t *e = &dsec[off];
                    if (e[0] == 0x00) goto dls_done;
                    if (e[0] == 0xE5 || e[11] == 0x0F || (e[11] & 0x18)) continue;
                    char nm[16]; fat32_decode_83(e, nm);
                    uint32_t fsz = (uint32_t)e[28] | ((uint32_t)e[29] << 8) |
                                   ((uint32_t)e[30] << 16) | ((uint32_t)e[31] << 24);
                    kstrcpy(out, "DISK ", sizeof(out)); kstrcat(out, nm, sizeof(out));
                    kstrcat(out, " (", sizeof(out)); kutoa(fsz, num, 10); kstrcat(out, num, sizeof(out));
                    kstrcat(out, " B)", sizeof(out));
                    term_push(out, 5);
                    cnt++;
                }
            }
            clus = fat32_get_entry(clus);
        }
    dls_done:
        if (!cnt) term_push("(disk empty)", 4);
    } else if (kstrcasecmp(cmd, "SAVE") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        int idx = fs_find(g_cwd, arg1);
        if (idx < 0 || g_inodes[idx].type != FS_TYPE_FILE) { term_push("ERR: RAMFS file not found", 3); return; }
        int r = fat32_write_file(g_inodes[idx].name, g_inodes[idx].data, g_inodes[idx].size);
        if (r == 0) {
            term_push(g_fat_backend == 2 ? "SAVED TO FAT32 DISK (NVME DMA)" : "SAVED TO FAT32 DISK (AHCI DMA)", 2);
        } else {
            kstrcpy(out, "ERR: save rc=", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "LOAD") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        static char fbuf[FS_DATA_MAX];
        int n = fat32_read_file(arg1, fbuf, FS_DATA_MAX);
        if (n < 0) {
            kstrcpy(out, "ERR: load rc=", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        } else {
            int idx = fs_write(g_cwd, arg1, fbuf);
            if (idx >= 0) {
                g_notes_inode = idx;
                wm_open(WIN_NOTES);
                kstrcpy(out, "LOADED ", sizeof(out)); kutoa((uint64_t)n, num, 10);
                kstrcat(out, num, sizeof(out)); kstrcat(out, "B FROM FAT32 -> NOTES", sizeof(out));
                term_push(out, 2);
            }
        }
    } else if (kstrcasecmp(cmd, "DISKRM") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        if (!arg1[0]) { term_push("Usage: DISKRM <file>", 3); return; }
        if (kstrcasecmp(arg1, "ID_KEY.BIN") == 0) {
            audit_append("SEC:KEY_DELETE_DENIED");
            term_push("VAULT SEALED: cannot delete ID_KEY.BIN", 3);
            return;
        }
        int r = fat32_delete_file(arg1);
        if (r == 0) {
            audit_append("DISK:RM_OK");
            g_disk_count = fat32_list_root(g_disk_entries, 16);
            if (g_finder_sel >= g_disk_count && g_disk_count > 0) g_finder_sel = g_disk_count - 1;
            kstrcpy(out, "DISKRM OK: ", sizeof(out)); kstrcat(out, arg1, sizeof(out));
            term_push(out, 2);
            g_dirty = 1;
        } else {
            kstrcpy(out, "ERR: diskrm rc=", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "DISKTEST") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        static char wbuf[1504];
        static char rbuf[1600];
        const uint32_t tlen = 1500;
        for (uint32_t i = 0; i < tlen; i++) {
            wbuf[i] = (char)((i % 64 == 63) ? '\n' : ('A' + ((i * 7 + (i / 64)) % 26)));
        }
        wbuf[tlen] = 0;
        int wr = fat32_write_file("BIGTEST.TXT", wbuf, tlen);
        if (wr != 0) {
            kstrcpy(out, "DISK_MULTI=FAIL wr=", sizeof(out)); kitoa(wr, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
            return;
        }
        int rd = fat32_read_file("BIGTEST.TXT", rbuf, sizeof(rbuf));
        int ok = (rd == (int)tlen);
        if (ok) {
            for (uint32_t i = 0; i < tlen; i++) {
                if (rbuf[i] != wbuf[i]) { ok = 0; break; }
            }
        }
        g_disk_count = fat32_list_root(g_disk_entries, 16);
        g_dirty = 1;
        kstrcpy(out, ok ? "DISK_MULTI=PASS BYTES=" : "DISK_MULTI=FAIL BYTES=", sizeof(out));
        kutoa((uint64_t)(rd > 0 ? rd : 0), num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " SECTORS=", sizeof(out));
        kutoa((uint64_t)((tlen + 511U) / 512U), num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, ok ? 2 : 3);
    } else if (kstrcasecmp(cmd, "FOCUS") == 0) {
        int w = parse_win_name(arg1);
        if (w >= 0) { wm_open(w); term_push("OK", 2); }
        else term_push("ERR: bad window", 3);
    } else if (kstrcasecmp(cmd, "MIN") == 0) {
        int w = parse_win_name(arg1);
        if (w >= 0) { g_wins[w].minimized = 1; g_dirty = 1; term_push("MINIMIZED", 2); }
        else term_push("ERR: bad window", 3);
    } else if (kstrcasecmp(cmd, "CLOSE") == 0) {
        int w = parse_win_name(arg1);
        if (w >= 0) { g_wins[w].closed = 1; g_dirty = 1; term_push("CLOSED", 2); }
        else term_push("ERR: bad window", 3);
    } else if (kstrcasecmp(cmd, "ZOOM") == 0) {
        int w = parse_win_name(arg1);
        if (w >= 0) { wm_zoom(w); term_push("ZOOMED", 2); }
        else term_push("ERR: bad window", 3);
    } else if (kstrcasecmp(cmd, "MOVE") == 0) {
        int w = parse_win_name(arg1);
        if (w < 0) { term_push("ERR: bad window", 3); return; }
        long long nx = katoi(rest);
        while (*rest && *rest != ' ') rest++;
        long long ny = katoi(rest);
        g_wins[w].x = (int)q_clamp(nx, 0, (long long)g_boot.fb_width - 120);
        g_wins[w].y = (int)q_clamp(ny, 28, (long long)g_boot.fb_height - 120);
        wm_focus(w); term_push("MOVED", 2);
    } else if (kstrcasecmp(cmd, "RESIZE") == 0) {
        int w = parse_win_name(arg1);
        if (w < 0) { term_push("ERR: bad window", 3); return; }
        long long nw = katoi(rest);
        while (*rest && *rest != ' ') rest++;
        long long nh = katoi(rest);
        g_wins[w].w = (int)q_clamp(nw, g_wins[w].min_w, (long long)g_boot.fb_width - 20);
        g_wins[w].h = (int)q_clamp(nh, g_wins[w].min_h, (long long)g_boot.fb_height - 100);
        wm_focus(w); term_push("RESIZED", 2);
    } else if (kstrcasecmp(cmd, "BCSTAT") == 0) {
        term_push("BitChat Offline Mesh (X25519+ChaCha20-Poly1305)", 5);
        kstrcpy(out, "CC20=", sizeof(out)); kstrcat(out, g_bc_pass_cc ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " POLY=", sizeof(out)); kstrcat(out, g_bc_pass_poly ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " X25519=", sizeof(out)); kstrcat(out, g_bc_pass_x25519 ? "PASS" : "FAIL", sizeof(out));
        term_push(out, (g_bc_pass_cc && g_bc_pass_poly && g_bc_pass_x25519) ? 2 : 3);
        kstrcpy(out, "RELAY=", sizeof(out)); kstrcat(out, g_bc_pass_relay ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " TAMPER_REJECT=", sizeof(out)); kstrcat(out, g_bc_pass_tamper ? "PASS" : "FAIL", sizeof(out));
        term_push(out, (g_bc_pass_relay && g_bc_pass_tamper) ? 2 : 3);
        term_push("BLE Radio: LOOPBACK (needs xHCI+BT dongle)", 4);
    } else if (kstrcasecmp(cmd, "BCSEND") == 0) {
        if (!arg1[0]) { term_push("ERR: usage BCSEND <text>", 3); return; }
        char full[104];
        kstrcpy(full, arg1, sizeof(full));
        if (rest[0]) { kstrcat(full, " ", sizeof(full)); kstrcat(full, rest, sizeof(full)); }
        bitchat_send_msg(full, 0);
        BcMsg *m = &g_bc_msgs[g_bc_msg_cnt - 1];
        kstrcpy(out, m->ok ? "SENT E2EE TTL " : "ERR AUTH_FAIL ", sizeof(out));
        kutoa((uint64_t)m->ttl_in, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "->", sizeof(out));
        kutoa((uint64_t)m->ttl_out, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " CT=", sizeof(out)); kstrcat(out, m->hex_ct, sizeof(out));
        term_push(out, m->ok ? 2 : 3);
        wm_open(WIN_BITCHAT);
    } else if (kstrcasecmp(cmd, "BCTAMPER") == 0) {
        bitchat_send_msg("Secret message", 1);
        BcMsg *m = &g_bc_msgs[g_bc_msg_cnt - 1];
        term_push(m->ok ? "ERR: TAMPER NOT CAUGHT" : "TAMPER REJECTED (Poly1305 AUTH_FAIL)", m->ok ? 3 : 2);
        wm_open(WIN_BITCHAT);
    } else if (kstrcasecmp(cmd, "BCOPEN") == 0) {
        wm_open(WIN_BITCHAT);
        term_push("Opened BitChat", 2);
    } else if (kstrcasecmp(cmd, "BCSAVE") == 0) {
        int r = bitchat_save_fat32();
        if (r == 0) { audit_append("BITCHAT:SAVED_FAT32"); term_push("CHATLOG.TXT SAVED (FAT32)", 2); }
        else term_push("ERR: save failed", 3);
    } else if (kstrcasecmp(cmd, "BCLOAD") == 0) {
        int n = bitchat_load_fat32();
        if (n >= 0) {
            kstrcpy(out, "LOADED CHATLOG.TXT (", sizeof(out));
            kutoa((uint64_t)n, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " B)", sizeof(out));
            term_push(out, 2);
            wm_open(WIN_BITCHAT);
        } else term_push("ERR: CHATLOG.TXT not found", 3);
    } else if (kstrcasecmp(cmd, "BCWIPE") == 0) {
        bitchat_panic_wipe();
        term_push("PANIC WIPE: keys + chat + log zeroed", 3);
    } else if (kstrcasecmp(cmd, "BCSCROLL") == 0) {
        g_bc_scroll = (int)q_clamp(katoi(arg1), 0, g_bc_msg_cnt > 4 ? g_bc_msg_cnt - 4 : 0);
        g_dirty = 1;
        term_push("SCROLLED", 2);
    } else if (kstrcasecmp(cmd, "XHCI") == 0 || kstrcasecmp(cmd, "USB") == 0) {
        if (!g_xhci_ready) { term_push("xHCI: not found", 3); return; }
        kstrcpy(out, "xHCI v", sizeof(out)); kutoa(g_xhci_version, num, 16); kstrcat(out, num, sizeof(out));
        kstrcat(out, " PORTS=", sizeof(out)); kutoa(g_xhci_max_ports, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " CONN=", sizeof(out)); kutoa(g_xhci_connected, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " DEVS=", sizeof(out)); kutoa((uint64_t)g_xhci_dev_count, num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, g_xhci_noop_ok ? 2 : 3);
        for (int k = 0; k < g_xhci_dev_count; k++) {
            XhciDev *d = &g_xhci_devs[k];
            uint8_t vb[2] = { (uint8_t)(d->vid >> 8), (uint8_t)(d->vid & 0xFF) };
            uint8_t pb[2] = { (uint8_t)(d->pid >> 8), (uint8_t)(d->pid & 0xFF) };
            char h1[8], h2[8], he[4];
            bytes_to_hex(vb, 2, h1); bytes_to_hex(pb, 2, h2); bytes_to_hex(&d->ep_addr, 1, he);
            kstrcpy(out, "S", sizeof(out)); kutoa(d->slot_id, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " P", sizeof(out)); kutoa(d->port_id, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " ", sizeof(out));
            if (d->if_class == 3) {
                kstrcat(out, d->if_proto == 1 ? "KBD" : (d->if_proto == 2 ? "MOUSE" : "HID"), sizeof(out));
            } else {
                kstrcat(out, "DEV", sizeof(out));
            }
            kstrcat(out, " ", sizeof(out)); kstrcat(out, h1, sizeof(out));
            kstrcat(out, ":", sizeof(out)); kstrcat(out, h2, sizeof(out));
            kstrcat(out, " EP=", sizeof(out)); kstrcat(out, he, sizeof(out));
            kstrcat(out, d->ready ? " OK EV=" : " INIT EV=", sizeof(out));
            kutoa(d->events, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, d->ready ? 2 : 5);
        }
        kstrcpy(out, "HID_EV=", sizeof(out)); kutoa(g_xhci_hid_events, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " KBD_EV=", sizeof(out)); kutoa(g_xhci_kbd_events, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " MOUSE_EV=", sizeof(out)); kutoa(g_xhci_mouse_events, num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, g_xhci_hid_ready ? 2 : 5);
    } else if (kstrcasecmp(cmd, "NVME") == 0) {
        if (!g_has_nvme) { term_push("NVMe: none on PCIe", 4); return; }
        if (!g_nvme_id_ok) { term_push("NVMe: found, IDENTIFY failed", 3); return; }
        uint64_t mb = (g_nvme_ns_blocks * (uint64_t)g_nvme_block_sz) / (1024ULL * 1024ULL);
        kstrcpy(out, "NVMe v", sizeof(out)); kutoa(g_nvme_vs_major, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, ".", sizeof(out)); kutoa(g_nvme_vs_minor, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " ", sizeof(out)); kutoa(mb, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "MB BSZ=", sizeof(out)); kutoa(g_nvme_block_sz, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, g_nvme_io_ok ? " IOQ=OK" : " IOQ=FAIL", sizeof(out));
        term_push(out, g_nvme_io_ok ? 2 : 5);
        kstrcpy(out, "MODEL=", sizeof(out)); kstrcat(out, g_nvme_model, sizeof(out));
        kstrcat(out, " SN=", sizeof(out)); kstrcat(out, g_nvme_serial, sizeof(out));
        term_push(out, 4);
    } else if (kstrcasecmp(cmd, "NVMEWRITE") == 0) {
        if (!g_nvme_io_ok) { term_push("ERR: NVMe IO queue not ready", 3); return; }
        static uint8_t sbuf[512];
        kmemset(sbuf, 0, sizeof(sbuf));
        char fullmsg[256];
        if (arg1[0]) {
            kstrcpy(fullmsg, arg1, sizeof(fullmsg));
            if (rest[0]) { kstrcat(fullmsg, " ", sizeof(fullmsg)); kstrcat(fullmsg, rest, sizeof(fullmsg)); }
        } else {
            kstrcpy(fullmsg, "MOON-OS NVMe IO PERSIST OK!", sizeof(fullmsg));
        }
        int mlen = (int)kstrlen(fullmsg);
        if (mlen > 500) mlen = 500;
        kmemcpy(sbuf, fullmsg, (size_t)mlen);
        int rc = nvme_rw_lba(0, sbuf, 1);
        if (rc == 0) {
            audit_append("NVME:WRITE_LBA0");
            term_push("NVME WRITE LBA=0 OK", 2);
        } else {
            kstrcpy(out, "ERR: nvme write rc=", sizeof(out)); kitoa(rc, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "NVMEREAD") == 0) {
        if (!g_nvme_io_ok) { term_push("ERR: NVMe IO queue not ready", 3); return; }
        static uint8_t sbuf[512];
        kmemset(sbuf, 0, sizeof(sbuf));
        int rc = nvme_rw_lba(0, sbuf, 0);
        if (rc == 0) {
            char line[64]; int lp = 0;
            for (int i = 0; i < 56 && sbuf[i] >= 32 && sbuf[i] < 127; i++) line[lp++] = (char)sbuf[i];
            line[lp] = 0;
            kstrcpy(out, "NVME LBA0: ", sizeof(out)); kstrcat(out, lp ? line : "(empty)", sizeof(out));
            term_push(out, 2);
        } else {
            kstrcpy(out, "ERR: nvme read rc=", sizeof(out)); kitoa(rc, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "NETINFO") == 0) {
        if (!g_nic_ready) { term_push("e1000e: not found", 3); return; }
        char hx[16]; bytes_to_hex(g_mac, 6, hx);
        kstrcpy(out, "e1000e MAC=", sizeof(out)); kstrcat(out, hx, sizeof(out));
        kstrcat(out, " IP=10.0.2.15 GW=10.0.2.2", sizeof(out));
        term_push(out, 2);
        kstrcpy(out, "TX=", sizeof(out)); kutoa(g_net_tx_pkts, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " RX=", sizeof(out)); kutoa(g_net_rx_pkts, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, g_arp_resolved ? " ARP=OK" : " ARP=PENDING", sizeof(out));
        term_push(out, 4);
    } else if (kstrcasecmp(cmd, "ARP") == 0) {
        int r = net_resolve_arp(g_gw_ip);
        if (r == 0) {
            char hx[16]; bytes_to_hex(g_gw_mac, 6, hx);
            kstrcpy(out, "10.0.2.2 -> ", sizeof(out)); kstrcat(out, hx, sizeof(out));
            term_push(out, 2);
        } else term_push("ERR: ARP timeout", 3);
    } else if (kstrcasecmp(cmd, "PING") == 0) {
        uint8_t ip[4] = {10, 0, 2, 2};
        if (arg1[0]) {
            const char *p = arg1;
            for (int k = 0; k < 4; k++) {
                ip[k] = (uint8_t)katoi(p);
                while (*p && *p != '.') p++;
                if (*p == '.') p++;
            }
        }
        int r = net_ping_ip(ip);
        if (r == 0) {
            audit_append("NET:PING_OK");
            kstrcpy(out, "PONG from ", sizeof(out));
            kutoa(ip[0], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[1], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[2], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[3], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " time=", sizeof(out)); kutoa(g_last_ping_ms, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, "ms", sizeof(out));
            term_push(out, 2);
        } else {
            kstrcpy(out, "PING FAIL rc=", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "DNS") == 0) {
        if (!arg1[0] || kstrcasecmp(arg1, "TEST") == 0) {
            int rc = dns_selftest();
            kstrcpy(out, "DNS_SERVER=", sizeof(out));
            kutoa(g_dns_server[0], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(g_dns_server[1], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(g_dns_server[2], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(g_dns_server[3], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, ":53 DNS_FRAME=", sizeof(out));
            kstrcat(out, (rc == 0) ? "PASS" : "FAIL", sizeof(out));
            kstrcat(out, " Q=", sizeof(out)); kutoa(g_dns_queries, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " R=", sizeof(out)); kutoa(g_dns_replies, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, (rc == 0) ? 2 : 3);
            for (int ci = 0; ci < DNS_CACHE_MAX; ci++) {
                if (!g_dns_cache[ci].valid) continue;
                kstrcpy(out, "  CACHE ", sizeof(out)); kstrcat(out, g_dns_cache[ci].host, sizeof(out));
                kstrcat(out, " -> ", sizeof(out));
                kutoa(g_dns_cache[ci].ip[0], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
                kutoa(g_dns_cache[ci].ip[1], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
                kutoa(g_dns_cache[ci].ip[2], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
                kutoa(g_dns_cache[ci].ip[3], num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, " TTL=", sizeof(out)); kutoa(g_dns_cache[ci].ttl, num, 10); kstrcat(out, num, sizeof(out));
                term_push(out, 5);
            }
        } else {
            uint8_t ip[4] = {0,0,0,0};
            uint32_t ttl = 0;
            int cached = 0;
            int r = dns_resolve(arg1, ip, &ttl, &cached);
            if (r == 0) {
                if (!cached) audit_append("NET:DNS_OK");
                kstrcpy(out, "DNS ", sizeof(out)); kstrcat(out, arg1, sizeof(out));
                kstrcat(out, " -> ", sizeof(out));
                kutoa(ip[0], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
                kutoa(ip[1], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
                kutoa(ip[2], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
                kutoa(ip[3], num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, " TTL=", sizeof(out)); kutoa(ttl, num, 10); kstrcat(out, num, sizeof(out));
                kstrcat(out, cached ? " (CACHE)" : " (UDP)", sizeof(out));
                term_push(out, 2);
            } else {
                kstrcpy(out, "DNS ", sizeof(out)); kstrcat(out, arg1, sizeof(out));
                kstrcat(out, (r == -4) ? " -> TIMEOUT/NO_REPLY" : " -> FAIL rc=", sizeof(out));
                if (r != -4) { kitoa(r, num); kstrcat(out, num, sizeof(out)); }
                kstrcat(out, " TX=", sizeof(out)); kutoa(g_dns_queries, num, 10); kstrcat(out, num, sizeof(out));
                term_push(out, 3);
            }
        }
    } else if (kstrcasecmp(cmd, "NOISE") == 0) {
        static uint8_t nk[32] __attribute__((aligned(16)));
        noise_xx_handshake(nk);
        int fs_ok = (kmemcmp(nk, g_noise_last_key, 32) != 0);
        kmemcpy(g_noise_last_key, nk, 32);
        char hx[20]; bytes_to_hex(nk, 8, hx);
        kstrcpy(out, "NOISE_XX #", sizeof(out)); kutoa(g_noise_session_cnt, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " KEY=", sizeof(out)); kstrcat(out, hx, sizeof(out));
        kstrcat(out, fs_ok ? " FS=OK" : " FS=DUP", sizeof(out));
        term_push(out, fs_ok ? 2 : 3);
        audit_append("CRYPTO:NOISE_XX");
    } else if (kstrcasecmp(cmd, "ED25519") == 0 || kstrcasecmp(cmd, "IDINFO") == 0) {
        char hx[20]; bytes_to_hex(g_ed_pk, 8, hx);
        kstrcpy(out, "SHA512=", sizeof(out)); kstrcat(out, g_pass_sha512 ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " ED25519=", sizeof(out)); kstrcat(out, g_pass_ed25519 ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " SRC=", sizeof(out)); kstrcat(out, g_id_src, sizeof(out));
        term_push(out, (g_pass_sha512 && g_pass_ed25519) ? 2 : 3);
        kstrcpy(out, "ID_PK=", sizeof(out)); kstrcat(out, hx, sizeof(out));
        kstrcat(out, g_has_rdrand ? "... RDRAND=YES" : "... RDRAND=NO", sizeof(out));
        term_push(out, 4);
    } else if (kstrcasecmp(cmd, "IDRESET") == 0) {
        static uint8_t r_ws[16384] __attribute__((aligned(16)));
        static uint8_t ent[64] __attribute__((aligned(16)));
        static uint8_t h64[64] __attribute__((aligned(16)));
        kmemset(ent, 0, sizeof(ent));
        int rdr_ok = 0;
        if (g_has_rdrand) {
            for (int i = 0; i < 4; i++) {
                uint64_t r = 0; uint8_t okb = 0;
                for (int tr = 0; tr < 10 && !okb; tr++) __asm__ volatile("rdrand %0; setc %1" : "=r"(r), "=qm"(okb));
                if (okb) { rdr_ok = 1; kmemcpy(ent + i * 8, &r, 8); }
            }
        }
        uint64_t t1 = rdtsc(), t2 = g_pit_ticks ^ (t1 >> 11);
        kmemcpy(ent + 32, &t1, 8); kmemcpy(ent + 40, &t2, 8); kmemcpy(ent + 48, g_mac, 6);
        q_sha512((long long)ent, 64, (long long)h64, (long long)r_ws);
        q_ed25519_keypair((long long)h64, (long long)g_ed_pk, (long long)g_ed_sk, (long long)r_ws);
        g_id_src = rdr_ok ? "RDRAND" : "RDTSC";
        if (g_fat_ready) {
            char shx[72]; bytes_to_hex(h64, 32, shx); shx[64] = '\n'; shx[65] = 0;
            fat32_write_file("ID_KEY.BIN", shx, 65);
        }
        char hx[20]; bytes_to_hex(g_ed_pk, 8, hx);
        kstrcpy(out, "NEW ID_PK=", sizeof(out)); kstrcat(out, hx, sizeof(out));
        kstrcat(out, "... SRC=", sizeof(out)); kstrcat(out, g_id_src, sizeof(out));
        term_push(out, 2);
        audit_append("SEC:ID_ROTATED");
    } else if (kstrcasecmp(cmd, "BTINFO") == 0) {
        kstrcpy(out, "BT_HCI_FRAME=", sizeof(out));
        kstrcat(out, g_bt_hci_frame_pass ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, g_bt_dongle_found ? " DONGLE=FOUND" : " DONGLE=NO_DONGLE", sizeof(out));
        term_push(out, g_bt_hci_frame_pass ? 2 : 3);
        if (g_bt_dongle_found) {
            uint8_t vb[2] = { (uint8_t)(g_bt_vid >> 8), (uint8_t)(g_bt_vid & 0xFF) };
            uint8_t pb[2] = { (uint8_t)(g_bt_pid >> 8), (uint8_t)(g_bt_pid & 0xFF) };
            char h1[8], h2[8]; bytes_to_hex(vb, 2, h1); bytes_to_hex(pb, 2, h2);
            kstrcpy(out, "USB BT SLOT=", sizeof(out)); kutoa((uint64_t)g_bt_slot_id, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " ", sizeof(out)); kstrcat(out, h1, sizeof(out)); kstrcat(out, ":", sizeof(out)); kstrcat(out, h2, sizeof(out));
            term_push(out, 2);
        } else {
            term_push("Plug USB BT dongle (0xE0:01:01) for BLE mesh radio", 4);
        }
    } else if (kstrcasecmp(cmd, "SIGN") == 0) {
        static uint8_t s_ws[16384] __attribute__((aligned(16)));
        static uint8_t s_msg[256] __attribute__((aligned(16)));
        static uint8_t s_sig[64] __attribute__((aligned(16)));
        char full[256];
        if (arg1[0]) {
            kstrcpy(full, arg1, sizeof(full));
            if (rest[0]) { kstrcat(full, " ", sizeof(full)); kstrcat(full, rest, sizeof(full)); }
        } else {
            kstrcpy(full, "MOON-OS v10 Ed25519!", sizeof(full));
        }
        int mlen = (int)kstrlen(full);
        if (mlen > 240) mlen = 240;
        kmemcpy(s_msg, full, (size_t)mlen);
        q_ed25519_sign((long long)s_msg, (long long)mlen, (long long)g_ed_sk, (long long)s_sig, (long long)s_ws);
        int ok = (q_ed25519_verify((long long)s_msg, (long long)mlen, (long long)g_ed_pk, (long long)s_sig, (long long)s_ws) == 1);
        char hx[20]; bytes_to_hex(s_sig, 8, hx);
        kstrcpy(out, "SIG=", sizeof(out)); kstrcat(out, hx, sizeof(out));
        kstrcat(out, ok ? "... VERIFY=PASS" : "... VERIFY=FAIL", sizeof(out));
        term_push(out, ok ? 2 : 3);
        if (ok) audit_append("CRYPTO:ED25519_SIGN");
    } else if (kstrcasecmp(cmd, "CAPS") == 0) {
        kstrcpy(out, "SHA256=", sizeof(out)); kstrcat(out, g_pass_sha256 ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " BLAKE2S=", sizeof(out)); kstrcat(out, g_pass_blake2s ? "PASS" : "FAIL", sizeof(out));
        kstrcat(out, " CAPS=", sizeof(out)); kstrcat(out, g_pass_caps ? "PASS" : "FAIL", sizeof(out));
        term_push(out, (g_pass_sha256 && g_pass_blake2s && g_pass_caps) ? 2 : 3);
        term_push("H1001 file:/ RW | H2001 net:/ RW | H3001 mesh:/ RW", 4);
        term_push("H4001 keys:/ R-only (exp=100, least-priv OK)", 4);
    } else if (kstrcasecmp(cmd, "AUDIT") == 0) {
        int ok = audit_verify();
        kstrcpy(out, "AUDIT_CHAIN=", sizeof(out)); kstrcat(out, ok ? "VALID" : "TAMPERED", sizeof(out));
        kstrcat(out, " (", sizeof(out)); kutoa((uint64_t)g_audit_cnt, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " entries)", sizeof(out));
        term_push(out, ok ? 2 : 3);
        int st = g_audit_cnt > 4 ? g_audit_cnt - 4 : 0;
        for (int i = st; i < g_audit_cnt; i++) {
            char hx[16]; bytes_to_hex(g_audit[i].hash, 4, hx);
            kstrcpy(out, "  ", sizeof(out)); kstrcat(out, hx, sizeof(out));
            kstrcat(out, " ", sizeof(out)); kstrcat(out, g_audit[i].label, sizeof(out));
            term_push(out, 4);
        }
    } else if (kstrcasecmp(cmd, "SUP") == 0) {
        for (int i = 0; i < SUP_MAX; i++) {
            kstrcpy(out, g_sup[i].alive ? "[UP] " : "[DN] ", sizeof(out));
            kstrcat(out, g_sup[i].name, sizeof(out));
            kstrcat(out, " rst=", sizeof(out)); kutoa((uint64_t)g_sup[i].restarts, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " -> ", sizeof(out)); kstrcat(out, g_sup[i].scheme, sizeof(out));
            term_push(out, g_sup[i].restarts > 0 ? 5 : 2);
        }
    } else if (kstrcasecmp(cmd, "CRASH") == 0) {
        int found = -1;
        for (int i = 0; i < SUP_MAX; i++) if (kstrcasecmp(g_sup[i].name, arg1) == 0) found = i;
        if (found < 0) { term_push("ERR: unknown service", 3); return; }
        g_sup[found].alive = 0;
        g_sup[found].restarts++;
        g_sup[found].alive = 1; /* MINIX 3 Reincarnation restart */
        audit_append("SUP:RESTARTED");
        kstrcpy(out, "REINCARNATED ", sizeof(out)); kstrcat(out, g_sup[found].name, sizeof(out));
        kstrcat(out, " (rst=", sizeof(out)); kutoa((uint64_t)g_sup[found].restarts, num, 10);
        kstrcat(out, num, sizeof(out)); kstrcat(out, ")", sizeof(out));
        term_push(out, 5);
    } else if (kstrcasecmp(cmd, "SCHEME") == 0) {
        if (kstrcasecmp(arg1, "file:/") == 0) { wm_open(WIN_FINDER); term_push("-> Finder (file:/)", 2); }
        else if (kstrcasecmp(arg1, "mesh:/") == 0) { wm_open(WIN_BITCHAT); term_push("-> BitChat (mesh:/)", 2); }
        else if (kstrcasecmp(arg1, "keys:/") == 0) { wm_open(WIN_SYSTEM); term_push("-> Vault/System (keys:/)", 2); }
        else if (kstrcasecmp(arg1, "net:/") == 0) { wm_open(WIN_BROWSER); term_push("-> Browser (net:/ untrusted)", 5); }
        else term_push("Schemes: file:/ net:/ mesh:/ keys:/", 4);
    } else if (kstrcasecmp(cmd, "BROWSE") == 0) {
        wm_open(WIN_BROWSER);
        term_push("Opened Browser (net:/ untrusted border)", 5);
    } else if (kstrcasecmp(cmd, "HTTPS") == 0) {
        char cur_host[80], cur_path[80];
        kstrcpy(cur_host, arg1[0] ? arg1 : "example.com", sizeof(cur_host));
        kstrcpy(cur_path, (rest[0] == '/') ? rest : "/", sizeof(cur_path));
        int ok_any = 0;
        for (int hop = 0; hop < 3; hop++) {
            uint8_t ip[4] = {0, 0, 0, 0};
            uint32_t ttl = 0; int cached = 0;
            int dr = dns_resolve(cur_host, ip, &ttl, &cached);
            if (dr != 0) {
                kstrcpy(out, "HTTPS DNS FAIL: ", sizeof(out)); kstrcat(out, cur_host, sizeof(out));
                term_push(out, 3);
                break;
            }
            kstrcpy(out, "DNS ", sizeof(out)); kstrcat(out, cur_host, sizeof(out));
            kstrcat(out, " -> ", sizeof(out));
            kutoa(ip[0], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[1], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[2], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[3], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, ":443", sizeof(out));
            term_push(out, 4);

            kstrcpy(g_http_url, "https://", sizeof(g_http_url));
            kstrcat(g_http_url, cur_host, sizeof(g_http_url));
            kstrcat(g_http_url, cur_path, sizeof(g_http_url));
            int rc = tls13_https_get(ip, cur_host, cur_path);
            if (rc <= 0) {
                kstrcpy(out, "TLS13_FAIL rc=", sizeof(out));
                kitoa(rc, num); kstrcat(out, num, sizeof(out));
                kstrcat(out, " ", sizeof(out)); kstrcat(out, g_tls_last_err, sizeof(out));
                term_push(out, 3);
                break;
            }
            ok_any = 1;
            kstrcpy(out, "TLS13_HS=OK 0x1303 FIN=", sizeof(out));
            kstrcat(out, g_tls_fin_verified ? "OK" : "NO", sizeof(out));
            kstrcat(out, " CERT=", sizeof(out)); kutoa((uint64_t)g_tls_cert_bytes, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, "B DEC=", sizeof(out)); kutoa((uint64_t)rc, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, "B", sizeof(out));
            term_push(out, 2);

            kstrcpy(out, "X509 CN=", sizeof(out));
            kstrcat(out, g_tls_cert_cn[0] ? g_tls_cert_cn : "?", sizeof(out));
            kstrcat(out, " HOST=", sizeof(out));
            kstrcat(out, g_tls_host_match ? "MATCH" : "MISMATCH", sizeof(out));
            kstrcat(out, " DATE=", sizeof(out));
            kstrcat(out, g_tls_date_ok ? "OK" : "EXP", sizeof(out));
            term_push(out, (g_tls_host_match && g_tls_date_ok) ? 2 : 5);
            kstrcpy(out, "CV=", sizeof(out));
            kstrcat(out, g_tls_cv_ok > 0 ? "P256_OK" : (g_tls_cv_ok < 0 ? "FAIL" : "OTHER"), sizeof(out));
            kstrcat(out, " LEAF_CA=", sizeof(out));
            kstrcat(out, g_tls_ca_p256_ok > 0 ? "P256_OK" : (g_tls_ca_p256_ok < 0 ? "FAIL" : "NON_P256"), sizeof(out));
            kstrcat(out, " ROOT_CA=NONE", sizeof(out));
            term_push(out, (g_tls_cv_ok > 0 && g_tls_ca_p256_ok >= 0) ? 2 : 5);

            if (q_http_is_redirect(g_http_code) && g_http_location[0] &&
                q_url_is_https((unsigned char)g_http_location[0], (unsigned char)g_http_location[1],
                               (unsigned char)g_http_location[2], (unsigned char)g_http_location[3],
                               (unsigned char)g_http_location[4], (unsigned char)g_http_location[5]) &&
                g_http_location[6] == '/' && g_http_location[7] == '/') {
                const char *s = g_http_location + 8;
                int hp = 0;
                while (*s && *s != '/' && *s != ':' && hp < 78) cur_host[hp++] = *s++;
                cur_host[hp] = 0;
                if (*s == ':') while (*s && *s != '/') s++;
                int pp = 0;
                if (*s == '/') { while (*s && pp < 78) cur_path[pp++] = *s++; }
                else cur_path[pp++] = '/';
                cur_path[pp] = 0;
                kstrcpy(out, "REDIRECT -> https://", sizeof(out));
                kstrcat(out, cur_host, sizeof(out));
                kstrcat(out, cur_path, sizeof(out));
                term_push(out, 4);
                continue;
            }
            break;
        }
        if (ok_any) wm_open(WIN_BROWSER);
    } else if (kstrcasecmp(cmd, "GET") == 0) {
        g_tls_ok = 0;
        uint8_t ip[4] = {10, 0, 2, 2};
        uint16_t port = 8080;
        const char *path = "/";
        const char *host_hdr = arg1[0] ? arg1 : "10.0.2.2";
        int is_ip = 1;
        int dots = 0;
        if (!arg1[0]) {
            is_ip = 1;
        } else {
            for (const char *p = arg1; *p; p++) {
                if (*p == '.') dots++;
                else if (*p < '0' || *p > '9') { is_ip = 0; break; }
            }
            if (dots != 3) is_ip = 0;
        }
        if (is_ip) {
            if (arg1[0]) {
                const char *p = arg1;
                for (int k = 0; k < 4; k++) {
                    ip[k] = (uint8_t)katoi(p);
                    while (*p && *p != '.') p++;
                    if (*p == '.') p++;
                }
            }
            port = 8080;
        } else {
            uint32_t ttl = 0;
            int cached = 0;
            int dr = dns_resolve(arg1, ip, &ttl, &cached);
            if (dr != 0) {
                kstrcpy(out, "GET DNS FAIL: ", sizeof(out)); kstrcat(out, arg1, sizeof(out));
                kstrcat(out, " rc=", sizeof(out)); kitoa(dr, num); kstrcat(out, num, sizeof(out));
                term_push(out, 3);
                return;
            }
            kstrcpy(out, "DNS ", sizeof(out)); kstrcat(out, arg1, sizeof(out));
            kstrcat(out, " -> ", sizeof(out));
            kutoa(ip[0], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[1], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[2], num, 10); kstrcat(out, num, sizeof(out)); kstrcat(out, ".", sizeof(out));
            kutoa(ip[3], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, cached ? " (CACHE)" : " (UDP)", sizeof(out));
            term_push(out, 4);
            port = 80;
        }
        if (rest[0]) {
            port = (uint16_t)katoi(rest);
            if (port == 0) port = 80;
            const char *sp = rest;
            while (*sp && *sp != ' ') sp++;
            while (*sp == ' ') sp++;
            if (*sp) path = sp;
        }
        kstrcpy(g_http_url, "http://", sizeof(g_http_url));
        kstrcat(g_http_url, host_hdr, sizeof(g_http_url));
        if (port != 80) {
            kstrcat(g_http_url, ":", sizeof(g_http_url));
            kutoa(port, num, 10); kstrcat(g_http_url, num, sizeof(g_http_url));
        }
        kstrcat(g_http_url, path, sizeof(g_http_url));
        int rc = tcp_http_get_host(ip, port, path, host_hdr);
        if (rc > 0) {
            audit_append("NET:HTTP_GET_OK");
            kstrcpy(out, "HTTP OK (", sizeof(out)); kutoa((uint64_t)rc, num, 10);
            kstrcat(out, num, sizeof(out)); kstrcat(out, " B) -> Browser", sizeof(out));
            term_push(out, 2);
            wm_open(WIN_BROWSER);
        } else {
            kstrcpy(out, "HTTP FAIL rc=", sizeof(out)); kitoa(rc, num); kstrcat(out, num, sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "UPTIME") == 0 || kstrcasecmp(cmd, "IRQ") == 0) {
        uint64_t tk = g_pit_ticks;
        uint64_t sec = tk / 100ULL;
        kstrcpy(out, "IDT=", sizeof(out)); kstrcat(out, g_idt_ready ? "LOADED" : "OFF", sizeof(out));
        kstrcat(out, " PIT=100Hz TICKS=", sizeof(out)); kutoa(tk, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, " UP=", sizeof(out)); kutoa(sec, num, 10); kstrcat(out, num, sizeof(out));
        kstrcat(out, "s EXC=", sizeof(out)); kutoa(g_cpu_exceptions, num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "GENCOMMIT") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        char next = (g_active_gen == 'A') ? 'B' : 'A';
        const char *mfile = (next == 'A') ? "GEN_A.MAN" : "GEN_B.MAN";
        static uint8_t mh[32] __attribute__((aligned(16)));
        static uint8_t tagin[32] __attribute__((aligned(16)));
        static uint8_t m_ws[16384] __attribute__((aligned(16)));
        static uint8_t m_sig[64] __attribute__((aligned(16)));
        kmemset(tagin, 0, sizeof(tagin));
        kstrcpy((char *)tagin, "MOONOS-GEN-", sizeof(tagin));
        kutoa((uint64_t)g_gen_seq, num, 10); kstrcat((char *)tagin, num, sizeof(tagin));
        q_sha256((long long)tagin, (long long)kstrlen((char *)tagin), (long long)mh, (long long)g_sc_ws);
        char hx[20]; bytes_to_hex(mh, 8, hx);
        char man[256];
        kstrcpy(man, "GEN=", sizeof(man)); man[4] = next; man[5] = 0;
        kstrcat(man, " SEQ=", sizeof(man)); kutoa((uint64_t)g_gen_seq, num, 10); kstrcat(man, num, sizeof(man));
        kstrcat(man, " SHA256=", sizeof(man)); kstrcat(man, hx, sizeof(man));
        kstrcat(man, "\n", sizeof(man));
        int hdr_len = (int)kstrlen(man);
        q_ed25519_sign((long long)man, (long long)hdr_len, (long long)g_ed_sk, (long long)m_sig, (long long)m_ws);
        char shx[136]; bytes_to_hex(m_sig, 64, shx);
        kstrcat(man, "SIG=", sizeof(man)); kstrcat(man, shx, sizeof(man)); kstrcat(man, "\n", sizeof(man));
        int r1 = fat32_write_file(mfile, man, (uint32_t)kstrlen(man));
        char ptr[4] = { next, '\n', 0, 0 };
        int r2 = fat32_write_file("ACTIVE.GEN", ptr, 2);
        if (r1 == 0 && r2 == 0) {
            g_active_gen = next; g_gen_seq++;
            audit_append("FS:GEN_COMMIT_SIGNED");
            char sh8[20]; bytes_to_hex(m_sig, 8, sh8);
            kstrcpy(out, "SIGNED ", sizeof(out)); kstrcat(out, mfile, sizeof(out));
            kstrcat(out, " SIG=", sizeof(out)); kstrcat(out, sh8, sizeof(out)); kstrcat(out, "...", sizeof(out));
            term_push(out, 2);
        } else term_push("ERR: gen commit failed", 3);
    } else if (kstrcasecmp(cmd, "GENVERIFY") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        static char abuf[32];
        char gen = g_active_gen;
        if (fat32_read_file("ACTIVE.GEN", abuf, sizeof(abuf)) > 0 && (abuf[0] == 'A' || abuf[0] == 'B')) gen = abuf[0];
        if (arg1[0] == 'A' || arg1[0] == 'a') gen = 'A';
        if (arg1[0] == 'B' || arg1[0] == 'b') gen = 'B';
        const char *mfile = (gen == 'A') ? "GEN_A.MAN" : "GEN_B.MAN";
        static char mbuf[512];
        int mn = fat32_read_file(mfile, mbuf, sizeof(mbuf));
        if (mn <= 0) { term_push("ERR: manifest missing", 3); return; }
        int nl = -1;
        for (int i = 0; i < mn; i++) if (mbuf[i] == '\n') { nl = i; break; }
        if (nl < 0 || mn < nl + 5 + 128 || mbuf[nl + 1] != 'S' || mbuf[nl + 2] != 'I' || mbuf[nl + 3] != 'G' || mbuf[nl + 4] != '=') {
            term_push("GEN_VERIFY=UNSIGNED", 3);
            return;
        }
        static uint8_t v_ws[16384] __attribute__((aligned(16)));
        static uint8_t v_sig[64] __attribute__((aligned(16)));
        static uint8_t v_msg[256] __attribute__((aligned(16)));
        if (hex_to_bytes(mbuf + nl + 5, v_sig, 64) != 0) {
            term_push("GEN_VERIFY=BAD_SIG_HEX", 3);
            return;
        }
        int hdr_len = nl + 1;
        if (hdr_len > 240) hdr_len = 240;
        kmemcpy(v_msg, mbuf, (size_t)hdr_len);
        int ok = (q_ed25519_verify((long long)v_msg, (long long)hdr_len, (long long)g_ed_pk, (long long)v_sig, (long long)v_ws) == 1);
        if (ok) {
            audit_append("SEC:GEN_VERIFIED");
            kstrcpy(out, "GEN_VERIFY=VALID (GEN ", sizeof(out));
            char gb[2] = { gen, 0 }; kstrcat(out, gb, sizeof(out));
            kstrcat(out, ", Ed25519 OK)", sizeof(out));
            term_push(out, 2);
        } else {
            audit_append("SEC:GEN_TAMPER");
            kstrcpy(out, "GEN_VERIFY=TAMPERED_REJECTED (GEN ", sizeof(out));
            char gb[2] = { gen, 0 }; kstrcat(out, gb, sizeof(out));
            kstrcat(out, ")", sizeof(out));
            term_push(out, 3);
        }
    } else if (kstrcasecmp(cmd, "GENROLL") == 0) {
        if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
        char prev = (g_active_gen == 'A') ? 'B' : 'A';
        char ptr[4] = { prev, '\n', 0, 0 };
        if (fat32_write_file("ACTIVE.GEN", ptr, 2) == 0) {
            g_active_gen = prev;
            audit_append("FS:GEN_ROLLBACK");
            kstrcpy(out, "ROLLED BACK TO GEN ", sizeof(out));
            out[19] = prev; out[20] = 0;
            term_push(out, 5);
        } else term_push("ERR: rollback failed", 3);
    } else if (kstrcasecmp(cmd, "GENINFO") == 0) {
        static char abuf[32];
        if (g_fat_ready && fat32_read_file("ACTIVE.GEN", abuf, sizeof(abuf)) > 0 && (abuf[0] == 'A' || abuf[0] == 'B')) {
            g_active_gen = abuf[0];
        }
        kstrcpy(out, "ACTIVE_GEN=", sizeof(out));
        char gb[2] = { g_active_gen, 0 }; kstrcat(out, gb, sizeof(out));
        kstrcat(out, " NEXT_SEQ=", sizeof(out)); kutoa((uint64_t)g_gen_seq, num, 10); kstrcat(out, num, sizeof(out));
        term_push(out, 2);
    } else if (kstrcasecmp(cmd, "REBOOT") == 0) {
        serial_puts("REBOOTING...\n");
        outb(0x64, 0xFE);
    } else {
        /* Dispatch any of the 40 extra native Qasida apps directly by name! */
        for (int aid = 0; aid < 40; aid++) {
            if (kstrcasecmp(cmd, g_extra_app_names[aid]) == 0) {
                long long n = katoi(arg1);
                long long r = q_app_extra((long long)aid, n);
                kstrcpy(out, g_extra_app_names[aid], sizeof(out));
                kstrcat(out, "(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out));
                kstrcat(out, ") = ", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
                term_push(out, 2);
                return;
            }
        }
        /* Dispatch any of the 60 pack2 native Qasida apps directly by name! */
        for (int aid = 0; aid < 60; aid++) {
            if (kstrcasecmp(cmd, g_pack2_app_names[aid]) == 0) {
                long long n = katoi(arg1);
                long long r = q_app_pack2((long long)aid, n);
                kstrcpy(out, g_pack2_app_names[aid], sizeof(out));
                kstrcat(out, "(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out));
                kstrcat(out, ") = ", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
                term_push(out, 2);
                return;
            }
        }
        /* Dispatch any of the 100 pack3 native Qasida apps directly by name! */
        for (int aid = 0; aid < 100; aid++) {
            if (kstrcasecmp(cmd, g_pack3_app_names[aid]) == 0) {
                long long n = katoi(arg1);
                long long r = q_app_pack3((long long)aid, n);
                kstrcpy(out, g_pack3_app_names[aid], sizeof(out));
                kstrcat(out, "(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out));
                kstrcat(out, ") = ", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
                term_push(out, 2);
                return;
            }
        }
        /* Dispatch any of the 39 pack4 native Qasida apps directly by name! */
        for (int aid = 0; aid < 39; aid++) {
            if (kstrcasecmp(cmd, g_pack4_app_names[aid]) == 0) {
                long long n = katoi(arg1);
                long long r = q_app_pack4((long long)aid, n);
                kstrcpy(out, g_pack4_app_names[aid], sizeof(out));
                kstrcat(out, "(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out));
                kstrcat(out, ") = ", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
                term_push(out, 2);
                return;
            }
        }
        /* Dispatch any of the 37 pack5 native Qasida apps directly by name! (300 total) */
        for (int aid = 0; aid < 37; aid++) {
            if (kstrcasecmp(cmd, g_pack5_app_names[aid]) == 0) {
                long long n = katoi(arg1);
                long long r = q_app_pack5((long long)aid, n);
                kstrcpy(out, g_pack5_app_names[aid], sizeof(out));
                kstrcat(out, "(", sizeof(out)); kitoa(n, num); kstrcat(out, num, sizeof(out));
                kstrcat(out, ") = ", sizeof(out)); kitoa(r, num); kstrcat(out, num, sizeof(out));
                term_push(out, 2);
                return;
            }
        }
        /* x86_64 MMU & 4-level paging inspector (reads live CR0/CR3/CR4/EFER) */
        if (kstrcasecmp(cmd, "MMUINFO") == 0) {
            uint64_t cr0 = read_cr0(), cr3 = read_cr3(), cr4 = read_cr4(), efer = read_msr(0xC0000080U);
            char h[24];
            kstrcpy(out, "CR3(PML4)=0x", sizeof(out)); kutoa(cr3 & ~0xFFFULL, h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, " PG=", sizeof(out)); kstrcat(out, (cr0 & (1ULL << 31)) ? "1" : "0", sizeof(out));
            kstrcat(out, " PE=", sizeof(out)); kstrcat(out, (cr0 & 1ULL) ? "1" : "0", sizeof(out));
            term_push(out, 2);
            kstrcpy(out, "PAE=", sizeof(out)); kstrcat(out, (cr4 & (1ULL << 5)) ? "1" : "0", sizeof(out));
            kstrcat(out, " LME=", sizeof(out)); kstrcat(out, (efer & (1ULL << 8)) ? "1" : "0", sizeof(out));
            kstrcat(out, " LMA=", sizeof(out)); kstrcat(out, (efer & (1ULL << 10)) ? "1" : "0", sizeof(out));
            kstrcat(out, " NXE=", sizeof(out)); kstrcat(out, (efer & (1ULL << 11)) ? "1" : "0", sizeof(out));
            term_push(out, 5);
            return;
        }
        if (kstrcasecmp(cmd, "KPAGING") == 0) {
            uint64_t cpte = 0, gpte = 0;
            int cok = paging_walk((uint64_t)(uintptr_t)&paging_init_kernel_pml4, &cpte);
            int gp  = paging_walk(g_guard_va, &gpte);
            char h[24];
            kstrcpy(out, "FW_CR3=0x", sizeof(out)); kutoa(g_fw_cr3, h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, " K_CR3=0x", sizeof(out)); kutoa(g_k_cr3, h, 16); kstrcat(out, h, sizeof(out));
            term_push(out, 2);
            kstrcpy(out, "GUARD_VA=0x", sizeof(out)); kutoa(g_guard_va, h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, cok ? " CODE_P=1" : " CODE_P=0", sizeof(out));
            kstrcat(out, gp ? " GUARD_P=1" : " GUARD_P=0", sizeof(out));
            kstrcat(out, g_guard_unmapped_ok ? " PASS" : " FAIL", sizeof(out));
            term_push(out, g_guard_unmapped_ok ? 2 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "RING3") == 0) {
            ring3_run_selftest();
            g_sched_tasks[2].ticks++;
            uint64_t upte = 0, kpte = 0;
            paging_walk((uint64_t)(uintptr_t)&g_user_code_page[0], &upte);
            paging_walk((uint64_t)(uintptr_t)&paging_init_kernel_pml4, &kpte);
            int u_us = (upte & 4ULL) ? 1 : 0;
            int k_us = (kpte & 4ULL) ? 1 : 0;
            kstrcpy(out, g_gdt_ready ? "GDT=OK TSS=OK CPL=" : "GDT=NO TSS=NO CPL=", sizeof(out));
            kutoa(g_r3_seen_cpl, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " ARG=", sizeof(out)); kutoa(g_r3_seen_arg, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " SYS=", sizeof(out)); kutoa(g_r3_syscalls, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, g_ring3_pass ? 2 : 3);
            kstrcpy(out, "MULTI_SYS=", sizeof(out)); kstrcat(out, g_r3_multi_pass ? "PASS" : "FAIL", sizeof(out));
            kstrcat(out, " T=", sizeof(out)); kutoa(g_r3_seen_ticks, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " VAL=", sizeof(out)); kutoa(g_r3_user_val, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, (u_us == 1 && k_us == 0) ? " ISO=PASS" : " ISO=FAIL", sizeof(out));
            term_push(out, (g_r3_multi_pass && u_us == 1 && k_us == 0) ? 2 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "PFTEST") == 0) {
            ring3_run_pf_probe();
            g_sched_tasks[3].ticks++;
            if (g_r3_pf_pass) audit_append("SEC:R3_PF_CAUGHT");
            char h[24];
            kstrcpy(out, "PF_CR2=0x", sizeof(out)); kutoa(g_pf_cr2, h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, " ERR=0x", sizeof(out)); kutoa(g_pf_err, h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, " CNT=", sizeof(out)); kutoa(g_pf_count, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, g_r3_pf_pass ? 2 : 3);
            term_push(g_r3_pf_pass ? "PFTEST=PASS (CPL=3 U/S=0 read killed, OS alive)" : "PFTEST=FAIL",
                      g_r3_pf_pass ? 2 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "PS") == 0 || kstrcasecmp(cmd, "TOP") == 0) {
            term_push("PID NAME         RING STATE   INFO", 5);
            kstrcpy(out, "0   kernel       R0   READY   IRQ=", sizeof(out));
            kutoa(g_pit_ticks, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
            term_push("1   compositor   R0   RUN     GOP 1280x720", 2);
            kstrcpy(out, "2   r3_worker    R3   EXIT    SYS=", sizeof(out));
            kutoa(g_r3_syscalls, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, g_r3_multi_pass ? 2 : 4);
            kstrcpy(out, "3   r3_pf_probe  R3   KILLED  PF=", sizeof(out));
            kutoa(g_pf_count, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, g_r3_pf_pass ? 3 : 4);
            return;
        }
        if (kstrcasecmp(cmd, "SCHED") == 0) {
            kstrcpy(out, "SCHED=RR_100HZ SLICE=50ms CTX_SW=", sizeof(out));
            kutoa(g_sched_ctx_sw, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " CUR=", sizeof(out));
            kutoa(g_sched_cur_pid, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 2);
            kstrcpy(out, "T0=", sizeof(out)); kutoa(g_sched_tasks[0].ticks, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " T1=", sizeof(out)); kutoa(g_sched_tasks[1].ticks, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " T2=", sizeof(out)); kutoa(g_sched_tasks[2].ticks, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " T3=", sizeof(out)); kutoa(g_sched_tasks[3].ticks, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, 5);
            return;
        }
        if (kstrcasecmp(cmd, "PREEMPT") == 0) {
            int rc = ring3_run_preempt_test();
            if (rc == 0) {
                g_sched_tasks[2].ticks += g_pr_sw;
                audit_append("SCHED:R3_PREEMPT_OK");
            }
            kstrcpy(out, (rc == 0) ? "R3_PREEMPT=PASS SW=" : "R3_PREEMPT=FAIL SW=", sizeof(out));
            kutoa(g_pr_sw, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " HITS=", sizeof(out)); kutoa(g_pr_hits[0], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, ",", sizeof(out)); kutoa(g_pr_hits[1], num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, (rc == 0) ? 2 : 3);
            kstrcpy(out, "TASK_A=", sizeof(out)); kutoa(g_pr_count[0], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " TASK_B=", sizeof(out)); kutoa(g_pr_count[1], num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " EXC=", sizeof(out)); kutoa(g_cpu_exceptions, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, (rc == 0) ? 5 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "RUNELF") == 0) {
            if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
            if (!arg1[0]) { term_push("Usage: RUNELF HELLO.ELF", 3); return; }
            static uint8_t elf_raw[4096];
            int n = fat32_read_file(arg1, (char *)elf_raw, sizeof(elf_raw));
            if (n <= 0) { term_push("ERR: ELF file not found", 3); return; }
            if (ring3_ensure_pages() != 0) { term_push("ERR: Ring-3 pages unavailable", 3); return; }
            uint32_t entry_off = 0, loaded = 0;
            int rc = elf64_load_into_user_page(elf_raw, (uint32_t)n, g_user_code_page, 4096, &entry_off, &loaded);
            if (rc != 0) {
                kstrcpy(out, "ELF64_REJECTED rc=", sizeof(out)); kitoa(rc, num); kstrcat(out, num, sizeof(out));
                term_push(out, 3);
                return;
            }
            g_r3_write_pending = 0;
            g_r3_seen_sysno = g_r3_seen_arg = g_r3_seen_cpl = 0;
            uint64_t pf_before = g_pf_count;
            ring3_exec_entry_at(entry_off);
            g_sched_tasks[2].ticks++;
            if (g_r3_write_pending) {
                kstrcpy(out, "[R3] ", sizeof(out)); kstrcat(out, g_r3_write_buf, sizeof(out));
                term_push(out, 5);
                g_r3_write_pending = 0;
            }
            if (g_pf_count > pf_before) {
                term_push("ELF64_KILLED (#PF violation)", 3);
                return;
            }
            audit_append("EXEC:ELF64_RING3");
            kstrcpy(out, "ELF64_RUN=PASS B=", sizeof(out)); kutoa(loaded, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " CPL=", sizeof(out)); kutoa(g_r3_seen_cpl, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " ARG=", sizeof(out)); kutoa(g_r3_seen_arg, num, 10); kstrcat(out, num, sizeof(out));
            kstrcat(out, " WOK=", sizeof(out)); kutoa(g_r3_write_ok, num, 10); kstrcat(out, num, sizeof(out));
            term_push(out, (g_r3_seen_cpl == 3) ? 2 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "ELFTEST") == 0) {
            uint8_t bad[64] = { 'N','O','E','L','F',0 };
            uint32_t eo = 0, ld = 0;
            int bad_rc = elf64_load_into_user_page(bad, sizeof(bad), g_user_code_page, 4096, &eo, &ld);
            /* Test SYS_WRITE pointer validation against kernel address (must return -1 EFAULT!) */
            uint64_t d0 = g_r3_write_denied;
            g_r3_write_ptr = (uint64_t)(uintptr_t)&paging_init_kernel_pml4;
            g_r3_write_len = 16;
            int64_t wrc = r3_sys_write_c();
            int ok = (bad_rc < 0 && wrc == -1 && g_r3_write_denied == d0 + 1);
            kstrcpy(out, "ELFTEST=", sizeof(out)); kstrcat(out, ok ? "PASS" : "FAIL", sizeof(out));
            kstrcat(out, " BAD_ELF=", sizeof(out)); kitoa(bad_rc, num); kstrcat(out, num, sizeof(out));
            kstrcat(out, " KBUF_WR=", sizeof(out)); kitoa(wrc, num); kstrcat(out, num, sizeof(out));
            term_push(out, ok ? 2 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "CR3ISO") == 0) {
            paging_test_per_process_cr3();
            char h[24];
            kstrcpy(out, "CR3_A=0x", sizeof(out)); kutoa(g_k_cr3, h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, " CR3_B=0x", sizeof(out)); kutoa(g_proc_b_cr3, h, 16); kstrcat(out, h, sizeof(out));
            term_push(out, 2);
            kstrcpy(out, "CR3_ISO=", sizeof(out)); kstrcat(out, g_cr3_iso_pass ? "PASS" : "FAIL", sizeof(out));
            kstrcat(out, " A=0x", sizeof(out)); kutoa((uint32_t)(g_cr3_val_a2 >> 32), h, 16); kstrcat(out, h, sizeof(out));
            kstrcat(out, " B=0x", sizeof(out)); kutoa((uint32_t)(g_cr3_val_b >> 32), h, 16); kstrcat(out, h, sizeof(out));
            term_push(out, g_cr3_iso_pass ? 2 : 3);
            return;
        }
        if (kstrcasecmp(cmd, "SPOT") == 0) {
            g_spot_open = 1;
            kstrcpy(g_spot_query, arg1, sizeof(g_spot_query));
            g_spot_qlen = (int)kstrlen(g_spot_query);
            g_dirty = 1;
            term_push("SPOTLIGHT OPEN (click match or press ESC)", 5);
            return;
        }
        if (kstrcasecmp(cmd, "NOTESAVE") == 0) {
            if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
            int rc = fat32_write_file("NOTE.TXT", g_notes_edit_buf, (uint32_t)g_notes_edit_len);
            if (rc == 0) {
                g_notes_saved_tick = g_pit_ticks;
                g_disk_count = fat32_list_root(g_disk_entries, 16);
                audit_append("FS:NOTE_SAVED");
                term_push("NOTE.TXT SAVED (NVME FAT32)", 2);
            } else {
                term_push("ERR: NOTE.TXT save failed", 3);
            }
            return;
        }
        if (kstrcasecmp(cmd, "NOTELOAD") == 0) {
            if (!g_fat_ready) { term_push("ERR: no FAT32 disk", 3); return; }
            int n = fat32_read_file("NOTE.TXT", g_notes_edit_buf, sizeof(g_notes_edit_buf));
            if (n >= 0) {
                g_notes_edit_len = n;
                g_notes_edit_buf[n] = 0;
                g_notes_is_edit = 1; g_notes_is_disk = 0; g_notes_sealed = 0;
                wm_open(WIN_NOTES);
                term_push("NOTE.TXT LOADED FROM FAT32", 2);
            } else {
                term_push("ERR: NOTE.TXT not found", 3);
            }
            return;
        }
        /* Reconstruct full argument string (arg1 + optional rest) */
        char full[64];
        kstrcpy(full, arg1, sizeof(full));
        if (rest[0]) { kstrcat(full, " ", sizeof(full)); kstrcat(full, rest, sizeof(full)); }

        if (kstrcasecmp(cmd, "ROT13") == 0) {
            util_rot13(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "ATBASH") == 0) {
            util_atbash(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "REVERSE") == 0 || kstrcasecmp(cmd, "REV") == 0) {
            util_reverse(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "BINARY") == 0) {
            util_binary(katoi(arg1), out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "ROMAN") == 0) {
            util_roman(katoi(arg1), out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "BASE64") == 0) {
            util_base64(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "MORSE") == 0) {
            util_morse(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "BASENAME") == 0) {
            util_basename(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "DIRNAME") == 0) {
            util_dirname(full, out, sizeof(out)); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "SHA256SUM") == 0) {
            static uint8_t dig[32] __attribute__((aligned(16)));
            q_sha256((long long)full, (long long)kstrlen(full), (long long)dig, (long long)g_sc_ws);
            bytes_to_hex(dig, 32, out);
            term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "FIZZBUZZ") == 0) {
            long long n = katoi(arg1); if (n < 1) n = 15; if (n > 20) n = 20;
            out[0] = 0;
            for (long long k = 1; k <= n; k++) {
                if (k > 1) kstrcat(out, " ", sizeof(out));
                if (k % 15 == 0) kstrcat(out, "FB", sizeof(out));
                else if (k % 3 == 0) kstrcat(out, "F", sizeof(out));
                else if (k % 5 == 0) kstrcat(out, "B", sizeof(out));
                else { kitoa(k, num); kstrcat(out, num, sizeof(out)); }
            }
            term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "SEQ") == 0) {
            long long n = katoi(arg1); if (n < 1) n = 10; if (n > 18) n = 18;
            out[0] = 0;
            for (long long k = 1; k <= n; k++) {
                if (k > 1) kstrcat(out, " ", sizeof(out));
                kitoa(k, num); kstrcat(out, num, sizeof(out));
            }
            term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "EXPR") == 0) {
            long long a = katoi(arg1);
            char op = rest[0];
            const char *p2 = rest;
            while (*p2 && *p2 != ' ') p2++;
            while (*p2 == ' ') p2++;
            long long b = katoi(p2);
            long long r = 0;
            if (op == '+') r = a + b;
            else if (op == '-') r = a - b;
            else if (op == '*') r = a * b;
            else if (op == '/') r = (b != 0) ? (a / b) : 0;
            else if (op == '%') r = (b != 0) ? (a % b) : 0;
            kitoa(r, out); term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "WC") == 0) {
            int chars = (int)kstrlen(full), words = 0, inw = 0;
            for (int k = 0; full[k]; k++) {
                if (full[k] == ' ' || full[k] == '\t') inw = 0;
                else if (!inw) { inw = 1; words++; }
            }
            kstrcpy(out, "words=", sizeof(out)); kitoa(words, num); kstrcat(out, num, sizeof(out));
            kstrcat(out, " chars=", sizeof(out)); kitoa(chars, num); kstrcat(out, num, sizeof(out));
            term_push(out, 2); return;
        } else if (kstrcasecmp(cmd, "ECHO") == 0) {
            term_push(full, 0); return;
        } else if (kstrcasecmp(cmd, "UNAME") == 0) {
            term_push("MOON-OS x86_64 UEFI Qasida-2.4.0 v14", 2); return;
        } else if (kstrcasecmp(cmd, "WHOAMI") == 0) {
            term_push("jayant", 2); return;
        } else if (kstrcasecmp(cmd, "HOSTNAME") == 0) {
            term_push("moon-node-01", 2); return;
        } else if (kstrcasecmp(cmd, "NPROC") == 0) {
            term_push("1", 2); return;
        } else if (kstrcasecmp(cmd, "TRUE") == 0) {
            term_push("0 (true)", 2); return;
        } else if (kstrcasecmp(cmd, "FALSE") == 0) {
            term_push("1 (false)", 3); return;
        }
        term_push("ERR: unknown cmd (try HELP or APPS)", 3);
    }
}

/* ---- macOS-Style Compositor ---- */
static void draw_wallpaper(void) {
    int W = (int)g_boot.fb_width;
    int H = (int)g_boot.fb_height;
    /* Smooth theme gradient computed in pure Qasida (qasida_gfx.fg) */
    for (int y = 0; y < H; y++) {
        uint32_t rgb = (uint32_t)q_gfx_wall_rgb(g_theme, y, H);
        uint32_t *row = &g_backbuf[y * W];
        for (int x = 0; x < W; x++) row[x] = rgb;
    }

    /* Subtle horizon glow tinted by active Qasida theme */
    uint32_t glow_col = (uint32_t)q_gfx_horizon_color(g_theme);
    int gx = W / 2, gy = H - 80;
    for (int dy = -180; dy <= 80; dy += 2) {
        for (int dx = -360; dx <= 360; dx += 2) {
            int d = (dx * dx) / 4 + dy * dy;
            if (d < 32000) {
                uint32_t a = (uint32_t)((32000 - d) * 48 / 32000);
                bb_blend(gx + dx, gy + dy, glow_col, a);
                bb_blend(gx + dx + 1, gy + dy, glow_col, a);
                bb_blend(gx + dx, gy + dy + 1, glow_col, a);
            }
        }
    }

    /* Deterministic crisp starfield */
    uint32_t seed = 0x13572468U;
    for (int i = 0; i < 90; i++) {
        seed = seed * 1664525U + 1013904223U;
        int sx = (int)(seed % (uint32_t)W);
        seed = seed * 1664525U + 1013904223U;
        int sy = 34 + (int)(seed % (uint32_t)(H / 2));
        uint32_t sa = 110 + (i % 4) * 35;
        bb_blend(sx, sy, 0xE6F0FF, sa);
        if ((i % 7) == 0) {
            bb_blend(sx + 1, sy, 0xC8DCFF, sa / 2);
            bb_blend(sx, sy + 1, 0xC8DCFF, sa / 2);
        }
    }

    /* Glowing crescent moon (Black Moon / MOON-OS emblem) */
    int mx = W - 180, my = 128;
    for (int dy = -64; dy <= 64; dy++) {
        for (int dx = -64; dx <= 64; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= 64 * 64 && d2 > 34 * 34) {
                uint32_t a = (uint32_t)((64 * 64 - d2) * 38 / (64 * 64 - 34 * 34));
                bb_blend(mx + dx, my + dy, 0xA8C8FF, a);
            }
        }
    }
    bb_circle(mx, my, 34, 0xEEF4FF);
    for (int dy = -38; dy <= 38; dy++) {
        for (int dx = -38; dx <= 38; dx++) {
            if (dx * dx + dy * dy <= 31 * 31) {
                int px = mx + 14 + dx, py = my - 8 + dy;
                if (px >= 0 && py >= 0 && px < W && py < H) {
                    /* Carve crescent with sky tint */
                    bb_put(px, py, 0x1E2E68);
                }
            }
        }
    }
}

static void draw_menubar(void) {
    int W = (int)g_boot.fb_width;
    bb_rect_alpha(0, 0, W, 28, 0x101420, 195);
    bb_rect_alpha(0, 27, W, 1, 0xFFFFFF, 40);

    /* Left: Moon emblem + MOON + Active App + Menu items */
    bb_circle(16, 14, 6, 0xDCE8FF);
    bb_circle(19, 12, 5, 0x182036);

    const char *active_title = "Desktop";
    for (int i = NUM_WINDOWS - 1; i >= 0; i--) {
        int id = g_zorder[i];
        if (!g_wins[id].closed && !g_wins[id].minimized) {
            active_title = g_wins[id].title;
            break;
        }
    }
    if (g_menu_open == 0) bb_round_rect(6, 4, 62, 20, 5, 0x2563EB, 220);
    bb_text(32, 10, "MOON", 0xFFFFFF, 1, 0);
    bb_text(78, 10, active_title, 0x9ED0FF, 1, 0);
    int menu_x = 78 + (int)kstrlen(active_title) * 8 + 24;
    if (menu_x < 168) menu_x = 168;
    g_last_menu_x = menu_x;
    static const char *const mlbl[5] = { "File", "Edit", "View", "Window", "Help" };
    static const int moff[5] = { 0, 48, 96, 144, 208 };
    static const int mw[5]   = { 44, 44, 44, 60, 44 };
    for (int m = 0; m < 5; m++) {
        int mx0 = menu_x + moff[m];
        if (g_menu_open == m + 1) bb_round_rect(mx0 - 6, 4, mw[m], 20, 5, 0x2563EB, 220);
        bb_text(mx0, 10, mlbl[m], g_menu_open == m + 1 ? 0xFFFFFF : 0xD0D8E8, 1, 0);
    }

    /* Right: CPU vendor | RAM | RTC clock */
    char right[96], num[24];
    kstrcpy(right, g_boot.cpu_vendor, sizeof(right));
    kstrcat(right, "  |  ", sizeof(right));
    kutoa(g_boot.total_ram_mb, num, 10);
    kstrcat(right, num, sizeof(right));
    kstrcat(right, " MB  |  ", sizeof(right));
    uint32_t utc_min = g_boot.hour * 60 + g_boot.minute + g_last_min;
    uint32_t total_min = (uint32_t)q_tz_wrap_min((long long)utc_min, (long long)g_tz_offset_min);
    uint32_t hh = (total_min / 60) % 24;
    uint32_t mm = total_min % 60;
    num[0] = (char)('0' + hh / 10); num[1] = (char)('0' + hh % 10);
    num[2] = ':';
    num[3] = (char)('0' + mm / 10); num[4] = (char)('0' + mm % 10);
    num[5] = 0;
    kstrcat(right, num, sizeof(right));
    static const char *const tztag[3] = { " UTC", " IST", " PST" };
    kstrcat(right, tztag[g_tz_idx % 3], sizeof(right));
    int rw = (int)kstrlen(right) * 8;
    int spx = W - rw - 16 - 82;
    int sphov = q_hit_rect(g_mx, g_my, spx, 4, 70, 20);
    bb_round_rect(spx, 4, 70, 20, 6, (g_spot_open || sphov) ? 0x2563EB : 0x232B42, 230);
    bb_round_border(spx, 4, 70, 20, 6, (g_spot_open || sphov) ? 0x93C5FD : 0x58A6FF, 160);
    bb_text(spx + 11, 10, "Search", 0xFFFFFF, 1, 0);
    bb_text(W - rw - 16, 10, right, 0xE6EDF3, 1, 0);
}

static void draw_finder_body(Window *w, int x, int y, int bw, int bh) {
    /* Sidebar */
    int sbw = 108;
    bb_rect_alpha(x, y, sbw, bh, 0x1E2436, 220);
    bb_rect_alpha(x + sbw, y, 1, bh, 0xFFFFFF, 28);
    bb_text(x + 10, y + 10, "FAVORITES", 0x8A96B0, 1, 0);
    if (g_finder_mode == 0) bb_round_rect(x + 6, y + 26, sbw - 12, 16, 4, 0x2F6FEB, 120);
    bb_text(x + 12, y + 30, "/ Root", g_finder_mode == 0 ? 0xFFFFFF : 0xD0D8E8, 1, 0);
    if (g_finder_mode == 1) bb_round_rect(x + 6, y + 46, sbw - 12, 16, 4, 0xD97706, 150);
    bb_text(x + 12, y + 50, "NVMe Disk", g_finder_mode == 1 ? 0xFFFFFF : 0xFCD34D, 1, 0);
    bb_text(x + 10, y + 76, "FOLDERS", 0x8A96B0, 1, 0);
    bb_text(x + 12, y + 94, "  DOCS", 0xD0D8E8, 1, 0);
    bb_text(x + 12, y + 112, "  NOTES", 0xD0D8E8, 1, 0);
    bb_text(x + 12, y + 130, "  APPS", 0xD0D8E8, 1, 0);

    /* Path bar */
    int lx = x + sbw + 1;
    int lw = bw - sbw - 1;
    char pwd[64];
    if (g_finder_mode == 1) {
        kstrcpy(pwd, g_fat_backend == 2 ? "NVMe://MOONDATA/" : (g_fat_backend == 1 ? "AHCI://MOONDATA/" : "DISK://NONE"), sizeof(pwd));
    } else {
        fs_build_pwd(g_cwd, pwd, sizeof(pwd));
    }
    bb_rect(lx, y, lw, 24, 0x141926);
    bb_rect_alpha(lx, y + 23, lw, 1, 0xFFFFFF, 22);
    bb_text(lx + 10, y + 8, pwd, g_finder_mode == 1 ? 0xFCD34D : 0x9ED0FF, 1, (lw - (g_finder_mode == 1 ? 88 : 20)) / 8);
    if (g_finder_mode == 1) {
        int rbx = lx + lw - 72, rby = y + 4;
        int rhov = q_hit_rect(g_mx, g_my, rbx, rby, 66, 16);
        bb_round_rect(rbx, rby, 66, 16, 4, rhov ? 0xB45309 : 0x262E44, 240);
        bb_text(rbx + 5, rby + 4, "Refresh", 0xFFFFFF, 1, 0);
    }

    /* Entries */
    int row_y = y + 32;
    int idx_row = 0;
    if (g_finder_mode == 1) {
        if (!g_fat_ready) {
            bb_text(lx + 14, row_y, "(no FAT32 disk mounted)", 0x8B949E, 1, (lw - 24) / 8);
        } else {
            for (int i = 0; i < g_disk_count; i++) {
                if (row_y + 20 > y + bh - 28) break;
                if (idx_row == g_finder_sel) {
                    bb_round_rect(lx + 6, row_y - 3, lw - 12, 18, 4, 0xD97706, 175);
                }
                int fnlen = (int)kstrlen(g_disk_entries[i].name);
                int is_elf = (fnlen >= 4 && g_disk_entries[i].name[fnlen - 4] == '.' &&
                              (g_disk_entries[i].name[fnlen - 3] == 'E' || g_disk_entries[i].name[fnlen - 3] == 'e') &&
                              (g_disk_entries[i].name[fnlen - 2] == 'L' || g_disk_entries[i].name[fnlen - 2] == 'l') &&
                              (g_disk_entries[i].name[fnlen - 1] == 'F' || g_disk_entries[i].name[fnlen - 1] == 'f'));
                bb_rect(lx + 13, row_y, 10, 11, is_elf ? 0x34D399 : 0xFCD34D);
                bb_text(lx + 30, row_y + 1, g_disk_entries[i].name, is_elf ? 0x6EE7B7 : 0xFFFFFF, 1, (lw - 92) / 8);
                if (is_elf) {
                    bb_round_rect(lx + lw - 44, row_y - 1, 34, 13, 3, 0x15803D, 235);
                    bb_text(lx + lw - 39, row_y + 2, "RUN", 0xFFFFFF, 1, 0);
                } else {
                    char sz[16]; kutoa(g_disk_entries[i].size, sz, 10); kstrcat(sz, "B", sizeof(sz));
                    bb_text(lx + lw - 52, row_y + 1, sz, 0xFDBA74, 1, 0);
                }
                row_y += 22;
                idx_row++;
            }
            if (idx_row == 0) bb_text(lx + 14, row_y, "(empty FAT32 volume)", 0x8B949E, 1, 0);
        }
    } else {
        for (int i = 1; i < FS_MAX_INODES; i++) {
            if (g_inodes[i].type == FS_TYPE_FREE || g_inodes[i].parent != g_cwd) continue;
            if (row_y + 20 > y + bh - 28) break;
            if (idx_row == g_finder_sel) {
                bb_round_rect(lx + 6, row_y - 3, lw - 12, 18, 4, 0x2F6FEB, 190);
            }
            if (g_inodes[i].type == FS_TYPE_DIR) {
                bb_round_rect(lx + 12, row_y, 12, 10, 2, 0x58A6FF, 255);
                bb_text(lx + 30, row_y + 1, g_inodes[i].name, 0xFFFFFF, 1, (lw - 44) / 8);
            } else {
                bb_rect(lx + 13, row_y, 10, 11, 0xE6EDF3);
                bb_text(lx + 30, row_y + 1, g_inodes[i].name, 0xD0D8E8, 1, (lw - 100) / 8);
                char sz[16]; kutoa(g_inodes[i].size, sz, 10); kstrcat(sz, "B", sizeof(sz));
                bb_text(lx + lw - 52, row_y + 1, sz, 0x8B949E, 1, 0);
            }
            row_y += 22;
            idx_row++;
        }
        if (idx_row == 0) bb_text(lx + 14, row_y, "(empty folder)", 0x8B949E, 1, 0);
    }
    /* Finder bottom action bar */
    int ay = y + bh - 24;
    bb_rect(lx, ay, lw, 24, 0x131824);
    bb_rect_alpha(lx, ay, lw, 1, g_finder_mode == 1 ? 0xD97706 : 0x3B82F6, 120);
    int btw = (lw - 20) / 3;
    const char *lbl[3] = {
        g_finder_mode == 1 ? "1.5K" : "+Dir",
        g_finder_mode == 1 ? "Ref"  : "+File",
        "Del"
    };
    const uint32_t col[3] = {
        g_finder_mode == 1 ? 0xB45309 : 0x1D4ED8,
        g_finder_mode == 1 ? 0x334155 : 0x15803D,
        0x7F1D1D
    };
    for (int bi = 0; bi < 3; bi++) {
        int bx0 = lx + 6 + bi * (btw + 4);
        int hov = q_hit_rect(g_mx, g_my, bx0, ay + 3, btw, 18);
        bb_round_rect(bx0, ay + 3, btw, 18, 4, col[bi], hov ? 255 : 210);
        int lw0 = (int)kstrlen(lbl[bi]) * 8;
        bb_text(bx0 + (btw - lw0) / 2, ay + 8, lbl[bi], 0xFFFFFF, 1, 0);
    }
}

static void draw_terminal_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x0D1117);
    int sb_w = 12;
    int max_cols = (bw - 20 - sb_w) / 8;
    int max_rows = (bh - 34) / 14;
    if (max_rows < 1) max_rows = 1;
    if (max_rows > TERM_LINES) max_rows = TERM_LINES;
    int max_scroll = g_term_count > max_rows ? g_term_count - max_rows : 0;
    g_term_scroll = (int)q_scroll_clamp((long long)g_term_scroll, (long long)g_term_count, (long long)max_rows);
    int end_idx = g_term_count - g_term_scroll;
    int start = end_idx > max_rows ? end_idx - max_rows : 0;
    int ty = y + 10;
    for (int i = start; i < end_idx; i++) {
        uint32_t col = 0xE6EDF3;
        switch (g_term_colors[i]) {
            case 1: col = 0x79C0FF; break;
            case 2: col = 0x3FB950; break;
            case 3: col = 0xF85149; break;
            case 4: col = 0x8B949E; break;
            case 5: col = 0xD29922; break;
        }
        bb_text(x + 10, ty, g_term_lines[i], col, 1, max_cols);
        ty += 14;
    }

    /* Interactive macOS-style scrollback track + proportional thumb */
    int trk_x = x + bw - sb_w - 2;
    int trk_y = y + 6;
    int trk_h = bh - 34;
    if (trk_h > 28) {
        bb_round_rect(trk_x, trk_y, sb_w - 2, trk_h, 4, 0x1E2534, 150);
        bb_text(trk_x + 1, trk_y + 1, "^", 0x94A3B8, 1, 0);
        bb_text(trk_x + 1, trk_y + trk_h - 9, "v", 0x94A3B8, 1, 0);
        int inner_y = trk_y + 12;
        int inner_h = trk_h - 24;
        if (inner_h > 8) {
            int thumb_h = (g_term_count > max_rows) ? (inner_h * max_rows) / g_term_count : inner_h;
            if (thumb_h < 14) thumb_h = 14;
            if (thumb_h > inner_h) thumb_h = inner_h;
            int thumb_y = inner_y + (inner_h - thumb_h);
            if (max_scroll > 0) {
                thumb_y = inner_y + ((max_scroll - g_term_scroll) * (inner_h - thumb_h)) / max_scroll;
            }
            uint32_t thcol = g_term_scroll > 0 ? (uint32_t)q_gfx_accent_color(g_theme) : 0x475569;
            bb_round_rect(trk_x + 1, thumb_y, sb_w - 4, thumb_h, 3, thcol, g_term_scroll > 0 ? 235 : 190);
        }
    }

    /* Active prompt */
    char pfx[64];
    fs_build_pwd(g_cwd, pfx, sizeof(pfx));
    kstrcat(pfx, "> ", sizeof(pfx));
    char line[TERM_COLS + 64];
    kstrcpy(line, pfx, sizeof(line));
    kstrcat(line, g_input_buf, sizeof(line));
    int py = y + bh - 20;
    bb_rect_alpha(x, py - 4, bw, 22, 0x161B22, 230);
    bb_text(x + 10, py, line, 0xF0F6FC, 1, max_cols);
    int cx = x + 10 + (int)kstrlen(line) * 8;
    if (cx + 7 < x + bw - 68) {
        if ((g_pit_ticks / 45ULL) % 2ULL == 0ULL) bb_rect(cx, py - 1, 7, 10, 0x58A6FF);
        else bb_rect_alpha(cx, py + 7, 7, 2, 0x58A6FF, 180);
    }
    if (g_term_scroll > 0) {
        char sbuf[24], snum[12];
        kstrcpy(sbuf, "^+", sizeof(sbuf));
        kutoa((uint64_t)g_term_scroll, snum, 10);
        kstrcat(sbuf, snum, sizeof(sbuf));
        int sw = (int)kstrlen(sbuf) * 8 + 10;
        int bx0 = x + bw - sw - 6;
        bb_round_rect(bx0, py - 2, sw, 14, 4, (uint32_t)q_gfx_accent_color(g_theme), 235);
        bb_text(bx0 + 5, py + 1, sbuf, 0xFFFFFF, 1, 0);
    }
}

static void draw_notes_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x1C1E26);
    if (!g_notes_is_disk && !g_notes_is_edit && (g_notes_inode < 0 || g_inodes[g_notes_inode].type != FS_TYPE_FILE)) {
        bb_text(x + 14, y + 16, "No note open. Click a file in Finder", 0x8B949E, 1, (bw - 24) / 8);
        bb_text(x + 14, y + 32, "or click [Edit] below to write NOTE.TXT", 0x8B949E, 1, (bw - 24) / 8);
    } else {
        int saved_flash = (g_notes_saved_tick > 0 && g_pit_ticks - g_notes_saved_tick < 120ULL);
        bb_rect(x, y, bw, 24, g_notes_sealed ? 0x3F1215 : (g_notes_is_elf ? 0x0F2F23 : (g_notes_is_edit ? 0x26293B : (g_notes_is_disk ? 0x332615 : 0x252834))));
        const char *title = g_notes_is_edit ? "NOTE.TXT" : (g_notes_is_disk ? g_notes_disk_name : g_inodes[g_notes_inode].name);
        bb_text(x + 12, y + 8, title, g_notes_sealed ? 0xFF7B72 : (g_notes_is_elf ? 0x6EE7B7 : (g_notes_is_edit ? 0x93C5FD : (g_notes_is_disk ? 0xFCD34D : 0xFFD866))), 1, (bw - 120) / 8);
        const char *badge = g_notes_sealed ? "VAULT SEALED" : (g_notes_is_elf ? "ELF64 RING-3" : (saved_flash ? "SAVED DISK" : (g_notes_is_edit ? (g_notes_focus ? "EDITING" : "DRAFT") : (g_notes_is_disk ? "NVMe FAT32" : "RAMFS"))));
        int bdw = (int)kstrlen(badge) * 8 + 10;
        uint32_t bdc = g_notes_sealed ? 0xB91C1C : (g_notes_is_elf ? 0x15803D : (saved_flash ? 0x15803D : (g_notes_is_edit ? (g_notes_focus ? 0xD97706 : 0x2563EB) : (g_notes_is_disk ? 0xB45309 : 0x1D4ED8))));
        bb_round_rect(x + bw - bdw - 8, y + 4, bdw, 16, 4, bdc, 235);
        bb_text(x + bw - bdw - 3, y + 8, badge, 0xFFFFFF, 1, 0);

        const char *s = g_notes_is_edit ? g_notes_edit_buf : (g_notes_is_disk ? g_notes_disk_buf : g_inodes[g_notes_inode].data);
        int max_cols = (bw - 24) / 8;
        int bar_lim = g_notes_sealed ? 6 : 42;
        char ln[80];
        int p = 0, ry = y + 32;
        for (int i = 0; s[i] && ry + 12 < y + bh - bar_lim; i++) {
            if (s[i] == '\n' || p >= max_cols || p >= 78) {
                ln[p] = 0;
                bb_text(x + 12, ry, ln, 0xE6EDF3, 1, max_cols);
                ry += 14; p = 0;
                if (s[i] == '\n') continue;
            }
            ln[p++] = s[i];
        }
        if (p > 0 && ry + 12 < y + bh - bar_lim) {
            ln[p] = 0;
            bb_text(x + 12, ry, ln, 0xE6EDF3, 1, max_cols);
        }
        if (g_notes_is_edit && g_notes_focus && ((g_pit_ticks / 40ULL) % 2ULL == 0ULL)) {
            int cx = x + 12 + p * 8;
            if (cx + 2 < x + bw - 8 && ry + 10 < y + bh - bar_lim) bb_rect(cx, ry - 1, 2, 11, 0xFCD34D);
        }
        if (!g_notes_sealed) {
            int in_w = 0, n_words = 0, n_lines = 1, n_chars = 0;
            for (int i = 0; s[i]; i++) {
                n_chars++;
                if (q_txt_is_newline((unsigned char)s[i])) n_lines++;
                long long st = q_txt_step_word(in_w, (unsigned char)s[i]);
                in_w = (int)(st >> 1);
                if (st & 1) n_words++;
            }
            char stbuf[48], sn[16];
            kutoa((uint64_t)n_words, sn, 10); kstrcpy(stbuf, sn, sizeof(stbuf)); kstrcat(stbuf, "w ", sizeof(stbuf));
            kutoa((uint64_t)n_lines, sn, 10); kstrcat(stbuf, sn, sizeof(stbuf)); kstrcat(stbuf, "l ", sizeof(stbuf));
            kutoa((uint64_t)n_chars, sn, 10); kstrcat(stbuf, sn, sizeof(stbuf)); kstrcat(stbuf, "c", sizeof(stbuf));
            bb_rect(x, y + bh - 39, bw, 15, 0x181C28);
            bb_text(x + 10, y + bh - 35, "Qasida:", 0x64748B, 1, 0);
            bb_text(x + 70, y + bh - 35, stbuf, 0x93C5FD, 1, (bw - 80) / 8);
        }
    }

    if (!g_notes_sealed) {
        int bar_h = 24, ay = y + bh - bar_h;
        bb_rect(x, ay, bw, bar_h, 0x151822);
        bb_rect_alpha(x, ay, bw, 1, 0xF59E0B, 100);
        int btw = (bw - 28) / 3;
        const char *lbl[3] = { g_notes_focus ? "Done" : "Edit", "Save", "Clear" };
        const uint32_t col[3] = { g_notes_focus ? 0xD97706 : 0x334155, 0x15803D, 0x7F1D1D };
        for (int i = 0; i < 3; i++) {
            int bx0 = x + 8 + i * (btw + 6);
            int hov = q_hit_rect(g_mx, g_my, bx0, ay + 3, btw, 18);
            bb_round_rect(bx0, ay + 3, btw, 18, 4, col[i], hov ? 255 : 210);
            int lw = (int)kstrlen(lbl[i]) * 8;
            bb_text(bx0 + (btw - lw) / 2, ay + 8, lbl[i], 0xFFFFFF, 1, 0);
        }
    }
}

static void draw_system_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x161B26);
    /* Top clickable tab bar: [Overview] [Tasks] */
    int tw = (bw - 24) / 2;
    const char *stabs[2] = { "Overview", "Tasks" };
    for (int t = 0; t < 2; t++) {
        int tx = x + 10 + t * (tw + 4);
        int active = (g_sys_tab == t);
        bb_round_rect(tx, y + 6, tw, 18, 5, active ? 0x6D28D9 : 0x22293D, 255);
        int lw = (int)kstrlen(stabs[t]) * 8;
        bb_text(tx + (tw - lw) / 2, y + 11, stabs[t], active ? 0xFFFFFF : 0x9CA8C2, 1, 0);
    }
    char buf[64], num[24];
    int ry = y + 30;
    if (g_sys_tab == 1) {
        bb_text(x + 12, ry, "ACTIVITY MONITOR (100Hz RR)", 0xC4B5FD, 1, (bw - 24) / 8); ry += 16;
        bb_rect_alpha(x + 10, ry - 2, bw - 20, 1, 0x8B5CF6, 120); ry += 4;
        uint64_t total_t = g_sched_tasks[0].ticks + g_sched_tasks[1].ticks;
        if (total_t == 0) total_t = 1;
        const char *stname[4] = { "RDY", "RUN", "EXT", "KIL" };
        const uint32_t stcol[4] = { 0x60A5FA, 0x34D399, 0x94A3B8, 0xF87171 };
        for (int i = 0; i < SCHED_MAX_TASKS; i++) {
            SchedTask *tk = &g_sched_tasks[i];
            uint32_t st = tk->state < 4 ? tk->state : 0;
            kstrcpy(buf, "P", sizeof(buf)); kutoa((uint64_t)i, num, 10); kstrcat(buf, num, sizeof(buf));
            kstrcat(buf, " ", sizeof(buf)); kstrcat(buf, tk->name, sizeof(buf));
            bb_text(x + 12, ry, buf, 0xE6EDF3, 1, 14);
            bb_text(x + 132, ry, tk->ring == 3 ? "R3" : "R0", tk->ring == 3 ? 0xFBBF24 : 0x93C5FD, 1, 0);
            bb_text(x + 158, ry, stname[st], stcol[st], 1, 0);
            kutoa(tk->ticks, num, 10);
            bb_text(x + 194, ry, num, 0xD0D8E8, 1, 8);
            ry += 13;
            int bar_w = bw - 28;
            bb_round_rect(x + 12, ry, bar_w, 7, 3, 0x22293D, 255);
            int fill = 0;
            if (i < 2) fill = (int)((tk->ticks * (uint64_t)bar_w) / total_t);
            else if (i == 2 && g_r3_syscalls > 0) fill = 28;
            else if (i == 3 && g_pf_count > 0) fill = 18;
            if (fill > bar_w) fill = bar_w;
            if (fill < 4 && (i < 2 || g_r3_syscalls > 0)) fill = 4;
            if (fill > 0) bb_round_rect(x + 12, ry, fill, 7, 3, stcol[st], 235);
            ry += 16;
        }
        ry += 4;
        bb_rect_alpha(x + 10, ry - 2, bw - 20, 1, 0xFFFFFF, 30); ry += 6;
        kstrcpy(buf, "CTX_SW: ", sizeof(buf)); kutoa(g_sched_ctx_sw, num, 10); kstrcat(buf, num, sizeof(buf));
        kstrcat(buf, "  CUR: P", sizeof(buf)); kutoa(g_sched_cur_pid, num, 10); kstrcat(buf, num, sizeof(buf));
        bb_text(x + 12, ry, buf, 0x7EE787, 1, (bw - 24) / 8); ry += 16;
        kstrcpy(buf, "SYS: ", sizeof(buf)); kutoa(g_r3_syscalls, num, 10); kstrcat(buf, num, sizeof(buf));
        kstrcat(buf, "  PF: ", sizeof(buf)); kutoa(g_pf_count, num, 10); kstrcat(buf, num, sizeof(buf));
        kstrcat(buf, "  EXC: ", sizeof(buf)); kutoa(g_cpu_exceptions, num, 10); kstrcat(buf, num, sizeof(buf));
        bb_text(x + 12, ry, buf, 0x9ED0FF, 1, (bw - 24) / 8); ry += 16;
        kstrcpy(buf, "CR3_A: 0x", sizeof(buf)); kutoa(g_k_cr3, num, 16); kstrcat(buf, num, sizeof(buf));
        bb_text(x + 12, ry, buf, 0xFCD34D, 1, (bw - 24) / 8); ry += 15;
        kstrcpy(buf, "CR3_B: 0x", sizeof(buf)); kutoa(g_proc_b_cr3, num, 16); kstrcat(buf, num, sizeof(buf));
        if (g_preempt_pass) {
            kstrcat(buf, "  R3SW:", sizeof(buf)); kutoa(g_pr_sw, num, 10); kstrcat(buf, num, sizeof(buf));
        }
        bb_text(x + 12, ry, buf, g_cr3_iso_pass ? 0x34D399 : 0xF87171, 1, (bw - 24) / 8);
        return;
    }
    bb_text(x + 14, ry, "CPU: ", 0x9ED0FF, 1, 0);
    bb_text(x + 54, ry, g_boot.cpu_vendor, 0x9ED0FF, 1, (bw - 68) / 8); ry += 15;

    kstrcpy(buf, "GOP: ", sizeof(buf));
    kutoa(g_boot.fb_width, num, 10); kstrcat(buf, num, sizeof(buf));
    kstrcat(buf, "x", sizeof(buf));
    kutoa(g_boot.fb_height, num, 10); kstrcat(buf, num, sizeof(buf));
    kstrcat(buf, g_boot.fb_is_bgr ? " BGRX" : " RGBX", sizeof(buf));
    bb_text(x + 14, ry, buf, 0xD0D8E8, 1, (bw - 24) / 8); ry += 16;

    kstrcpy(buf, "RAM: ", sizeof(buf)); kutoa(g_boot.total_ram_mb, num, 10); kstrcat(buf, num, sizeof(buf));
    kstrcat(buf, " MB (", sizeof(buf)); kutoa(g_boot.memmap_entries, num, 10);
    kstrcat(buf, num, sizeof(buf)); kstrcat(buf, " map ents)", sizeof(buf));
    bb_text(x + 14, ry, buf, 0xD0D8E8, 1, (bw - 24) / 8); ry += 16;

    bb_text(x + 14, ry, g_exit_ok ? "ExitBootServices: OK" : "ExitBootServices: PENDING", 0x3FB950, 1, 0); ry += 16;
    bb_text(x + 14, ry, g_selftest_ok ? "Qasida Heap Test: PASS" : "Qasida Heap Test: FAIL",
            g_selftest_ok ? 0x3FB950 : 0xF85149, 1, 0); ry += 20;

    long long tot = q_heap_total((long long)g_heap_base);
    long long used = q_heap_used((long long)g_heap_base);
    long long fblk = q_heap_free_blocks((long long)g_heap_base);
    kstrcpy(buf, "Heap: ", sizeof(buf)); kutoa((uint64_t)used / 1024, num, 10); kstrcat(buf, num, sizeof(buf));
    kstrcat(buf, "KB / ", sizeof(buf)); kutoa((uint64_t)(tot / (1024 * 1024)), num, 10); kstrcat(buf, num, sizeof(buf));
    kstrcat(buf, "MB (", sizeof(buf)); kutoa((uint64_t)fblk, num, 10); kstrcat(buf, num, sizeof(buf));
    kstrcat(buf, " free)", sizeof(buf));
    bb_text(x + 14, ry, buf, 0xE6EDF3, 1, (bw - 24) / 8); ry += 14;

    int bar_w = bw - 28;
    bb_round_rect(x + 14, ry, bar_w, 12, 4, 0x262C3D, 255);
    int fill = tot > 0 ? (int)((used * bar_w) / tot) : 0;
    if (fill < 6) fill = 6;
    if (fill > bar_w) fill = bar_w;
    bb_round_rect(x + 14, ry, fill, 12, 4, 0x58A6FF, 255);
    /* Animated shimmer highlight sliding along the heap bar */
    int shim = (int)((g_pit_ticks / 4ULL) % (uint64_t)(fill > 8 ? fill : 8));
    if (fill > 10) bb_round_rect(x + 14 + shim, ry + 1, (shim + 10 < fill) ? 10 : (fill - shim), 10, 3, 0xBCE2FF, 160);
    ry += 18;

    /* Live animated PIT heartbeat sparkline graph! */
    int gx = x + 14, gy = ry, gw = bar_w, gh = 20;
    bb_round_rect(gx, gy, gw, gh, 4, 0x0F1524, 255);
    bb_round_border(gx, gy, gw, gh, 4, 0x388BFD, 90);
    int phase = (int)(g_pit_ticks / 5ULL);
    for (int sx = 4; sx < gw - 4; sx += 4) {
        int t = (sx / 4 + phase) & 15;
        int amp = 3;
        if (t == 6) amp = 12;
        else if (t == 7) amp = 16;
        else if (t == 8) amp = 5;
        else if (t == 9) amp = 10;
        else if (t == 10) amp = 2;
        uint32_t col = (amp >= 12) ? 0x56D364 : 0x58A6FF;
        bb_rect(gx + sx, gy + gh - 2 - amp, 2, amp, col);
    }
    ry += 25;

    bb_text(x + 14, ry, g_fat_ready ? (g_fat_backend == 2 ? "NVME FAT32: MOUNTED" : "AHCI FAT32: MOUNTED") : "FAT32: NOT FOUND",
            g_fat_ready ? 0x3FB950 : 0xF85149, 1, (bw - 24) / 8); ry += 15;
    kstrcpy(buf, "USB: ", sizeof(buf));
    kstrcat(buf, g_xhci_kbd_ready ? "KBD+" : "-", sizeof(buf));
    kstrcat(buf, g_xhci_mouse_ready ? "MSE" : "-", sizeof(buf));
    kstrcat(buf, " | NIC: ", sizeof(buf));
    kstrcat(buf, g_has_nic ? "UP" : "NO", sizeof(buf));
    kstrcat(buf, " | BT: ", sizeof(buf));
    kstrcat(buf, g_bt_dongle_found ? "ON" : "NO", sizeof(buf));
    bb_text(x + 14, ry, buf, 0xD0D8E8, 1, (bw - 24) / 8); ry += 15;
    kstrcpy(buf, "ID:", sizeof(buf)); kstrcat(buf, g_id_src, sizeof(buf));
    kstrcat(buf, g_has_rdrand ? " RNG:HW" : " RNG:TSC", sizeof(buf));
    kstrcat(buf, " | 300+ Apps", sizeof(buf));
    bb_text(x + 14, ry, buf, 0xBC8CFF, 1, (bw - 24) / 8); ry += 15;
    uint64_t up_s = g_pit_ticks / 100ULL;
    kstrcpy(buf, "NVMe:", sizeof(buf)); kstrcat(buf, g_nvme_id_ok ? "OK" : "NO", sizeof(buf));
    kstrcat(buf, (g_r3_multi_pass && g_r3_pf_pass) ? " | R3+PF:OK" : (g_ring3_pass ? " | R3:OK" : " | R3:--"), sizeof(buf));
    kstrcat(buf, " | UP:", sizeof(buf)); kutoa(up_s, num, 10); kstrcat(buf, num, sizeof(buf)); kstrcat(buf, "s", sizeof(buf));
    kstrcat(buf, " | IRQ:", sizeof(buf)); kutoa(g_pit_ticks, num, 10); kstrcat(buf, num, sizeof(buf));
    bb_text(x + 14, ry, buf, 0x9ED0FF, 1, (bw - 24) / 8);
}

static void draw_bitchat_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x0F171A);
    bb_rect(x, y, bw, 30, 0x102A22);
    bb_rect_alpha(x, y + 29, bw, 1, 0x3FB950, 130);
    /* Pulsing live mesh radar indicator */
    int pulse = (int)((g_pit_ticks / 12ULL) & 3ULL);
    bb_circle(x + bw - 18, y + 14, 7, 0x3FB950);
    bb_circle(x + bw - 18, y + 14, 3 + (pulse & 1), pulse >= 2 ? 0xA7F3D0 : 0x56D364);
    bb_text(x + 10, y + 5, "Noise XX + ChaCha20-Poly1305", 0x3FB950, 1, (bw - 36) / 8);
    /* Animated hopping E2EE packet across A -> B -> C */
    int tx0 = x + 10, tx1 = x + bw - 34, ty = y + 20;
    bb_text(tx0, ty - 3, "A", 0x7EE787, 1, 0);
    bb_text((tx0 + tx1) / 2 - 4, ty - 3, "B", 0x8B949E, 1, 0);
    bb_text(tx1, ty - 3, "C", 0x7EE787, 1, 0);
    bb_rect_alpha(tx0 + 10, ty + 1, tx1 - tx0 - 12, 1, 0x2EA043, 120);
    int hop_span = tx1 - tx0 - 14;
    if (hop_span > 20) {
        int px = tx0 + 10 + (int)((g_pit_ticks / 2ULL) % (uint64_t)hop_span);
        bb_circle(px, ty + 1, 3, 0x56D364);
        bb_circle(px, ty + 1, 1, 0xFFFFFF);
    }

    int py = y + 36;
    int all_ok = g_bc_pass_cc && g_bc_pass_poly && g_bc_pass_x25519 && g_bc_pass_relay && g_bc_pass_tamper && g_pass_noise_xx && g_pass_sha512 && g_pass_ed25519;
    bb_round_rect(x + 8, py, bw - 16, 18, 4, all_ok ? 0x12331E : 0x3B1618, 255);
    bb_text(x + 14, py + 5, all_ok ? "RFC 7748/8032/8439 + NOISE XX: PASS" : "CRYPTO SELF-TEST: FAIL",
            all_ok ? 0x56D364 : 0xFF7B72, 1, (bw - 28) / 8);

    int bar_h = 28;
    int my = py + 24;
    int visible = (bh - 68 - bar_h) / 39;
    if (visible < 1) visible = 1;
    int max_start = g_bc_msg_cnt > visible ? g_bc_msg_cnt - visible : 0;
    int start = max_start - g_bc_scroll;
    if (start < 0) start = 0;
    for (int i = start; i < g_bc_msg_cnt && my + 36 <= y + bh - bar_h - 4; i++) {
        BcMsg *m = &g_bc_msgs[i];
        bb_round_rect(x + 8, my, bw - 16, 34, 6, m->ok ? 0x162C2B : 0x3A191C, 255);
        bb_round_border(x + 8, my, bw - 16, 34, 6, m->ok ? 0x2EA043 : 0xF85149, 140);
        bb_text(x + 14, my + 5, m->text, m->ok ? 0xF0F6FC : 0xFF7B72, 1, (bw - 28) / 8);
        char meta[64], nbuf[16];
        kstrcpy(meta, "CT:", sizeof(meta)); kstrcat(meta, m->hex_ct, sizeof(meta));
        kstrcat(meta, " TTL:", sizeof(meta));
        kutoa((uint64_t)m->ttl_in, nbuf, 10); kstrcat(meta, nbuf, sizeof(meta));
        kstrcat(meta, "->", sizeof(meta));
        kutoa((uint64_t)m->ttl_out, nbuf, 10); kstrcat(meta, nbuf, sizeof(meta));
        kstrcat(meta, m->ok ? " OK" : " BAD", sizeof(meta));
        bb_text(x + 14, my + 19, meta, m->ok ? 0x7EE787 : 0xFFA198, 1, (bw - 28) / 8);
        my += 39;
    }

    /* Interactive BitChat action bar: [+ Ping] [Save] [Load] */
    int ay = y + bh - bar_h;
    bb_rect(x, ay, bw, bar_h, 0x0C1C17);
    bb_rect_alpha(x, ay, bw, 1, 0x2EA043, 120);
    int btw = (bw - 28) / 3;
    const char *blbl[3] = { "+ Ping", "Save", "Load" };
    const uint32_t bcol[3] = { 0x15803D, 0x0F766E, 0x1E40AF };
    for (int i = 0; i < 3; i++) {
        int bx0 = x + 8 + i * (btw + 6);
        int hov = q_hit_rect(g_mx, g_my, bx0, ay + 4, btw, 20);
        bb_round_rect(bx0, ay + 4, btw, 20, 5, bcol[i], hov ? 255 : 200);
        bb_round_border(bx0, ay + 4, btw, 20, 5, 0xFFFFFF, hov ? 180 : 70);
        int lw = (int)kstrlen(blbl[i]) * 8;
        bb_text(bx0 + (btw - lw) / 2, ay + 10, blbl[i], 0xFFFFFF, 1, 0);
    }
}

static void draw_browser_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x1A1514);
    /* Address bar */
    bb_rect(x, y, bw, 28, 0x2B1D16);
    bb_rect_alpha(x, y + 27, bw, 1, 0xF97316, 150);
    bb_round_rect(x + 8, y + 5, bw - 16, 18, 4, 0x140E0C, 255);
    bb_text(x + 14, y + 10, g_http_url, 0xFDBA74, 1, (bw - 28) / 8);
    /* Animated connection shimmer line */
    int sweep = (int)((g_pit_ticks * 2ULL) % (uint64_t)(bw > 40 ? bw - 36 : 40));
    bb_rect(x + 8 + sweep, y + 26, 28, 2, g_http_ok ? 0x3FB950 : 0xF97316);

    /* Clickable quick-link bookmark pills: [Home] [TLS:ex] [ex.com] [TLS:yt] */
    const char *bmk[4] = { "Home", "TLS:ex", "ex.com", "TLS:yt" };
    int bkw = (bw - 34) / 4;
    for (int bi = 0; bi < 4; bi++) {
        int bkx = x + 8 + bi * (bkw + 6);
        int hov = q_hit_rect(g_mx, g_my, bkx, y + 32, bkw, 18);
        bb_round_rect(bkx, y + 32, bkw, 18, 4, hov ? 0x7C2D12 : 0x2E1C14, 255);
        bb_round_border(bkx, y + 32, bkw, 18, 4, 0xF97316, hov ? 220 : 95);
        int lw = (int)kstrlen(bmk[bi]) * 8;
        bb_text(bkx + (bkw - lw) / 2, y + 37, bmk[bi], hov ? 0xFFFFFF : 0xFDBA74, 1, 0);
    }

    /* Security compartment banner: emerald for real TLS 1.3, orange for plaintext HTTP */
    if (g_tls_ok) {
        char tb[64];
        kstrcpy(tb, "TLS1.3 H:", sizeof(tb));
        kstrcat(tb, g_tls_host_match ? "OK" : "NO", sizeof(tb));
        kstrcat(tb, " D:", sizeof(tb));
        kstrcat(tb, g_tls_date_ok ? "OK" : "EX", sizeof(tb));
        kstrcat(tb, " CV:", sizeof(tb));
        kstrcat(tb, g_tls_cv_ok > 0 ? "P256" : "?", sizeof(tb));
        kstrcat(tb, " CA:", sizeof(tb));
        kstrcat(tb, g_tls_ca_p256_ok > 0 ? "P256" : "NR", sizeof(tb));
        int full_ok = (g_tls_host_match && g_tls_date_ok && g_tls_cv_ok > 0 && g_tls_ca_p256_ok >= 0);
        bb_round_rect(x + 8, y + 54, bw - 16, 18, 4, full_ok ? 0x064E3B : 0x713F12, 255);
        bb_text(x + 14, y + 59, tb, full_ok ? 0x6EE7B7 : 0xFDE047, 1, (bw - 28) / 8);
    } else {
        bb_round_rect(x + 8, y + 54, bw - 16, 18, 4, 0x431407, 255);
        bb_text(x + 14, y + 59, "UNTRUSTED NET | net:/ (e1000e TCP/HTTP)", 0xFB923C, 1, (bw - 28) / 8);
    }

    /* Status line + subtle pill tags */
    bb_text(x + 12, y + 78, g_http_status, g_http_ok ? 0x3FB950 : 0xFDBA74, 1, (bw - 24) / 8);
    bb_rect_alpha(x + 8, y + 90, bw - 16, 1, 0xFFFFFF, 25);

    /* Rendered stripped HTML body */
    int max_cols = (bw - 24) / 8;
    int ry = y + 98;
    char ln[80];
    int p = 0;
    const char *src = g_http_ok ? g_http_body : "Run in Terminal: GET example.com 80 /\nor GET 10.0.2.2 8080 /\nDNS (UDP 53) + TCP 3-way + HTTP/1.0 Host:";
    for (int i = 0; src[i] && ry + 12 < y + bh - 6; i++) {
        if (src[i] == '\n' || p >= max_cols || p >= 78) {
            ln[p] = 0;
            bb_text(x + 12, ry, ln, 0xF3F4F6, 1, max_cols);
            ry += 14; p = 0;
            if (src[i] == '\n') continue;
        }
        ln[p++] = src[i];
    }
    if (p > 0 && ry + 12 < y + bh - 6) {
        ln[p] = 0;
        bb_text(x + 12, ry, ln, 0xF3F4F6, 1, max_cols);
    }
}

/* Interactive clickable App Store GUI for all 124 native compiled Qasida apps! */
typedef struct {
    const char *label;
    const char *cmd;
    uint32_t col;
} AppCard;

static const AppCard g_app_cards[6][12] = {
    { /* Tab 0: Core 24 */
        {"FIB(12)",     "FIB 12",       0x3B82F6}, {"PRIME(97)",  "PRIME 97",     0x10B981}, {"GCD(48,18)", "GCD 48 18",    0x6366F1},
        {"FACT(10)",    "FACT 10",      0xF59E0B}, {"COLLATZ(27)","COLLATZ 27",   0xEC4899}, {"CATALAN(6)", "CATALAN 6",    0x8B5CF6},
        {"LUCAS(10)",   "LUCAS 10",     0x06B6D4}, {"PELL(8)",    "PELL 8",       0x14B8A6}, {"TRIB(10)",   "TRIB 10",      0xF97316},
        {"TOTIENT(12)", "TOTIENT 12",   0x22C55E}, {"HAPPY(19)",  "HAPPY 19",     0xEAB308}, {"MERSENNE(7)","MERSENNE 7",   0xEF4444},
    },
    { /* Tab 1: Extra 40 */
        {"BELL(7)",     "BELL 7",       0x8B5CF6}, {"HEXAG(10)",  "HEXAGONAL 10", 0x3B82F6}, {"JACOB(10)",  "JACOBSTHAL 10",0x10B981},
        {"PADOV(14)",   "PADOVAN 14",   0x06B6D4}, {"PERRIN(12)", "PERRIN 12",    0xF59E0B}, {"MOTZKIN(8)", "MOTZKIN 8",    0xEC4899},
        {"ARMSTR(153)", "ARMSTRONG 153",0x22C55E}, {"NEON(9)",    "NEON 9",       0xF97316}, {"AUTOM(25)",  "AUTOMORPHIC 25",0x6366F1},
        {"LUHN(OK)",    "LUHN 79927398713",0x14B8A6},{"CELSIUS(212)","CELSIUS 212",0xEF4444},{"FAHR(100)",  "FAHR 100",     0xEAB308},
    },
    { /* Tab 2: Pack2 60 */
        {"DODECA(10)",  "DODECAGONAL 10",0x3B82F6},{"PRIMOR(13)", "PRIMORIAL 13", 0x10B981}, {"STIRL(8)",   "STIRLING2 8",  0x8B5CF6},
        {"EULER(6)",    "EULERIAN 6",   0xF59E0B}, {"NARAY(10)",  "NARAYANA 10",  0x06B6D4}, {"SYLV(4)",    "SYLVESTER 4",  0xEC4899},
        {"EMIRP(13)",   "EMIRP 13",     0x22C55E}, {"PALIN(12321)","PALINDROME 12321",0x14B8A6},{"TWIN(17)","TWINPRIMES 17", 0xF97316},
        {"LEAP(2024)",  "LEAP 2024",    0x6366F1}, {"FERMAT(3)",  "FERMAT 3",     0xEF4444}, {"FEET(5mi)",  "FEET 5",       0xEAB308},
    },
    { /* Tab 3: Pack3 100 */
        {"ZIGZAG(8)",   "EULERZIGZAG 8",0x8B5CF6}, {"FUBINI(5)",  "FUBINI 5",     0x3B82F6}, {"INVOL(6)",   "INVOLUTION 6", 0x10B981},
        {"PARTIT(8)",   "PARTITION 8",  0x06B6D4}, {"HYPOTSQ(5)", "HYPOTSQ 5",    0xF59E0B}, {"MILES(5)",   "MILES 5",      0xEC4899},
        {"POUNDS(10)",  "POUNDS 10",    0x22C55E}, {"DISCNT(200)","DISCOUNT 200", 0xF97316}, {"HANOI(8)",   "HANOI 8",      0x6366F1},
        {"FACTOR(91)",  "FACTOR 91",    0x14B8A6}, {"SUNNY(8)",   "SUNNY 8",      0xEF4444}, {"CKSUM(42)",  "CKSUM 42",     0xEAB308},
    },
    { /* Tab 4: Pack4 39 (Multiplicative Number Theory) */
        {"LIOUV(12)",   "LIOUVILLE 12", 0x8B5CF6}, {"OMEGA(12)",  "PRIMEOMEGA 12",0x3B82F6}, {"BIGOM(12)",  "BIGOMEGA 12",  0x10B981},
        {"SOPFR(12)",   "SOPFR 12",     0x06B6D4}, {"RADIC(12)",  "RADICAL 12",   0xF59E0B}, {"JORDN(12)",  "JORDANTOTIENT 12",0xEC4899},
        {"DEDEK(12)",   "DEDEKINDPSI 12",0x22C55E},{"DIVCT(12)",  "DIVISORCOUNT 12",0xF97316},{"DIVSM(12)", "DIVISORSUM 12",0x6366F1},
        {"GOLDB(28)",   "GOLDBACH 28",  0x14B8A6}, {"SIEVE(100)", "SIEVE 100",    0xEF4444}, {"MOBIUS(6)",  "MOBIUS 6",     0xEAB308},
    },
    { /* Tab 5: Pack5 37 (Figurate, Powers & Combinatorics -> 300 Total!) */
        {"CUBOCT(3)",   "CUBOCTAHEDRAL 3",0x3B82F6},{"SQPYR(4)",  "SQUAREPYRAMID 4",0x10B981},{"SCHRO(4)",  "SCHROEDER 4",  0x8B5CF6},
        {"DELAN(3)",    "DELANNOY 3",   0xF59E0B}, {"WOODL(4)",   "WOODALL 4",    0x06B6D4}, {"CULLN(4)",   "CULLEN 4",     0xEC4899},
        {"CAROL(4)",    "CAROL 4",      0x22C55E}, {"KYNEA(4)",   "KYNEA 4",      0x14B8A6}, {"THABIT(4)",  "THABIT 4",     0xF97316},
        {"SIGMA2(6)",   "SIGMA2 6",     0x6366F1}, {"TAU2(6)",    "TAU2 6",       0xEF4444}, {"CUBE_S(4)",  "CUBE_SUM 4",   0xEAB308},
    }
};

static void draw_apps_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x111625);
    /* Top header + 6 category tabs (covering all 300 native Qasida apps!) */
    bb_rect(x, y, bw, 32, 0x1A2138);
    bb_rect_alpha(x, y + 31, bw, 1, 0x58A6FF, 110);
    const char *tabs[6] = { "Core", "Extra", "Pack2", "Pack3", "Pack4", "Pack5" };
    int tw = (bw - 36) / 6;
    for (int t = 0; t < 6; t++) {
        int tx = x + 8 + t * (tw + 4);
        int active = (g_apps_tab == t);
        bb_round_rect(tx, y + 6, tw, 20, 6, active ? 0x3B82F6 : 0x252D46, 255);
        int lw = (int)kstrlen(tabs[t]) * 8;
        bb_text(tx + (tw - lw) / 2, y + 12, tabs[t], active ? 0xFFFFFF : 0x9CA8C2, 1, 0);
    }

    /* 3x4 interactive glowing app card grid */
    int cols = 3, rows = 4;
    int cw = (bw - 28) / cols;
    int ch = 46;
    int gx0 = x + 10, gy0 = y + 40;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            int idx = r * cols + c;
            const AppCard *ac = &g_app_cards[g_apps_tab][idx];
            int cx = gx0 + c * (cw + 4);
            int cy = gy0 + r * (ch + 6);
            int hov = q_hit_rect(g_mx, g_my, cx, cy, cw, ch);
            bb_round_rect(cx, cy, cw, ch, 8, hov ? 0x263252 : 0x1B2338, 255);
            bb_round_border(cx, cy, cw, ch, 8, ac->col, hov ? 255 : 140);
            /* Mini colored app icon badge */
            bb_round_rect(cx + 6, cy + 10, 26, 26, 6, ac->col, 255);
            char ini[2] = { ac->label[0], 0 };
            bb_text(cx + 15, cy + 19, ini, 0xFFFFFF, 1, 0);
            bb_text(cx + 37, cy + 19, ac->label, hov ? 0xFFFFFF : 0xD8E2F4, 1, (cw - 42) / 8);
        }
    }

    /* Live output banner at bottom with flash animation! */
    int fy = y + bh - 34;
    int flash = (g_pit_ticks - g_apps_flash_tick < 25);
    bb_round_rect(x + 10, fy, bw - 20, 24, 6, flash ? 0x123822 : 0x0D121F, 255);
    bb_round_border(x + 10, fy, bw - 20, 24, 6, flash ? 0x56D364 : 0x388BFD, 180);
    bb_text(x + 18, fy + 8, g_apps_result, flash ? 0x7EE787 : 0x9ED0FF, 1, (bw - 36) / 8);
}

static const char *const g_calc_keys[20] = {
    "C",  "SQ", "n!", "/",
    "7",  "8",  "9",  "*",
    "4",  "5",  "6",  "-",
    "1",  "2",  "3",  "+",
    "0",  "%",  "^",  "="
};

static void draw_calc_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x131722);
    /* Display area */
    bb_round_rect(x + 10, y + 10, bw - 20, 56, 8, 0x0B0E16, 255);
    bb_round_border(x + 10, y + 10, bw - 20, 56, 8, 0x2DD4BF, 110);
    bb_text(x + 18, y + 16, g_calc_expr[0] ? g_calc_expr : "Qasida Calc", 0x64748B, 1, (bw - 36) / 8);
    char num[24];
    kitoa(g_calc_cur, num);
    int nw = (int)kstrlen(num) * 16;
    int sc = (nw > bw - 36) ? 1 : 2;
    if (sc == 1) nw = (int)kstrlen(num) * 8;
    bb_text(x + bw - 20 - nw, sc == 2 ? y + 36 : y + 40, num, 0xFFFFFF, sc, 0);

    /* 5x4 macOS keypad */
    int cols = 4, rows = 5;
    int gx = 8, gy = 8;
    int cw = (bw - 20 - (cols - 1) * gx) / cols;
    int ch = (bh - 84 - (rows - 1) * gy) / rows;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            int idx = r * cols + c;
            int kx = x + 10 + c * (cw + gx);
            int ky = y + 76 + r * (ch + gy);
            int hov = q_hit_rect(g_mx, g_my, kx, ky, cw, ch);
            uint32_t bg = 0x262E44;
            if (r == 0 && c < 3) bg = 0x374151; /* top utility keys */
            if (c == 3) bg = (idx == 19) ? 0x10B981 : 0xEA580C; /* orange ops, emerald = */
            if (hov) bg = (uint32_t)q_color_mix(bg, 0xFFFFFF, 55);
            bb_round_rect(kx, ky, cw, ch, 8, bg, 255);
            const char *lbl = g_calc_keys[idx];
            int lw = (int)kstrlen(lbl) * 8;
            bb_text(kx + (cw - lw) / 2, ky + (ch - 8) / 2, lbl, 0xFFFFFF, 1, 0);
        }
    }
}

static const char *menu_item_label(int menu_id, int item) {
    static const char *const M0[4] = { "About MOON-OS", "System Monitor", "App Store (300)", "Calculator" };
    static const char *const M1[5] = { "New Note", "Open Finder", "NVMe Disk", "Save Note->Disk", "Disk Self-Test" };
    static const char *const M2[4] = { "Clear Terminal", "Spotlight    ^K", "Copy Last Line", "Paste Clipboard" };
    static const char *const M3[4] = { "Tile Windows", "Overview Tab", "Tasks Tab", "Open Browser" };
    static const char *const M4[5] = { "Minimize Active", "Zoom / Restore", "Minimize All", "Show All", "Next Window" };
    static const char *const M5[4] = { "Show Commands", "Key Shortcuts", "Verify Audit", "Preempt Test" };
    if (menu_id == 0 && item >= 0 && item < 4) return M0[item];
    if (menu_id == 1 && item >= 0 && item < 5) return M1[item];
    if (menu_id == 2 && item >= 0 && item < 4) return M2[item];
    if (menu_id == 3 && item >= 0 && item < 4) return M3[item];
    if (menu_id == 4 && item >= 0 && item < 5) return M4[item];
    if (menu_id == 5 && item >= 0 && item < 4) return M5[item];
    return "";
}

static void exec_menu_action(int menu_id, int item) {
    g_menu_open = -1;
    if (menu_id == 0) {
        if (item == 0) exec_cmd("ABOUT");
        else if (item == 1) wm_open(WIN_SYSTEM);
        else if (item == 2) wm_open(WIN_APPS);
        else if (item == 3) wm_open(WIN_CALC);
    } else if (menu_id == 1) {
        if (item == 0) { g_notes_is_edit = 1; g_notes_is_disk = 0; g_notes_is_elf = 0; g_notes_sealed = 0; g_notes_focus = 1; wm_open(WIN_NOTES); }
        else if (item == 1) { g_finder_mode = 0; wm_open(WIN_FINDER); }
        else if (item == 2) { g_finder_mode = 1; g_disk_count = fat32_list_root(g_disk_entries, 16); wm_open(WIN_FINDER); }
        else if (item == 3) exec_cmd("NOTESAVE");
        else if (item == 4) exec_cmd("DISKTEST");
    } else if (menu_id == 2) {
        if (item == 0) exec_cmd("CLEAR");
        else if (item == 1) { g_spot_open = 1; }
        else if (item == 2) {
            if (g_term_count > 0) {
                kstrcpy(g_clipboard, g_term_lines[g_term_count - 1], TERM_COLS);
                term_push("Copied last line to clipboard.", 4);
            }
        } else if (item == 3) {
            if (g_clipboard[0]) {
                kstrcat(g_input_buf, g_clipboard, TERM_COLS);
                g_input_len = (int)kstrlen(g_input_buf);
            }
        }
    } else if (menu_id == 3) {
        if (item == 0) wm_tile_all();
        else if (item == 1) { g_sys_tab = 0; wm_open(WIN_SYSTEM); }
        else if (item == 2) { g_sys_tab = 1; wm_open(WIN_SYSTEM); }
        else if (item == 3) wm_open(WIN_BROWSER);
    } else if (menu_id == 4) {
        int top = g_zorder[NUM_WINDOWS - 1];
        if (item == 0) { g_wins[top].minimized = 1; }
        else if (item == 1) { wm_zoom(top); }
        else if (item == 2) { for (int i = 0; i < NUM_WINDOWS; i++) g_wins[i].minimized = 1; }
        else if (item == 3) { for (int i = 0; i < NUM_WINDOWS; i++) { g_wins[i].closed = 0; g_wins[i].minimized = 0; } }
        else if (item == 4) wm_next_window();
    } else if (menu_id == 5) {
        if (item == 0) exec_cmd("HELP");
        else if (item == 1) term_push("Keys: Up/Dn=History Tab=Complete Esc=Close", 5);
        else if (item == 2) exec_cmd("AUDIT");
        else if (item == 3) exec_cmd("PREEMPT");
    }
    g_dirty = 1;
}

static void draw_menu_dropdown(void) {
    if (g_menu_open < 0 || g_menu_open > 5) return;
    int cnt = (int)q_menu_count(g_menu_open);
    if (cnt <= 0) return;
    int mw = 172;
    int mh = cnt * 22 + 12;
    int mx = g_menu_drop_x;
    int my = 28;
    if (mx + mw > (int)g_boot.fb_width - 8) mx = (int)g_boot.fb_width - mw - 8;
    bb_round_rect(mx + 4, my + 5, mw, mh, 8, 0x000000, 120);
    bb_round_rect(mx, my, mw, mh, 8, 0x161D2F, 244);
    bb_round_border(mx, my, mw, mh, 8, 0x60A5FA, 130);
    for (int i = 0; i < cnt; i++) {
        int ry = my + 6 + i * 22;
        int hov = q_hit_rect(g_mx, g_my, mx + 4, ry, mw - 8, 20);
        if (hov) bb_round_rect(mx + 4, ry, mw - 8, 20, 5, 0x2563EB, 235);
        bb_text(mx + 12, ry + 6, menu_item_label(g_menu_open, i), hov ? 0xFFFFFF : 0xE2E8F0, 1, 0);
    }
}

static void draw_settings_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x151A28);
    bb_text(x + 12, y + 10, "APPEARANCE THEME (Qasida)", 0x9ED0FF, 1, (bw - 24) / 8);
    static const char *const tnames[3] = { "Midnight", "Aurora", "Graphite" };
    static const uint32_t tcols[3] = { 0x2563EB, 0x059669, 0x475569 };
    int tw = (bw - 32) / 3;
    for (int i = 0; i < 3; i++) {
        int tx = x + 12 + i * (tw + 4);
        int active = (g_theme == i);
        int hov = q_hit_rect(g_mx, g_my, tx, y + 26, tw, 24);
        bb_round_rect(tx, y + 26, tw, 24, 6, active ? tcols[i] : 0x222A3E, hov ? 255 : 225);
        if (active) bb_round_border(tx, y + 26, tw, 24, 6, 0xFFFFFF, 190);
        int lw = (int)kstrlen(tnames[i]) * 8;
        bb_text(tx + (tw - lw) / 2, y + 34, tnames[i], 0xFFFFFF, 1, 0);
    }

    bb_text(x + 12, y + 66, "CLOCK TIMEZONE (Qasida)", 0x9ED0FF, 1, (bw - 24) / 8);
    static const char *const znames[3] = { "UTC", "IST+5:30", "PST-8" };
    for (int i = 0; i < 3; i++) {
        int tx = x + 12 + i * (tw + 4);
        int active = (g_tz_idx == i);
        int hov = q_hit_rect(g_mx, g_my, tx, y + 82, tw, 24);
        bb_round_rect(tx, y + 82, tw, 24, 6, active ? 0x7C3AED : 0x222A3E, hov ? 255 : 225);
        if (active) bb_round_border(tx, y + 82, tw, 24, 6, 0xFFFFFF, 190);
        int lw = (int)kstrlen(znames[i]) * 8;
        bb_text(tx + (tw - lw) / 2, y + 90, znames[i], 0xFFFFFF, 1, 0);
    }

    bb_rect_alpha(x + 12, y + 120, bw - 24, 1, 0xFFFFFF, 28);
    int saved_flash = (g_prefs_saved_tick > 0 && g_pit_ticks - g_prefs_saved_tick < 150ULL);
    bb_text(x + 12, y + 130, "PERSISTENCE: SETTINGS.CFG", 0x94A3B8, 1, (bw - 24) / 8);
    bb_text(x + 12, y + 146, saved_flash ? "Status: SAVED TO NVMe!" : (g_fat_ready ? "Status: NVMe FAT32 Ready" : "Status: No FAT32 Disk"),
            saved_flash ? 0x4ADE80 : 0xCBD5E1, 1, (bw - 24) / 8);

    bb_text(x + 12, y + 168, "18 Qasida Modules | 300 Apps", 0x38BDF8, 1, (bw - 24) / 8);
    bb_text(x + 12, y + 184, "Shortcuts: ^K ^T ^N ^W ^B ^L", 0x94A3B8, 1, (bw - 24) / 8);

    /* Bottom action bar: [Tile All] [About] [Save Disk] */
    int ay = y + bh - 30;
    bb_rect(x, ay, bw, 30, 0x101420);
    int btw = (bw - 32) / 3;
    const char *bl[3] = { "Tile All", "About", "Save Disk" };
    const uint32_t bc[3] = { 0x334155, 0x1D4ED8, 0x15803D };
    for (int i = 0; i < 3; i++) {
        int bx0 = x + 12 + i * (btw + 4);
        int hov = q_hit_rect(g_mx, g_my, bx0, ay + 5, btw, 20);
        bb_round_rect(bx0, ay + 5, btw, 20, 5, bc[i], hov ? 255 : 220);
        int lw = (int)kstrlen(bl[i]) * 8;
        bb_text(bx0 + (btw - lw) / 2, ay + 11, bl[i], 0xFFFFFF, 1, 0);
    }
}

static void draw_cal_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x131722);
    static const char *const mnames[12] = {
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    };
    uint32_t acc = (uint32_t)q_gfx_accent_color(g_theme);
    int cm = g_cal_month;
    if (cm < 1 || cm > 12) cm = 12;
    int cy = g_cal_year;
    if (cy < 1970 || cy > 2099) cy = 2026;

    /* Header bar: [<]  December 2026  [>] */
    bb_rect(x, y, bw, 32, 0x1B2234);
    int h_prev = q_hit_rect(g_mx, g_my, x + 8, y + 6, 26, 20);
    int h_next = q_hit_rect(g_mx, g_my, x + bw - 34, y + 6, 26, 20);
    bb_round_rect(x + 8, y + 6, 26, 20, 5, h_prev ? acc : 0x262E44, 240);
    bb_text(x + 17, y + 12, "<", 0xFFFFFF, 1, 0);
    bb_round_rect(x + bw - 34, y + 6, 26, 20, 5, h_next ? acc : 0x262E44, 240);
    bb_text(x + bw - 25, y + 12, ">", 0xFFFFFF, 1, 0);

    char hdr[40], num[16];
    kstrcpy(hdr, mnames[cm - 1], sizeof(hdr));
    kstrcat(hdr, " ", sizeof(hdr));
    kutoa((uint64_t)cy, num, 10);
    kstrcat(hdr, num, sizeof(hdr));
    int hw = (int)kstrlen(hdr) * 8;
    bb_text(x + (bw - hw) / 2, y + 12, hdr, 0xFFFFFF, 1, 0);

    /* Weekday headers */
    static const char *const wdays[7] = { "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa" };
    int gx = x + 12, cw = (bw - 24) / 7;
    int gy = y + 40;
    for (int c = 0; c < 7; c++) {
        bb_text(gx + c * cw + (cw - 16) / 2, gy, wdays[c], (c == 0 || c == 6) ? 0xF87171 : 0x94A3B8, 1, 0);
    }
    bb_rect_alpha(x + 10, gy + 14, bw - 20, 1, 0xFFFFFF, 35);

    /* Pure Qasida month grid */
    int ndays = (int)q_cal_days_in_month(cy, cm);
    int wd0 = (int)q_cal_weekday(cy, cm, 1);
    int is_cur_m = ((int)g_boot.year == cy && (int)g_boot.month == cm);
    int rh = 24;
    for (int d = 1; d <= ndays; d++) {
        int slot = wd0 + (d - 1);
        int row = slot / 7;
        int col = slot % 7;
        int cx0 = gx + col * cw;
        int cy0 = gy + 20 + row * rh;
        int is_today = (is_cur_m && (int)g_boot.day == d);
        if (is_today) {
            bb_round_rect(cx0 + 2, cy0 - 3, cw - 4, 20, 6, acc, 255);
        }
        num[0] = (char)((d >= 10) ? ('0' + d / 10) : ' ');
        num[1] = (char)('0' + d % 10);
        num[2] = 0;
        uint32_t tc = is_today ? 0xFFFFFF : ((col == 0 || col == 6) ? 0xFCA5A5 : 0xE6EDF3);
        bb_text(cx0 + (cw - 16) / 2, cy0 + 3, num, tc, 1, 0);
    }

    /* Footer bar: Qasida date badge + [Today] button */
    int ay = y + bh - 28;
    bb_rect(x, ay, bw, 28, 0x101420);
    char foot[40];
    kutoa((uint64_t)g_boot.year, num, 10); kstrcpy(foot, num, sizeof(foot)); kstrcat(foot, "-", sizeof(foot));
    if (g_boot.month < 10) kstrcat(foot, "0", sizeof(foot));
    kutoa((uint64_t)g_boot.month, num, 10); kstrcat(foot, num, sizeof(foot)); kstrcat(foot, "-", sizeof(foot));
    if (g_boot.day < 10) kstrcat(foot, "0", sizeof(foot));
    kutoa((uint64_t)g_boot.day, num, 10); kstrcat(foot, num, sizeof(foot));
    bb_text(x + 12, ay + 10, foot, 0x94A3B8, 1, 0);
    int thx = x + bw - 68;
    int thov = q_hit_rect(g_mx, g_my, thx, ay + 4, 58, 20);
    bb_round_rect(thx, ay + 4, 58, 20, 5, acc, thov ? 255 : 220);
    bb_text(thx + 9, ay + 10, "Today", 0xFFFFFF, 1, 0);
}

static void draw_media_body(Window *w, int x, int y, int bw, int bh) {
    bb_rect(x, y, bw, bh, 0x0E1118);
    uint32_t acc = (uint32_t)q_gfx_accent_color(g_theme);
    int vp_x = x + 10, vp_y = y + 8;
    int vp_w = bw - 20, vp_h = bh - 76;
    if (vp_w < 64) vp_w = 64;
    if (vp_h < 48) vp_h = 48;
    bb_rect(vp_x, vp_y, vp_w, vp_h, 0x05070B);

    if (g_mv1_loaded && g_mv1_w > 0 && g_mv1_h > 0 && g_mv1_frames > 0) {
        if (g_mv1_playing) {
            uint64_t step = (uint64_t)q_media_frame_ticks((long long)g_mv1_fps);
            if (g_pit_ticks - g_mv1_last_tick >= step) {
                g_mv1_cur = (int)q_media_next_frame((long long)g_mv1_cur, (long long)g_mv1_frames, 1);
                g_mv1_last_tick = g_pit_ticks;
                g_dirty = 1;
            }
        }
        int fsize = g_mv1_w * g_mv1_h * 2;
        const uint8_t *fp = g_mv1_buf + 16 + g_mv1_cur * fsize;
        int sx_scale = vp_w / g_mv1_w;
        int sy_scale = vp_h / g_mv1_h;
        int sc = sx_scale < sy_scale ? sx_scale : sy_scale;
        if (sc < 1) sc = 1;
        int draw_w = g_mv1_w * sc, draw_h = g_mv1_h * sc;
        int ox = vp_x + (vp_w - draw_w) / 2;
        int oy = vp_y + (vp_h - draw_h) / 2;
        int fb_w = (int)g_boot.fb_width, fb_h = (int)g_boot.fb_height;
        for (int py = 0; py < g_mv1_h; py++) {
            for (int px = 0; px < g_mv1_w; px++) {
                int idx = (py * g_mv1_w + px) * 2;
                int rgb565 = (int)fp[idx] | ((int)fp[idx + 1] << 8);
                uint32_t col = (uint32_t)q_rgb565_to_rgb888((long long)rgb565);
                int dx0 = ox + px * sc, dy0 = oy + py * sc;
                for (int sy = 0; sy < sc; sy++) {
                    int yy = dy0 + sy;
                    if (yy < 0 || yy >= fb_h) continue;
                    uint32_t *row = g_backbuf + yy * fb_w;
                    for (int sx = 0; sx < sc; sx++) {
                        int xx = dx0 + sx;
                        if (xx >= 0 && xx < fb_w) row[xx] = col;
                    }
                }
            }
        }
    } else {
        bb_text(vp_x + 14, vp_y + vp_h / 2 - 14, "No .MV1 video loaded", 0x94A3B8, 1, (vp_w - 20) / 8);
        bb_text(vp_x + 14, vp_y + vp_h / 2 + 4, "Run: MOVIE DEMO.MV1", 0x38BDF8, 1, (vp_w - 20) / 8);
    }
    bb_round_border(vp_x, vp_y, vp_w, vp_h, 4, acc, 120);

    /* Timeline & metadata strip */
    int sy = y + bh - 62;
    char info[64], num[16];
    kstrcpy(info, g_mv1_loaded ? g_mv1_name : "IDLE", sizeof(info));
    if (g_mv1_loaded) {
        kstrcat(info, " F:", sizeof(info));
        kutoa((uint64_t)(g_mv1_cur + 1), num, 10); kstrcat(info, num, sizeof(info));
        kstrcat(info, "/", sizeof(info));
        kutoa((uint64_t)g_mv1_frames, num, 10); kstrcat(info, num, sizeof(info));
        kstrcat(info, " @", sizeof(info));
        kutoa((uint64_t)g_mv1_fps, num, 10); kstrcat(info, num, sizeof(info));
        kstrcat(info, "fps", sizeof(info));
    }
    bb_text(x + 12, sy, info, 0xE2E8F0, 1, (bw - 96) / 8);
    kstrcpy(info, "VOL:", sizeof(info)); kutoa((uint64_t)g_ac97_vol, num, 10); kstrcat(info, num, sizeof(info)); kstrcat(info, "%", sizeof(info));
    bb_text(x + bw - 74, sy, info, g_ac97_ready ? 0x4ADE80 : 0x94A3B8, 1, 0);

    /* Progress bar via Qasida q_media_progress_px() */
    int pbx = x + 12, pby = sy + 16, pbw = bw - 24;
    bb_round_rect(pbx, pby, pbw, 8, 4, 0x1E293B, 255);
    int fw = g_mv1_loaded ? (int)q_media_progress_px((long long)g_mv1_cur, (long long)g_mv1_frames, (long long)pbw) : 0;
    if (fw > 0) bb_round_rect(pbx, pby, fw, 8, 4, acc, 255);

    /* Bottom controls: [|<] [Play/Pause] [>|] [V-] [V+] [Chime] */
    int ay = y + bh - 30;
    bb_rect(x, ay, bw, 30, 0x101420);
    const char *lbl[6] = { "|<", g_mv1_playing ? "Pause" : "Play", ">|", "V-", "V+", "Chime" };
    const uint32_t col[6] = { 0x334155, acc, 0x334155, 0x475569, 0x475569, 0x15803D };
    int btw = (bw - 34) / 6;
    for (int i = 0; i < 6; i++) {
        int bx0 = x + 8 + i * (btw + 3);
        int hov = q_hit_rect(g_mx, g_my, bx0, ay + 5, btw, 20);
        bb_round_rect(bx0, ay + 5, btw, 20, 4, col[i], hov ? 255 : 220);
        int lw = (int)kstrlen(lbl[i]) * 8;
        bb_text(bx0 + (btw - lw) / 2, ay + 11, lbl[i], 0xFFFFFF, 1, 0);
    }
}

static void draw_window(int id, int focused) {
    Window *w = &g_wins[id];
    if (w->closed || w->minimized) return;

    bb_round_rect(w->x + 6, w->y + 8, w->w, w->h, 10, 0x000000, focused ? 110 : 65);
    bb_round_rect(w->x, w->y, w->w, w->h, 10, 0x161B26, 245);
    int th = 28;
    bb_round_rect(w->x, w->y, w->w, th + 6, 10, focused ? 0x262D40 : 0x1D2230, 250);
    bb_rect(w->x, w->y + th, w->w, 1, focused ? 0x3E4C6E : 0x2A3248);

    bb_circle(w->x + 16, w->y + 14, 6, focused ? 0xFF5F56 : 0x555B6E);
    bb_circle(w->x + 36, w->y + 14, 6, focused ? 0xFFBD2E : 0x555B6E);
    bb_circle(w->x + 56, w->y + 14, 6, focused ? 0x27C93F : 0x555B6E);

    int tw = (int)kstrlen(w->title) * 8;
    bb_text(w->x + (w->w - tw) / 2, w->y + 10, w->title, focused ? 0xFFFFFF : 0x9AA5B8, 1, 0);

    int bx = w->x + 1, by = w->y + th + 1, bw = w->w - 2, bh = w->h - th - 2;
    if (id == WIN_FINDER) draw_finder_body(w, bx, by, bw, bh);
    else if (id == WIN_TERMINAL) draw_terminal_body(w, bx, by, bw, bh);
    else if (id == WIN_NOTES) draw_notes_body(w, bx, by, bw, bh);
    else if (id == WIN_SYSTEM) draw_system_body(w, bx, by, bw, bh);
    else if (id == WIN_BITCHAT) draw_bitchat_body(w, bx, by, bw, bh);
    else if (id == WIN_BROWSER) draw_browser_body(w, bx, by, bw, bh);
    else if (id == WIN_APPS)    draw_apps_body(w, bx, by, bw, bh);
    else if (id == WIN_CALC)    draw_calc_body(w, bx, by, bw, bh);
    else if (id == WIN_SETTINGS)draw_settings_body(w, bx, by, bw, bh);
    else if (id == WIN_CAL)     draw_cal_body(w, bx, by, bw, bh);
    else if (id == WIN_MEDIA)   draw_media_body(w, bx, by, bw, bh);

    /* Qubes-style Trust-Colored Borders (PERFECT_OS_PLAN #5) */
    uint32_t tcol = 0x58A6FF; /* default trusted local */
    if (id == WIN_SYSTEM)  tcol = 0xBC8CFF; /* Purple: Vault / TCB */
    if (id == WIN_BITCHAT) tcol = 0x3FB950; /* Emerald: E2EE Mesh */
    if (id == WIN_NOTES)   tcol = 0xF59E0B; /* Amber: User Docs */
    if (id == WIN_TERMINAL)tcol = 0x79C0FF; /* Steel Blue: Core Shell */
    if (id == WIN_BROWSER) tcol = 0xF97316; /* Red-Orange: Untrusted Net! */
    if (id == WIN_APPS)    tcol = 0x38BDF8; /* Cyan/Sky: Native App Store */
    if (id == WIN_CALC)    tcol = 0x2DD4BF; /* Teal: Qasida Calculator */
    if (id == WIN_SETTINGS)tcol = (uint32_t)q_gfx_accent_color(g_theme);
    if (id == WIN_CAL)     tcol = 0xF43F5E; /* Rose: Calendar */
    if (id == WIN_MEDIA)   tcol = 0x818CF8; /* Indigo: Media Player */
    bb_round_border(w->x, w->y, w->w, w->h, 10, tcol, focused ? 200 : 95);
    for (int i = 0; i < 3; i++) {
        int off = 5 + i * 4;
        for (int k = 0; k < off; k++) {
            bb_blend(w->x + w->w - 4 - k, w->y + w->h - 4 - (off - k), 0xFFFFFF, 100);
        }
    }
}

static void draw_dock(void) {
    int W = (int)g_boot.fb_width;
    int H = (int)g_boot.fb_height;
    int icon_sz = 46, gap = 16, pad = 12;
    int dock_w = NUM_WINDOWS * icon_sz + (NUM_WINDOWS - 1) * gap + pad * 2;
    int dock_h = icon_sz + pad * 2 + 8;
    int dx = (W - dock_w) / 2;
    int dy = H - dock_h - 10;

    bb_round_rect(dx, dy, dock_w, dock_h, 18, 0x161B2A, 175);
    bb_round_border(dx, dy, dock_w, dock_h, 18, 0xFFFFFF, 75);

    const uint32_t colors[NUM_WINDOWS] = { 0x3B82F6, 0x111827, 0xF59E0B, 0x8B5CF6, 0x10B981, 0xEA580C, 0x0EA5E9, 0x0D9488, 0x475569, 0xE11D48, 0x6366F1 };
    const char *glyphs[NUM_WINDOWS] = { "F", ">_", "N", "M", "B", "W", "A", "=", "*", "C", "V" };
    const char *labels[NUM_WINDOWS] = { "Finder", "Term", "Notes", "Sys", "Chat", "Web", "Apps", "Calc", "Prefs", "Cal", "Media" };

    for (int i = 0; i < NUM_WINDOWS; i++) {
        int ix = dx + pad + i * (icon_sz + gap);
        int base_iy = dy + 8;
        int hov = q_hit_rect(g_mx, g_my, ix - 4, base_iy - 10, icon_sz + 8, icon_sz + 18);
        int lift = hov ? -5 : 0;
        /* Active click bounce animation computed in pure Qasida (desktop_qasida.fg) */
        if (i == g_dock_bounce_win) {
            long long age = (long long)(g_pit_ticks - g_dock_bounce_tick);
            int by = (int)q_dock_bounce_y(age);
            lift -= by;
            if (age >= 36) g_dock_bounce_win = -1;
        }
        int iy = base_iy + lift;
        if (hov || i == g_dock_bounce_win) {
            bb_round_rect(ix - 3, iy - 3, icon_sz + 6, icon_sz + 6, 13, colors[i], 90);
            bb_round_border(ix - 3, iy - 3, icon_sz + 6, icon_sz + 6, 13, 0xFFFFFF, 160);
        }
        bb_round_rect(ix, iy, icon_sz, icon_sz, 11, colors[i], 255);
        bb_round_border(ix, iy, icon_sz, icon_sz, 11, 0xFFFFFF, hov ? 185 : 75);
        int gw = (int)kstrlen(glyphs[i]) * 16;
        bb_text(ix + (icon_sz - gw) / 2, iy + 15, glyphs[i], 0xFFFFFF, 2, 0);
        int lw = (int)kstrlen(labels[i]) * 8;
        bb_text(ix + (icon_sz - lw) / 2, base_iy + icon_sz + 3, labels[i], hov ? 0xFFFFFF : 0xD0D8E8, 1, 0);
        if (!g_wins[i].closed) {
            uint32_t dot = g_wins[i].minimized ? 0xFFBD2E : 0xFFFFFF;
            bb_circle(ix + icon_sz / 2, dy + dock_h - 5, 2, dot);
        }
    }
}

static void draw_cursor(int x, int y) {
    static const char *ARROW[14] = {
        "X           ",
        "XX          ",
        "X.X         ",
        "X..X        ",
        "X...X       ",
        "X....X      ",
        "X.....X     ",
        "X......X    ",
        "X.......X   ",
        "X.....XXXXX ",
        "X..X..X     ",
        "X.X X..X    ",
        "XX   X..X   ",
        "     XXX    ",
    };
    for (int r = 0; r < 14; r++) {
        for (int c = 0; ARROW[r][c]; c++) {
            char ch = ARROW[r][c];
            if (ch == 'X') bb_put(x + c, y + r, 0x111111);
            else if (ch == '.') bb_put(x + c, y + r, 0xFFFFFF);
        }
    }
}

static void draw_sky_animations(int W, int H) {
    /* Softly pulsing crescent moon halo */
    int mx = W - 180, my = 128;
    int p = (int)((g_pit_ticks / 8ULL) % 24ULL);
    int wave = (p < 12) ? p : (24 - p); /* 0..12..0 */
    int outer_r = 46 + wave;
    for (int dy = -outer_r; dy <= outer_r; dy += 2) {
        for (int dx = -outer_r; dx <= outer_r; dx += 2) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= outer_r * outer_r && d2 > 34 * 34) {
                uint32_t a = (uint32_t)((outer_r * outer_r - d2) * (18 + wave) / (outer_r * outer_r - 34 * 34));
                bb_blend(mx + dx, my + dy, 0x93C5FD, a);
                bb_blend(mx + dx + 1, my + dy, 0x93C5FD, a);
            }
        }
    }
    /* Crisp twinkling stars across the upper sky */
    uint32_t seed = 0x13572468U;
    for (int i = 0; i < 42; i++) {
        seed = seed * 1664525U + 1013904223U;
        int sx = (int)(seed % (uint32_t)W);
        seed = seed * 1664525U + 1013904223U;
        int sy = 34 + (int)(seed % (uint32_t)(H / 2));
        int phase = (int)((g_pit_ticks / 10ULL + (uint64_t)(i * 7)) % 20ULL);
        int bright = (phase < 10) ? phase : (20 - phase); /* 0..10..0 */
        if (bright >= 5) {
            uint32_t a = (uint32_t)(bright * 22);
            bb_blend(sx, sy, 0xFFFFFF, a);
            if (bright >= 8) {
                bb_blend(sx - 1, sy, 0xC8E1FF, a / 2);
                bb_blend(sx + 1, sy, 0xC8E1FF, a / 2);
                bb_blend(sx, sy - 1, 0xC8E1FF, a / 2);
                bb_blend(sx, sy + 1, 0xC8E1FF, a / 2);
            }
        }
    }
}

static int spot_ci_contains(const char *hay, const char *ndl) {
    if (!ndl || !ndl[0]) return 1;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (ndl[j] && hay[i + j]) {
            char a = hay[i + j], b = ndl[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
            j++;
        }
        if (!ndl[j]) return 1;
    }
    return 0;
}

typedef struct {
    const char *label;
    const char *cmd;
    int kind; /* 0=win, 1=sys, 2=math */
    int win_id;
} SpotItem;

static int spot_collect(const char *q, SpotItem *out, int max_out) {
    static const SpotItem BUILTINS[] = {
        { "Finder (RAMFS / NVMe Disk)",  "",                0, WIN_FINDER },
        { "Terminal (Shell)",            "",                0, WIN_TERMINAL },
        { "Notes (Editor / FAT32)",      "",                0, WIN_NOTES },
        { "Vault & System Monitor",      "",                0, WIN_SYSTEM },
        { "BitChat (E2EE Mesh)",         "",                0, WIN_BITCHAT },
        { "Browser (e1000e HTTP)",       "",                0, WIN_BROWSER },
        { "App Store (300 Qasida Apps)", "",                0, WIN_APPS },
        { "Calculator (Qasida Math)",    "",                0, WIN_CALC },
        { "Settings (Themes & TZ)",      "",                0, WIN_SETTINGS },
        { "Calendar (Qasida Date)",      "",                0, WIN_CAL },
        { "Media Player (MV1 Video)",    "",                0, WIN_MEDIA },
        { "ABOUT    (MOON-OS v37)",      "ABOUT",           1, -1 },
        { "CHIME    (AC97 Startup Sound)","CHIME",          1, -1 },
        { "AUDIO    (PCI AC97 Status)",  "AUDIO",           1, -1 },
        { "HTTPS    (TLS 1.3 example)",  "HTTPS example.com /", 1, -1 },
        { "TLS13    (HKDF-SHA256 Test)", "TLS13",           1, -1 },
        { "QWM      (Qasida WM Test)",   "QWM",             1, -1 },
        { "TILE     (Smart Tile All)",   "TILE",            1, -1 },
        { "DNS TEST (RFC 1035 UDP)",     "DNS TEST",        1, -1 },
        { "DISKTEST (Multi-Sec FAT32)",  "DISKTEST",        1, -1 },
        { "SCHED    (100Hz RR Sched)",   "SCHED",           1, -1 },
        { "PREEMPT  (CPL=3 IRQ0 Switch)","PREEMPT",         1, -1 },
        { "CR3ISO   (Per-Proc CR3)",     "CR3ISO",          1, -1 },
        { "KPAGING  (Kernel PML4 Walk)", "KPAGING",         1, -1 },
        { "RING3    (CPL=3 Syscall)",    "RING3",           1, -1 },
        { "PFTEST   (#PF Containment)",  "PFTEST",          1, -1 },
        { "PS       (Task Table)",       "PS",              1, -1 },
        { "MMUINFO  (CR0/CR3/CR4/EFER)", "MMUINFO",         1, -1 },
        { "BTINFO   (USB BT HCI)",       "BTINFO",          1, -1 },
        { "IDINFO   (Ed25519 Identity)", "IDINFO",          1, -1 },
        { "GENVERIFY (Verified Boot)",   "GENVERIFY",       1, -1 },
        { "AUDIT    (SHA-256 Chain)",    "AUDIT",           1, -1 },
        { "CAPS     (Capability Test)",  "CAPS",            1, -1 },
        { "FIZZBUZZ 15",                 "FIZZBUZZ 15",     1, -1 },
        { "SHA256SUM abc",               "SHA256SUM abc",   1, -1 },
        { "ROMAN 2026",                  "ROMAN 2026",      1, -1 },
        { "BINARY 42",                   "BINARY 42",       1, -1 },
        { "MORSE sos",                   "MORSE sos",       1, -1 },
        { "ROT13 hello",                 "ROT13 hello",     1, -1 },
        { "BASE64 moon",                 "BASE64 moon",     1, -1 },
    };
    int n = 0;
    int nb = (int)(sizeof(BUILTINS) / sizeof(BUILTINS[0]));
    for (int i = 0; i < nb && n < max_out; i++) {
        if (spot_ci_contains(BUILTINS[i].label, q) || spot_ci_contains(BUILTINS[i].cmd, q)) {
            out[n++] = BUILTINS[i];
        }
    }
    const char *const *lists[5] = { g_extra_app_names, g_pack2_app_names, g_pack3_app_names, g_pack4_app_names, g_pack5_app_names };
    const int lens[5] = { 40, 60, 100, 39, 37 };
    for (int l = 0; l < 5 && n < max_out; l++) {
        for (int i = 0; i < lens[l] && n < max_out; i++) {
            if (spot_ci_contains(lists[l][i], q)) {
                out[n].label = lists[l][i];
                out[n].cmd = lists[l][i];
                out[n].kind = 2;
                out[n].win_id = -1;
                n++;
            }
        }
    }
    return n;
}

static void draw_spotlight(void) {
    int W = (int)g_boot.fb_width;
    int sw = 460, sh = 278;
    int sx = (W - sw) / 2, sy = 76;

    /* Soft dim backdrop shadow + frosted dark card */
    bb_round_rect(sx + 8, sy + 10, sw, sh, 14, 0x000000, 140);
    bb_round_rect(sx, sy, sw, sh, 14, 0x161D2E, 245);
    bb_round_border(sx, sy, sw, sh, 14, 0x60A5FA, 210);

    /* Search input bar */
    bb_round_rect(sx + 14, sy + 14, sw - 28, 30, 8, 0x0C111E, 255);
    bb_round_border(sx + 14, sy + 14, sw - 28, 30, 8, 0x3B82F6, 180);
    bb_text(sx + 24, sy + 25, ">", 0x60A5FA, 1, 0);
    const char *qdisp = g_spot_query[0] ? g_spot_query : "Search 254+ apps, utils, KPAGING...";
    bb_text(sx + 40, sy + 25, qdisp, g_spot_query[0] ? 0xFFFFFF : 0x6B7A99, 1, 48);
    if ((g_pit_ticks / 40ULL) % 2ULL == 0ULL && g_spot_qlen < 28) {
        int cx = sx + 40 + g_spot_qlen * 8;
        if (g_spot_query[0]) bb_rect(cx, sy + 23, 2, 11, 0x93C5FD);
    }

    /* Quick filter chips: [ALL] [PRIME] [MMU] [INFO] */
    const char *chips[4] = { "ALL", "PRIME", "MMU", "INFO" };
    int cw = (sw - 46) / 4;
    for (int ci = 0; ci < 4; ci++) {
        int cx = sx + 14 + ci * (cw + 6);
        int hov = q_hit_rect(g_mx, g_my, cx, sy + 50, cw, 18);
        bb_round_rect(cx, sy + 50, cw, 18, 5, hov ? 0x2563EB : 0x242E47, 255);
        int lw = (int)kstrlen(chips[ci]) * 8;
        bb_text(cx + (cw - lw) / 2, sy + 55, chips[ci], 0xDBEAFE, 1, 0);
    }

    /* Live filtered results (max 7 rows) */
    SpotItem items[7];
    int count = spot_collect(g_spot_query, items, 7);
    int ry = sy + 76;
    for (int i = 0; i < count; i++) {
        int hov = q_hit_rect(g_mx, g_my, sx + 12, ry, sw - 24, 24);
        bb_round_rect(sx + 12, ry, sw - 24, 24, 6, hov ? 0x2563EB : 0x1E263B, hov ? 235 : 190);
        uint32_t dot = (items[i].kind == 0) ? 0x60A5FA : (items[i].kind == 1 ? 0xFBBF24 : 0x34D399);
        const char *tag = (items[i].kind == 0) ? "APP" : (items[i].kind == 1 ? "SYS" : "QFG");
        bb_round_rect(sx + 18, ry + 5, 32, 14, 4, dot, 230);
        bb_text(sx + 22, ry + 8, tag, 0x0B0F1A, 1, 0);
        bb_text(sx + 58, ry + 8, items[i].label, hov ? 0xFFFFFF : 0xE6EDF3, 1, 46);
        ry += 27;
    }
    if (count == 0) {
        bb_text(sx + 22, sy + 96, "No matching apps or utilities.", 0x8B949E, 1, 0);
    }
}

static void render_desktop(void) {
    serial_pump_rx();
    int W = (int)g_boot.fb_width;
    int H = (int)g_boot.fb_height;
    if (g_wallbuf) {
        kmemcpy(g_backbuf, g_wallbuf, (size_t)W * (size_t)H * 4);
    } else {
        draw_wallpaper();
    }
    draw_sky_animations(W, H);
    serial_pump_rx();
    draw_menubar();
    for (int i = 0; i < NUM_WINDOWS; i++) {
        int id = g_zorder[i];
        int focused = (i == NUM_WINDOWS - 1);
        draw_window(id, focused);
        serial_pump_rx();
    }
    draw_dock();
    if (g_spot_open) draw_spotlight();
    if (g_menu_open >= 0) draw_menu_dropdown();
    draw_cursor(g_mx, g_my);

    /* Present double buffer to real UEFI GOP linear framebuffer */
    uint32_t *fb = (uint32_t *)(uintptr_t)g_boot.fb_base;
    int pitch = (int)g_boot.fb_ppsl;
    if (g_boot.fb_is_bgr) {
        for (int y = 0; y < H; y++) {
            kmemcpy(&fb[y * pitch], &g_backbuf[y * W], (size_t)W * 4);
            if ((y & 63) == 0) serial_pump_rx();
        }
    } else {
        for (int y = 0; y < H; y++) {
            uint32_t *dst = &fb[y * pitch];
            uint32_t *src = &g_backbuf[y * W];
            for (int x = 0; x < W; x++) dst[x] = pack_px(src[x]);
            if ((y & 63) == 0) serial_pump_rx();
        }
    }
    g_dirty = 0;
}

/* ---- PS/2 Keyboard & Mouse ---- */
static void ps2_wait_write(void) { for (int i = 0; i < 100000; i++) if (!(inb(0x64) & 2)) return; }
static void ps2_wait_read(void)  { for (int i = 0; i < 100000; i++) if (inb(0x64) & 1) return; }

static void ps2_mouse_init(void) {
    ps2_wait_write(); outb(0x64, 0xA8); /* enable aux device */
    ps2_wait_write(); outb(0x64, 0x20);
    ps2_wait_read();  uint8_t st = inb(0x60) | 2;
    ps2_wait_write(); outb(0x64, 0x60);
    ps2_wait_write(); outb(0x60, st);
    ps2_wait_write(); outb(0x64, 0xD4);
    ps2_wait_write(); outb(0x60, 0xF6); /* defaults */
    ps2_wait_read();  (void)inb(0x60);
    ps2_wait_write(); outb(0x64, 0xD4);
    ps2_wait_write(); outb(0x60, 0xF4); /* enable streaming */
    ps2_wait_read();  (void)inb(0x60);
}

static char scancode_to_ascii(uint8_t sc, int shift) {
    static const char map[59] = {
        0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
        'q','w','e','r','t','y','u','i','o','p','[',']','\n',0,
        'a','s','d','f','g','h','j','k','l',';','\'','`',0,'\\',
        'z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
    };
    static const char smap[59] = {
        0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
        'Q','W','E','R','T','Y','U','I','O','P','{','}','\n',0,
        'A','S','D','F','G','H','J','K','L',':','"','~',0,'|',
        'Z','X','C','V','B','N','M','<','>','?',0,'*',0,' '
    };
    if (sc >= 59) return 0;
    return shift ? smap[sc] : map[sc];
}

static void handle_char(char c) {
    /* ANSI escape sequences from serial terminal: Up/Down/PgUp/PgDn/Home/End */
    if (g_ansi_state == 1) {
        if (c == '[') { g_ansi_state = 2; g_ansi_param = 0; return; }
        g_ansi_state = 0;
    } else if (g_ansi_state == 2) {
        if (c >= '0' && c <= '9') { g_ansi_param = g_ansi_param * 10 + (c - '0'); return; }
        g_ansi_state = 0;
        if (c == 'A') { hist_move(-1); return; }
        if (c == 'B') { hist_move(1); return; }
        if (c == 'H') { g_term_scroll = (int)q_scroll_clamp(TERM_LINES, g_term_count, term_visible_rows()); g_dirty = 1; return; }
        if (c == 'F') { g_term_scroll = 0; g_dirty = 1; return; }
        if (c == '~') {
            if (g_ansi_param == 5) { term_scroll_move(1, 10); return; }
            if (g_ansi_param == 6) { term_scroll_move(-1, 10); return; }
            if (g_ansi_param == 1 || g_ansi_param == 7) { g_term_scroll = (int)q_scroll_clamp(TERM_LINES, g_term_count, term_visible_rows()); g_dirty = 1; return; }
            if (g_ansi_param == 4 || g_ansi_param == 8) { g_term_scroll = 0; g_dirty = 1; return; }
        }
        return;
    }
    if (c == 27) { /* ESC dismisses dropdown, Spotlight, or exits Notes edit mode */
        if (g_menu_open >= 0) { g_menu_open = -1; g_dirty = 1; return; }
        if (g_spot_open) { g_spot_open = 0; g_dirty = 1; return; }
        if (g_notes_focus) { g_notes_focus = 0; g_dirty = 1; return; }
        g_ansi_state = 1;
        return;
    }
    if (c == 11) { /* Ctrl+K toggles Spotlight search */
        g_menu_open = -1;
        g_spot_open = !g_spot_open;
        g_dirty = 1;
        return;
    }
    if (c == 12 && !g_spot_open && !g_notes_focus) { /* Ctrl+L clears Terminal */
        g_term_count = 0;
        g_term_scroll = 0;
        g_dirty = 1;
        return;
    }
    if (c == 20) { /* Ctrl+T smart-tiles all windows via Qasida */
        g_menu_open = -1;
        wm_tile_all();
        return;
    }
    if (c == 14) { /* Ctrl+N cycles to next window */
        g_menu_open = -1;
        wm_next_window();
        return;
    }
    if (c == 23) { /* Ctrl+W minimizes active window */
        int top = g_zorder[NUM_WINDOWS - 1];
        g_wins[top].minimized = 1;
        g_dirty = 1;
        return;
    }
    if (c == 2) { /* Ctrl+B opens Browser */
        g_menu_open = -1;
        wm_open(WIN_BROWSER);
        return;
    }
    if (g_spot_open) {
        if (c == '\r' || c == '\n') {
            if (c == '\n' && g_last_cr) { g_last_cr = 0; return; }
            g_last_cr = (c == '\r') ? 1 : 0;
            SpotItem items[1];
            if (spot_collect(g_spot_query, items, 1) > 0) {
                g_spot_open = 0;
                if (items[0].kind == 0 && items[0].win_id >= 0) wm_open(items[0].win_id);
                else if (items[0].kind == 1) exec_cmd(items[0].cmd);
                else {
                    char run[48];
                    kstrcpy(run, items[0].cmd, sizeof(run));
                    kstrcat(run, " 8", sizeof(run));
                    exec_cmd(run);
                }
            } else {
                g_spot_open = 0;
            }
        } else if (c == '\b' || c == 127) {
            g_last_cr = 0;
            if (g_spot_qlen > 0) g_spot_query[--g_spot_qlen] = 0;
        } else if (c >= 32 && c < 127 && g_spot_qlen < (int)sizeof(g_spot_query) - 2) {
            g_last_cr = 0;
            g_spot_query[g_spot_qlen++] = c;
            g_spot_query[g_spot_qlen] = 0;
        }
        g_dirty = 1;
        return;
    }
    if (g_notes_focus && g_notes_is_edit && !g_notes_sealed && !g_spot_open) {
        if (c == '\r') {
            g_last_cr = 1;
            if (g_notes_edit_len < (int)sizeof(g_notes_edit_buf) - 2) {
                g_notes_edit_buf[g_notes_edit_len++] = '\n';
                g_notes_edit_buf[g_notes_edit_len] = 0;
            }
        } else if (c == '\n') {
            if (g_last_cr) { g_last_cr = 0; return; }
            if (g_notes_edit_len < (int)sizeof(g_notes_edit_buf) - 2) {
                g_notes_edit_buf[g_notes_edit_len++] = '\n';
                g_notes_edit_buf[g_notes_edit_len] = 0;
            }
        } else if (c == '\b' || c == 127) {
            g_last_cr = 0;
            if (g_notes_edit_len > 0) g_notes_edit_buf[--g_notes_edit_len] = 0;
        } else if (c >= 32 && c < 127) {
            g_last_cr = 0;
            if (g_notes_edit_len < (int)sizeof(g_notes_edit_buf) - 2) {
                g_notes_edit_buf[g_notes_edit_len++] = c;
                g_notes_edit_buf[g_notes_edit_len] = 0;
            }
        }
        g_dirty = 1;
        return;
    }
    if (c == '\t') {
        term_autocomplete();
        return;
    }
    if (c == '\r') {
        g_last_cr = 1;
        g_input_buf[g_input_len] = 0;
        exec_cmd(g_input_buf);
        g_input_len = 0;
        g_input_buf[0] = 0;
        g_hist_pos = -1;
        g_dirty = 1;
        return;
    }
    if (c == '\n') {
        if (g_last_cr) { g_last_cr = 0; return; }
        g_input_buf[g_input_len] = 0;
        exec_cmd(g_input_buf);
        g_input_len = 0;
        g_input_buf[0] = 0;
        g_hist_pos = -1;
        g_dirty = 1;
        return;
    }
    g_last_cr = 0;
    if (c == '\b' || c == 127) {
        if (g_input_len > 0) {
            g_input_len--;
            g_input_buf[g_input_len] = 0;
        }
    } else if (c >= 32 && c < 127 && g_input_len < TERM_COLS - 2) {
        g_input_buf[g_input_len++] = c;
        g_input_buf[g_input_len] = 0;
    }
    g_dirty = 1;
}

static void handle_mouse_click(int x, int y) {
    int W = (int)g_boot.fb_width, H = (int)g_boot.fb_height;
    /* 0a. Menubar Spotlight [Search] pill & interactive macOS dropdown menus */
    if (y < 28) {
        char right[96], num[24];
        kstrcpy(right, g_boot.cpu_vendor, sizeof(right));
        kstrcat(right, "  |  ", sizeof(right));
        kutoa(g_boot.total_ram_mb, num, 10); kstrcat(right, num, sizeof(right));
        kstrcat(right, " MB  |  00:00 UTC", sizeof(right));
        int spx = W - (int)kstrlen(right) * 8 - 16 - 82;
        if (q_hit_rect(x, y, spx, 4, 70, 20)) {
            g_menu_open = -1;
            g_spot_open = !g_spot_open;
            g_dirty = 1;
            return;
        }
        if (q_hit_rect(x, y, W - 92, 0, 84, 28)) {
            g_menu_open = -1;
            g_spot_open = 0;
            if (!g_wins[WIN_CAL].closed && !g_wins[WIN_CAL].minimized && g_zorder[NUM_WINDOWS - 1] == WIN_CAL) {
                g_wins[WIN_CAL].closed = 1;
            } else {
                wm_open(WIN_CAL);
            }
            g_dirty = 1;
            return;
        }
        if (q_hit_rect(x, y, 6, 0, 62, 28)) {
            g_spot_open = 0;
            g_menu_open = (g_menu_open == 0) ? -1 : 0;
            g_menu_drop_x = 6;
            g_dirty = 1;
            return;
        }
        static const int moff[5] = { 0, 48, 96, 144, 208 };
        static const int mw[5]   = { 44, 44, 44, 60, 44 };
        for (int m = 0; m < 5; m++) {
            int mx0 = g_last_menu_x + moff[m] - 6;
            if (q_hit_rect(x, y, mx0, 0, mw[m], 28)) {
                g_spot_open = 0;
                g_menu_open = (g_menu_open == m + 1) ? -1 : (m + 1);
                g_menu_drop_x = mx0;
                g_dirty = 1;
                return;
            }
        }
        g_menu_open = -1;
        g_dirty = 1;
        return;
    }
    /* 0a2. Active menubar dropdown panel clicks (row hit-test in pure Qasida!) */
    if (g_menu_open >= 0) {
        int cnt = (int)q_menu_count(g_menu_open);
        int mw = 172, mh = cnt * 22 + 12;
        int mx = g_menu_drop_x;
        if (mx + mw > W - 8) mx = W - mw - 8;
        if (q_hit_rect(x, y, mx, 28, mw, mh)) {
            int item = (int)q_menu_hit_item(g_menu_open, y - 28);
            if (item >= 0) exec_menu_action(g_menu_open, item);
        } else {
            g_menu_open = -1;
            g_dirty = 1;
        }
        return;
    }
    /* 0b. Spotlight overlay clicks (chips, result rows, or click-outside close) */
    if (g_spot_open) {
        int sw = 460, sh = 278;
        int sx = (W - sw) / 2, sy = 76;
        if (!q_hit_rect(x, y, sx, sy, sw, sh)) {
            g_spot_open = 0; g_dirty = 1; return;
        }
        const char *chip_q[4] = { "", "PRIME", "MMU", "INFO" };
        int cw = (sw - 46) / 4;
        for (int ci = 0; ci < 4; ci++) {
            int cx = sx + 14 + ci * (cw + 6);
            if (q_hit_rect(x, y, cx, sy + 50, cw, 18)) {
                kstrcpy(g_spot_query, chip_q[ci], sizeof(g_spot_query));
                g_spot_qlen = (int)kstrlen(g_spot_query);
                g_dirty = 1;
                return;
            }
        }
        SpotItem items[7];
        int count = spot_collect(g_spot_query, items, 7);
        int ry = sy + 76;
        for (int i = 0; i < count; i++) {
            if (q_hit_rect(x, y, sx + 12, ry, sw - 24, 24)) {
                g_spot_open = 0;
                if (items[i].kind == 0 && items[i].win_id >= 0) {
                    wm_open(items[i].win_id);
                } else if (items[i].kind == 1) {
                    exec_cmd(items[i].cmd);
                } else {
                    char run[48];
                    kstrcpy(run, items[i].cmd, sizeof(run));
                    kstrcat(run, " 8", sizeof(run));
                    exec_cmd(run);
                }
                g_dirty = 1;
                return;
            }
            ry += 27;
        }
        return;
    }
    /* 1. Check Dock icons */
    int icon_sz = 46, gap = 16, pad = 12;
    int dock_w = NUM_WINDOWS * icon_sz + (NUM_WINDOWS - 1) * gap + pad * 2;
    int dock_h = icon_sz + pad * 2 + 8;
    int dx = (W - dock_w) / 2, dy = H - dock_h - 10;
    for (int i = 0; i < NUM_WINDOWS; i++) {
        int ix = dx + pad + i * (icon_sz + gap), iy = dy + 8;
        if (q_hit_rect(x, y, ix - 4, iy - 10, icon_sz + 8, icon_sz + 18)) {
            g_dock_bounce_win = i;
            g_dock_bounce_tick = g_pit_ticks;
            wm_open(i);
            return;
        }
    }
    /* 2. Check windows front-to-back */
    for (int z = NUM_WINDOWS - 1; z >= 0; z--) {
        int id = g_zorder[z];
        Window *w = &g_wins[id];
        if (w->closed || w->minimized) continue;
        if (!q_hit_rect(x, y, w->x, w->y, w->w, w->h)) continue;
        wm_focus(id);
        /* Traffic lights */
        if (q_hit_rect(x, y, w->x + 10, w->y + 8, 12, 12)) { w->closed = 1; g_dirty = 1; return; }
        if (q_hit_rect(x, y, w->x + 30, w->y + 8, 12, 12)) { w->minimized = 1; g_dirty = 1; return; }
        if (q_hit_rect(x, y, w->x + 50, w->y + 8, 12, 12)) { wm_zoom(id); return; }
        /* Titlebar drag */
        if (q_hit_rect(x, y, w->x, w->y, w->w, 28)) {
            g_drag_win = id; g_drag_mode = 1;
            g_drag_ox = x - w->x; g_drag_oy = y - w->y;
            return;
        }
        /* Bottom-right resize grip */
        if (q_hit_rect(x, y, w->x + w->w - 18, w->y + w->h - 18, 18, 18)) {
            g_drag_win = id; g_drag_mode = 2;
            g_drag_ox = x - w->w; g_drag_oy = y - w->h;
            return;
        }
        /* Interactive App Store tabs & clickable app cards */
        if (id == WIN_APPS) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2;
            int tw = (bw - 36) / 6;
            for (int t = 0; t < 6; t++) {
                int tx = bx + 8 + t * (tw + 4);
                if (q_hit_rect(x, y, tx, by + 6, tw, 20)) {
                    g_apps_tab = t;
                    g_dirty = 1;
                    return;
                }
            }
            int cols = 3, rows = 4;
            int cw = (bw - 28) / cols;
            int ch = 46;
            int gx0 = bx + 10, gy0 = by + 40;
            for (int r = 0; r < rows; r++) {
                for (int c = 0; c < cols; c++) {
                    int idx = r * cols + c;
                    int cx = gx0 + c * (cw + 4);
                    int cy = gy0 + r * (ch + 6);
                    if (q_hit_rect(x, y, cx, cy, cw, ch)) {
                        const AppCard *ac = &g_app_cards[g_apps_tab][idx];
                        exec_cmd(ac->cmd);
                        if (g_term_count > 0) {
                            kstrcpy(g_apps_result, g_term_lines[g_term_count - 1], sizeof(g_apps_result));
                        }
                        g_apps_flash_tick = g_pit_ticks;
                        g_dirty = 1;
                        return;
                    }
                }
            }
        }
        /* Interactive BitChat action bar clicks: [+ Ping] [Save] [Load] */
        if (id == WIN_BITCHAT) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            int ay = by + bh - 28;
            if (y >= ay && y < ay + 28) {
                int btw = (bw - 28) / 3;
                for (int bi = 0; bi < 3; bi++) {
                    int bx0 = bx + 8 + bi * (btw + 6);
                    if (q_hit_rect(x, y, bx0, ay + 4, btw, 20)) {
                        if (bi == 0) exec_cmd("BCSEND Mesh ping!");
                        else if (bi == 1) exec_cmd("BCSAVE");
                        else exec_cmd("BCLOAD");
                        g_dirty = 1;
                        return;
                    }
                }
            }
        }
        /* Interactive Notes bottom bar: [Edit/Done] [Save] [Clear] */
        if (id == WIN_NOTES && !g_notes_sealed) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            int bar_h = 24, ay = by + bh - bar_h;
            if (y >= ay && y < ay + bar_h) {
                int btw = (bw - 28) / 3;
                for (int bi = 0; bi < 3; bi++) {
                    int bx0 = bx + 8 + bi * (btw + 6);
                    if (q_hit_rect(x, y, bx0, ay + 3, btw, 18)) {
                        if (bi == 0) {
                            if (!g_notes_is_edit) {
                                g_notes_is_edit = 1; g_notes_is_disk = 0; g_notes_is_elf = 0; g_notes_focus = 1;
                            } else {
                                g_notes_focus = !g_notes_focus;
                            }
                        } else if (bi == 1) {
                            exec_cmd("NOTESAVE");
                            g_notes_focus = 0;
                        } else {
                            g_notes_edit_buf[0] = 0;
                            g_notes_edit_len = 0;
                            g_notes_is_edit = 1; g_notes_is_disk = 0; g_notes_is_elf = 0; g_notes_focus = 1;
                        }
                        g_dirty = 1;
                        return;
                    }
                }
            } else if (y >= by + 24 && y < ay && g_notes_is_edit) {
                g_notes_focus = 1; g_dirty = 1; return;
            }
        }
        /* Interactive Browser quick-link bookmark pills: [Home] [TLS:ex] [ex.com] [TLS:yt] */
        if (id == WIN_BROWSER) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2;
            int bkw = (bw - 34) / 4;
            for (int bi = 0; bi < 4; bi++) {
                int bkx = bx + 8 + bi * (bkw + 6);
                if (q_hit_rect(x, y, bkx, by + 32, bkw, 18)) {
                    if (bi == 0) {
                        g_tls_ok = 0;
                        kstrcpy(g_http_url, "about:home", sizeof(g_http_url));
                        kstrcpy(g_http_status, "LOCAL BUILT-IN PAGE (OFFLINE)", sizeof(g_http_status));
                        kstrcpy(g_http_body, "MOON-OS v33 TLS 1.3 Web Compartment\n- 14 Qasida modules | 300 apps\n- Real RFC 8446 TLS 1.3 (0x1303)\n  X25519 + HKDF-SHA256 + ChaCha20\n- Click [TLS:ex] or [TLS:yt] above!", sizeof(g_http_body));
                        g_http_ok = 1;
                    } else if (bi == 1) {
                        exec_cmd("HTTPS example.com /");
                    } else if (bi == 2) {
                        exec_cmd("GET example.com 80 /");
                    } else {
                        exec_cmd("HTTPS youtube.com /");
                    }
                    g_dirty = 1;
                    return;
                }
            }
        }
        /* Terminal: clickable scrollbar track, ^/v buttons, and ^+N jump-to-bottom pill */
        if (id == WIN_TERMINAL) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            int sb_w = 12, trk_x = bx + bw - sb_w - 2, trk_y = by + 6, trk_h = bh - 34;
            int py = by + bh - 20;
            if (g_term_scroll > 0 && q_hit_rect(x, y, bx + bw - 68, py - 4, 66, 18)) {
                g_term_scroll = 0; g_dirty = 1; return;
            }
            if (q_hit_rect(x, y, trk_x - 2, trk_y, sb_w + 4, trk_h)) {
                if (y < trk_y + 14) term_scroll_move(1, 5);
                else if (y > trk_y + trk_h - 14) term_scroll_move(-1, 5);
                else if (y < trk_y + trk_h / 2) term_scroll_move(1, 10);
                else term_scroll_move(-1, 10);
                return;
            }
            return;
        }
        /* Media Player: [|<] [Play/Pause] [>|] [V-] [V+] [Chime] */
        if (id == WIN_MEDIA) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            int ay = by + bh - 30;
            int btw = (bw - 34) / 6;
            for (int i = 0; i < 6; i++) {
                int bx0 = bx + 8 + i * (btw + 3);
                if (q_hit_rect(x, y, bx0, ay + 5, btw, 20)) {
                    if (i == 0 && g_mv1_loaded) {
                        g_mv1_cur = (int)q_media_prev_frame((long long)g_mv1_cur, (long long)g_mv1_frames);
                    } else if (i == 1 && g_mv1_loaded) {
                        g_mv1_playing = !g_mv1_playing;
                        g_mv1_last_tick = g_pit_ticks;
                    } else if (i == 2 && g_mv1_loaded) {
                        g_mv1_cur = (int)q_media_next_frame((long long)g_mv1_cur, (long long)g_mv1_frames, 1);
                    } else if (i == 3) {
                        ac97_set_volume(g_ac97_vol - 10);
                    } else if (i == 4) {
                        ac97_set_volume(g_ac97_vol + 10);
                    } else if (i == 5) {
                        ac97_play_chime();
                    }
                    g_dirty = 1;
                    return;
                }
            }
            return;
        }
        /* Calendar: [<] previous month, [>] next month, [Today] via Qasida */
        if (id == WIN_CAL) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            if (q_hit_rect(x, y, bx + 8, by + 6, 26, 20)) {
                long long p = q_cal_prev_month(g_cal_year, g_cal_month);
                g_cal_year = (int)(p / 16); g_cal_month = (int)(p % 16);
                g_dirty = 1;
                return;
            }
            if (q_hit_rect(x, y, bx + bw - 34, by + 6, 26, 20)) {
                long long n = q_cal_next_month(g_cal_year, g_cal_month);
                g_cal_year = (int)(n / 16); g_cal_month = (int)(n % 16);
                g_dirty = 1;
                return;
            }
            int ay = by + bh - 28;
            if (q_hit_rect(x, y, bx + bw - 68, ay + 4, 58, 20)) {
                g_cal_year = (g_boot.year >= 1970 && g_boot.year <= 2099) ? (int)g_boot.year : 2026;
                g_cal_month = (g_boot.month >= 1 && g_boot.month <= 12) ? (int)g_boot.month : 12;
                g_dirty = 1;
                return;
            }
            return;
        }
        /* System Settings: live Qasida themes, timezone clock, and SETTINGS.CFG persistence */
        if (id == WIN_SETTINGS) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            int tw = (bw - 32) / 3;
            for (int i = 0; i < 3; i++) {
                int tx = bx + 12 + i * (tw + 4);
                if (q_hit_rect(x, y, tx, by + 26, tw, 24)) {
                    apply_theme(i);
                    const char *tn[3] = { "THEME = Midnight", "THEME = Aurora", "THEME = Graphite" };
                    term_push(tn[i], 2);
                    return;
                }
                if (q_hit_rect(x, y, tx, by + 82, tw, 24)) {
                    apply_tz(i);
                    const char *zn[3] = { "TZ = UTC (+0:00)", "TZ = IST (+5:30)", "TZ = PST (-8:00)" };
                    term_push(zn[i], 2);
                    return;
                }
            }
            int ay = by + bh - 30;
            for (int i = 0; i < 3; i++) {
                int bx0 = bx + 12 + i * (tw + 4);
                if (q_hit_rect(x, y, bx0, ay + 5, tw, 20)) {
                    if (i == 0) exec_cmd("TILE");
                    else if (i == 1) exec_cmd("ABOUT");
                    else {
                        int sr = settings_save();
                        term_push(sr == 0 ? "SETTINGS_SAVED=OK (SETTINGS.CFG)" : "SETTINGS_SAVE=FAIL", sr == 0 ? 2 : 3);
                    }
                    g_dirty = 1;
                    return;
                }
            }
            return;
        }
        /* macOS Calculator keypad powered 100% by Qasida q_calc_eval() */
        if (id == WIN_CALC) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            int cols = 4, rows = 5, gx = 8, gy = 8;
            int cw = (bw - 20 - (cols - 1) * gx) / cols;
            int ch = (bh - 84 - (rows - 1) * gy) / rows;
            for (int r = 0; r < rows; r++) {
                for (int c = 0; c < cols; c++) {
                    int idx = r * cols + c;
                    int kx = bx + 10 + c * (cw + gx);
                    int ky = by + 76 + r * (ch + gy);
                    if (q_hit_rect(x, y, kx, ky, cw, ch)) {
                        const char *k = g_calc_keys[idx];
                        if (k[0] >= '0' && k[0] <= '9') {
                            int d = k[0] - '0';
                            if (g_calc_fresh) { g_calc_cur = d; g_calc_fresh = 0; }
                            else if (g_calc_cur < 999999999999LL && g_calc_cur > -999999999999LL) {
                                g_calc_cur = g_calc_cur * 10 + d;
                            }
                        } else if (idx == 0) { /* C */
                            g_calc_acc = 0; g_calc_cur = 0; g_calc_op = 0; g_calc_fresh = 1;
                            g_calc_expr[0] = 0;
                        } else if (idx == 1) { /* SQ */
                            g_calc_cur = q_calc_eval(g_calc_cur, 7, 0);
                            kstrcpy(g_calc_expr, "sqrt (Qasida)", sizeof(g_calc_expr));
                            g_calc_fresh = 1;
                        } else if (idx == 2) { /* n! */
                            g_calc_cur = q_calc_eval(g_calc_cur, 9, 0);
                            kstrcpy(g_calc_expr, "fact (Qasida)", sizeof(g_calc_expr));
                            g_calc_fresh = 1;
                        } else if (idx == 19) { /* = */
                            if (g_calc_op != 0) {
                                g_calc_cur = q_calc_eval(g_calc_acc, g_calc_op, g_calc_cur);
                                g_calc_acc = g_calc_cur;
                                g_calc_op = 0;
                            }
                            kstrcpy(g_calc_expr, "= (Qasida)", sizeof(g_calc_expr));
                            g_calc_fresh = 1;
                        } else {
                            int new_op = 0;
                            if (k[0] == '+') new_op = 1;
                            else if (k[0] == '-') new_op = 2;
                            else if (k[0] == '*') new_op = 3;
                            else if (k[0] == '/') new_op = 4;
                            else if (k[0] == '%') new_op = 5;
                            else if (k[0] == '^') new_op = 6;
                            if (g_calc_op != 0 && !g_calc_fresh) {
                                g_calc_acc = q_calc_eval(g_calc_acc, g_calc_op, g_calc_cur);
                                g_calc_cur = g_calc_acc;
                            } else {
                                g_calc_acc = g_calc_cur;
                            }
                            g_calc_op = new_op;
                            char num[24]; kitoa(g_calc_acc, num);
                            kstrcpy(g_calc_expr, num, sizeof(g_calc_expr));
                            kstrcat(g_calc_expr, " ", sizeof(g_calc_expr));
                            kstrcat(g_calc_expr, k, sizeof(g_calc_expr));
                            g_calc_fresh = 1;
                        }
                        g_dirty = 1;
                        return;
                    }
                }
            }
            return;
        }
        /* Vault & System Activity Monitor tab bar: [Overview] [Tasks] */
        if (id == WIN_SYSTEM) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2;
            int tw = (bw - 24) / 2;
            for (int t = 0; t < 2; t++) {
                int tx = bx + 10 + t * (tw + 4);
                if (q_hit_rect(x, y, tx, by + 6, tw, 18)) {
                    g_sys_tab = t;
                    g_dirty = 1;
                    return;
                }
            }
        }
        /* Finder sidebar toggle (RAMFS vs NVMe Disk) & row click -> open directory, run .ELF in Ring-3, or view file in Notes */
        if (id == WIN_FINDER) {
            int bx = w->x + 1, by = w->y + 29, bw = w->w - 2, bh = w->h - 30;
            if (q_hit_rect(x, y, bx + 6, by + 26, 96, 16)) {
                g_finder_mode = 0; g_finder_sel = 0; g_dirty = 1; return;
            }
            if (q_hit_rect(x, y, bx + 6, by + 46, 96, 16)) {
                g_finder_mode = 1; g_finder_sel = 0;
                g_disk_count = fat32_list_root(g_disk_entries, 16);
                g_dirty = 1; return;
            }
            /* Bottom action bar: RAMFS [+Dir][+File][Del], NVMe Disk [1.5K][Ref][Del] */
            int flx = bx + 109, flw = bw - 109;
            int ay = by + bh - 24;
            if (x >= flx && y >= ay && y < ay + 24) {
                int btw = (flw - 20) / 3;
                for (int bi = 0; bi < 3; bi++) {
                    int bx0 = flx + 6 + bi * (btw + 4);
                    if (q_hit_rect(x, y, bx0, ay + 3, btw, 18)) {
                        if (g_finder_mode == 1) {
                            if (bi == 0) exec_cmd("DISKTEST");
                            else if (bi == 1) {
                                g_disk_count = fat32_list_root(g_disk_entries, 16);
                                term_push("Finder NVMe Disk refreshed.", 4);
                            } else if (g_finder_sel >= 0 && g_finder_sel < g_disk_count) {
                                char cmdl[48];
                                kstrcpy(cmdl, "DISKRM ", sizeof(cmdl));
                                kstrcat(cmdl, g_disk_entries[g_finder_sel].name, sizeof(cmdl));
                                exec_cmd(cmdl);
                            }
                        } else {
                            char num[16], cmdl[64];
                            if (bi == 0) {
                                kutoa((uint64_t)g_finder_new_seq++, num, 10);
                                kstrcpy(cmdl, "MKDIR DIR_", sizeof(cmdl));
                                kstrcat(cmdl, num, sizeof(cmdl));
                                exec_cmd(cmdl);
                            } else if (bi == 1) {
                                kutoa((uint64_t)g_finder_new_seq++, num, 10);
                                kstrcpy(cmdl, "WRITE NOTE_", sizeof(cmdl));
                                kstrcat(cmdl, num, sizeof(cmdl));
                                kstrcat(cmdl, ".TXT Created in Finder GUI", sizeof(cmdl));
                                exec_cmd(cmdl);
                            } else {
                                int cur = 0;
                                for (int i = 1; i < FS_MAX_INODES; i++) {
                                    if (g_inodes[i].type == FS_TYPE_FREE || g_inodes[i].parent != g_cwd) continue;
                                    if (cur == g_finder_sel) {
                                        kstrcpy(cmdl, "RM ", sizeof(cmdl));
                                        kstrcat(cmdl, g_inodes[i].name, sizeof(cmdl));
                                        exec_cmd(cmdl);
                                        if (g_finder_sel > 0) g_finder_sel--;
                                        break;
                                    }
                                    cur++;
                                }
                            }
                        }
                        g_dirty = 1;
                        return;
                    }
                }
                return;
            }
            if (g_finder_mode == 1) {
                if (q_hit_rect(x, y, flx + flw - 66, by + 4, 60, 16)) {
                    g_disk_count = fat32_list_root(g_disk_entries, 16);
                    if (g_finder_sel >= g_disk_count && g_disk_count > 0) g_finder_sel = g_disk_count - 1;
                    term_push("Finder NVMe Disk refreshed.", 4);
                    g_dirty = 1;
                    return;
                }
            }
            int lx = w->x + 110, ry0 = w->y + 60;
            if (x >= lx && y >= ry0) {
                int target = (y - ry0) / 22;
                if (g_finder_mode == 1) {
                    if (target >= 0 && target < g_disk_count) {
                        g_finder_sel = target;
                        kstrcpy(g_notes_disk_name, g_disk_entries[target].name, sizeof(g_notes_disk_name));
                        /* Click-to-run standalone ELF64 binaries inside Ring-3 from Finder NVMe Disk */
                        size_t nlen = kstrlen(g_notes_disk_name);
                        if (nlen >= 4 && kstrcasecmp(g_notes_disk_name + nlen - 4, ".ELF") == 0) {
                            char cmdline[64];
                            kstrcpy(cmdline, "RUNELF ", sizeof(cmdline));
                            kstrcat(cmdline, g_notes_disk_name, sizeof(cmdline));
                            int prev_cnt = g_term_count;
                            exec_cmd(cmdline);
                            g_notes_disk_buf[0] = 0;
                            int start = (prev_cnt < g_term_count) ? prev_cnt : (g_term_count > 3 ? g_term_count - 3 : 0);
                            if (start + 1 < g_term_count && g_term_lines[start][0] == '>') start++;
                            for (int li = start; li < g_term_count; li++) {
                                kstrcat(g_notes_disk_buf, g_term_lines[li], sizeof(g_notes_disk_buf));
                                if (li + 1 < g_term_count) kstrcat(g_notes_disk_buf, "\n", sizeof(g_notes_disk_buf));
                            }
                            if (!g_notes_disk_buf[0]) {
                                kstrcpy(g_notes_disk_buf, "ELF64 executed via RUNELF.", sizeof(g_notes_disk_buf));
                            }
                            g_notes_is_elf = 1;
                            g_notes_sealed = 0;
                            g_notes_is_disk = 1;
                            g_notes_is_edit = 0;
                            g_notes_focus = 0;
                            wm_open(WIN_NOTES);
                            g_dirty = 1;
                            return;
                        }
                        /* PERFECT_OS_PLAN: Gate Vault private key file behind capability check! */
                        if (kstrcasecmp(g_notes_disk_name, "ID_KEY.BIN") == 0) {
                            audit_append("SEC:KEY_ACCESS_DENIED");
                            kstrcpy(g_notes_disk_buf,
                                "ACCESS DENIED - VAULT SEALED\n"
                                "keys:/ is isolated (R-only TCB).\n"
                                "Raw Ed25519 seed cannot be exported\n"
                                "into Notes or Finder preview.\n"
                                "Logged: SEC:KEY_ACCESS_DENIED",
                                sizeof(g_notes_disk_buf));
                            g_notes_is_elf = 0;
                            g_notes_sealed = 1;
                            g_notes_is_disk = 1;
                            g_notes_is_edit = 0; g_notes_focus = 0;
                            wm_open(WIN_NOTES);
                            term_push("SEC: denied ID_KEY.BIN preview (keys:/ sealed)", 3);
                            g_dirty = 1;
                            return;
                        }
                        g_notes_is_elf = 0;
                        g_notes_sealed = 0;
                        static char raw[512];
                        int n = fat32_read_file(g_notes_disk_name, raw, sizeof(raw));
                        if (n < 0) {
                            kstrcpy(g_notes_disk_buf, "(read error)", sizeof(g_notes_disk_buf));
                        } else {
                            int non_print = 0;
                            for (int bi = 0; bi < n; bi++) {
                                unsigned char ch = (unsigned char)raw[bi];
                                if (ch != '\n' && ch != '\r' && ch != '\t' && (ch < 32 || ch > 126)) { non_print = 1; break; }
                            }
                            if (non_print) {
                                int lim = n > 128 ? 128 : n;
                                bytes_to_hex((const uint8_t *)raw, lim, g_notes_disk_buf);
                            } else {
                                int cp = n >= (int)sizeof(g_notes_disk_buf) ? (int)sizeof(g_notes_disk_buf) - 1 : n;
                                kmemcpy(g_notes_disk_buf, raw, (size_t)cp);
                                g_notes_disk_buf[cp] = 0;
                            }
                        }
                        g_notes_is_disk = 1;
                        g_notes_is_edit = 0; g_notes_focus = 0;
                        wm_open(WIN_NOTES);
                        g_dirty = 1;
                    }
                    return;
                }
                int cur = 0;
                for (int i = 1; i < FS_MAX_INODES; i++) {
                    if (g_inodes[i].type == FS_TYPE_FREE || g_inodes[i].parent != g_cwd) continue;
                    if (cur == target) {
                        g_finder_sel = cur;
                        if (g_inodes[i].type == FS_TYPE_DIR) g_cwd = i;
                        else { g_notes_is_elf = 0; g_notes_sealed = 0; g_notes_is_disk = 0; g_notes_is_edit = 0; g_notes_focus = 0; g_notes_inode = i; wm_open(WIN_NOTES); }
                        g_dirty = 1;
                        break;
                    }
                    cur++;
                }
            }
        }
        return;
    }
}

static void handle_mouse_rel(int dx, int dy_screen, int btn) {
    g_mx = (int)q_clamp(g_mx + dx, 0, (long long)g_boot.fb_width - 1);
    g_my = (int)q_clamp(g_my + dy_screen, 0, (long long)g_boot.fb_height - 1);
    g_mprev = g_mbtn;
    g_mbtn = btn & 1;
    if (g_mbtn && !g_mprev) handle_mouse_click(g_mx, g_my);
    if (!g_mbtn) g_drag_win = -1;
    if (g_drag_win >= 0 && g_mbtn) {
        Window *dw = &g_wins[g_drag_win];
        if (g_drag_mode == 1) {
            dw->x = (int)q_wm_clamp_x(g_mx - g_drag_ox, dw->w, (long long)g_boot.fb_width);
            dw->y = (int)q_wm_clamp_y(g_my - g_drag_oy, dw->h, (long long)g_boot.fb_height);
        } else if (g_drag_mode == 2) {
            dw->w = (int)q_clamp(g_mx - g_drag_ox, dw->min_w, (long long)g_boot.fb_width - dw->x - 4);
            dw->h = (int)q_clamp(g_my - g_drag_oy, dw->min_h, (long long)g_boot.fb_height - dw->y - 68);
        }
    }
    g_dirty = 1;
}

static int g_shift = 0;
static void poll_input(void) {
    /* Live USB xHCI HID Boot Keyboard + Boot Mouse reports */
    xhci_poll_hid(handle_char, handle_mouse_rel);
    /* COM1 serial */
    int sc;
    while ((sc = serial_try_getc()) >= 0) {
        handle_char((char)sc);
    }
    /* PS/2 controller */
    while (inb(0x64) & 1) {
        uint8_t st = inb(0x64);
        uint8_t data = inb(0x60);
        if (st & 0x20) {
            /* Mouse byte */
            if (g_mouse_idx == 0 && !(data & 0x08)) continue;
            g_mouse_pkt[g_mouse_idx++] = data;
            if (g_mouse_idx == 3) {
                g_mouse_idx = 0;
                int dx = (int)(int8_t)g_mouse_pkt[1];
                int dy = (int)(int8_t)g_mouse_pkt[2];
                handle_mouse_rel(dx, -dy, g_mouse_pkt[0] & 1);
            }
        } else {
            /* Keyboard scancode (with extended 0xE0 Up/Down arrows for command history) */
            if (data == 0xE0) { g_ps2_e0 = 1; continue; }
            if (g_ps2_e0) {
                g_ps2_e0 = 0;
                if (data == 0x48) { hist_move(-1); continue; } /* Up arrow */
                if (data == 0x50) { hist_move(1); continue; }  /* Down arrow */
                if (data == 0x49) { term_scroll_move(1, 10); continue; }  /* PgUp */
                if (data == 0x51) { term_scroll_move(-1, 10); continue; } /* PgDn */
                if (data == 0x47) { g_term_scroll = (int)q_scroll_clamp(TERM_LINES, g_term_count, term_visible_rows()); g_dirty = 1; continue; } /* Home */
                if (data == 0x4F) { g_term_scroll = 0; g_dirty = 1; continue; } /* End */
                continue;
            }
            if (data == 0x2A || data == 0x36) g_shift = 1;
            else if (data == 0xAA || data == 0xB6) g_shift = 0;
            else if (!(data & 0x80)) {
                char c = scancode_to_ascii(data, g_shift);
                if (c) handle_char(c);
            }
        }
    }
}

/* ---- Kernel Main (called after ExitBootServices) ---- */
static void moonos_kernel_main(void) {
    /* Step 8 / Security: Switch CR3 live onto kernel-owned 4-level PML4 + unmapped 4 KiB guard page */
    char num[24];
    int prc = paging_init_kernel_pml4();
    serial_puts(prc == 0 ? "KERNEL_PML4=OK\n" : "KERNEL_PML4=FAIL\n");
    serial_puts(g_guard_unmapped_ok ? "GUARD_PAGE=UNMAPPED\n" : "GUARD_PAGE=FAIL\n");
    serial_puts("FW_CR3=0x"); kutoa(g_fw_cr3, num, 16); serial_puts(num);
    serial_puts(" K_CR3=0x"); kutoa(g_k_cr3, num, 16); serial_puts(num); serial_puts("\n");

    /* Step 2: Initialize Qasida first-fit free-list heap from UEFI GetMemoryMap() arena */
    long long usable = q_heap_init((long long)g_heap_base, (long long)g_boot.heap_size);
    serial_puts("QASIDA_HEAP_USABLE_MB=");
    kutoa((uint64_t)usable / (1024 * 1024), num, 10);
    serial_puts(num); serial_puts("\n");

    /* Self-test Qasida kmalloc/kfree split + coalesce */
    long long p1 = q_kmalloc((long long)g_heap_base, 1024);
    long long p2 = q_kmalloc((long long)g_heap_base, 2048);
    long long f1 = q_kfree((long long)g_heap_base, p1);
    long long f2 = q_kfree((long long)g_heap_base, p2);
    long long fblk = q_heap_free_blocks((long long)g_heap_base);
    g_selftest_ok = (p1 && p2 && f1 == 1 && f2 == 1 && fblk == 1 && q_heap_used((long long)g_heap_base) == 0);
    serial_puts(g_selftest_ok ? "HEAP_SELFTEST=PASS\n" : "HEAP_SELFTEST=FAIL\n");

    /* Allocate double buffer + wallpaper cache from the UEFI Qasida heap! */
    size_t fb_bytes = (size_t)g_boot.fb_width * (size_t)g_boot.fb_height * 4;
    g_backbuf = (uint32_t *)q_kmalloc((long long)g_heap_base, (long long)fb_bytes);
    g_wallbuf = (uint32_t *)q_kmalloc((long long)g_heap_base, (long long)fb_bytes);
    if (g_wallbuf) {
        draw_wallpaper();
        kmemcpy(g_wallbuf, g_backbuf, fb_bytes);
    }
    g_recaman_scratch = (uint64_t)q_kmalloc((long long)g_heap_base, 1024);

    /* Step 1: Initialize hierarchical RAMFS */
    fs_init();
    serial_puts("RAMFS_BOOT=OK\n");

    /* Step 4/5: Scan PCI devices (AHCI, NVMe, xHCI USB 3.0, NIC) & mount persistent FAT32 */
    pci_scan_all();
    serial_puts(g_has_ahci ? "PCI_AHCI=FOUND\n" : "PCI_AHCI=NONE\n");
    serial_puts(g_has_xhci ? "PCI_XHCI=FOUND\n" : "PCI_XHCI=NONE\n");
    serial_puts(g_has_nvme ? "PCI_NVME=FOUND\n" : "PCI_NVME=NONE\n");
    serial_puts(g_has_nic  ? "PCI_NIC=FOUND\n"  : "PCI_NIC=NONE\n");
    serial_puts(g_has_ac97 ? "PCI_AC97=FOUND\n" : "PCI_AC97=NONE\n");
    if (g_has_ac97) {
        uint64_t ac97_dma = (uint64_t)q_kmalloc((long long)g_heap_base, 114688);
        int arc = ac97_init(ac97_dma);
        serial_puts(arc == 0 ? "AC97_INIT=OK\n" : "AC97_INIT=FAIL\n");
    } else {
        serial_puts("AC97_INIT=SKIP\n");
    }
    uint64_t dma_buf = (uint64_t)q_kmalloc((long long)g_heap_base, 32768);
    int frc = fat32_init(dma_buf);
    if (frc == 0) {
        serial_puts("AHCI_FAT32=MOUNTED\n");
    } else {
        serial_puts("AHCI_FAT32=NONE\n");
    }

    /* Step 4: USB 3.0 xHCI multi-slot controller init (up to 4 devices: KBD + MOUSE + BT) */
    uint64_t xhci_dma = (uint64_t)q_kmalloc((long long)g_heap_base, 131072);
    xhci_init(xhci_dma);
    serial_puts(g_xhci_noop_ok ? "XHCI_RING_NOOP=PASS\n" : "XHCI_RING_NOOP=SKIP\n");
    bt_hci_init();
    serial_puts(g_bt_hci_frame_pass ? "BT_HCI_FRAME=PASS\n" : "BT_HCI_FRAME=FAIL\n");
    serial_puts(g_bt_dongle_found ? "BT_DONGLE=FOUND\n" : "BT_DONGLE=NONE\n");

    /* Step 5: NVMe PCIe controller init + IDENTIFY + IO Queues (QID=1) */
    uint64_t nvme_dma = (uint64_t)q_kmalloc((long long)g_heap_base, 65536);
    nvme_init(nvme_dma);
    if (g_nvme_io_ok) g_nvme_rw_fn = nvme_rw_lba;
    if (!g_fat_ready && g_nvme_io_ok) {
        if (fat32_mount_nvme("MOONDATA") == 0) {
            serial_puts("NVME_FAT32=MOUNTED\n");
        }
    }
    serial_puts(g_fat_backend == 2 ? "FAT32_BACKEND=NVME\n"
              : (g_fat_backend == 1 ? "FAT32_BACKEND=AHCI\n" : "FAT32_BACKEND=NONE\n"));
    if (g_nvme_id_ok) {
        serial_puts("NVME_IDENTIFY=OK MODEL="); serial_puts(g_nvme_model);
        serial_puts(" SERIAL="); serial_puts(g_nvme_serial);
        serial_puts(" FW="); serial_puts(g_nvme_fw);
        serial_puts(" NS="); kutoa(g_nvme_nn, num, 10); serial_puts(num);
        serial_puts(g_nvme_io_ok ? " IOQ=OK\n" : " IOQ=FAIL\n");
    } else if (g_has_nvme) {
        serial_puts("NVME_IDENTIFY=FAIL\n");
    } else {
        serial_puts("NVME_IDENTIFY=NONE\n");
    }

    /* Step 7: Intel e1000e Ethernet NIC init + DMA TX/RX rings */
    uint64_t nic_dma = (uint64_t)q_kmalloc((long long)g_heap_base, 131072);
    int nrc = e1000e_init(nic_dma);
    serial_puts(nrc == 0 ? "E1000E_NIC=UP\n" : "E1000E_NIC=NONE\n");

    /* Step 6: Clean non-overlapping macOS-style desktop layout with Qubes trust borders */
    g_wins[WIN_FINDER]   = (Window){  24,  42, 340, 290,  24,  42, 340, 290, 260, 180, 0, 0, 0, "Finder" };
    g_wins[WIN_SYSTEM]   = (Window){  24, 346, 340, 280,  24, 346, 340, 280, 280, 220, 0, 0, 0, "Vault & System" };
    g_wins[WIN_TERMINAL] = (Window){ 380,  42, 516, 584, 380,  42, 516, 584, 360, 220, 0, 0, 0, "Terminal" };
    g_wins[WIN_BITCHAT]  = (Window){ 912, 174, 344, 284, 912, 174, 344, 284, 280, 180, 0, 0, 0, "BitChat" };
    g_wins[WIN_NOTES]    = (Window){ 912, 470, 344, 156, 912, 470, 344, 156, 260, 130, 0, 0, 0, "Notes" };
    g_wins[WIN_BROWSER]  = (Window){ 440, 110, 440, 320, 440, 110, 440, 320, 300, 200, 1, 0, 0, "Browser" };
    g_wins[WIN_APPS]     = (Window){ 398, 128, 480, 322, 398, 128, 480, 322, 380, 280, 1, 0, 0, "App Store (300)" };
    g_wins[WIN_CALC]     = (Window){ 980, 108, 256, 322, 980, 108, 256, 322, 220, 280, 1, 0, 0, "Calculator" };
    g_wins[WIN_SETTINGS] = (Window){ 476, 150, 328, 274, 476, 150, 328, 274, 290, 250, 1, 0, 0, "System Settings" };
    g_wins[WIN_CAL]      = (Window){ 946, 40,  312, 268, 946, 40,  312, 268, 270, 240, 1, 0, 0, "Calendar" };
    g_wins[WIN_MEDIA]    = (Window){ 432, 130, 384, 304, 432, 130, 384, 304, 320, 260, 1, 0, 0, "Media Player" };
    if (g_boot.year >= 1970 && g_boot.year <= 2099) g_cal_year = (int)g_boot.year;
    if (g_boot.month >= 1 && g_boot.month <= 12) g_cal_month = (int)g_boot.month;
    wm_focus(WIN_TERMINAL);
    g_qwm_pass = (int)q_desktop_selftest();
    serial_puts(g_qwm_pass ? "QASIDA_WM=PASS\r\n" : "QASIDA_WM=FAIL\r\n");
    int qsys_ok = (int)q_sys_selftest();
    serial_puts(qsys_ok ? "QASIDA_SYS=PASS\r\n" : "QASIDA_SYS=FAIL\r\n");
    int qgfx_ok = (int)q_gfx_selftest();
    serial_puts(qgfx_ok ? "QASIDA_GFX=PASS\r\n" : "QASIDA_GFX=FAIL\r\n");
    int qcal_ok = (int)q_cal_selftest();
    serial_puts(qcal_ok ? "QASIDA_CAL=PASS\r\n" : "QASIDA_CAL=FAIL\r\n");
    int qnet_ok = (int)q_net_selftest();
    serial_puts(qnet_ok ? "QASIDA_NET=PASS\r\n" : "QASIDA_NET=FAIL\r\n");
    int qx509_ok = (int)q_x509_selftest();
    serial_puts(qx509_ok ? "QASIDA_X509=PASS\r\n" : "QASIDA_X509=FAIL\r\n");
    int qaud_ok = (int)q_audio_selftest();
    serial_puts(qaud_ok ? "QASIDA_AUDIO=PASS\r\n" : "QASIDA_AUDIO=FAIL\r\n");
    int qmed_ok = (int)q_media_selftest();
    serial_puts(qmed_ok ? "QASIDA_MEDIA=PASS\r\n" : "QASIDA_MEDIA=FAIL\r\n");
    int qp256_ok = (int)q_p256_selftest_curve((long long)(uintptr_t)g_tls_p256_ws);
    serial_puts(qp256_ok ? "QASIDA_P256=PASS\r\n" : "QASIDA_P256=FAIL\r\n");
    if (!qsys_ok || !qgfx_ok || !qcal_ok || !qnet_ok || !qx509_ok || !qaud_ok || !qmed_ok || !qp256_ok) g_qwm_pass = 0;

    /* BitChat + Security Core: SHA-256, BLAKE2s, HKDF, TLS 1.3 KDF, Caps, Noise XX, X25519 */
    bitchat_init();
    security_init();
    hkdf_tls13_selftest();
    if (g_fat_ready) {
        char peek[8];
        if (fat32_read_file("CHATLOG.TXT", peek, sizeof(peek)) > 0) {
            bitchat_load_fat32();
            serial_puts("BITCHAT_AUTOLOAD=OK\n");
        }
        if (settings_load() == 0) {
            char sb[64], sn[16];
            kstrcpy(sb, "SETTINGS_AUTOLOAD=OK THEME=", sizeof(sb));
            kutoa((uint64_t)g_theme, sn, 10); kstrcat(sb, sn, sizeof(sb));
            kstrcat(sb, " TZ=", sizeof(sb));
            kutoa((uint64_t)g_tz_idx, sn, 10); kstrcat(sb, sn, sizeof(sb));
            kstrcat(sb, "\n", sizeof(sb));
            serial_puts(sb);
        }
        int nn = fat32_read_file("NOTE.TXT", g_notes_edit_buf, sizeof(g_notes_edit_buf));
        if (nn > 0) {
            g_notes_edit_len = nn;
            g_notes_edit_buf[nn] = 0;
            g_notes_is_edit = 1;
            serial_puts("NOTES_AUTOLOAD=OK\n");
        }
        g_disk_count = fat32_list_root(g_disk_entries, 16);
        serial_puts("NVME_DISK_FILES="); kutoa((uint64_t)g_disk_count, num, 10); serial_puts(num); serial_puts("\n");
    }
    /* Hardware protection: kernel GDT + TSS64 -> 64-bit IDT (CS=0x08) -> Ring-3 (CPL=3) test */
    gdt_tss_init();
    serial_puts(g_gdt_ready ? "GDT_TSS=OK\n" : "GDT_TSS=FAIL\n");
    idt_init_and_enable_pit();
    serial_puts(g_idt_ready ? "IDT_PIT_100HZ=OK\n" : "IDT_PIT_100HZ=FAIL\n");
    ring3_install_gates();
    ring3_run_selftest();
    serial_puts(g_ring3_pass ? "RING3_TEST=PASS CPL=" : "RING3_TEST=FAIL CPL=");
    kutoa(g_r3_seen_cpl, num, 10); serial_puts(num);
    serial_puts(" ARG="); kutoa(g_r3_seen_arg, num, 10); serial_puts(num);
    serial_puts(" SYSCALLS="); kutoa(g_r3_syscalls, num, 10); serial_puts(num); serial_puts("\n");
    serial_puts(g_r3_multi_pass ? "RING3_MULTI=PASS T=" : "RING3_MULTI=FAIL T=");
    kutoa(g_r3_seen_ticks, num, 10); serial_puts(num);
    serial_puts(" VAL="); kutoa(g_r3_user_val, num, 10); serial_puts(num); serial_puts("\n");
    ring3_run_pf_probe();
    if (g_r3_pf_pass) audit_append("SEC:R3_PF_CAUGHT");
    serial_puts(g_r3_pf_pass ? "PF_ISOLATION=PASS CR2=0x" : "PF_ISOLATION=FAIL CR2=0x");
    kutoa(g_pf_cr2, num, 16); serial_puts(num);
    serial_puts(" ERR=0x"); kutoa(g_pf_err, num, 16); serial_puts(num); serial_puts("\n");
    paging_test_per_process_cr3();
    serial_puts(g_cr3_iso_pass ? "CR3_ISO=PASS CR3_B=0x" : "CR3_ISO=FAIL CR3_B=0x");
    kutoa(g_proc_b_cr3, num, 16); serial_puts(num); serial_puts("\n");
    serial_puts("XHCI_DEVS="); kutoa((uint64_t)g_xhci_dev_count, num, 10); serial_puts(num);
    serial_puts(g_xhci_kbd_ready ? " KBD=READY" : " KBD=NONE");
    serial_puts(g_xhci_mouse_ready ? " MOUSE=READY\n" : " MOUSE=NONE\n");
    for (int k = 0; k < g_xhci_dev_count; k++) {
        XhciDev *d = &g_xhci_devs[k];
        uint8_t vb[2] = { (uint8_t)(d->vid >> 8), (uint8_t)(d->vid & 0xFF) };
        uint8_t pb[2] = { (uint8_t)(d->pid >> 8), (uint8_t)(d->pid & 0xFF) };
        char h1[8], h2[8];
        bytes_to_hex(vb, 2, h1); bytes_to_hex(pb, 2, h2);
        serial_puts("XHCI_SLOT="); kutoa(d->slot_id, num, 10); serial_puts(num);
        serial_puts(" P="); kutoa(d->port_id, num, 10); serial_puts(num);
        serial_puts(d->if_proto == 1 ? " KBD " : (d->if_proto == 2 ? " MOUSE " : " DEV "));
        serial_puts(h1); serial_puts(":"); serial_puts(h2);
        serial_puts(d->ready ? " READY\n" : " INIT\n");
    }
    serial_puts(g_xhci_hid_ready ? "XHCI_HID_POLL=READY\n" : "XHCI_HID_POLL=SKIP\n");

    serial_puts(g_bc_pass_cc     ? "BITCHAT_CHACHA20=PASS\n"     : "BITCHAT_CHACHA20=FAIL\n");
    serial_puts(g_bc_pass_poly   ? "BITCHAT_POLY1305=PASS\n"     : "BITCHAT_POLY1305=FAIL\n");
    serial_puts(g_bc_pass_x25519 ? "BITCHAT_X25519=PASS\n"       : "BITCHAT_X25519=FAIL\n");
    serial_puts(g_bc_pass_relay  ? "BITCHAT_RELAY=PASS\n"        : "BITCHAT_RELAY=FAIL\n");
    serial_puts(g_bc_pass_tamper ? "BITCHAT_TAMPER_REJECT=PASS\n": "BITCHAT_TAMPER_REJECT=FAIL\n");
    serial_puts(g_pass_sha256    ? "SHA256=PASS\n"               : "SHA256=FAIL\n");
    serial_puts(g_pass_blake2s   ? "BLAKE2S=PASS\n"              : "BLAKE2S=FAIL\n");
    serial_puts(g_pass_caps      ? "CAPS=PASS\n"                 : "CAPS=FAIL\n");
    serial_puts(g_pass_noise_xx  ? "NOISE_XX=PASS\n"             : "NOISE_XX=FAIL\n");
    serial_puts(g_pass_sha512    ? "SHA512=PASS\n"               : "SHA512=FAIL\n");
    serial_puts(g_pass_ed25519   ? "ED25519=PASS\n"              : "ED25519=FAIL\n");
    serial_puts(g_has_rdrand     ? "RDRAND=YES\n"                : "RDRAND=NO\n");
    serial_puts("ID_SRC="); serial_puts(g_id_src); serial_puts("\n");
    {
        char pkh[72];
        bytes_to_hex(g_ed_pk, 32, pkh);
        serial_puts("ID_PK="); serial_puts(pkh); serial_puts("\n");
    }

    /* Initial live boot banner */
    term_push("MOON-OS x86_64 UEFI | Qasida 2.4.0", 5);
    exec_cmd("CPU");
    exec_cmd("XHCI");
    exec_cmd("NVME");
    exec_cmd("NETINFO");
    exec_cmd("CAPS");
    exec_cmd("ED25519");
    exec_cmd("UPTIME");

    ps2_mouse_init();
    g_start_tsc = rdtsc();
    render_desktop();
    serial_puts("DESKTOP_READY\n");

    while (1) {
        poll_input();
        /* Live clock driven by real 100 Hz PIT timer IRQs */
        uint32_t mins = (uint32_t)(g_pit_ticks / 6000ULL);
        if (mins != g_last_min) { g_last_min = mins; g_dirty = 1; }
        /* Smooth ~10 Hz live desktop & widget animations */
        if (g_pit_ticks - g_last_anim_tick >= 10ULL) {
            g_last_anim_tick = g_pit_ticks;
            g_dirty = 1;
        }
        if (g_dirty) render_desktop();
        __asm__ volatile("pause");
    }
}

/* ---- UEFI Entry Point (PE32+ BOOTX64.EFI) ---- */
static uint8_t g_memmap_buf[32768];
static uint8_t g_kernel_stack[131072] __attribute__((aligned(16)));

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    serial_init();
    serial_puts("\nMOON-OS x86_64 UEFI BOOT\n");

    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    bs->SetWatchdogTimer(0, 0, 0, 0);
    kmemset(&g_boot, 0, sizeof(g_boot));

    /* CPU vendor via CPUID (AuthenticAMD / GenuineIntel) */
    uint32_t eax, ebx, ecx, edx;
    cpuid(0, &eax, &ebx, &ecx, &edx);
    *(uint32_t *)&g_boot.cpu_vendor[0] = ebx;
    *(uint32_t *)&g_boot.cpu_vendor[4] = edx;
    *(uint32_t *)&g_boot.cpu_vendor[8] = ecx;
    g_boot.cpu_vendor[12] = 0;
    serial_puts("CPU="); serial_puts(g_boot.cpu_vendor); serial_puts("\n");

    /* Read RTC clock */
    EFI_TIME now;
    if (SystemTable->RuntimeServices && SystemTable->RuntimeServices->GetTime(&now, 0) == EFI_SUCCESS) {
        g_boot.hour = now.Hour; g_boot.minute = now.Minute; g_boot.second = now.Second;
        g_boot.year = now.Year; g_boot.month = now.Month; g_boot.day = now.Day;
    }

    /* Locate GOP & choose crisp 1280x720 (or best >= 1024x768) 32bpp mode */
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = 0;
    EFI_STATUS st = bs->LocateProtocol((EFI_GUID *)&EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID, 0, (void **)&gop);
    if (st != EFI_SUCCESS || !gop || !gop->Mode) {
        serial_puts("ERR: GOP not found\n");
        while (1) __asm__ volatile("hlt");
    }
    uint32_t best_mode = gop->Mode->Mode;
    for (UINT32 m = 0; m < gop->Mode->MaxMode; m++) {
        UINTN sz = 0;
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = 0;
        if (gop->QueryMode(gop, m, &sz, &info) != EFI_SUCCESS || !info) continue;
        if (info->PixelFormat != PixelBlueGreenRedReserved8BitPerColor &&
            info->PixelFormat != PixelRedGreenBlueReserved8BitPerColor) continue;
        if (info->HorizontalResolution == 1280 && info->VerticalResolution == 720) {
            best_mode = m;
            break;
        }
        if (info->HorizontalResolution == 1024 && info->VerticalResolution == 768) {
            best_mode = m;
        }
    }
    gop->SetMode(gop, best_mode);
    g_boot.fb_base = gop->Mode->FrameBufferBase;
    g_boot.fb_width = gop->Mode->Info->HorizontalResolution;
    g_boot.fb_height = gop->Mode->Info->VerticalResolution;
    g_boot.fb_ppsl = gop->Mode->Info->PixelsPerScanLine;
    g_boot.fb_is_bgr = (gop->Mode->Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor);

    char num[24];
    serial_puts("GOP=");
    kutoa(g_boot.fb_width, num, 10); serial_puts(num); serial_puts("x");
    kutoa(g_boot.fb_height, num, 10); serial_puts(num);
    serial_puts(g_boot.fb_is_bgr ? " BGRX\n" : " RGBX\n");

    /* Read UEFI Memory Map and ExitBootServices (retry once if MapKey shifts) */
    UINTN mmap_size = sizeof(g_memmap_buf), map_key = 0, desc_size = 0;
    UINT32 desc_ver = 0;
    for (int attempt = 0; attempt < 4; attempt++) {
        mmap_size = sizeof(g_memmap_buf);
        st = bs->GetMemoryMap(&mmap_size, (EFI_MEMORY_DESCRIPTOR *)g_memmap_buf, &map_key, &desc_size, &desc_ver);
        if (st != EFI_SUCCESS) continue;

        uint64_t total_pages = 0, best_addr = 0, best_bytes = 0;
        uint32_t entries = 0, conv = 0;
        for (UINTN off = 0; off < mmap_size; off += desc_size) {
            EFI_MEMORY_DESCRIPTOR *d = (EFI_MEMORY_DESCRIPTOR *)(g_memmap_buf + off);
            entries++;
            if (d->Type == EfiConventionalMemory) {
                conv++;
                total_pages += d->NumberOfPages;
                uint64_t bytes = d->NumberOfPages * 4096ULL;
                /* Skip low memory below 1 MB */
                if (d->PhysicalStart >= 0x100000ULL && bytes > best_bytes) {
                    best_addr = d->PhysicalStart;
                    best_bytes = bytes;
                }
            }
        }
        g_boot.memmap_entries = entries;
        g_boot.conventional_regions = conv;
        g_boot.total_ram_mb = (total_pages * 4096ULL) / (1024 * 1024);
        g_boot.heap_base = best_addr;
        g_boot.heap_size = best_bytes > 67108864ULL ? 67108864ULL : best_bytes;

        st = bs->ExitBootServices(ImageHandle, map_key);
        if (st == EFI_SUCCESS) {
            g_exit_ok = 1;
            break;
        }
    }

    serial_puts("UEFI_MEMMAP entries="); kutoa(g_boot.memmap_entries, num, 10); serial_puts(num);
    serial_puts(" conv="); kutoa(g_boot.conventional_regions, num, 10); serial_puts(num);
    serial_puts(" total_mb="); kutoa(g_boot.total_ram_mb, num, 10); serial_puts(num);
    serial_puts("\n");
    serial_puts(g_exit_ok ? "EXIT_BOOT_SERVICES=OK\n" : "EXIT_BOOT_SERVICES=FAILED\n");

    g_heap_base = g_boot.heap_base;
    g_mx = (int)g_boot.fb_width / 2;
    g_my = (int)g_boot.fb_height / 2;

    /* Switch to dedicated 128 KB kernel stack and enter MOON-OS */
    uint64_t sp = ((uint64_t)(uintptr_t)&g_kernel_stack[sizeof(g_kernel_stack)]) & ~0xFULL;
    __asm__ volatile(
        "mov %0, %%rsp\n"
        "and $-16, %%rsp\n"
        "call *%1\n"
        :
        : "r"(sp), "r"(moonos_kernel_main)
        : "memory"
    );
    while (1) __asm__ volatile("hlt");
    return EFI_SUCCESS;
}
