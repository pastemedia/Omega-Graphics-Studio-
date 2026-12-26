# Offline Windows x64 Installer & Compliance Bundle

**Status:** Validation candidate · **Script:** [omega_graphics_studio.iss](omega_graphics_studio.iss) · **SBOM Tool:** [generate_sbom.py](generate_sbom.py)

## Bundle Layout

The Inno Setup 6 installer packages an offline Windows x64 installation with app-local Visual C++ runtime DLLs (zero runtime downloads, no Ghostscript/AGPL bundling per [ADR-001](../docs/adr/ADR-001-licensing-gplv3.md)):

- `omega-desktop.exe` — Qt 6 desktop shell
- `omega-cli.exe` — headless CLI (`export`, `preflight`, `render-demo`, `--self-test`)
- `omega-vtracer-worker.exe` — optional isolated Rust tracing worker
- Qt 6 runtime DLLs & `platforms/` / `styles/` / `imageformats/` plugins
- `licenses/LICENSE` — verbatim GPL-3.0 license
- `licenses/NOTICE.md` — third-party notices & attribution
- `licenses/sbom.cdx.json` — CycloneDX 1.5 Software Bill of Materials

## Generating the SBOM & Building the Installer

```powershell
python installer\generate_sbom.py --output build\win-msvc-x64\sbom.cdx.json
pwsh -File installer\stage-windows.ps1
iscc installer\omega_graphics_studio.iss
```

## Signed build and scaling rehearsal

After staging, use a dedicated trusted Windows build agent and a fresh user profile with an authorised code-signing certificate in CurrentUser/My. Keep SignTool from the Windows SDK on PATH. The following invocation signs the staged CLI and editor, compiles and verifies the installer and uninstaller, and exercises the installed application at three Qt scale factors. Timestamping needs network access during signing. Do not expose signing keys to untrusted pull requests.

```powershell
pwsh -File installer\test-install.ps1 -SigningThumbprint $env:OMEGA_SIGNING_THUMBPRINT -TestDisplayScales
```

Omit the thumbprint option for unsigned QA. An offscreen scale test cannot verify monitor switching, screen readers, keyboard navigation or the physical size of controls. Test those on Windows separately.

## Offline VM Acceptance Checklist

1. Disconnect network adapter in a clean Windows 10/11 x64 VM.
2. Run `OmegaGraphicsStudio-1.0.0-rc.10-win-x64-offline.exe`.
3. Launch from Start Menu, create a document from a print preset (e.g., `Offset A4 Flyer`), run **Preflight**, and export `.ogd`, `.png`, `.ora`, and PDF/X-4.
4. Verify Open With opens .ogd and .ogbook files and preserves existing defaults.
5. Uninstall via Windows Settings and confirm registry entries and application binaries are cleanly removed.

Run the staging script from a fresh Release build with windeployqt on PATH.
It creates a new portable directory, checks native and offscreen Qt plugins
and runs the packaged CLI and editor with a restricted PATH and Unicode TEMP.
Use a fresh staging directory for each build. The unsigned test artifact is for QA.
Before distribution, verify third-party notices, corresponding source, runtime,
SBOM and signatures. Test on clean Windows 10 and 11 x64 installations at 100%,
150% and 200% scaling, including a standard user, accented project folders,
saving over an existing book, shutdown recovery and uninstall.

### Installer verification

Use a disposable MSVC x64 runner with Inno Setup 6. After staging, run
`pwsh -File installer/test-install.ps1`. It installs into a unique folder,
checks registration and license files, runs both installed binaries with the
development PATH removed, uninstalls and creates SHA256SUMS.txt. The installer
is per-user. The optional Open With entries preserve existing defaults.
