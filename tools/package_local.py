"""Package the generated RomFS files for local installation."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("romfs", type=Path)
    parser.add_argument("instructions", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--shared-r", action="store_true")
    args = parser.parse_args()
    members = sorted(path for path in args.romfs.rglob("*") if path.is_file())
    expected = {
        "nativeNX/plugins/rise_charge_blade.nro",
        "nativeNX/arc/forge/rise_cb_audio.arc",
        "nativeNX/arc/forge/rise_cb_line.arc",
        "nativeNX/arc/forge/rise_cb_wire.arc",
        "nativeNX/arc/player/quest/w14.arc",
        "nativeNX/arc/shell/pl/w14.arc",
        "nativeNX/arc/weapon/w14/g00.arc",
        "nativeNX/GUI/99_texture/RiseChargeBlade.tex",
    }
    if args.shared_r:
        expected.add("nativeNX/plugins/rise_charge_blade_shared_r.flag")
    for lang in ("chS", "chT", "eng", "fre", "ger", "ita", "spa"):
        expected.add(f"nativeNX/{lang}/arc/quest_{lang}.arc")
        expected.add(f"nativeNX/{lang}/arc/village/common_{lang}.arc")
    if {path.relative_to(args.romfs).as_posix() for path in members} != expected:
        raise ValueError("Unexpected set of generated files")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(args.output, "x", ZIP_DEFLATED, compresslevel=7) as bundle:
        for path in members:
            bundle.write(path, "romfs/" + path.relative_to(args.romfs).as_posix())
        bundle.write(args.instructions, "说明.txt")


if __name__ == "__main__":
    main()
