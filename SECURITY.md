# Security Policy

## Supported Versions

The current `main` branch and latest published release are supported with
security fixes. Older releases may not receive backported fixes.

## Scope

Mellivora PicoCalc is embedded firmware for RP2040- and RP2350-based
PicoCalc hardware. The main security areas are:

- memory safety in the shell and filesystem code
- SD card data integrity and file operation validation
- build and flashing workflow safety
- input handling on serial or device-attached interfaces
- handling of data stored on removable SD cards

## Trust model

Mellivora is a single-address-space hobby OS. The RP2040 and RP2350 have no
memory-management unit, so there is no process isolation:

- **Native `.mapp` modules run with the same privileges as the firmware.**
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

Wi-Fi credentials saved by Pico 2 W firmware are stored as readable text
in `/WIFI.CFG` on the SD card. This firmware does not encrypt that file.
Treat the card as sensitive if it contains saved network credentials or
personal data.

The `backup` command includes `/WIFI.CFG`; backups therefore contain the
same sensitive data and should be stored and transferred securely. HTTPS
requests require a user-provided CA certificate at `/CA.CRT`, a valid device
clock, and certificate/hostname verification. The firmware does not provide
a certificate-validation bypass.

## Reporting a Vulnerability

Please use
[GitHub private vulnerability reporting](https://github.com/James-HoneyBadger/Mellivora_OS_PicoCalc/security/advisories/new)
instead of opening a public issue. Include:

- a clear description of the issue
- steps to reproduce it
- expected impact
- any suggested mitigation if available
