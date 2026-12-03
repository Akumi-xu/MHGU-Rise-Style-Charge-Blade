"""Sample the two Counter Peak Performance opening rings from the local Switch dump."""
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / path) for path in (
    "06_tools", "01_plugins/sharpness_hud", ".tools/reasy-8c35b7c/source", ".tools/reasy-8c35b7c/python",
)]
from file_handlers.efx.format_registry import read_efx
from file_handlers.efx.inspection import document_data
from file_handlers.mesh.mesh_file import MeshFile
from rise_hud_inputs import read_dump

EFFECT = "vfx/editor/efd_cm/efd_0004_cm_00_9102.efx.2818730"
MESH_VERSION = 2109148288
MESHES = [f"vfx/mtu/mesh_0004_cm_10_{index}.mesh" for index in (1305, 1306)]
POINT_COUNT = 33


def ring_strands(raw):
    mesh = MeshFile()
    mesh.read(raw, file_version=MESH_VERSION)
    buffer = mesh.mesh_buffer
    xyz = np.asarray(buffer.positions).reshape(-1, 3)
    uv = np.asarray(buffer.uv0).reshape(-1, 2)
    rgba = np.asarray(buffer.colors).reshape(-1, 4)
    slices = np.unique(uv[:, 1])
    if not np.array_equal(slices, np.linspace(-.5, .5, POINT_COUNT)):
        raise ValueError("Unexpected subdivision in the 9102 ring mesh")
    # Triangles identify the two width edges at each V even at a UV seam.
    edges = {value: set() for value in slices}
    for triangle in np.asarray(buffer.faces).reshape(-1, 3):
        for first, second in zip(triangle, np.roll(triangle, -1)):
            if uv[first, 1] != uv[second, 1] or uv[first, 0] == uv[second, 0]:
                continue
            if uv[first, 0] > uv[second, 0]:
                first, second = second, first
            edges[uv[first, 1]].add(tuple(xyz[[first, second]].round(7).flatten()))

    points, alpha, previous = [], [], None
    for value in slices:
        section = uv[:, 1] == value
        if np.ptp(rgba[section, 3]) != 0 or len(edges[value]) != 2:
            raise ValueError("Unexpected crossed section in the 9102 ring")
        strips = np.asarray(sorted(edges[value])).reshape(2, 2, 3)
        across = strips[:, 1] - strips[:, 0]
        if not np.allclose(np.linalg.norm(across, axis=1), .0125, atol=.00075):
            raise ValueError("Unexpected width in the 9102 ring")
        centers = strips.mean(axis=1)
        if previous is not None:
            alignment = across @ previous.T
            if abs(alignment[0, 1]) + abs(alignment[1, 0]) > sum(abs(alignment.diagonal())):
                centers, across = centers[::-1], across[::-1]
            across = np.where((np.sum(across * previous, axis=1) < 0)[:, None], -across, across)
        previous = across
        # GU strips face the camera. Sample inside each authored width edge so
        # the two passes read as a crossed ribbon while retaining the same arc.
        points.append(centers + .22 * across)
        alpha.append(int(rgba[section, 3][0]))
    return np.asarray(points).swapaxes(0, 1) * 100, alpha


def f(value):
    return f"{value:.8f}f"


def tuple_c(values):
    return "{" + ", ".join(f(value) for value in values) + "}"


def write_counter_burst_data(destination):
    names = [f"{mesh}.{MESH_VERSION}" for mesh in MESHES]
    raw = read_dump(ROOT / "04_assets/MHRS_dump/0100559011740000/romfs", [EFFECT, *names])
    source = document_data(read_efx(raw[EFFECT], EFFECT))
    meshes = [ring_strands(raw[name]) for name in names]
    if meshes[0][1] != meshes[1][1]:
        raise ValueError("Unexpected ring point layout")

    groups, colors = [], set()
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
    destination.write_text("\n".join([*lines, "};", ""]), encoding="ascii")
    return meshes[0][1], colors.pop()
