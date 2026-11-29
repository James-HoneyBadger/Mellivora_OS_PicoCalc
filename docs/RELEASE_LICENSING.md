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
- The embedded 8x16 font is described as public-domain VGA data in `lcd.c`,
  but exact source and public-domain evidence remain unidentified.
- Makefile pins Pico SDK 2.3.1 at `079c6f39023649b154152db30f1d781e884879bc`.
  The build links SDK libraries and, for Pico 2 W, CYW43, lwIP and mbed TLS.
  Inventory actual linked dependencies, including radio firmware, applicable
  redistribution terms, notices and corresponding source obligations before
  distributing binaries. A pinned commit is not itself a license audit.
- Contributor Covenant attribution is present in CODE_OF_CONDUCT.md; verify
  its applicable terms and any other borrowed material in distributed docs.

## Publication gate

Do not publish v2.7.0 firmware until the above provenance and dependency issues
are resolved with documented evidence and the necessary notices and corresponding
source are available. All three firmware CI builds, static analysis and quality
checks passed for 195ddfd; rerun checks for any changed release candidate.
Physical hardware validation has not been performed in this review.
