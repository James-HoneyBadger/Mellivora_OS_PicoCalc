# Mellivora PicoCalc 2.9 — Security and maintainability milestone

The reviewer identified native-code isolation limits, wider attack surface, package trust, scope creep, resource pressure, deliberate hardware coupling and hobby-project support risks. We accept the valid risks without pretending the project is a production OS. Existing SHA-256 verification, certificate checking and native-code trust disclosures must be preserved and strengthened, not reinvented.

Run these phases sequentially, one at a time, with a reviewable checkpoint and evidence after each:

- [Trust boundaries and existing controls](01-trust-boundary.md)
- [Package authenticity without expanding the platform](02-package-authenticity.md)
- [Measure and control hardware resource use](03-resource-budgets.md)
- [Consolidation, quality and release qualification](04-maintainability.md)

Begin Phase 01 now: read it in full and execute the actual code review, remediation and tests. Continue to Phase 02 only when the previous gate passes and maintainer approves. Do not silently expand scope, perform physical writes or publish a release. The goal is a smaller maintenance burden and a more trustworthy PicoCalc platform, not feature count.
