"""Exercise real Mode X VRAM and both sound paths in headless DOSBox-X."""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

build = pathlib.Path(sys.argv[1]) / "games" / "slime"
for audio in (False, True):
    with tempfile.TemporaryDirectory(prefix="slimedos-") as root:
        root = pathlib.Path(root)
        for source, name in ((build / "slmdost.exe", "TEST.EXE"),
                             (build / "art" / "SLIME.DAT", "SLIME.DAT"),
                             (pathlib.Path("bin/cwsdpmi.exe"), "CWSDPMI.EXE")):
            shutil.copy(source, root / name)
        config = root / "test.conf"
        config.write_text("[dosbox]\nmemsize=8\nmachine=svga_s3\n"
                          "[cpu]\ncore=normal\ncputype=486\ncycles=fixed 35000\n"
                          "[sblaster]\nsbtype=" + ("sb2" if audio else "none") +
                          "\nirq=5\ndma=1\n[midi]\nmididevice=none\n")
        result = subprocess.run(
            [sys.argv[2], "-conf", str(config), "-fastlaunch", "-nomenu",
             "-c", f"mount c {root}", "-c", "c:",
             "-c", "test audio > result.txt" if audio else "test > result.txt",
             "-c", "exit"],
            env={**os.environ, "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy"},
            capture_output=True, timeout=25,
        )
        if result.returncode or not (root / "PASSED.TXT").exists():
            output = (root / "RESULT.TXT")
            if output.exists():
                print(output.read_text(errors="replace"))
            print(result.stderr.decode(errors="replace"))
            sys.exit(f"DOS verification failed (Sound Blaster={audio})")
        print((root / "PASSED.TXT").read_text().strip())
        print((root / "VERIFY.LOG").read_text().strip())
