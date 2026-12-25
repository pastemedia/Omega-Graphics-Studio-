# ADR-005: Multilingual Typography Pipeline (HarfBuzz, FreeType, ICU)

- **Status:** Accepted
- **Date:** 2026-12-25
- **Related:** [ARCHITECTURE.md](../architecture/ARCHITECTURE.md) · [ADR-003](ADR-003-render-backend-abstraction.md)

## Context

Omega Graphics Studio targets graphic design, signage, packaging, and print workflows requiring accurate complex-script shaping for **English**, **Hindi (Devanagari)**, **Bengali**, **Manipuri in Meitei Mayek** (`U+ABC0–U+ABFF`, `U+AAE0–U+AAFF`), **Manipuri in Bengali script**, and other Unicode scripts. Naive per-code-point rendering or Qt-only layout abstractions break conjuncts, combining marks, vowel reordering, cluster-level fallback, caret navigation, and vector outline export needed for print production.

## Decision

1. Own the typography layout engine directly in `typography/` using:
   - **ICU** (`UBiDi` for bidirectional ordering and `BreakIterator` for grapheme, word, and line-break opportunities).
   - **Cluster-Aware Font Fallback**: Resolve fallback fonts across compatible grapheme/syllable clusters so complex scripts (Meitei Mayek, Bengali, Devanagari) never split a single syllable across mismatched fonts.
   - **HarfBuzz** (`hb_shape`) for OpenType shaping (`kern`, `liga`, `calt`, Indic/Universal Shaping Engine features).
   - **FreeType** (`FT_Outline_Decompose`) to extract resolution-independent `VectorPath` outlines for rendering across all `IRenderBackend` implementations and PDF/SVG export.
2. Preserve logical UTF-8 text and styled runs as the authoritative model inside `TextLayer`.
3. Support point text, multi-column frame text, text-on-path, system IME pre-edit composition (`QInputMethodEvent`), and caret/selection mapping derived from HarfBuzz cluster indices.
4. Implement **Convert Text to Outlines** non-destructively by preserving the original editable `TextLayer` (hidden or source-linked) alongside the generated vector group.
5. Respect font embedding permission flags (`fsType` / OS/2 table) when exporting PDFs or packaging projects.

## Consequences

- **Positive**: Print-accurate complex-script shaping consistent across display (`QPainter` / `Skia`) and export (SVG / PDF); faithful caret/selection behavior in mixed-script lines; non-destructive outlining workflow for print shops.
- **Negative / Trade-offs**: Script-specific hyphenation requires suitable dictionaries and must not be assumed available. Complex fallback and IME integration require real-language fixtures and native-speaker review.

## Verification & Compliance Notes

- Maintain mandatory golden-image and shaping fixtures in `tests/fixtures/typography/` covering English, Hindi (Devanagari), Bengali, Manipuri in Meitei Mayek (`U+ABC0–U+ABFF`, `U+AAE0–U+AAFF`), Manipuri in Bengali script, combining marks, ZWJ/ZWNJ sequences, and mixed-script RTL/LTR lines.
- Test caret hit-testing and clipboard round trips without breaking grapheme clusters.
