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

## Revised decision

Keep the native writer and zlib compression. Require an explicit CMYK output profile for both PDF/X targets. LittleCMS opens that file, builds the transform and checks the embedded profile again on readback. The profile description replaces the old hard-coded FOGRA39 label. Plain PDF 1.6 is available through the low-level API without a PDF/X declaration.

Before publishing a proof, QPDF parses the object graph with automatic repair disabled. The checker follows the catalog to the output intent, reads the ICC stream and checks the page boxes, resources and content operators. Expat reads the PDF/X version from XML with namespace resolution. The check is specific to this writer's single-page output.

## Consequences

Builds require QPDF, Expat and LittleCMS. Existing PDF/X integrations must pass a printer profile. The profile fixture in the tests is synthetic and has no production colour meaning. A release still needs independent standards validation, comparison with a reference RIP and physical proofing. The built-in report cannot establish visual equivalence or full ISO conformance.
