# Omega Graphics Studio — 1.0 Release Readiness & Audit Report

**License:** `GPL-3.0-or-later` ([LICENSE](../LICENSE) · [NOTICE.md](../NOTICE.md)) · **Related:** [ROADMAP.md](ROADMAP.md) · [ARCHITECTURE.md](architecture/ARCHITECTURE.md) · [ADR-001](adr/ADR-001-licensing-gplv3.md) · [ADR-007](adr/ADR-007-pdfx-writer.md)

This report records the local Linux Release 1.0 verification baseline after completing **Phase 6** (native CMYK planar/spot/cut-contour/PDF/X-1a, Smart Objects, perspective/mesh warp, clone/heal retouching, C99/C++20/Python SDK, isolated plugin host, optional offline AI Model Manager, and stress benchmarks).

---

## 1. Verification Summary (Local Linux Baseline)

- **Reference Host:** Ubuntu 24.04 x86_64 · 4 vCPU `Intel(R) Xeon(R) CPU @ 2.00GHz` · `16,010 MB` RAM · `g++ 13.3.0` · `cmake 3.28.3` · `ninja` · `rustc 1.100.0` (Debug build, `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion`).
- **Compiler Warnings / Errors:** **0 warnings, 0 errors** across all C++20 libraries, shared SDK, CLI, worker, and test targets.
- **Rust / Cargo Tests:** **3 / 3 passed** (`cargo test --offline --workspace`).
- **CTest Suites:** **22 / 22 passed** (**721 checks total**).
- **Python SDK (`ctypes`):** Passed (`sdk/python/omega_sdk.py` self-test verified `OMEGA_C_API_VERSION == 1`, `.ogd` save/reopen, `%PDF-1.3` PDF/X-1a export, and preflight JSON).
- **SBOM & License Audit:** CycloneDX 1.5 SBOM generated via [generate_sbom.py](../installer/generate_sbom.py) — **13 components**, **0 Ghostscript / AGPL entries**.

---

## 2. Measured Performance Benchmarks (Debug CPU Build)

*All timings below are single-machine Debug (`-g`, unoptimized) CPU measurements using `SoftwareRenderBackend`. Release (`-O3`) and GPU-accelerated Skia timings will be collected in CI / release hardware before publishing final marketing specs.*

### Phase 0 — Core & VTracer Baseline (`perf.benchmarks`, 5 checks)

| Metric | Measured Value |
|---|---|
| 100-layer build | `13.13 ms` |
| CoW immutable snapshot | `0.95 ms` |
| 512×512 mixed composite | `205.31 ms` |
| VTracer 128×128 trace | `112.30 ms` |
| `.ogd` save / load (58,353 bytes) | `1,215.17 ms` / `2,094.65 ms` |
| Peak RSS | `44,992 KB` (~`43.9 MB`) |

### Phase 2 — 24 MP Sparse Canvas (`perf.phase2_large_canvas`, 3 checks)

| Metric | Measured Value |
|---|---|
| Canvas dimensions (full dense RGBA8) | `6000×4000` (`96.0 MB` dense) |
| Sparse tile resident memory | `12,845,056 bytes` (~`12.25 MB`) |
| Mipmap overview (`1280×720`) | `144.99 ms` |
| Culled 1× viewport (`1280×720`) | `25.63 ms` (~39 FPS Debug CPU) |
| Peak RSS | `20,100 KB` (~`19.6 MB`) |

### Phase 6 — 1.0 Stress Benchmarks (`perf.phase6_stress_benchmarks`, 17 checks)

| Workload | Metric | Measured Value |
|---|---|---|
| **4 GB basic mode** | `TileSpillCache` 2-tile RAM cap with 6 stored tiles | Enforced; 4 tiles spilled to compressed scratch disk and reloaded losslessly |
| **100-layer mixed document** (`1280×720`, raster + vector + text) | Composite p50 / p95 (5 runs) | `191.97 ms` / `195.71 ms` |
| **100-layer mixed document** | `.ogd` save / load | `1,034.90 ms` / `1,653.00 ms` |
| **100-layer mixed document** | PDF/X-4 export (`440,799 bytes`) | `920.09 ms` (validated) |
| **10 ft × 4 ft flex banner** (`8640×3456` @ 72 DPI, ~29.86 MP) | Dense vs. sparse tile memory | `119,439,360 bytes` (~`113.9 MB`) vs. `20,185,088 bytes` (~`19.25 MB`, **83.1% saved**) |
| **10 ft × 4 ft flex banner** | Mipmap overview (`1280×720`) | `195.57 ms` |
| **10 ft × 4 ft flex banner** | Culled 1× viewport (`1280×720`) | `21.53 ms` (~46 FPS Debug CPU) |
| **Process Peak RSS** | `getrusage(RUSAGE_SELF)` | `43,132 KB` (~`42.1 MB`) |

---

## 3. Compatibility & Feature Matrix

| Area | Status (Local Linux) | Notes / Limits |
|---|---|---|
| **`.ogd` native container** | Full read/write, hardened | ZIP + SHA-256 `manifest.json`, atomic swap, Zip-Slip/symlink/zip-bomb guards, Smart Object `assets/<sha256>` deduplication |
| **Raster / Vector / Text canvas** | Verified (CPU) | 256px CoW tiles, mipmaps, viewport culling, `TileSpillCache`, cubic Bézier, FreeType outlines (HarfBuzz/ICU optional) |
| **CMYK, Spot & Cut-Contour** | Verified | Native planar `CmykPlanarSurface`, ink limit enforcement, spot plate previews, red total-ink alarm, `CutContour` SVG export |
| **PDF/X-4 & PDF/X-1a:2001** | Verified | Native writer ([ADR-007](adr/ADR-007-pdfx-writer.md)); PDF/X-4 keeps `/SMask` + embedded fonts; PDF/X-1a emits `%PDF-1.3`, DeviceCMYK-only (`k`/`K`), flattened rasters (zero `/DeviceRGB`, zero `/SMask`) |
| **Smart Objects & Warp** | Verified | Embedded source preservation + SHA-256 + proxy tiles; 8×8 homography perspective warp (singular quad rejected) & mesh grid warp |
| **Retouching (Clone / Heal)** | Verified | `CloneStampTool` and texture-delta `HealingBrushTool` with atomic `PaintTileDeltaCommand` undo |
| **SVG / VTracer** | Verified | Hardened `sanitize_svg()`, gradients/shapes round-trip, offline Rust `omega_vtracer` C ABI & worker |
| **PSD / ORA / XCF** | Subset verified | See [PSD_COMPATIBILITY.md](formats/PSD_COMPATIBILITY.md); OpenRaster read/write; XCF header/layer directory + GIMP 3 CLI delegation |
| **SDK (C99 / C++20 / Python)** | Verified | `libomega_sdk_c.so` (`OMEGA_C_API_VERSION == 1`), header-only RAII `omega_sdk.hpp`, `ctypes` `omega_sdk.py` |
| **Isolated Plugin Host** | Verified | `api_version == 1`, path traversal rejection, SHA-256 entrypoint verification, capability gating, `base_revision`-stamped `WorkerRequest` |
| **Optional Offline AI** | Verified (fallback) | 5-model catalog with SPDX licenses, opt-in guard, RAM gate, license consent & SHA-256 install checks, source-preserving fallbacks (ONNX Runtime optional) |
| **Prepress Presets & Preflight** | Verified | 9 print categories, physical units, bleed/safe/marks, `omega-cli preflight` JSON report |

---

## 4. Security & Licensing Attestation

- **License:** Entire first-party codebase carries `SPDX-License-Identifier: GPL-3.0-or-later`; verbatim GNU GPLv3 text resides in [LICENSE](../LICENSE).
- **Zero Ghostscript / AGPL bundling:** Verified by [generate_sbom.py](../installer/generate_sbom.py) (`13` components, `0` AGPL/Ghostscript entries).
- **Hardened parsers & sandboxing:** `.ogd`/`.ora` ZIP containers enforce Zip-Slip, symlink, and zip-bomb limits; `sanitize_svg()` strips scripts, event handlers, XXE entities, and external URIs; plugins and AI tasks enforce explicit opt-in, path traversal checks, SHA-256 integrity verification, and capability gating.
- **No known critical data-loss or security defects** in local automated verification.

---

## 5. Pending Remote CI & Release Sign-Off Steps

These items require pushing `main` to GitHub or running on dedicated release hardware (not available inside the offline Linux VM):

1. **Remote Linux CI (Ubuntu 24.04):** Full build & smoke test with optional `Qt 6 Widgets`, `HarfBuzz`, `ICU`, `LittleCMS 2`, `GEGL`/`GIMP 3`, `Inkscape`, `libjpeg`, and `libwebp`.
2. **Remote Windows x64 MSVC 2022 CI:** Build with `/W4 /permissive- /EHsc /utf-8`, validate `omega_sdk_c.dll` + Inno Setup package ([omega_graphics_studio.iss](../installer/omega_graphics_studio.iss), [OFFLINE_INSTALLER.md](../installer/OFFLINE_INSTALLER.md)), and run Authenticode signing on release runner.
3. **Optional Skia GPU CI:** Build with `-DOMEGA_ENABLE_SKIA=ON` and verify GPU rendering + `DeviceHealthGuard` CPU fallback.
4. **Release (`-O3`) Benchmarks & Physical Print Proof:** Re-run `perf.phase6_stress_benchmarks` in Release mode on 4 GB / 8 GB / 16–32 GB reference machines and inspect physical press proofs for FOGRA39 PDF/X-4 and PDF/X-1a outputs.
5. **Signed 1.0 Release Archive:** Tag release, publish signed installer, CycloneDX SBOM, and complete `GPL-3.0-or-later` source archive.
