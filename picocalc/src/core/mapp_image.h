#pragma once
/*
 * core/mapp_image.h — header validation and relocation for `.mapp` images.
 *
 * The loader in mapp.c also owns the FAT driver, the RAM arena, and the
 * display, so none of it can run on the host. The decisions that can corrupt
 * memory or run an incompatible image — "is this header self-consistent?",
 * "does it match this firmware?", and "where does this relocation write?" —
 * live here instead, with no dependencies beyond the on-disk format, so they
 * are covered by the host test suite.
 */

#include <stdbool.h>
#include <stdint.h>

#include "mapp.h"

/* Largest image + bss the loader will map, and the relocation table cap.
   Both are RAM budgets, not format limits. */
#define MAPP_IMAGE_ARENA_MAX 16384u
#define MAPP_IMAGE_RELOC_MAX 512u

/* Parsed, host-side view of the on-disk header. `file_size` is the whole
   file length from the directory entry (used to reject trailing or
   truncated data); it is not stored in the file. */
typedef struct {
    /* v1 fields. */
    char magic[4];
    uint16_t version;
    uint16_t kind;
    uint32_t header_size;
    uint32_t image_size;
    uint32_t bss_size;
    uint32_t entry_offset;
    uint32_t relocation_count;
    char name[32];
    /* v2 fields; defaults apply when a v1 header was decoded. */
    uint32_t abi_version;
    uint32_t fw_min; /* packed MAPP_VERSION_PACK triplet */
    uint32_t fw_max; /* packed; MAPP_FW_UNBOUNDED means no upper bound */
    uint16_t target_arch;
    uint32_t required_capabilities;
    uint32_t min_arena_bytes;
    uint32_t max_arena_bytes;
    uint32_t reserved[MAPP_HEADER_RESERVED_WORDS];
    uint32_t file_size;
} mapp_image_header_t;

/* The loader environment an image is checked against. */
typedef struct {
    uint32_t firmware_version; /* packed MAPP_VERSION_PACK triplet      */
    uint32_t capabilities;     /* MAPP_CAP_* bits this build implements */
    uint32_t arena_bytes;      /* arena size the loader will allocate   */
    uint16_t target_arch;      /* MAPP_ARCH_THUMB for RP2040/RP2350     */
} mapp_loader_info_t;

typedef enum {
    MAPP_IMAGE_OK = 0,
    MAPP_IMAGE_BAD_MAGIC,
    MAPP_IMAGE_BAD_VERSION,
    MAPP_IMAGE_BAD_LAYOUT,
    MAPP_IMAGE_BAD_ABI,          /* required ABI version unsupported     */
    MAPP_IMAGE_BAD_FIRMWARE,     /* firmware version outside [min, max)  */
    MAPP_IMAGE_BAD_ARCH,         /* target architecture mismatch         */
    MAPP_IMAGE_BAD_CAPABILITIES, /* a required capability is missing     */
    MAPP_IMAGE_BAD_MEMORY,       /* arena cannot satisfy the requirement */
} mapp_image_status_t;

/* Decode the little-endian on-disk header into `out`. Handles both the
   v1 (60-byte) and v2 (128-byte) layouts; `raw` must be at least
   MAPP_HEADER_SIZE_V1 bytes, and the v2 fields are only read when the
   header declares format version 2. */
void mapp_image_parse_header(mapp_image_header_t *out, const uint8_t raw[MAPP_HEADER_SIZE]);

/* Check the magic and version, then every size, offset, and count against
   the arena and the file length, and finally the declared ABI, firmware,
   architecture, capability, and memory requirements against `info`. */
mapp_image_status_t mapp_image_validate(const mapp_image_header_t *header,
                                        const mapp_loader_info_t *info);

/* True when `version` is a file format version this loader accepts. */
bool mapp_image_format_supported(uint16_t version);

typedef enum {
    MAPP_RELOC_OK = 0,
    MAPP_RELOC_BAD_OFFSET, /* unaligned, or outside the image */
    MAPP_RELOC_BAD_TARGET, /* points outside image + bss */
} mapp_reloc_status_t;

/* Add `base_address` to each relocated word. Offsets and targets are checked
   against 64-bit sums so a crafted header cannot wrap past the arena. */
mapp_reloc_status_t mapp_image_apply_relocations(uint8_t *image, uint32_t image_size,
                                                 uint32_t bss_size, const uint32_t *offsets,
                                                 uint32_t count, uint32_t base_address);
