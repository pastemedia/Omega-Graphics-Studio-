# ADR-007: Native PDF/X-4 Stream Writer (`omega_prepress::PdfXWriter`)

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [ADR-001](ADR-001-licensing-gplv3.md) · [ARCHITECTURE.md](../architecture/ARCHITECTURE.md) · [pdf_writer.hpp](../../prepress/include/omega/prepress/pdf_writer.hpp)

## Context

Phase 5 requires print-ready PDF export (targeting PDF/X-4 / ISO 15930-7) that preserves:

- Native cubic Bézier vector paths, fills, strokes, caps/joins, and dashes
- Raster layers as Flate-compressed Image XObjects with alpha `/SMask`
- Eligible embedded TrueType/OpenType fonts (`/FontFile2`) and outlined complex-script glyphs (Devanagari, Bengali, Meitei Mayek)
- Explicit page boxes (`MediaBox`, `BleedBox`, `TrimBox`) and optional crop/bleed/registration marks
- ICC `OutputIntents` (`/S /GTS_PDFX`), XMP PDF/X-4 metadata, and zero AGPL-3.0 Ghostscript dependency

## Options Compared

| Option | License | Dependency Weight | PDF/X-4 Boxes & OutputIntents | Offline Windows/Linux Portability |
|---|---|---|---|---|
| **Skia `SkPDF`** | `BSD-3-Clause` | Very heavy (optional flag, off by default) | Limited direct `BleedBox`/`TrimBox`/XMP control | Tied to `-DOMEGA_ENABLE_SKIA=ON` |
| **PoDoFo** | `LGPL-2.0-or-later` | Medium (extra OpenSSL/libxml2/fontconfig deps) | Full | Harder offline `vcpkg` maintenance |
| **Native `PdfXWriter`** (`zlib` only) | `GPL-3.0-or-later` | Zero extra deps (`ZLIB::ZLIB` already linked) | Exact byte-level control over boxes, `OutputIntents`, XMP, vectors, and `xref` | 100% deterministic across Linux & Windows |

## Decision

Implement a self-contained native **PDF 1.6 / PDF/X-4 stream writer** (`omega_prepress::PdfXWriter`) directly in `prepress/` using only `zlib` (`FlateDecode`), paired with a built-in structural validator (`validate_pdf_bytes`).

## Consequences

- **Positive**: Zero new external dependencies, zero AGPL risk, exact `MediaBox`/`BleedBox`/`TrimBox` coordinates, byte-verified `xref` tables, preserved vectors, and consistent complex-script rendering via outlined glyph Bézier paths plus embedded `/FontFile2` font streams.
- **Negative / Follow-Up**: Native CMYK planar storage and third-party commercial RIP certification (e.g., veraPDF / Callas pdfToolbox / physical press proofing) remain scheduled for Phase 6.
