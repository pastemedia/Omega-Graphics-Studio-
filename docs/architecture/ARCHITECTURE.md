# Omega Graphics Studio — Technical Architecture Specification

**Status:** Approved Baseline (pre–Phase 0) · **License:** `GPL-3.0-or-later` · **Primary Target:** Windows x64 (cross-platform Linux + Windows MSVC CI)

This document is the canonical engineering specification for **Omega Graphics Studio**. For the rationale behind core decisions, see the [Architecture Decision Records](../adr/ADR-001-licensing-gplv3.md). For milestone schedules and acceptance gates, see [ROADMAP.md](../ROADMAP.md). For licensing details, see [LICENSE](../../LICENSE) and [NOTICE.md](../../NOTICE.md).

---

## 1. Overview & Architectural Principles

Omega Graphics Studio is an offline-first Photoshop-style desktop raster–vector graphics editor combining GIMP/GEGL raster processing, Inkscape vector operations, VTracer raster-to-vector conversion, multilingual HarfBuzz/FreeType/ICU typography, and LittleCMS 2 colour management inside a single unified workspace. It does **not** merely embed separate application windows.

Core principles:

1. **Single-Writer Document Core**: The document model (`core/document`) is the sole authoritative state. External workers and UI widgets never mutate an open document directly; every edit enters through validated, revision-checked `ICommand` transactions.
2. **Immutable Worker Snapshots**: Copy-on-Write (CoW) sparse tiles provide O(1) immutable snapshots for background filters, tracing, and exports without stalling interactive painting or viewport navigation.
3. **Offline-First & Deterministic**: Zero mandatory cloud calls or telemetry. All project storage, rendering, typography, prepress, and optional AI inference run locally.
4. **Cross-Platform Core, Windows x64 Target**: Portable C++20 + Qt 6 + Rust (Cargo) modules build and pass automated suites on Ubuntu 24.04 Linux (`GCC 13` / `Clang`) and **Windows x64 (`MSVC 2022`)** via GitHub Actions.
5. **Original Identity**: Exclusively original product branding, icons, themes, and UX assets. Photoshop parity is a long-term direction, not an MVP gate.

---

## 2. System Architecture & Dependency DAG

```mermaid
flowchart TD
    subgraph UI["Desktop Workspace (Qt 6 Widgets/QML)"]
        MENUS["Menus / Toolbars / Docks"]
        VIEW["CanvasViewportWidget (HiDPI, Pan/Zoom/Rotate, Tablet)"]
    end

    subgraph CORE["Omega Core (C++20, Zero Qt UI Dependency)"]
        CMD["CommandDispatcher (Validation, Revision Guard, Coalescing)"]
        DOC["DocumentModel (UUID, Revision, Layer Tree, Coordinate Space)"]
        HIST["HistoryManager (Tile Deltas, Undo/Redo, Spill-to-Disk)"]
        WAL["RecoveryJournal (Checkpoints + WAL)"]
        COMP["TiledCompositor (256/512px Tiles, Dirty Rects, Mipmaps)"]
    end

    subgraph RENDER["Render Abstraction (IRenderBackend)"]
        QP["QPainterBackend (Default Day-1 CPU)"]
        SKIA["SkiaBackend (GPU D3D12/Vulkan/GL + CPU Fallback)"]
    end

    subgraph ENGINES["External & Native Engines"]
        SCHED["WorkerScheduler (Bounded Queue, Cancellation, ACL IPC)"]
        GEGL["GEGL/Babl In-Process Filter Graph"]
        GIMP["GIMP 3 Batch Worker (Subprocess)"]
        INK["Inkscape CLI Worker (Subprocess + SVG Sanitizer)"]
        VTR["VTracer Worker (Rust FFI Crate / Subprocess)"]
    end

    subgraph SUBSYS["Domain Subsystems"]
        TYPO["Typography (HarfBuzz + FreeType + ICU)"]
        COLOR["Color Management (LittleCMS 2 + ICC)"]
        PREPRESS["Prepress & PDF/X Writer + Preflight"]
        IO["Formats (.ogd ZIP, PNG/SVG/TIFF/WebP/PSD/ORA/XCF)"]
        AI["Optional Offline AI (ONNX Runtime / Model Manager)"]
    end

    MENUS --> CMD
    VIEW --> CMD
    CMD --> DOC
    CMD --> HIST
    DOC --> WAL
    DOC --> COMP
    COMP --> QP
    COMP --> SKIA
    QP --> VIEW
    SKIA --> VIEW
    TYPO --> COMP
    COLOR --> COMP
    COLOR --> PREPRESS
    CMD --> SCHED
    SCHED --> GEGL
    SCHED --> GIMP
    SCHED --> INK
    SCHED --> VTR
    SCHED --> AI
    SCHED -- "Validated Immutable Result" --> CMD
    DOC --> IO
    DOC --> PREPRESS
```

### Strict 11-Layer CMake Target Dependency DAG

To keep the **Omega Graphics SDK** (`sdk/cpp`, `sdk/c_api`, `sdk/python`, `sdk/cli`) headless and free of Qt Widgets, CMake target visibility enforces a strict acyclic hierarchy:

1. `omega_foundation` (C++20): UUIDs, double-precision geometry (`Point2d`, `Rect2d`, `Transform2d`, `TileCoord`), `Result<T, Error>`, SHA-256 hashing, structured logging, platform paths. **Zero GUI dependencies.**
2. `omega_color` -> `omega_foundation`, `lcms2`
3. `omega_typography` -> `omega_foundation`, `harfbuzz`, `freetype`, `icu`
4. `omega_core` (`document`, `commands`, `history`, `canvas`, `compositor`) -> `omega_foundation`, `omega_color`, `omega_typography`
5. `omega_render_api` -> `omega_core` (pure virtual `IRenderBackend`, `RenderTarget`, `PaintStyle`)
   - `omega_render_qpainter` -> `omega_render_api`, `Qt6::Gui`
   - `omega_render_skia` -> `omega_render_api`, `Skia` (guarded by `OMEGA_ENABLE_SKIA`)
6. `omega_formats` -> `omega_core`, `omega_color`, `libzip`, `nlohmann_json`, `libpng` (later `libtiff`, `libwebp`, PSD/ORA/XCF)
7. `omega_workers` -> `omega_foundation`, `omega_formats` (IPC transport, JSON envelope v1, `GeglAdapter`, `GimpAdapter`, `InkscapeAdapter`, `VTracerAdapter`)
8. `omega_prepress` -> `omega_core`, `omega_color`, `omega_typography`, `omega_render_api`
9. `omega_tools` -> `omega_core`, `omega_render_api`, `omega_workers`
10. `omega_sdk_c` -> `omega_core`, `omega_formats`, `omega_workers`, `omega_prepress`, `omega_render_api` (stable C99 ABI)
11. `omega_desktop` (`apps/desktop`) -> `Qt6::Widgets`, `omega_tools`, `omega_render_*`, `omega_sdk_c`, `sqlite3`

---

## 3. Repository Structure & Build Topology

```text
Omega-Graphics-Studio-/
├── .github/
│   └── workflows/
│       ├── ci-linux.yml              # Ubuntu 24.04 GCC/Clang + Rust + CTest
│       ├── ci-windows.yml            # Windows x64 MSVC 2022 + vcpkg + Rust + CTest + Inno Setup
│       └── compliance.yml            # SPDX/license check, clang-format, cargo clippy
├── CMakeLists.txt                    # Root CMake >= 3.25 project (C++20)
├── CMakePresets.json                 # linux-debug, linux-release, win-msvc-x64, win-skia-x64
├── vcpkg.json                        # Pinned Windows/cross-platform dependency manifest
├── Cargo.toml                        # Rust workspace (engines/vtracer)
├── LICENSE                           # GNU General Public License v3.0 (GPL-3.0-or-later)
├── NOTICE.md                         # Third-party attribution & SPDX license inventory
├── cmake/
│   ├── CompilerWarnings.cmake        # -Wall -Wextra /W4, ASan/UBSan options
│   ├── Dependencies.cmake            # Find packages + OMEGA_ENABLE_SKIA / OMEGA_ENABLE_GEGL
│   └── RustBridge.cmake              # Cargo static/C-ABI library integration
├── apps/desktop/                     # Qt 6 shell, docks, toolbars, viewport, themes, shortcuts
├── core/
│   ├── foundation/                   # Geometry, Result<T>, UUID, SHA-256, IPC primitives
│   ├── document/                     # Document, Layer hierarchy, SparseTileBuffer, Artboards
│   ├── commands/                     # ICommand, CommandDispatcher, RevisionGuard, Transactions
│   ├── history/                      # UndoStack, TileDelta, SpillCache, RecoveryJournal (WAL)
│   ├── canvas/                       # ViewportController, coordinate transforms, snapping, guides
│   └── compositor/                   # TileScheduler, DirtyRegionTracker, BlendModes, Mipmaps
├── engines/
│   ├── render_api/                   # IRenderBackend, RenderTarget, DisplayList
│   ├── qpainter/                     # Day-1 CPU QPainter implementation of IRenderBackend
│   ├── skia/                         # Skia GPU (D3D12/Vulkan/GL) + CPU fallback backend
│   ├── protocol/                     # Cross-platform IPC (Win Named Pipe / Unix Socket), JSON v1
│   ├── gegl/                         # Direct GEGL/Babl filter adapter
│   ├── gimp/                         # GIMP 3 batch worker + versioned Python/PDB scripts
│   ├── inkscape/                     # Inkscape CLI action probe + SVG sanitizer + boolean ops
│   └── vtracer/                      # Rust crate (omega_vtracer) + C ABI/CLI bridge
├── tools/{raster,vector,selection,transform}/
├── typography/                       # HarfBuzz shaper, FreeType outlines, ICU bidi/breaks
├── color-management/                 # LittleCMS 2 wrapper, ICC assign/convert, soft-proofing
├── prepress/                         # Print presets, bleed/marks, effective DPI, preflight, PDF/X
├── formats/                          # .ogd ZIP container, PNG/JPEG/TIFF/WebP/BMP, SVG, PSD, ORA
├── ai/                               # Model manager (SHA-256, licenses, RAM gates), ONNX worker
├── sdk/{cpp,c_api,python,cli}/       # Reusable headless SDK & omega-cli
├── plugins/                          # Capability manifest schema & isolated plugin host
├── resources/                        # Original SVG icons, dark/light themes, presets, ICCs
├── installer/                        # Inno Setup (.iss), signing hooks, offline bundle spec
├── tests/{unit,integration,golden,performance,fixtures}/
└── docs/
    ├── architecture/ARCHITECTURE.md
    ├── adr/                          # ADR-001 through ADR-006
    └── ROADMAP.md
```

---

## 4. Document Model & Coordinate Spaces

See also [ADR-002: Document Core & Copy-on-Write Tiles](../adr/ADR-002-document-core-and-cow-tiles.md).

### Four Explicit Coordinate Spaces

Every spatial computation converts explicitly between strongly typed coordinate spaces to prevent unit confusion and HiDPI scaling bugs:

1. **`DocumentCoord` (`double`)**: Logical document units / physical geometry (`px = physical_inches * dpi`).
2. **`LayerCoord` (`double`)**: Coordinates local to a layer before applying its `Transform2d`.
3. **`ViewportCoord` (`double`)**: Logical Qt widget points after canvas pan, zoom, and rotation.
4. **`DeviceCoord` (`int32_t`)**: Backing-store device pixels (`ViewportCoord * devicePixelRatio`).

Physical geometry uses double precision (`double`); sparse raster tile indices are signed integers (`int32_t`).

### Layer Types

| Layer Kind | Stored Content | Editing Behavior |
|---|---|---|
| `Raster` | Sparse CoW tiled pixel buffers | Brush, pencil, eraser, clone/heal, filters |
| `Vector` | Native cubic Bézier paths, fills, strokes, transforms | Node and object editing, boolean ops |
| `Text` | Logical Unicode text, styled runs, frame/path geometry | Editable shaping and layout; non-destructive outline |
| `Shape` | Parametric geometry (rect, ellipse, polygon, star) | Editable dimensions, corner radii, point counts |
| `Adjustment` | Filter graph and parameters (GEGL) | Non-destructive live evaluation |
| `Group` | Ordered child UUIDs | Nested compositing; cycle rejection enforced |
| `SmartObject` | Embedded or linked content-hashed asset reference | Preserves original source data |
| `Fill` | Solid, gradient, or pattern parameters | Live parameter editing |
| `Reference` | Asset and transform | Non-printing overlay guide |

Common fields across every layer: UUID, name, visibility, lock flags (position, pixels, transparency, all), opacity `[0.0, 1.0]`, blend mode, affine `Transform2d`, optional raster/vector masks, optional clipping base ID, effect nodes, cached bounds, and revision. Destructive rasterization always requires an explicit user confirmation warning and preserves source data when converting layers.

### Core C++20 Header Contract

```cpp
// core/document/include/omega/document/document.hpp
namespace omega::doc {

using Uuid = std::array<uint8_t, 16>;
using Revision = uint64_t;
using TileKey = std::pair<int32_t, int32_t>; // integer tile grid indices (tx, ty)

enum class ColorModel : uint8_t { Rgb, Cmyk, Grayscale };
enum class BitDepth   : uint8_t { U8 = 8, U16 = 16, F32 = 32 };
enum class LayerKind  : uint8_t {
    Raster, Vector, Text, Shape, Adjustment, Group, SmartObject, Fill, Reference
};

struct LayerCommon {
    Uuid id;
    std::string name;
    LayerKind kind;
    bool visible = true;
    uint32_t lock_flags = 0;       // position, pixels, transparency, all
    float opacity = 1.0f;          // [0.0, 1.0]
    BlendMode blend_mode = BlendMode::Normal;
    Transform2d transform{};       // double-precision 3x3 affine
    std::optional<MaskRef> raster_mask;
    std::optional<MaskRef> vector_mask;
    std::optional<Uuid> clipping_base_id;
    std::vector<EffectNode> effects;
    Rect2d cached_bounds{};
    Revision revision = 0;
};

class SparseTileBuffer {
public:
    static constexpr int32_t kDefaultTileSize = 256; // configurable 256 or 512
    // Premultiplied RGBA (U8/U16/F32) or planar CMYK tiles stored as
    // std::shared_ptr<const TileData> for O(1) Copy-on-Write snapshots & minimal undo deltas.
};

class Document {
public:
    Uuid id;
    uint32_t schema_version = 1;
    Revision revision = 0;
    PhysicalSize physical_size;    // double width/height + PhysicalUnit (mm, in, pt, px)
    PixelSize pixel_dimensions;    // int64_t w, h
    double dpi_x = 300.0, dpi_y = 300.0;
    ColorModel color_model = ColorModel::Rgb;
    BitDepth bit_depth = BitDepth::U8;
    IccProfileRef icc_profile;
    std::vector<Artboard> artboards;
    std::vector<Guide> guides;
    std::vector<Uuid> root_layer_ids;
    // Invariants: reject cyclic Group hierarchies and dangling mask/clipping/parent IDs.
};

} // namespace omega::doc
```

---

## 5. Commands, Undo/Redo & Crash Recovery

- **`ICommand` Interface**: Every document mutation implements:
  - `validate(const Document&) -> Result<void, ValidationError>` (expected revision check, cycle rejection, lock flags)
  - `execute(Document&) -> CommandDelta`
  - `undo(Document&, const CommandDelta&)`
  - `can_coalesce_with(const ICommand& prev) -> bool` (coalesces continuous brush dabs, transform drags, and slider scrubs)
- **Composite Transactions (`TransactionCommand`)**: Groups multi-step operations (e.g., *Trace Image -> Insert Vector Group -> Preserve/Hide Source Raster*) into one atomic undo/redo entry.
- **Tile-Delta History & Disk Spill**: Brush strokes duplicate only touched CoW tiles and record `{tile_key, before_ptr, after_ptr}`. History enforces a configurable memory budget with compressed (LZ4/Zstd) spill-to-disk for cold entries.
- **Recovery Journal (WAL)**: Every committed command appends a length-prefixed, CRC32-checksummed record to `<recovery_dir>/<doc_uuid>.wal` referencing spilled tile blobs by SHA-256. Periodic checkpoints compact the journal. On startup, unclosed journals trigger a recovery prompt offering recovered copies without mutating the last saved `.ogd`. Export operations never mutate the document unless explicitly requested.

---

## 6. Rendering Engine & Compositor

See also [ADR-003: Render Backend Abstraction](../adr/ADR-003-render-backend-abstraction.md).

```cpp
// engines/render_api/include/omega/render/render_backend.hpp
namespace omega::render {

enum class RenderIntent : uint8_t { InteractiveDisplay, HighQualityExport, SoftProof };

struct ViewportRenderRequest {
    Rect2d visible_doc_rect;       // viewport-culled bounds in DocumentCoord
    Transform2d doc_to_device;
    double zoom_factor = 1.0;
    RenderIntent intent = RenderIntent::InteractiveDisplay;
    bool enable_soft_proof = false;
    bool highlight_gamut_warning = false;
};

class IRenderBackend {
public:
    virtual ~IRenderBackend() = default;
    virtual std::string_view name() const noexcept = 0; // "qpainter-cpu" or "skia-gpu"/"skia-cpu"
    virtual bool is_gpu_accelerated() const noexcept = 0;

    virtual void begin_frame(RenderTarget& target, ColorRgba clear_color) = 0;
    virtual void draw_raster_tile(const TileImageView& tile, const Transform2d& xform,
                                  float opacity, BlendMode mode) = 0;
    virtual void draw_vector_path(const VectorPath& path, const FillStyle* fill,
                                  const StrokeStyle* stroke, const Transform2d& xform) = 0;
    virtual void draw_glyph_run(const ShapedGlyphRun& run, const FillStyle& fill,
                                const Transform2d& xform) = 0;
    virtual void push_clip_path(const VectorPath& clip) = 0;
    virtual void push_layer_group(float opacity, BlendMode mode, const Rect2d& bounds) = 0;
    virtual void pop_state() = 0;
    virtual void end_frame() = 0;

    // GPU device-loss recovery hook: triggers texture cache rebuild or CPU fallback.
    virtual bool check_device_health() = 0;
};

} // namespace omega::render
```

- **`QPainterBackend` (Default Day-1 CPU)**: Uses `QImage` (`Format_RGBA8888_Premultiplied`) and `QPainter`/`QPainterPath`. Requires only `Qt6::Gui`, enabling fast cross-platform builds and deterministic golden-image tests.
- **`SkiaBackend` (`-DOMEGA_ENABLE_SKIA=ON`)**: Wraps `SkCanvas` / `GrDirectContext` (Direct3D 12 / Vulkan / OpenGL on Windows; Vulkan / OpenGL on Linux) plus `SkSurface::MakeRaster` CPU fallback. Maintains a bounded GPU tile texture atlas and falls back cleanly on GPU device loss.
- **Compositing Rules**: Premultiplied alpha consistently across layers and tiles; explicit working colour space and blend semantics; dirty-region invalidation, mipmap pyramids, and viewport culling so zoomed-out large-format banners never allocate full-resolution canvases. Vector and text layers always render at target transform/DPI and display rendering remains distinct from export rendering.
- **Brush & Selection Engines**: Native brush engine samples pointer/tablet pressure, interpolates dabs (spacing, hardness, opacity, flow, size, blend mode), and commits each stroke as one undo transaction. Selection masks support feather, expand, contract, invert, boolean combine (add/subtract/intersect), and anti-aliasing.

---

## 7. Transactional Worker Protocol & Engine Adapters

See also [ADR-004: Transactional Worker IPC Protocol](../adr/ADR-004-transactional-worker-ipc.md).

### IPC Transport & Security Hardening

- **Windows x64**: Named Pipes (`\\.\pipe\omega-worker-<pid>-<nonce>`) with explicit `SECURITY_ATTRIBUTES` DACL restricting access strictly to the current user SID.
- **Linux**: Unix Domain Sockets (`$XDG_RUNTIME_DIR/omega-worker-<pid>-<nonce>.sock`, permissions `0600`).
- **Process Execution**: Argument arrays only (zero shell interpolation); isolated per-job temp directories (`0700`); Windows `JobObject` (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) so studio crashes never orphan workers; memory and timeout limits; no network access by default.

```mermaid
sequenceDiagram
    participant UI as Qt Workspace
    participant CMD as CommandDispatcher
    participant DOC as DocumentCore
    participant SCH as WorkerScheduler
    participant WRK as External Worker

    UI->>CMD: Request Trace / Filter / Boolean Op
    CMD->>DOC: Take O(1) Immutable Snapshot (Rev 42)
    CMD->>SCH: Submit Job (protocol:1, base_revision:42, job_id)
    SCH->>WRK: Send Request + Staged Asset Hash
    WRK-->>SCH: accepted / progress (0..100%)
    WRK-->>SCH: completed (output_asset_hash, metadata)
    SCH->>SCH: Validate Schema, Dimensions, Alpha, ICC, Hash
    SCH->>CMD: Propose ApplyWorkerResultCommand (base_revision:42)
    alt Document at Rev 42 (or safely rebaseable)
        CMD->>DOC: Commit New Layer / Reversible Change (Rev 43)
        CMD-->>UI: Emit DocumentChanged + Undo Entry
    else Stale revision conflict
        CMD-->>UI: Prompt Rebase or Discard Stale Result
    end
```

### Protocol v1 Envelope Example

```json
{
  "protocol": 1,
  "job_id": "j-001",
  "document_id": "d-001",
  "base_revision": 42,
  "engine": "vtracer",
  "operation": "trace",
  "input": { "asset": "a-001", "sha256": "<hex>" },
  "parameters": { "mode": "spline", "color_mode": "color" },
  "output": { "kind": "vector_layer", "preserve_source": true }
}
```

Worker responses transition through `accepted`, `progress`, and terminal `completed`, `failed`, or `cancelled`. Every returned payload undergoes schema, dimension, alpha, ICC profile, and SHA-256 hash validation before proposing a command.

### Engine Adapter Contracts

| Engine | Integration Mode | Contract & Safety Invariants |
|---|---|---|
| **GEGL / Babl** (`engines/gegl`) | Direct in-process C library (`libgegl-0.4`, `libbabl-0.1`) on worker thread pool | Streams `SparseTileBuffer` <-> `GeglBuffer` for low-latency curves, levels, blur, sharpen, exposure, colour balance, and morphology. Permitted under `GPL-3.0-or-later`. |
| **GIMP 3** (`engines/gimp`) | Out-of-process batch worker (`gimp-console` / Python-Fu / PDB probe at startup) | Exports layer + mask + ICC to job dir; validates returned image dimensions, premultiplied alpha, and ICC profile; preserves source layer by default. Never invoked per brush dab. Runtime version/PDB probe accommodates Ubuntu 24.04 (`2.10.36`) vs. pinned Windows GIMP `3.x`. |
| **Inkscape** (`engines/inkscape`) | Out-of-process CLI worker (`inkscape --action-list` probe cached per build) | Handles boolean ops (`path-union`, `path-intersection`, `path-difference`, `path-exclusion`, `path-offset`) and SVG normalization. **Mandatory SVG Sanitizer** strips `<script>`, `on*` handlers, `javascript:` URIs, external HTTP/file `<image>`/`<use>`, and XXE entities before parsing into native paths. Runtime action probe accommodates Ubuntu 24.04 (`1.2.2`) vs. pinned Windows Inkscape `1.3+`/`1.4+`. |
| **VTracer** (`engines/vtracer`) | Rust crate (`engines/vtracer/Cargo.toml`) compiled to C-ABI library + optional isolated worker binary | Exposes color/binary, hierarchical stacking, speckle filter, color precision, layer diff, corner/length/splice/path precision, and 4 presets (*Logo, Line Art, Flat Illustration, Photo Stylization*). Debounced reduced-resolution split preview; full-resolution final trace (bounded by resource limits) preserving source raster and warning above complexity thresholds (e.g., > 25,000 nodes). |

---

## 8. Tool Implementation Matrix

| Tool Category | Primary Implementation |
|---|---|
| Move, transform, crop, guides | Native core (`tools/transform`, `core/canvas`) |
| Marquee, lasso, selection brush | Native selection engine (`tools/selection`) |
| Magic wand, quick selection | OpenCV / native flood fill |
| Brush, pencil, eraser | Native brush engine (`tools/raster`) / GEGL |
| Clone, heal | Native sampling / GEGL / OpenCV |
| Gradient, fill | `IRenderBackend` (QPainter/Skia) / native layer model |
| Pen, node, parametric shapes | Native vector core (`tools/vector`) |
| Boolean path operations | Native geometry library or Inkscape worker |
| Text, paragraph, text-on-path | Typography subsystem (`typography/`) |
| Image trace | VTracer (`engines/vtracer`) |
| Curves, levels, filters | GEGL (in-process) / GIMP 3 worker |
| Perspective and warp | Native geometry / OpenCV |
| Object removal | Optional offline inpainting (`ai/`) |
| Zoom, pan, rotate | Canvas controller (`core/canvas`) |

---

## 9. Multilingual Typography

See also [ADR-005: Multilingual Typography Pipeline](../adr/ADR-005-multilingual-typography.md).

- **Shaping Pipeline**: Logical UTF-8 text + styled attribute runs -> **ICU** (`UBiDi` bidirectional resolution + `BreakIterator` grapheme/word/line-break segmentation) -> cluster-aware font fallback (so Indic/Meitei Mayek syllables never split across mismatched fonts) -> **HarfBuzz** (`hb_shape` with OpenType features: `kern`, `liga`, `calt`, Indic/USE engines) -> **FreeType** (`FT_Outline_Decompose` to native `VectorPath`).
- **Required Script Coverage**: English, Hindi (Devanagari), Bengali, Manipuri in **Meitei Mayek** (`U+ABC0–U+ABFF`, `U+AAE0–U+AAFF`), Manipuri in **Bengali script**, combining marks, ZWJ/ZWNJ sequences, and mixed-script LTR/RTL lines.
- **Properties & Features**: Character (family, weight, style, size, leading, kerning, tracking, baseline shift, H/V scale, OpenType features, colour, language) and Paragraph (alignment, justification, indentation, spacing, tabs, columns, overflow, styles). Supports point text, frame text, text-on-path, IME composition (`QInputMethodEvent`), caret/selection mapping over HarfBuzz clusters, and non-destructive text-to-outline conversion (preserving the editable source text layer). Fonts embed only when permitted by license flags.

---

## 10. Colour Management & Prepress

- **LittleCMS 2 (`color-management/`)**: Distinct **Assign ICC Profile** (reinterprets values) vs. **Convert to ICC Profile** (transforms pixels using Perceptual, Relative Colorimetric + BPC, Saturation, or Absolute Colorimetric intent). Live soft-proofing and out-of-gamut warning overlays. RGB working space in P0/P1; dedicated native CMYK planar storage and spot channels in P2 (never falsely labeling RGB documents as CMYK because export converts them).
- **Prepress & Print (`prepress/`)**: Target workflows for offset, digital, UV, flex, sticker/die-cut, DTF, sublimation, signage, and packaging. Supports physical units, bleed, slug, safe margins, trim/crop/registration marks, and effective image DPI checks (`source_px / placed_physical_inches`).
- **Preflight Engine**: Non-mutating rule runner reporting missing fonts/linked assets, low effective DPI, bleed/page size mismatches, profile conflicts, unsupported effects, overprint issues, and unnamed spot channels.
- **PDF & PDF/X Strategy**: Phase 5 spikes **Skia `SkPDF`**, **PoDoFo**, and a custom **PDF/X-4 stream writer**, validating page boxes (`MediaBox`, `BleedBox`, `TrimBox`), embedded/subsetted fonts, preserved vectors, and ICC output intents with **veraPDF** / **PDFium** inspection. Never silently flattens or converts colours without explicit user-visible policy. Ghostscript (`AGPL-3.0-or-later`) is excluded from default bundles.

---

## 11. `.ogd` Project Container & Format Interop

See also [ADR-006: Native `.ogd` Project Container](../adr/ADR-006-ogd-container-format.md).

```text
example.ogd (Standard ZIP archive, validated on read)
├── manifest.json                      # schema_version, app_version, SHA-256 digests, size limits
├── document.json                      # metadata, physical size, DPI, ICC ref, artboards, layer tree
├── layers/
│   ├── raster/<uuid>/<tx>_<ty>.tile   # compressed raw/LZ4 tile payload
│   ├── vector/<uuid>.svg              # sanitized normalized SVG subset
│   ├── text/<uuid>.json               # UTF-8 text, styled runs, frame geometry, font refs
│   └── masks/<uuid>/<tx>_<ty>.tile    # raster/vector mask data
├── assets/<sha256>                    # deduplicated embedded/linked source assets & smart objects
├── profiles/<sha256>.icc              # embedded ICC profiles
└── preview.png                        # flattened thumbnail for quick open / OS preview
```

- **Security & Durability**: Rejects Zip-Slip paths (`..`, absolute paths, drive letters, symlinks) and zip-bomb decompression ratios/quotas. Verifies SHA-256 hashes against `manifest.json` on open. Saves atomically via temp file -> flush (`FlushFileBuffers` / `fsync`) -> integrity verify -> atomic swap (`ReplaceFileW` / `rename`). Preserves unknown optional JSON fields in `extra_metadata`.
- **Import/Export Matrix**:
  - **P0**: `.ogd`, PNG, JPEG, TIFF, WebP, BMP, sanitized SVG.
  - **P1**: OpenRaster (`.ora`), PSD import (explicit documented subset + `CompatibilityReport` warnings), XCF via GIMP adapter, PDF export.
  - **P2**: Native CMYK/spot TIFF, validated PDF/X-4 & PDF/X-1a, limited PSD export subset, PDF-compatible AI import.

---

## 12. Desktop Workspace, SDK, Plugins & Optional AI

- **Qt 6 Desktop Workspace (`apps/desktop/`)**: Top menus (*File, Edit, Image, Layer, Type, Select, Filter, Vector, Print, View, Window, Help*), context-sensitive options bar, left grouped toolbar with customizable shortcuts, central tabbed canvas (rulers, guides, snapping, rotation, zoom, pan), right dock panels (*Layers, Channels, Paths, Properties, History, Navigator, Colour, Swatches, Character, Paragraph, Trace, Preflight*), bottom status bar (zoom, dimensions, ICC profile, memory/tile usage, active jobs). Dark/Light themes, HiDPI, multi-monitor layouts, tablet pressure (`QTabletEvent`), searchable Command Palette, keyboard navigation, accessible labels, and SQLite catalog for presets/preferences/assets.
- **Omega Graphics SDK (`sdk/`)**: Stable C99 ABI (`omega_c.h`) with opaque handles (`omega_app_t*`, `omega_doc_t*`, `omega_job_t*`), explicit `omega_*_destroy()` ownership, and `struct_size` / `api_version` versioning. Exposes create/open/save, layer enumeration, command execution, preview rendering, tracing, filtering, export, and preflight. Wrapped by `sdk/cpp`, `sdk/python`, and headless `sdk/cli` (`omega-cli`).
- **Plugin Security (`plugins/`)**: Declarative `plugin.json` manifests specify `api_version` and requested capabilities (`read_document`, `propose_command`, `read_fs_scoped`). Untrusted extensions run out-of-process over Worker IPC v1 with no silent execution.
- **Optional Offline AI (`ai/`)**: Opt-in Model Manager displaying checksums (SHA-256), licenses, and hardware RAM/VRAM gates before downloads. Candidate workers (ONNX Runtime): background removal (`rembg`), segmentation (`MobileSAM`), upscaling (`Real-ESRGAN`), inpainting (`LaMa`), OCR (`Tesseract`/`PaddleOCR`). Source images are always preserved; no assumption that all models run acceptably on 4 GB systems.

---

## 13. Verification Strategy & Hardware Targets

- **Provisional Hardware Tiers**: Test on 4 GB (basic editing mode), 8 GB, and 16–32 GB Windows x64 systems (recommended production: 16–32 GB RAM, SSD, supported GPU). Benchmark 1080p/4K displays, 24 MP photo, 100-layer mixed document, and 10 ft banner at practical output DPI (aiming for 30–60 fps pan/zoom on reference hardware with bounded memory; publish measured percentiles after benchmarking).
- **Test Pyramid**:
  - `tests/unit/` — Geometry, coordinate transforms, blend modes, CoW tile copy/eviction, cyclic group rejection, command coalescing, LittleCMS deltas, `.ogd` manifest verification.
  - `tests/integration/` — GEGL/GIMP, Inkscape, and VTracer worker round trips, cancellation, stale-revision rejection, crash recovery WAL replay.
  - `tests/golden/` — Perceptual/pixel-tolerance image comparisons for raster filters, masks, vector paths, and multilingual shaping (English, Hindi, Bengali, Meitei Mayek).
  - `tests/security/` — Zip-Slip traversal, zip-bomb decompression limits, SVG `<script>`/XXE/SSRF stripping, malformed images, IPC ACL enforcement.
  - `tests/performance/` — 24 MP photo, 100-layer mixed document, and 10 ft banner latency and peak memory benchmarks.
