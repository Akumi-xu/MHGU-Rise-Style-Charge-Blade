"""Build the standalone Full edition using the matching local game's stock ARC data."""
from pathlib import Path
import subprocess
import sys
from zipfile import ZipFile, ZIP_DEFLATED
from package_v015 import NAME, OUT, ROOT, PLUGIN


def full_notes(notes):
    notes = notes.replace("使用 MHGU 1.4.0 和支持 ARC 差分合并的 Recomp，已在 Windows Recomp 0.22.2 和 Forge 2.0.0 上试玩。",
                          "完整版已还原原版 ARC，无需运行时差分合并。与裁剪版二选一。使用 MHGU 1.4.0 和支持 Forge 的 Recomp。")
    notes = notes.replace("Use MHGU 1.4.0 with a Recomp build that merges partial ARC files. Tested on Windows Recomp 0.22.2 and Forge 2.0.0.",
                          "Full edition. No runtime ARC merging required. Install only one edition. Use MHGU 1.4.0 and Forge-enabled Recomp.")
    version = Path(NAME).stem.rsplit("_", 1)[-1]
    return notes.replace(version, version + "-Full")


def full(run, expansion=False):
    stock = ROOT / "04_assets/MHGU_romfs/romfs"
    delta, merged = run / "delta", run / "merged"
    source = NAME
    if expansion:
        from package_expansion import NAME as source
    dest = OUT / (Path(source).stem.removesuffix("-ARC-Trimmed") + "-Full.zip")
    if dest.exists() or not (run / ".mhgu-task").is_file():
        raise ValueError("Use a fresh task and a new output name")
    delta.mkdir()
    assets = {}
    with ZipFile(OUT / source) as src:
        for entry in src.infolist():
            if entry.is_dir():
                continue
            name = entry.filename
            if name == "说明.txt":
                notes = src.read(entry).decode("utf-8-sig")
                continue
            if not name.startswith("romfs/nativeNX/") or not (delta / name).resolve().is_relative_to(delta):
                raise ValueError(name)
            if name.lower().endswith(".arc") and not name.startswith("romfs/nativeNX/arc/forge/"):
                target = delta / name
                target.parent.mkdir(parents=True, exist_ok=True)
                with target.open("xb") as f:
                    f.write(src.read(entry))
                assets[name] = None
            else:
                assets[name] = src.read(entry)
    if not assets.get(PLUGIN.as_posix()) or None not in assets.values():
        raise ValueError("Missing plugin or stock deltas")
    subprocess.run([sys.executable, "-B", ROOT / ".tools/arcBarber-1.3/arctool.py",
                    "merge", stock, delta, "--out", merged, "--jobs", "4"], check=True)
    if expansion:
        notes = notes.replace("支持 ARC 差分合并的 Recomp。", "支持 Forge 的 Recomp。完整版无需合并 ARC，和裁剪版二选一。")
        notes = notes.replace("Recomp build with partial ARC merging.", "Forge-enabled Recomp build. Full needs no ARC merging. Install only one edition.")
        notes = notes.replace("-Recomp ·", "-Recomp-Full ·")
    else:
        notes = full_notes(notes)
    with ZipFile(run / dest.name, "x", ZIP_DEFLATED, compresslevel=8) as z:
        z.writestr("说明.txt", notes.encode("utf-8-sig"))
        for name, data in assets.items():
            if data is None:
                z.write(merged / name, name)
            else:
                if expansion:
                    target = merged / name
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with target.open("xb") as f:
                        f.write(data)
                z.writestr(name, data)
    (run / dest.name).rename(dest)
    print(dest, dest.stat().st_size, "bytes")


if __name__ == "__main__":
    full(Path(sys.argv[1]).resolve(), "--expansion" in sys.argv[2:])
