# SPDX-License-Identifier: GPL-3.0-or-later
"""Engineering checks for individual Omega PDF/X-4 candidates. No ISO certification."""
import argparse
import hashlib
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image


def run(*cmd):
    return subprocess.run(cmd, capture_output=True, check=True, timeout=120).stdout


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def inspect(path, args, report):
    pdf = str(path.resolve())
    report["sha256"] = digest(path.read_bytes())
    run("qpdf", "--check", pdf)
    data = json.loads(run("qpdf", "--json", pdf))
    objects = data["qpdf"][1]

    def value(ref):
        return objects["obj:" + ref]["value"]

    trailer = objects["trailer"]["value"]
    require(not data["encrypt"]["encrypted"], "Encrypted PDF")
    require(len(data["pages"]) == 1, "Expected a single page")
    require(value(trailer["/Info"]).get("/GTS_PDFXVersion") == "u:PDF/X-4", "Wrong PDF/X declaration")
    intents = value(trailer["/Root"])["/OutputIntents"]
    require(len(intents) == 1, "Expected one output intent")
    intent = value(intents[0])
    require(intent["/S"] == "/GTS_PDFX", "Wrong output intent subtype")
    ref = intent["/DestOutputProfile"]
    require(objects["obj:" + ref]["stream"]["dict"]["/N"] == 4, "Expected 4-channel profile")
    icc = run("qpdf", "--show-object=" + ref.split()[0], "--filtered-stream-data", pdf)
    require(icc[16:20] == b"CMYK" and icc[36:40] == b"acsp" and digest(icc) == args.profile_hash,
            "Embedded CMYK profile differs from supplied ICC")
    page = value(data["pages"][0]["object"])
    media, bleed, trim = [np.array(page[k], dtype=float) for k in ("/MediaBox", "/BleedBox", "/TrimBox")]
    sign = np.array([1, 1, -1, -1])
    require(np.all((bleed-media)*sign >= 0) and np.all(trim[2:] > trim[:2]), "Invalid page boxes")
    margins = (trim-bleed)*sign*25.4/72
    report["bleed_mm_LBRT"] = margins.round(3).tolist()
    report["trim_mm"] = ((trim[2:]-trim[:2])*25.4/72).round(3).tolist()
    require(np.all(margins >= args.bleed_mm-.01), "Insufficient bleed geometry")
    with tempfile.TemporaryDirectory() as temp:
        target = str(Path(temp)/"separations.tif")
        run(shutil.which("gs") or "gswin64c", "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-dPDFSTOPONERROR",
            "-dAutoRotatePages=/None", "-sDEVICE=tiff32nc", "-r144", "-o", target, pdf)
        with Image.open(target) as image:
            require(image.mode == "CMYK", "Unexpected raster color mode")
            ink = np.asarray(image).sum(axis=2, dtype=np.uint16)
    def pixels(box):
        return np.rint((box-media[[0,1,0,1]])*2).astype(int)
    left, bottom, right, top = pixels(trim)
    ink = ink[::-1]
    area = ink[bottom:top, left:right]
    require(area.size and area.max() > 0, "Blank trim area")
    peak = float(area.max())*100/255
    report["sampled_peak_trim_ink_percent"] = round(peak, 2)
    if args.max_ink is not None:
        require(peak <= args.max_ink, "Sampled total ink exceeds specified limit")
    x, y, r, t = pixels((bleed+trim)/2)
    edges = [ink[bottom:top, x], ink[y, left:right], ink[bottom:top, r], ink[t, left:right]]
    report["uninked_mid_bleed_percent_LBRT"] = [round(float(np.mean(edge == 0))*100, 2) for edge in edges]
    if args.full_bleed:
        require(all(np.all(edge > 0) for edge in edges), "Uninked bleed samples require visual review")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", type=Path)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--bleed-mm", type=float, default=3)
    parser.add_argument("--max-ink", type=float)
    parser.add_argument("--full-bleed", action="store_true")
    args = parser.parse_args()
    if not 0 < args.bleed_mm <= 100 or (args.max_ink is not None and not 0 < args.max_ink <= 400):
        parser.error("Check the requested bleed or ink limit")
    args.profile_hash = digest(args.profile.read_bytes())
    reports = []
    for path in args.files:
        result = {"file": path.name}
        reports.append(result)
        try:
            inspect(path, args, result)
            result["status"] = "technical checks passed"
        except (ValueError, KeyError, IndexError, TypeError, OSError, subprocess.SubprocessError) as exc:
            result.update(status="blocked", reason=str(exc))
    print(json.dumps(dict(profile_sha256=args.profile_hash, minimum_bleed_mm=args.bleed_mm,
                          full_bleed_check=args.full_bleed, sampled_at_dpi=144, max_ink_percent=args.max_ink,
                          external_certification="Pending independent PDF/X and printer review", files=reports), indent=2))
    return int(any("reason" in result for result in reports))


if __name__ == "__main__":
    raise SystemExit(main())
