# Omega Graphics Studio

> **Status:** Governance & Architecture Documentation Baseline (pre–Phase 0). Application code scaffolding begins in Phase 0.

**Omega Graphics Studio** is an offline-first, open-source (`GPL-3.0-or-later`) desktop raster–vector graphics editor targeting **Windows x64** (developed and verified cross-platform on Ubuntu 24.04 Linux and Windows x64 MSVC CI).

It combines an authoritative, single-writer C++20 document core and Qt 6 dockable workspace with:

- An abstracted **`IRenderBackend`** (`QPainter` CPU backend from Day 1, plus an optional **Skia** GPU/CPU backend)
- **GEGL/Babl** in-process raster filtering and **GIMP 3** out-of-process batch workers
- A native vector editing core paired with an **Inkscape CLI** worker and hardened SVG sanitizer
- **VTracer** Rust-based raster-to-vector tracing with live split preview and editable Bézier output
- Multilingual typography powered by **HarfBuzz**, **FreeType**, and **ICU** (including English, Hindi/Devanagari, Bengali, and Manipuri in **Meitei Mayek** and Bengali script)
- **LittleCMS 2** ICC colour management, soft-proofing, preflight checks, and print/packaging workflows

## System Architecture

```mermaid
flowchart TD
    UI["Qt 6 Workspace (Menus, Toolbars, Docks, Canvas)"] --> CMD["Command Dispatcher (Validation & Revision Guard)"]
    CMD --> DOC["Document Core (UUID, Layer Tree, CoW Tiles)"]
    CMD --> HIST["History & WAL Recovery Journal"]
    DOC --> COMP["Tiled Compositor (256/512px, Mipmaps, Dirty Rects)"]
    COMP --> RENDER["IRenderBackend (QPainter CPU / Skia GPU+CPU)"]
    RENDER --> UI
    TYPO["Typography (HarfBuzz, FreeType, ICU)"] --> COMP
    COLOR["Color Management (LittleCMS 2, ICC)"] --> COMP
    COLOR --> PREPRESS["Prepress, Preflight & PDF/X"]
    CMD --> SCHED["Worker Scheduler (Bounded Queue, Local IPC)"]
    SCHED --> GEGL["GEGL/Babl Filter Graph"]
    SCHED --> GIMP["GIMP 3 Batch Worker"]
    SCHED --> INK["Inkscape CLI Worker"]
    SCHED --> VTR["VTracer Worker (Rust)"]
    SCHED -- "Validated Immutable Result" --> CMD
    DOC --> IO["Project Storage (.ogd ZIP, Raster & SVG)"]
    DOC --> PREPRESS
```

## Planned Repository Layout

```text
Omega-Graphics-Studio-/
├── .github/workflows/       # Linux & Windows x64 MSVC CI + compliance checks
├── apps/desktop/            # Qt 6 workspace shell, docks, toolbars, viewport, themes
├── core/
│   ├── foundation/          # Geometry, Result<T>, UUID, SHA-256, IPC primitives
│   ├── document/            # Document model, Layer tree, CoW SparseTileBuffer
│   ├── commands/            # ICommand, CommandDispatcher, RevisionGuard, Transactions
│   ├── history/             # Tile-delta UndoStack, spill cache, WAL RecoveryJournal
│   ├── canvas/              # ViewportController, coordinate spaces, snapping, guides
│   └── compositor/          # TileScheduler, DirtyRegionTracker, blend modes, mipmaps
├── engines/
│   ├── render_api/          # Pure virtual IRenderBackend interface
│   ├── qpainter/            # Day-1 CPU QPainter implementation
│   ├── skia/                # Optional Skia GPU/CPU backend (OMEGA_ENABLE_SKIA)
│   ├── protocol/            # Worker IPC v1 (Named Pipe / Unix socket)
│   ├── gegl/                # Direct GEGL/Babl filter adapter
│   ├── gimp/                # GIMP 3 batch worker & Python/PDB scripts
│   ├── inkscape/            # Inkscape CLI probe, boolean ops & SVG sanitizer
│   └── vtracer/             # Rust crate (omega_vtracer) + C-ABI/CLI bridge
├── tools/{raster,vector,selection,transform}/
├── typography/              # HarfBuzz shaper, FreeType outlines, ICU bidi/breaks
├── color-management/        # LittleCMS 2 ICC assign/convert & soft-proofing
├── prepress/                # Print presets, bleed/marks, effective DPI, preflight, PDF/X
├── formats/                 # .ogd ZIP container, PNG/JPEG/TIFF/WebP/BMP, SVG, PSD, ORA
├── ai/                      # Opt-in offline AI Model Manager & ONNX Runtime worker
├── sdk/{cpp,c_api,python,cli}/
├── plugins/                 # Capability manifest & isolated plugin host
├── resources/               # Original SVG icons, dark/light themes, presets, ICCs
├── installer/               # Inno Setup (.iss) offline Windows x64 installer
├── tests/{unit,integration,golden,performance,fixtures}/
└── docs/
    ├── architecture/        # Detailed technical architecture specification
    ├── adr/                 # Architecture Decision Records (ADR-001–ADR-006)
    └── ROADMAP.md           # Phase 0–6 roadmap & acceptance gates
```

## Target Platforms & Planned Build Commands

Primary runtime target is **Windows x64** (`MSVC 2022`), with cross-platform development and verification on **Ubuntu 24.04 Linux** (`GCC 13` / `Clang`) using CMake Presets, `vcpkg`, and Cargo.

*(These presets and build files will be added in Phase 0.)*

**Linux (Ubuntu 24.04):**

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug --parallel
ctest --preset linux-debug --output-on-failure
cargo test --workspace
```

**Windows x64 (MSVC 2022):**

```powershell
cmake --preset win-msvc-x64
cmake --build --preset win-msvc-x64 --config Release
ctest --preset win-msvc-x64 -C Release --output-on-failure
cargo test --workspace --release
```

## Documentation

- [Technical Architecture Specification](docs/architecture/ARCHITECTURE.md)
- [Multi-Phase Roadmap & Acceptance Gates](docs/ROADMAP.md)
- **Architecture Decision Records (ADRs)**
  - [ADR-001: Licensing & Distribution (`GPL-3.0-or-later`)](docs/adr/ADR-001-licensing-gplv3.md)
  - [ADR-002: Document Core & Copy-on-Write Tiles](docs/adr/ADR-002-document-core-and-cow-tiles.md)
  - [ADR-003: Render Backend Abstraction](docs/adr/ADR-003-render-backend-abstraction.md)
  - [ADR-004: Transactional Worker IPC Protocol](docs/adr/ADR-004-transactional-worker-ipc.md)
  - [ADR-005: Multilingual Typography Pipeline](docs/adr/ADR-005-multilingual-typography.md)
  - [ADR-006: Native `.ogd` Project Container](docs/adr/ADR-006-ogd-container-format.md)
- [License (`GPL-3.0-or-later`)](LICENSE)
- [Third-Party Notices & Licensing Inventory](NOTICE.md)
