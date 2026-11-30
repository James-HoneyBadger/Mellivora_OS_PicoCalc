/*
 * test_fuzz.c — deterministic pseudo-random inputs to the untrusted parsers.
 *
 * No crash or undefined behavior is allowed for any input; the suite runs
 * under AddressSanitizer + UBSan, so an out-of-bounds access here fails the
 * run. This is property coverage, not a substitute for the hand-written
 * malformed-input cases in test_mapp_image.c, test_lfn.c, and test_mpkg.c.
 */

#include <stdint.h>
#include <string.h>

#include "core/lfn.h"
#include "core/mapp_image.h"
#include "core/mpkg.h"
#include "test_util.h"

/* xorshift32: tiny, deterministic, no library dependency. */
static uint32_t _state = 0x9E3779B9u;
static uint32_t rnd(void) {
    uint32_t x = _state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    _state = x;
    return x;
}

void test_fuzz(void) {
    /* 1. Header parser + validator must tolerate any 128 bytes. */
    mapp_loader_info_t info = {
        .firmware_version = MAPP_VERSION_PACK(2, 8, 1),
        .capabilities = 0xFFFFFFFFu,
        .arena_bytes = MAPP_IMAGE_ARENA_MAX,
        .target_arch = MAPP_ARCH_THUMB,
    };
    for (int i = 0; i < 3000; i++) {
        uint8_t raw[MAPP_HEADER_SIZE];
        for (size_t k = 0; k < sizeof raw; k++)
            raw[k] = (uint8_t)rnd();
        mapp_image_header_t h;
        mapp_image_parse_header(&h, raw);
        h.file_size = rnd(); /* validation also reads the file length */
        (void)mapp_image_validate(&h, &info);
    }

    /* 2. Relocation application must reject random offsets/targets. */
    for (int i = 0; i < 2000; i++) {
        uint8_t image[64];
        for (size_t k = 0; k < sizeof image; k++)
            image[k] = (uint8_t)rnd();
        uint32_t offsets[4];
        for (int k = 0; k < 4; k++)
            offsets[k] = rnd();
        (void)mapp_image_apply_relocations(image, sizeof image, 0, offsets, 4, 0x20000000u);
    }

    /* 3. LFN decoder must tolerate any 32-byte directory entry. */
    lfn_builder_t b;
    static const uint8_t short_name[11] = {'L', 'O', 'N', 'G', 'F', 'I', '~', '1', 'T', 'X', 'T'};
    for (int i = 0; i < 4000; i++) {
        uint8_t raw[32];
        for (size_t k = 0; k < sizeof raw; k++)
            raw[k] = (uint8_t)rnd();
        lfn_reset(&b);
        (void)lfn_add_entry(&b, raw);
        char out[LFN_MAX_CHARS + 1];
        (void)lfn_finish(&b, short_name, out, sizeof out);
    }

    /* 4. Package index parser must tolerate arbitrary bytes in a bounded
       arena (the JSON parser owns all bounds checks). */
    static char arena_buf[4096];
    json_arena_t arena;
    for (int i = 0; i < 3000; i++) {
        char text[512];
        size_t len = rnd() % (sizeof text - 1);
        for (size_t k = 0; k < len; k++)
            text[k] = (char)(0x20u + (rnd() % 0x60u)); /* printable, no NUL */
        text[len] = '\0';
        json_arena_init(&arena, arena_buf, sizeof arena_buf);
        mpkg_index_t idx;
        (void)mpkg_index_load(&idx, &arena, text, len);
    }
}
