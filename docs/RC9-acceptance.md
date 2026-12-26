# Omega Graphics Studio 1.0 RC9

## Three checks to reproduce

1. Open the Linux sample examples/06-Filter-mask.ogd. Select the photo, press Ctrl+Alt+P and open Mask. The inverted ellipse preserves the green sphere while desaturating the surrounding image. Show mask tints the spatial coverage cyan before the tonal range, strength and layer mask are applied. Drag the centre or adjust the radii as percentages of the original image bounds. Try Rectangle and rotate it. For Linear gradient the X radius controls half the transition width. The second radius and feather apply to closed shapes only. Apply, undo, redo, reopen and verify a PNG.
2. Select several anchors on one contour with A and Shift-click. Under Path choose Transform selected anchors. Enter 90° on a layer scaled 2× horizontally. The preview shows the original dashed outline and the proposed curve in cyan. The canvas retains the source artwork and overlays the proposed geometry. Disable Show on canvas to compare, then cancel. Reopen and accept. Expect a single history operation. Width and height scale about the mean anchor position, followed by rotation and translation. The preview covers a contour and its handles. It does not simulate a final shaded render or a multi-object transform.
3. From Ctrl+K choose a language, click the page and type the Roman input below. Press Space. Verify the next word with Alt+1, then undo. Repeat with personal spellings and a native input method on Windows. Have fluent reviewers evaluate naturalness and spelling independently.

| Script | Input | Display | Next suggestion | Added rows |
| --- | --- | --- | --- | ---: |
| Meitei Mayek | thouramgi | ꯊꯧꯔꯝꯒꯤ | ꯃꯇꯝ | 107 |
| Bengali | udbodhon | উদ্বোধন | অনুষ্ঠান | 79 |
| Hindi | udghatan | उद्घाटन | समारोह | 74 |

## Evidence and limits

Each filter stores one geometric restriction in layer coordinates. It follows the transformed layer during rendering. Colour-only looks retain the active restriction. Masked presets replace it and adapt to the destination image. Full image removes it. Reset clears the step. Paint and subject selection are still layer-level tools. The preview uses a reduced image. Check the full-size result for fine edges. RC8 and earlier can ignore an RC9 mask and apply colour across the whole image. Avoid editing these files in earlier versions.

Regression tests cover the ellipse interior and feather, inversion, a rotated rectangle, a translated gradient, persisted PNG appearance, preset recall and vector cancellation. The separate verification archive contains screenshots, Linux test logs and the review sheets. The 1,304-case typing worksheet includes aliases, combinations and suffixes. All 260 added keys produced their stored NFC-normalized output. All 1,029 prior worksheet conversions remained unchanged. Suggestions can change. This checks mapping consistency only. Use RC9-words.tsv to flag questionable words and record approved alternatives. The participant sheets remain blank.

## Comparative self-review

Photoshop Smart Filters and Affinity Photo provide workflow references for local effects. Illustrator and Inkscape inform the node preview comparison. Platform input methods provide a reference for candidate choice. These are engineering judgments without controlled product comparison or independent user scores.

| Area | RC8 | RC9 | Remaining gap |
| --- | ---: | ---: | --- |
| UI and first use | 9.2 | 9.2 | Unassisted discovery and accessibility |
| Multilingual | 8.9 | 9.0 | Fluent review, alternate spellings and native Windows IMEs |
| Image and vector | 9.4 | 9.5 | Per-step brush masks, multiple regions and filled object previews |
| Publishing | 9.2 | 9.2 | Contract proof and independent PDF/X results |
| Saving and recovery | 9.1 | 9.1 | Signed Windows upgrade and rollback |

Equal-weight estimates move from 9.16 to 9.20 out of 10. See [RC8 field checks](RC8-acceptance.md) for remaining human, Windows and print validation.
