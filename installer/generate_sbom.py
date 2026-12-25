#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate a CycloneDX 1.5 JSON SBOM for Omega Graphics Studio using only stdlib."""

from __future__ import annotations

import argparse
import datetime
import hashlib
import json
import pathlib
import sys
import uuid


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_cargo_crates(cargo_path: pathlib.Path) -> list[str]:
    crates: list[str] = []
    if not cargo_path.exists():
        return crates
    text = cargo_path.read_text(encoding="utf-8")
    in_members = False
    for line in text.splitlines():
        s = line.strip()
        if s.startswith("members") and "[" in s:
            in_members = True
            inner = s.split("[", 1)[1].split("]", 1)[0]
            for part in inner.split(","):
                cleaned = part.strip().strip('"').strip("'")
                if cleaned:
                    crates.append(cleaned)
            if "]" in s:
                in_members = False
        elif in_members:
            if "]" in s:
                in_members = False
                s = s.split("]", 1)[0]
            cleaned = s.strip(",").strip().strip('"').strip("'")
            if cleaned:
                crates.append(cleaned)
    return crates


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate CycloneDX 1.5 SBOM JSON")
    parser.add_argument("--root", default=".", help="Repository root path")
    parser.add_argument("--output", required=True, help="Output JSON file path")
    args = parser.parse_args()

    root = pathlib.Path(args.root).resolve()
    vcpkg_path = root / "vcpkg.json"
    cargo_path = root / "Cargo.toml"
    license_path = root / "LICENSE"
    notice_path = root / "NOTICE.md"

    vcpkg = json.loads(vcpkg_path.read_text(encoding="utf-8"))
    deps = list(vcpkg.get("dependencies", []))
    for feat_cfg in vcpkg.get("features", {}).values():
        deps.extend(feat_cfg.get("dependencies", []))

    components = []
    for dep in sorted(set(deps)):
        name = dep if isinstance(dep, str) else dep.get("name", "")
        if not name:
            continue
        if "ghostscript" in name.lower():
            print("ERROR: Ghostscript (AGPL-3.0-or-later) must not be bundled!", file=sys.stderr)
            return 1
        components.append(
            {
                "type": "library",
                "name": name,
                "purl": f"pkg:vcpkg/{name}",
                "scope": "required" if dep in vcpkg.get("dependencies", []) else "optional",
            }
        )

    for crate in parse_cargo_crates(cargo_path):
        components.append(
            {
                "type": "library",
                "name": crate,
                "purl": f"pkg:cargo/{pathlib.PurePosixPath(crate).name}",
                "licenses": [{"license": {"id": "GPL-3.0-or-later"}}],
            }
        )

    properties = [
        {"name": "omega:offline_installer", "value": "true"},
        {"name": "omega:agpl_ghostscript_bundled", "value": "false"},
    ]
    if license_path.exists():
        properties.append({"name": "omega:license_sha256", "value": sha256_file(license_path)})
    if notice_path.exists():
        properties.append({"name": "omega:notice_sha256", "value": sha256_file(notice_path)})

    sbom = {
        "bomFormat": "CycloneDX",
        "specVersion": "1.5",
        "serialNumber": f"urn:uuid:{uuid.uuid4()}",
        "version": 1,
        "metadata": {
            "timestamp": datetime.datetime.now(datetime.timezone.utc).isoformat(),
            "component": {
                "type": "application",
                "name": vcpkg.get("name", "omega-graphics-studio"),
                "version": vcpkg.get("version", "0.1.0"),
                "licenses": [{"license": {"id": vcpkg.get("license", "GPL-3.0-or-later")}}],
            },
            "properties": properties,
        },
        "components": components,
    }

    out_path = pathlib.Path(args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(sbom, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote CycloneDX 1.5 SBOM ({len(components)} components) -> {out_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
