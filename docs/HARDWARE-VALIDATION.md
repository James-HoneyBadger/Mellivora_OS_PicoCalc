# PicoCalc hardware validation — 29 November 2026

Mellivora OS 2.7.0 development baseline, preliminary public review.

## Verified on physical hardware

Clockwork PicoCalc with Raspberry Pi Pico 2 (RP2350), 150 MHz.
Successful boot and setup, shell prompt, FAT directory listing and navigation,
BASIC/Forth/Mandelbrot (earlier recovery build), shell arithmetic and pipelines,
RAM disk create/read/list/delete (earlier recovery build), battery gauge and
history, SD file creation/readback/rename/readback/delete command. A BASIC
source file read from the SD card matched the Mac backup after newline
normalization on the recovery build. No unexpected resets during the final
smoke tests.

The final tested review image is retained locally as
`Mellivora-Pico2-review-candidate.uf2`, SHA-256
`85141176c290736feceeb4c409724ea80b529921d2f822e221e679f6e3215fb8`.
The earlier read-only recovery image is retained separately, SHA-256
`d6876d5fc8137151982a661d162b4c127f4f9ebc95974efc7c9aa8ee95542930`.

Host suite: 1,594 checks, zero failures. Pico, Pico 2 and Pico 2 W firmware
builds completed; only Pico 2 was physically tested in this session.

## Known limitations / future maintenance

- LCD DMA and secondary-core worker disabled in this conservative baseline;
  LCD SPI uses 20 MHz. Network behavior on Pico 2 W is not hardware validated.
- Rapid UART paste can truncate input; paced input works.
- Initial setup emitted a write error despite a readable SETTINGS.CFG;
  power-cycle persistence and failure-safe replacement remain unverified.
- Command history is RAM-only for now. SD throughput is an interval average,
  not a sustained benchmark.
- Back up SD media before testing. Build with
  `-DMELLIVORA_SD_READ_ONLY=ON` for recovery.
- Other PicoCalc variants need independent hardware validation. PicoComputer
  variants are separate targets and were not tested here.
- This is a source review baseline, not certification or a new binary release.
  Release provenance and licensing gates remain separate.

No further feature expansion is planned for this review milestone.
