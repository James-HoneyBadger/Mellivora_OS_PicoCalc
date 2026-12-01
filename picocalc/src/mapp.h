#pragma once

/*
 * mapp.h — the Pico/OS application binary interface (ABI) and `.mapp`
 * container format.
 *
 * This header is the single normative definition shared by the firmware
 * loader, the cross toolchain (`tools/sdk`), the host simulator, and every
 * `.mapp` application. `docs/ABI.md` is the human-readable contract; this
 * file is the executable contract. The two must agree.
 *
 * Conventions (see docs/ABI.md for the full rules):
 *
 *   - All integers crossing the boundary are fixed-width and little-endian
 *     on disk. There are no bitfields, no implicit padding, no native enums,
 *     no serialised pointers, and no variadic or floating-point calls.
 *   - The API table grows by appending only. Never reorder, remove, or
 *     repurpose a slot once published. `size` tells an app how much of the
 *     table exists; `version` tells it which slots were defined by then.
 *   - An app must test a MAPP_CAP_* bit (and the matching function pointer)
 *     before using an optional call.
 *   - The calling convention is the Arm AAPCS for Cortex-M0+ Thumb. See
 *     docs/ABI.md §4.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Version triples                                                      */
/* ------------------------------------------------------------------ */

/* Canonical ABI version. This is the contract revision of the *jump table*
   (mapp_api_t), not the firmware release and not the file format. Bump it
   only when the table gains new slots (append-only) or its layout changes
   (never allowed after publication). */
#define PICOOS_ABI_VERSION 3u
#define MAPP_API_VERSION PICOOS_ABI_VERSION /* legacy alias */
/* Oldest table an app may still accept. A loader at or above this version
   always provides every slot the app can legally call. */
#define PICOOS_ABI_VERSION_MIN 1u
/* Source compatibility for SDK clients built before the Pico/OS rebrand. */
#define MELLIVORA_ABI_VERSION PICOOS_ABI_VERSION
#define MELLIVORA_ABI_VERSION_MIN PICOOS_ABI_VERSION_MIN
#define MAPP_API_VERSION_MIN PICOOS_ABI_VERSION_MIN /* legacy alias */

/* Firmware release is semver "MAJOR.MINOR.PATCH". The header stores each
   component as an 8-bit number so compatibility can be checked without
   parsing a string. The firmware build defines MAPP_FW_*_DEF. */
#define MAPP_FW_MAJOR_DEF 0u
#define MAPP_FW_MINOR_DEF 0u
#define MAPP_FW_PATCH_DEF 0u
#ifndef MAPP_FW_MAJOR
#define MAPP_FW_MAJOR MAPP_FW_MAJOR_DEF
#define MAPP_FW_MINOR MAPP_FW_MINOR_DEF
#define MAPP_FW_PATCH MAPP_FW_PATCH_DEF
#endif

/* ------------------------------------------------------------------ */
/* File format                                                          */
/* ------------------------------------------------------------------ */

/* File format version of the `.mapp` container. Distinguish this from the
   ABI version: format v2 headers carry extra contract fields while still
   describing ABI v1..v4 applications. Format v1 (60-byte header) is still
   accepted for compatibility with already-published binaries. */
#define MAPP_FORMAT_VERSION 2u
#define MAPP_FORMAT_VERSION_MIN 1u

/* App image kind (the `kind` field). */
#define MAPP_KIND_THUMB 1u
#define MAPP_KIND_BYTECODE 2u

/* v1 header size; the first 60 bytes of a v2 header are byte-identical. */
#define MAPP_HEADER_SIZE_V1 60u
/* v2 header size: the v1 prefix plus the explicit contract fields. */
#define MAPP_HEADER_SIZE 128u
/* Reserved trailing words in a v2 header; they must be zero. */
#define MAPP_HEADER_RESERVED_WORDS 11u

/* Target architecture identifiers (the `target_arch` field). */
#define MAPP_ARCH_THUMB 1u /* Arm Cortex-M0+ Thumb, RP2040 and RP2350 */

/* Open flag for mapp_api_t::file_open. Only read is currently defined. */
#define MAPP_FILE_READ 0u

/* Pack a semver triple into one 32-bit number (major << 16 | minor << 8 |
   patch) so firmware and ABI ranges compare without string parsing. */
#define MAPP_VERSION_PACK(major, minor, patch) \
    (((uint32_t)(major) << 16) | ((uint32_t)(minor) << 8) | (uint32_t)(patch))
#define MAPP_VERSION_MAJOR(packed) ((uint8_t)((packed) >> 16))
#define MAPP_VERSION_MINOR(packed) ((uint8_t)((packed) >> 8))
#define MAPP_VERSION_PATCH(packed) ((uint8_t)(packed))
/* Sentinel meaning "no upper firmware bound" for a v2 header. */
#define MAPP_FW_UNBOUNDED 0x00FFFFFFu

/* ------------------------------------------------------------------ */
/* Capabilities                                                         */
/* ------------------------------------------------------------------ */

/* Capability bits reported by mapp_api_t::capabilities() and optionally
   required by a v2 header's `required_capabilities` field. */
#define MAPP_CAP_DISPLAY (1u << 0)
#define MAPP_CAP_FILES (1u << 1)
#define MAPP_CAP_KEYS (1u << 2)
#define MAPP_CAP_NETWORK (1u << 3)
#define MAPP_CAP_TIMER (1u << 4)
#define MAPP_CAP_GFX (1u << 5)
#define MAPP_CAP_AUDIO (1u << 6)
#define MAPP_CAP_YIELD (1u << 7)
#define MAPP_CAP_AUDIO_MIXER (1u << 8)

/* audio_note() waveforms. */
#define MAPP_WAVE_SQUARE 0
#define MAPP_WAVE_TRIANGLE 1
#define MAPP_WAVE_NOISE 2

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* On-disk header                                                       */
/* ------------------------------------------------------------------ */

/* On-disk header, little-endian, packed. v1 used only the first 60 bytes;
   v2 appends the contract fields below the name. `mapp_image_header_t` in
   core/mapp_image.h is the parsed, host-side view of this layout. */
typedef struct {
    /* ---- v1 prefix: do not move or resize any of these ---- */
    char magic[4];            /* offset 0: "MAPP"                          */
    uint16_t version;         /* offset 4: file format version             */
    uint16_t kind;            /* offset 6: MAPP_KIND_*                     */
    uint32_t header_size;     /* offset 8: 60 (v1) or 128 (v2)             */
    uint32_t image_size;      /* offset 12: loaded code + data bytes       */
    uint32_t bss_size;        /* offset 16: zeroed bytes after the image   */
    uint32_t entry_offset;    /* offset 20: byte offset of the entry       */
    uint32_t relocation_count;/* offset 24: R_ARM_ABS32 slot count         */
    char name[32];            /* offset 28: NUL-padded launcher title      */
    /* ---- v2 contract fields ---- */
    uint32_t abi_version;     /* offset 60: required table version (>=4)   */
    uint8_t fw_min_major;     /* offset 64: minimum firmware (inclusive)   */
    uint8_t fw_min_minor;     /* offset 65                                  */
    uint8_t fw_min_patch;     /* offset 66                                  */
    uint8_t fw_max_major;     /* offset 67: maximum firmware (exclusive,   */
    uint8_t fw_max_minor;     /* offset 68:  255.255.255 = unbounded)      */
    uint8_t fw_max_patch;     /* offset 69                                  */
    uint16_t target_arch;     /* offset 70: MAPP_ARCH_THUMB                */
    uint32_t required_capabilities; /* offset 72: MAPP_CAP_* mask          */
    uint32_t min_arena_bytes; /* offset 76: smallest usable arena          */
    uint32_t max_arena_bytes; /* offset 80: 0 = unbounded                  */
    uint32_t reserved[11];    /* offset 84..127: reserved, must be zero    */
} __attribute__((packed)) mapp_header_t;

#ifdef __cplusplus
static_assert(sizeof(mapp_header_t) == MAPP_HEADER_SIZE, "MAPP header layout changed");
static_assert(offsetof(mapp_header_t, version) == 4, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, kind) == 6, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, header_size) == 8, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, image_size) == 12, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, bss_size) == 16, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, entry_offset) == 20, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, relocation_count) == 24, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, name) == 28, "MAPP header v1 prefix changed");
static_assert(offsetof(mapp_header_t, abi_version) == 60, "MAPP header v2 fields changed");
static_assert(offsetof(mapp_header_t, target_arch) == 70, "MAPP header v2 fields changed");
static_assert(offsetof(mapp_header_t, required_capabilities) == 72, "MAPP header v2 fields changed");
#else
_Static_assert(sizeof(mapp_header_t) == MAPP_HEADER_SIZE, "MAPP header layout changed");
_Static_assert(offsetof(mapp_header_t, version) == 4, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, kind) == 6, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, header_size) == 8, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, image_size) == 12, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, bss_size) == 16, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, entry_offset) == 20, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, relocation_count) == 24, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, name) == 28, "MAPP header v1 prefix changed");
_Static_assert(offsetof(mapp_header_t, abi_version) == 60, "MAPP header v2 fields changed");
_Static_assert(offsetof(mapp_header_t, target_arch) == 70, "MAPP header v2 fields changed");
_Static_assert(offsetof(mapp_header_t, required_capabilities) == 72, "MAPP header v2 fields changed");
#endif

/* ------------------------------------------------------------------ */
/* API table                                                            */
/* ------------------------------------------------------------------ */

typedef void (*mapp_dir_entry_fn)(const char *short_name, const char *long_name,
                                  uint32_t size, uint32_t is_dir, void *context);

typedef struct {
    uint32_t size;    /* offset 0: bytes of this table the loader filled  */
    uint32_t version; /* offset 4: table revision (PICOOS_ABI_VERSION) */

    /* ---- v1: console, keyboard, files, timer, network ---- */

    void (*display_clear)(void);
    void (*display_putc)(char ch);
    void (*display_print)(const char *text);
    void (*display_set_cursor)(int32_t x, int32_t y);
    void (*display_set_color)(uint32_t foreground, uint32_t background);
    int32_t (*display_columns)(void);
    int32_t (*display_rows)(void);

    int32_t (*keyboard_read)(void);
    int32_t (*keyboard_try_read)(void);
    int32_t (*keyboard_read_line)(const char *prompt, char *buffer, uint32_t capacity);

    int32_t (*file_open)(const char *path, uint32_t flags);
    int32_t (*file_read)(int32_t handle, void *buffer, uint32_t capacity);
    int32_t (*file_close)(int32_t handle);
    int32_t (*file_list)(const char *path, mapp_dir_entry_fn callback, void *context);
    int32_t (*file_write)(const char *path, const void *buffer, uint32_t length);
    int32_t (*file_remove)(const char *path);
    int32_t (*file_mkdir)(const char *path);

    uint32_t (*timer_millis)(void);
    void (*timer_sleep)(uint32_t milliseconds);

    int32_t (*network_available)(void);
    int32_t (*network_resolve)(const char *hostname, uint32_t *address, int32_t timeout_ms);
    int32_t (*network_http_get)(const char *host, uint16_t port, const char *path,
                                char *buffer, uint32_t capacity, int32_t timeout_ms);

    /* ---- v2: capabilities and lifecycle ------------------------------ */

    /* MAPP_CAP_* bits describing what this loader actually implements. */
    uint32_t (*capabilities)(void);

    /* Service the watchdog and the background workers. Call it at least
       every couple of seconds inside long loops; frame-paced apps that use
       audio or the network should call it every frame. */
    void (*yield)(void);

    /* ---- v2: graphics ------------------------------------------------ */

    /* Allocate an indexed surface. Returns NULL when the arena is exhausted.
       The buffer is freed for you when the app returns; gfx_destroy() only
       releases it early. */
    void *(*gfx_create)(uint16_t width, uint16_t height);
    void (*gfx_destroy)(void *surface);

    void (*gfx_clear)(void *surface, uint8_t color);
    void (*gfx_pixel)(void *surface, int32_t x, int32_t y, uint8_t color);
    void (*gfx_hline)(void *surface, int32_t x, int32_t y, int32_t width, uint8_t color);
    void (*gfx_vline)(void *surface, int32_t x, int32_t y, int32_t height, uint8_t color);
    void (*gfx_rect)(void *surface, int32_t x, int32_t y, int32_t width, int32_t height,
                     uint8_t color);
    void (*gfx_fill_rect)(void *surface, int32_t x, int32_t y, int32_t width, int32_t height,
                          uint8_t color);
    /* Draw an 8x16 glyph of the built-in font at (x, y). */
    void (*gfx_char)(void *surface, int32_t x, int32_t y, char ch, uint8_t color);
    /* Copy `src` to `dst` at (x, y); `transparent` is a palette index to
       skip, or -1 for an opaque copy. */
    void (*gfx_blit)(void *dst, int32_t x, int32_t y, const void *src, int32_t transparent);
    /* Recolour one palette entry; the index is global to the app. */
    void (*gfx_palette)(uint8_t index, uint32_t rgb);
    /* Mark the whole surface as changed (needed after palette-only animation). */
    void (*gfx_invalidate)(void *surface);
    /* Push only the region changed since the previous present to the panel. */
    void (*gfx_present)(void *surface, int32_t x, int32_t y);

    /* ---- v2: audio --------------------------------------------------- */

    /* Queue a tone; returns 0 when accepted. Non-blocking. */
    int32_t (*audio_tone)(int32_t freq_hz, int32_t duration_ms);
    void (*audio_stop)(void);

    /* ---- v3: polyphonic voices ---------------------------------------- */

    /* Start (or restart) voice 0-3 with an AD envelope; returns 0 on
       success. Test MAPP_CAP_AUDIO_MIXER first. */
    int32_t (*audio_note)(int32_t wave, int32_t freq_hz, int32_t duration_ms, int32_t volume,
                          int32_t attack_ms, int32_t release_ms, int32_t voice);
    /* Begin the release phase of one voice. */
    void (*audio_voice_stop)(int32_t voice);
} mapp_api_t;

/* The v1 prefix must never move. If an assert fires, an old binary would
   read a new table through the wrong offsets. size + version are two 32-bit
   words, then the pointer table begins.
   Absolute slot offsets are asserted only on 32-bit pointer targets: that is
   the published ABI (Cortex-M0+). On a 64-bit host the pointer slots are 8
   bytes wide, so the relative ordering below is asserted instead. */
_Static_assert(offsetof(mapp_api_t, display_clear) == 8, "mapp_api_t v1 prefix changed");
_Static_assert(offsetof(mapp_api_t, version) == 4, "mapp_api_t version offset changed");
#if UINTPTR_MAX == 0xFFFFFFFFu
_Static_assert(offsetof(mapp_api_t, file_open) == 48, "mapp_api_t v1 prefix changed");
_Static_assert(offsetof(mapp_api_t, network_http_get) == 92, "mapp_api_t v1 prefix changed");
_Static_assert(offsetof(mapp_api_t, capabilities) == 96, "mapp_api_t v2 prefix changed");
_Static_assert(offsetof(mapp_api_t, audio_note) == 164, "mapp_api_t v3 prefix changed");
_Static_assert(offsetof(mapp_api_t, audio_voice_stop) == 168, "mapp_api_t v3 prefix changed");
_Static_assert(sizeof(mapp_api_t) == 172, "mapp_api_t size changed");
#else
_Static_assert(offsetof(mapp_api_t, file_open) > offsetof(mapp_api_t, keyboard_read_line),
               "mapp_api_t slot order changed");
_Static_assert(offsetof(mapp_api_t, capabilities) > offsetof(mapp_api_t, network_http_get),
               "mapp_api_t slot order changed");
_Static_assert(offsetof(mapp_api_t, gfx_create) > offsetof(mapp_api_t, capabilities),
               "mapp_api_t slot order changed");
_Static_assert(offsetof(mapp_api_t, audio_note) > offsetof(mapp_api_t, audio_tone),
               "mapp_api_t slot order changed");
_Static_assert(offsetof(mapp_api_t, audio_voice_stop) > offsetof(mapp_api_t, audio_note),
               "mapp_api_t slot order changed");
#endif

typedef int32_t (*mapp_entry_fn)(const mapp_api_t *api, int32_t argc, char **argv);

typedef enum {
    MAPP_APP_THUMB = 1,
    MAPP_APP_BASIC,
    MAPP_APP_TINYC,
    MAPP_APP_FORTH,
} mapp_app_kind_t;

typedef struct {
    char filename[256];
    char title[48];
    mapp_app_kind_t kind;
} mapp_app_t;

/* Discovery is refreshed each time the launcher opens. Returns count or a
   negative FAT error. The catalog is owned by the loader and remains valid
   until the next discovery call. */
int32_t mapp_discover(void);
int32_t mapp_catalog_truncated(void);
const mapp_app_t *mapp_catalog_get(uint32_t index);
void mapp_launch(const mapp_app_t *app);

/* Resolve a shell command line to an app in /apps: matches the filename or
   its stem (with or without the extension). Returns true when launched. */
bool mapp_run(const char *name);

#ifdef __cplusplus
}
#endif
