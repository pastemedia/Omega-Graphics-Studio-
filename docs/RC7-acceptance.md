# Omega Graphics Studio 1.0 RC7

## Editing checks

1. Open a copy of an RC6 photo with Live colour. Press Ctrl+Alt+P and check the existing settings. Add a second step, limit it to Midtones and reduce Saturation. Compare shows the original on the left. Disable the step and check that the original grade remains. Earlier and Later change processing order. Each range uses the luminance entering that step. Auto tone, Auto balance and the neutral picker use its preview input.
2. Save as stores the whole stack in local preferences even if you later cancel. Copy settings transfers only the active step. Loading a single preset edits the active step. Loading a multi-step preset replaces the stack after confirmation when a grade is present. Apply, undo once and redo. Save as OGD, close, reopen and check each step. The Linux example 05-Stack.ogd uses +45 saturation then a midtone adjustment of +18 contrast and −75 saturation.
3. A stack runs before the layer mask. Each adjustment rounds to 8-bit premultiplied RGBA. Strong exposure can clip data going into the next filter. Revisit the original filter to recover detail. Live colour supports tone, colour and split toning. Image assistant operations remain separate. The preview is a reduced layer view with a 32-megapixel source tile limit. Check final output at full size. Older versions read only the first grade and editing there can discard subsequent grades.
4. On a vector press A. Shift-click at least three anchors on one contour. Path → Distribute horizontally keeps the two extremes. Check even spacing and move a handle. Transform selected anchors scales about their mean in document space, rotates clockwise and translates in pixels. Handles follow the same transformation. Negative scales reflect. Cancel, then retry on a scaled layer. Symmetric conversion mirrors the outgoing handle at interior nodes. Open endpoints are skipped. Split segment uses Bézier parameter t, so 25% on a curve can differ from a quarter of its length. Undo each operation.
5. Retain the [RC6 field study](RC6-acceptance.md) for continuity. Record these extra tasks separately for production designers. Track unassisted completion, time, errors, data loss and whether they can identify which step caused clipping. No independent sessions are counted here.

## Performance

The benchmark uses one seeded 2560 × 1440 premultiplied image and three sequential grades on shadows, midtones and highlights. The timer excludes input preparation, image copying, display and disk writes. Build the optional target with `cmake --build build --target benchmark_grades --config Release` and run `build/tests/benchmark_grades final.raw` on a single-configuration Linux build. Use the same fixture against RC6 by copying tools/benchmark_grades.cpp and its CMake target into a separate RC6 checkout.

Three runs per version on the same Linux host, each with one warm-up and five timed iterations, gave medians of 422.462 ms for RC6 and 232.936 ms for RC7. Elapsed time fell 44.9% on this fixture. There was considerable timing variation. No general startup, canvas or export speedup is inferred. Final raw files matched byte for byte. SHA-256 was `b510f850ece46bccd9a5be9b11098c3365b71240b39e4515ceb5d461431fe1bf`.

The parallel pixel pass now computes tonal weights directly. This removes a 14.06 MiB temporary mask per zoned pass at this size. The editor caches the input of the selected step during slider changes. Later steps still run on each refresh.

## Self-review

Photoshop Smart Filters and Affinity Photo live filters inform the reversibility and reuse criteria. Illustrator and Inkscape inform the precision and path editing criteria. These are workflow comparisons without head-to-head timing or independent user ratings.

| Area | RC6 | RC7 | Remaining evidence or capability |
| --- | ---: | ---: | --- |
| First use | 9.1 | 9.1 | Unassisted and accessibility trials |
| Multilingual | 8.8 | 8.8 | Fluent reviewers and native IMEs |
| Image and vector | 9.2 | 9.4 | Spatial filters in stacks, per-step masks, live transform preview and large jobs |
| Publishing | 9.0 | 9.0 | Physical press proof and independent PDF/X validation |
| Saving and recovery | 9.1 | 9.1 | Signed Windows upgrade and rollback tests |

Equal-weight engineering estimates move from 9.04 to 9.08 out of 10. The 9.5 target remains open.
