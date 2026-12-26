/* MOON-OS Freestanding Unix / Encoding / x86_64 MMU Utilities (zero libc) */
#ifndef MOONOS_UTILS_H
#define MOONOS_UTILS_H

#include <stdint.h>

static inline uint64_t read_cr0(void) {
    uint64_t v; __asm__ volatile("mov %%cr0, %0" : "=r"(v)); return v;
}
static inline uint64_t read_cr3(void) {
    uint64_t v; __asm__ volatile("mov %%cr3, %0" : "=r"(v)); return v;
}
static inline uint64_t read_cr4(void) {
    uint64_t v; __asm__ volatile("mov %%cr4, %0" : "=r"(v)); return v;
}
static inline uint64_t read_msr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static void util_rot13(const char *in, char *out, int max_len) {
    int i = 0;
    for (; in[i] && i < max_len - 1; i++) {
        char c = in[i];
        if (c >= 'a' && c <= 'z') c = (char)('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z') c = (char)('A' + (c - 'A' + 13) % 26);
        out[i] = c;
    }
    out[i] = 0;
}

static void util_atbash(const char *in, char *out, int max_len) {
    int i = 0;
    for (; in[i] && i < max_len - 1; i++) {
        char c = in[i];
        if (c >= 'a' && c <= 'z') c = (char)('z' - (c - 'a'));
        else if (c >= 'A' && c <= 'Z') c = (char)('Z' - (c - 'A'));
        out[i] = c;
    }
    out[i] = 0;
}

static void util_reverse(const char *in, char *out, int max_len) {
    int n = 0;
    while (in[n] && n < max_len - 1) n++;
    for (int i = 0; i < n; i++) out[i] = in[n - 1 - i];
    out[n] = 0;
}

static void util_binary(long long v, char *out, int max_len) {
    if (v <= 0) { out[0] = '0'; out[1] = 0; return; }
    char tmp[68];
    int p = 0;
    uint64_t u = (uint64_t)v;
    while (u > 0 && p < 64) { tmp[p++] = (u & 1ULL) ? '1' : '0'; u >>= 1; }
    int k = 0;
    while (p > 0 && k < max_len - 1) out[k++] = tmp[--p];
    out[k] = 0;
}

static void util_roman(long long v, char *out, int max_len) {
    static const int vals[13] = {1000,900,500,400,100,90,50,40,10,9,5,4,1};
    static const char *syms[13] = {"M","CM","D","CD","C","XC","L","XL","X","IX","V","IV","I"};
    if (v <= 0 || v > 3999) {
        const char *e = "range 1..3999";
        int i = 0; while (e[i] && i < max_len - 1) { out[i] = e[i]; i++; } out[i] = 0; return;
    }
    int p = 0;
    for (int i = 0; i < 13 && v > 0; i++) {
        while (v >= vals[i]) {
            const char *s = syms[i];
            for (int j = 0; s[j] && p < max_len - 1; j++) out[p++] = s[j];
            v -= vals[i];
        }
    }
    out[p] = 0;
}

static void util_base64(const char *in, char *out, int max_len) {
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int n = 0; while (in[n]) n++;
    int p = 0;
    for (int i = 0; i < n && p + 4 < max_len; i += 3) {
        uint32_t a = (uint8_t)in[i];
        uint32_t b = (i + 1 < n) ? (uint8_t)in[i + 1] : 0;
        uint32_t c = (i + 2 < n) ? (uint8_t)in[i + 2] : 0;
        uint32_t tri = (a << 16) | (b << 8) | c;
        out[p++] = T[(tri >> 18) & 0x3F];
        out[p++] = T[(tri >> 12) & 0x3F];
        out[p++] = (i + 1 < n) ? T[(tri >> 6) & 0x3F] : '=';
        out[p++] = (i + 2 < n) ? T[tri & 0x3F] : '=';
    }
    out[p] = 0;
}

static void util_morse(const char *in, char *out, int max_len) {
    static const char *ALPHA[26] = {
        ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---",
        "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-",
        "..-","...-",".--","-..-","-.--","--.."
    };
    static const char *DIG[10] = {
        "-----",".----","..---","...--","....-",".....","-....","--...","---..","----."
    };
    int p = 0;
    for (int i = 0; in[i] && p + 6 < max_len; i++) {
        char c = in[i];
        const char *m = 0;
        if (c >= 'a' && c <= 'z') m = ALPHA[c - 'a'];
        else if (c >= 'A' && c <= 'Z') m = ALPHA[c - 'A'];
        else if (c >= '0' && c <= '9') m = DIG[c - '0'];
        else if (c == ' ') { out[p++] = '/'; out[p++] = ' '; continue; }
        if (m) {
            for (int j = 0; m[j] && p < max_len - 1; j++) out[p++] = m[j];
            if (p < max_len - 1) out[p++] = ' ';
        }
    }
    if (p > 0 && out[p - 1] == ' ') p--;
    out[p] = 0;
}

static void util_basename(const char *in, char *out, int max_len) {
    int last = -1, n = 0;
    for (; in[n]; n++) if (in[n] == '/') last = n;
    const char *s = (last >= 0) ? (in + last + 1) : in;
    if (!*s && n > 0) s = "/";
    int i = 0; while (s[i] && i < max_len - 1) { out[i] = s[i]; i++; } out[i] = 0;
}

static void util_dirname(const char *in, char *out, int max_len) {
    int last = -1, n = 0;
    for (; in[n]; n++) if (in[n] == '/') last = n;
    if (last < 0) { out[0] = '.'; out[1] = 0; return; }
    if (last == 0) { out[0] = '/'; out[1] = 0; return; }
    int lim = last < max_len - 1 ? last : max_len - 1;
    for (int i = 0; i < lim; i++) out[i] = in[i];
    out[lim] = 0;
}

#endif
