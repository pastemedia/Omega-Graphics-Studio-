# ADR-006: Native `.ogd` Project Container & Crash Recovery

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [ARCHITECTURE.md](../architecture/ARCHITECTURE.md) · [ADR-002](ADR-002-document-core-and-cow-tiles.md)

## Context

Omega Graphics Studio requires an inspectable, portable, lossless native project format capable of storing sparse raster tiles, vector SVGs, editable multilingual text JSON, masks, deduplicated content-addressed smart-object/source assets, embedded ICC profiles, and a quick-open thumbnail without risking partial-write corruption, path traversal vulnerabilities, or decompression bombs.

## Decision

1. Define the **`.ogd`** native project format as a standard **ZIP archive** with the following canonical layout:
   ```text
   example.ogd
   ├── manifest.json                      # schema_version, app_version, SHA-256 digests, size limits
   ├── document.json                      # metadata, physical size, DPI, ICC ref, artboards, layer tree
   ├── layers/
   │   ├── raster/<uuid>/<tx>_<ty>.tile   # compressed raw/LZ4 tile payload
   │   ├── vector/<uuid>.svg              # sanitized normalized SVG subset
   │   ├── text/<uuid>.json               # UTF-8 text, styled runs, frame geometry, font refs
   │   └── masks/<uuid>/<tx>_<ty>.tile    # raster/vector mask data
   ├── assets/<sha256>                    # deduplicated embedded/linked source assets & smart objects
   ├── profiles/<sha256>.icc              # embedded ICC profiles
   └── preview.png                        # flattened thumbnail
   ```
2. **Integrity & Security Validation**:
   - Reject Zip-Slip archive paths (`..`, leading `/` or `\`, drive letters, symlinks).
   - Enforce per-entry and total decompression limits to defend against zip bombs.
   - Verify SHA-256 digests and sizes of every extracted payload against `manifest.json` before mutating or returning a `Document`.
3. **Atomic Save-and-Swap**:
   - Serialize to a temporary sibling file (`<target>.ogd.tmp.<nonce>`).
   - Flush data to disk (`FlushFileBuffers` on Windows / `fsync` on POSIX).
   - Re-open/verify archive integrity and manifest hashes.
   - Atomically replace the destination (`ReplaceFileW` on Windows / `rename` on POSIX).
4. **Forward Compatibility**: Preserve unknown optional JSON fields in an `extra_metadata` map and provide schema migration unit tests.
5. **Separate Crash-Recovery Journal (WAL)**: Keep crash recovery outside the saved `.ogd` file using length-prefixed, CRC32-checksummed records in `<recovery_dir>/<doc_uuid>.wal` plus periodic checkpoints. Startup detects unclosed sessions and offers recovered copies without modifying the last saved `.ogd`.

## Consequences

- **Positive**: Standard ZIP inspection eases debugging and automated testing; deduplicated SHA-256 assets keep project sizes compact; atomic save protects users against power loss, forced termination, or disk-full failures; separate WAL isolates crash recovery from saved originals.
- **Negative / Trade-offs**: Full rewrite saves grow with asset count unless incremental ZIP repack or temp-copy reuse of unchanged compressed blobs is added for very large files (planned optimization in Phase 2/5).

## Verification & Compliance Notes

- Unit tests cover round-trip fidelity, unknown-field preservation, and schema migrations.
- Security tests cover Zip-Slip path traversal, oversized zip-bomb archives, and corrupted SHA-256 manifests.
- Integration tests simulate forced termination mid-save, worker failures, and disk-full conditions.
