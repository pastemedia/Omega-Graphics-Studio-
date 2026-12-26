# Omega release review

## Press evidence

Studio.ogbook has two artwork pages and one linked folio. Studio.pdf is for visual review.
The reference press candidates use Ghostscript default_cmyk.icc for engineering tests only.
For a job, request the printer's approved ICC, PDF/X variant, stock, marks, trim, bleed and
total ink limit. Export again with the approved ICC. Keep the original job unchanged.
Extract the PDF/X-4 set into a clean directory. Use QPDF 11+, Ghostscript 10+, Python 3,
Pillow and NumPy. Run from the repository root, replacing the example ink limit with the
printer's value.

    python tools/press_check.py printer.icc Page-001.pdf Page-002.pdf --bleed-mm 3 --max-ink 300 --full-bleed > report.json

Exit 1 means the automated check blocked at least one page. Omit --full-bleed for deliberate
white margins. The checker samples four lines halfway into the bleed. White artwork may
trigger a review and a nonwhite sample cannot establish correct content. Ink figures are
144 dpi Ghostscript estimates over the trim area. They can miss fine detail and depend on
RIP settings. Without --max-ink no ink threshold is enforced.

For each final file, retain the SHA-256, printer specification, approved profile digest,
independent ISO 15930-7 preflight report and tool version. Review actual dimensions, fonts,
substitutions, resolution, overprint, spot channels, trapping, transparency, trim, gutter,
separations and total ink on the production RIP. Match a physical contract proof to the
approved reference under agreed viewing conditions. Record operator, date, proof ID and
printer sign-off. Repeat after any artwork or export change. These checks cannot grant
certification to the application or approve other jobs.

## Moderated professional study

Proposed cohort of 12 working professionals, four each in design, publishing and prepress.
Use a clean project folder per session. Supply the sample book, a disposable ICC test
profile and a PDF viewer. Use the same build and record the environment. Include Windows
10 and 11, high DPI and a second monitor. Obtain consent. Keep personal details and client
files out of notes. Allow five minutes of orientation, 30 minutes for tasks and five for
debriefing. Ask the participant to think aloud. Avoid hints for the first two minutes.
Stop each attempt after five minutes. Mark a task assisted after any directional hint.

Open study.html offline. Verify actual saved files, including a three-page reopened book,
the unmarked cover and the two individually editable copies. Verify the proof and press
set agree. Mark incorrect output as failure even if the participant reported success.
Export one JSON record per participant. Report counts by role, independent completions
divided by all attempts including blocked tasks, median time per task, critical incidents
and the unweighted mean and range of readiness ratings. Preserve dissenting feedback.
A proposed 9.2 target requires mean readiness at least 9.2/10, at least 90% independent
completion, zero unresolved data loss or output errors and separate Windows and print
approval. This is a proposed internal benchmark. No participant scores are supplied.
