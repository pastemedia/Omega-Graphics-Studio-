# RC5 validation and field trials

This is a local Linux development build. Test disposable copies before using client artwork.

## Acceptance exercises

1. In the template gallery filter Campaign sets. Search Seed Swap, Moonrise and Echo Field. Each should show a poster (1080 × 1620), square (1080 × 1080) and story (1080 × 1920). Choose Open set. Confirm independent text edits and save all three. Try the square and vertical filters, then clear search.
2. In the canvas text tool type bangla and press Tab in Bengali, then try mayek in Meitei Mayek and hindi in Hindi. Verify that completed dictionary words stay in place. Alt+1 selects the first offered variant. Ctrl+E changes Tab behaviour. Try mei and Tab to confirm completion of a partial word. Enter paste.media.in, SKU-123 and a full email. Test editing within the contact field with F7 and an OS keyboard.
3. Open Loktak Curve.ogd. Export PDF for sharing. Check four searchable text layers with both Poppler and MuPDF. Check the curved title at high zoom and compare spacing and colour against an outlined proof. Change text opacity below 100% under the curve and check that the warning identifies affected layers. Cancel and confirm the destination is unchanged. Check PDF/X separately.
4. In Pages export a Review ZIP. Inspect PDF search coverage by page in Preflight.txt. Review order, missing or obscured text and the output in the recipient's viewer. A layer with a Unicode mapping can still extract incorrectly. Remove sensitive material from editable sources before sharing.
5. Follow the RC4 recovery, install, user-trial and print protocols. RC5 still requires independent accessibility, Windows, native speaker and physical press evaluation.

## Engineering assessment

The workflow benchmarks are Canva for campaign setup, InDesign for publication preflight and Illustrator for text on a path. These are reference workflows. The estimates below are not scores from independent users.

| Area | RC4 | RC5 estimate | Remaining limitation |
| --- | ---: | ---: | --- |
| First use | 8.7 | 8.9 | Campaign edits are independent after creation |
| Multilingual | 8.6 | 8.8 | Unknown words, mixed contacts and local names require review |
| Image and vector | 9.0 | 9.0 | Larger jobs and round trips need profiling |
| Publishing | 8.6 | 8.9 | Reading order, complex effects and press conformance |
| Saving and recovery | 9.1 | 9.1 | Windows fault testing remains outstanding |

The equal-weight mean changes from 8.8 to 8.94, reported as 8.9. The evidence supports a pilot, with the 9.5 goal pending independent trials.

## PDF evidence

The same 44 OGD files produced 157/161 whitespace-normalized source-string matches with the previous writer and 161/161 with RC5 in each reader. Ten more gallery documents brought the RC5 set to 192/192 matches in 54 files. The check searches for each string anywhere on its page. It cannot prove reading order, exact spaces, accessibility or visual fidelity. The sample contains three documents without text.

The Loktak Curve comparison used MuPDF renders at 1440 × 1080. About 0.39% of pixels changed by more than ten levels in at least one RGB channel. Small differences at letter edges are expected when rendering live type over a raster background. Press output and explicit outline mode retain their existing compositing path.
