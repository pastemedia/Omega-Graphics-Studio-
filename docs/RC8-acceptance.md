# Omega Graphics Studio 1.0 RC8

## Review the editing experience

1. Open Ctrl+K. Search for “Type in” and press Ctrl+D. Close and reopen the palette. Confirm the pin remains under Pinned. Run it and check Recent, which retains the last 12 distinct commands launched from this palette. Pins and history are local to the user profile. Renamed commands can lose their pin. An empty result never launches a fallback action.
2. Search for Meitei Mayek, বাংলা or हिन्दी, press Enter and click a clear spot on the page. Type m, use Alt+Right, then Alt+1. The three buttons represent the current page. Shift-click still teaches a local spelling. F6 cycles languages. F7 toggles literal entry. F8 controls predictions. Ctrl+Space requests suggestions. Ctrl+Enter commits the text layer.
3. With each phonetic language selected, commit ꯃꯤ, কি or कि from an input method. Backspace should remove the committed cluster and Ctrl+Z should restore it. Also check forward Delete and combining marks. During phonetic entry, Backspace still reverses one Roman keystroke. Segmentation follows Qt grapheme boundaries. Complex conjuncts can differ by platform and Unicode version.
4. The automated tests simulate preedit and commit events, page navigation, selection and undo in all three languages. They do not establish native Windows IME compatibility, linguistic accuracy or screen-reader performance.

## Review a print job

Use Window → Preflight review and select a print preset. Search text matches the layer, issue, code and remedy. Copy all and Save JSON include every finding across all severity and text filters. Edits invalidate the report. The file is written through QSaveFile. Check paths for private data before sharing.

The example 05-Stack.ogd with the offset A4 preset produces RGB and bleed warnings. Filtering to bleed and saving must still produce both. The JSON field passed means zero errors. It allows warnings and does not certify print output. Layer-specific findings include layer_id. Go to layer selects root layers only. Nested layers still have IDs in the report. The revision identifies a working document state, not a signed proof.

With a 300 DPI document, a raster inside a group scaled twofold horizontally should trigger an error at 150 DPI. A scale of 1.1 should warn against a 300 DPI target and 250 DPI minimum. A unit horizontal shear gives approximately 185.41 DPI. These checks use the largest singular value of the composed pixel-to-inch transform. A hidden group excludes its children. The calculation assumes one layer pixel per source sample and cannot infer prior destructive resampling.

## Validation and remaining field work

Linux checks include the CTest suite, CLI, Python SDK, offscreen desktop display scales and a smoke test after extraction. The Windows workflow now requests installed-application tests at 100%, 125% and 150% on its build agent. Those Windows tests, trusted signing, upgrades and rollback still need a Windows run.

Use the [RC6 protocol](RC6-acceptance.md) for the original 180 observations. The separate RC8 follow-up has 120 observations across 30 participants. Generate a blank worksheet with `python tools/field_trials.py create followup.csv --rc8`. Score with `python tools/field_trials.py score followup.csv --rc8`. Require all rows, at least 95% solo success and no silent loss. Review results by language and role. No independent participant results have been recorded. Physical proofing and an independent PDF/X report on the actual press output remain necessary.

## Engineering self-review

The comparisons use command discovery in VS Code, direct script entry in platform input methods and issue navigation in Adobe InDesign as workflow references. No controlled comparisons against those products were run.

| Area | RC7 | RC8 | Remaining gap |
| --- | ---: | ---: | --- |
| First use and UI | 9.1 | 9.2 | Unassisted trials and assistive technology |
| Multilingual | 8.8 | 8.9 | Fluent review, real IMEs and difficult conjuncts |
| Image and vector | 9.4 | 9.4 | Spatial filters, per-step masks and live node transform previews |
| Publishing | 9.0 | 9.2 | Navigation within groups, print proof and external validation |
| Saving and recovery | 9.1 | 9.1 | Windows rollback and cross-tab recovery |

Equal-weight estimates move from 9.08 to 9.16 out of 10. Display review exposed pale text on white alternate rows and a duplicate search result. Both were corrected and the dark-theme views were recaptured. A 9.5 rating remains unverified.
