# ADR-002: Single-Writer Document Core & Copy-on-Write Sparse Tiles

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [ARCHITECTURE.md](../architecture/ARCHITECTURE.md) · [ADR-003](ADR-003-render-backend-abstraction.md) · [ADR-004](ADR-004-transactional-worker-ipc.md)

## Context

Large-format print artwork (e.g., 10 ft banners), 24 MP photographs, and 100-layer mixed documents quickly exhaust memory if stored as contiguous full-canvas bitmaps or snapshotted whole for undo and background worker jobs. Concurrently, allowing UI widgets or external workers (GIMP, Inkscape, VTracer) to mutate document state directly introduces race conditions, stale overwrites, and unrecoverable corruption.

## Decision

1. **Single-Writer Authoritative Core**: `core/document` owns the complete document model with zero dependency on Qt Widgets or UI classes. Every mutation executes strictly via validated, revision-checked `ICommand` objects dispatched through `CommandDispatcher`.
2. **Four Explicit Coordinate Spaces**: All geometry converts explicitly between:
   - `DocumentCoord` (`double` physical/logical document space)
   - `LayerCoord` (`double` layer-local space prior to `Transform2d`)
   - `ViewportCoord` (`double` logical widget space after pan/zoom/rotation)
   - `DeviceCoord` (`int32_t` physical HiDPI backing-store pixels)
3. **Copy-on-Write (`CoW`) Sparse Tile Storage**: `SparseTileBuffer` stores 256×256 (configurable to 512×512) premultiplied pixel tiles as `std::shared_ptr<const TileData>` indexed by integer `TileKey (tx, ty)`. Unallocated regions are implicitly transparent.
4. **Structural Invariants**: Layer trees strictly reject cyclic `Group` hierarchies and dangling mask, clipping, or parent UUID references during `ICommand::validate()`.

## Consequences

- **Positive**:
  - **O(1) Immutable Snapshots**: Background workers and export pipelines read consistent document revisions without locking or stalling the UI thread.
  - **Minimal Tile-Delta Undo**: A brush stroke duplicates only touched tiles and records `{tile_key, before_ptr, after_ptr}` instead of whole-canvas buffers.
  - **Bounded Memory & Disk Spill**: Inactive tiles support LRU tracking and compressed (LZ4/Zstd) eviction to scratch disk for 4 GB and 8 GB systems.
  - **Headless SDK Readiness**: Core runs cleanly inside `omega-cli`, Python bindings, and unit tests without spinning up a GUI.
- **Negative / Trade-offs**: Slight indirection overhead for per-pixel lookup compared to flat contiguous arrays; mitigated by tile-aligned iterators in brush, compositor, and GEGL bridge loops.

## Verification & Compliance Notes

- Phase 0 unit tests verify CoW sharing (`use_count()` unchanged on read-only snapshot), cycle rejection in layer groups, and round-trip coordinate conversions across all four spaces.
- Phase 2 performance tests benchmark 24 MP photo editing, 100-layer mixed documents, and 10 ft banner memory ceilings under disk spill.
