/* MOON-OS Real RFC 8446 TLS 1.3 Client over Intel e1000e TCP/IP.
 * Uses 100% freestanding Qasida cryptography:
 *   - X25519 ECDHE key exchange      (uefi/bitchat.fg: q_x25519_pubkey, q_x25519)
 *   - ChaCha20-Poly1305 AEAD (0x1303)(uefi/bitchat.fg: q_aead_seal_big, q_aead_open_big)
 *   - SHA-256 transcript hashing     (uefi/security.fg: q_sha256)
 *   - HMAC-SHA256 / HKDF-SHA256      (uefi/security.fg: q_hmac_sha256, q_hkdf_extract, q_tls13_expand_label)
 *   - Record/suite validation        (uefi/qasida_net.fg: q_tls13_valid_ct, q_tls13_rec_len, q_tls13_is_chacha_suite)
 *
 * HONEST SECURITY NOTE:
 *   Performs REAL TLS 1.3 encrypted transport + verifies server Finished MAC +
 *   verifies RFC 8446 §4.4.3 CertificateVerify (ecdsa_secp256r1_sha256) in freestanding Qasida +
 *   verifies leaf X.509 ecdsa-with-SHA256 signature against P-256 intermediate CA when present.
 *   Full root CA trust store & RSA/P-384 chain verification are NOT yet embedded
 *   (reported openly as ROOT_CA=NONE in terminal & browser).
 */
#ifndef MOONOS_TLS13_H
#define MOONOS_TLS13_H

#include <stdint.h>

extern void q_aead_seal_big(long long key32, long long nonce12, long long aad, long long aad_len,
                            long long pt, long long ct, long long pt_len, long long tag16, long long ws);
extern long long q_aead_open_big(long long key32, long long nonce12, long long aad, long long aad_len,
                                 long long ct, long long pt, long long ct_len, long long tag16, long long ws);
extern long long q_tls13_valid_ct(long long ct);
extern long long q_tls13_rec_len(long long h3, long long h4);
extern long long q_tls13_is_chacha_suite(long long b0, long long b1);
extern long long q_p256_verify(long long qx32, long long qy32, long long h32, long long r32, long long s32, long long ws);
extern long long q_p256_selftest_curve(long long ws);

static uint8_t g_tls_aead_ws[19456] __attribute__((aligned(16)));
static uint8_t g_tls_p256_ws[4096] __attribute__((aligned(16)));
extern long long q_asn1_is_seq(long long tag);
extern long long q_asn1_is_set(long long tag);
extern long long q_x509_date_in_range(long long today, long long nb, long long na);
extern long long q_x509_parse_2d(long long d0, long long d1);

static uint8_t g_tls_kdf_ws[4096] __attribute__((aligned(16)));
static uint8_t g_tls_transcript[32768] __attribute__((aligned(4)));
static int g_tls_tr_len = 0;

static uint8_t g_tls_stream[32768] __attribute__((aligned(4)));
static int g_tls_st_len = 0;
static int g_tls_st_pos = 0;

static uint8_t g_tls_rec_ct[17000] __attribute__((aligned(16)));
static uint8_t g_tls_rec_pt[17000] __attribute__((aligned(16)));
static uint8_t g_tls_http_raw[16384] __attribute__((aligned(4)));
static int g_tls_http_raw_len = 0;

/* Live telemetry reported to Terminal & Browser */
static int g_tls_ok = 0;
static int g_tls_cert_bytes = 0;
static int g_tls_fin_verified = 0;
static int g_tls_dec_bytes = 0;
static int g_tls_host_match = 0;
static int g_tls_date_ok = 0;
static int g_tls_cert_nb = 0;
static int g_tls_cert_na = 0;
static int g_tls_leaf_has_p256 = 0;
static uint8_t g_tls_leaf_qx[32] __attribute__((aligned(4)));
static uint8_t g_tls_leaf_qy[32] __attribute__((aligned(4)));
static int g_tls_cv_ok = 0;      /* 1=P256_OK, 0=NON_P256/SKIPPED, -1=FAIL */
static int g_tls_ca_p256_ok = 0; /* 1=LEAF_CA_P256_OK, 0=NON_P256_CA, -1=FAIL */
static char g_tls_cert_cn[64];
static char g_tls_last_err[64];

static int der_read_tlv(const uint8_t *buf, int len, int *pos, uint8_t *tag, int *voff, int *vlen) {
    if (*pos + 2 > len) return -1;
    *tag = buf[(*pos)++];
    uint8_t lb = buf[(*pos)++];
    int l = 0;
    if ((lb & 0x80) == 0) {
        l = lb;
    } else {
        int nb = lb & 0x7F;
        if (nb <= 0 || nb > 3 || *pos + nb > len) return -2;
        for (int i = 0; i < nb; i++) l = (l << 8) | buf[(*pos)++];
    }
    if (*pos + l > len) return -3;
    *voff = *pos;
    *vlen = l;
    *pos += l;
    return 0;
}

static int der_parse_time(uint8_t tag, const uint8_t *v, int vlen) {
    if (tag == 0x17 && vlen >= 6) { /* UTCTime: YYMMDD... */
        int yy = (int)q_x509_parse_2d(v[0], v[1]);
        int mm = (int)q_x509_parse_2d(v[2], v[3]);
        int dd = (int)q_x509_parse_2d(v[4], v[5]);
        if (yy < 0 || mm < 1 || mm > 12 || dd < 1 || dd > 31) return 0;
        int yyyy = (yy < 50) ? (2000 + yy) : (1900 + yy);
        return yyyy * 10000 + mm * 100 + dd;
    }
    if (tag == 0x18 && vlen >= 8) { /* GeneralizedTime: YYYYMMDD... */
        int y1 = (int)q_x509_parse_2d(v[0], v[1]);
        int y2 = (int)q_x509_parse_2d(v[2], v[3]);
        int mm = (int)q_x509_parse_2d(v[4], v[5]);
        int dd = (int)q_x509_parse_2d(v[6], v[7]);
        if (y1 < 0 || y2 < 0 || mm < 1 || mm > 12 || dd < 1 || dd > 31) return 0;
        return (y1 * 100 + y2) * 10000 + mm * 100 + dd;
    }
    return 0;
}

static int x509_dns_match(const char *pat, int plen, const char *host) {
    int hlen = 0;
    while (host[hlen]) hlen++;
    if (plen >= 2 && pat[0] == '*' && pat[1] == '.') {
        /* Wildcard matches single subdomain label: *.example.com matches a.example.com */
        int sfx = plen - 1; /* ".example.com" */
        if (hlen <= sfx) return 0;
        int dot = hlen - sfx;
        for (int i = 0; i < dot; i++) if (host[i] == '.') return 0;
        for (int i = 0; i < sfx; i++) {
            char a = pat[1 + i], b = host[dot + i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) return 0;
        }
        return 1;
    }
    if (plen != hlen) return 0;
    for (int i = 0; i < plen; i++) {
        char a = pat[i], b = host[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
    }
    return 1;
}

/* Parse DER ECDSA signature SEQUENCE { INTEGER r, INTEGER s } into two 32-byte big-endian buffers */
static int der_parse_ecdsa_sig(const uint8_t *sig, int slen, uint8_t r32[32], uint8_t s32[32]) {
    int p = 0, vo = 0, vl = 0; uint8_t tag = 0;
    if (der_read_tlv(sig, slen, &p, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return -1;
    int end = vo + vl; p = vo;
    int ro = 0, rl = 0, so = 0, sl = 0; uint8_t rt = 0, st = 0;
    if (der_read_tlv(sig, end, &p, &rt, &ro, &rl) != 0 || rt != 0x02 || rl <= 0) return -1;
    if (der_read_tlv(sig, end, &p, &st, &so, &sl) != 0 || st != 0x02 || sl <= 0) return -1;
    while (rl > 0 && sig[ro] == 0) { ro++; rl--; }
    while (sl > 0 && sig[so] == 0) { so++; sl--; }
    if (rl > 32 || sl > 32 || rl <= 0 || sl <= 0) return -1;
    for (int i = 0; i < 32; i++) { r32[i] = 0; s32[i] = 0; }
    for (int i = 0; i < rl; i++) r32[32 - rl + i] = sig[ro + i];
    for (int i = 0; i < sl; i++) s32[32 - sl + i] = sig[so + i];
    return 0;
}

/* Extract uncompressed P-256 pubkey (Qx, Qy) from an X.509 SubjectPublicKeyInfo value */
static int der_extract_p256_spki(const uint8_t *der, int spki_off, int spki_len, uint8_t qx[32], uint8_t qy[32]) {
    int p = spki_off, end = spki_off + spki_len, ao = 0, al = 0, ko = 0, kl = 0;
    uint8_t at = 0, kt = 0;
    if (der_read_tlv(der, end, &p, &at, &ao, &al) != 0 || !q_asn1_is_seq(at)) return 0;
    /* AlgorithmIdentifier: id-ecPublicKey (2A 86 48 CE 3D 02 01) + prime256v1 (2A 86 48 CE 3D 03 01 07) */
    int ap = ao, aend = ao + al, oo = 0, ol = 0; uint8_t ot = 0;
    static const uint8_t oid_ec[7] = { 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01 };
    static const uint8_t oid_p256[8] = { 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07 };
    if (der_read_tlv(der, aend, &ap, &ot, &oo, &ol) != 0 || ot != 0x06 || ol != 7) return 0;
    for (int i = 0; i < 7; i++) if (der[oo + i] != oid_ec[i]) return 0;
    if (der_read_tlv(der, aend, &ap, &ot, &oo, &ol) != 0 || ot != 0x06 || ol != 8) return 0;
    for (int i = 0; i < 8; i++) if (der[oo + i] != oid_p256[i]) return 0;
    /* subjectPublicKey BIT STRING: 0x00 unused-bits, 0x04 uncompressed, 32B Qx, 32B Qy */
    if (der_read_tlv(der, end, &p, &kt, &ko, &kl) != 0 || kt != 0x03 || kl != 66) return 0;
    if (der[ko] != 0x00 || der[ko + 1] != 0x04) return 0;
    for (int i = 0; i < 32; i++) { qx[i] = der[ko + 2 + i]; qy[i] = der[ko + 34 + i]; }
    return 1;
}

/* Check AlgorithmIdentifier is ecdsa-with-SHA256 (1.2.840.10045.4.3.2) */
static int der_is_ecdsa_sha256_alg(const uint8_t *der, int aoff, int alen) {
    static const uint8_t oid[8] = { 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02 };
    int p = aoff, end = aoff + alen, oo = 0, ol = 0; uint8_t ot = 0;
    if (der_read_tlv(der, end, &p, &ot, &oo, &ol) != 0 || ot != 0x06 || ol != 8) return 0;
    for (int i = 0; i < 8; i++) if (der[oo + i] != oid[i]) return 0;
    return 1;
}

/* Extract P-256 SPKI from any DER X.509 certificate */
static int der_cert_get_p256_pub(const uint8_t *der, int der_len, uint8_t qx[32], uint8_t qy[32]) {
    int cp = 0, vo = 0, vl = 0; uint8_t tag = 0;
    if (der_read_tlv(der, der_len, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return 0;
    int cert_end = vo + vl; cp = vo;
    if (der_read_tlv(der, cert_end, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return 0;
    int tbs_end = vo + vl; cp = vo;
    if (cp < tbs_end && der[cp] == 0xA0) { if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return 0; }
    for (int skip = 0; skip < 5; skip++) { if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return 0; }
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return 0;
    return der_extract_p256_spki(der, vo, vl, qx, qy);
}

/* Parse REAL ASN.1/DER X.509 leaf certificate + optional P-256 intermediate signature check */
static void tls_parse_x509_cert_msg(const uint8_t *msg, int mlen, const char *host) {
    g_tls_cert_cn[0] = 0;
    g_tls_cert_nb = 0;
    g_tls_cert_na = 0;
    g_tls_host_match = 0;
    g_tls_date_ok = 0;
    g_tls_leaf_has_p256 = 0;
    g_tls_ca_p256_ok = 0;
    if (mlen < 8) return;
    int p = 0;
    int ctx_len = msg[p++];
    p += ctx_len;
    if (p + 6 > mlen) return;
    int list_len = (msg[p] << 16) | (msg[p + 1] << 8) | msg[p + 2]; p += 3;
    int list_end = p + list_len;
    if (list_end > mlen) list_end = mlen;
    if (p + 3 > list_end || list_len < 3) return;
    int der_len = (msg[p] << 16) | (msg[p + 1] << 8) | msg[p + 2]; p += 3;
    if (p + der_len > list_end || der_len < 32) return;
    const uint8_t *der = msg + p;
    int next_entry = p + der_len;

    int cp = 0, vo = 0, vl = 0; uint8_t tag = 0;
    if (der_read_tlv(der, der_len, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return;
    int cert_end = vo + vl; cp = vo;
    /* TBSCertificate (remember full DER TLV slice for X.509 signature check!) */
    int tbs_start = cp;
    if (der_read_tlv(der, cert_end, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return;
    int tbs_full_len = cp - tbs_start;
    int tbs_end = vo + vl;
    int after_tbs = cp;
    cp = vo;
    /* Optional [0] version */
    if (cp < tbs_end && der[cp] == 0xA0) {
        if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return;
    }
    /* serialNumber, signature */
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return;
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return;
    /* issuer */
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return;
    /* validity SEQUENCE { notBefore, notAfter } */
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return;
    int vp = vo, vend = vo + vl, tvo = 0, tvl = 0; uint8_t ttag = 0;
    if (der_read_tlv(der, vend, &vp, &ttag, &tvo, &tvl) == 0) g_tls_cert_nb = der_parse_time(ttag, der + tvo, tvl);
    if (der_read_tlv(der, vend, &vp, &ttag, &tvo, &tvl) == 0) g_tls_cert_na = der_parse_time(ttag, der + tvo, tvl);
    int today = (int)(g_boot.year * 10000 + g_boot.month * 100 + g_boot.day);
    g_tls_date_ok = (int)q_x509_date_in_range(today, g_tls_cert_nb, g_tls_cert_na);

    /* subject Name: walk SET -> SEQ { OID 2.5.4.3 (CN), string } */
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0 || !q_asn1_is_seq(tag)) return;
    int sp = vo, send = vo + vl;
    while (sp < send) {
        int ro = 0, rl = 0; uint8_t rtag = 0;
        if (der_read_tlv(der, send, &sp, &rtag, &ro, &rl) != 0 || !q_asn1_is_set(rtag)) break;
        int ap = ro, aend = ro + rl, so = 0, sl = 0; uint8_t stag = 0;
        if (der_read_tlv(der, aend, &ap, &stag, &so, &sl) == 0 && q_asn1_is_seq(stag)) {
            int op = so, oend = so + sl, oo = 0, ol = 0, co = 0, cl = 0; uint8_t otag = 0, ctag = 0;
            if (der_read_tlv(der, oend, &op, &otag, &oo, &ol) == 0 && otag == 0x06 && ol == 3 &&
                der[oo] == 0x55 && der[oo + 1] == 0x04 && der[oo + 2] == 0x03) {
                if (der_read_tlv(der, oend, &op, &ctag, &co, &cl) == 0 && cl > 0) {
                    int ncopy = cl < 62 ? cl : 62;
                    for (int k = 0; k < ncopy; k++) g_tls_cert_cn[k] = (char)der[co + k];
                    g_tls_cert_cn[ncopy] = 0;
                    if (x509_dns_match((const char *)(der + co), cl, host)) g_tls_host_match = 1;
                }
            }
        }
    }
    /* subjectPublicKeyInfo -> extract leaf EC P-256 (Qx, Qy) for TLS 1.3 CertificateVerify! */
    if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) return;
    if (q_asn1_is_seq(tag)) {
        g_tls_leaf_has_p256 = der_extract_p256_spki(der, vo, vl, g_tls_leaf_qx, g_tls_leaf_qy);
    }
    /* Optional [3] extensions -> scan for SAN OID 2.5.29.17 (55 1d 11) */
    while (cp < tbs_end) {
        if (der_read_tlv(der, tbs_end, &cp, &tag, &vo, &vl) != 0) break;
        if (tag == 0xA3) {
            int ep = vo, eend = vo + vl, eo = 0, el = 0; uint8_t etag = 0;
            if (der_read_tlv(der, eend, &ep, &etag, &eo, &el) != 0 || !q_asn1_is_seq(etag)) break;
            int xp = eo, xend = eo + el;
            while (xp < xend) {
                int io = 0, il = 0; uint8_t itag = 0;
                if (der_read_tlv(der, xend, &xp, &itag, &io, &il) != 0 || !q_asn1_is_seq(itag)) break;
                int qp = io, qend = io + il, oo = 0, ol = 0; uint8_t otag = 0;
                if (der_read_tlv(der, qend, &qp, &otag, &oo, &ol) == 0 && otag == 0x06 && ol == 3 &&
                    der[oo] == 0x55 && der[oo + 1] == 0x1D && der[oo + 2] == 0x11) {
                    int xo = 0, xl = 0; uint8_t xtag = 0;
                    while (qp < qend) {
                        if (der_read_tlv(der, qend, &qp, &xtag, &xo, &xl) != 0) break;
                        if (xtag == 0x04) {
                            int gp = xo, gend = xo + xl, go = 0, gl = 0; uint8_t gtag = 0;
                            if (der_read_tlv(der, gend, &gp, &gtag, &go, &gl) == 0 && q_asn1_is_seq(gtag)) {
                                int np = go, nend = go + gl, no = 0, nl = 0; uint8_t ntag = 0;
                                while (np < nend) {
                                    if (der_read_tlv(der, nend, &np, &ntag, &no, &nl) != 0) break;
                                    if (ntag == 0x82 && nl > 0) {
                                        if (x509_dns_match((const char *)(der + no), nl, host)) {
                                            g_tls_host_match = 1;
                                        }
                                    }
                                }
                            }
                            break;
                        }
                    }
                }
            }
        }
    }

    /* Check leaf cert's outer signatureAlgorithm + signatureValue against intermediate CA if P-256! */
    int sp_out = after_tbs, alg_o = 0, alg_l = 0, sv_o = 0, sv_l = 0;
    uint8_t alg_t = 0, sv_t = 0;
    if (der_read_tlv(der, cert_end, &sp_out, &alg_t, &alg_o, &alg_l) == 0 && q_asn1_is_seq(alg_t) &&
        der_is_ecdsa_sha256_alg(der, alg_o, alg_l) &&
        der_read_tlv(der, cert_end, &sp_out, &sv_t, &sv_o, &sv_l) == 0 && sv_t == 0x03 && sv_l > 8 && der[sv_o] == 0x00) {
        /* Skip TLS 1.3 cert extensions (u16 length) after leaf cert */
        if (next_entry + 2 <= list_end) {
            int ext_l = (msg[next_entry] << 8) | msg[next_entry + 1];
            next_entry += 2 + ext_l;
            if (next_entry + 3 <= list_end) {
                int ca_len = (msg[next_entry] << 16) | (msg[next_entry + 1] << 8) | msg[next_entry + 2];
                next_entry += 3;
                if (next_entry + ca_len <= list_end && ca_len > 32) {
                    static uint8_t ca_qx[32] __attribute__((aligned(4)));
                    static uint8_t ca_qy[32] __attribute__((aligned(4)));
                    static uint8_t l_h[32] __attribute__((aligned(4)));
                    static uint8_t l_r[32] __attribute__((aligned(4)));
                    static uint8_t l_s[32] __attribute__((aligned(4)));
                    if (der_cert_get_p256_pub(msg + next_entry, ca_len, ca_qx, ca_qy) &&
                        der_parse_ecdsa_sig(der + sv_o + 1, sv_l - 1, l_r, l_s) == 0) {
                        q_sha256((long long)(uintptr_t)(der + tbs_start), tbs_full_len,
                                 (long long)(uintptr_t)l_h, (long long)(uintptr_t)g_tls_kdf_ws);
                        int ok = (int)q_p256_verify((long long)(uintptr_t)ca_qx, (long long)(uintptr_t)ca_qy,
                                                    (long long)(uintptr_t)l_h, (long long)(uintptr_t)l_r,
                                                    (long long)(uintptr_t)l_s, (long long)(uintptr_t)g_tls_p256_ws);
                        g_tls_ca_p256_ok = ok ? 1 : -1;
                    }
                }
            }
        }
    }
}

static uint64_t tls_rdtsc(void) {
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static void tls_rand32(uint8_t out[32], uint32_t tag) {
    static uint32_t ctr = 1;
    uint8_t seed[32] __attribute__((aligned(4)));
    uint64_t t = tls_rdtsc() ^ (g_pit_ticks * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)tag << 32) ^ (ctr++);
    for (int i = 0; i < 4; i++) {
        t = t * 6364136223846793005ULL + 1442695040888963407ULL;
        for (int b = 0; b < 8; b++) seed[i * 8 + b] = (uint8_t)(t >> (b * 8));
    }
    q_sha256((long long)(uintptr_t)seed, 32, (long long)(uintptr_t)out, (long long)(uintptr_t)g_tls_kdf_ws);
}

static void tls_make_nonce(const uint8_t iv[12], uint64_t seq, uint8_t out[12]) {
    for (int i = 0; i < 12; i++) out[i] = iv[i];
    for (int i = 0; i < 8; i++) out[11 - i] ^= (uint8_t)(seq >> (i * 8));
}

static void tls_derive_key_iv(const uint8_t secret[32], uint8_t key[32], uint8_t iv[12]) {
    static uint8_t l_key[4] __attribute__((aligned(4))) = { 'k', 'e', 'y', 0 };
    static uint8_t l_iv[4] __attribute__((aligned(4)))  = { 'i', 'v', 0, 0 };
    static uint8_t empty[4] __attribute__((aligned(4))) = { 0, 0, 0, 0 };
    q_tls13_expand_label((int64_t)(uintptr_t)secret, (int64_t)(uintptr_t)l_key, 3,
                         (int64_t)(uintptr_t)empty, 0, (int64_t)(uintptr_t)key, 32,
                         (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_tls13_expand_label((int64_t)(uintptr_t)secret, (int64_t)(uintptr_t)l_iv, 2,
                         (int64_t)(uintptr_t)empty, 0, (int64_t)(uintptr_t)iv, 12,
                         (int64_t)(uintptr_t)g_tls_kdf_ws);
}

static void tls_tr_append(const uint8_t *data, int len) {
    for (int i = 0; i < len && g_tls_tr_len < (int)sizeof(g_tls_transcript); i++) {
        g_tls_transcript[g_tls_tr_len++] = data[i];
    }
}

static void tls_tr_hash(uint8_t out32[32]) {
    q_sha256((long long)(uintptr_t)g_tls_transcript, g_tls_tr_len,
             (long long)(uintptr_t)out32, (long long)(uintptr_t)g_tls_kdf_ws);
}

static void tls_set_err(const char *msg) {
    int i = 0;
    while (msg[i] && i < 62) { g_tls_last_err[i] = msg[i]; i++; }
    g_tls_last_err[i] = 0;
}

typedef struct {
    uint8_t dst_ip[4];
    uint16_t sport;
    uint16_t dport;
    uint32_t seq;
    uint32_t ack;
    int closed;
} TlsTcpConn;

/* Pump RX frames into g_tls_stream with strict in-order seq/ack handling. */
static int tls_tcp_pump(TlsTcpConn *c, int max_loops) {
    static uint8_t rx[1600];
    int got = 0;
    for (int t = 0; t < max_loops; t++) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n < 54) {
            if (got > 0 && t > 60000) break;
            continue;
        }
        if (rx[12] != 0x08 || rx[13] != 0x00 || rx[23] != 6) continue;
        uint8_t ihl = (uint8_t)((rx[14] & 0x0F) * 4);
        uint16_t ip_tot = (uint16_t)((rx[16] << 8) | rx[17]);
        uint8_t *tcp = rx + 14 + ihl;
        uint16_t r_sport = (uint16_t)((tcp[0] << 8) | tcp[1]);
        uint16_t r_dport = (uint16_t)((tcp[2] << 8) | tcp[3]);
        if (r_sport != c->dport || r_dport != c->sport) continue;
        uint32_t r_seq = ((uint32_t)tcp[4] << 24) | ((uint32_t)tcp[5] << 16) |
                         ((uint32_t)tcp[6] << 8) | tcp[7];
        uint8_t thl = (uint8_t)(((tcp[12] >> 4) & 0x0F) * 4);
        uint8_t flags = tcp[13];
        int dlen = (int)ip_tot - (int)ihl - (int)thl;
        if (dlen > 0) {
            if (r_seq == c->ack) {
                /* Compact stream buffer if nearly full */
                if (g_tls_st_len + dlen >= (int)sizeof(g_tls_stream)) {
                    int rem = g_tls_st_len - g_tls_st_pos;
                    if (g_tls_st_pos > 0 && rem >= 0) {
                        for (int k = 0; k < rem; k++) g_tls_stream[k] = g_tls_stream[g_tls_st_pos + k];
                        g_tls_st_len = rem;
                        g_tls_st_pos = 0;
                    }
                }
                if (g_tls_st_len + dlen < (int)sizeof(g_tls_stream)) {
                    uint8_t *data = tcp + thl;
                    for (int i = 0; i < dlen; i++) g_tls_stream[g_tls_st_len++] = data[i];
                    c->ack += (uint32_t)dlen;
                    got += dlen;
                }
            }
            /* Re-ACK current contiguous sequence (handles duplicates & advances window) */
            tcp_send_seg(c->dst_ip, c->sport, c->dport, c->seq, c->ack, TCP_FLAG_ACK, 0, 0);
        }
        if (flags & TCP_FLAG_FIN) {
            if (r_seq + (uint32_t)(dlen > 0 ? dlen : 0) == c->ack) {
                c->ack++;
                tcp_send_seg(c->dst_ip, c->sport, c->dport, c->seq, c->ack, TCP_FLAG_FIN | TCP_FLAG_ACK, 0, 0);
            }
            c->closed = 1;
            break;
        }
        if (flags & TCP_FLAG_RST) { c->closed = 1; break; }
    }
    return got;
}

/* Read one complete TLS record from g_tls_stream (pumping TCP as needed). */
static int tls_read_record(TlsTcpConn *c, uint8_t *out_ct, uint8_t hdr5[5], uint8_t *payload, int max_pay) {
    for (int tries = 0; tries < 24; tries++) {
        int avail = g_tls_st_len - g_tls_st_pos;
        if (avail >= 5) {
            uint8_t *h = g_tls_stream + g_tls_st_pos;
            int ct = h[0];
            int rlen = (int)q_tls13_rec_len(h[3], h[4]);
            if (!q_tls13_valid_ct(ct) || rlen < 0 || rlen > max_pay) {
                tls_set_err("BAD TLS RECORD HDR");
                return -1;
            }
            if (avail >= 5 + rlen) {
                *out_ct = (uint8_t)ct;
                for (int i = 0; i < 5; i++) hdr5[i] = h[i];
                for (int i = 0; i < rlen; i++) payload[i] = h[5 + i];
                g_tls_st_pos += 5 + rlen;
                return rlen;
            }
        }
        if (c->closed) return -2;
        tls_tcp_pump(c, 500000);
    }
    return -3;
}

static int tls_send_encrypted(TlsTcpConn *c, const uint8_t key[32], const uint8_t iv[12], uint64_t *seq,
                              const uint8_t *data, int dlen, uint8_t inner_ct) {
    if (dlen > 900) return -1;
    static uint8_t pt[920] __attribute__((aligned(16)));
    static uint8_t ct[940] __attribute__((aligned(16)));
    static uint8_t rec[960] __attribute__((aligned(16)));
    static uint8_t nonce[12] __attribute__((aligned(4)));
    static uint8_t tag[16] __attribute__((aligned(4)));

    for (int i = 0; i < dlen; i++) pt[i] = data[i];
    pt[dlen] = inner_ct;
    int inner_len = dlen + 1;
    int rec_len = inner_len + 16;

    rec[0] = 0x17; rec[1] = 0x03; rec[2] = 0x03;
    rec[3] = (uint8_t)(rec_len >> 8);
    rec[4] = (uint8_t)(rec_len & 0xFF);

    tls_make_nonce(iv, *seq, nonce);
    q_aead_seal_big((int64_t)(uintptr_t)key, (int64_t)(uintptr_t)nonce,
                    (int64_t)(uintptr_t)rec, 5,
                    (int64_t)(uintptr_t)pt, (int64_t)(uintptr_t)ct, inner_len,
                    (int64_t)(uintptr_t)tag, (int64_t)(uintptr_t)g_tls_aead_ws);
    for (int i = 0; i < inner_len; i++) rec[5 + i] = ct[i];
    for (int i = 0; i < 16; i++) rec[5 + inner_len + i] = tag[i];
    (*seq)++;

    int total = 5 + rec_len;
    int r = tcp_send_seg(c->dst_ip, c->sport, c->dport, c->seq, c->ack, TCP_FLAG_PSH | TCP_FLAG_ACK, rec, (uint16_t)total);
    if (r == 0) c->seq += (uint32_t)total;
    return r;
}

static int tls_build_client_hello(const char *host, const uint8_t cli_pub[32], uint8_t *out, int *out_hs_off, int *out_hs_len) {
    static uint8_t rnd[32] __attribute__((aligned(4)));
    static uint8_t sid[32] __attribute__((aligned(4)));
    tls_rand32(rnd, 0xC11E);
    tls_rand32(sid, 0x51D0);

    int hlen = 0;
    while (host[hlen] && hlen < 96) hlen++;

    int p = 5; /* reserve 5-byte TLS record header */
    *out_hs_off = p;
    out[p++] = 0x01; /* Handshake: ClientHello */
    int len_pos = p; p += 3; /* reserve 3-byte handshake length */

    out[p++] = 0x03; out[p++] = 0x03; /* legacy_version = TLS 1.2 */
    for (int i = 0; i < 32; i++) out[p++] = rnd[i];
    out[p++] = 32; /* legacy_session_id len */
    for (int i = 0; i < 32; i++) out[p++] = sid[i];

    /* cipher_suites: TLS_CHACHA20_POLY1305_SHA256 (0x1303) */
    out[p++] = 0x00; out[p++] = 0x02;
    out[p++] = 0x13; out[p++] = 0x03;

    /* legacy_compression_methods: null */
    out[p++] = 0x01; out[p++] = 0x00;

    int ext_len_pos = p; p += 2;

    /* 1. server_name (SNI = 0x0000) */
    out[p++] = 0x00; out[p++] = 0x00;
    int sni_ext = hlen + 5;
    out[p++] = (uint8_t)(sni_ext >> 8); out[p++] = (uint8_t)(sni_ext & 0xFF);
    int sni_lst = hlen + 3;
    out[p++] = (uint8_t)(sni_lst >> 8); out[p++] = (uint8_t)(sni_lst & 0xFF);
    out[p++] = 0x00; /* host_name */
    out[p++] = (uint8_t)(hlen >> 8); out[p++] = (uint8_t)(hlen & 0xFF);
    for (int i = 0; i < hlen; i++) out[p++] = (uint8_t)host[i];

    /* 2. supported_groups (0x000a): x25519 (0x001d) */
    out[p++] = 0x00; out[p++] = 0x0a; out[p++] = 0x00; out[p++] = 0x04;
    out[p++] = 0x00; out[p++] = 0x02; out[p++] = 0x00; out[p++] = 0x1d;

    /* 3. signature_algorithms (0x000d) */
    out[p++] = 0x00; out[p++] = 0x0d; out[p++] = 0x00; out[p++] = 0x0c;
    out[p++] = 0x00; out[p++] = 0x0a;
    out[p++] = 0x04; out[p++] = 0x03; /* ecdsa_secp256r1_sha256 */
    out[p++] = 0x08; out[p++] = 0x04; /* rsa_pss_rsae_sha256 */
    out[p++] = 0x08; out[p++] = 0x07; /* ed25519 */
    out[p++] = 0x04; out[p++] = 0x01; /* rsa_pkcs1_sha256 */
    out[p++] = 0x05; out[p++] = 0x03; /* ecdsa_secp384r1_sha384 */

    /* 4. supported_versions (0x002b): TLS 1.3 (0x0304) */
    out[p++] = 0x00; out[p++] = 0x2b; out[p++] = 0x00; out[p++] = 0x03;
    out[p++] = 0x02; out[p++] = 0x03; out[p++] = 0x04;

    /* 5. psk_key_exchange_modes (0x002d): psk_dhe_ke (1) */
    out[p++] = 0x00; out[p++] = 0x2d; out[p++] = 0x00; out[p++] = 0x02;
    out[p++] = 0x01; out[p++] = 0x01;

    /* 6. key_share (0x0033): x25519 (0x001d), 32-byte pubkey */
    out[p++] = 0x00; out[p++] = 0x33; out[p++] = 0x00; out[p++] = 0x26;
    out[p++] = 0x00; out[p++] = 0x24;
    out[p++] = 0x00; out[p++] = 0x1d; out[p++] = 0x00; out[p++] = 0x20;
    for (int i = 0; i < 32; i++) out[p++] = cli_pub[i];

    int ext_len = p - (ext_len_pos + 2);
    out[ext_len_pos] = (uint8_t)(ext_len >> 8);
    out[ext_len_pos + 1] = (uint8_t)(ext_len & 0xFF);

    int hs_body = p - (len_pos + 3);
    out[len_pos] = (uint8_t)(hs_body >> 16);
    out[len_pos + 1] = (uint8_t)(hs_body >> 8);
    out[len_pos + 2] = (uint8_t)(hs_body & 0xFF);

    int rec_len = p - 5;
    out[0] = 0x16; out[1] = 0x03; out[2] = 0x01;
    out[3] = (uint8_t)(rec_len >> 8); out[4] = (uint8_t)(rec_len & 0xFF);
    *out_hs_len = rec_len;
    return p;
}

static int tls_parse_server_hello(const uint8_t *hs, int len, uint8_t srv_pub[32]) {
    if (len < 38 || hs[0] != 0x02) return -1;
    int p = 4; /* skip type + 3B len */
    p += 2 + 32; /* legacy_version + random */
    if (p >= len) return -2;
    int sid_len = hs[p++];
    p += sid_len;
    if (p + 3 > len) return -3;
    if (!q_tls13_is_chacha_suite(hs[p], hs[p + 1])) return -4;
    p += 2;
    p += 1; /* legacy_compression_method */
    if (p + 2 > len) return -5;
    int ext_tot = (hs[p] << 8) | hs[p + 1];
    p += 2;
    int ext_end = p + ext_tot;
    if (ext_end > len) ext_end = len;
    int got_v13 = 0, got_ks = 0;
    while (p + 4 <= ext_end) {
        int et = (hs[p] << 8) | hs[p + 1];
        int el = (hs[p + 2] << 8) | hs[p + 3];
        p += 4;
        if (p + el > ext_end) break;
        if (et == 0x002b && el == 2 && hs[p] == 0x03 && hs[p + 1] == 0x04) {
            got_v13 = 1;
        } else if (et == 0x0033 && el >= 36) {
            int grp = (hs[p] << 8) | hs[p + 1];
            int klen = (hs[p + 2] << 8) | hs[p + 3];
            if (grp == 0x001d && klen == 32 && p + 4 + 32 <= ext_end) {
                for (int i = 0; i < 32; i++) srv_pub[i] = hs[p + 4 + i];
                got_ks = 1;
            }
        }
        p += el;
    }
    if (!got_v13) return -6;
    if (!got_ks) return -7;
    return 0;
}

/* Full REAL RFC 8446 TLS 1.3 HTTPS GET over port 443! */
static int tls13_https_get(const uint8_t dst_ip[4], const char *host, const char *path) {
    g_tls_ok = 0;
    g_tls_cert_bytes = 0;
    g_tls_fin_verified = 0;
    g_tls_dec_bytes = 0;
    g_tls_tr_len = 0;
    g_tls_st_len = 0;
    g_tls_st_pos = 0;
    g_tls_http_raw_len = 0;
    g_http_ok = 0;
    g_http_bytes = 0;
    g_http_body[0] = 0;
    tls_set_err("OK");

    if (!g_nic_ready) { tls_set_err("NIC NOT READY"); return -1; }
    if (!g_arp_resolved) {
        if (net_resolve_arp(g_gw_ip) != 0) { tls_set_err("ARP FAILED"); return -2; }
    }

    TlsTcpConn conn;
    for (int i = 0; i < 4; i++) conn.dst_ip[i] = dst_ip[i];
    conn.sport = g_tcp_sport++;
    if (g_tcp_sport > 60000) g_tcp_sport = 49152;
    conn.dport = 443;
    conn.seq = 0x20003000U + (uint32_t)conn.sport;
    conn.ack = 0;
    conn.closed = 0;

    /* 1. TCP 3-way handshake to port 443 */
    if (tcp_send_seg(conn.dst_ip, conn.sport, 443, conn.seq, 0, TCP_FLAG_SYN, 0, 0) != 0) {
        tls_set_err("TX SYN FAILED"); return -3;
    }
    conn.seq++;
    static uint8_t rx[1600];
    int synack = 0;
    for (int t = 0; t < 4000000; t++) {
        int n = net_rx_frame(rx, sizeof(rx));
        if (n < 54) continue;
        if (rx[12] != 0x08 || rx[13] != 0x00 || rx[23] != 6) continue;
        uint8_t ihl = (uint8_t)((rx[14] & 0x0F) * 4);
        uint8_t *tcp = rx + 14 + ihl;
        if (((tcp[0] << 8) | tcp[1]) == 443 && ((tcp[2] << 8) | tcp[3]) == conn.sport) {
            uint8_t flags = tcp[13];
            if ((flags & (TCP_FLAG_SYN | TCP_FLAG_ACK)) == (TCP_FLAG_SYN | TCP_FLAG_ACK)) {
                conn.ack = (((uint32_t)tcp[4] << 24) | ((uint32_t)tcp[5] << 16) |
                            ((uint32_t)tcp[6] << 8) | tcp[7]) + 1;
                synack = 1;
                break;
            }
            if (flags & TCP_FLAG_RST) { tls_set_err("TCP RST ON 443"); return -4; }
        }
    }
    if (!synack) { tls_set_err("TCP 443 TIMEOUT"); return -5; }
    tcp_send_seg(conn.dst_ip, conn.sport, 443, conn.seq, conn.ack, TCP_FLAG_ACK, 0, 0);

    /* 2. Generate ephemeral X25519 keypair + send TLS 1.3 ClientHello */
    static uint8_t cli_priv[32] __attribute__((aligned(4)));
    static uint8_t cli_pub[32] __attribute__((aligned(4)));
    static uint8_t srv_pub[32] __attribute__((aligned(4)));
    static uint8_t shared[32] __attribute__((aligned(4)));
    tls_rand32(cli_priv, 0xE255);
    q_x25519_pubkey((long long)(uintptr_t)cli_pub, (long long)(uintptr_t)cli_priv, (long long)(uintptr_t)g_bc_ws);

    static uint8_t ch_rec[512] __attribute__((aligned(4)));
    int ch_hs_off = 0, ch_hs_len = 0;
    int ch_tot = tls_build_client_hello(host, cli_pub, ch_rec, &ch_hs_off, &ch_hs_len);
    tls_tr_append(ch_rec + ch_hs_off, ch_hs_len);

    if (tcp_send_seg(conn.dst_ip, conn.sport, 443, conn.seq, conn.ack, TCP_FLAG_PSH | TCP_FLAG_ACK, ch_rec, (uint16_t)ch_tot) != 0) {
        tls_set_err("TX CLIENTHELLO FAIL"); return -6;
    }
    conn.seq += (uint32_t)ch_tot;

    /* 3. Receive ServerHello */
    uint8_t rct = 0, hdr5[5];
    int rlen = tls_read_record(&conn, &rct, hdr5, g_tls_rec_ct, sizeof(g_tls_rec_ct));
    if (rlen <= 0 || rct != 0x16) { tls_set_err("NO SERVERHELLO"); return -7; }
    int sh_rc = tls_parse_server_hello(g_tls_rec_ct, rlen, srv_pub);
    if (sh_rc != 0) {
        if (sh_rc == -4) tls_set_err("SUITE NOT 0x1303");
        else if (sh_rc == -6) tls_set_err("NOT TLS 1.3");
        else if (sh_rc == -7) tls_set_err("NO X25519 SHARE");
        else tls_set_err("BAD SERVERHELLO");
        return -8;
    }
    tls_tr_append(g_tls_rec_ct, rlen);

    /* 4. Real X25519 ECDHE + RFC 8446 §7.1 Handshake Key Schedule (Qasida!) */
    q_x25519((long long)(uintptr_t)shared, (long long)(uintptr_t)cli_priv, (long long)(uintptr_t)srv_pub, (long long)(uintptr_t)g_bc_ws);

    static uint8_t zero32[32] __attribute__((aligned(4)));
    static uint8_t empty_h[32] __attribute__((aligned(4)));
    static uint8_t early_s[32] __attribute__((aligned(4)));
    static uint8_t der_e[32] __attribute__((aligned(4)));
    static uint8_t hs_s[32] __attribute__((aligned(4)));
    static uint8_t tr_h[32] __attribute__((aligned(4)));
    static uint8_t c_hs_s[32] __attribute__((aligned(4))), s_hs_s[32] __attribute__((aligned(4)));
    static uint8_t c_hs_k[32] __attribute__((aligned(4))), c_hs_iv[12] __attribute__((aligned(4)));
    static uint8_t s_hs_k[32] __attribute__((aligned(4))), s_hs_iv[12] __attribute__((aligned(4)));
    static uint8_t l_der[8] __attribute__((aligned(4))) = "derived";
    static uint8_t l_chs[16] __attribute__((aligned(4))) = "c hs traffic";
    static uint8_t l_shs[16] __attribute__((aligned(4))) = "s hs traffic";
    static uint8_t l_cap[16] __attribute__((aligned(4))) = "c ap traffic";
    static uint8_t l_sap[16] __attribute__((aligned(4))) = "s ap traffic";
    static uint8_t l_fin[12] __attribute__((aligned(4))) = "finished";

    for (int i = 0; i < 32; i++) zero32[i] = 0;
    q_sha256((long long)(uintptr_t)zero32, 0, (long long)(uintptr_t)empty_h, (long long)(uintptr_t)g_tls_kdf_ws);
    tls_tr_hash(tr_h);

    q_hkdf_extract((int64_t)(uintptr_t)zero32, 0, (int64_t)(uintptr_t)zero32, 32, (int64_t)(uintptr_t)early_s, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_tls13_expand_label((int64_t)(uintptr_t)early_s, (int64_t)(uintptr_t)l_der, 7, (int64_t)(uintptr_t)empty_h, 32, (int64_t)(uintptr_t)der_e, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_hkdf_extract((int64_t)(uintptr_t)der_e, 32, (int64_t)(uintptr_t)shared, 32, (int64_t)(uintptr_t)hs_s, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_tls13_expand_label((int64_t)(uintptr_t)hs_s, (int64_t)(uintptr_t)l_chs, 12, (int64_t)(uintptr_t)tr_h, 32, (int64_t)(uintptr_t)c_hs_s, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_tls13_expand_label((int64_t)(uintptr_t)hs_s, (int64_t)(uintptr_t)l_shs, 12, (int64_t)(uintptr_t)tr_h, 32, (int64_t)(uintptr_t)s_hs_s, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    tls_derive_key_iv(c_hs_s, c_hs_k, c_hs_iv);
    tls_derive_key_iv(s_hs_s, s_hs_k, s_hs_iv);

    /* 5. Decrypt Server Encrypted Handshake (EE, Cert, CertVerify, Finished) */
    uint64_t s_hs_seq = 0, c_hs_seq = 0;
    int got_srv_fin = 0;
    static uint8_t hs_stream[16384] __attribute__((aligned(4)));
    int hs_len = 0;
    uint8_t nonce[12] __attribute__((aligned(4)));
    uint8_t exp_fin[32] __attribute__((aligned(4)));
    uint8_t fin_key[32] __attribute__((aligned(4)));

    while (!got_srv_fin) {
        rlen = tls_read_record(&conn, &rct, hdr5, g_tls_rec_ct, sizeof(g_tls_rec_ct));
        if (rlen <= 0) { tls_set_err("HS RECORD EOF"); return -9; }
        if (rct == 0x14) continue; /* ChangeCipherSpec (compat) */
        if (rct == 0x15) { tls_set_err("TLS ALERT IN HS"); return -10; }
        if (rct != 0x17 || rlen < 17) { tls_set_err("BAD ENC HS REC"); return -11; }
        int ct_len = rlen - 16;
        tls_make_nonce(s_hs_iv, s_hs_seq++, nonce);
        int ok = (int)q_aead_open_big((int64_t)(uintptr_t)s_hs_k, (int64_t)(uintptr_t)nonce,
                                      (int64_t)(uintptr_t)hdr5, 5,
                                      (int64_t)(uintptr_t)g_tls_rec_ct, (int64_t)(uintptr_t)g_tls_rec_pt,
                                      ct_len, (int64_t)(uintptr_t)(g_tls_rec_ct + ct_len),
                                      (int64_t)(uintptr_t)g_tls_aead_ws);
        if (!ok) { tls_set_err("HS AEAD DECRYPT FAIL"); return -12; }
        /* Strip trailing 0x00 padding to find inner ContentType */
        int end = ct_len - 1;
        while (end >= 0 && g_tls_rec_pt[end] == 0) end--;
        if (end < 0 || g_tls_rec_pt[end] != 0x16) { tls_set_err("BAD INNER HS CT"); return -13; }
        for (int i = 0; i < end && hs_len < (int)sizeof(hs_stream); i++) {
            hs_stream[hs_len++] = g_tls_rec_pt[i];
        }
        /* Parse complete handshake messages inside hs_stream */
        int hp = 0;
        while (hp + 4 <= hs_len) {
            int mt = hs_stream[hp];
            int ml = (hs_stream[hp + 1] << 16) | (hs_stream[hp + 2] << 8) | hs_stream[hp + 3];
            if (hp + 4 + ml > hs_len) break;
            if (mt == 11) { /* Certificate */
                g_tls_cert_bytes = ml;
                tls_parse_x509_cert_msg(hs_stream + hp + 4, ml, host);
                tls_tr_append(hs_stream + hp, 4 + ml);
            } else if (mt == 15 && ml >= 4) { /* CertificateVerify (RFC 8446 §4.4.3) */
                const uint8_t *cv = hs_stream + hp + 4;
                int sig_alg = ((int)cv[0] << 8) | cv[1];
                int sig_len = ((int)cv[2] << 8) | cv[3];
                if (sig_alg == 0x0403 && g_tls_leaf_has_p256 && 4 + sig_len <= ml) {
                    /* Signed content: 64 spaces + "TLS 1.3, server CertificateVerify\0" + SHA256(transcript) */
                    static uint8_t cv_msg[132] __attribute__((aligned(4)));
                    static uint8_t cv_h[32] __attribute__((aligned(4)));
                    static uint8_t cv_r[32] __attribute__((aligned(4)));
                    static uint8_t cv_s[32] __attribute__((aligned(4)));
                    static const char cv_ctx[33] = "TLS 1.3, server CertificateVerify";
                    tls_tr_hash(tr_h);
                    for (int i = 0; i < 64; i++) cv_msg[i] = 0x20;
                    for (int i = 0; i < 33; i++) cv_msg[64 + i] = (uint8_t)cv_ctx[i];
                    cv_msg[97] = 0x00;
                    for (int i = 0; i < 32; i++) cv_msg[98 + i] = tr_h[i];
                    q_sha256((long long)(uintptr_t)cv_msg, 130,
                             (long long)(uintptr_t)cv_h, (long long)(uintptr_t)g_tls_kdf_ws);
                    if (der_parse_ecdsa_sig(cv + 4, sig_len, cv_r, cv_s) == 0 &&
                        q_p256_verify((long long)(uintptr_t)g_tls_leaf_qx, (long long)(uintptr_t)g_tls_leaf_qy,
                                      (long long)(uintptr_t)cv_h, (long long)(uintptr_t)cv_r,
                                      (long long)(uintptr_t)cv_s, (long long)(uintptr_t)g_tls_p256_ws)) {
                        g_tls_cv_ok = 1;
                    } else {
                        g_tls_cv_ok = -1;
                        tls_set_err("CV ECDSA P256 FAIL");
                        return -19;
                    }
                }
                tls_tr_append(hs_stream + hp, 4 + ml);
            } else if (mt == 20 && ml == 32) { /* Server Finished! */
                tls_tr_hash(tr_h); /* transcript UP TO CertificateVerify */
                q_tls13_expand_label((int64_t)(uintptr_t)s_hs_s, (int64_t)(uintptr_t)l_fin, 8,
                                     (int64_t)(uintptr_t)zero32, 0, (int64_t)(uintptr_t)fin_key, 32,
                                     (int64_t)(uintptr_t)g_tls_kdf_ws);
                q_hmac_sha256((int64_t)(uintptr_t)fin_key, 32, (int64_t)(uintptr_t)tr_h, 32,
                              (int64_t)(uintptr_t)exp_fin, (int64_t)(uintptr_t)g_tls_kdf_ws);
                int match = 1;
                for (int i = 0; i < 32; i++) if (exp_fin[i] != hs_stream[hp + 4 + i]) match = 0;
                if (!match) { tls_set_err("SRV FINISHED MAC FAIL"); return -14; }
                g_tls_fin_verified = 1;
                tls_tr_append(hs_stream + hp, 4 + ml);
                got_srv_fin = 1;
            } else {
                tls_tr_append(hs_stream + hp, 4 + ml);
            }
            hp += 4 + ml;
        }
        /* Compact consumed handshake bytes */
        if (hp > 0) {
            int rem = hs_len - hp;
            for (int i = 0; i < rem; i++) hs_stream[i] = hs_stream[hp + i];
            hs_len = rem;
        }
    }

    /* 6. Derive Master Secret + Application Traffic Keys + Send Client Finished! */
    static uint8_t der_hs[32] __attribute__((aligned(4))), master_s[32] __attribute__((aligned(4)));
    static uint8_t c_ap_s[32] __attribute__((aligned(4))), s_ap_s[32] __attribute__((aligned(4)));
    static uint8_t c_ap_k[32] __attribute__((aligned(4))), c_ap_iv[12] __attribute__((aligned(4)));
    static uint8_t s_ap_k[32] __attribute__((aligned(4))), s_ap_iv[12] __attribute__((aligned(4)));
    static uint8_t c_fin_msg[36] __attribute__((aligned(4)));

    tls_tr_hash(tr_h); /* transcript thru Server Finished */
    q_tls13_expand_label((int64_t)(uintptr_t)hs_s, (int64_t)(uintptr_t)l_der, 7, (int64_t)(uintptr_t)empty_h, 32, (int64_t)(uintptr_t)der_hs, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_hkdf_extract((int64_t)(uintptr_t)der_hs, 32, (int64_t)(uintptr_t)zero32, 32, (int64_t)(uintptr_t)master_s, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_tls13_expand_label((int64_t)(uintptr_t)master_s, (int64_t)(uintptr_t)l_cap, 12, (int64_t)(uintptr_t)tr_h, 32, (int64_t)(uintptr_t)c_ap_s, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_tls13_expand_label((int64_t)(uintptr_t)master_s, (int64_t)(uintptr_t)l_sap, 12, (int64_t)(uintptr_t)tr_h, 32, (int64_t)(uintptr_t)s_ap_s, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    tls_derive_key_iv(c_ap_s, c_ap_k, c_ap_iv);
    tls_derive_key_iv(s_ap_s, s_ap_k, s_ap_iv);

    c_fin_msg[0] = 20; c_fin_msg[1] = 0; c_fin_msg[2] = 0; c_fin_msg[3] = 32;
    q_tls13_expand_label((int64_t)(uintptr_t)c_hs_s, (int64_t)(uintptr_t)l_fin, 8, (int64_t)(uintptr_t)zero32, 0, (int64_t)(uintptr_t)fin_key, 32, (int64_t)(uintptr_t)g_tls_kdf_ws);
    q_hmac_sha256((int64_t)(uintptr_t)fin_key, 32, (int64_t)(uintptr_t)tr_h, 32, (int64_t)(uintptr_t)(c_fin_msg + 4), (int64_t)(uintptr_t)g_tls_kdf_ws);
    if (tls_send_encrypted(&conn, c_hs_k, c_hs_iv, &c_hs_seq, c_fin_msg, 36, 0x16) != 0) {
        tls_set_err("TX CLI FIN FAIL"); return -15;
    }

    /* 7. Send REAL Encrypted HTTP/1.1 GET over TLS 1.3! */
    uint64_t c_ap_seq = 0, s_ap_seq = 0;
    char req[256];
    int rp = 0;
    const char *p1 = "GET "; while (*p1) req[rp++] = *p1++;
    while (*path && rp < 100) req[rp++] = *path++;
    const char *p2 = " HTTP/1.1\r\nHost: "; while (*p2) req[rp++] = *p2++;
    for (int i = 0; host[i] && rp < 190; i++) req[rp++] = host[i];
    const char *p3 = "\r\nUser-Agent: MOON-OS/34\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    while (*p3 && rp < 254) req[rp++] = *p3++;
    req[rp] = 0;
    if (tls_send_encrypted(&conn, c_ap_k, c_ap_iv, &c_ap_seq, (const uint8_t *)req, rp, 0x17) != 0) {
        tls_set_err("TX HTTPS GET FAIL"); return -16;
    }

    /* 8. Receive & Decrypt Server ApplicationData Records (skip post-HS NewSessionTickets!) */
    g_tls_http_raw_len = 0;
    for (int recs = 0; recs < 24; recs++) {
        rlen = tls_read_record(&conn, &rct, hdr5, g_tls_rec_ct, sizeof(g_tls_rec_ct));
        if (rlen <= 0) break;
        if (rct == 0x15) break;
        if (rct != 0x17 || rlen < 17) continue;
        int ct_len = rlen - 16;
        tls_make_nonce(s_ap_iv, s_ap_seq++, nonce);
        int ok = (int)q_aead_open_big((int64_t)(uintptr_t)s_ap_k, (int64_t)(uintptr_t)nonce,
                                      (int64_t)(uintptr_t)hdr5, 5,
                                      (int64_t)(uintptr_t)g_tls_rec_ct, (int64_t)(uintptr_t)g_tls_rec_pt,
                                      ct_len, (int64_t)(uintptr_t)(g_tls_rec_ct + ct_len),
                                      (int64_t)(uintptr_t)g_tls_aead_ws);
        if (!ok) { tls_set_err("AP AEAD DECRYPT FAIL"); break; }
        int end = ct_len - 1;
        while (end >= 0 && g_tls_rec_pt[end] == 0) end--;
        if (end < 0) continue;
        uint8_t ict = g_tls_rec_pt[end];
        if (ict == 0x16) continue; /* skip NewSessionTicket */
        if (ict == 0x15) break;    /* close_notify alert */
        if (ict == 0x17) {
            for (int i = 0; i < end && g_tls_http_raw_len + 1 < (int)sizeof(g_tls_http_raw); i++) {
                g_tls_http_raw[g_tls_http_raw_len++] = g_tls_rec_pt[i];
            }
            if (g_tls_http_raw_len >= 12000) break;
        }
    }
    g_tls_http_raw[g_tls_http_raw_len] = 0;
    g_tls_dec_bytes = g_tls_http_raw_len;
    if (g_tls_http_raw_len <= 0) {
        tls_set_err("NO HTTPS APP DATA");
        return -17;
    }

    /* 9. Populate Browser window from REAL decrypted HTTPS plaintext! */
    const char *raw = (const char *)g_tls_http_raw;
    int sp = 0;
    for (int i = 0; i < g_tls_http_raw_len && raw[i] != '\r' && raw[i] != '\n' && sp < 46; i++) {
        g_http_status[sp++] = raw[i];
    }
    g_http_status[sp] = 0;
    g_http_code = 0;
    g_http_location[0] = 0;
    g_http_ctype[0] = 0;
    g_http_server[0] = 0;
    for (int i = 0; i + 4 < sp; i++) {
        if (g_http_status[i] == ' ') {
            g_http_code = (int)q_http_parse_status(
                (unsigned char)g_http_status[i + 1],
                (unsigned char)g_http_status[i + 2],
                (unsigned char)g_http_status[i + 3]);
            break;
        }
    }
    for (int i = 0; i + 3 < g_tls_http_raw_len; i++) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') break;
        if (i > 0 && raw[i - 1] != '\n') continue;
        if (http_hdr_match(raw + i, g_tls_http_raw_len - i, "Location:"))
            http_hdr_copy(raw + i + 9, g_tls_http_raw_len - i - 9, g_http_location, sizeof(g_http_location));
        else if (http_hdr_match(raw + i, g_tls_http_raw_len - i, "Content-Type:"))
            http_hdr_copy(raw + i + 13, g_tls_http_raw_len - i - 13, g_http_ctype, sizeof(g_http_ctype));
        else if (http_hdr_match(raw + i, g_tls_http_raw_len - i, "Server:"))
            http_hdr_copy(raw + i + 7, g_tls_http_raw_len - i - 7, g_http_server, sizeof(g_http_server));
    }
    http_strip_html(raw, g_tls_http_raw_len, g_http_body, sizeof(g_http_body));
    if (!g_http_body[0] || q_http_is_redirect(g_http_code)) {
        int bp = 0;
        const char *hdr = "[TLS 1.3 DECRYPTED HEADERS]\n";
        while (*hdr && bp < 960) g_http_body[bp++] = *hdr++;
        if (g_http_location[0]) {
            const char *l = "Location: "; while (*l && bp < 960) g_http_body[bp++] = *l++;
            for (int k = 0; g_http_location[k] && bp < 960; k++) g_http_body[bp++] = g_http_location[k];
            if (bp < 960) g_http_body[bp++] = '\n';
        }
        if (g_http_ctype[0]) {
            const char *l = "Type: "; while (*l && bp < 960) g_http_body[bp++] = *l++;
            for (int k = 0; g_http_ctype[k] && bp < 960; k++) g_http_body[bp++] = g_http_ctype[k];
            if (bp < 960) g_http_body[bp++] = '\n';
        }
        if (g_http_server[0]) {
            const char *l = "Server: "; while (*l && bp < 960) g_http_body[bp++] = *l++;
            for (int k = 0; g_http_server[k] && bp < 960; k++) g_http_body[bp++] = g_http_server[k];
            if (bp < 960) g_http_body[bp++] = '\n';
        }
        g_http_body[bp] = 0;
    }
    g_http_bytes = g_tls_http_raw_len;
    g_http_ok = 1;
    g_tls_ok = 1;
    return g_tls_http_raw_len;
}

#endif
