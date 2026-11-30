/*
 * core/mapp_image.c — header validation and Thumb relocation for `.mapp`.
 */

#include "core/mapp_image.h"

#include <string.h>

static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write_u32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

bool mapp_image_format_supported(uint16_t version) {
    return version >= MAPP_FORMAT_VERSION_MIN && version <= MAPP_FORMAT_VERSION;
}

void mapp_image_parse_header(mapp_image_header_t *out, const uint8_t raw[MAPP_HEADER_SIZE]) {
    if (!out || !raw) return;
    memset(out, 0, sizeof *out);
    memcpy(out->magic, raw, sizeof out->magic);
    out->version = read_u16(raw + 4);
    out->kind = read_u16(raw + 6);
    out->header_size = read_u32(raw + 8);
    out->image_size = read_u32(raw + 12);
    out->bss_size = read_u32(raw + 16);
    out->entry_offset = read_u32(raw + 20);
    out->relocation_count = read_u32(raw + 24);
    memcpy(out->name, raw + 28, sizeof out->name);

    if (out->version == 1) {
        /* Legacy header: the app requires only the base table and runs on
           any firmware that exposes it. */
        out->abi_version = MAPP_API_VERSION_MIN;
        out->fw_min = 0u;
        out->fw_max = MAPP_FW_UNBOUNDED;
        out->target_arch = MAPP_ARCH_THUMB;
        out->required_capabilities = 0u;
        out->min_arena_bytes = 0u;
        out->max_arena_bytes = 0u;
        return;
    }

    out->abi_version = read_u32(raw + 60);
    out->fw_min = MAPP_VERSION_PACK(raw[64], raw[65], raw[66]);
    out->fw_max = MAPP_VERSION_PACK(raw[67], raw[68], raw[69]);
    out->target_arch = read_u16(raw + 70);
    out->required_capabilities = read_u32(raw + 72);
    out->min_arena_bytes = read_u32(raw + 76);
    out->max_arena_bytes = read_u32(raw + 80);
    for (uint32_t i = 0; i < MAPP_HEADER_RESERVED_WORDS; i++)
        out->reserved[i] = read_u32(raw + 84 + i * sizeof(uint32_t));
}

static bool valid_kind(uint16_t kind) {
    return kind == MAPP_KIND_THUMB || kind == MAPP_KIND_BYTECODE;
}

mapp_image_status_t mapp_image_validate(const mapp_image_header_t *header,
                                        const mapp_loader_info_t *info) {
    if (!header) return MAPP_IMAGE_BAD_LAYOUT;
    if (!info) return MAPP_IMAGE_BAD_LAYOUT;
    if (memcmp(&header->magic, "MAPP", 4) != 0) return MAPP_IMAGE_BAD_MAGIC;
    if (!mapp_image_format_supported(header->version)) return MAPP_IMAGE_BAD_VERSION;
    if (!valid_kind(header->kind)) return MAPP_IMAGE_BAD_LAYOUT;

    /* The declared header size must match exactly one of the two published
       layouts so the loader never reads past what it was given. */
    if (header->version == 1) {
        if (header->header_size != MAPP_HEADER_SIZE_V1) return MAPP_IMAGE_BAD_LAYOUT;
    } else if (header->header_size != MAPP_HEADER_SIZE) {
        return MAPP_IMAGE_BAD_LAYOUT;
    }

    if (header->image_size == 0) return MAPP_IMAGE_BAD_LAYOUT;
    if ((uint64_t)header->image_size + header->bss_size > info->arena_bytes)
        return MAPP_IMAGE_BAD_LAYOUT;
    if (header->relocation_count > MAPP_IMAGE_RELOC_MAX) return MAPP_IMAGE_BAD_LAYOUT;
    if (header->entry_offset >= header->image_size) return MAPP_IMAGE_BAD_LAYOUT;

    /* The whole file is header + relocation table + image; any other length
       means truncation or trailing data. */
    uint64_t expected = (uint64_t)header->header_size +
                        (uint64_t)header->relocation_count * sizeof(uint32_t) + header->image_size;
    if (expected != header->file_size) return MAPP_IMAGE_BAD_LAYOUT;

    if (header->kind == MAPP_KIND_THUMB) {
        /* The entry point is called with the Thumb bit forced on, so the
           stored offset must already be even. */
        if ((header->entry_offset & 1u) != 0) return MAPP_IMAGE_BAD_LAYOUT;
    } else {
        if (header->relocation_count != 0 || header->bss_size != 0) return MAPP_IMAGE_BAD_LAYOUT;
    }

    /* Reserved fields must stay zero so a future format revision can claim
       them without ambiguity; a binary that sets one is not this format. */
    if (header->version >= 2) {
        const uint32_t *reserved = header->reserved;
        for (uint32_t i = 0; i < MAPP_HEADER_RESERVED_WORDS; i++) {
            if (reserved[i] != 0) return MAPP_IMAGE_BAD_LAYOUT;
        }
    }

    /* Contract checks. A v1 header carries no contract, so the defaults set
       by parse pass trivially and legacy binaries keep loading. */
    if (header->version >= 2) {
        if (header->abi_version < MAPP_API_VERSION_MIN || header->abi_version > MAPP_API_VERSION)
            return MAPP_IMAGE_BAD_ABI;
        if (header->target_arch != info->target_arch) return MAPP_IMAGE_BAD_ARCH;
        if ((header->required_capabilities & ~info->capabilities) != 0)
            return MAPP_IMAGE_BAD_CAPABILITIES;
        if (header->fw_min != 0 && info->firmware_version != 0 &&
            info->firmware_version < header->fw_min)
            return MAPP_IMAGE_BAD_FIRMWARE;
        if (header->fw_max != MAPP_FW_UNBOUNDED && info->firmware_version != 0 &&
            info->firmware_version >= header->fw_max)
            return MAPP_IMAGE_BAD_FIRMWARE;
        if (header->min_arena_bytes > info->arena_bytes) return MAPP_IMAGE_BAD_MEMORY;
        if (header->max_arena_bytes != 0 && header->max_arena_bytes < header->min_arena_bytes)
            return MAPP_IMAGE_BAD_LAYOUT;
    }

    return MAPP_IMAGE_OK;
}

mapp_reloc_status_t mapp_image_apply_relocations(uint8_t *image, uint32_t image_size,
                                                 uint32_t bss_size, const uint32_t *offsets,
                                                 uint32_t count, uint32_t base_address) {
    if (!image) return MAPP_RELOC_BAD_OFFSET;
    if (count != 0 && !offsets) return MAPP_RELOC_BAD_OFFSET;
    uint64_t image_total = (uint64_t)image_size + bss_size;

    for (uint32_t i = 0; i < count; i++) {
        uint32_t offset = offsets[i];
        if ((offset & 3u) != 0 || (uint64_t)offset + sizeof(uint32_t) > image_size)
            return MAPP_RELOC_BAD_OFFSET;
        uint32_t value = read_u32(image + offset);
        if ((uint64_t)value > image_total) return MAPP_RELOC_BAD_TARGET;
        write_u32(image + offset, value + base_address);
    }
    return MAPP_RELOC_OK;
}
