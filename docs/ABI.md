# Pico/OS BITE Application ABI

**BITE — Badger Instruction Transfer Executable.** Pico/OS 3.0 prefers the `.bite` suffix. Legacy `.mapp` files remain recognized; the binary magic remains `MAPP`, and the ABI, format versions and package index kind `mapp` are unchanged. A suffix change does not repair incompatible legacy binaries. Physical compatibility remains a release qualification gate.

This document is the normative contract for native `.bite` applications. It
is written directly from the verified implementation. The executable
counterpart is [`picocalc/src/mapp.h`](../picocalc/src/mapp.h): its type
definitions, constants, and compile-time assertions define the binary layout,
and its comments define the semantics. Where the two could disagree, this
document and `mapp.h` are normative together; firmware internals may evolve
independently.

## 1. Scope and non-goals

A `.bite` file is a relocatable native application loaded from the microSD
card into a per-launch RAM arena. Native applications run with the same
privileges as firmware: **the format is not a sandbox and provides no memory
isolation**. Only run applications from sources you trust.

This contract covers:

- the on-disk container format and its versioning;
- the in-memory application API (the import table);
- the calling convention applications are compiled and called with;
- capability discovery and required-vs-optional services;
- loader validation and rejection behaviour;
- memory ownership and lifecycle.

Non-goals: process isolation, enforced resource limits beyond the bounded
arena and surface budget, privilege separation, signing, and cross-processor
binary compatibility guarantees.

## 2. Terminology

- **`.bite`** — the relocatable native application container.
- **Loader** — `picocalc/src/mapp.c`, the firmware half that reads, validates,
  relocates, and executes a `.bite` file.
- **Image** — the code/data bytes loaded into the arena.
- **Arena** — the per-launch `malloc`ed 16 KiB region holding image + BSS.
- **Import table** — `mapp_api_t`, the function-pointer table passed to the
  application entry point.
- **Capability** — a `MAPP_CAP_*` bit reported by `capabilities()`.

## 3. Version policy

Three version numbers are deliberately distinct. Do not conflate them.

| Name | Where | Meaning | Current |
| --- | --- | --- | --- |
| Firmware version | `VERSION` (semver), `MAPP_FW_*` build defines | The Pico/OS release. | `2.9.1` |
| File format version | header `version` | The `.bite` container layout. | `2` |
| ABI version | header `abi_version`, API `version`, `MAPP_API_VERSION` | The import-table revision. | `3` |

- **Firmware version** is `MAJOR.MINOR.PATCH`, compared numerically as the
  packed value `(major << 16) | (minor << 8) | patch`.
- **File format version** changes only when the on-disk header layout
  changes. Format v1 (the 60-byte header) remains loadable; format v2 adds
  the explicit contract fields. A loader accepts
  `MAPP_FORMAT_VERSION_MIN .. MAPP_FORMAT_VERSION`.
- **ABI version** changes only when the import table gains new slots
  (append-only). A loader implements every slot of its advertised ABI
  version; an application must declare the ABI version it needs and must test
  optional slots at run time.

### Revision policy

- The import table grows by appending. Published slots are never reordered,
  removed, resized, or repurposed.
- A format revision may add fields **after** the current header or claim a
  reserved word; it never moves existing fields. Reserved words must be zero,
  so a loader can tell an old binary from a binary written for a future
  revision.
- ABI and format versions are integers, not firmware versions. An ABI bump is
  backward compatible: an app built for ABI `n` runs on a loader advertising
  ABI `>= n`.
- No silent binary incompatibility is ever introduced. When a change would
  break an already-published binary it is a new format/ABI version, and old
  binaries keep loading through the legacy path.

## 4. On-disk file format

All integers are little-endian. The file is, in order:

```text
[ header ][ relocation table ][ image ]
```

### Header

The v2 header is 128 bytes, `__attribute__((packed))`. The first 60 bytes are
byte-identical to the v1 header, which a v1 file uses in full.

| Offset | Size | Type | Field | Notes |
| --- | ---: | --- | --- | --- |
| 0 | 4 | `char[4]` | `magic` | ASCII `"MAPP"` |
| 4 | 2 | `uint16_t` | `version` | file format version (1 or 2) |
| 6 | 2 | `uint16_t` | `kind` | `1` = Thumb native, `2` = bytecode |
| 8 | 4 | `uint32_t` | `header_size` | `60` (v1) or `128` (v2) |
| 12 | 4 | `uint32_t` | `image_size` | loaded code + data bytes |
| 16 | 4 | `uint32_t` | `bss_size` | zeroed bytes following the image |
| 20 | 4 | `uint32_t` | `entry_offset` | byte offset of the entry point |
| 24 | 4 | `uint32_t` | `relocation_count` | `R_ARM_ABS32` slot count |
| 28 | 32 | `char[32]` | `name` | NUL-padded launcher title |
| 60 | 4 | `uint32_t` | `abi_version` | required table version |
| 64 | 3 | `uint8_t[3]` | `fw_min_{major,minor,patch}` | minimum firmware (inclusive) |
| 67 | 3 | `uint8_t[3]` | `fw_max_{major,minor,patch}` | maximum firmware (exclusive) |
| 70 | 2 | `uint16_t` | `target_arch` | `1` = Cortex-M0+ Thumb |
| 72 | 4 | `uint32_t` | `required_capabilities` | `MAPP_CAP_*` mask |
| 76 | 4 | `uint32_t` | `min_arena_bytes` | smallest usable arena |
| 80 | 4 | `uint32_t` | `max_arena_bytes` | `0` = unbounded |
| 84 | 44 | `uint32_t[11]` | `reserved` | must be zero |

Field values are validated before execution; see §12.

### Relocation table

`relocation_count` little-endian `uint32_t` entries follow the header. Each is
a byte offset into the image of a word to relocate. During load the loader
adds the arena base address to each word. The packer emits only
`R_ARM_ABS32`/`R_ARM_TARGET1` relocations.

## 5. Payload, BSS and entry point

`image_size` bytes follow the relocation table. For `kind == 1` (Thumb), the
image is the ELF `.app_image` section content linked at address zero (code,
read-only data, and initialized data together); `bss_size` zeroed bytes
follow it in memory. For `kind == 2` (bytecode), there are no relocations and
no BSS, and the entry offset marks the start of the instruction stream.

The whole file must be exactly
`header_size + relocation_count * 4 + image_size` bytes. Compile-time
assertions in `mapp.h` pin the header size and every published offset, and
pin every import-table slot boundary for 32-bit pointer targets.

## 6. Relocation contract

- The linker script (`tools/sdk/app.ld`) links the image at address zero with
  `.app_image` followed by `.app_bss`.
- The packer collects `R_ARM_ABS32`/`R_ARM_TARGET1` relocations that target
  `.app_image` and stores their offsets in the header's relocation table.
- At load the loader adds the arena base address to each referenced word.
  Offsets must be 4-byte aligned and inside the image; each target must be
  inside image + BSS. A single invalid relocation rejects the whole image
  before any write, so a failing image is never half-relocated.
- Other allocated ELF sections are rejected by the packer.

## 7. Import table (`mapp_api_t`)

The loader passes one `const mapp_api_t *` to `mapp_main`. The table is a
sequence of function pointers. `size` is the number of bytes the loader
filled in; `version` is the table revision the loader implements. An
application must check both, and must test a capability bit **and** the
matching function pointer before calling an optional service.

| Offset (32-bit) | Field | Version | Capability |
| ---: | --- | ---: | --- |
| 0 | `size` | all | — |
| 4 | `version` | all | — |
| 8 | `display_clear` | v1 | DISPLAY |
| 12 | `display_putc` | v1 | DISPLAY |
| 16 | `display_print` | v1 | DISPLAY |
| 20 | `display_set_cursor` | v1 | DISPLAY |
| 24 | `display_set_color` | v1 | DISPLAY |
| 28 | `display_columns` | v1 | DISPLAY |
| 32 | `display_rows` | v1 | DISPLAY |
| 36 | `keyboard_read` | v1 | KEYS |
| 40 | `keyboard_try_read` | v1 | KEYS |
| 44 | `keyboard_read_line` | v1 | KEYS |
| 48 | `file_open` | v1 | FILES |
| 52 | `file_read` | v1 | FILES |
| 56 | `file_close` | v1 | FILES |
| 60 | `file_list` | v1 | FILES |
| 64 | `file_write` | v1 | FILES |
| 68 | `file_remove` | v1 | FILES |
| 72 | `file_mkdir` | v1 | FILES |
| 76 | `timer_millis` | v1 | TIMER |
| 80 | `timer_sleep` | v1 | TIMER |
| 84 | `network_available` | v1 | NETWORK |
| 88 | `network_resolve` | v1 | NETWORK |
| 92 | `network_http_get` | v1 | NETWORK |
| 96 | `capabilities` | v2 | — |
| 100 | `yield` | v2 | YIELD |
| 104 | `gfx_create` | v2 | GFX |
| 108 | `gfx_destroy` | v2 | GFX |
| 112 | `gfx_clear` | v2 | GFX |
| 116 | `gfx_pixel` | v2 | GFX |
| 120 | `gfx_hline` | v2 | GFX |
| 124 | `gfx_vline` | v2 | GFX |
| 128 | `gfx_rect` | v2 | GFX |
| 132 | `gfx_fill_rect` | v2 | GFX |
| 136 | `gfx_char` | v2 | GFX |
| 140 | `gfx_blit` | v2 | GFX |
| 144 | `gfx_palette` | v2 | GFX |
| 148 | `gfx_invalidate` | v2 | GFX |
| 152 | `gfx_present` | v2 | GFX |
| 156 | `audio_tone` | v2 | AUDIO |
| 160 | `audio_stop` | v2 | AUDIO |
| 164 | `audio_note` | v3 | AUDIO_MIXER |
| 168 | `audio_voice_stop` | v3 | AUDIO_MIXER |

### Service semantics

- **Console**: `display_clear` clears the panel; `display_putc`/`print` write
  text; cursor and colour calls affect subsequent text.
- **Keyboard**: `keyboard_read` blocks for one key; `keyboard_try_read` is
  non-blocking and returns `-1` when none is pending; `keyboard_read_line`
  is blocking line input into a caller buffer.
- **Files**: `file_open` returns a small integer handle or `-1`; only
  `MAPP_FILE_READ` is currently defined. `file_read` returns bytes read,
  `0` at end of file, or `-1`; `file_close` releases the handle. `file_list`
  enumerates a directory through `mapp_dir_entry_fn`. `file_write`,
  `file_remove`, and `file_mkdir` operate on paths relative to the working
  directory (absolute paths are honoured).
- **Timer**: `timer_millis` is milliseconds since boot; `timer_sleep` blocks.
- **Network**: present only when `MAPP_CAP_NETWORK` is set (Pico 2 W).
  Offline applications must not depend on it.
- **Lifecycle**: `yield` services the watchdog and background workers; call it
  at least every couple of seconds in long loops, every frame for audio or
  network applications.
- **Graphics**: `gfx_create` allocates an 8-bit indexed surface (up to
  320x320) from a bounded arena and returns `NULL` on failure. Surfaces are
  freed automatically on return; `gfx_destroy` releases one early. Drawing
  calls clip; `gfx_present(surface, x, y)` pushes the dirty rectangle to the
  panel, and `gfx_invalidate` forces a full resend. `gfx_palette` recolours
  one entry of the app-wide 256-entry palette.
- **Audio**: `audio_tone` queues a tone (non-blocking); `audio_stop` stops
  it. `audio_note` starts one of four mixer voices with an AD envelope;
  `audio_voice_stop` begins its release. Test `MAPP_CAP_AUDIO_MIXER` first.

## 8. Calling convention

- **ISA**: Arm Thumb (Thumb-1) for Cortex-M0+ (RP2040) and, in its
  Thumb-compatible mode, Cortex-M33 (RP2350). The entry point is called with
  bit 0 of the address set (Thumb state); the stored `entry_offset` is
  therefore even.
- **Procedure call standard**: Arm AAPCS32.
  - 4-byte-aligned stack at public interfaces; AAPCS 8-byte alignment for
    external calls is satisfied by the loader.
  - Callee-saved registers: `r4`–`r11` (and `r9` as platform register where
    configured). Caller-saved: `r0`–`r3`, `r12`, `lr`.
  - Pointers are 32-bit. `int`/`long` are 32-bit. `size_t` and `uintptr_t`
    are 32-bit on the target.
  - Structures are passed by pointer; none cross the boundary by value.
- **Entry**: `int32_t mapp_main(const mapp_api_t *api, int32_t argc, char **argv)`.
  - `argv[0]` is the on-card path (`/apps/NAME.mapp`); `argv` is valid only
    until `mapp_main` returns.
  - Returning ends the application; there is no process model and no
    forced-stop. A negative return is reported as an application error.
- **Termination**: applications **must return** from `mapp_main`. The loader
  reclaims the arena, open file slots, and graphics surfaces on return.
- **No floats, no variadics**: the ABI defines no floating-point or variadic
  calls. Floating point is not used across the boundary.
- **Callbacks**: the only callbacks are the `mapp_dir_entry_fn` used by
  `file_list`; it is called synchronously on the caller's core during the
  call and must not re-enter the API recursively beyond the documented
  services.
- **Interrupts and concurrency**: applications run on Core 0. Firmware
  services may marshal work to Core 1 synchronously (LCD, network); the call
  does not return until the work is complete, so caller buffer lifetimes are
  honoured. Applications must not assume a service is re-entrant.
- **RP2040 vs RP2350**: both targets use the same ABI and format, but the
  available heap and therefore the practical arena/surface sizes differ.
  Binary compatibility across the two processors is not promised.

## 9. Application lifecycle and memory ownership

- The loader allocates one arena per launch and frees it on return. The
  image, its relocations, and its BSS live in the arena; BSS is zeroed.
- Buffers passed **to** the application (e.g. `argv`, directory-entry names,
  `file_read` destinations) are owned by the caller and only valid for the
  duration of the call.
- Buffers the application passes **in** must remain valid for the duration of
  the call; no service retains a pointer after it returns.
- Graphics surfaces are allocated by the loader and released when
  `mapp_main` returns; `gfx_destroy` only releases one early.
- File handles are released when the application returns or when
  `file_close` is called.

## 10. Capabilities

`capabilities()` returns a bitmask of `MAPP_CAP_*`:

| Bit | Name | Meaning |
| ---: | --- | --- |
| 0 | `DISPLAY` | console display services |
| 1 | `FILES` | FAT file services |
| 2 | `KEYS` | keyboard services |
| 3 | `NETWORK` | Wi-Fi/DNS/HTTP (Pico 2 W only) |
| 4 | `TIMER` | millisecond timer |
| 5 | `GFX` | indexed graphics surfaces |
| 6 | `AUDIO` | tone output |
| 7 | `YIELD` | lifecycle yield |
| 8 | `AUDIO_MIXER` | 4-voice mixer |

Two negotiation layers exist:

1. **Declarative (header)**: a v2 header lists `required_capabilities`. The
   loader rejects the application before execution if any required bit is not
   implemented.
2. **Dynamic (API)**: an application queries `capabilities()` and tests each
   optional pointer before use, so one binary can adapt to a loader with a
   smaller feature set.

A missing required capability is an actionable error, never a silent
degradation. Offline applications must not require `MAPP_CAP_NETWORK`.

## 11. Stable error registry

- Functions return `0` for success and a negative value for failure unless
  the table documents otherwise (e.g. `keyboard_try_read` returns `-1` when
  no key is pending; `gfx_create` returns `NULL` on exhaustion).
- A negative return from `mapp_main` is reported as an application error.
- A malformed instruction or stack underflow in a bytecode module stops the
  module and is reported through the launcher.

Loader rejection reasons (reported through the launcher):

| Status | Diagnostic |
| --- | --- |
| `MAPP_IMAGE_BAD_MAGIC` | not a .mapp file |
| `MAPP_IMAGE_BAD_VERSION` | unsupported file format version |
| `MAPP_IMAGE_BAD_LAYOUT` | corrupt or truncated header |
| `MAPP_IMAGE_BAD_ABI` | unsupported ABI version |
| `MAPP_IMAGE_BAD_FIRMWARE` | firmware version is out of range |
| `MAPP_IMAGE_BAD_ARCH` | built for another processor |
| `MAPP_IMAGE_BAD_CAPABILITIES` | missing required capability |
| `MAPP_IMAGE_BAD_MEMORY` | needs more memory than this board has |

## 12. Ordered loader acceptance predicate

Before any image byte is executed the loader validates, in order:

1. `magic` equals `"MAPP"`;
2. `version` is a supported format version;
3. `kind` is a known kind;
4. `header_size` matches the published layout for that version;
5. `image_size` is non-zero and `image_size + bss_size` fits the arena
   (`MAPP_IMAGE_ARENA_MAX`, 16 KiB);
6. `relocation_count` is within `MAPP_IMAGE_RELOC_MAX`;
7. `entry_offset` is inside the image (and even for Thumb);
8. the file length is exactly `header_size + relocation_count*4 + image_size`
   (rejects truncation and trailing data);
9. bytecode images declare no relocations or BSS;
10. for v2 headers: `abi_version` is supported, `target_arch` matches,
    `required_capabilities` are implemented, the firmware version lies in
    `[fw_min, fw_max)`, the arena satisfies `[min_arena_bytes,
    max_arena_bytes]`, and every reserved word is zero.

All size arithmetic is performed in 64 bits so a crafted header cannot wrap
past the arena. Relocation offsets and targets are validated before a single
write.

## 13. Security limitations

`.bite` execution is native execution. The ABI provides:

- header and relocation validation (malformed metadata cannot cause unsafe
  memory access);
- version, architecture, capability, and memory negotiation;

It does **not** provide:

- memory isolation or a sandbox;
- enforced resource limits beyond the bounded arena and surface budget;
- privilege separation;
- attestation or signing (see `mpkg` SHA-256 verification for transport
  integrity of installed artifacts).

## 14. Compatibility guarantees

The SDK (`tools/sdk`) compiles against `picocalc/src/mapp.h`. An application
built today:

- runs on a loader advertising `MAPP_API_VERSION >= 3`;
- can be loaded from a format v2 header, and the loader still accepts v1
  headers from earlier toolchains;
- must test optional capabilities before using optional services;
- must not retain pointers past the documented lifetimes.

The packer (`mapp_pack.py`) emits a v2 header with `abi_version = 3`, no
required capabilities, no firmware bounds, architecture `THUMB`, and zeroed
reserved words. A minimal application may require only the v1 prefix by
declaring `abi_version = 1` in its header.

## 15. Extension and deprecation policy

- **Extension**: append import slots and bump `MAPP_API_VERSION`; add
  capability bits; optionally claim zeroed header reserved words with a
  format-version bump.
- **Deprecation**: a service may be documented as deprecated but its slot is
  never removed. Loaders keep implementing it, returning a defined error when
  the underlying hardware is gone.
- **Never** repurpose a slot: a published slot number always means the same
  function signature.

## 16. Reference toolchain

- Compiler: `arm-none-eabi-gcc`, `-mcpu=cortex-m0plus -mthumb -mfloat-abi=soft`,
  C11, `-ffreestanding -nostdlib`.
- Linker: `tools/sdk/app.ld` (image at zero, `.app_image` + `.app_bss`).
- Packer: `tools/sdk/mapp_pack.py` (Python 3).
- Host tests: system `cc` with `-fsanitize=address,undefined`.
- Simulator: host `cc` compiling `tools/sim/runtime.c` plus the real
  `core/gfx.c` and `core/mixer.c`.

## 17. Qualification requirements

`tools/sdk` builds four genuine `.bite` applications:

- **`hello`** — application identity, ABI/firmware compatibility, execution.
- **`abi_layout_probe`** — prints `mapp_api_t` and header sizes and the
  pinned offsets, guarded by compile-time assertions.
- **`abi_cap_probe`** — prints the detected `MAPP_CAP_*` capabilities.
- **`abi_import_probe`** — exercises every import slot, skips optional calls
  correctly, and checks error paths.

Host regression tests cover header parsing and validation, the v2 contract
checks (ABI, firmware, architecture, capabilities, memory, reserved words),
and Thumb relocation. Physical PicoCalc qualification requires the
established hardware workflow and maintainer authorization; the separate
RP6502 Gizmo is out of scope.

## 18. Normative references

- [`picocalc/src/mapp.h`](../picocalc/src/mapp.h) — executable ABI definition.
- [`picocalc/src/core/mapp_image.h`](../picocalc/src/core/mapp_image.h) and
  [`mapp_image.c`](../picocalc/src/core/mapp_image.c) — header decoding,
  validation, and relocation.
- [`picocalc/src/mapp.c`](../picocalc/src/mapp.c) — the firmware loader.
- [`tools/sdk/mapp_pack.py`](../tools/sdk/mapp_pack.py) — the packer.
- [`tools/sdk/README.md`](../tools/sdk/README.md) — SDK usage.
- Arm AAPCS32 and the Cortex-M0+ technical reference manual (external).

## Future development

The following are identified as desirable but not yet part of the contract:

- A `board()` import returning `RP2040` / `RP2350` / `RP2350_W`, so an app
  can adapt to the processor at run time.
- A `memory_free()` import reporting free application heap.
- Any capability bits beyond `MAPP_CAP_*` bits 0–8 would accompany those
  imports.

These would be added append-only, with a new ABI version and new capability
bits, and would not change existing slots or header offsets.
