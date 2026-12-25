# ADR-003: Abstracted Render Backend (`QPainter` Day-1 + Optional `Skia`)

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [ARCHITECTURE.md](../architecture/ARCHITECTURE.md) · [ADR-002](ADR-002-document-core-and-cow-tiles.md)

## Context

The specification targets **Skia** (GPU backend with CPU fallback) for high-performance interactive compositing. However, compiling Skia from source or synchronizing prebuilt binaries adds significant friction during Phase 0 scaffolding across both Ubuntu 24.04 Linux and Windows x64 MSVC CI. Locking the entire compositor and test suite to Skia from Day 1 would delay core document, command, worker, and typography verification.

## Decision

1. Define an engine-agnostic pure virtual **`IRenderBackend`** interface in `engines/render_api` covering frame lifecycle, raster tile drawing, resolution-independent vector path drawing, shaped glyph run drawing, clip/group stacks, and GPU device-health recovery (`check_device_health()`).
2. Implement **`QPainterBackend`** (`engines/qpainter`) as the default Day-1 CPU backend using `Qt6::Gui` (`QImage::Format_RGBA8888_Premultiplied` and `QPainter`/`QPainterPath`).
3. Wire **`SkiaBackend`** (`engines/skia`) behind the CMake option `-DOMEGA_ENABLE_SKIA=ON` (via `vcpkg` / prebuilt artifacts), supporting Direct3D 12 / Vulkan / OpenGL on Windows, Vulkan / OpenGL on Linux, and `SkSurface::MakeRaster` CPU fallback.
4. Enforce resolution independence across all backends: vector paths and shaped text render at active target transform/DPI and are never permanently flattened into low-resolution display caches.

## Consequences

- **Positive**:
  - Zero-friction Phase 0 builds and deterministic CPU golden-image tests on both Linux and Windows immediately.
  - Clean separation between interactive display rendering and high-quality export rendering.
  - Automatic GPU device-loss recovery path (`Skia GPU` -> `Skia CPU` / `QPainter CPU`) without crashing an active editing session.
- **Negative / Trade-offs**: Dual backends require parity golden-image tests (with explicit anti-aliasing tolerances) to catch blend-mode or stroke-rendering divergences once `SkiaBackend` reaches Phase 2 maturity.

## Verification & Compliance Notes

- Phase 0 proves mixed rendering (raster tile + SVG vector path + HarfBuzz/FreeType shaped text) via `QPainterBackend` and verifies CMake target wiring for `-DOMEGA_ENABLE_SKIA=ON`.
- Phase 2 adds side-by-side golden-image parity checks between `QPainterBackend` and `SkiaBackend` (CPU and GPU).
