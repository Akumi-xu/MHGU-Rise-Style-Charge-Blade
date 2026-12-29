"""Build the native GU polyline used by the Charge Blade silk lines."""
from pathlib import Path
import struct
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "05_reference/fx_test23/source_reference"))
from build_effect_assets import entries, pack, pel_groups
from effect_resource_graph import dependency_closure
sys.path.insert(0, str(ROOT / "05_reference/经验包/MHGU_TEX_SKILL/code"))
from mtgu_tex import _pack_tex, swizzle_mip, parse_tex, deswizzle_mip
from build_counter_bursts import POINT_COUNT, write_counter_burst_data
from build_saw_trails import build_saw_trails

EFX, PEL, TEX, EAN = 0x6D5AE854, 0x5A525C16, 0x241F5DEB, 0x4E397417
ATLAS = "effect/rise_cb/line_atlas"
TRAVEL_ATLAS = "effect/rise_cb/travel_atlas"
RING_ATLAS = "effect/rise_cb/counter_ring_atlas"
LINE = "effect/rise_cb/silk_line"
HANG = "effect/rise_cb/silk_line_hang"
FLIGHT = "effect/rise_cb/silk_line_flight"
HOLD = "effect/rise_cb/silk_line_hold"
REQUESTS = "effect/pel/pl/rise_cb_line"


def line_atlas(opacity=None):
    # GU maps V along the strip. A white filament fades only across U.
    size = 64
    row = bytearray()
    for x in range(size):
        width = 2 * (x + 0.5) / size - 1
        light = round(255 * max(0, 1 - width ** 2) ** 2)
        row.extend((light, light, light, light))
    if opacity is None:
        pixels = bytes(row) * size
    else:
        fade = np.interp(np.linspace(0, 1, size), np.linspace(0, 1, len(opacity)), opacity) / 255
        pixels = np.rint(fade[:, None] * np.frombuffer(row, dtype=np.uint8)[None, :]).astype(np.uint8).tobytes()
    linear = np.frombuffer(pixels, dtype=np.uint8).reshape(size, size, 4)
    tiled = swizzle_mip(linear, size, size, 1, 1, 4)
    tex = _pack_tex(size, size, 1, 7, [0], tiled, 8, 0, 2, 1, 1)
    if deswizzle_mip(parse_tex(tex).mips[0][2], size, size, 1, 1, 4).tobytes() != pixels:
        raise ValueError("Silk-line texture did not round-trip")
    dimensions = size | (size << 16)
    payload = struct.pack("<10I4f", 32, 1, size // 2, size // 2, 0, 0, 0x10001,
                          dimensions, 0, dimensions, 0, 0, 1, 1)
    ean = struct.pack("<4s3I", b"EAN\0", 0x20120224, len(payload), 0x01000001) + payload
    return tex, ean


def line_effect(flash, weapon_effect, lifetime, atlas, vertices, width, intensity, color=0xFFFFFFFF):
    # cm120_070 contains the native type-1 polyline in its third generator.
    marker, = struct.unpack_from("<I", weapon_effect, 84)
    if marker & 0xFF != 1:
        raise ValueError("Missing the stock GU polyline template")
    offset = 48 + (marker >> 8)
    unit = bytearray(weapon_effect[offset:offset + 512]) + bytearray(64)
    head, emitter = bytearray(flash[:80]), bytearray(flash[80:272])
    # The two endpoints are updated in particle-local space by the draw hook.
    # Translate the Rise material's bright white filament to GU additive blending.
    struct.pack_into("<H", emitter, 12, 1)
    struct.pack_into("<2f4I2f", emitter, 64, 1, 0, 1, 1, 1, 0, 0, 0)
    struct.pack_into("<6f", emitter, 96, 0, 0, 0, 0, 0, 0)
    struct.pack_into("<6f", emitter, 136, 1, 0, 1, 0, 1, 0)
    struct.pack_into("<6f", unit, 32, intensity, 0, 1, 0, 0, 0)
    struct.pack_into("<2I", unit, 72, color, color)
    struct.pack_into("<2I", unit, 96, 64, 64)
    for at in (0x70, 0x130):
        unit[at:at + 64] = atlas.encode().ljust(64, b"\0")
    unit[0x170] = 1
    unit[0x171] = vertices
    struct.pack_into("<2I2f", unit, 0x178, color, color, width, 0)
    unit[432:] = bytes(len(unit) - 432)
    struct.pack_into("<6f", unit, 432, 1, 0, 1, 0, 1, 0)
    struct.pack_into("<If", unit, 528, 0x644, 1)
    struct.pack_into("<f", unit, 560, 220)
    life = struct.pack("<4I", 0, lifetime, 0, 0)
    data = head + emitter + unit + life + flash[752:]
    struct.pack_into("<I", data, 64, struct.unpack_from("<I", flash, 64)[0] + 112)
    for index, (at, kind) in enumerate(((80, 0), (272, 1), (848, 18), (864, 0))):
        struct.pack_into("<I", data, 48 + 4 * index, ((at - 48) << 8) | kind)
    struct.pack_into("<I", data, 8, len(data) - 48)
    return bytes(data)


def write_aiki_ribbon_data(output, ribbon):
    lines = ["/* Rise 0502 acceptance ribbon, sampled at 60 Hz in GU units. */"]
    if ribbon:
        lines.append("#define AIKI_RIBBON_ENABLED 1")
        _, attrs = ribbon
        spawn, life = attrs["Spawn"], attrs["Life"]
        velocity, angular = attrs["Velocity3D"], attrs["AngularVelocity3D"]
        if spawn["SpawnNum"] != [8, 8] or attrs["ParentOptions"]["ParticleUseLocal"] != 0:
            raise ValueError("Unexpected source Aiki ribbon burst")
        if any(life["AppearFrame"]) or life["VanishFrame"] != [8, 8] or attrs["TypeRibbonFollow"]["FollowFlags"] != 1:
            raise ValueError("Unexpected source Aiki ribbon fade or tracking")
        floats = dict(radius=angular["Radius"][0] * 100, outward=angular["AddRadius"][0] * 100 / 60,
                      outward_jitter=angular["AddRadius"][1] * 100 / 60, outward_coef=angular["AddRadiusCoef"],
                      rise=velocity["Speed"][0] * 100 / 60, rise_jitter=velocity["Speed"][1] * 100 / 60,
                      rise_coef=velocity["SpeedCoef"][0], spin=angular["AddRotationAxisY"][0] * 65536 / (2 * np.pi),
                      spin_coef=angular["AddRotationCoef"])
        lines.append(f"enum {{ AIKI_RIBBON_MIN = {life['KeepFrame'][0]}, AIKI_RIBBON_MAX = {life['KeepFrame'][1]},"
                     f" AIKI_RIBBON_FADE = {life['VanishFrame'][0]} }};")
        lines.extend(f"static const float aiki_ribbon_{key} = {value:.7f}f;" for key, value in floats.items())
    output.write_text("\n".join(lines) + "\n", encoding="ascii")


def build_wire_line(latest, aiki_ribbon=None, saw_ribbon=None, local_source_feedback=False):
    latest.mkdir(parents=True, exist_ok=True)
    write_aiki_ribbon_data(latest / "aiki_ribbon_data.h", aiki_ribbon)
    ring_opacity, ring_color = write_counter_burst_data(latest / "counter_burst_data.h")
    saw_color = build_saw_trails(latest / "saw_run_windows.h", local_source_feedback)
    shell = ROOT / "04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl"
    weapon = entries((shell / "w07.arc").read_bytes())
    common = entries((shell / "com.arc").read_bytes())
    flash = common["effect/cm/cm139_000", EFX][1]
    template = weapon["effect/cm/cm120_070", EFX][1]
    pel = weapon["effect/pel/pl/w07_800", PEL][1]
    sample = next(row for row in pel_groups(pel)[2] if row["uid"] == 800)
    payload = bytearray(sample["raw"][sample["payload"]:])
    struct.pack_into("<3f", payload, 0, 0, 0, 0)
    struct.pack_into("<3f", payload, 16, 0, 0, 0)
    struct.pack_into("<3f", payload, 32, 1, 1, 1)
    output = {}
    # Meshes 1300 and 1321 have two crossed planes and fade along both tips.
    # GU draws the planes as two separate strips, each with one bright ridge.
    travel_opacity = (128, 255, 255, 255, 128)
    for atlas, opacity in ((ATLAS, None), (TRAVEL_ATLAS, travel_opacity), (RING_ATLAS, ring_opacity)):
        for kind, data in zip((TEX, EAN), line_atlas(opacity)):
            output[atlas, kind] = (0x40000000 | len(data), data)
    saw_atlas = TRAVEL_ATLAS
    if saw_ribbon:
        texture, attrs = saw_ribbon
        if attrs["TypeRibbonFollow"]["Color"] != saw_color:
            raise ValueError("The saw-ribbon atlas is bound to different source strands")
        saw_atlas = "effect/rise_cb/saw_ribbon_atlas"
        _, ean = line_atlas()
        for kind, data in ((TEX, texture), (EAN, ean)):
            output[saw_atlas, kind] = (0x40000000 | len(data), data)
    variants = (
        (LINE, 0x3E56, 240, ATLAS, 2, 3.3, 3),
        (HANG, 0x3E57, 640, ATLAS, 2, 3.3, 3),
        (FLIGHT, 0x3E5A, 240, TRAVEL_ATLAS, 9, 3.3, 3.2, 0xFFFFF3D9),
        (HOLD, 0x3E5B, 240, TRAVEL_ATLAS, 5, 2.2, 3.2, 0xFFFFF3D9),
        ("effect/rise_cb/counter_ring_4", 0x3E5C, 24, RING_ATLAS, POINT_COUNT, 5.0, 3.6, ring_color),
        ("effect/rise_cb/counter_ring_3", 0x3E5D, 24, RING_ATLAS, POINT_COUNT, 3.75, 3.6, ring_color),
        ("effect/rise_cb/counter_ring_2", 0x3E5E, 24, RING_ATLAS, POINT_COUNT, 2.5, 3.6, ring_color),
        ("effect/rise_cb/ready_line_flight", 0x3E5F, 240, TRAVEL_ATLAS, 9, 4.2, 3.5, 0xFFFFF0C4),
        ("effect/rise_cb/ready_line_hold", 0x3E60, 240, TRAVEL_ATLAS, 5, 3.6, 3.5, 0xFFFFF0C4),
        ("effect/rise_cb/counter_anchor", 0x3E61, 240, ATLAS, 12, 6.0, 3.2, 0xFFFFF3D9),
        ("effect/rise_cb/saw_spark_ribbon", 0x3E81, 120, saw_atlas, 13, 6.5, 3.0, saw_color),
    )
    if aiki_ribbon:
        ribbon_texture, attrs = aiki_ribbon
        atlas = "effect/rise_cb/aiki_ribbon_atlas"
        _, ean = line_atlas()
        for kind, data in ((TEX, ribbon_texture), (EAN, ean)):
            output[atlas, kind] = (0x40000000 | len(data), data)
        color = attrs["TypeRibbonFollow"]["Color"]
        variants += (("effect/rise_cb/aiki_ribbon", 0x3e62, 40, atlas, 5, 4., 3.6, color),)
    bank = bytearray(pel[:8] + struct.pack("<3I", 0, 0, len(variants)))
    for path, uid, *geometry in variants:
        data = line_effect(flash, template, *geometry)
        output[path, EFX] = (0x40000000 | len(data), data)
        struct.pack_into("<H", payload, 48, uid)
        bank.extend(bytes([len(path)]) + path.encode() + b"\x01\0" + payload)
    output[REQUESTS, PEL] = (0x40000000 | len(bank), bytes(bank))
    selected, _, missing = dependency_closure(output, [(REQUESTS, PEL)], pel_groups)
    if missing or set(selected) != set(output):
        raise ValueError(f"Incomplete silk-line resource graph: {missing}")

    archive = pack(output)
    if entries(archive) != output:
        raise ValueError("Silk-line ARC did not round-trip")
    target = latest / "romfs/nativeNX/arc/forge/rise_cb_line.arc"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(archive)
    print(f"Charge Blade silk-line ARC: {len(output)} members, {len(archive)} bytes")


if __name__ == "__main__":
    build_wire_line(ROOT / "02_build/latest/rise_charge_blade")
