# Omega Graphics Studio 1.0 RC6

## Rehearse the update

1. In the gallery choose Campaign sets, then Seed Swap and Open linked set. Open a second copy of the same campaign. In Studio → Sync campaign change the first headline to Imphal Green Festival. Check that three previews resize and that the other set is absent. Uncheck one layout, apply, then undo on one tab. Open Pages from a linked tab. Check the selected layouts before saving. Reopen the book and verify links and palette.
2. Try a saved brand kit with visibly different swatches. Check swatch 1 on type, 2 and 3 on accents and 6 on paper. Review contrast, typography and local overrides before accepting. Replaced copy uses a single ink. Campaign links use a stored set identifier. A copied standalone file retains it. Keep unrelated copies closed or deselect them. Separate opened books have independent scope.
3. In Echo Field poster select Oscillators. Try a 45° twist in Path workshop. Inspect nodes, apply and undo. Open an image, choose Local clarity, compare hard edges with Show original, then try Shadow recovery. Check the result at 100% magnification. Keep the source backup enabled.
4. Rehearse installation, uninstallation and Open With on clean Windows machines, then upgrade and rollback on a disposable profile with backed-up files. Check keyboard navigation and screen readers at 100%, 125% and 150%. See installer/OFFLINE_INSTALLER.md for optional certificate-store signing.
5. For print handoff, identify the press, stock, agreed ink ceiling and printer profile. Run tools/press_check.py on individual candidates. Use --full-bleed only where the design requires continuous edge ink. Compare a contract proof with a calibrated reference under D50 lighting. Record trim, ink limits, registration, small text, gradients and script shaping. Obtain the independent PDF/X validator report and the printer's signed approval for each output hash.

## Independent field study

Use anonymous participant numbers with consent. The trials.csv plan covers 12 beginners, four fluent writers for each script and six production designers. Give participants only the task, without showing these instructions. Keep failed attempts. Record system, scale, positive seconds, result (solo, help or failed), silent_loss (yes or no) and notes. Run `python field_trials.py score trials.csv` in the field pack. The target requires all 180 observations, at least 95% solo completion and no silent loss. Inspect subgroup failures even if the total passes. Never record real client details.

The typing.tsv worksheet contains engine candidates, including generated suffix combinations. Fluent reviewers should mark accept, revise, ambiguous or unnatural, then supply context and preferred readings. Include new local names and phrases independently of these prompts. Evaluate native IME entry, F7, suggestions and exported text separately. No sample is a verified language reference. Recreate the worksheet from the repository with a C++20 compiler and Qt 6 Core.

```sh
c++ -std=c++20 -fPIC -Iapps/desktop/src tools/typing_review.cpp apps/desktop/src/typing_engine.cpp $(pkg-config --cflags --libs Qt6Core) -o typing-review
./typing-review > typing.tsv
python3 tools/field_trials.py create trials.csv
```

## Benchmark and limits

Workflow references are Canva for applying a brand across a campaign, Illustrator for editable warps, Photoshop for local tone control and InDesign for preflight. These are engineering estimates without independent participant or competitor measurements.

| Area | RC5 | RC6 | Main remaining gap |
| --- | ---: | ---: | --- |
| First use | 8.9 | 9.1 | Uncoached discovery and accessibility |
| Multilingual | 8.8 | 8.8 | Independent spelling and context review |
| Image and vector | 9.0 | 9.2 | Larger workloads and live filter stacks |
| Publishing | 8.9 | 9.0 | Press and independent PDF/X evaluation |
| Saving and recovery | 9.1 | 9.1 | Cross-tab rollback and Windows upgrades |

Equal-weight means are 8.94 and 9.04. Rounded to one decimal the estimate changes from 8.9 to 9.0. The 9.5 target remains open.
