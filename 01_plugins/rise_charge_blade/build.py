"""Build the isolated Charge Blade style adapter for Recomp."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

PROJECT = Path(__file__).resolve().parent
ROOT = PROJECT.parents[1]
NRO_SUPPORT = ROOT / "01_plugins/native_mod_menu"
sys.path.insert(0, str(NRO_SUPPORT))
from nro import convert
from build_charge_hud import build as build_charge_hud
from build_book_menu import build as build_book_menu
from build_draw_mounts import write_draw_mounts
from build_motions import GU_ROMFS, main as build_motions
from build_motions import write_field_slope_data, write_root_turns, write_wall_run_data
from build_rumble import write_rumble_data
from build_scroll_hud import write_scroll_hud
from build_weapon_audio import build_weapon_audio
from build_wire_fx import build_wire_fx
from build_wire_line import build_wire_line
from build_phials import build as build_phials


def main(output, full=False):
    cc = os.environ.get("ARM_CC") or shutil.which("arm-none-eabi-gcc")
    if not cc:
        cc = next((ROOT / ".cache/arm-embedded-gcc").glob("*/bin/arm-none-eabi-gcc.exe"), None)
    if not cc:
        raise FileNotFoundError("Set ARM_CC or load the MHGU development environment")

    output.mkdir(parents=True, exist_ok=True)
    romfs = output / "romfs"
    if full:
        build_motions(romfs)
        build_phials(GU_ROMFS, romfs)
    write_draw_mounts(output / "draw_mount_data.h")
    write_root_turns(output / "root_turn_data.h")
    write_field_slope_data(output / "field_slope_data.h")
    write_wall_run_data(output / "wall_run_data.h")
    write_scroll_hud(output / "scroll_hud_data.h", guide_back=True)
    write_rumble_data(output / "rumble_data.h")
    build_weapon_audio(output)
    build_wire_fx(output)
    build_wire_line(output)
    build_charge_hud(romfs / "nativeNX")
    build_book_menu(romfs / "nativeNX")
    elf = output / "rise_charge_blade.elf"
    support = NRO_SUPPORT / "src"
    subprocess.run([
        str(cc), "-std=c11", "-mcpu=cortex-a57", "-marm", "-mfpu=neon", "-mfloat-abi=softfp",
        "-O2", "-fPIC", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-fvisibility=hidden",
        "-nostdlib", "-shared", "-Wall", "-Wextra", "-Werror",
        "-I", str(output),
        str(PROJECT / "style.c"), str(support / "nro_start.S"),
        "-Wl,-T," + str(support / "nro.ld"), "-Wl,--hash-style=both",
        "-Wl,--version-script=" + str(PROJECT / "exports.map"),
        "-Wl,--build-id=none", "-Wl,-z,noexecstack", "-Wl,-init,init,-fini,fini",
        "-o", str(elf),
    ], check=True)
    nro = output / "rise_charge_blade.nro"
    nro.write_bytes(convert(elf.read_bytes()))

    if full:
        audio = output / "rise_cb_audio.arc"
        subprocess.run([
            sys.executable, "-B", str(PROJECT / "stage_cb_source_audio.py"),
            str(audio), "--report", str(output / "source-mix.tsv"),
        ], check=True)
        subprocess.run([
            sys.executable, "-B", str(PROJECT / "calibrate_gu_sound.py"),
            str(audio), str(audio), "--report", str(output / "gu-mix.tsv"),
        ], check=True)
        for script in ("stage_cb_steam_b.py", "stage_cb_pressure_levels.py", "stage_cb_kamura_swings.py"):
            subprocess.run([sys.executable, "-B", str(PROJECT / script), str(audio), str(audio)], check=True)
        audio.replace(romfs / "nativeNX/arc/forge/rise_cb_audio.arc")

    plugin = romfs / "nativeNX/plugins" / nro.name
    plugin.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(nro, plugin)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "02_build/latest/rise_charge_blade")
    parser.add_argument("--full", action="store_true", help="also rebuild motions, phials and the local audio bank")
    args = parser.parse_args()
    main(args.output.resolve(), full=args.full)
