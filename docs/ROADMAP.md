# Omega Graphics Studio — Multi-Phase Roadmap & Acceptance Gates

**Status:** Approved Baseline (pre–Phase 0) · **Related:** [ARCHITECTURE.md](architecture/ARCHITECTURE.md) · [ADR-001](adr/ADR-001-licensing-gplv3.md)

Schedules below are indicative engineering estimates assuming an experienced multidisciplinary team, not fixed commitments. Full Photoshop parity is a multi-year direction, not an MVP acceptance condition. Complete **Phase 0** spikes before estimating a fixed budget.

---

## Release Priorities & Scope Boundaries

- **P0 (MVP)**: Documents, mixed raster/vector/text layers, selections, transforms, brushes, VTracer SVG tracing, undo/redo, native `.ogd` save/reopen, and PNG/JPEG/TIFF/WebP/BMP/SVG export.
- **P1**: Masks, adjustment layers, advanced multilingual typography, PSD import subset (with compatibility report), OpenRaster/XCF adapters, PDF export, LittleCMS 2 colour-managed soft-proofing, and print presets.
- **P2**: Native CMYK storage/compositing, spot channels, independently validated PDF/X-4 & PDF/X-1a output, smart objects, advanced retouching (clone/heal), and optional offline AI.
- **Explicit Non-Goals**: Native Adobe `.ai` authoring, guaranteed lossless PSD round trips, mandatory cloud dependency, or copying Adobe branding/assets.

---

## Phase 0 — Foundation, Toolchain Spikes & Architecture Verification (Weeks 1–3)

### First Sprint Backlog

- [x] **1. Project & CI Initialization**: Added `CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `Cargo.toml`, `.clang-format`, `.editorconfig`, `.github/workflows/ci-linux.yml` (Ubuntu 24.04), `.github/workflows/ci-windows.yml` (Windows x64 MSVC 2022), and `.github/workflows/compliance.yml` (SPDX/links/clippy). *(Windows x64 & full Linux apt CI jobs run on push to GitHub.)*
- [x] **2. Minimal Core Schema & Commands**: Implemented `core/foundation`, `core/document`, `core/commands`, `core/history`, and `core/canvas` (document model, explicit coordinate spaces, layer tree with cycle rejection, CoW `SparseTileBuffer`, `ICommand`, coalescing, composite transactions, undo/redo, CRC32 WAL recovery journal) with unit tests.
- [x] **3. Mixed Canvas Proof**: Implemented `IRenderBackend` (`engines/render_api`), working `SoftwareRenderBackend` (CPU headless), `QPainterRenderBackend` (`Qt6::Gui`), CMake-optional `SkiaRenderBackend` (`-DOMEGA_ENABLE_SKIA=ON`), and `TiledCompositor` rendering a raster tile, cubic Bézier vector path, and FreeType text run (with outline decomposition and optional HarfBuzz shaping) onto one canvas.
- [x] **4. GIMP / GEGL Spike**: Implemented `GeglGimpAdapter` with runtime version/capability discovery, immutable CoW snapshot blur filter, premultiplied-alpha and ICC metadata validation, and non-destructive output layer commit/undo. *(Live GIMP 3 / GEGL library linkage runs in CI where installed.)*
- [x] **5. Inkscape Spike**: Implemented `InkscapeAdapter` with runtime `--action-list` discovery, boolean union contract, offline bounding fallback, and mandatory `sanitize_svg()` blocking `<script>`, `on*`, `javascript:`, XXE `<!ENTITY`, and external `http://`/`https://`/`file://` URIs.
- [x] **6. VTracer Spike**: Implemented std-only Rust `omega_vtracer` crate (`engines/vtracer`) with C ABI (`omega_vtracer.h`), standalone `omega-vtracer-worker` binary, 4 presets, speckle filtering, complexity warnings, and `VTracerAdapter` importing sanitized SVG into editable native vector paths.
- [x] **7. Persistence & Undo Round Trip**: Implemented hardened `.ogd` ZIP container (`formats/`) with Zip-Slip, symlink, zip-bomb, CRC32, atomic save-and-swap, SHA-256 `manifest.json` verification, and unknown-field preservation; cross-verified with Python `zipfile.ZipFile`.
- [x] **8. Benchmarks & ADRs**: Added `tests/performance/test_benchmarks.cpp` measuring 100-layer build, CoW snapshot, 512×512 composite, VTracer 128×128 trace, `.ogd` save/load, and peak RSS.
- [x] **9. Licensing Inventory & SBOM**: Verified verbatim `GPL-3.0-or-later` `LICENSE`, `SPDX-License-Identifier: GPL-3.0-or-later` headers across all 67 source files, and [NOTICE.md](../NOTICE.md). *(CI SBOM generation pending remote workflow execution.)*

**Acceptance Gate 0 (Local Linux Complete · Remote Windows CI Pending)**: All 3 Cargo tests, all 6 CTest suites (119 checks), `omega-cli --self-test`, `omega-vtracer-worker --self-test`, and Python `zipfile` `.ogd` validation passed locally with zero compiler warnings. Push `main` to trigger remote Ubuntu 24.04 (Qt 6/HarfBuzz/ICU/GEGL/GIMP/Inkscape) and Windows x64 MSVC CI.

---

## Phase 1 — Core Desktop MVP & Authoritative Document Workflow (Weeks 4–8)

- [x] Qt 6 dockable workspace (`apps/desktop`): menus, left grouped toolbar, central canvas, dock panels (*Layers, Properties, History, Navigator, Colour*), status bar, original Dark/Light QSS themes, customizable shortcuts, and parameterized SQLite `SettingsStore` (`core/settings`). *(Live GUI compilation/smoke runs in CI where Qt 6 Widgets is installed.)*
- [x] Full document lifecycle: physical units + DPI (`Document::create_from_physical`), artboards, rulers, guides, zoom-aware snapping (`core/canvas/snapping`), and pan/zoom/rotate viewport.
- [x] Transform and crop tools (`tools/transform`): coalesced Move/Scale/Rotate drags, constrained moves/scales/15° rotations, Flip H/V, `ReorderLayerCommand`, and `CropDocumentCommand` with lossless undo/redo.
- [x] Complete `.ogd` container v1 (serializing `physical_size`, `artboards`, `guides`) with Zip-Slip/symlink/zip-bomb guards, atomic save-and-swap, unknown-field preservation, and `SessionRecoveryManager` (`core/recovery`) with WAL replay and startup recovery prompt.
- [x] MVP Export (`formats/document_exporter`): PNG, BMP, baseline RGBA8 TIFF, full-document sanitized SVG, and `.ogd` verified locally; JPEG/WebP wired behind optional `OMEGA_HAS_JPEG`/`OMEGA_HAS_WEBP` flags for CI/`vcpkg`.

**Acceptance Gate 1 (Local Core/Exports/Recovery Verified · Remote Qt 6 GUI CI Pending)**: All 9 CTest suites (232 checks), Cargo tests (3/3), Python export validators (PNG/BMP/TIFF/SVG/OGD), and SPDX checks (92 source files) passed locally with zero compiler warnings.

---

## Phase 2 — High-Performance Raster Engine, Brushes, Selections & Filters (Weeks 9–14)

- [x] `TiledCompositor`: 256px CoW tiles, `DirtyRegionTracker`, `MipmapPyramid` (2× premultiplied box downsampling), viewport culling, and `TileSpillCache` (LRU memory budget + `zlib` compressed scratch-disk spill).
- [x] `DeviceHealthGuard` GPU device-loss recovery hook wired into `SkiaRenderBackend` with automatic CPU fallback. *(Live Skia GPU backend validation runs when `-DOMEGA_ENABLE_SKIA=ON` CI is enabled.)*
- [x] Native Brush Engine (`tools/raster`): tablet/pointer pressure sampling, dab interpolation, spacing, hardness, opacity, flow, blend modes, `SoftBrush`/`Pencil`/`Eraser`, selection clipping, cancel rollback, and single-transaction `PaintTileDeltaCommand` undo strokes.
- [x] Selection Engine (`tools/selection`): marquee rect, antialiased ellipse, supersampled lasso, selection brush dab, magic wand flood fill (contiguous/non-contiguous), `feather`, `expand`, `contract`, `invert`, boolean combine (`Replace`/`Add`/`Subtract`/`Intersect`), and `to_raster_mask()`.
- [x] Raster/vector layer masks (with `.ogd` persistence & SHA-256 checks), clipping masks (`clipping_base_id`), and non-destructive Adjustment Layers (`brightness_contrast`, `exposure`, `levels`, `curves`, `hue_saturation`, `invert`). *(In-process GEGL graph wiring activates when `OMEGA_HAS_GEGL=1` in CI.)*

**Acceptance Gate 2 (Local CPU/Golden/24 MP Verified · Skia GPU CI Pending)**: All 12 CTest suites (315 checks, 4.19s total), Cargo tests (3/3), and SPDX checks (106 source files) passed with zero warnings; 24 MP sparse canvas (`6000×4000`) rendered `1280×720` culled 1× viewport in `20.5 ms` (~49 FPS, Debug CPU) at `19.5 MB` peak RSS.

---

## Phase 3 — Native Vector Tools, SVG Round-Trip & VTracer Studio (Weeks 15–20)

- [x] Native Vector Core (`tools/vector`): Pen tool (cubic Bézier), Node editor (smooth/cusp/symmetric handles, De Casteljau insert/delete, RDP simplify), parametric shapes (rounded rect, ellipse, polygon, star), fill rules (`NonZero`/`EvenOdd`), stroke caps/joins/dashes, linear/radial gradients, alignment, and distribution.
- [x] Boolean path operations (`union`, `intersection`, `difference`, `exclusion`, `offset`) via native geometry library (`boolean_op_native`, `offset_path_native`) and Inkscape CLI worker fallback (`engines/inkscape`). *(Live Inkscape CLI actions run in CI where Inkscape is installed.)*
- [x] Hardened SVG round-trip import/export (`formats/svg_sanitizer`) with `<defs>` linear/radial gradients, basic shapes, `Q/q`→cubic elevation, styling attributes, and source-backed preservation (`preserved_raw_svg`) for unsupported SVG features.
- [x] **Trace Dock Panel (VTracer)**: `TraceStudioController` reduced-resolution proxy split-view preview (original vs. traced), 4 presets (*Logo, Line Art, Flat Illustration, Photo Stylization*), 36M-pixel resource cap, full-resolution trace into editable vector groups preserving source raster via atomic `TransactionCommand`, optional path simplification, node-count complexity warnings, and Qt 6 `"Trace"` dock in `apps/desktop`. *(Live Qt 6 GUI Trace dock smoke runs in CI where Qt 6 Widgets is installed.)*

**Acceptance Gate 3 (Local Core/SVG/Trace Verified · Inkscape CLI & Qt 6 GUI CI Pending)**: All 14 CTest suites (395 checks, 5.12s total), Cargo tests (3/3), SPDX checks (120 source files), and Markdown relative link checks (41 links) passed with zero compiler warnings. SVG round-trip and security suites pass (blocking `<script>`, `on*`, XXE, and external URIs); VTracer traces logo and illustration fixtures into editable, undoable vector layers.

---

## Phase 4 — Multilingual Typography, Colour Management & Interop Formats (Weeks 21–26)

- [x] Full Typography Subsystem (`typography/`): FreeType + optional HarfBuzz/ICU (`OMEGA_HAS_HARFBUZZ`/`OMEGA_HAS_ICU`), Unicode script detection & grapheme cluster segmentation (incl. Devanagari, Bengali, **Meitei Mayek** `U+ABC0–U+ABFF`/`U+AAE0–U+AAFF`), cluster-aware `FontFallbackChain`, point text, multi-column frame text (`Justify`, overflow detection), text-on-path, OpenType feature tags, `ImeCompositionState`, cluster-snapped caret/selection mapping, and non-destructive undoable text-to-outline conversion. *(Live HarfBuzz/ICU shaping runs in CI where installed.)*
- [x] Character and Paragraph dock panels (`apps/desktop`) plus SQLite-persisted saved text styles (`core/settings`). *(Live Qt 6 GUI compilation/smoke runs in CI where Qt 6 Widgets is installed.)*
- [x] Colour Management (`color-management/`): `ColorManager` with real LittleCMS 2 (`OMEGA_HAS_LCMS2`) and IEEE-double CIE XYZ D65 / Neugebauer CMYK simulation fallback, distinct ICC **Assign** vs. **Convert**, rendering intents, live soft-proofing wired into `TiledCompositor::render()`, and out-of-gamut overlay. *(Live `lcms2` linkage runs in CI where installed.)*
- [x] Format adapters: **PSD import** (`formats/psd_format`, documented subset in [PSD_COMPATIBILITY.md](formats/PSD_COMPATIBILITY.md) + `CompatibilityReport` warnings, Raw & PackBits RLE, nested groups, UTF-16BE `luni`, DPI/ICC resources), **OpenRaster (`.ora`)** export/import (`ExportFormat::Ora`), and **XCF** binary header/layer-directory import + GIMP 3 CLI delegation (`GeglGimpAdapter::import_xcf`).

**Acceptance Gate 4 (Local Core/Typography/Color/Formats Verified · HarfBuzz/ICU/LCMS2/Qt 6/GIMP 3 CI Pending)**: All 17 CTest suites (550 checks, 5.36s total), Cargo tests (3/3), SPDX checks (134 source files), and Markdown relative link checks (43 links) passed with zero compiler warnings. Golden typography tests pass on English, Hindi (Devanagari), Bengali, Manipuri (**Meitei Mayek** and Bengali script), combining marks, and mixed-script lines; ICC transforms, Assign vs. Convert, and soft-proofing pass reference tolerances; PSD/ORA/XCF fixtures import cleanly with accurate compatibility warnings.

---

## Phase 5 — Prepress, Print Workflows, PDF/X & Offline Windows Installer (Weeks 27–34)

- [x] Print and packaging presets (`prepress/print_presets`) covering all 9 categories (*offset, digital, UV, flex, sticker/die-cut, DTF, sublimation, signage, packaging*) with physical units, bleed, safe margins, trim/crop/bleed/registration marks, and transform-aware effective DPI checks.
- [x] PDF writer spike ([ADR-007](adr/ADR-007-pdfx-writer.md), comparing Skia `SkPDF`, PoDoFo, and native PDF/X-4 stream writer) and implementation (`prepress/pdf_writer`, `ExportFormat::Pdf`) preserving vectors, embedded TrueType `/FontFile2` fonts + outlined complex glyphs, `FlateDecode` raster XObjects with `/SMask`, ICC `OutputIntents` (`/S /GTS_PDFX`), XMP PDF/X-4 metadata, and page boxes (`MediaBox`, `BleedBox`, `TrimBox`).
- [x] **Preflight Engine & Dock Panel** (`prepress/preflight`, `omega-cli preflight`, Qt 6 `"Preflight"` dock in `apps/desktop`): missing fonts/assets, low effective DPI, bleed/page size mismatches, colour profile issues, unsupported effects/transparency/adjustments, overprint/spot/rich-black checks.
- [x] **Inno Setup (`installer/`)**: offline Windows x64 installer script ([omega_graphics_studio.iss](../installer/omega_graphics_studio.iss)), Authenticode signing hook, `.ogd` file association, zero-network offline bundle spec ([OFFLINE_INSTALLER.md](../installer/OFFLINE_INSTALLER.md)), and CycloneDX 1.5 SBOM generator ([generate_sbom.py](../installer/generate_sbom.py)) wired into Windows CI enforcing zero Ghostscript/AGPL bundling. *(Clean offline Windows VM install/uninstall verification pending release VM.)*

**Acceptance Gate 5 (Local Prepress/PDF/X-4/SBOM Verified · Windows VM Install CI Pending)**: All 19 CTest suites (607 checks), Cargo tests (3/3), independent Python PDF/X-4 validator (exact `xref` offsets, decompressed `FlateDecode` vectors, `MediaBox`/`BleedBox`/`TrimBox`, `GTS_PDFX`, `PDF/X-4`), CycloneDX 1.5 SBOM (13 components, 0 AGPL/Ghostscript), SPDX checks (144 source files), and Markdown relative link checks (50 links) passed with zero compiler warnings.

---

## Phase 6 — Native CMYK/Spot, SDK, Optional Offline AI & 1.0 Release (Weeks 35–44)

- [x] Native CMYK planar storage/compositing (`prepress/cmyk_separations`), spot channels, separation preview (incl. red total-ink coverage alarm), `CutContour` SVG export, and independently validated PDF/X-4 & PDF/X-1a:2001 (`%PDF-1.3`, DeviceCMYK-only, flattened rasters, zero `/DeviceRGB` or `/SMask`) output.
- [x] Smart Objects (embedded source preservation under `assets/<sha256>` + proxy tiles in `.ogd` and `TiledCompositor`), advanced retouching (`CloneStampTool` and texture-delta `HealingBrushTool` with atomic undo), and perspective (8×8 homography) / mesh grid warp transforms (`tools/transform`, `tools/raster`).
- [x] **Omega Graphics SDK**: stabilized `omega_c.h` C99 ABI (`libomega_sdk_c.so`, `OMEGA_C_API_VERSION == 1`), header-only C++20 RAII facade (`sdk/cpp/include/omega/sdk/omega_sdk.hpp`), Python `ctypes` bindings (`sdk/python/omega_sdk.py`), `omega-cli` (`pdfx1a` + `preflight`), and capability-manifest isolated plugin host (`plugins/`).
- [x] **Optional Offline AI (`ai/`)**: opt-in `ModelManager` (5-model catalog with SPDX licenses, SHA-256 checksum verification, explicit license consent, hardware RAM/VRAM gates) with source-preserving deterministic offline fallbacks and isolated ONNX Runtime worker hook.
- [x] Cross-tier stress benchmarks (`perf.phase6_stress_benchmarks`: 4 GB `TileSpillCache` budget, 100-layer mixed doc p50 `191.97 ms` / p95 `195.71 ms`, `8640×3456` flex banner culled 1× `21.53 ms` at `42.1 MB` peak RSS) and [RELEASE_1_0_AUDIT.md](RELEASE_1_0_AUDIT.md).

**Acceptance Gate 6 (Local Linux 1.0 Baseline Complete · Remote Windows/Qt 6/Skia CI & Release Signing Pending)**: All 22 CTest suites (**721 checks**), 3/3 Cargo offline tests, Python SDK self-test, CycloneDX 1.5 SBOM (13 components, 0 Ghostscript/AGPL), SPDX header check, and Markdown link audit passed locally with **zero compiler warnings**. See [RELEASE_1_0_AUDIT.md](RELEASE_1_0_AUDIT.md) for measured timings, compatibility matrix, and release signing steps.

---

## Risk Register & Mitigations

| Risk | Mitigation |
|---|---|
| GIMP/Inkscape startup latency | Native interactive tools & in-process GEGL; bounded asynchronous batch jobs |
| GPL/LGPL/AGPL compliance | Early `GPL-3.0-or-later` baseline ([ADR-001](adr/ADR-001-licensing-gplv3.md)), SBOM in CI, no default Ghostscript bundling |
| PSD import/export fidelity | Explicitly documented subset, fixture tests, and structured `CompatibilityReport` warnings |
| CMYK & print colour accuracy | Dedicated P2 CMYK pipeline, LittleCMS 2 transforms, and physical print-sample proofing |
| Large-format memory exhaustion | Sparse CoW tiles, mipmaps, viewport culling, and LZ4/Zstd scratch-disk spill |
| Complex-script shaping errors | Real Unicode fixtures (Meitei Mayek, Bengali, Devanagari) and native-speaker review |
| SVG security exploits | Mandatory sanitization removing `<script>`, `on*`, external URIs, and XXE entities |
| Worker crash / stale overwrites | Immutable snapshots, `base_revision` guards, Windows `JobObject` cleanup, and WAL recovery |
| Scope creep | Strict phase acceptance gates and MVP-first delivery |

---

## Provisional Test & Performance Targets

*Targets are provisional design goals, not measured benchmarks. Actual percentile timings and hardware specifications will be published after Phase 0–6 benchmarking.*

- **System Tiers**: 4 GB RAM (basic editing mode), 8 GB RAM (standard), 16–32 GB RAM + SSD + supported GPU (recommended production).
- **Workloads**: 1080p and 4K HiDPI displays, 24 MP photograph, 100-layer mixed raster/vector/text document, and 10 ft banner at practical output DPI.
- **Responsiveness**: Aim for 30–60 fps interactive pan/zoom on reference hardware, immediate native brush stroke feedback, and bounded GPU/RAM budgets with graceful disk spill.
- **Release Gate**: Zero critical data-loss or security defects; documented compatibility matrix; clean Windows install/uninstall; verified offline operation; physical print sample sign-off for prepress releases.
