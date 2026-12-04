# BITE development (Pico/OS 3.0)

- Prefer .bite native executable filenames; retain .mapp recognition and existing binary magic/ABI.
- SDK, developer deploy tools and Hub publish BITE artifacts; legacy package index kind remains compatible.

# Changelog

All notable changes to **Pico/OS** are documented here.

## Unreleased

- Name the native command interpreter RASH (Ratel Shell); update startup banner, help and documentation without changing command semantics.

- Pico/OS branding and PicoOS build artifacts.
- Existing release assets, SD-card data formats and application ABI remain compatible.
- GitHub repository rename and new firmware release are separate maintainer decisions.
The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [3.0.0] - Unreleased

- Pico/OS branding and Honey Badger Universe LLC boot artwork with progress milestones.
- Native `.bite` application discovery alongside legacy `.mapp` files, using the shared executable container and versioned ABI.
- Bounded keyboard I2C transactions and bus recovery; startup watchdog checkpoints.
- Dynamic BASIC program storage and Paint canvas allocation; graceful allocation failure instead of SDK panic.
- Paint: 16 colors, 304 × 208 canvas on RP2350, adjustable brush, eraser, contrast-aware cursor, packed drawing files and bulk SD saving.
- Correct native keyboard arrow mapping.
- Pico 2 W networking recovery changes and reduced diagnostic output.
- Hardware smoke tests: Wi-Fi, native graphics (Plasma and TesseraGrid), application transfer and basic shell operation. Paint and BASIC accepted by the hardware tester; other-board qualification remains pending.
- SDK patch and pinned build instructions in `picocalc/sdk-patches/README.md`.

## [2.9.1] - 2026-11-30

### Fixed

- **`reboot` was a no-op** — SDK 2.x `watchdog_reboot()` re-arms the watchdog
  and returns (SDK 1.x hung), so the shell's main loop immediately re-armed
  the 100 ms timeout and the reset never fired. `cmd_reboot()` and the HAL
  reboot adapter now hang in `__wfi()` after re-arming so the reset can
  complete.
- **Lint guard in the LFN encoder** — explicit null check in `lfn_encode_slot`
  for the clang analyzer (no runtime behavior change).

## [2.9.0] - 2026-11-30

### Security

- **Public trust model** — `SECURITY.md` now states the real trust
  boundaries: native `.mapp` modules run with firmware privileges (loader
  validation is defense-in-depth, not a sandbox), the launcher and
  `mpkg install` run them, interpreted languages are not isolation
  boundaries, `mpkg` is integrity-checked rather than signed, and
  serial/network input is untrusted. No isolation claims are made.

### Fixed

- **`mpkg` transaction safety** — a failed or interrupted upgrade no longer
  deletes the previous working package (downloads to a staged `.tmp` file,
  verifies size and SHA-256, then swaps); the declared size is mandatory and
  capped at 1 MiB; duplicate index names are rejected; and install-state
  paths outside `/apps`, `/themes`, or `/bin` are ignored.

### Changed

- **Resource reporting** — the size gate now also reports each target's
  link-time heap budget, so a BSS increase that silently shrinks the heap is
  visible.
- **CI** — the build and quality workflows now declare minimal
  `contents: read` permissions.
- **Tests** — added deterministic fuzz coverage (ASan/UBSan) for the MAPP
  header/relocation parsers, the LFN decoder, and the package index parser.

## [2.8.1] - 2026-11-30

### Fixed

- **VFAT long-file-name writing** — the FAT driver could not create, rename,
  or atomically replace files whose names do not fit the 8.3 scheme (for
  example the 4-character `.mapp` extension). It now writes proper VFAT LFN
  entries with a unique 8.3 alias, and deletes/renames the associated LFN
  slots, so applications can be deployed on-device with `put`, `base64 -d`,
  `write`, and the file manager instead of only from a PC-prepared card.
- **Watchdog during SD work** — the FAT sector-I/O boundary and the SD
  card-init retry loop now feed the watchdog, so long bit-banged SD scans
  (`sdinfo`) and a slow first `mount` after a fresh flash no longer reset
  the device.
- **ABI layout probe output** — the SDK `probe_print_u32` helper now prints
  decimal values correctly (it previously emitted the quotient as a single
  digit and dropped the remainder), so `abi_layout_probe` reports the true
  header/table sizes and slot offsets on the target.

## [2.8.0] - 2026-11-30

### Added

- **Formal application ABI contract (format v2)** — a normative
  [`docs/ABI.md`](ABI.md) and hardened loader define the `.mapp` binary
  interface: a 128-byte v2 header carrying the required ABI version, firmware
  version range, target architecture, required capabilities, arena bounds,
  and reserved words (the legacy 60-byte v1 header still loads); the import
  table keeps its published v3 slots with compile-time layout assertions; and
  the loader now rejects incompatible images with specific diagnostics. The
  SDK packer emits v2 headers, and `abi_layout_probe`, `abi_cap_probe`, and
  `abi_import_probe` qualification apps are built alongside the samples.
- **Honey Badger Arcade** — graphical `tetris` and the new `galaga`
  fixed-screen arcade shooter, both playable entirely from the keyboard.
- **HB Link** — an optional local-first host companion for live USB-serial
  shell access, byte-verified YMODEM transfers, and preservation bundles;
  the firmware remains fully independent without it. See
  [`docs/HB-LINK.md`](HB-LINK.md).

## [2.7.0] - 2026-11-29

### Added

- **First-boot setup wizard** — a fresh card now opens `setup`, which names
  the device, picks a palette, sets the backlight, and offers Wi-Fi. `Esc`
  keeps the defaults, the name is validated as it is typed, and the answers
  are written to `/SETTINGS.CFG`. The device name appears on the dashboard
  and in `sysinfo`.
- **Searchable launcher** — icons, category tags, fuzzy search over titles
  and command names, and a recent-apps list at the top persisted to
  `/RECENTS.TXT`.
- **`plot EXPR`** — graphs an integer expression of `x` on the graphics
  surface with automatic scaling.
- **App graphics and polyphonic audio (ABI v3)** — indexed-colour surfaces,
  sprites, dirty-rectangle presents, and a 4-voice PWM mixer exposed to
  `.mapp` apps, with capability bits and an append-only table.
- **BASIC graphics and sound** — `GR`/`TEXT`, `PSET`, `LINE`, `RECT`,
  `CIRCLE` (and filled variants), `COLOR`, `PEN`, `SHOW`, plus `SOUND`,
  `NOISE`, and `NOSOUND`.
- **Forth graphics and sound** — `gr`/`text`, `pset`, `line`, `rect`,
  `frect`, `circle`, `fcircle`, `color`, `pen!`, `show`, `sound`, `noise`,
  `nosound`, and a `ms` delay word that the documentation had already
  promised but the interpreter lacked.
- **`gfxbench`** — measures full-surface and dirty-rect panel throughput on
  the device, behind the same calls apps use.
- **Host simulator** — `make sim APP=plasma` runs SDK apps natively against
  the same graphics/mixer cores and screenshots the last frame; no
  hardware, no SDL.
- **`mdev` deploy tool** — builds, simulates, and pushes `.mapp` files over
  USB with a tested XMODEM sender; the shell now launches `/apps` files by
  name.
- **Community hub** — `tools/hub/` indexes `mellivora-app` repositories and
  publishes `index.json` plus a static gallery to Pages; `tools/hub/template/`
  is a complete app repository whose tag publishes the `.mapp`, its digest,
  and a simulator screenshot.

## [2.6.0] - 2026-11-02

### Added

- **User-data backup/restore** — version-marked directory snapshots; restore
  never overwrites existing files.
- **Planner transfer and reminders** — validated text import/export and
  today's entries at startup when the software clock is valid.
- **Storage diagnostics and searchable help** — read-only `sdcheck` plus
  `help -k KEYWORD`.
- **Optional serial smoke test** — non-destructive USB-console checks.
- **Verified HTTPS on Pico 2 W** — mbedTLS TLS 1.2 with mandatory CA and
  hostname verification using `/CA.CRT`; a valid clock is required.

## [2.5.0] - 2026-10-22

### Fixed

- **No more silent truncation in editors and copies.** `edit` refuses files
  larger than its buffer or with over-long lines; `hexedit` opens oversized
  files view-only and disables saving; `cp`, `cp -r`, and `mv` stream in
  512-byte chunks instead of copying at most one buffer.
- **`mv` now moves across directories** by streaming a copy and removing
  the source, instead of failing in `rename`.
- **Failures set `$?`** for the common filesystem commands (`mount`, `ls`,
  `cd`, `cat`, `touch`, `write`, `mkdir`, `rm`, `rename`), so `&&`, `||`,
  and the prompt error marker behave correctly.
- **Static analysis now covers the firmware**, including `main.c`, `fat.c`,
  `ui/`, and every `apps/app_*.c` module, using the compile database
  produced by a normal build. Findings fixed: unsafe `strcpy`, dead stores,
  an ineffective widening cast, and two verified analyzer false positives
  annotated with `NOLINT`.
- **`watch` accepts `watch CMD [SECONDS]`** as documented and can run shell
  builtins, not just app-table commands.
- **Wildcards match VFAT long names** and matched names containing spaces
  are quoted automatically.
- **Editor and paint saves stream to disk**, removing 25-33 KB stack frames.
- **Whole-file saves are atomic.** `sys_fwrite` writes to a temp file in the
  target directory and renames it over the original, closing the window
  where a reset between unlink and create could lose settings, tasks, or
  history.
- **Journal entries append instead of rewriting the log**, reducing SD
  writes for the most frequently edited productivity file.
- **XMODEM aborts instead of silently dropping data** when the receive
  buffer is full.
- **`cat` no longer appends a blank line** to files that already end with a
  newline; `screenshot` uses the live screen geometry.
- **`ui_header` keeps the title readable** when the right-hand label is
  long, and `ui_notify` writes its message under the LCD lock.

### Added

- **Tiny C loops and loop control** — `for (init; cond; step)` joins
  `while`, with `break` and `continue` honoured by both.
- **BASIC random and clock access** — `RANDOMIZE [seed]` reseeds, and
  `RND` / `TIMER` are usable anywhere an expression is accepted.
- **Stronger `pass` output** — generated passwords now include at least
  one uppercase, lowercase, digit, and symbol, avoid modulo bias, and are
  shuffled so the required classes are not always in the same position.

### Changed

- **Unified visual language** — new `ui/` module provides semantic colour
  roles (text, muted, accent, success, warning, error, border, panel,
  selection, status) mapped through ten themes. `diff` now uses the
  error/success roles instead of fixed red and green. The prompt, status bar,
  `app_*` headers, `ls`, `help`, `settings`, editor feedback, and the
  `home` launcher now share one palette and one menu widget. The file
  browser gained a themed title bar, inverted selection row, aligned
  size column, a key-hint footer, and a bounded preview pane for the
  highlighted file or directory; the editor uses muted line numbers
  and a colour-coded modified/saved status. Default theme is `noir`;
  all previous theme names still work.
- **Modular app layer** — `apps.c` is now a small registry; command
  implementations live in `apps/app_util.c`, `app_settings.c`,
  `app_editor.c`, `app_langs.c`, `app_productivity.c`, `app_games.c`,
  `app_system.c`, `app_builtins.c`, and `app_tools.c`, wired through the
  private `apps/app_internal.h` interface. Dead-code elimination now
  drops unused handlers per object file, shrinking firmware by ~3.5 KB.


### Added

- **`uniq` command** — filter adjacent duplicate lines from a file.
  Supports `-c` (count), `-d` (only duplicates), `-u` (only unique).
- **`less` command** — alias for `pager`; brings the name up to Unix
  convention (tab-completion and `help` both show it).
- **`umount` / `unmount` commands** — safely mark the SD card unmounted
  so it can be hot-removed without filesystem corruption.
- **Dot-source (`. FILE`)** — execute a script file in the current
  shell session; full alias for `script`.
- **`time COMMAND`** — measure elapsed wall-clock time for any command
  and print `real  N.NNN s` afterwards.
- **`repeat N COMMAND`** — run a command N times (max 1000); honours
  Ctrl-C interruption.
- **`printf FORMAT [ARGS...]`** — formatted output supporting `%d`, `%u`,
  `%x`, `%X`, `%s`, `%%`; recognises `\n` and `\t` in the format string.
- **`$?` last-exit variable** — expands to 0 after a successful command
  or 127 after an unknown command; usable anywhere `$NAME` is accepted.
- **`base64` command** — encode a file to standard Base64 output; `-d`
  flag decodes back.
- **`crc32` command** — compute CRC-32/ISO-HDLC checksum of a file,
  printed as 8 hex digits.
- **Minesweeper game** (`minesweeper` / `mines`) — 9×9 grid, 10 mines.
  Arrow keys to move cursor; Enter to reveal; `f` to toggle flag; `r` to
  restart; `q` to quit.
- **2048 game** (`2048`) — 4×4 sliding-tile puzzle.  Arrow keys slide
  tiles; tiles merge when equal; aim for 2048.
- **New BASIC samples**: `bounce.bas` (bouncing ball), `roman.bas`
  (Roman numerals 1–20), `stats.bas` (mean/min/max/range), `loan.bas`
  (loan amortisation table).
- **New TinyC samples**: `roman.tc`, `stack.tc` (stack via array),
  `sieve2.tc` (primes up to 100).
- **Ctrl-W** word-delete — deletes the word to the left of the cursor in
  the shell input line (complements existing Ctrl-A/E/K/U/L/R bindings).
- **Scripting upgrades** — `script FILE` and `. FILE` now execute each line
  through the full shell dispatcher, so variables, aliases, `;`/`&&`/`||`,
  redirection, pipes, and wildcards work inside scripts. Nested scripts are
  limited to four levels.
- **Arithmetic expansion** — `$((EXPR))` is evaluated before dispatch,
  including shell variables and integer comparisons/bitwise operators.
- **Wildcard expansion** — unquoted `*`, `?`, `[abc]`, and `[!abc]` patterns
  run the command once per match (up to 16). `find -name` also accepts these
  patterns.
- **`read [-p TEXT] NAME...`** — read a line into one or more shell
  variables.
- **`which` / `type`** — locate a shell command, app, alias, or file.
- **`expr EXPR`** — evaluate an integer expression from the shell.
- **Startup profile and prompt** — `/PROFILE.CFG` runs at boot, and the
  `PROMPT` variable supports `%c` (cwd), `%t` (time), `%b` (battery),
  `%w` (WiFi), and `%%`.
- **VFAT long file names (read-only)** — `ls` and the `browse` file
  browser display long names, and file/directory paths may use them.
  Lookup matches long names first, then falls back to the 8.3 alias.
  Creating or renaming to a long name still stores an 8.3 alias.
- **General pipelines** — `cmd1 | cmd2 | cmd3` exchanges data through two
  bounded RAM buffers. `cmd | more` keeps the streaming pager for large
  outputs. Text commands accept `-` or an omitted file to read the
  upstream stage.
- **`tr [-d] SET1 [SET2] [FILE]`** — translate or delete characters with
  ranges (`a-z`) and escapes (`\n`, `\t`, `\xNN`).
- **`sed s/OLD/NEW/[g] [FILE]`** — literal line substitution; reads from a
  file or the pipeline.
- **`md` / `markdown`** — render headings, lists, quotes, code fences, and
  links for the LCD.

### Added (engineering)

- **Host unit tests** — `make test` builds the pure modules with the
  system compiler and runs the parser/path/name suites under ASan/UBSan.
- **Static analysis and formatting** — `make lint` (clang-tidy) and
  `make format-check` (clang-format) cover `src/core` and the tests.
- **`make size-baseline` / `make size-gate`** — reproducible size
  baselines and an enforceable regression gate.

### Changed

- **Testable core modules** — extracted the expression evaluator, shell
  line parsing (`$VAR`, `;`/`&&`/`||`, redirection, pager pipes), path
  joining/canonicalisation, 8.3 name conversion, and the simple regex
  matcher into `picocalc/src/core/`. Firmware behaviour is unchanged.
- **Shared console and audio modules** — `console_read_line()` and
  `audio_beep()` now back both the app layer and the production HAL, so
  the HAL's `read_line` and `beep` slots are no longer `NULL`.
- **Warnings are errors** — every Mellivora source is compiled with
  `-Wall -Wextra -Wshadow -Wundef -Werror` (`-DMELLIVORA_WERROR=OFF`
  opts out). Pico SDK sources are excluded from the strict flags.
- **Real size gate** — CI checks flash and RAM budgets for each target
  and fails on growth beyond the committed baselines.

### Fixed

- **Redirection captures app output** — output written through
  `sys_print`/`sys_putchar` is now routed through the shell capture hook,
  so `cmd > FILE` and pipeline stages include app output, not just shell
  builtins.
- **RP2350 capacity macros now apply consistently** — `apps.h` and
  `picocalc_hw.h` tested `PICO_RP2350A` before the Pico SDK board header
  defined it, so some translation units silently used the smaller RP2040
  buffer sizes (editor, BASIC store, paint canvas, read buffers) while
  others used the larger RP2350 ones. The checks now also accept the
  platform-level `PICO_RP2350` define, which is present in every compile.
  Pico 2 and Pico 2 W regain their intended capacities and 40 MHz LCD SPI.
- **Pico 2 W freeze with keyboard firmware 1.6** — serialised all
  keyboard-controller I2C access with a cross-core mutex so core0 input
  polling and core1 status-bar battery reads cannot corrupt the I2C
  state machine.  Also hardened bus recovery (de-init, clock SDA free,
  STOP, re-init) and aligned I2C timeouts with the Clockwork reference
  driver.

---

## [2.3.0] - 2026-04-27

First tagged release of the 2.x feature wave covering reliability,
networking, productivity, and CI improvements.

### Added (2.3.0)

- **Versioning** — `MELLIVORA_VERSION` macro baked into builds; new
  `version` command; `uname -a` reports LCD/KBD/SD/UART/WLAN and build
  date; banner shows the active firmware version.
- **Hardware watchdog** (8 s) — serviced during normal operation and long
  blocking tasks to reset the device if execution stalls
  from lockups.
- **Persistent shell history** — saved to `/HISTORY.LOG` and reloaded at
  boot.
- **`shutdown` / `halt` / `poweroff`** — clean shutdown that flushes
  state and halts the CPU.
- **`sleep`** (no args) — display-off low-power mode; any key wakes.
- **Idle backlight dimming** — after 60 s of inactivity.
- **`rm -r` / `rm -R`** — recursive directory removal with confirmation.
- **NTP RTC sync** — `ntp` command sets the software RTC; **boot-time
  auto-sync** runs after WiFi auto-connect when the RTC is unset
  (epoch < 2020); result persisted to `/CLOCK.CFG`.
- **Status bar low-battery warning** — red `[BAT n%!]` when battery < 15
  % and not charging.
- **Multi-AP WiFi credential store** — saves up to 4 networks to
  `/WIFI.CFG`, automatically reconnects to any reachable saved network
  at boot. New subcommands: `wifi saved`, `wifi forget <SSID>`. LRU
  ordering: most recently connected network is tried first.
- **Shell variables** — `set NAME=VALUE`, `unset NAME`, `set` lists all.
  `$NAME` and `${NAME}` are expanded in command lines (single-quoted
  strings preserved literally). 16-slot store.
- **`screenshot` command** — dumps the LCD text buffer to `/SCREEN.TXT`.
- **Calculator hex/bin/oct literals** — `0x..`, `0b..`, `0o..` accepted
  in expressions, including BASIC and TinyC.
- **Stopwatch app** (`stopwatch` / `timer`) — Space=start/stop, L=lap,
  R=reset, Q=quit. Millisecond resolution.
- **Pomodoro app** (`pomodoro [work] [break]`) — 25/5 min default, custom
  durations, backlight-flash chime between phases.
- **Documentation set** — `docs/CHANGELOG.md`, `docs/CONTRIBUTING.md`,
  `docs/ARCHITECTURE.md`, `docs/HARDWARE.md`, `docs/COMMANDS.md`.
- **CI/CD** — `.github/workflows/build.yml` matrix-builds all three
  targets on every push/PR; `.github/workflows/release.yml` publishes
  UF2s + SHA256SUMS on every `v*.*.*` tag; issue and PR templates;
  `make all-targets` builds every variant.

### Changed (2.3.0)

- `cmd_uname` accepts an optional `-a` for verbose output.
- Tab completion includes `shutdown`, `halt`, `poweroff`, `version`,
  `stopwatch`, `timer`, `pomodoro`, `screenshot`, `set`, `unset`.
- `wifi connect` success path now persists credentials so they survive
  reboot and are eligible for auto-connect.
- README, ABOUT, USER_GUIDE language tightened across the doc set.

### Fixed (2.3.0)

- Markdownlint findings (MD022/MD024/MD032/MD040/MD060) across the
  documentation set.
- `make all` previously built only the RP2040 target; CI release now
  uses the new `make all-targets`.

## [2.1.0] - 2025-04 (prior to changelog)

- Persistent CWD across reboots
- Reverse history search (Ctrl-R)
- Ctrl-C cancellation for long-running commands
- `cp -r` — recursive copy
- `dmesg` — kernel log buffer
- Software RTC (`date`, `clock`)

## [2.0.0] - 2025-03 (prior to changelog)

- Multi-target build (RP2040, RP2350, Pico 2W)
- WiFi stack (HTTP, IRC, NTP, DNS, telnet)
- BASIC and Tiny C interpreters
- Editor with line numbers, paint, sprite editor
- Persistent notes/todo/journal/habits/bookmarks
- FAT16/FAT32 read/write driver

## [1.0.0]

- Initial public release
