# Offline Windows x64 Installer & Compliance Bundle

**Status:** Phase 5 Spec · **Script:** [omega_graphics_studio.iss](omega_graphics_studio.iss) · **SBOM Tool:** [generate_sbom.py](generate_sbom.py)

## Bundle Layout

The Inno Setup 6 installer packages a completely self-contained offline Windows x64 installation (zero runtime downloads, no Ghostscript/AGPL bundling per [ADR-001](../docs/adr/ADR-001-licensing-gplv3.md)):

- `omega-desktop.exe` — Qt 6 desktop shell
- `omega-cli.exe` — headless CLI (`export`, `preflight`, `render-demo`, `--self-test`)
- `omega-vtracer-worker.exe` — isolated Rust tracing worker
- Qt 6 runtime DLLs & `platforms/` / `styles/` / `imageformats/` plugins
- `licenses/LICENSE` — verbatim GPL-3.0 license
- `licenses/NOTICE.md` — third-party notices & attribution
- `licenses/sbom.cdx.json` — CycloneDX 1.5 Software Bill of Materials

## Generating the SBOM & Building the Installer

```powershell
python installer\generate_sbom.py --output build\sbom.cdx.json
iscc /DDistDir=build\win-msvc-x64\Release installer\omega_graphics_studio.iss
```

To enable Authenticode signing in release CI:

```powershell
iscc /DSignToolCmd="/fd SHA256 /tr http://timestamp.digicert.com /td SHA256 /f cert.pfx $f" installer\omega_graphics_studio.iss
```

## Offline VM Acceptance Checklist

1. Disconnect network adapter in a clean Windows 10/11 x64 VM.
2. Run `OmegaGraphicsStudio-0.1.0-win-x64-offline.exe`.
3. Launch from Start Menu, create a document from a print preset (e.g., `Offset A4 Flyer`), run **Preflight**, and export `.ogd`, `.png`, `.ora`, and PDF/X-4.
4. Verify `.ogd` file association opens documents by double-click.
5. Uninstall via Windows Settings and confirm registry entries and application binaries are cleanly removed.
