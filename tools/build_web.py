#!/usr/bin/env python3
"""Package a staged DOS build and its browser page."""

import argparse
from hashlib import sha256
from pathlib import Path
import shutil
import zipfile

ROOT = Path(__file__).resolve().parent.parent
GAME_FILES = ("SLIME.EXE", "SLIME.DAT")
DOSBOX_CONFIG = """[dosbox]
memsize=8
machine=svga_s3

[cpu]
core=normal
cputype=486
cycles=fixed 30000

[autoexec]
@echo off
mount c .
c:
SLIME.EXE
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path, help="DOS package directory from make package")
    parser.add_argument("output", type=Path, help="directory to serve over HTTP")
    args = parser.parse_args()

    files = [(args.bin / name, name) for name in GAME_FILES]
    files.append((ROOT / "bin/cwsdpmi.exe", "CWSDPMI.EXE"))
    missing = [str(path) for path, _ in files if not path.is_file()]
    if missing:
        parser.error("missing DOS files: " + ", ".join(missing))

    args.output.mkdir(parents=True, exist_ok=True)
    for filename in ("style.css", "play.js"):
        shutil.copyfile(ROOT / "web" / filename, args.output / filename)

    bundle_path = args.output / "slime.jsdos"
    with zipfile.ZipFile(bundle_path, "w",
                         compression=zipfile.ZIP_DEFLATED) as bundle:
        bundle.writestr(".jsdos/dosbox.conf", DOSBOX_CONFIG)
        for path, name in files:
            bundle.write(path, name)

    # The emulator caches bundles by URL. Point each rebuilt page at the
    # exact bundle it was packaged with.
    version = sha256(bundle_path.read_bytes()).hexdigest()[:16]
    template = (ROOT / "web/index.html").read_text(encoding="utf-8")
    html = template.replace("slime.jsdos", f"slime.jsdos?v={version}")
    (args.output / "index.html").write_text(html, encoding="utf-8")


if __name__ == "__main__":
    main()
