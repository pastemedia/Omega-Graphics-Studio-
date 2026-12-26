# Third-Party Notices & Licensing Inventory

## Project License

**Omega Graphics Studio** is free software licensed under the **GNU General Public License v3.0 or later** (`GPL-3.0-or-later`). See [LICENSE](LICENSE) for the full license text and [ADR-001](docs/adr/ADR-001-licensing-gplv3.md) for the licensing decision record.

## SPDX Dependency & Licensing Matrix

| Component / Dependency | SPDX License Identifier | Linkage / Isolation Mode | Compatibility with `GPL-3.0-or-later` | Distribution & Attribution Obligation |
|---|---|---|---|---|
| **Omega Graphics Studio** | `GPL-3.0-or-later` | Core application & SDK | Baseline | Include `LICENSE`, copyright notices, and corresponding source offer |
| **Qt 6** (`Core`, `Gui`, `Widgets`, `Svg`) | `LGPL-3.0-only OR GPL-3.0-only` | Dynamic / standard link | Compatible | Include Qt copyright notices, license text, and corresponding source link |
| **Skia** | `BSD-3-Clause` | Static or dynamic link (`OMEGA_ENABLE_SKIA`) | Compatible | Preserve BSD-3-Clause copyright notice |
| **GEGL & Babl** | `LGPL-3.0-or-later` / `GPL-3.0-or-later` | Direct in-process link (`engines/gegl`) | Compatible | Preserve LGPL/GPL notices and corresponding source availability |
| **GIMP 3** | `GPL-3.0-or-later` | Out-of-process batch worker | Compatible | If bundled in offline installer, include GIMP notices and corresponding source offer |
| **Inkscape** | `GPL-2.0-or-later` | Out-of-process CLI worker | Compatible (under GPLv3+) | If bundled in offline installer, include Inkscape notices and corresponding source offer |
| **VTracer** | `MIT` | Rust crate / C-ABI library & optional worker | Compatible | Preserve MIT copyright notice |
| **HarfBuzz** | `MIT` | Linked library (`typography/`) | Compatible | Preserve MIT copyright notice |
| **FreeType** | `FTL OR GPL-2.0-or-later` | Linked library (`typography/`) | Compatible | Preserve FreeType License notice / credit clause |
| **ICU** | `Unicode-3.0` | Linked library (`typography/`) | Compatible | Preserve Unicode/ICU copyright & permission notice |
| **QPDF** | `Apache-2.0` | PDF structure and content parsing | Compatible with GPLv3 | Include license and applicable notices |
| **Expat** | `MIT` | XML metadata parsing | Compatible | Preserve copyright notice and license |
| **LittleCMS 2** | `MIT` | Linked library (`color-management/`) | Compatible | Preserve MIT copyright notice |
| **libzip** | `BSD-3-Clause` | Linked library (`formats/`) | Compatible | Preserve BSD-3-Clause notice |
| **SQLite** | `blessing` (Public Domain) | Linked library (`apps/desktop/`) | Compatible | Acknowledge public-domain dedication |
| **nlohmann/json** | `MIT` | Header-only library | Compatible | Preserve MIT copyright notice |
| **GoogleTest** | `BSD-3-Clause` | Test-only dependency (`tests/`) | Compatible | Test suite only; not shipped in runtime installer |
| **OpenCV** *(Phase 2+)* | `Apache-2.0` | Linked library (`tools/selection`, retouching) | Compatible with GPLv3 | Preserve Apache-2.0 `NOTICE` and license text |
| **ONNX Runtime** *(Phase 6)* | `MIT` | Linked / isolated worker (`ai/`) | Compatible | Preserve MIT copyright notice |
| **Ghostscript** *(Optional)* | `AGPL-3.0-or-later` | **NOT BUNDLED**; optional external user-installed tool only | Requires explicit legal review prior to bundling | Do not bundle or link by default; prefer native PDF/X writer |
| **Optional Offline AI Models** *(Phase 6)* | Per-model (`MIT`, `Apache-2.0`, `BSD`, `CC`, etc.) | Opt-in download via Model Manager | Audited individually per model | Display license text, hardware requirements, and SHA-256 before download; never bundle incompatible weights |

> **Important Note on Process Separation**: Separating external tools into child processes does not automatically eliminate copyleft obligations when those binaries are redistributed together in an offline installer. All bundled binaries remain subject to corresponding-source verification prior to release.

## Distribution & SBOM Compliance Checklist

- [ ] **SPDX / License Headers**: Include `SPDX-License-Identifier: GPL-3.0-or-later` headers in all original source files introduced in Phase 0+.
- [ ] **Automated SBOM Generation**: Emit a versioned CycloneDX or SPDX Software Bill of Materials (SBOM) in CI for every release build, capturing exact pinned dependency versions and transitive licenses.
- [ ] **Corresponding Source Offer**: Accompany any binary release (especially Windows offline installers bundling GPL/LGPL components) with exact matching source archives or a written source offer covering Omega Graphics Studio and any bundled copyleft dependencies.
- [ ] **Pinned Version Audit**: Re-verify exact licenses of transitive dependencies (including `vcpkg`, Cargo crates via `cargo-deny`/`cargo-license`, and Linux packages) after Phase 0 dependency pinning and before every public release.
- [ ] **Original Branding & Assets**: Use exclusively original product naming, icons, visual identity, and properly licensed fonts/ICC profiles. Do not copy proprietary Adobe branding or UI assets.
- [ ] **Code Signing & Offline Integrity**: Sign Windows installers, publish SHA-256 release checksums, and verify zero unexpected network calls during offline operation.

### Bundled fallback fonts

Omega includes unmodified Noto Sans Meetei Mayek, Noto Sans Bengali and
Noto Sans Devanagari Regular from Debian fonts-noto-core, licensed under
SIL Open Font License 1.1. See typography/fonts/OFL.txt or Help → Noto font license.

### Meitei Mayek phonetic reference

Omega uses its own Qt implementation. Its alternate reading for Roman words
was checked against the Latin input direction of Mayek AI's MayekScript
by SB Luwang, Omega Offset Printers. The reference identifies the
meiteilon/meitei-mayek phonetic specification v0.2.0 under Apache-2.0.
Reference file https://github.com/pastemedia/Manipuri-AI/blob/main/training/mayekscript.py
Git blob bca1acc89a0bf1c483ec4d15fc585f6d01c6be6f.
Omega does not bundle the Mayek AI translation model or its memory.
