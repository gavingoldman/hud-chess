#!/usr/bin/env python3
"""Build and run the HUD Chess native tests, then render screen previews.

Needs a native C compiler (gcc or clang). On Windows the easiest route is
WSL (Ubuntu): `sudo apt install build-essential python3-pil`, then run this
script from the GlassSDK folder inside WSL. Studio is not needed.

    python3 tests/chess/run_tests.py            (from GlassSDK/)
    python3 tests/chess/run_tests.py --deep     (adds slower perft depths)
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
SDK = HERE.parents[1]


def compiler() -> str | None:
    for name in (os.environ.get("CC"), "cc", "gcc", "clang"):
        if name and shutil.which(name):
            return name
    return None


def build(cc: str, source: pathlib.Path, output: pathlib.Path, sanitize: bool) -> None:
    flags = ["-std=c11", "-g", "-O1" if sanitize else "-O2",
             "-Wall", "-Wextra", "-Werror", "-I", str(SDK / "include")]
    if sanitize and os.name != "nt":
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    subprocess.run([cc, *flags, str(source), "-o", str(output)], check=True)


def main() -> int:
    cc = compiler()
    if cc is None:
        print("No C compiler found. Install gcc or clang (on Windows: use WSL).")
        return 2
    deep = "--deep" in sys.argv
    previews = HERE / "previews"
    previews.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        exe = ".exe" if os.name == "nt" else ""
        rules = pathlib.Path(folder) / f"chess_rules{exe}"
        sim = pathlib.Path(folder) / f"sim_host{exe}"
        build(cc, HERE / "test_chess_rules.c", rules, sanitize=not deep)
        subprocess.run([str(rules)] + (["--deep"] if deep else []), check=True)
        build(cc, HERE / "sim_host.c", sim, sanitize=True)
        subprocess.run([str(sim), str(previews)], check=True)
    try:
        import PIL  # noqa: F401
    except ImportError:
        print("Pillow not installed: skipping PNG previews (pip install pillow).")
        return 0
    scenes = sorted(str(p) for p in previews.glob("*.json"))
    subprocess.run([sys.executable, str(HERE / "render_scene.py"), *scenes], check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
