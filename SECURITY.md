# Security Policy

## Supported Versions

The current `main` branch and latest published release are supported with
security fixes. Older releases may not receive backported fixes.

## Scope

Pico/OS is embedded firmware for RP2040- and RP2350-based
PicoCalc hardware. The main security areas are:

- memory safety in the shell and filesystem code
- SD card data integrity and file operation validation
- build and flashing workflow safety
- input handling on serial or device-attached interfaces
- handling of data stored on removable SD cards

## Trust model

Pico/OS is a single-address-space hobby OS. The RP2040 and RP2350 have no
memory-management unit, so there is no process isolation:

- **Native `.bite` modules run with the same privileges as the firmware.**
  The loader's header, relocation, and size validation is defense-in-depth
  against malformed files, not a sandbox, and provides no memory isolation.
  The home-screen launcher and `mpkg install` both execute native modules,
  so only run applications from sources you trust. See
  [`docs/ABI.md`](docs/ABI.md) §13.
- **BASIC, Tiny C, and Forth are interpreted**, not native. Their parsers
  bound token, line, stack, and program sizes, but they are not security
  boundaries: a misbehaving program can still exhaust the shared memory it
  is allowed to use.
- **Package installation is integrity-checked, not signed.** `mpkg` fetches
  a JSON repository index over certificate-verified HTTPS and verifies each
  artifact against the SHA-256 digest recorded in that index. This protects
  against transport corruption and, when the index itself is fetched over
  HTTPS, against a network attacker substituting an artifact; it is not code
  signing or attestation, and it does not make the installed native module
  any less privileged once it runs.
- **Serial and network input is untrusted.** The shell, file transfer, and
  network parsers treat incoming bytes as untrusted and are written to fail
  closed on malformed input.

Saved networks use AES-256-GCM authenticated encryption in onboard flash, with the key stored on the same device. This reduces exposure through the SD card but does not protect against full flash extraction or untrusted native code. Legacy /WIFI.CFG is migrated when possible; old cards, deleted sectors and backups may still contain readable passwords. The SD backup command includes any remaining legacy file, not the onboard vault. Protect backups and personal data. HTTPS
requests require a user-provided CA certificate at `/CA.CRT`, a valid device
clock, and certificate/hostname verification. The firmware does not provide
a certificate-validation bypass.

## Reporting a Vulnerability

Please use
[GitHub private vulnerability reporting](https://github.com/James-HoneyBadger/PicoOS/security/advisories/new)
instead of opening a public issue. Include:

- a clear description of the issue
- steps to reproduce it
- expected impact
- any suggested mitigation if available
