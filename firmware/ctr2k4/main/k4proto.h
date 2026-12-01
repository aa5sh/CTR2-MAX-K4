// K4 remote-server wire format (port 9205). See docs/k4-protocol.md.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define K4_AUTH_HEX_LEN 96   // SHA-384 as lowercase hex

// Lowercase hex SHA-384 of the password: the first bytes sent after the TCP connect.
bool k4_auth_hex(const char *password, char out[K4_AUTH_HEX_LEN + 1]);

// Wrap a CAT command ("FA;") in the binary frame. Returns the length, or 0 if it doesn't fit.
size_t k4_frame_cat(uint8_t *out, size_t cap, const char *cmd);

enum { K4_PT_CAT = 0x00, K4_PT_AUDIO = 0x01, K4_PT_PAN = 0x02, K4_PT_MINIPAN = 0x03 };

// Incremental frame decoder. Reassembles frames across reads and resyncs on corruption.
typedef void (*k4_payload_cb)(const uint8_t *payload, size_t len, void *ctx);
typedef struct {
    uint8_t *buf;
    size_t cap, len;
} k4_decoder_t;
bool k4_decoder_init(k4_decoder_t *d, size_t cap);
void k4_decoder_reset(k4_decoder_t *d);
void k4_decoder_push(k4_decoder_t *d, const uint8_t *data, size_t n, k4_payload_cb cb, void *ctx);
