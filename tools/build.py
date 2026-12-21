"""Build, test, deploy, and package AutoHouse mod."""
from __future__ import annotations

import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

import gen_catalog
import build_swf

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
STAGE = BUILD / "AutoHouse"
GCC = Path(r"Z:\mingw64\bin\gcc.exe")
MEWTATOR_MOD = Path(r"Z:\喵喵的结合工具\Mewtator\mods\AutoHouse")
VERSION = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
DIST_ZIP = Path(rf"Z:\喵喵的结合工具\小黑盒导入用Zip\AutoHouse_v{VERSION}.zip")


def main() -> None:
    BUILD.mkdir(parents=True, exist_ok=True)
    if not (BUILD / "exe_guard.h").exists():
        raise SystemExit("Missing build/exe_guard.h — extract guard bytes from Mewgenics.exe first.")

    gen_catalog.build()
    swf_path, append_path = build_swf.build(STAGE)

    swf_sha = hashlib.sha256(swf_path.read_bytes()).digest()
    app_sha = hashlib.sha256(append_path.read_bytes()).digest()
    (BUILD / "asset_guard.h").write_text(
        "static const unsigned char EXPECTED_SWF_SHA256[]={" + ",".join(map(str, swf_sha)) + "};\n"
        "static const unsigned char EXPECTED_APPEND_SHA256[]={" + ",".join(map(str, app_sha)) + "};\n",
        encoding="ascii",
    )

    dll_out = STAGE / "AutoHouse.dll"
    subprocess.run(
        [
            str(GCC),
            "-shared",
            "-O2",
            "-static-libgcc",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I", str(ROOT / "src"),
            "-I", str(BUILD),
            str(ROOT / "src" / "ah_native.c"),
            "-o", str(dll_out),
            "-lbcrypt",
            "-luser32",
            "-lshell32",
        ],
        check=True,
    )
    print(f"Built {dll_out} ({dll_out.stat().st_size} bytes)")

    test_exe = BUILD / "test_ah_core.exe"
    subprocess.run(
        [
            str(GCC),
            "-O2",
            "-UNDEBUG",
            "-static-libgcc",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I", str(ROOT / "src"),
            "-I", str(BUILD),
            str(ROOT / "tests" / "test_ah_core.c"),
            "-o", str(test_exe),
        ],
        check=True,
    )
    subprocess.run([str(test_exe)], check=True)

    # Copy metadata & documentation into staging folder
    for fname in ["description.json", "build-info.json", "README.md", "THIRD_PARTY_NOTICES.md"]:
        shutil.copy2(ROOT / fname, STAGE / fname)

    # Deploy to Mewtator\mods\AutoHouse (preserving user config/ if present)
    MEWTATOR_MOD.mkdir(parents=True, exist_ok=True)
    for rel in [
        "AutoHouse.dll",
        "description.json",
        "build-info.json",
        "README.md",
        "THIRD_PARTY_NOTICES.md",
        "swfs/auto_house.swf",
        "swfs/swflist.gon.append",
        "data/text/combined.csv.append",
    ]:
        dst = MEWTATOR_MOD / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(STAGE / rel, dst)
    print(f"Deployed to {MEWTATOR_MOD}")

    # Package ZIP with top-level AutoHouse/ folder
    DIST_ZIP.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(DIST_ZIP, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for file_path in sorted(STAGE.rglob("*")):
            if file_path.is_file():
                arcname = Path("AutoHouse") / file_path.relative_to(STAGE)
                zf.write(file_path, arcname.as_posix())
    with zipfile.ZipFile(DIST_ZIP, "r") as zf:
        bad = zf.testzip()
        if bad is not None:
            raise SystemExit(f"Corrupt zip entry: {bad}")
    print(f"Packaged {DIST_ZIP} ({DIST_ZIP.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
