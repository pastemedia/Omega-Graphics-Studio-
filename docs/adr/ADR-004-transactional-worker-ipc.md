# ADR-004: Transactional Worker IPC Protocol & Engine Isolation

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [ARCHITECTURE.md](../architecture/ARCHITECTURE.md) · [ADR-001](ADR-001-licensing-gplv3.md) · [ADR-002](ADR-002-document-core-and-cow-tiles.md)

## Context

GIMP and Inkscape do not expose stable embeddable C++ editing SDKs, and launching external subprocesses per brush dab or pointer movement causes unacceptable latency. Furthermore, Ubuntu 24.04 apt packages ship GIMP `2.10.36` and Inkscape `1.2.2`, while the Windows x64 target pins **GIMP 3.x** and **Inkscape 1.3+/1.4+**. Finally, importing untrusted SVG or running external tools introduces XSS/XXE/SSRF, shell-injection, and orphaned-process risks.

## Decision

1. **Cross-Platform Local IPC (`LocalIpcChannel`)**:
   - **Windows x64**: Named Pipes (`\\.\pipe\omega-worker-<pid>-<nonce>`) with explicit `SECURITY_ATTRIBUTES` DACL restricting access strictly to the current user SID.
   - **Linux**: Unix Domain Sockets (`$XDG_RUNTIME_DIR/omega-worker-<pid>-<nonce>.sock`, mode `0600`).
2. **Protocol v1 Envelope & Optimistic Concurrency**: Control messages are small JSON envelopes containing `protocol`, `job_id`, `document_id`, `base_revision`, `engine`, `operation`, `input` (SHA-256 asset ref), `parameters`, and `output` contract. Large payloads travel via isolated per-job temp directories (`0700`) or shared memory. Results transition through `accepted`, `progress`, `completed`, `failed`, or `cancelled` and must pass schema, dimension, alpha, ICC, and hash validation before proposing an `ApplyWorkerResultCommand`. Stale `base_revision` results are rejected or explicitly rebased.
3. **Process Hardening**: Always spawn child processes using argument arrays (no shell interpolation). Attach Windows workers to a `JobObject` (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) to prevent orphaned processes. Enforce timeouts, memory limits, and zero default network access.
4. **Runtime Capability Discovery**: Probe GIMP (`--version` / PDB procedures) and Inkscape (`--action-list`) at startup and cache supported operations per pinned build, keeping adapters replaceable and cross-version compatible between Linux devboxes and Windows x64 CI.
5. **Mandatory SVG Sanitizer**: Strip `<script>`, `on*` event attributes, `javascript:` URIs, external HTTP/file `<image>`/`<use>` references, and XXE/entity expansion before parsing Inkscape or user-imported SVG payloads.
6. **Engine Roles**:
   - **GEGL/Babl** runs directly in-process on a background thread pool for low-latency filters.
   - **GIMP 3** handles batch filters, XCF import/export, and scripted operations (never per brush dab).
   - **Inkscape** handles boolean ops, offsets, and SVG normalization.
   - **VTracer** compiles as a Rust crate (`engines/vtracer`) providing both a C-ABI library and an optional isolated worker binary, with debounced low-res previews and full-res final traces reporting node-count complexity warnings.

## Consequences

- **Positive**: Crashes or malformed output in external engines cannot corrupt an open document; stale async results cannot overwrite newer edits; security surface for SVG and IPC is tightly bounded; local Linux and Windows CI test the same protocol cleanly.
- **Negative / Trade-offs**: Serialization, staging, and validation add per-job overhead for batch operations; acceptable for asynchronous filters/booleans/tracing while continuous interactive tools stay native in Omega Core / GEGL.

## Verification & Compliance Notes

- Phase 0 integration tests prove round-trip execution for GIMP/GEGL, Inkscape, and VTracer, plus stale-revision rejection and cancellation.
- Security tests verify SVG sanitizer strips `<script>`, `onload`, external URIs, and XXE payloads, and verify IPC ACLs reject unauthorized callers.
