# v2.7.0 release licensing record

Maintainer decision, 2026-11-29: GPL-3.0-only for first-party development.
Historical MIT grants and notices are preserved. This record is an engineering
review, not a legal opinion or a blanket assertion of copyright ownership.

## Evidence reviewed

- Candidate `195ddfd4a758e02da7f8775b221bbb2a60f39460`: GPL text and legacy MIT notice present.
- Git shortlog lists maintainer-associated author identities; Copilot co-author
  trailers also appear. Commit metadata alone does not prove ownership or provenance.
- `picocalc/src/lcd.c` explicitly credits the Clockwork lcdspi reference driver;
  `picocalc/src/kbd.c` credits the i2ckbd protocol. The upstream
  [PicoCalc repository](https://github.com/clockworkpi/PicoCalc) returned no
  repository license via GitHub API, and the inspected example driver files
  contained no visible license grant. This does not establish that no grant
  exists elsewhere. Determine exact source revisions and applicable permission,
  or replace any copied expressive implementation with independently authored code.
- Replaced the untraceable 8x16 table with a deterministic adaptation of
  Daniel Hepper font8x8_basic, pinned at
  `8e279d2d864e79128e96188a6b9526cfa3fbfef9` with explicit public-domain
  declaration and attribution in `licenses/FONT8X8.txt`. Visual glyph shapes
  change; physical display validation remains outstanding.
- Makefile pins Pico SDK 2.3.1 at `079c6f39023649b154152db30f1d781e884879bc`.
  The build links SDK libraries and, for Pico 2 W, CYW43, lwIP and mbed TLS.
  Inventory actual linked dependencies, including radio firmware, applicable
  redistribution terms, notices and corresponding source obligations before
  distributing binaries. A pinned commit is not itself a license audit.
- Pinned SDK `LICENSE.TXT` is BSD-3-Clause-style and requires binary notices.
  Preserved exact top-level license texts for SDK, TinyUSB, lwIP and mbed TLS
  in `licenses/`; mbed TLS offers Apache-2.0 or GPL-2.0-or-later. Individual
  linked-file notices and radio firmware provenance remain to be verified.
  The SDK pins TinyUSB `86ad6e56c1700e85f1c5678607a762cfe3aa2f47`,
  lwIP `77dcd25a72509eb83f72b033d219b1d40cd8eb95`, mbed TLS
  `0bebf8b8c7f07abe3571ded48a11aa907a1ffb20`, and CYW43 driver
  `055d64274b014dd7b1c2fc94d26e8a18face7124`.
- **Concrete Pico 2 W blocker:** the pinned CYW43 driver's
  [LICENSE](https://github.com/georgerobotics/cyw43-driver/blob/055d64274b014dd7b1c2fc94d26e8a18face7124/LICENSE)
  restricts use and redistribution to noncommercial personal benefit;
  its alternative [LICENSE.RP](https://github.com/georgerobotics/cyw43-driver/blob/055d64274b014dd7b1c2fc94d26e8a18face7124/LICENSE.RP)
  restricts use and redistribution to Raspberry Pi semiconductor devices.
  Neither is an unrestricted GPLv3-compatible grant for a linked combined
  work. A narrowly scoped GPLv3 section 7 additional permission is now recorded in
  `licenses/CYW43-EXCEPTION.txt`, pursuant to the maintainer's direction to
  resolve the CYW43 issue. It applies only where the granting holders have
  authority. The exact upstream LICENSE.RP is preserved beside it. Verify
  that all linked GPL-covered contributions permit this combination before
  treating the driver compatibility gate as cleared.
  The radio firmware blobs also require separate provenance review. Do not
  assume the SDK's top-level BSD terms cover these components.
- Contributor Covenant attribution is present in CODE_OF_CONDUCT.md; verify
  its applicable terms and any other borrowed material in distributed docs.

## Publication gate

Do not publish v2.7.0 firmware until the above provenance and dependency issues
are resolved with documented evidence and the necessary notices and corresponding
source are available. All three firmware CI builds, static analysis and quality
checks passed for 195ddfd; rerun checks for any changed release candidate.
Physical hardware validation has not been performed in this review.
