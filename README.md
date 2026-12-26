# Omega Graphics Studio

**Omega Graphics Studio** is an offline desktop editor for layered raster and vector artwork. The Qt 6 application has Photo, Develop, Vector and Prepress workspaces. Windows x64 is the primary target. Linux builds are supported. The project is under active development and licensed under GPL-3.0-or-later.

## 1.0.0 release candidate 10

**Paint a filter mask** — Select a photo and press Ctrl+Alt+P. Set an adjustment, open Mask and click + Brush. Drag across the preview. Each stroke is editable as a region. Combine up to 32 shapes and strokes per filter with Add, Subtract or Intersect. Use Show mask to see the combined coverage. Earlier builds can ignore the extra regions and brush paths. Keep a copy and send rendered exports to recipients using older versions.

**Rendered node previews** — Press A on a vector, select anchors and choose Path → Transform selected anchors. Inspect fills, strokes and surrounding artwork on the canvas and in the dialog. Compare outlines adds the original and proposed geometry. Cancel discards the proposal. OK records one edit.

[RC10 acceptance checks and limitations](docs/RC10-acceptance.md)

## 1.0.0 release candidate 9

**Per-filter masks** — Select a photo layer, press Ctrl+Alt+P and open Mask. Drag on the preview to place a mask. Choose an ellipse, rectangle or linear gradient. Invert the affected area or turn on Show mask to inspect coverage. Older releases ignore these masks and can apply the adjustment across the layer. Keep original files and share a rendered export with older clients.

**Live node transforms** — Press A, select anchors with Shift-click and choose Path → Transform selected anchors. Compare the dashed original and cyan proposal in the dialog. Toggle the canvas outline and accept once or cancel.

**Typing** — 260 additional dictionary entries cover regional names, publishing, events and everyday terms. Try thouramgi in Meitei Mayek, udbodhon in Bengali or udghatan in Hindi, followed by Space and Alt+1.

[RC9 test notes and limitations](docs/RC9-acceptance.md)

## 1.0.0 release candidate 8

**Find and pin commands** — Press Ctrl+K and search by name, category or script. Ctrl+D pins the highlighted result. The menu includes Pinned and Recent. Type “Meitei”, “বাংলা” or “हिन्दी”, press Enter and click the canvas.

**On-canvas suggestions** — Alt+Right and Alt+Left page through up to nine options. Alt+1 to Alt+3 picks a word from the visible page. Backspace edits the Roman input during composition. After commitment, supported Indic character clusters can be deleted as a unit.

**Preflight** — Open Window → Preflight review. Check the preset, search by layer, code or remedy and save the full JSON report. Resolution checks account for parent transforms and shear. Reports may include local asset paths. Review warnings even when the report has no errors.

[RC8 validation and limits](docs/RC8-acceptance.md) includes test steps, compatibility, scoring and the follow-up study.

## 1.0.0 release candidate 7

**Live colour stacks** — Select an unlocked raster layer and press Ctrl+Alt+P. Add up to 12 ordered adjustments. Each step has its own tonal range, strength and enable switch. Compare with the original, move a filter earlier or later, then Apply. Save as stores the stack locally for reuse. RC6 displays only the first step. Keep copies for older versions.

**Precision nodes** — Press A on a vector layer, select anchors with Shift-click and open Path in the context bar. Distribute anchors, transform a selection in document space, make handles symmetric or split a segment at an exact curve parameter.

**Performance and validation** — [RC7 test notes](docs/RC7-acceptance.md) cover preview caching, the measured change in tonal processing, compatibility and remaining field checks.

## 1.0.0 release candidate 6

**Linked campaigns** — Press Ctrl+Shift+N, choose Campaign sets and open a linked set. Use Studio → Sync campaign to preview shared copy, fit long headlines and apply a saved kit's palette. Select the fields and layouts to update. Changes take one undo per affected tab. Save the set with Pages → Save book. Previously independent RC5 layouts remain independent.

**Creative tools** — In Path workshop try Twist around centre or Bulge / pinch on an unlocked vector. Image assistant adds Local clarity and Shadow recovery with a source-pixel radius and optional original backup.

**Validation** — See [RC6 testing and scoring](docs/RC6-acceptance.md) for reproducible checks and the field study. Windows signing is opt-in on a trusted agent with an authorised certificate.

## 1.0.0 release candidate 5

- **Campaigns** — Press Ctrl+Shift+N and filter Campaign sets. Echo Field, Seed Swap and Moonrise each include three editable layouts. Open set creates three independent tabs. Pick one layout to use it alone. The gallery now contains 38 designs and filters for square, vertical, horizontal and Story sizes.
- **Canvas typing** — Tab keeps recognized complete words by default. Click a suggestion or press Alt+1–3 for a variant. Ctrl+E opens the preference. F7 switches to system input for literal text. Common bare domains and mailto addresses are recognized. For uncommon identifiers or edits inside an address, use F7.
- **Sharing PDF** — Eligible path lettering and opaque foreground text immediately below a single unmasked tone curve now retain Unicode mappings. Inspect named exceptions before saving. Pages → Review ZIP includes per-page totals in Preflight.txt. Check extraction in the intended viewer. Masks, clipping, opacity, complex stacking and incomplete text can still force raster or outline output.

See [RC5 acceptance and scoring](docs/RC5-acceptance.md) for test cases and limitations.

## 1.0.0 release candidate 4

- **Books** — Each visit to Pages starts with the book membership. Proof selections expire. Saving with missing pages or masters requires a separate edition with a new filename. Overwriting the open book first creates a verified, adjacent `*.previous.ogbook` copy. Open it like a book to restore work. These copies retain all content and consume disk space. Manage them with the same privacy and retention practices as the originals.
- **Contents** — Generated section headings and numbers follow output order and starting folio. Use Preview before publishing. Keep generated layer names and layout intact. Rebuild the publication if it needs additional rows. Custom tables, edited templates and arbitrary cross-references need manual checks. Extracts are renumbered.
- **Typing** — F7 switches between phonetic and system input for literal fields. Alt+0 restores a contiguous token while typing. Common email addresses, www links, HTTP links and mixed product codes are protected automatically. Check unfamiliar patterns. A plus beside a suggestion indicates an extension. Try `nayi dilli` for नई दिल्ली.
- **Brand kits** — New exports can carry family, style and PostScript identifiers. Older files use the filename. Missing or ambiguous faces retain the requested name until remapped. Choose local fonts and save the kit before applying those styles.
- **Recovery** — Select all components of an interrupted RC4 book in Recover workspace to restore saved order and master assignments as a new group. Partial recovery opens loose copies. Choose Review versions to inspect individual checkpoints. Later preserves unchecked items. Dismiss selected permanently removes checked recovery copies after confirmation.
- **Sharing and discovery** — Sharing PDF warns before committing limited searchable output. Ctrl+O can place supported raster images and import layered PSD or OpenRaster copies. Search the 29 gallery designs for visiting card, vertical, square or Instagram Story.

See [RC4 acceptance and scoring](docs/RC4-acceptance.md) for test cases and remaining release gates.

## 1.0.0 release candidate 3

### Publish one book at a time

Open a book and choose **Pages → All book pages**. Other projects stay out of the page list. Choose **Add from tabs** to bring in a standalone project as a page or master. Confirm the additional artwork by name before saving or exporting. Selecting all book pages again deselects added pages. From a standalone project, **All loose tabs** selects standalone documents, including any blank tabs. Use **Preview** to step through the selected pages with their masters. Check generated footers and print marks in the exported proof.

### Share searchable artwork

**Export PDF for sharing** embeds the shaped outlines of eligible text clusters in Type 3 fonts with Unicode maps. Try searching and copying the original text in a PDF reader. This preserves the visual design without distributing the complete source fonts. Use fonts licensed for embedding. **Export outlined PDF** produces artwork without selectable text. PDF/X continues to use the existing press path.

Rotated path lettering, incomplete layouts, nonmonotonic glyph runs and flattened effects may lose text search. Check every proof in its intended reader. A PDF can contain selectable text under another object. Remove confidential content from the document before sharing. Reading order and PDF/UA accessibility have not been certified.

### Type, correct and revise

In Bengali mode, try **ami bangla bhalobashi**. Tab keeps the completed **আমি বাংলা ভালোবাসি** when there is no candidate. Known spellings no longer offer an automatic literal approximation. Hindi accepts both **mahan** and **mahaan** for **महान**. Use My spellings for personal readings. Use **Fit safe** in an export warning to try fitting text inside the default print safety margin. Move the text anchor inward if the warning remains. Confirm the result against your actual press preset.

Undo to the last saved history position clears the modified indicator. Redo or editing onto a new branch restores it when appropriate. Recovery revision numbers continue to advance. On compact workspaces **Preflight review** opens in a larger floating panel. Drag it back to dock it.

### Design library

The gallery has 28 starting designs, including Pottery class, Harvest rice, Night sky and Vinyl session. Search **Instagram** for the square Social format. Hover over a tile to check pixel dimensions. The vector browser distinguishes grouped results from individual entries. Rice harvest, Water lily, Hill railway, Pottery, Record player and Observatory each have ten editable variations. On unfilled paths, Path workshop opens on a stroke operation.

## 1.0.0 release candidate 2

### Recover interrupted work

After an interruption, **Recover artwork** shows a preview, timestamp, revision and layer count. Choose the last committed edit, the previous checkpoint or an available unfinished typing draft. **Recover copy** opens an unsaved document. Save it under a new name. **Later** leaves the session available on the next launch. Selecting an earlier version keeps newer work available for another launch.

RC2 retains two distinct checkpoint revisions per document during editing. Repeated checkpoints of the same revision reuse its slot. Copies are ordered by write sequence so a rollback to a lower revision can still be recovered. A missing or malformed session index no longer hides an otherwise readable snapshot. If the newest file cannot be read and the previous one is usable, the dialog warns that recent edits may be missing. RC1 recovery files can still be read. Older builds do not recognise RC2 checkpoint filenames.

Checkpoints can use roughly twice the disk space of a single recovery file, plus temporary writes and typing drafts. They are temporary, per-document copies. They do not preserve undo history or reconstruct book links. Save editable projects and books regularly.

### Protect existing output

Staged project saves, single-page image and PDF exports, editable books, proof PDFs, press archives and review packs check destination contents before replacing a file. If a destination changes during preparation, check the other editor and save to a fresh name. Verifying existing output adds disk reads. The check cannot prevent a separate process from writing in the final instant between comparison and commit.

When saving a book, Omega also reloads each serialized page and checks its document identity, revision, layer count, root order and structural validity before replacing the destination.

## 1.0.0 release candidate 1

### Work on selected text

Open **Window → Text styles** or search with Ctrl+K. Select one unlocked text layer to edit size, tracking and leading. Open **Window → Paragraph layout** for alignment, columns and gap. Columns and gap are available for frames. Finish any active typing session before editing a style.

Use **Save selected style** to store the current settings locally. Select several unlocked text layers with Shift-click and choose **Apply style**. Undo reverses the batch in one step. These styles apply a snapshot of the spacing, size and paragraph settings. They preserve the existing fonts, colours and wording across scripts. Replacing a saved style does not change previous applications.

**Outline selected text** inserts vector artwork immediately above the selected text and sets the editable source opacity to zero. Undo restores the text. Check overflow and missing characters first. The command rejects locked, hidden, grouped, masked or clipped text, clipping bases and empty outline results.

### Review before printing

Open **Window → Preflight review** to check the current page. Confirm the preset and rerun after changing it. Filter by severity and select a finding to see its explanation and suggested fix. Go to layer works for a uniquely named top-level layer. The report clears after an edit, undo or redo. Copy report includes every finding, regardless of the current filter. The report is a diagnostic and does not certify PDF/X compliance.

Use **Window → Create recovery checkpoint** for an extra local recovery copy before a complex edit. Recovery is temporary. Save a project or a version for permanent storage.

### Learn an image mask from examples

Choose an unlocked photo and open **Mask studio** with Ctrl+Alt+M. Choose **Learn from samples** and click a subject colour, then a background colour. Use the Keep and Remove choices to add examples, up to 32 total. Adjust Falloff, inspect the matte, then use the brush to refine it. Apply stores the mask without rewriting source pixels.

An offline nearest-neighbour classifier compares the source colours to your labels. It has no object recognition model. Similar colours on both sides of an edge can confuse it. Undo sample removes the last example. Training points belong to the open dialog and are not stored with the finished mask.

## Direct gradients and colour presets in 0.9.0

- **Shift+G** starts a linear gradient on one selected, unlocked vector layer. For a radial gradient choose **Create → Draw radial gradient**. Drag from the start to the end, or from the centre to the radius. Hold Shift for 15° increments. Escape or right-click cancels the preview. Release commits one undoable edit and returns to Move.
- A normal drag places one gradient across every filled path, replacing their previous fills. **Hold Ctrl when starting the drag inside a shape** to target only the topmost filled path at that point. Strokes and paths without fills are left alone. The ramp starts with the existing gradient stops or goes from the existing solid colour towards the current ink. A contrasting endpoint is used for nearly identical colours.
- **Create → Gradient fill** now defaults to keeping existing gradient placement when a gradient is present. This updates the stops of all gradients on that layer together. Clear the checkbox to fit each path separately and replace individual fills. The position of a radial gradient is stored in layer coordinates, so nonuniform scaling can stretch the result.
- **Ctrl+Alt+P** opens Live colour for an unlocked photo. Choose a preset, adjust the controls and click **Save as** to keep a named preset locally. The preset stores adjustment settings, range, strength and enabled state. No source image or mask is copied. Save and Delete change the local library immediately. Apply commits the layer correction, while Cancel leaves the layer unchanged. The six built-in choices use the Develop colour settings without vignette or clarity.
- The histogram tracks the corrected preview before masking. It excludes transparent pixels and stays on the corrected image when Compare or Show clipping is active. Preview statistics are approximate and are not a press proof.

## Creative editing in 0.8.0

- **Move → Arrange** spaces three or more objects horizontally or vertically by their gaps or centres. Shift-click objects and use Equal gaps in F4 for a shortcut. Outer anchors stay fixed. Increase the span first if there is no room for equal gaps.
- **Create → Gradient fill** previews the page and shows transparency over a checkerboard. Add a stop in the widest interval, edit its position, colour or opacity and reverse the ramp. Make linear and radial fills with up to eight stops. The dialog uses the first path as a starting point and refits the chosen gradient to each nondegenerate path on the layer. Applying replaces individual fills and custom imported gradient geometry.
- **Create → Type echo** adds a shadow, an extrusion of up to 16 copies or a split colour effect behind an unlocked top-level text layer. The copies remain editable independently. Undo removes the effect together.
- **Live colour** can copy and paste correction settings between photos for the duration of a session. Apply to commit or cancel to discard. **Mask studio** can sample up to four common edge colours and remove connected regions. Check subjects touching the edge and refine the mask with the brush.
- **My assets → Refresh matching copies** replaces local artwork on matching unlocked top-level instances on the current page after confirmation. Placements and visibility stay in place. Undo reverses the batch. Links refer to the local library on this computer.
- **Ctrl+Alt+L** adds ten new illustration families with ten variations each and caches search terms while the library stays open. Try camera lens, ঘুড়ি, camping or फूल.

## Studio workflow in 0.7.0

- **F4** opens the Properties inspector. Select a layer to see relevant commands. Edit text size, alignment, leading and tracking directly. Enter a width or height to scale the selection around its top-left corner. Disable Keep proportions to stretch one axis. Drag with Move to see the position, size or angle on the canvas. Use Ctrl+Z for undo.
- **Window → Reset panel layout** restores the default arrangement. Use Save Workspace Preset to keep a custom dock arrangement. F1 includes guided steps for the inspector, publishing and paired masters.
- **Ctrl+Shift+K** jumps between open tabs. Search by tab number, page title or words in visible top-level text layers. For large pages this quick search uses excerpts. Use Ctrl+H for a full text search.
- **Vector library → Recently inserted** lists the last 32 distinct vectors used on this device. Thumbnails are cached while the library is open.
- **Publication composer → Live preview** automatically reflows the manuscript after a short pause for up to 4,000 UTF-16 units. Use Compose pages for larger stories. Saving still creates a separate edition.
- **Pages → Linked master** supports an alternate master for the remaining positions. Choose Odd positions for the first master and a second tab for even pages. After cover puts the alternate on the cover. Positions follow output order, independent of the starting folio. The preview, preflight, proof, review ZIP and press set use the same selection. Save book keeps both masters in an OGBOOK version 3 archive. Use Omega 0.7.0 or later to open it.

## Publication composer in 0.6.0

Open **File → Publication composer**, or search for publication with Ctrl+K. Replace the sample with your text or load a UTF-8 .txt or .md manuscript. Begin a section with a line such as `# Along the lake`. Only these headings have special meaning. Each starts a fresh page. Use Save text to keep an independent copy before closing the dialog.

- Choose Magazine, Newspaper or Journal, then adjust body size, leading, alignment and one to three columns. **Save style** remembers those four settings on this device. The book stores its own values.
- Choose **Compose pages** after edits. Check the page selector for story breaks and headings. The layout uses A4 portrait pages at 300 dpi with 3 mm bleed and body sizes in points. It balances the final columns and optionally adds an editable vector illustration to short pages. The contents page lists up to 16 sections. The limits are 50 output pages and 100,000 UTF-16 units. A word too wide for a column blocks composition.
- **Save and open book** writes an editable OGBOOK with linked story frames and a running master. Open **Pages** for the composite preview and PDF. Keep the extra footer numbering off when using the folio on the master. Master fields include `{title}` for the document title, `{folio}` for a two-digit minimum number and `{side}` for Recto or Verso by output position.
- To reflow, return to the composer from a tab of the complete book. It collects the current heading and body text in original story order. Save the result as a new edition. Local illustrations, added layers, inline formatting and master edits stay in the previous edition. Page edits and manual reordering do not automatically regenerate the contents. Review the contents and numbering again after manual changes. Keep all linked frames together.
- Review ZIP now includes Preflight.txt alongside the source, proof and feedback form. This checks composed artwork including the master. Inspect the final PDF, generated footers, physical proof and printer requirements separately.

## Multilingual lettering in 0.5.0

- Press **T**, click the canvas and use **F6** to change scripts. Press **Alt+0** before the space to restore the Roman letters you typed. Try a name or acronym inside a Hindi sentence.
- **My spellings** accepts phrases. Try `mm ꯃꯩꯇꯩ ꯃꯌꯦꯛ`, `ny শুভ নববর্ষ` or `hello आपका स्वागत है` in the corresponding tab. Each shortcut accepts up to eight words and 96 UTF-16 units.
- Next-word suggestions check the preceding 2,048 UTF-16 units of the active layer, including earlier lines. They favour matching two-word contexts, frequent continuations and recent uses. No separate prediction history is saved.
- In **Edit text**, adjust leading and alignment alongside the preview. **Balance headline** replaces one ordinary space with a line break using the shaped widths of both lines. Use a single line up to 256 characters with at most 40 spaces. Check the overlap warning before applying.
- Search **regional** in the template gallery for Mayek workshop, Bengali New Year and Hindi music evening. Each design has editable text and vector shapes.

## Live colour and Mask studio in 0.4.0

Select a single unlocked raster in Layers. Commands are available from Studio, the selection toolbar and Ctrl+K.

- **Live colour (Ctrl+Alt+P)** stores an editable correction on this layer. Use Auto tone for a percentile-based starting point, Auto balance for grey-world balance, or click neutral grey in the preview. Refine exposure, contrast, highlights, shadows, whites, blacks, temperature, tint, vibrance and saturation. Split tone adds colour to highlights and shadows. Range weights the correction by original luminance. Compare shows the original on the left. Clipping marks full black in blue and saturated channels in red.
- **Mask studio (Ctrl+Alt+M)** builds a layer mask from a border-connected background, a luminance interval, a sampled colour or an existing matte. Choose Reveal all for hand painting. Combine with an existing mask by replacing, adding, subtracting or intersecting. Negative Edge contracts and positive Edge expands. Feather softens the result. Select Paint to reveal or Paint to hide to refine the preview. Apply commits the complete mask as one undoable edit. Reopen Existing mask to continue painting. Tools can toggle, invert or remove it.
- Both dialogs work with the source raster up to 32 megapixels of allocated tile bounds. Preview is scaled. Border detection works best on uniform backgrounds. Full-size masking runs on a worker and cancellation discards its result when it finishes. Mask pixels persist, individual strokes and detection settings are session-only. Live colour is evaluated before the layer mask. Ordinary Image assistant filters still edit pixels.
- Save as OGD to keep editable corrections. Older versions may ignore live colour. Use Export transparent PNG for reusable cutouts. Hide any opaque background layers first. Standard PNG and PDF keep the white page. The PDF writer composites dependent layers. SVG export refuses live corrections. Verify interchange formats independently.

## Precision drawing in 0.3.0

- **Pen (P)** — click for corners or drag for paired Bézier handles. Hold Shift for 15° angles. Backspace removes the last point. Enter or double-click finishes an open stroke. Shift+Enter or clicking the first point closes a shape with at least three anchors. Escape discards the draft.
- **Node Edit (A)** — select a visible, unlocked vector layer. Use Next contour to cycle through subpaths and paths. Shift-click anchors to add or remove them from the selection. Drag to preview, release to commit, or press Escape to cancel the drag.
- **Precision** — press Enter with one anchor selected for document coordinates in pixels, mm or points. Arrow keys move selected anchors or Move tool objects by 1 px, Shift by 10 px and Alt by 0.1 px. Ctrl-drag anchors to lock one axis. Alt bypasses anchor snapping. Shift constrains a handle angle and Alt mirrors the opposite handle during the drag.
- **Node toolbar** — Smooth creates tangent handles. Corner clears handles. Insert splits the following segment at parameter 0.5. Delete removes selected anchors. Path offers select all, centre alignment on either axis, reversal, opening or closing and the Bézier inspector. Opening removes the closing segment. Fill and stroke are shared across a compound path. Reversing a contour can change nonzero fill winding.
- **Navigation** — Ctrl+2 frames selected artwork. Mouse-wheel zoom follows the pointer. On devices delivering pixel deltas, scroll pans and Ctrl-scroll zooms. Space-drag and middle-drag pan.
- **Practice** — draw three points with P, dragging the second. Press Enter, then A. Pick the first anchor and press Insert. Press Enter to adjust its position, then Ctrl+Z to undo the move. Use Ctrl+2 to inspect the curve.

## Studio Home and project protection in 0.2.0

- Click **Home** or press **Ctrl+Alt+Home** for editable starters, recent files and pinned projects. Search by name or folder. Preview images and paths are stored locally. Remove clears an entry from Home without deleting the project. Drag local .ogd or .ogbook files onto the workspace to open them.
- Choose **Essentials** for a shorter tool rail. Use **Window → Tool rail** on narrow displays. **Ctrl+K** searches multiple words in any order. **View** controls dark, light and high contrast across open tabs.
- Single-project saves reopen and verify a staged copy before replacing the destination. Single-page exports also stage their output. A slow operation displays a modal progress dialog. Cancel discards its result after the active writer finishes. These jobs need space for temporary files and backups.
- Every committed edit still writes a recovery snapshot. Recovery skips the project thumbnail and retries after failures. A recovery copy is local to this machine. Keep independent backups.
- Use Windows CNG or optional OpenSSL Crypto on Unix for larger SHA-256 checksums. Portable fallback remains available. ZIP checksums use zlib.

## Editing and publishing in 0.1.9

- Select one visible, unlocked, canvas-aligned raster before using Eraser, Clone, Heal or Magic Wand. The tool strip shows the target. Duplicate a raster or add a mask to protect the original.
- Press **C** and choose a ratio before dragging. **Enter** applies the crop, **Esc** cancels, **Ctrl+Z** undoes it. Develop previews stay pending until applied or discarded. Cancel returns to editing.
- **Prepress → Colour** can assign or convert a profile with undo. Conversion runs on a working copy. Built-in P3, Adobe RGB and linear RGB exports go through sRGB. The canvas targets an sRGB screen. CMYK simulation is approximate. Verify press files separately with your printer.
- **Pages** starts fresh after a proof. Use **Save book** to commit a layout. Press export lists outstanding findings for the composed pages. Review them before choosing to proceed.
- **Ctrl+K** finds share PDF, replace, typing lessons and menu commands. **Ctrl+Shift+N** includes Loktak journal, Handloom market, Tea label and Bilingual book fair.
- Shift-click a suggested word while composing to store its spelling for that Roman key locally. This replaces any existing mapping. Edit or remove mappings in **My spellings**. Ordinary clicks accept once.

## Writing and publishing

- Press **F1**, search for Mayek, Bengali or Hindi and try the lesson in a separate tab. In Gallery, search for বিয়ে, समारोह or ꯃꯌꯦꯛ.
- While typing, use **Ctrl+E** or right-click for Writing tools. Colour a selection, change the layer font or size, or fit it to the page. Selected colours are stored with the editable layer. Older versions can lose these colours on save.
- Paste literally, then select words and use **Convert selected text** for a preview. Bengali-script Manipuri conversion is experimental and can be lossy. It does not translate Bengali. Verify names and endings. Use **System keyboard** for literal acronyms. Turn off **Native digits** for 0123. Optional script detection switches input for single-script native pastes. F6 overrides it.
- Underlines flag possible spelling errors, repetitions and a few agreement patterns. Right-click a marked word to inspect the suggestion. Phrase prediction covers a small set of common contexts. Review suggestions before using them. Select a word or phrase and choose **Remember selected spelling** to teach a shortcut on this device.
- **Ctrl+H** searches the current tab or all open tabs, including masters. Preview changes before confirming. Locked layers are skipped. Undo each affected layer in its tab. A single-page export warning can open Fit or Wrap when the affected text can be edited.
- While editing point text, a separate local recovery copy updates about half a second after input starts, subject to disk speed. After a crash choose **Include draft** or **Last committed**. A normal finish or Escape clears the draft. OS input still in composition and changes since the last write may be lost. Save explicitly.

## Direct canvas typing

Press **T**, choose **Meitei Mayek**, **Bengali** or **Hindi** in the Text toolbar, then click the page and type with Latin keys. The word changes as you type. Use **F6** to cycle scripts in the same layer. **System keyboard** accepts your installed IME and normal English input. Pasted Unicode stays unchanged.

| Choose | Type | On the page |
| --- | --- | --- |
| Meitei Mayek | `meitei mayek` | ꯃꯩꯇꯩ ꯃꯌꯦꯛ |
| Bengali | `aami bangla` | আমি বাংলা |
| Hindi | `namaste hindii` | नमस्ते हिन्दी |

**Mayek AI reference** — While composing a Meitei Mayek word, press **Alt+M** before adding a space to select its rule-based MayekScript-style reading. For example, the preferred spelling of `imphal` is ꯏꯝꯐꯥꯜ and the alternate phonetic reading is ꯏꯝꯐꯜ. Personal dictionary entries remain the default. Review names before printing. This offline shortcut handles Roman words and digits up to 128 characters. Use `|` for ꯫. No translation service is invoked.

### Predictions and spelling

- Type `mei` in Meitei Mayek. Press **Tab** to accept the first choice. Press **Space** after ꯃꯩꯇꯩ to see common followers including ꯃꯌꯦꯛ. A space keeps the current spelling.
- Click a suggestion or press **Alt+1**, **Alt+2** or **Alt+3**. Check `banlga` in Bengali or `namatse` in Hindi. Suggestions can correct a swapped pair of letters without changing the text until you choose one.
- Press **Ctrl+Space** at the end of a word to request suggestions. This works on existing Unicode text with the matching language selected. **F8** toggles hints for the current edit. The system keyboard stays under your operating system’s control.
- Choose **My spellings** in the Text toolbar. Enter one key followed by a word or phrase per line, for example `meitei ꯃꯤꯇꯩ` or `hindi हिंदी` on the corresponding tab. Save to give your spelling priority. Remove the line and save to restore the default. These explicit preferences stay in local app settings, separate from your project.
- The offline dictionary includes over 600 entries. It uses prefixes, common word pairs, stem and suffix rules, vowel variants and bounded edit distance. Coverage varies by language. Check names and unfamiliar words before printing. Use the system keyboard for precise native spelling.

**Enter** adds a line. **Ctrl+Enter** or **Done** commits an editable text layer. **Esc** cancels. Click existing point text to replace it or move the caret to revise a word. Alt-click to start another layer over it. Undo after committing reverses the whole edit. Finish typing before switching documents. Draft recovery covers on-canvas point text.

Conversion is rule-based. Type lowercase words. In Bengali and Hindi use `aa`, `ii`, `uu` for long vowels, `T` and `D` for retroflex consonants, `M` for anusvara and `~` for a virama. In Meitei Mayek try `ei`, `ou`, `ng` and `kh`. Backspace revises the active Roman spelling. Use **Edit text → Typing → Keys** for individual characters and marks. The dialog also handles rotated, framed, aligned and path text. For exact spellings use native input and check the final proof. Inline type follows the viewport and may shift when the final layout is shaped.

## Workflow update 0.1.4

- **Cut, copy and paste** selected root objects with Ctrl+X/C/V. Groups travel with their children. Select clipping dependencies together. The Omega clipboard stores editable layers, including hidden content, up to 128 MiB. Paste can also place a system clipboard picture. Undo reverses a transfer in the destination document.
- **F1** opens task-based help. Choose a step to launch the relevant action. **Window → Tool rail** offers larger labeled icons, an essentials view and per-tool visibility. At narrow widths Ctrl+K still opens search.
- **Gallery** includes four new fixed-colour editable designs for birthday invitations, cafe menus, workshop certificates and market posters. Use **Node Edit** on an unlocked shape to drag white anchors and turquoise Bézier handles on its first path. Release to record an undo step.
- **Edit text** shows a live composition and samples background contrast. The warnings use approximate object bounds and a 3:1 contrast threshold. Wrapped frames are checked for overlap before export. Review the proof at final size.
- **Image assistant** can keep an untouched hidden original for pixel filters. Remove border background creates a layer mask. Isolate largest connected subject removes smaller islands on simple backgrounds. Check fine details manually.
- **My assets** remembers the local library source on inserted layers. Use Update library artwork to replace that source with an edited instance after confirmation. Refresh linked layer pulls an update into the selected instance while keeping placement. These are explicit operations. Library updates affect future inserts and cannot be undone through the document history.
- **Brand kits** can export and import .ogkit files with their palette, styles, starter symbol and an optional local logo up to 16 MiB. Fonts stay local. Reassign non-default fonts after import. Kit import requires a unique name. Inspect hidden logo content before sharing.
- **Proof** offers a split comparison between the original PNG render and the selected image encoding. The comparison and guide overlays are excluded from saved files.

## Creative suite

**Studio → Vector library** (Ctrl+Alt+L) has 5,780 editable entries. The 56 pictograms and 144 original geometric variations are joined by 4,800 parametric designs, 500 Garland and Brocade frame variations and 280 variations across 28 illustrated families. Search for Manipur, wedding, शादी or বই. Clear Group variants to see all matches. These are generated families of artwork. Search the catalog, browse 48 previews at a time, choose ink, save favourites and double-click to insert. Frames fit the page. Other elements start centered on the canvas.

**Studio → Bézier inspector** (Ctrl+Alt+J) edits path segments in local pixel coordinates. Select a segment, adjust endpoints and cubic controls, split at the midpoint, or convert between a straight line and a cubic. The isolated preview shows one path at a time. Apply records the layer edit in one undo step.

**Vector → Pathfinder** accepts 2–32 unmasked top-level vector objects with up to 5,000 combined input segments. Shift-click objects to select them. Union, intersection, subtraction and exclusion add silhouettes in the active ink while preserving source artwork. Subtract cuts the backmost object with every higher selected shape. Filled shapes use their interiors. Stroke-only contours use round joins and caps. Intersections may flatten curves.

**Studio → Type pairings** (Ctrl+Alt+T) offers 200 combinations of title placement, scale, spacing and rule length. Enter both lines and switch between plain paper and the on-page preview. The result is two editable text layers and a vector accent. Undo removes all three together.

**File → Version history** opens a previous OGD save as a separate copy. Omega keeps ten prior versions per file path in local application storage under the library's versions directory. These copies can contain private or hidden layers and remain after you delete a project. Archiving requires enough disk space for the previous file. A conflicting save, changed digest or unreadable backup stops a normal save. Choose Save As with a fresh name in that case. Continue keeping independent backups. This history covers OGD projects only.

**Studio → Path workshop** (Ctrl+Alt+V) works on one unlocked vector layer. Expand and Inset replace filled paths with offset contours. Outline makes filled shapes from the stroke centreline using the current ink and a custom width. Simplify reduces paths to line segments. Round stroke adds a rounded outline. Arch, Wave and Perspective taper reshape the layer with editable cubic segments. Negative amounts reverse the bend or taper. The operations use layer-local dimensions and change every path in the layer. Preview first, especially around small holes and tight corners. Undo restores the previous geometry. The input limit is 5,000 segments.

**Studio → Image assistant** (Ctrl+Alt+I) works offline on a single raster layer with a tile bounding area up to 32 megapixels. Auto contrast uses luminance percentiles. Auto colour balance estimates limits per channel. Denoise uses neighbouring colours to preserve edges and Detail sharpening increases local contrast. These operations edit the whole layer in one undo step, regardless of a pixel selection. Duplicate the layer first to retain the original in the project. Remove border background estimates a dominant border colour and masks connected areas. Use the feather radius to soften edges or invert to isolate the background. It works best on solid backgrounds. Gradient map offers 150 three-colour recipes with an adjustable blend strength. Existing masks require confirmation before replacement. Previews are scaled. Inspect the result at full resolution before delivery.

**Studio → Brand kits** (Ctrl+Alt+B) stores named sets on this computer. Choose from 300 new six-colour palettes or 100 starter combinations of type sizes, colour and a generated symbol. The starter symbol remains available after saving a personal kit. A logo from My assets takes precedence. To customize a kit, click any of the six swatches to edit it and choose local font files, sizes and ink positions for Heading and Body. Save a logo layer under My assets to make it available in the logo menu. Save kit stores the colours and links to the local fonts and logo. Choose Use palette, Insert logo or apply a role to a selected text layer. Changing a kit does not restyle earlier artwork automatically.

**Pages** opens the thumbnail organizer. Each row identifies a tab available to the current book or standalone workspace. Tick pages, drag rows to reorder or duplicate a row for the output. Set an optional footer and a starting page number. Zero disables numbering. Publish PDF writes a multipage proof. Save book writes independent OGD snapshots in an .ogbook archive, preserving page order and footer settings. Books support up to 50 pages and 256 MiB of combined page files and archive size. File → Open editable book restores the pages as separate editable copies and selects that book’s pages by default in the organizer. Use Pages → Save book again to capture edits. Saving a book leaves individual OGD files untouched. Pages without separate project paths are marked saved. Fonts and local brand kits are not bundled. Proof footers overlay the bottom of the artwork. Leave clearance for them.

**Linked masters** — Use File → New transparent master and add a logo, rule or text. Open Pages and pick that tab under Linked master. Apply it to all pages, skip the cover or select odd or even output positions. The master fits centrally at a uniform scale above the artwork. Text tokens `{page}` and `{pages}` follow the selected output order. With footer numbering off, the first token starts at 1. The master itself is excluded. Check the composite thumbnails in Pages. Individual canvas tabs show the editable originals.

A single linked master uses a version 2 archive. A pair uses version 3. Save book commits the selected order to the tab strip and creates independent tabs for duplicates. Closing the organizer without saving leaves tabs unchanged. Ctrl+O opens projects and books. Ctrl+Alt+S opens the book organizer. Edit the master tab once and reopen Pages to refresh. Save the updated book before closing the master. Individual OGD saves and recovery checkpoints do not preserve book links. Books without a master still use version 1.

**Pages → Preflight** reviews selected artwork and linked masters in output order. Export the findings for correction. Inspect the generated footers and final PDF separately. **Review ZIP** creates a local handoff with an editable book (including hidden layers), PDF proof, preflight report and per-page feedback sheet. Only share this package with recipients who may see the source. Use Publish PDF for a proof alone.

**Pages → PDF/X-4 set** — Choose a CMYK printer profile to export a ZIP containing one numbered candidate PDF per selected page. Solid canvas-sized vector background rectangles can extend into the default 3 mm bleed. Inspect all other edges manually. The 256 MiB limit applies to the combined PDFs. See the [press review procedure](docs/press-review.md) and [offline professional study form](docs/study.html). External production approval is pending.

## Type and effects

**Text layout** is available from Create and the Text toolbar. Select a text layer, open Layout, and choose point text, a column frame, an arch or a wave. For a custom baseline, select a text layer and a single-path vector together, then open Create → Text layout. The vector stays on the page as a separate layer. Hide it if you only want the lettering. The text stores a copy of the guide. Changes to the source vector do not update it automatically.

Use Start to move lettering along a path and Bend to change the direction of an arch or wave. The dialog warns when the text exceeds the frame or path. Adjust the dimensions, offset or type size to enable Apply. Save the editable project in OGD. SVG exports curved, framed, tracked and multiline text as vector outlines. Earlier builds cannot restore the new guide data.

**Effects** adds an adjustment layer above the existing artwork. Drag the comparison slider to see the page before and after your changes. Apply commits one undo step. Cancel leaves the document unchanged. Double-click an adjustment in Layers to revise the settings. Strength controls layer opacity. Reorder the layer to change which artwork sits below it.

The editor includes brightness and contrast, exposure, hue and saturation, levels, a three-control tone curve, black and white, sepia, posterize, threshold, invert and Develop grade. Use PNG for a flattened digital image or PDF for a proof that includes adjustments. Desktop SVG exports include embedded PNG tiles and outlined text. Unsupported masks, blend modes, references, smart objects and adjustments stop export. Use PDF or PNG for those effects. Previews are scaled and may differ at full resolution.

## Studio controls

Choose a tool from the active tool button above the canvas. Its four menus include all 32 tools. The controls next to the button change with the tool. Ctrl+K also finds tools and commands by name.

- **Move (V)** — Arrange centres the selection, moves it to page edges, flips it or rotates it by a quarter turn. Repeat grid creates independent copies with a shared spacing value in pixels. The first cell is the original. The diagram shows where copies will land, including anything outside the page. Use unlocked layers without grouping or clipping. The grid limit is 200 layers including originals. Undo removes the copies together.
- **Shape (U)** — Choose a shape, set the stroke width and choose fill and stroke colours. Stars and polygons accept 3–100 points. Hold Shift for equal width and height while drawing shapes or rectangular and elliptical selections.
- **Text (T)** — Select a text layer to edit its size, tracking and leading in the toolbar. Edit text opens the wording and font dialog. Layout sets up frames and curved text.
- **Paint** — Adjust size with the bracket keys. Use the hardness and opacity controls for brushes and local retouching. The selection toolbar includes feather, expand, contract and mask commands.
- **Layers** — Filter by layer name or type, such as “text” or “vector”. Filtering preserves selected layers. Check the hidden selection count before transforming or deleting. In short windows the Photo workspace collapses Properties and History to leave more room for layers. Use Window → Panels to reopen them.
- **Colour palettes** — Open the menu beside the palette name to extract six swatches from a small rendered preview. The colours are approximate. A design with fewer than six sampled colours repeats its first colour. Right-click a swatch to edit a custom copy. Save palette as stores it locally for use in other tabs. Switch tabs to refresh the list.

## Pro workspace preview

- **Projects and pages** — Open and New create separate tabs. File → Duplicate as new page creates an independent copy. Save all writes individual OGD files. Open Pages to choose and order pages for a PDF proof or an editable book. For profiled single-page output use the PDF/X commands below.
- **Arrange artwork** — With Move active, Shift-click objects or use the Layers panel for multiple selection. Drag a corner or edge to resize and use the upper handle for rotation. Shift constrains scaling or rotation. Enter X, Y, width, height or a rotation increment in the selection toolbar. Ctrl+G groups a selection and Ctrl+Shift+G ungroups it. Grouping places the members together at the highest selected position in the stack. Ungroup before copying or deleting individual layers. F10 hides the panels and toolbars, F11 toggles full screen and Ctrl+W closes a tab.
- **Create** — Ctrl+Shift+N opens a searchable gallery. Ten formats, ten artwork styles and ten colourways produce 1,000 editable combinations. Change each text or vector layer after opening a design. Use Create for gradient fills, text columns, table lines, rosettes and a four-panel wrap guide. Wrap dimensions depend on the canvas. Fold lines are printable artwork. Verify the die, bleed, folds and tabs with the converter.
- **Codes and recognition** — Enter 12 digits to draw EAN-13 bars. The layer name includes the calculated check digit. Add human-readable text separately. QR creation uses the optional libqrencode 4 runtime. Check physical size and scan the final proof before printing. English OCR uses the local Tesseract executable and trained data. It renders the visible page and lets you correct the text before inserting a new layer. On Debian install libqrencode4, tesseract-ocr and tesseract-ocr-eng for these optional features.
- **Tools** — L selects a lasso, Shift+L selects a polygonal lasso, Q paints a selection, N draws vector pencil lines, I samples colour and G fills a connected region. Use Tools to refine a selection or convert it to a layer mask. Retouch tools operate on unlocked raster pixels. Patch samples the drag start and blends into the endpoint. Connected fill and background erase require a canvas-aligned raster. Push pixels and smudge use local samples along the stroke.
- **Interchange** — Create → Import opens a PSD or OpenRaster copy with a compatibility report when available. Check imported effects and type against the original. Ctrl+Alt+E previews the encoded PNG, JPEG or WebP and saves the same bytes. SVG export supports vector gradients. Effects, masks and complex type can differ across formats. Save an editable OGD master.

Large exports, OCR and some editing operations run on the UI thread. Test representative files before using this preview for production. The gallery contains related design variations. It does not include a stock asset service. Shared live editing, full camera RAW development, generative fill, mesh editing and production-certified print workflows remain outside this preview.

## Creative workspace

The welcome panel offers blank designs, templates, editable samples and recent projects. Clear **Show at startup** to skip it. Reopen it from Help, or press **F1** for a searchable walkthrough. **Ctrl+N** accepts pixels, millimetres or inches and shows the resulting pixel dimensions. Search the gallery for an occasion such as “birthday” to find a suitable layout.

**Export PDF for sharing** makes a single page without press marks or a printer profile. Use **Pages** for multipage proofs. Standalone tabs start with only the active page selected. Books start with their linked pages selected. Always check the page count and first page.

- **Place artwork** by dropping a PNG, JPEG, BMP or WebP on the workspace or pressing **Ctrl+Shift+I**. Support depends on installed Qt image plugins. Images up to 64 megapixels are centred and scaled to fit. The layer retains its source pixels.
- **Select and arrange** with **V**. Click visible vector, text or raster artwork to select its root layer. Alt-drag moves the current selection without changing it. In Layers, use the checkbox for visibility, F2 to rename and the arrows to reorder. The panel also lets you select groups and adjustments.
- **Set type** with **T**, then click the canvas. Double-click a text layer to edit the wording, font, size and letter spacing. Fit text reduces oversized headlines, Wrap uses a text frame and Keep size preserves deliberate cropping. Check the result visually, especially after wrapping. The preflight check uses transformed glyph outlines including curve control points, so it can warn conservatively. Proof can overlay the page edge and a 5 mm safety margin. Saved Character styles are available in the editor. Font files stay on the local system.
- **Build a palette** by choosing a built-in or saved colour set or selecting a custom colour from the top bar. A swatch sets the drawing colour. Apply to selected layer recolours text, fills or vector paths and can be undone.
- **Reuse a layer** with My assets → Save layer. Insert makes an independent copy in the current project, preserving relative placement. Assets are local, single-layer .ogd files under the application data library directory. Groups and layers linked to a clipping base are excluded.
- **Navigate** with pointer-centred wheel zoom, Ctrl+0 to fit, or a click in Navigator. Ctrl+K searches tools, starters, effects and exports. Window → Panels reopens hidden docks. Save and restore named panel layouts from Window.

## Protecting projects

Save editable projects as `.ogd`. Save and export dialogs supply missing extensions and reject conflicting ones. Use **Open → All files** for earlier extensionless projects and Save As to make a named copy. Exporting to open project paths is blocked. Closing a modified tab or quitting prompts you to save, discard or cancel. A cancelled or failed save keeps the current project open. Undo and redo belong to the current project and reset on reload. Recovered sessions prompt for a new save.

Each running desktop instance owns a separate locked recovery folder. Completed commands, undo and redo write a full project checkpoint. A minute timer retries pending changes. Recovery starts a fresh undo history and does not restore book links. Avoid running an older build alongside this one. These checkpoints are local crash recovery data. A normal close or a deliberate discard removes them. Save important changes explicitly and keep backups. Checkpoints run on the UI thread and can pause large projects.

## Printing a proof

Choose **Export PDF/X-4** or **Export PDF/X-1a** and select the CMYK printer ICC file for the intended press and paper. Ask the printer for the correct profile. Omega treats RGB samples as sRGB, converts through LittleCMS with relative colorimetric intent and black point compensation, and embeds the chosen profile. Missing or unusable profiles stop export. The generated test profile in the build tree is artificial and unsuitable for printing.

PDF/X-1a composites layers up to the last raster or other layer that requires flattening. PDF/X-4 can preserve image transparency. Masks, translucent vector paint and other effects can rasterize underlying artwork at document resolution. The current limit for this compositing pass is 100 megapixels.

The built-in check uses QPDF, Expat and LittleCMS to inspect Omega's single-page output. A successful check does **not** establish ISO PDF/X conformance. Use independent preflight and proof the page on the intended RIP before a press run. Check fonts, transparency, separations, trim, bleed and colour against the approved artwork.

The CLI exports its built-in demo with `omega-cli export pdf proof.pdf printer.icc` or `omega-cli export pdfx1a proof.pdf printer.icc`. In Python use `doc.export("pdf", "proof.pdf", "printer.icc")`. C++ accepts a third profile argument to `export_to`. C callers can use `omega_doc_export_profiled`.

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

## Repository Layout and Roadmap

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

## Building and testing

Primary runtime target is **Windows x64** (`MSVC 2022`), with cross-platform development and verification on **Ubuntu 24.04 Linux** (`GCC 13` / `Clang`) using CMake Presets, `vcpkg`, and Cargo.

Use CMake 3.25+, Ninja, a C++20 compiler and Rust with Cargo. Install Qt 6 Widgets for the desktop. The core build requires SQLite, FreeType, libpng, zlib, LittleCMS 2, QPDF and Expat. See [Linux CI](.github/workflows/ci-linux.yml) and [Windows CI](.github/workflows/ci-windows.yml) for the full dependencies. On Windows set `VCPKG_ROOT` and make the Qt installation visible to CMake.

The desktop smoke test runs offscreen when Qt Widgets is available. It exercises the workspace, save prompts, failed writes and history isolation.

**Linux (Ubuntu 24.04):**

```bash
cmake --preset linux-debug -DOMEGA_ENABLE_QT=ON
cmake --build --preset linux-debug --parallel
ctest --preset linux-debug --output-on-failure
cargo test --workspace
```

**Windows x64 (MSVC 2022):**

```powershell
cmake --preset win-msvc-x64 -DOMEGA_ENABLE_QT=ON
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
