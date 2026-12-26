# Omega Graphics Studio 1.0 RC10

## Inspect a mask

Open the Linux example examples/07-Brush-regions.ogd. Select the photo, press Ctrl+Alt+P and open Mask. The filter desaturates the area outside an inverted ellipse. Three strokes subtract from that area. Expect a green central sphere, one orange stripe and two blue stripes. Show mask displays the combined spatial coverage in cyan before strength, tonal range and layer masking.

- Start with + Shape or + Brush. The first region is the base. For a brush, drag across the preview. A click makes a single dab. Brush % is radius relative to the shorter image side. Feather controls the soft edge. Each subsequent drag creates another editable region with the current brush settings. The new region defaults to Add when following the base.
- Choose a region by number. Add keeps the larger of two local coverages. Subtract multiplies existing coverage by one minus the new value. Intersect multiplies the two coverages. Invert applies to one region. Delete removes the selected region. Deleting the base promotes the next region. Move up and Move down reorder the remaining regions.
- Try subtracting a stripe across a rectangle, then adding an overlapping ellipse. Swap the last two regions to compare the overlap. Apply and undo once. Save as OGD, reopen and export a PNG. To share with earlier versions, use rendered output. RC9 sees only the first region and cannot interpret a brush. Earlier releases can apply a local adjustment over the entire layer.
- Each filter supports 32 regions. Each brush stores up to 512 points and thins the sampled path when full. This can soften tight turns. Paint on the reduced preview and inspect the result at final resolution. There is no pressure-sensitive or direct full-canvas filter brush. Large stacks can take longer to redraw. Source raster tiles are retained.

## Inspect a vector edit

Press A, select anchors on one contour, then use Path → Transform selected anchors. Change rotation or scale. The thumbnail renders a fitted view of the proposed document through the compositor. Compare outlines adds a dashed original and a solid proposal. Show on canvas lets you switch the canvas between original and proposal. Dragging an anchor directly also renders the changed contour. Cancel discards a numeric preview. OK commits a changed selection once.

The dialog preview uses a white background and a 314 × 158 image. Use the main canvas for display colour simulation and checking the page edge. The modal preview uses a document snapshot. Refresh requests are coalesced over 25 ms, which does not guarantee a frame rate. Whole-object and multi-layer transformation controls are outside this node workflow.

## Verification

The desktop regression checks rendered colour inside and outside the rotated shape before accepting. It checks that the original geometry and history remain unchanged on cancellation, and that the accepted edit commits once. The filter test exercises two brush regions, reordering, deletion, preset recall and undo. Compositor tests cover an isolated dab, repeated points, continuous lines, all three combination modes, transformed feathering, storage limits and OGD-to-PNG output.

The deterministic three-zone benchmark from RC7, without spatial masks, still yields SHA-256 `b510f850ece46bccd9a5be9b11098c3365b71240b39e4515ceb5d461431fe1bf`. This is a compatibility check. No new speed claim is based on that fixture.

## Self-review

Photoshop Smart Filter masks and Affinity Photo masking informed the local editing criteria. Illustrator and Inkscape informed the node feedback criteria. The first build showed inactive shape fields in brush mode and used more vertical space than RC9. After review, brush mode exposes radius and feather, the region editor shares space with the histogram and additional regions can be reordered. The tested Linux dialog returned from 812 × 694 to 812 × 652.

| Area | RC9 | RC10 | Remaining evidence or capability |
| --- | ---: | ---: | --- |
| UI and first use | 9.2 | 9.3 | Accessibility and independent discovery trials |
| Multilingual | 9.0 | 9.0 | Fluent reviews and real platform IMEs |
| Image and vector | 9.5 | 9.6 | Full-size brush, pressure and large-document profiling |
| Publishing | 9.2 | 9.2 | Physical proofs and independent PDF/X validation |
| Saving and recovery | 9.1 | 9.1 | Signed Windows upgrades and rollback |

Equal-weight engineering estimates move from 9.20 to 9.24 out of 10. There is no independent 9.5 rating. Use the [RC8 field protocol](RC8-acceptance.md) and [RC9 language review](RC9-acceptance.md). Ask production designers to reproduce the overlap and cancellation checks above without coaching, then record help required, elapsed time and any silent loss separately. No external sessions were recorded.
