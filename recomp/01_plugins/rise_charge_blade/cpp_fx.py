"""Compile Sunbreak 9102 and 9130 into 3D line samples for the GU runtime.

The original Switch shader scrolls BaseAlphaMap across two crossed strips.
GU's type-1 strip faces the eye, so we bake the visible V span, then let the
runtime position separate core and bloom filaments on the two source planes.
"""
from math import isfinite
from pathlib import Path
import struct

from build_counter_bursts import MESHES, MESH_VERSION, POINT_COUNT, f, ring_strands, tuple_c


def _ribbon_window(shape, life):
    # mesh_0004_cm_10_0010_01.mdf2.23 properties (validated by name in the
    # source material). The reference texture is a 256x16 map, with visible
    # alpha at rows 7/8. V in the mesh runs from -0.5 to +0.5.
    if (shape["MaterialPath"] != "vfx/shader/mesh_0004_cm_10_0010_01.mdf2" or
            shape["texPaths"][0].lower() != "vfx/mtu/tex_0004_cm_10_2000_alba.tex"):
        raise ValueError("Unexpected 9102 material or base map")
    params = {p["mdfPropertyIndex"]: struct.unpack("<4f", bytes(p["rawValue"]))
              for p in shape["properties"] if p["mdfPropertyIndex"] >= 0}
    _, speed, width, scale = params[4]      # UV_Speed_Scale
    offset = params[21][2]                 # V_Offset
    if not (params[18][0] == 1 and params[15][0] == 1 and
            speed in (-1., 1.) and 0 < width <= .1 and .1 < scale < .5 and isfinite(offset)):
        raise ValueError("Unknown 9102 material motion")
    # The two scroll directions start on opposite sides of the wrapped
    # texture. Store endpoints in floating-point sample coordinates.
    radius = (POINT_COUNT - 1) / (16 * scale)
    bounds = []
    for tick in range(life + 1):
        center = (.5 + (.5 - (offset % 1.) - speed * tick / 60.) / scale) * (POINT_COUNT - 1)
        lo, hi = max(0., center - radius), min(POINT_COUNT - 1., center + radius)
        if not lo < hi:
            raise ValueError(f"9102 frame {tick} is outside the source V range")
        bounds.append((lo, hi))
    return bounds


def compile_cpp(document, blobs, out, success=None):
    """Consume the decoded EFX and raw mesh blobs. Return the legacy atlas inputs."""
    raw, source, destination = blobs, document, Path(out)
    names = [f"{mesh}.{MESH_VERSION}" for mesh in MESHES]
    meshes = [ring_strands(raw[name]) for name in names]
    if meshes[0][1] != meshes[1][1]:
        raise ValueError("Unexpected ring point layout")

    groups, colors, windows = [], set(), []
    for entry in source["entries"]:
        fields = {attribute["type"]: attribute["fields"] for attribute in entry["attributes"]}
        shape = fields.get("TypeMesh")
        if not shape:
            continue
        pose = fields["Transform3D"]
        parent = fields["ParentOptions"]
        spawn = fields["Spawn"]
        life = fields["Life"]
        ellipse = fields["EmitterShape3D"]
        rotate = fields["RotateAnim"]
        if (parent["BoneName"], parent["RelationPos"], parent["RelationRot"], parent["RelationScl"],
                parent["ParticleUseLocal"]) != ("R_Weapon_00", [1, 1, 1], [0, 0, 0], [1, 1, 1], 0):
            raise ValueError("Unexpected 9102 ring attachment")
        if (pose["LocalRotation"], pose["LocalScale"], ellipse["ShapeType"], shape["RotationOrder"],
                shape["ScaleMultiplier"][1]) != ([0, 0, 0], [1, 1, 1], 2, 4, 0):
            raise ValueError("Unexpected 9102 ring transform")
        if spawn["SpawnNum"] != [1, 1] or spawn["LoopNum"][1] or life["VanishFrame"] != [0, 0]:
            raise ValueError("Unexpected 9102 ring schedule")
        offset = [100 * unit for unit in pose["LocalPosition"]]
        bounds = [100 * unit for unit in (ellipse["RangeX"][0], *ellipse["RangeY"], ellipse["RangeZ"][0])]
        rotation = [shape["Rotation" + axis] for axis in "XYZ"]
        mesh = MESHES.index(shape["MeshPath"])
        if (spawn["EmitterDelayFrame"][0] != spawn["EmitterDelayFrame"][1] or
                spawn["IntervalFrame"] != [4, 4] or life["KeepFrame"] != [18, 18] or
                shape["ScaleMultiplier"][0] not in (2., 3., 4.)):
            raise ValueError("Unexpected 9102 timing or ring scale")
        windows.append(_ribbon_window(shape, life["KeepFrame"][0]))
        colors.add(shape["Color"])
        groups.append((mesh, spawn["EmitterDelayFrame"][0], spawn["IntervalFrame"][0], spawn["LoopNum"][0],
                       life["KeepFrame"][0], shape["ScaleMultiplier"][0], offset, bounds, rotation,
                       rotate["RotationAddY"][0], rotate["RotationCoefY"][0]))

    if len(groups) != 4 or sum(group[3] for group in groups) != 16 or len(colors) != 1:
        raise ValueError("Unexpected number of 9102 ring particles")
    finish = max(delay + interval * (count - 1) + life for _, delay, interval, count, life, *_ in groups)
    lines = ["/* Generated from Switch EFX 9102 and meshes 1305 / 1306. */",
             f"enum {{ CPP_RING_POINTS = {POINT_COUNT}, CPP_RING_PARTICLES = 16, CPP_RING_END = {finish} }};",
             "static const float cpp_ring_strands[2][2][CPP_RING_POINTS][3] = {"]
    for strips, _ in meshes:
        lines.append("    {")
        for points in strips:
            lines += ["        {", *("            " + tuple_c(point) + "," for point in points), "        },"]
        lines.append("    },")
    lines += ["};", "static const struct {", "    unsigned mesh, delay, interval, particles, life;",
              "    float scale, position[3], ellipse[4], rotation[3][2], yaw_step, yaw_damping;",
              "} cpp_ring_emitters[] = {"]
    for mesh, delay, interval, count, life, scale, pos, bounds, order, spin, damping in groups:
        orientation = "{" + ", ".join(tuple_c(axis) for axis in order) + "}"
        lines += [f"    {{{mesh}, {delay}, {interval}, {count}, {life}, {f(scale)}, {tuple_c(pos)},",
                  f"     {tuple_c(bounds)}, {orientation}, {f(spin)}, {f(damping)}}},"]
    lines.extend(["};", "static const float cpp_ring_windows[4][19][2] = {"])
    for ring in windows:
        lines.extend(["    {", *("        " + tuple_c(pair) + "," for pair in ring), "    },"])
    lines.append("};")
    if success is not None:
        lines.extend(_success_rows(success))
    destination.write_text("\n".join([*lines, ""]), encoding="ascii")
    return meshes[0][1], colors.pop()


def _success_rows(document):
    """EPV 50-70 at 0.9x. GU uses 100 world units/metre, 60 ticks/second."""
    rows = {e["name"]: {a["type"]: a["fields"] for a in e["attributes"]} for e in document["entries"]}
    spark = rows["kan0"]
    shape = spark["EmitterShape3D"]
    velocity = spark["Velocity3D"]
    if (spark["Spawn"]["SpawnNum"] != [6, 6] or shape["RangeDivideHorizontalNum"] != 6 or
            shape["RangeX"] != shape["RangeY"] or shape["RangeX"] != shape["RangeZ"] or
            velocity["VelocityType"] != 2 or "TypeRibbonLightweight" not in spark):
        raise ValueError("Unexpected 9130 radial emitter")
    groups = [spark, rows["小爆発線0"], rows["小爆発線1"]]
    if any(a["ParentOptions"]["ParticleUseLocal"] or a["Spawn"]["EmitterDelayFrame"] != [0, 0]
           for a in groups):
        raise ValueError("9130 must start in world space at the EPV cue")
    lines = [
        "#define CPP_SUCCESS_GEOMETRY 1",
        "enum { CPP_SUCCESS_LINES = 6, CPP_SPARK_POINTS = 13 };",
        f"static const float cpp_drag = {f(velocity['SpeedCoef'][0])};",
        f"static const float cpp_gravity[2] = {tuple_c(velocity['GravityRate'])};",
        f"static const float cpp_elevation[2] = {tuple_c(shape['ScaleVertical'])};",
        f"static const float cpp_radius[2] = {tuple_c([v * 100 for v in shape['RangeX']])};",
        "static const struct {",
        "    unsigned count, keep[2], fade;",
        "    float speed[2];",
        "} cpp_success_emitters[] = {",
    ]
    life = spark['Life']
    speed = [v * (100 / 60) for v in velocity['Speed']]
    if life['VanishFrame'] != [10, 10] or not all(map(isfinite, speed)) or speed[0] <= abs(speed[1]):
        raise ValueError('Unexpected 9130 ribbon timing or speed')
    lines.append("    {6, {%d, %d}, %d, %s}," % (
        *life['KeepFrame'], life['VanishFrame'][0], tuple_c(speed)))
    return lines + ["};"]
