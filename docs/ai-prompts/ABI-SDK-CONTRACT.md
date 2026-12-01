# Mellivora OS PicoCalc — Stable Application ABI and SDK Contract

## Mission

Establish a formally documented, versioned and regression-tested application binary interface for Mellivora OS PicoCalc and its native .mapp application ecosystem.

Read existing source, loader, SDK, examples, programmer documentation and Honey Badger Universe LLC engineering standards. Audit the actual implementation before choosing changes. Preserve unrelated work.

## 1. Version the ABI explicitly

Introduce a canonical MELLIVORA_ABI_VERSION. Establish an application header or manifest with magic, file format version, required ABI version, header size, minimum firmware version, exclusive maximum firmware version where applicable, target architecture, required capabilities, payload size, memory requirements, entry-point information and reserved expansion fields.

Distinguish ABI, firmware and file format versions. Reject incompatible applications before execution with actionable diagnostics; never silently accept incompatible ABI versions.

## 2. Formalize binary layouts

Review all structures crossing the firmware/application boundary. Use fixed-width integer types, documented alignment, explicit reserved fields and compile-time static assertions for sizes, offsets, alignment, import table layout and manifest/header boundaries. Define serialized byte layouts and byte order independently of compiler-dependent in-memory representations. Avoid bitfields, implicit padding, native enums, undocumented packing and serialized pointers. Reserve expansion space now.

## 3. Establish a stable import interface

Audit the existing service linkage. Where appropriate implement a versioned firmware import table or equivalent stable dispatch mechanism, covering supported console, graphics, filesystem, memory, timing, audio, capabilities, optional networking, lifecycle and error services. Preserve slot numbering once published; never repurpose slots. Permit compatible extensions. Keep firmware internals private and use opaque handles where appropriate. Avoid needless complexity.

## 4. Define the calling convention

Document processor architecture and instruction set, ARM procedure call standard and compiler ABI, stack alignment, register preservation, pointer representation, integer widths, structure alignment, ownership, buffer lifetimes, errors, entry/termination, callbacks, interrupts and concurrency restrictions. Avoid variadic functions and floats across the boundary unless justified and tested. Account for RP2040 and RP2350 differences; do not promise cross-processor binary compatibility without evidence.

## 5. Capability negotiation

Provide versioned discovery of firmware and hardware services. Distinguish required and optional capabilities, including RP2040/RP2350, wireless, SD, graphics, audio and available memory. Gracefully reject missing required capabilities. Offline applications must not depend on networking.

## 6. Harden the loader

Validate files before execution. Cover invalid magic, unsupported ABI, truncation, invalid lengths/offsets, integer overflow, invalid entry points, unsupported architectures, excessive memory requirements, missing capabilities and incompatible firmware versions. Prevent malformed metadata from causing unsafe memory access. Document that native application validation is not sandboxing or memory isolation.

## 7. Build ABI qualification applications

- ABI Hello: application identity, ABI and firmware compatibility, execution.
- ABI Layout Probe: sizes, alignments and offsets of all public structures.
- Capability Probe: detected firmware and hardware capabilities.
- Import Table Probe: supported calls, return values and error handling.
- Compatibility fixtures: known-good binaries and deliberately malformed/incompatible inputs.

Make these genuine .mapp applications and SDK examples where supported.

## 8. Automated regression testing

Integrate host manifest parsing tests, cross-compiled target layout assertions, loader rejection tests, import table compatibility tests, SDK compilation tests, processor-specific builds and previously compiled binary compatibility tests into existing build/CI. Do not rely exclusively on host sizeof/offsetof because host and target architectures may differ. Physical PicoCalc qualification requires the established hardware workflow and maintainer authorization; do not access the separate RP6502 Gizmo.

## 9. Normative documentation

Create docs/ABI.md as the authoritative contract: binary format, version policy, structure layouts, calling conventions, service interface, capability negotiation, memory ownership, lifecycle, errors, security limitations, extension/deprecation and SDK compatibility guarantees. Update the programmer guide, SDK docs and examples. The documented ABI is normative; firmware internals may evolve independently.

## 10. Compatibility and migration

Determine whether existing .mapp applications require migration. If distributed, document compatibility implications before changing the format. Do not preserve defective interfaces indefinitely, but never introduce silent binary incompatibility. Define future ABI revision policy.

## Implementation priorities

1. Audit existing application architecture.
2. Formalize header, version and reserved fields.
3. Establish compile-time layout assertions.
4. Write normative ABI specification.
5. Harden loader.
6. Implement stable service interface.
7. Establish capability negotiation.
8. Develop qualification applications.
9. Integrate regression tests.
10. Validate documentation and compatibility.

## Engineering constraints

Follow Honey Badger Universe LLC standards. Preserve existing firmware functionality and unrelated changes. Keep implementation maintainable by one primary developer. Avoid needless dependencies and overengineering. Preserve offline functionality and optional integration without mandatory companion apps. No release publication or physical deployment without maintainer approval.

## Completion report

Report original architecture and weaknesses, implemented contract, exact structure sizes and alignment, compatibility policy, loader validation, SDK/probe applications, test results by target architecture, remaining limitations and migration requirements.

Implement improvements rather than merely recommending them. Do not declare the ABI stable until implementation, documentation and regression tests agree.
