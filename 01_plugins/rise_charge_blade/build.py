"""Build the isolated Charge Blade style adapter for Recomp."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

PROJECT = Path(__file__).resolve().parent
ROOT = PROJECT.parents[1]
NRO_SUPPORT = ROOT / "01_plugins/native_mod_menu"
sys.path.insert(0, str(NRO_SUPPORT))
from nro import convert


def main(output, full=False, local_source_feedback=False, trace_feedback=False, recorded_audio_steam=None, expansion=None):
    if expansion and not (full and local_source_feedback and recorded_audio_steam and
                          (recorded_audio_steam / "re_chunk_000.pak").is_file()):
        raise ValueError("Expansion needs --full --local-source-feedback --recorded-audio-steam RISE_DIR (including plugin builds from scratch)")
    cc = os.environ.get("ARM_CC") or shutil.which("arm-none-eabi-gcc")
    if not cc:
        cc = next((ROOT / ".tools/arm-embedded-gcc").glob("*/bin/arm-none-eabi-gcc.exe"), None)
    if not cc:
        raise FileNotFoundError("Set ARM_CC or load the MHGU development environment")

    from build_book_menu import build as build_book_menu
    from build_draw_mounts import write_draw_mounts
    from build_motions import GU_ROMFS, main as build_motions
    from build_motions import write_field_slope_data, write_root_turns, write_wire_wait_data
    from build_rumble import write_rumble_data
    from build_scroll_hud import write_scroll_hud
    from build_weapon_audio import build_weapon_audio
    from build_wire_fx import build_wire_fx
    from build_wire_line import build_wire_line
    from build_phials import build as build_phials

    output.mkdir(parents=True, exist_ok=True)
    romfs = output / "romfs"
    if expansion:
        from build_expansion_motions import main as build_expansion, BODY_FILE, MAIN_FILE, SUB_FILE
        from boost_motion import BOOST_CLIPS, bake
        default = ROOT / "05_reference/参考MOD/Ascendance-Backport-2ad91002/natives/STM/Motion/Player/Weapon/Wp09/wpEX09_00/wpEX09_00.motlist.992"
        with TemporaryDirectory(dir=output) as temp:
            inputs = expansion
            if not all((inputs / f"boost_ex{mid}.528").is_file() for mid, *_ in BOOST_CLIPS):
                inputs = Path(temp)
                for name in (BODY_FILE, MAIN_FILE, SUB_FILE):
                    shutil.copyfile(expansion / name, inputs / name)
                bake(Path(os.environ.get("CB_EX60", default)), recorded_audio_steam, inputs)
            build_expansion(inputs, romfs)
            write_draw_mounts(output / "draw_mount_data.h", inputs)
    else:
        if full:
            build_motions(romfs)
        write_draw_mounts(output / "draw_mount_data.h")
    if full:
        build_phials(GU_ROMFS, romfs)
    write_root_turns(output / "root_turn_data.h")
    write_field_slope_data(output / "field_slope_data.h")
    write_wire_wait_data(output / "wire_wait_data.h")
    write_scroll_hud(output / "scroll_hud_data.h", guide_back=True, item_wheel=False, charge_blade=True)
    write_rumble_data(output / "rumble_data.h")
    build_weapon_audio(output, local_source_feedback, recorded_audio_steam is not None)
    aiki_ribbon, saw_ribbon = build_wire_fx(output, local_source_feedback)
    build_wire_line(output, aiki_ribbon, saw_ribbon, local_source_feedback)
    from polish_fx import reforge
    reforge(output)
    from build_guard_fx import build_guard_fx
    wire = romfs / 'nativeNX/arc/forge/rise_cb_wire.arc'
    build_guard_fx(wire, wire)
    from build_guard_audio import build_guard_audio
    build_guard_audio(wire.with_name('rise_cb_guard_audio.arc'))
    build_book_menu(romfs / "nativeNX")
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
        if local_source_feedback:
            from stage_cb_kamura_charge import stage_kamura_charge
            from stage_cb_contact_audio import stage_contact_audio
            from stage_cb_phial_audio import stage_phial_audio
            from stage_cb_scroll_audio import stage_scroll_audio
            from stage_cb_wire_audio import stage_field_audio
            from stage_cb_ground_audio import stage_ground_audio
            stage_kamura_charge(audio)
            stage_scroll_audio(romfs / "nativeNX/arc/forge/rise_cb_scroll_audio.arc",
                               output / "source-mix.tsv", output / "scroll-source-mix.tsv")
            stage_phial_audio(romfs / "nativeNX/arc/forge/rise_cb_phial_audio.arc",
                              output / "source-mix.tsv", output / "phial-source-mix.tsv")
            stage_contact_audio(romfs / "nativeNX/arc/forge/rise_cb_contact_audio.arc",
                                output / "source-mix.tsv", output / "contact-source-mix.tsv")
            stage_field_audio(romfs / "nativeNX/arc/forge/rise_cb_field_audio.arc",
                              output / "source-mix.tsv", output / "field-source-mix.tsv")
            stage_ground_audio(romfs / "nativeNX/arc/forge/rise_cb_ground_audio.arc",
                               output / "source-mix.tsv", output / "ground_audio_data.h",
                               output / "ground-source-mix.tsv")
        audio.replace(romfs / "nativeNX/arc/forge/rise_cb_audio.arc")

    if recorded_audio_steam is not None:
        from stage_cb_recorded_audio import stage_recorded_audio
        stage_recorded_audio(romfs / "nativeNX/arc/forge/rise_cb_recorded_audio.arc", recorded_audio_steam)

    if expansion:
        from build_expansion_feedback import build as build_expansion_feedback
        build_expansion_feedback(expansion, output)
    compile_plugin(output, trace_feedback, cc)


def compile_plugin(output, trace_feedback=False, cc=None):
    sys.path.insert(0, str(PROJECT.parent))
    from rise_shared_wire.scroll_tiles import write_tiles
    write_tiles((output / "scroll_hud_data.h").read_text(encoding="utf8"), output / "std_scroll_tiles.h")
    romfs = output / "romfs"
    cc = cc or os.environ.get("ARM_CC") or shutil.which("arm-none-eabi-gcc")
    if not cc:
        cc = next((ROOT / ".tools/arm-embedded-gcc").glob("*/bin/arm-none-eabi-gcc.exe"))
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
        *(("-DRISE_CB_TRACE_FEEDBACK",) if trace_feedback else ()),
        "-o", str(elf),
    ], check=True)
    nro = output / "rise_charge_blade.nro"
    sys.path.insert(0, str(ROOT / "06_tools"))
    from check_relocations import write_checked_nro
    data = convert(elf.read_bytes())
    plugin = romfs / "nativeNX/plugins" / nro.name
    write_checked_nro(data, plugin, mirror=nro)


def rebuild_plugin(output, trace_feedback):
    """Explicit opt-in for code-only iteration in a previously generated run."""
    runs = ROOT / "02_build/latest/runs"
    if output.name != 'build' or output.parent.parent != runs or not (output.parent / ".mhgu-task").is_file():
        raise ValueError("Use an existing work.ps1 task with --output <run>/build")
    for name in ("scroll_hud_data.h", "romfs/nativeNX/plugins/rise_charge_blade.nro"):
        path = output / name
        if not path.is_file() or path.resolve() != path or not path.stat().st_size:
            raise ValueError(f"Missing or redirected prior build input: {path}")
    compile_plugin(output, trace_feedback)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--expansion", type=Path, help="directory with three expansion motlists and the pl_com and pl_wp_c_axe_com .bnk.2.x64 files")
    parser.add_argument("--plugin-only", action="store_true",
                        help="Recompile C only in an existing task. Requires unchanged generated assets and settings.")
    parser.add_argument("--full", action="store_true", help="also rebuild motions, phials and the local audio bank")
    parser.add_argument("--local-source-feedback", action="store_true", help="enable the locally verified source cues")
    parser.add_argument("--trace-feedback", action="store_true", help="log sound and effect dispatch for testing")
    parser.add_argument("--recorded-audio-steam", type=Path, metavar="RISE_DIR",
                        help="stage the locally verified media from the installed Steam version")
    args = parser.parse_args()
    if args.expansion and not args.full:
        parser.error("--expansion requires --full")
    if args.local_source_feedback and not args.full:
        parser.error("--local-source-feedback requires --full")
    if args.recorded_audio_steam and not args.local_source_feedback:
        parser.error("--recorded-audio-steam requires --local-source-feedback")
    if args.plugin_only:
        if not args.output or args.full or args.local_source_feedback or args.recorded_audio_steam:
            parser.error("--plugin-only requires --output <run>/build and no asset generation options")
        rebuild_plugin(args.output.resolve(), args.trace_feedback)
    else:
        output = args.output or ROOT / "02_build/latest/rise_charge_blade"
        main(output.resolve(), args.full, args.local_source_feedback, args.trace_feedback, args.recorded_audio_steam,
             args.expansion)
