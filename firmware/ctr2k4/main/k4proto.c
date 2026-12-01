#include "k4proto.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "esp_heap_caps.h"
#include "psa/crypto.h"

static const uint8_t START[4] = {0xFE, 0xFD, 0xFC, 0xFB};
static const uint8_t END[4]   = {0xFB, 0xFC, 0xFD, 0xFE};

bool k4_auth_hex(const char *password, char out[K4_AUTH_HEX_LEN + 1]) {
    uint8_t h[48]; size_t hl = 0;
    psa_crypto_init();
    if (psa_hash_compute(PSA_ALG_SHA_384, (const uint8_t *)password, strlen(password), h, sizeof h, &hl) != PSA_SUCCESS
        || hl != 48)
        return false;
    for (int i = 0; i < 48; i++) sprintf(out + i * 2, "%02x", h[i]);
    out[K4_AUTH_HEX_LEN] = 0;
    return true;
}

size_t k4_frame_cat(uint8_t *out, size_t cap, const char *cmd) {
    size_t n = strlen(cmd), plen = 3 + n, total = 4 + 4 + plen + 4;
    if (total > cap) return 0;
    memcpy(out, START, 4);
    out[4] = plen >> 24; out[5] = plen >> 16; out[6] = plen >> 8; out[7] = plen;
    out[8] = K4_PT_CAT; out[9] = 0; out[10] = 0;
    memcpy(out + 11, cmd, n);
    memcpy(out + 11 + n, END, 4);
    return total;
}

bool k4_decoder_init(k4_decoder_t *d, size_t cap) {
    d->buf = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d->buf) d->buf = malloc(cap);
    d->cap = cap; d->len = 0;
    return d->buf != NULL;
}

void k4_decoder_reset(k4_decoder_t *d) { d->len = 0; }

static size_t find_start(const uint8_t *b, size_t n) {
    for (size_t i = 0; i + 4 <= n; i++)
        if (b[i] == START[0] && b[i + 1] == START[1] && b[i + 2] == START[2] && b[i + 3] == START[3]) return i;
    return (size_t)-1;
}

static void drop(k4_decoder_t *d, size_t n) {
    if (n >= d->len) { d->len = 0; return; }
    memmove(d->buf, d->buf + n, d->len - n);
    d->len -= n;
}

void k4_decoder_push(k4_decoder_t *d, const uint8_t *data, size_t n, k4_payload_cb cb, void *ctx) {
    while (n) {
        size_t take = d->cap - d->len < n ? d->cap - d->len : n;
        memcpy(d->buf + d->len, data, take);
        d->len += take; data += take; n -= take;
        for (;;) {
            size_t s = find_start(d->buf, d->len);
            if (s == (size_t)-1) {   // keep a possibly split marker
                if (d->len > 3) drop(d, d->len - 3);
                break;
            }
            if (s) drop(d, s);
            if (d->len < 8) break;
            uint32_t plen = ((uint32_t)d->buf[4] << 24) | ((uint32_t)d->buf[5] << 16) |
                            ((uint32_t)d->buf[6] << 8) | d->buf[7];
            size_t total = 8 + (size_t)plen + 4;
            if (total > d->cap) { drop(d, 4); continue; }   // impossible length: resync
            if (d->len < total) {
                if (d->len == d->cap) d->len = 0;           // shouldn't happen; avoid a stall
                break;
            }
            if (memcmp(d->buf + total - 4, END, 4) != 0) { drop(d, 4); continue; }
            cb(d->buf + 8, plen, ctx);
            drop(d, total);
        }
    }
}
