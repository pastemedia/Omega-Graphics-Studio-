# ADR-001: Licensing & Distribution Model (`GPL-3.0-or-later`)

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [LICENSE](../../LICENSE) · [NOTICE.md](../../NOTICE.md) · [ARCHITECTURE.md](../architecture/ARCHITECTURE.md)

## Context

Omega Graphics Studio integrates or interoperates with components carrying diverse open-source licenses:

- **GIMP 3** (`GPL-3.0-or-later`) and **GEGL/Babl** (`LGPL-3.0-or-later` / `GPL-3.0-or-later`)
- **Inkscape** (`GPL-2.0-or-later`)
- **Qt 6** (`LGPL-3.0-only OR GPL-3.0-only`)
- **Skia** (`BSD-3-Clause`), **VTracer** (`MIT`), **HarfBuzz** (`MIT`), **LittleCMS 2** (`MIT`), **nlohmann/json** (`MIT`), **libzip** (`BSD-3-Clause`), **FreeType** (`FTL OR GPL-2.0-or-later`), **ICU** (`Unicode-3.0`), **SQLite** (Public Domain)
- **OpenCV** (`Apache-2.0`) and **ONNX Runtime** (`MIT`)
- **Ghostscript** (`AGPL-3.0-or-later`, optional external tool)

A proprietary distribution model would impose complex dynamic-linking and clean-room boundaries across GEGL/GIMP/Inkscape and risk accidental copyleft violations in offline installers.

## Decision

1. License **Omega Graphics Studio** (core libraries, desktop application, SDK, and CLI) under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`).
2. Permit **direct in-process linking** of `libgegl-0.4` and `libbabl-0.1` in `engines/gegl` for low-latency raster filters, while keeping GIMP 3 batch/XCF operations and Inkscape CLI operations out-of-process for stability and replaceability.
3. **Do not link or bundle Ghostscript (`AGPL-3.0-or-later`) by default.** Treat Ghostscript strictly as an optional user-installed external tool pending explicit legal review; prioritize a native PDF/X writer in Phase 5.
4. Require every optional offline AI model downloaded through the Model Manager to display its exact license and SHA-256 digest prior to opt-in download.
5. Maintain an up-to-date [NOTICE.md](../../NOTICE.md) and generate an automated SPDX/CycloneDX SBOM in CI for every release.

## Consequences

- **Positive**: Seamless license compatibility across Qt 6, GEGL/Babl, GIMP 3, Inkscape, Apache-2.0 (OpenCV), and permissive libraries (`MIT`/`BSD-3-Clause`); direct GEGL linking eliminates subprocess overhead for interactive filter previews.
- **Negative / Obligations**: Distributed binaries (including Windows offline installers) must ship the full `LICENSE`, third-party notices, and corresponding source code (or written source offer) for Omega Graphics Studio and any bundled GPL/LGPL components (such as GIMP 3 or Inkscape if packaged in the installer). Process separation alone does not waive bundling obligations.
- **Follow-Up**: Third-party commercial plugins linked directly into the process must comply with GPLv3; the out-of-process plugin host (`plugins/`) provides a clean isolation boundary for extensions.

## Verification & Compliance Notes

- Confirm `LICENSE` matches verbatim GPL-3.0 text.
- Enforce `SPDX-License-Identifier: GPL-3.0-or-later` headers in original source files starting in Phase 0.
- Audit transitive dependencies (`vcpkg`, Cargo via `cargo-deny`/`cargo-license`, Linux packages) before every release tag.
