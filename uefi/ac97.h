/* Bare-metal Intel AC97 PCI Audio Driver (real DMA Buffer Descriptor List).
 * Zero libc. Works with QEMU `-device AC97` and Intel ICH/ICH4 AC97 hardware.
 * Synthesized PCM waveforms, envelope, volume scaling, and RIFF/WAVE checks
 * are computed in freestanding Qasida (`uefi/qasida_audio.fg`).
 */
#ifndef MOONOS_AC97_H
#define MOONOS_AC97_H

#include <stdint.h>

extern long long q_wav_is_riff(long long b0, long long b1, long long b2, long long b3);
extern long long q_wav_is_wave(long long b0, long long b1, long long b2, long long b3);
extern long long q_wav_is_pcm(long long fmt);
extern long long q_wav_clamp16(long long s);
extern long long q_pcm_tri_sample(long long phase, long long period, long long amp);
extern long long q_pcm_env(long long idx, long long total, long long max_amp);
extern long long q_ac97_vol_reg(long long pct);
extern long long q_ac97_bdl_samples(long long nbytes);
extern long long q_audio_selftest(void);

static inline void ac97_outb(uint16_t port, uint8_t val) {
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline void ac97_outw(uint16_t port, uint16_t val) {
    __asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}
static inline void ac97_outl(uint16_t port, uint32_t val) {
    __asm__ volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t ac97_inb(uint16_t port) {
    uint8_t r;
    __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(port));
    return r;
}
static inline uint16_t ac97_inw(uint16_t port) {
    uint16_t r;
    __asm__ volatile("inw %1, %0" : "=a"(r) : "Nd"(port));
    return r;
}
static inline uint32_t ac97_inl(uint16_t port) {
    uint32_t r;
    __asm__ volatile("inl %1, %0" : "=a"(r) : "Nd"(port));
    return r;
}

typedef struct __attribute__((packed)) {
    uint32_t addr;
    uint16_t samples;
    uint16_t flags;
} Ac97BdlEntry;

/* NABM PCM Out channel register offsets (base + 0x10) */
#define AC97_PO_BDBAR 0x10
#define AC97_PO_CIV   0x14
#define AC97_PO_LVI   0x15
#define AC97_PO_SR    0x16
#define AC97_PO_PICB  0x18
#define AC97_PO_CR    0x1B
#define AC97_GLOB_CNT 0x2C
#define AC97_GLOB_STA 0x30

/* NAM Mixer register offsets */
#define AC97_NAM_RESET      0x00
#define AC97_NAM_MASTER_VOL 0x02
#define AC97_NAM_MONO_VOL   0x06
#define AC97_NAM_PCM_VOL    0x18
#define AC97_NAM_EXT_ID     0x28
#define AC97_NAM_EXT_CTRL   0x2A
#define AC97_NAM_PCM_RATE   0x2C

static int g_ac97_ready = 0;
static int g_ac97_vol = 80;
static uint32_t g_ac97_rate = 48000;
static uint32_t g_ac97_dma_runs = 0;
static uint64_t g_ac97_samples_played = 0;
static int g_ac97_last_civ = 0;
static Ac97BdlEntry *g_ac97_bdl = 0;
static int16_t *g_ac97_pcm = 0;
#define AC97_PCM_CAP_SAMPLES 24000  /* 24000 stereo frames = 48000 int16 = 96000 B = 0.50s @ 48 kHz */

static void ac97_set_volume(int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    g_ac97_vol = pct;
    if (!g_ac97_ready) return;
    uint16_t v = (uint16_t)q_ac97_vol_reg(pct);
    ac97_outw((uint16_t)(g_ac97_nam + AC97_NAM_MASTER_VOL), v);
    ac97_outw((uint16_t)(g_ac97_nam + AC97_NAM_PCM_VOL), v);
}

static int ac97_init(uint64_t dma_mem) {
    g_ac97_ready = 0;
    if (!g_has_ac97 || g_ac97_nam == 0 || g_ac97_nabm == 0) return -1;

    /* Enable PCI I/O Space (bit 0) + Bus Master DMA (bit 2) */
    uint32_t cmd = pci_read32(g_ac97_bus, g_ac97_dev, g_ac97_fn, 0x04);
    cmd |= 0x05U;
    pci_write32(g_ac97_bus, g_ac97_dev, g_ac97_fn, 0x04, cmd);

    /* Cold reset global controller, wait for primary codec ready (bit 8) */
    ac97_outl((uint16_t)(g_ac97_nabm + AC97_GLOB_CNT), 0x02U);
    for (volatile int i = 0; i < 200000; i++) {}
    ac97_outw((uint16_t)(g_ac97_nam + AC97_NAM_RESET), 0x0000);
    int codec_ok = 0;
    for (int i = 0; i < 500000; i++) {
        if (ac97_inl((uint16_t)(g_ac97_nabm + AC97_GLOB_STA)) & (1U << 8)) {
            codec_ok = 1;
            break;
        }
    }
    if (!codec_ok) return -2;

    /* Reset PCM Out channel */
    ac97_outb((uint16_t)(g_ac97_nabm + AC97_PO_CR), 0x02);
    for (int i = 0; i < 100000; i++) {
        if (!(ac97_inb((uint16_t)(g_ac97_nabm + AC97_PO_CR)) & 0x02)) break;
    }

    /* Enable Variable Rate Audio if supported, request 48000 Hz */
    uint16_t ext = ac97_inw((uint16_t)(g_ac97_nam + AC97_NAM_EXT_ID));
    if (ext & 1) {
        uint16_t ec = ac97_inw((uint16_t)(g_ac97_nam + AC97_NAM_EXT_CTRL));
        ac97_outw((uint16_t)(g_ac97_nam + AC97_NAM_EXT_CTRL), (uint16_t)(ec | 1));
        ac97_outw((uint16_t)(g_ac97_nam + AC97_NAM_PCM_RATE), 48000);
        uint16_t got = ac97_inw((uint16_t)(g_ac97_nam + AC97_NAM_PCM_RATE));
        g_ac97_rate = got ? (uint32_t)got : 48000;
    } else {
        g_ac97_rate = 48000;
    }

    /* Align BDL to 8 bytes (512 bytes total), PCM buffer right after (4096-aligned) */
    uint64_t bdl_addr = (dma_mem + 15ULL) & ~15ULL;
    uint64_t pcm_addr = (bdl_addr + 4096ULL) & ~4095ULL;
    g_ac97_bdl = (Ac97BdlEntry *)(uintptr_t)bdl_addr;
    g_ac97_pcm = (int16_t *)(uintptr_t)pcm_addr;
    for (int i = 0; i < 32; i++) {
        g_ac97_bdl[i].addr = 0;
        g_ac97_bdl[i].samples = 0;
        g_ac97_bdl[i].flags = 0;
    }

    g_ac97_ready = 1;
    ac97_set_volume(g_ac97_vol);
    return 0;
}

/* Stream `frames` stereo 16-bit PCM frames (2 * frames int16 samples) from g_ac97_pcm via AC97 DMA. */
static int ac97_kick_dma(uint32_t frames) {
    if (!g_ac97_ready || !g_ac97_bdl || !g_ac97_pcm || frames == 0) return -1;
    if (frames > AC97_PCM_CAP_SAMPLES) frames = AC97_PCM_CAP_SAMPLES;

    uint32_t total_u16 = frames * 2U; /* L + R 16-bit samples */
    /* Reset channel */
    ac97_outb((uint16_t)(g_ac97_nabm + AC97_PO_CR), 0x02);
    for (int i = 0; i < 100000; i++) {
        if (!(ac97_inb((uint16_t)(g_ac97_nabm + AC97_PO_CR)) & 0x02)) break;
    }
    /* Clear status bits (W1C) */
    ac97_outw((uint16_t)(g_ac97_nabm + AC97_PO_SR), 0x1C);

    /* Split across up to 8 BDL entries (max 4096 samples = 8192 bytes each for crisp CIV tracking) */
    uint32_t off = 0;
    int idx = 0;
    while (off < total_u16 && idx < 32) {
        uint32_t chunk = total_u16 - off;
        if (chunk > 8192U) chunk = 8192U;
        g_ac97_bdl[idx].addr = (uint32_t)(uintptr_t)(g_ac97_pcm + off);
        g_ac97_bdl[idx].samples = (uint16_t)chunk;
        g_ac97_bdl[idx].flags = (off + chunk >= total_u16) ? 0x8000U : 0x0000U; /* IOC on last */
        off += chunk;
        idx++;
    }
    int last_idx = idx - 1;
    ac97_outl((uint16_t)(g_ac97_nabm + AC97_PO_BDBAR), (uint32_t)(uintptr_t)g_ac97_bdl);
    ac97_outb((uint16_t)(g_ac97_nabm + AC97_PO_LVI), (uint8_t)last_idx);
    ac97_outb((uint16_t)(g_ac97_nabm + AC97_PO_CR), 0x01); /* RPBM = Run Bus Master */

    /* Wait for DMA completion (bounded by PIT ticks so OS never hangs) */
    uint64_t t0 = g_pit_ticks;
    uint64_t max_ticks = (uint64_t)((frames * 100U) / (g_ac97_rate ? g_ac97_rate : 48000U)) + 60ULL;
    while (g_pit_ticks - t0 < max_ticks) {
        uint16_t sr = ac97_inw((uint16_t)(g_ac97_nabm + AC97_PO_SR));
        g_ac97_last_civ = (int)ac97_inb((uint16_t)(g_ac97_nabm + AC97_PO_CIV));
        if ((sr & 0x01) || (sr & 0x04)) break; /* DCH (halted) or LVB (last valid buffer done) */
        for (volatile int d = 0; d < 2000; d++) {}
    }
    ac97_outb((uint16_t)(g_ac97_nabm + AC97_PO_CR), 0x00);
    ac97_outw((uint16_t)(g_ac97_nabm + AC97_PO_SR), 0x1C);
    g_ac97_dma_runs++;
    g_ac97_samples_played += (uint64_t)frames;
    return (int)frames;
}

/* Synthesize a triangle-wave tone with Qasida DSP + smooth envelope and play via AC97 DMA. */
static int ac97_beep(int freq_hz, int ms) {
    if (!g_ac97_ready) return -1;
    if (freq_hz < 80) freq_hz = 440;
    if (freq_hz > 8000) freq_hz = 8000;
    if (ms < 20) ms = 20;
    if (ms > 480) ms = 480;
    uint32_t frames = (g_ac97_rate * (uint32_t)ms) / 1000U;
    if (frames > AC97_PCM_CAP_SAMPLES) frames = AC97_PCM_CAP_SAMPLES;
    int period = (int)(g_ac97_rate / (uint32_t)freq_hz);
    if (period < 4) period = 4;
    for (uint32_t i = 0; i < frames; i++) {
        int env = (int)q_pcm_env((long long)i, (long long)frames, 18000);
        int16_t s = (int16_t)q_pcm_tri_sample((long long)i, (long long)period, (long long)env);
        g_ac97_pcm[i * 2] = s;
        g_ac97_pcm[i * 2 + 1] = s;
    }
    return ac97_kick_dma(frames);
}

/* Play a warm 3-note macOS-inspired startup chime (C5=523Hz, E5=659Hz, G5=784Hz) */
static int ac97_play_chime(void) {
    if (!g_ac97_ready) return -1;
    int n1 = ac97_beep(523, 140);
    int n2 = ac97_beep(659, 140);
    int n3 = ac97_beep(784, 240);
    return (n1 > 0 && n2 > 0 && n3 > 0) ? (n1 + n2 + n3) : -1;
}

/* Parse a real RIFF/WAVE PCM file (8/16-bit mono/stereo) and stream over AC97 DMA. */
static int ac97_play_wav(const uint8_t *buf, int len) {
    if (!g_ac97_ready || len < 44) return -1;
    if (!q_wav_is_riff(buf[0], buf[1], buf[2], buf[3]) ||
        !q_wav_is_wave(buf[8], buf[9], buf[10], buf[11])) return -2;

    int pos = 12;
    int fmt_ok = 0, channels = 1, bits = 16;
    uint32_t srate = 48000;
    const uint8_t *data_ptr = 0;
    int data_len = 0;

    while (pos + 8 <= len) {
        uint32_t csz = (uint32_t)buf[pos + 4] | ((uint32_t)buf[pos + 5] << 8) |
                       ((uint32_t)buf[pos + 6] << 16) | ((uint32_t)buf[pos + 7] << 24);
        int body = pos + 8;
        if (body + (int)csz > len) break;
        if (buf[pos] == 'f' && buf[pos + 1] == 'm' && buf[pos + 2] == 't' && buf[pos + 3] == ' ' && csz >= 16) {
            int afmt = (int)buf[body] | ((int)buf[body + 1] << 8);
            if (!q_wav_is_pcm(afmt)) return -3;
            channels = (int)buf[body + 2] | ((int)buf[body + 3] << 8);
            srate = (uint32_t)buf[body + 4] | ((uint32_t)buf[body + 5] << 8) |
                    ((uint32_t)buf[body + 6] << 16) | ((uint32_t)buf[body + 7] << 24);
            bits = (int)buf[body + 14] | ((int)buf[body + 15] << 8);
            fmt_ok = 1;
        } else if (buf[pos] == 'd' && buf[pos + 1] == 'a' && buf[pos + 2] == 't' && buf[pos + 3] == 'a') {
            data_ptr = buf + body;
            data_len = (int)csz;
            break;
        }
        pos = body + (int)csz + (csz & 1);
    }
    if (!fmt_ok || !data_ptr || data_len <= 0 || srate < 4000 || (channels != 1 && channels != 2) || (bits != 8 && bits != 16)) {
        return -4;
    }

    int bps = (bits / 8) * channels;
    int in_frames = data_len / bps;
    if (in_frames <= 0) return -5;
    uint32_t out_frames = (uint32_t)(((uint64_t)in_frames * g_ac97_rate) / srate);
    if (out_frames > AC97_PCM_CAP_SAMPLES) out_frames = AC97_PCM_CAP_SAMPLES;

    for (uint32_t i = 0; i < out_frames; i++) {
        uint32_t si = (uint32_t)(((uint64_t)i * srate) / g_ac97_rate);
        if (si >= (uint32_t)in_frames) si = (uint32_t)(in_frames - 1);
        const uint8_t *sp = data_ptr + si * (uint32_t)bps;
        int16_t l = 0, r = 0;
        if (bits == 16) {
            l = (int16_t)((uint16_t)sp[0] | ((uint16_t)sp[1] << 8));
            r = (channels == 2) ? (int16_t)((uint16_t)sp[2] | ((uint16_t)sp[3] << 8)) : l;
        } else {
            l = (int16_t)(((int)sp[0] - 128) * 256);
            r = (channels == 2) ? (int16_t)(((int)sp[1] - 128) * 256) : l;
        }
        g_ac97_pcm[i * 2] = l;
        g_ac97_pcm[i * 2 + 1] = r;
    }
    return ac97_kick_dma(out_frames);
}

#endif
