#pragma once
/*
 * lfn.h — VFAT long-filename decoding and encoding.
 *
 * Pure helpers for turning a sequence of 32-byte LFN directory entries into
 * an ASCII long name, and for encoding an ASCII long name into LFN entries.
 * Non-ASCII code points decode as '?' because the LCD font is ASCII-only.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LFN_MAX_CHARS 255
#define LFN_MAX_SLOTS 20

typedef struct {
    char text[LFN_MAX_CHARS + 1];
    size_t len;
    size_t end_pos;
    bool end_seen;
    uint8_t checksum;
    uint8_t max_seq;
    uint32_t seen_mask;
    bool active;
    bool valid;
} lfn_builder_t;

/* Standard VFAT checksum over an 11-byte 8.3 name. */
uint8_t lfn_checksum(const uint8_t short_name[11]);

void lfn_reset(lfn_builder_t *b);

/*
 * Feed one directory entry. Returns true when `raw` was an LFN entry and was
 * consumed. Non-LFN entries return false so the caller can finish the name.
 */
bool lfn_add_entry(lfn_builder_t *b, const uint8_t raw[32]);

/*
 * Validate the accumulated entries against the 8.3 short name and copy the
 * ASCII long name to `out`. Returns false when the set is incomplete, has a
 * checksum mismatch, or decodes to an empty name.
 */
bool lfn_finish(const lfn_builder_t *b, const uint8_t short_name[11], char *out, size_t cap);

/*
 * Number of 32-byte LFN slots required to store `long_name` (13 UTF-16 code
 * units per slot). Returns 0 for NULL or empty names; capped at LFN_MAX_SLOTS.
 */
uint8_t lfn_slot_count(const char *long_name);

/*
 * Fill one 32-byte LFN directory entry for the given 1-based `seq` of
 * `max_seq` total slots. `long_name` is ASCII; the 0x0000 terminator and
 * 0xFFFF padding are emitted after the final character. `checksum` is the
 * VFAT checksum of the corresponding 8.3 short name.
 */
void lfn_encode_slot(uint8_t raw[32], const char *long_name, uint8_t seq, uint8_t max_seq,
                     uint8_t checksum);
