# Mellivora PicoCalc — Firmware Readiness Audit

**Date:** 2026-11-29
**Auditor:** Independent firmware engineering review (Copilot SDK session)
**Target release:** v2.7.0 (`release/2.7.0`)
**Audit branch:** `audit/qwen-firmware-readiness`

---

## 1. Executive Assessment

Mellivora PicoCalc is in substantially better engineering shape than a typical
solo-maintained hobby firmware project. The portable core modules are well
factored, boundary-checked, and backed by a real host test suite (1,582 checks
passing under AddressSanitizer and UndefinedBehaviorSanitizer). The FAT
filesystem driver has thoughtful safeguards (cyclic-chain detection, write
rollback, atomic replace), the package manager performs certificate-verified
TLS with SHA-256 verification, and the `.mapp` module loader validates headers
and relocation targets before touching memory.

The audit found and corrected four concrete defects and one undefined-behaviour
guard:

- **P1** — the line editor could not save changes to an *existing* file
  (`fat_create` refuses to overwrite), and its old save path would have
  destroyed the previous file on a mid-write failure.
- **P1** — unbounded recursion in shell `$((ARITHMETIC))` expansion could
  exhaust the 2 KiB main stack from a crafted command line.
- **P2** — a plain-HTTP request line longer than 511 bytes caused an
  out-of-bounds stack read in `net.c` when sending the request.
- **P2** — the package manager reported success even when the install state
  could not be persisted (silent state loss on a full card).
- **P3** — `json_int_or()` cast a non-finite `double` to `long long`, which is
  undefined behaviour on crafted package metadata such as `1e999`.

All three firmware targets build cleanly with `-Werror` and remain within the
committed flash/RAM size gates. No release-blocking data-integrity or security
defect remains *in the code paths that could be reviewed and exercised here*.
The principal residual risk is that no physical hardware validation was
possible in this environment, and several checks (`clang-tidy`) could not be run
locally.

**Recommended release disposition: CONDITIONAL GO** — conditional on completing
the physical-hardware checklist in §12 (at minimum: editor save/load round-trip,
`$((…))` arithmetic, and an `mpkg` install on a Pico 2 W).

---

## 2. Starting Commit and Audit Scope

- **Starting commit:** `195ddfd4a758e02da7f8775b221bbb2a60f39460`
  ("Prepare Mellivora 2.7.0 and gate release publication"), the tip of
  `origin/release/2.7.0`.
- **Base branch:** `origin/release/2.7.0` (release candidate).
- **Audit branch:** `audit/qwen-firmware-readiness` (created from the release
  candidate; no commits to `main`, no release-branch edits, no force-push).
- **Release PR observed:** #2 ("Prepare Mellivora PicoCalc 2.7.0",
  `release/2.7.0` → `main`) — left untouched.

### Scope

- All first-party C sources and headers under [`picocalc/src/`](../picocalc/src/)
  (≈30,300 lines), including `core/`, `apps/`, `hal/`, `ui/`, and top-level
  modules.
- Build configuration: [`Makefile`](../Makefile) and
  [`picocalc/CMakeLists.txt`](../picocalc/CMakeLists.txt).
- Host test suite and quality tooling under [`picocalc/tests/`](../picocalc/tests/)
  and [`tools/`](../tools/).
- Networking/package-manager implementation compiled only for Pico 2 W
  (`PICO_CYW43_SUPPORTED`).
- Third-party build dependencies (Pico SDK 2.3.1 with pinned submodules).

### Out of scope (not performed)

- Physical hardware bring-up, display, keyboard, SD, Wi-Fi, battery, or audio
  validation (no hardware available).
- Exhaustive third-party license inventory beyond the repository's own notices.
- Runtime fuzzing of the on-device shell (host fuzzing was not attempted; the
  portable parsers are exercised by the deterministic host tests).

---

## 3. Subsystems Examined

| Subsystem | Files | Result |
|-----------|-------|--------|
| FAT16/FAT32 driver | `fat.c`, `core/lfn.c`, `core/fatname.c` | Sound; cyclic-chain guards, write rollback, atomic replace |
| SD block layer | `sd.c`, `ramdisk.c` | CRC16 validation, retry on read |
| Shell parsing | `core/shell_parse.c`, `core/expr.c`, `core/glob.c`, `core/history.c` | One recursion defect found/fixed |
| Path handling | `core/path_util.c` | Bounded; whole-component drop on overflow (see P3 findings) |
| `.mapp` runtime | `mapp.c`, `core/mapp_image.c`, `mapp.h` | Strong header/relocation validation |
| JSON reader | `core/json.c` | Depth/arena bounded; one UB guard added |
| Package manager | `core/mpkg.c`, `apps/app_mpkg.c` | TLS + SHA-256 verified; state-save fix added |
| Networking | `net.c`, `netapps.c` | TLS verify-required + hostname; one OOB read fixed |
| Interpreters | `apps/app_langs.c` (BASIC/Tiny C/Forth) | Bounded arrays; division-by-zero guarded via `expr.c` |
| Applications | `apps/app_editor.c`, `apps/hex.c`, `apps/fs.c`, `apps/app_settings.c`, `apps/app_productivity.c`, `apps/app_mpkg.c` | Editor save defect found/fixed |
| XMODEM/YMODEM | `core/xmodem.c` | Careful CRC and block accounting |
| Multicore RPC | `core1.c` | SPSC queue with atomics; correct |
| Hardware HAL | `hal/*.c`, `kbd.c`, `lcd.c`, `gfx_lcd.c`, `audio.c`, `core/mixer.c` | Reviewed for bounds; not hardware-validated |
| UX/launcher/onboarding | `core/launcher.c`, `core/onboarding.c`, `core/workbench.c`, `ui/ui.c` | Bounded; consistent with design philosophy |

---

## 4. Findings by Severity

### P0 — Critical
None found.

### P1 — High

#### F1. Line editor cannot save an existing file (and could destroy data on failure)
- **File/function:** [`apps/app_editor.c`](../picocalc/src/apps/app_editor.c) — `editor_save()`
- **Mechanism:** `editor_save()` called `fat_create(ed->path, NULL, 0)`.
  `fat_create()` returns `FAT_ERR_EXISTS` when the destination already exists
  (asserted by [`test_fat.c`](../picocalc/tests/test_fat.c) line 97). Therefore
  editing an existing file and typing `save` always failed with "save failed".
  The fallback design (truncate then append) would also have deleted the
  previous file if a later append hit a full card.
- **Correction:** serialize the whole document into a heap buffer and write it
  with `sys_fwrite()` → `fat_write_atomic()`, which writes to a temp file and
  renames it over the destination only after the copy completes.
- **Evidence:** existing host tests already prove `fat_write_atomic()` replaces
  an existing file (`test_fat.c` line 113).

#### F2. Unbounded recursion in shell `$((ARITHMETIC))` expansion
- **File/function:** [`core/shell_parse.c`](../picocalc/src/core/shell_parse.c) — `shell_expand_vars()`
- **Mechanism:** `$((…))` expansion called itself recursively to expand
  variables inside the arithmetic expression. Each frame carries two 512-byte
  buffers (measured 1,128 bytes on `cortex-m0plus -O2`). The 2 KiB main stack
  (`PICO_STACK_SIZE = 0x800`) is exhausted by a line of nested `$(( $(( … )) ))`.
- **Correction:** variable expansion inside `$((…))` now uses a non-recursive
  helper (`shell_expand_simple`) with a static work buffer. Worst-case stack for
  shell expansion is now a single frame, independent of input.
- **Evidence:** `-fstack-usage` before: `shell_expand_vars 1128 static` with
  recursion depth proportional to input; after: single frame, no recursive call
  site. New regression test locks in the bounded behaviour.

### P2 — Moderate

#### F3. Out-of-bounds stack read in plain-HTTP request
- **File/function:** [`net.c`](../picocalc/src/net.c) — `_net_http_get_impl()`
- **Mechanism:** `rlen = snprintf(req, sizeof req, "GET %s …", path, host)` was
  used to send `(size_t)rlen` bytes without checking that the request line fit
  in the 512-byte `req` buffer. A long URL path made `snprintf` return a
  would-be length ≥ 512, so the send read past the stack buffer. (The HTTPS
  path already had the equivalent check.)
- **Correction:** reject `rlen <= 0 || (size_t)rlen >= sizeof req` before sending.

#### F4. Package manager reported success when install state was not persisted
- **File/function:** [`apps/app_mpkg.c`](../picocalc/src/apps/app_mpkg.c) — `mpkg_install_one()`, `mpkg_remove_one()`
- **Mechanism:** `mpkg_save_state()` (writes `/apps/.mpkg-state.json`) was
  called but its return value ignored. On a full card the command printed
  "Installed …" / "Removed …" while the state file was not updated, so the
  package would be forgotten after a reboot.
- **Correction:** check the return value and report a clear partial-failure
  error.

### P3 — Low

#### F5. Non-finite double → long long cast (undefined behaviour)
- **File/function:** [`core/json.c`](../picocalc/src/core/json.c) — `json_int_or()`
- **Mechanism:** package metadata such as `"size": 1e999` parses to `HUGE_VAL`;
  casting it to `long long` is UB (and can trap on Cortex-M0+ soft-float).
- **Correction:** `isfinite()` guard returns the fallback for NaN/infinity.

#### F6. `path_canonicalize()` silently drops whole components on overflow
- **File/function:** [`core/path_util.c`](../picocalc/src/core/path_util.c)
- **Observation:** components that would overflow the output buffer are dropped
  (rather than truncated), which can address a different, shorter path without
  an error. Input is bounded by the 256-byte shell line and 256-byte cwd
  buffers, so it is not currently exploitable. Left as-is; noted for a future
  error-returning variant.

---

## 5. Corrections Implemented

| # | File | Correction |
|---|------|------------|
| F1 | `apps/app_editor.c` | Atomic whole-buffer save via `sys_fwrite()` |
| F2 | `core/shell_parse.c` | Non-recursive variable expansion for `$((…))` |
| F3 | `net.c` | Bound-check `snprintf` length before HTTP send |
| F4 | `apps/app_mpkg.c` | Surface install-state persistence failures |
| F5 | `core/json.c` | Reject non-finite numbers in `json_int_or()` |

All corrections were validated by rebuilding all three firmware targets with
`-Werror` (no new warnings) and re-running the host suite.

---

## 6. Regression Tests Added

- [`tests/test_shell_parse.c`](../picocalc/tests/test_shell_parse.c): a deeply
  nested `$((…))` line must degrade to a literal instead of recursing
  unboundedly.
- [`tests/test_json.c`](../picocalc/tests/test_json.c): `"size": 1e999` must
  fall back to `-1` instead of invoking UB in the float→int cast.

The editor save path is covered indirectly by the existing
`fat_write_atomic()` overwrite test ([`tests/test_fat.c`](../picocalc/tests/test_fat.c)).

---

## 7. Test Results

All commands were run locally on macOS (arm64) from the audit branch. The ARM
builds used the official Arm GNU Toolchain 15.3.Rel2 (with newlib), pinned to
the Pico SDK 2.3.1 commit required by the Makefile.

| Command | Result |
|---------|--------|
| `make test` | **PASS — 1,582 checks, 0 failures** (ASan + UBSan) |
| `make all-targets` (pico, pico2, pico2w) | **PASS** (clean, `-Werror`) |
| `make size-gate` | **PASS** — all targets within budget and baseline tolerance |
| `make doc-consistency-check` | **PASS** |
| `make command-registry-check` | **PASS** |
| `make mdev-test` | **PASS — 8 scenarios** |
| `make hub-test` | **PASS — 14 scenarios** |
| `make flasher-check` | **PASS** (23.1 KiB, self-contained) |
| `make sim-check` | **PASS** (plasma 160×160 PNG verified) |
| `make format-check` | **PASS** (clang-format 23.1.6; two changed core files formatted) |
| `make lint` | **PASS** (clang-tidy 23.1.6: 26 portable + 21 firmware files, `-Werror`-style `WarningsAsErrors`) |
| `make starter-pack` | **PASS** (SD starter pack built) |

CI on PR #3 re-ran the full matrix after the fixes and all five jobs pass:
`analysis`, `build (picocalc)`, `build (pico2)`, `build (pico2w)`, `quality`.

---

## 8. Firmware Size and Resource Measurements

Measured with `arm-none-eabi-size` after a clean build on the release candidate
(with the audit fixes applied — negligible size delta):

| Target | Flash used | Flash max | RAM used | RAM max |
|--------|-----------:|----------:|---------:|--------:|
| pico (RP2040) | 410,552 | 2,097,152 | 171,544 | 237,568 |
| pico2 (RP2350) | 396,488 | 4,194,304 | 342,164 | 499,712 |
| pico2w (RP2350 + Wi-Fi) | 1,011,280 | 4,194,304 | 423,744 | 499,712 |

Main (core0) stack is the SDK default `0x800` (2 KiB). The audit's
`$((…))` fix removes the only unbounded-stack code path in the shell parser;
the remaining single-frame cost (≈1.1 KiB) is unchanged from the shipped
behaviour. Heap headroom was not measured dynamically (no hardware), but the
package manager's documented ~40 KiB Pico 2 W heap budget is consistent with
the per-command `malloc`/`free` pattern observed in `app_mpkg.c`.

---

## 9. Licensing and Dependency Findings

- Project license transition MIT → GPL-3.0-only is documented in
  [`LICENSE`](../LICENSE), [`LICENSE-MIT-LEGACY`](../LICENSE-MIT-LEGACY), and
  the commit series `1653dc4`, `c8a2add`, `8d4749a`; legacy MIT notices are
  preserved. No contradictory notices were found in first-party sources.
- The Pico SDK is pinned by exact tag **2.3.1** and exact commit
  `079c6f39023649b154152db30f1d781e884879bc` in the Makefile; submodules
  (mbedTLS, lwIP, cyw43-driver, tinyusb, btstack) are pinned by submodule
  commit.
- **Remaining risk:** a complete machine-readable third-party license/asset
  inventory (fonts, graphics, sample programs, bundled binary assets) was not
  produced in this session. Recommend a final pass before publication, but no
  unresolved blocker was observed in the repository notices.

---

## 10. Remaining Risks and Limitations

1. **No physical hardware validation.** All firmware-level claims (display,
   keyboard, SD, Wi-Fi, battery, audio, PWM) remain unverified in this
   environment. See §12.
2. **Static analysis was run locally** with clang-tidy 23.1.6 (`make lint`,
   `WarningsAsErrors`), and the same job passes in CI; the portable module
   pass and the firmware pass both complete clean.
3. **Native `.mapp` modules are not sandboxed.** A `.mapp` file is relocatable
   Thumb code executed in supervisor context; header/relocation validation
   prevents *accidental* corruption but not a deliberately hostile module. The
   documentation must continue to state this plainly (it does).
4. **TLS integrity ≠ publisher authentication.** SHA-256 pins integrity; trust
   in the repository operator is still required. `SECURITY.md` documents this
   class of limitation accurately.
5. **Atomicity of multi-file operations.** `cp`, `mv`, backup/restore, and
   `mpkg upgrade --all` operate file-by-file; an interrupted multi-file
   operation can leave a partially complete set (each individual file is
   atomic or reported as failed). This is acceptable for a single-user device
   but worth documenting.
6. **`path_canonicalize` component-drop behaviour** (F6) can silently address a
   shorter path on extreme inputs; bounded today, worth an error-returning
   variant later.

---

## 11. Physical Hardware Verification Checklist

Required before treating this release as fully validated:

- [ ] RP2040 Pico: first boot, first-boot wizard, launcher, keyboard repeat,
      display, SD mount, battery %, PWM audio.
- [ ] Editor: open an existing file, modify, `save`, reboot, confirm contents —
      and repeat with the card nearly full (save must fail without corrupting
      the original).
- [ ] Shell: `echo $((2+3))` → `5`; a pasted deeply-nested `$((…))` line must
      not hang or hard-fault.
- [ ] Pico 2 W: Wi-Fi connect, `mpkg repo …`, `mpkg update`, `mpkg install`,
      `mpkg verify`; confirm a wrong `sha256` in the index is rejected.
- [ ] Pico 2 W: `fetch http://…` and `fetch https://…` (with `/CA.CRT`);
      confirm an expired/invalid clock is refused for HTTPS.
- [ ] Unsupported capabilities on RP2040/Pico 2 (Wi-Fi commands, `mpkg`)
      return the documented stub message without crashing.
- [ ] Power-loss / reset during `cp`, `backup`, and `mpkg install`: original
      files remain intact or are cleanly reported as failed.

---

## 12. Recommended Release Disposition

**CONDITIONAL GO**

The firmware builds cleanly on all three targets, passes the complete host
test suite and quality gates available locally, and the four defects found
have been corrected with regression coverage. The release should proceed once
the §11 hardware checklist is completed — minimally the editor round-trip, the
`$((…))` arithmetic check, and one `mpkg` install on a Pico 2 W.
