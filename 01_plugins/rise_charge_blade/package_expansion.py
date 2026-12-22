"""Pack only the expansion assets from an isolated, playtested ARC-Trimmed stage."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from package_v015 import ROOT, OUT, PLUGIN, PRIVATE, WEAPON

VERSION = "1.6.20"
NAME = f"Rise-Style-Charge-Blade_v{VERSION}-Recomp-ARC-Trimmed.zip"
LANGUAGES = ("chS", "chT", "eng", "fre", "ger", "ita", "spa")
BANKS = ("attached_phial_audio", "audio", "contact_audio", "expansion_audio", "field_audio", "ground_audio",
         "guard_audio", "line", "phial_audio", "recorded_audio", "scroll_audio", "wire")


def pack(run):
    run = run.resolve(strict=True)
    if run.parent != ROOT / "02_build/latest/runs" or not (run / ".mhgu-task").is_file():
        raise ValueError("Use a marked work.ps1 run")
    stage = run / "ship"
    expected = {PLUGIN, WEAPON, PRIVATE / "rise_shared_wire.arc",
                Path("romfs/nativeNX/arc/player/quest/w14.arc"),
                Path("romfs/nativeNX/arc/shell/pl/w14.arc")}
    expected.update(PRIVATE / f"rise_cb_{bank}.arc" for bank in BANKS)
    expected.update(Path(f"romfs/nativeNX/{lang}/arc/village/common_{lang}.arc") for lang in LANGUAGES)
    for rel in expected:
        src = stage / rel
        if src.resolve(strict=True) != src or not src.is_file() or not src.stat().st_size:
            raise ValueError(f"Invalid staging input {src}")
    nro = (stage / PLUGIN).read_bytes()
    if f"equipment style ready / {VERSION} expansion".encode("ascii") not in nro or any(
            marker in nro for marker in (b"cbclock", b"pose join slot=", b"Expansion hit MOT", b"lens view %x")):
        raise ValueError(f"Build v{VERSION} with expansion mounts and without diagnostics")
    notes = Path(__file__).with_name("动作扩展说明.txt").read_text(encoding="utf-8")
    if notes.count(f"v{VERSION}-Recomp") != 2:
        raise ValueError("Update both language headings to match the build")
    dest = OUT / NAME
    with ZipFile(dest, "x", ZIP_DEFLATED, compresslevel=8) as z:
        z.writestr("说明.txt", notes.replace("\n", "\r\n").encode("utf-8-sig"))
        for rel in sorted(expected):
            z.write(stage / rel, rel.as_posix())
    print(dest, dest.stat().st_size, "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="work.ps1 run containing ship/romfs")
    pack(parser.parse_args().run)
