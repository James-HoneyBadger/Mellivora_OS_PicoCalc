/*
 * test_mapp_image.c — .mapp header validation, contract checks, and Thumb
 * relocation.
 *
 * The loader itself needs the SD card and the display, so these are the
 * guarantees that keep a malformed or incompatible image from writing
 * outside its arena or running on the wrong firmware.
 */

#include "core/mapp_image.h"
#include "test_util.h"

#include <string.h>

static void put_u16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* The loader environment the test images are checked against. */
static const mapp_loader_info_t loader_info = {
    .firmware_version = MAPP_VERSION_PACK(2, 7, 0),
    .capabilities = MAPP_CAP_DISPLAY | MAPP_CAP_FILES | MAPP_CAP_KEYS | MAPP_CAP_TIMER |
                    MAPP_CAP_GFX | MAPP_CAP_AUDIO | MAPP_CAP_AUDIO_MIXER | MAPP_CAP_YIELD,
    .arena_bytes = MAPP_IMAGE_ARENA_MAX,
    .target_arch = MAPP_ARCH_THUMB,
};

/* Build a well-formed header: v1 uses the 60-byte prefix, v2 the full 128
   bytes with zeroed reserved words and permissive contract defaults. */
static void make_header(uint8_t raw[MAPP_HEADER_SIZE], uint16_t version, uint16_t kind,
                        uint32_t image_size, uint32_t bss_size, uint32_t entry_offset,
                        uint32_t relocation_count) {
    memset(raw, 0, MAPP_HEADER_SIZE);
    memcpy(raw, "MAPP", 4);
    put_u16(raw + 4, version);
    put_u16(raw + 6, kind);
    put_u32(raw + 8, version == 1 ? MAPP_HEADER_SIZE_V1 : MAPP_HEADER_SIZE);
    put_u32(raw + 12, image_size);
    put_u32(raw + 16, bss_size);
    put_u32(raw + 20, entry_offset);
    put_u32(raw + 24, relocation_count);
    memcpy(raw + 28, "test", 4);
    if (version >= 2) {
        put_u32(raw + 60, MAPP_API_VERSION);
        raw[64] = 0; /* fw_min 0.0.0 */
        raw[65] = 0;
        raw[66] = 0;
        raw[67] = 255; /* fw_max 255.255.255 = unbounded */
        raw[68] = 255;
        raw[69] = 255;
        put_u16(raw + 70, MAPP_ARCH_THUMB);
        /* required_capabilities, min/max arena already zero */
    }
}

static mapp_image_header_t parse(uint8_t raw[MAPP_HEADER_SIZE], uint32_t file_size) {
    mapp_image_header_t header;
    mapp_image_parse_header(&header, raw);
    header.file_size = file_size;
    return header;
}

/* Validate with the default loader, and return the status. */
static mapp_image_status_t validate(uint8_t raw[MAPP_HEADER_SIZE], uint32_t file_size) {
    mapp_image_header_t header = parse(raw, file_size);
    return mapp_image_validate(&header, &loader_info);
}

void test_mapp_image(void) {
    uint8_t raw[MAPP_HEADER_SIZE];

    /* ---- Header parsing ----------------------------------------------- */

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    mapp_image_header_t header = parse(raw, MAPP_HEADER_SIZE + 64);
    CHECK(memcmp(header.magic, "MAPP", 4) == 0);
    CHECK_EQ(header.version, 2);
    CHECK_EQ(header.kind, MAPP_KIND_THUMB);
    CHECK_EQ(header.header_size, MAPP_HEADER_SIZE);
    CHECK_EQ(header.image_size, 64);
    CHECK_EQ(header.bss_size, 0);
    CHECK_EQ(header.entry_offset, 0);
    CHECK_EQ(header.relocation_count, 0);
    CHECK_EQ(header.file_size, MAPP_HEADER_SIZE + 64);
    CHECK_EQ(header.abi_version, MAPP_API_VERSION);
    CHECK_EQ(header.target_arch, MAPP_ARCH_THUMB);
    CHECK_EQ(header.required_capabilities, 0u);
    CHECK_EQ(header.fw_min, 0u);
    CHECK_EQ(header.fw_max, MAPP_FW_UNBOUNDED);
    CHECK_EQ(mapp_image_validate(&header, &loader_info), MAPP_IMAGE_OK);

    /* A v1 header decodes to the permissive legacy defaults. */
    make_header(raw, 1, MAPP_KIND_THUMB, 64, 0, 0, 0);
    header = parse(raw, MAPP_HEADER_SIZE_V1 + 64);
    CHECK_EQ(header.version, 1);
    CHECK_EQ(header.abi_version, MAPP_API_VERSION_MIN);
    CHECK_EQ(header.target_arch, MAPP_ARCH_THUMB);
    CHECK_EQ(header.required_capabilities, 0u);
    CHECK_EQ(mapp_image_validate(&header, &loader_info), MAPP_IMAGE_OK);

    /* A bytecode module carries no relocations and no bss. */
    make_header(raw, 2, MAPP_KIND_BYTECODE, 40, 0, 0, 0);
    header = parse(raw, MAPP_HEADER_SIZE + 40);
    CHECK_EQ(mapp_image_validate(&header, &loader_info), MAPP_IMAGE_OK);

    /* ---- Magic, version, kind ----------------------------------------- */

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    raw[0] = 'm';
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_MAGIC);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u16(raw + 4, 3); /* newer than this loader understands */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_VERSION);

    make_header(raw, 0, MAPP_KIND_THUMB, 64, 0, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_VERSION);

    make_header(raw, 2, 0, 64, 0, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* ---- Header size --------------------------------------------------- */

    /* v1 must be exactly 60; v2 exactly 128. */
    make_header(raw, 1, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 8, MAPP_HEADER_SIZE_V1 - 4);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE_V1 + 64), MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 8, MAPP_HEADER_SIZE_V1); /* a v2 header cannot be 60 */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* ---- Sizes, offsets, relocations ----------------------------------- */

    make_header(raw, 2, MAPP_KIND_THUMB, 0, 0, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE), MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 64, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* The Thumb entry point is called with bit 0 forced on, so the stored
       offset has to be even. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 33, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 32, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_OK);

    /* image + bss must fit the arena; exactly the arena size is allowed. */
    make_header(raw, 2, MAPP_KIND_THUMB, MAPP_IMAGE_ARENA_MAX, 0, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + MAPP_IMAGE_ARENA_MAX), MAPP_IMAGE_OK);

    make_header(raw, 2, MAPP_KIND_THUMB, MAPP_IMAGE_ARENA_MAX, 1, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + MAPP_IMAGE_ARENA_MAX), MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, MAPP_IMAGE_ARENA_MAX, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* Relocation table is capped, and the file length must account for it. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, MAPP_IMAGE_RELOC_MAX + 1);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64 + (MAPP_IMAGE_RELOC_MAX + 1) * 4),
             MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 2);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64 + 8), MAPP_IMAGE_OK);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64 + 7), MAPP_IMAGE_BAD_LAYOUT); /* truncated */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64 + 9), MAPP_IMAGE_BAD_LAYOUT); /* trailing  */

    /* Bytecode images may not ask for relocations or bss. */
    make_header(raw, 2, MAPP_KIND_BYTECODE, 64, 4, 0, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_BYTECODE, 64, 0, 0, 1);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64 + 4), MAPP_IMAGE_BAD_LAYOUT);

    make_header(raw, 2, MAPP_KIND_BYTECODE, 64, 0, 64, 0);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* ---- v2 contract: ABI, architecture, capabilities, firmware -------- */

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 60, MAPP_API_VERSION + 1); /* app needs a newer table */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_ABI);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 60, 0); /* below the minimum */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_ABI);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u16(raw + 70, 99); /* unknown architecture */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_ARCH);

    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 72, MAPP_CAP_NETWORK); /* loader has no network here */
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_CAPABILITIES);

    /* Minimum firmware below the running 2.7.0: accepted. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    raw[64] = 2;
    raw[65] = 7;
    raw[66] = 0;
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_OK);

    /* Minimum firmware above the running 2.7.0: rejected. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    raw[64] = 2;
    raw[65] = 8;
    raw[66] = 0;
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_FIRMWARE);

    /* Exclusive maximum at or below the running version: rejected. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    raw[67] = 2;
    raw[68] = 7;
    raw[69] = 0;
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_FIRMWARE);

    /* Exclusive maximum above the running version: accepted. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    raw[67] = 3;
    raw[68] = 0;
    raw[69] = 0;
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_OK);

    /* Minimum arena larger than the loader's: rejected. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 76, MAPP_IMAGE_ARENA_MAX + 1);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_MEMORY);

    /* An inverted arena range is nonsense. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 76, 4096);
    put_u32(raw + 80, 2048);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* A non-zero reserved word is rejected so a future revision can claim it. */
    make_header(raw, 2, MAPP_KIND_THUMB, 64, 0, 0, 0);
    put_u32(raw + 84, 1);
    CHECK_EQ(validate(raw, MAPP_HEADER_SIZE + 64), MAPP_IMAGE_BAD_LAYOUT);

    /* ---- Relocation ---------------------------------------------------- */

    uint8_t image[64];
    memset(image, 0, sizeof image);
    put_u32(image + 0, 0x10); /* pointer into .bss */
    put_u32(image + 4, 64);   /* one past the last image byte */
    put_u32(image + 8, 0x20); /* pointer inside the image */

    uint32_t offsets[3] = {0, 4, 8};
    CHECK_EQ(mapp_image_apply_relocations(image, sizeof image, 16, offsets, 3, 0x20000000u),
             MAPP_RELOC_OK);
    CHECK_EQ(get_u32(image + 0), 0x20000010u);
    CHECK_EQ(get_u32(image + 4), 0x20000040u); /* == image + bss, still valid */
    CHECK_EQ(get_u32(image + 8), 0x20000020u);

    /* A target one byte past image + bss is rejected, and the word is left
       alone so a failing image cannot half-relocate. */
    memset(image, 0, sizeof image);
    put_u32(image + 0, 81); /* image_size(64) + bss(16) = 80 */
    put_u32(image + 4, 0);
    offsets[1] = 4;
    CHECK_EQ(mapp_image_apply_relocations(image, sizeof image, 16, offsets, 2, 0x20000000u),
             MAPP_RELOC_BAD_TARGET);
    CHECK_EQ(get_u32(image + 4), 0u);

    /* Unaligned offsets never reach the write. */
    memset(image, 0, sizeof image);
    uint32_t one[1] = {2};
    CHECK_EQ(mapp_image_apply_relocations(image, sizeof image, 0, one, 1, 0x20000000u),
             MAPP_RELOC_BAD_OFFSET);

    /* An offset at the very end of the 32-bit range used to wrap when the
       bounds were computed in 32 bits, letting the loader write far outside
       the arena. */
    one[0] = 0xFFFFFFFCu;
    CHECK_EQ(mapp_image_apply_relocations(image, sizeof image, 0, one, 1, 0x20000000u),
             MAPP_RELOC_BAD_OFFSET);

    /* The last word of the image is usable. */
    memset(image, 0, sizeof image);
    one[0] = 60;
    put_u32(image + 60, 0);
    CHECK_EQ(mapp_image_apply_relocations(image, sizeof image, 0, one, 1, 0x20000000u),
             MAPP_RELOC_OK);
    CHECK_EQ(get_u32(image + 60), 0x20000000u);

    /* No relocations is a no-op. */
    CHECK_EQ(mapp_image_apply_relocations(image, sizeof image, 0, NULL, 0, 0x20000000u),
             MAPP_RELOC_OK);

    /* ---- API table layout (documented contract, compiled on the host) --- */

    /* On this 64-bit host the pointer slots are 8 bytes, so the absolute
       offsets differ from the 32-bit target, but the published slot order
       must not move: the v1 prefix stays first, and each later group follows
       in order. */
    CHECK(offsetof(mapp_api_t, display_clear) > offsetof(mapp_api_t, version));
    CHECK(offsetof(mapp_api_t, capabilities) > offsetof(mapp_api_t, network_http_get));
    CHECK(offsetof(mapp_api_t, gfx_create) > offsetof(mapp_api_t, capabilities));
    CHECK(offsetof(mapp_api_t, audio_note) > offsetof(mapp_api_t, audio_tone));
    CHECK(offsetof(mapp_api_t, audio_voice_stop) > offsetof(mapp_api_t, audio_note));
    CHECK_EQ(offsetof(mapp_api_t, version), 4u);
}
