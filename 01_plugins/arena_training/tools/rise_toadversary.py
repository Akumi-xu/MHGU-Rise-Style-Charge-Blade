"""Read the original Toadversary assets from the local Switch dump."""

import ctypes
import io
from pathlib import Path
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "06_tools"))
from mhrs_pak import Pak

DUMP = ROOT / "04_assets/MHRS_dump/0100559011740000/romfs"
MESH_PATH = "enemy/em131/00/mod/em131_00.mesh.2008058288"
MDF_PATH = "enemy/em131/00/mod/em131_00.mdf2.19"
HURT_PATH = "enemy/em131/00/collision/em131_00_colliders.rcol.18"
ATTACK_PATH = "enemy/em131/00/collision/em131_00_atk_colliders.rcol.18"
MOTION_PATH = "enemy/em131/00/mot/em131_00_00.motlist.484"
HIGH_WATER_PATH = "enemy/em131/00/mot/em131_00_22.motlist.528"
TEXTURE_DIR = "npc/mod/npc311_00/npc311_00_body"
MATERIALS = (
    ("npc311_body_000", "npc311_00", False),
    ("NPC311_body_001", "npc311_01", False),
    ("npc311_body_002", "npc311_02", True),
)
MASK32 = 0xFFFF_FFFF


def hash_path(path):
    data = path.encode("utf-16le")
    value = MASK32
    for offset in range(0, len(data), 4):
        block = data[offset:offset + 4]
        word = (int.from_bytes(block, "little") * 0xCC9E2D51) & MASK32
        word = (word << 15 | word >> 17) & MASK32
        value ^= (word * 0x1B873593) & MASK32
        if len(block) == 4:
            value = ((value << 13 | value >> 19) * 5 + 0xE6546B64) & MASK32
    value ^= len(data)
    value = ((value ^ (value >> 16)) * 0x85EBCA6B) & MASK32
    value = ((value ^ (value >> 13)) * 0xC2B2AE35) & MASK32
    return value ^ (value >> 16)


def read_dump(dump, paths):
    names = {f"natives/nsw/{path}": path for path in paths}
    keys = {(hash_path(name.lower()), hash_path(name.upper())): path
            for name, path in names.items()}
    result = {}
    for file in sorted(dump.glob("re_chunk_000.pak*"), reverse=True):
        pak = Pak(file)
        try:
            for entry in pak.entries:
                key = entry["hashes"][1:3]
                if key not in keys:
                    continue
                path = keys.pop(key)
                if entry["flags"] == 0:
                    pak.f.seek(entry["off"])
                    data = pak.f.read(entry["csize"])
                else:
                    data = pak.data(entry["idx"])
                if len(data) != entry["usize"]:
                    raise ValueError(f"Incomplete Rise resource {path}")
                result[path] = data
                print(f"{file.name} #{entry['idx']} {path}")
        finally:
            pak.f.close()
        if not keys:
            return result
    raise FileNotFoundError(f"References missing from {dump}\n" + "\n".join(keys.values()))


def load(dump):
    texture_paths = [
        f"{TEXTURE_DIR}/{prefix}_body_{suffix}.tex.28"
        for _, prefix, alpha in MATERIALS
        for suffix in (("ALBD", "NRMR", "ALP") if alpha else ("ALBD", "NRMR"))
    ]
    files = read_dump(dump, [MESH_PATH, MDF_PATH, HURT_PATH, ATTACK_PATH, MOTION_PATH,
                             HIGH_WATER_PATH, *texture_paths])
    material = files[MDF_PATH]
    if material[:4] != b"MDF\0" or struct.unpack_from("<H", material, 6)[0] != len(MATERIALS):
        raise ValueError("Unexpected em131 material table")
    for path in texture_paths:
        if path.rsplit(".", 1)[0].encode("utf-16le") not in material:
            raise ValueError(f"Unexpected texture binding: {path}")
    return files


def read_mesh(data, lod=0):
    # Switch mesh 2008058288. The vertex streams are structure-of-arrays,
    # and the 16-bit indices restart at each material subdivision.
    magic, version, size = struct.unpack_from("<4sII", data)
    if (magic, version, size) != (b"MESH", 0x77A2D00D, len(data)):
        raise ValueError("Unexpected em131 mesh revision")
    lod_table, _, _, _, _, _, _, buffers, _, remap, _, _, strings = (
        struct.unpack_from("<13Q", data, 24)
    )
    lod_count, material_count = struct.unpack_from("<BB", data, lod_table)
    if not 0 <= lod < lod_count or material_count != len(MATERIALS) or data[lod_table + 6]:
        raise ValueError("Unsupported em131 LOD or index buffer")
    for slot, (expected, _, _) in enumerate(MATERIALS):
        name_index, = struct.unpack_from("<H", data, remap + slot * 2)
        offset, = struct.unpack_from("<Q", data, strings + name_index * 8)
        if data[offset:data.index(b"\0", offset)].decode("ascii") != expected:
            raise ValueError("Unexpected em131 material order")
    lod_head, = struct.unpack_from("<Q", data, lod_table + 64 + 8 * lod)
    group, = struct.unpack_from("<Q", data, lod_head + 16)
    if data[lod_head] != 1:
        raise ValueError("Expected one em131 mesh group per LOD")
    sub_count = data[group + 1]
    if sub_count != material_count:
        raise ValueError("Expected one em131 subdivision per material")
    vertex_count, index_count = struct.unpack_from("<II", data, group + 8)
    descriptors = [
        struct.unpack_from("<B3xIII", data, group + 16 + 24 * index)
        for index in range(sub_count)
    ]
    elements, vertices, faces, vertex_bytes, face_bytes, count = struct.unpack_from(
        "<QQQIIH", data, buffers
    )
    streams = {}
    for index in range(count):
        kind, stride, start = struct.unpack_from("<HHI", data, elements + index * 8)
        if start >= vertex_bytes:
            raise ValueError("em131 vertex stream outside the file")
        streams[kind] = (stride, vertices + start)
    for kind, expected in ((0, 12), (1, 8), (2, 4), (4, 16)):
        if streams[kind][0] != expected:
            raise ValueError(f"Unexpected em131 vertex stream {kind}")

    parts = []
    first_vertex = descriptors[0][3]
    first_index = descriptors[0][2]
    for index, (material, count, face_start, vertex_start) in enumerate(descriptors):
        end = descriptors[index + 1][3] if index + 1 < sub_count else first_vertex + vertex_count
        n = end - vertex_start
        if material != index or count % 3 or face_start + count > first_index + index_count:
            raise ValueError("Invalid em131 subdivision")
        if (face_start + count) * 2 > face_bytes:
            raise ValueError("em131 faces outside the file")
        triangles = np.frombuffer(data, "<u2", count, faces + face_start * 2).reshape(-1, 3)
        if triangles.max() >= n:
            raise ValueError("em131 face index outside its subdivision")
        normals = np.frombuffer(data, "i1", n * 8, streams[1][1] + vertex_start * 8).reshape(-1, 8)
        skin = np.frombuffer(data, "u1", n * 16, streams[4][1] + vertex_start * 16).reshape(-1, 16)
        parts.append({
            "material_index": material,
            "positions": np.frombuffer(data, "<f4", n * 3, streams[0][1] + vertex_start * 12).reshape(-1, 3),
            "normals": normals[:, :3].astype(np.float32) / 127,
            "tangents": normals[:, 4:8].astype(np.float32) / 127,
            "uv": np.frombuffer(data, "<f2", n * 2, streams[2][1] + vertex_start * 4).reshape(-1, 2),
            "skin": skin,
            "triangles": triangles,
        })
    return parts


def read_skeleton(mesh):
    skeleton, = struct.unpack_from("<Q", mesh, 48)
    bone_names, _, names = struct.unpack_from("<3Q", mesh, 104)
    count, palette_count, _, hierarchy, local = struct.unpack_from("<II3Q", mesh, skeleton)
    if count != 33 or palette_count != 27 or local + 64 * count > len(mesh):
        raise ValueError("Unexpected em131 skeleton")
    palette = np.frombuffer(mesh, "<u2", palette_count, skeleton + 48)
    bones = []
    for slot in range(count):
        index, = struct.unpack_from("<H", mesh, bone_names + 2 * slot)
        start, = struct.unpack_from("<Q", mesh, names + 8 * index)
        name = mesh[start:mesh.index(b"\0", start)].decode("ascii")
        ordinal, parent = struct.unpack_from("<2h", mesh, hierarchy + 16 * slot)
        if ordinal != slot or not -1 <= parent < slot:
            raise ValueError("Unexpected em131 bone hierarchy")
        matrix = np.frombuffer(mesh, "<f4", 16, local + 64 * slot).reshape(4, 4).T.copy()
        bones.append((name, parent, matrix))
    return bones, palette


def read_shapes(rcol):
    if rcol[:4] != b"RCOL" or struct.unpack_from("<Q", rcol, 40)[0] != 80:
        raise ValueError("Unexpected em131 RCOL revision")

    def string(start):
        if not start:
            return ""
        if start >= len(rcol) or start % 2:
            raise ValueError("Invalid em131 RCOL string pointer")
        end = start
        while end + 2 <= len(rcol) and rcol[end:end + 2] != b"\0\0":
            end += 2
        return rcol[start:end].decode("utf-16le")

    result = []
    group_count, = struct.unpack_from("<I", rcol, 4)
    for group_index in range(group_count):
        group = 80 + 80 * group_index
        name, = struct.unpack_from("<Q", rcol, group + 16)
        count, _, start = struct.unpack_from("<IIQ", rcol, group + 32)
        shapes = []
        for i in range(count):
            at = start + i * 160
            bone1, bone2 = (string(index) for index in struct.unpack_from("<2Q", rcol, at + 48))
            kind, = struct.unpack_from("<I", rcol, at + 72)
            fields = struct.unpack_from("<12f", rcol, at + 80)
            shapes.append((kind, bone1, bone2, fields))
        result.append((string(name), shapes))
    return result


def astc_decoder(work):
    # Reuse the local Recomp CPU decoder. The temporary DLL contains only its code.
    source = ROOT / "05_reference/MHGURecomp/runtime/nvn/astc.c"
    library = work / "astc.dll"
    if not library.is_file():
        subprocess.run(["gcc", "-O2", "-std=c11", "-shared", str(source), "-o", str(library)], check=True)
    decode = ctypes.CDLL(str(library.resolve())).astc_decode_ldr
    decode.argtypes = [
        ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_bool, ctypes.c_void_p,
    ]
    decode.restype = None
    return decode


def read_texture(data, decode):
    magic, version, width, height, depth, counts, fmt, layout = struct.unpack_from(
        "<4sI4HII", data
    )
    if magic != b"TEX\0" or version != 28 or depth != 1 or counts & 0xFFF != 1 or layout != 1:
        raise ValueError("Expected a 2D Switch texture")
    footprints = ((4, 4), (5, 4), (5, 5), (6, 5), (6, 6), (8, 5), (8, 6),
                  (8, 8), (10, 5), (10, 6), (10, 8), (10, 10), (12, 10), (12, 12))
    fmt_group, colorspace = divmod(fmt - 0x402, 3)
    if fmt in (0x48, 0x50, 0x62):
        bw, bh = 4, 4
        block_bytes = 16 if fmt == 0x62 else 8
    elif 0 <= fmt_group < len(footprints) and colorspace in (0, 1):
        bw, bh = footprints[fmt_group]
        block_bytes = 16
    else:
        raise ValueError(f"Unsupported em131 Switch pixel format {fmt:#x}")
    super_width = 1 << data[33]
    super_height = 1 << (data[32] & 15)
    offset, size, _ = struct.unpack_from("<QII", data, 40)
    raw = np.frombuffer(data[offset:offset + size], np.uint8)
    blocks_x, blocks_y = (width + bw - 1) // bw, (height + bh - 1) // bh
    y, x = np.indices((blocks_y, blocks_x))
    # Each GOB holds 4 x 8 packets of 16 bytes. GOBs run vertically in a super block.
    blocks_per_packet = 16 // block_bytes
    packets, sub = np.divmod(x, blocks_per_packet)
    stride = 4 * super_width
    columns = (blocks_x + stride * blocks_per_packet - 1) // (stride * blocks_per_packet)
    region = y // (8 * super_height) * columns + packets // stride
    gob = (
        region * super_width * super_height
        + (packets // 4 % super_width) * super_height + y // 8 % super_height
    )
    within = ((packets & 2) << 3) | ((packets & 1) << 1) | ((y & 6) << 1) | (y & 1)
    addresses = (gob * 32 + within) * 16 + sub * block_bytes
    if addresses.max() + block_bytes > len(raw):
        raise ValueError("em131 texture blocks outside the mip")
    blocks = raw[addresses[..., None] + np.arange(block_bytes)].tobytes()
    if fmt in (0x48, 0x50, 0x62):
        return read_bc_texture(blocks, width, height, fmt)
    rgba = np.empty((height, width, 4), dtype=np.uint8)
    decode(blocks, width, height, bw, bh, colorspace == 1, rgba.ctypes.data)
    return Image.fromarray(rgba)


def read_bc_texture(blocks, width, height, fmt):
    # Pillow's DDS decoder accepts the same BC blocks with a DX10 pixel header.
    header = struct.pack("<7I11I", 124, 0x81007, height, width, len(blocks), 0, 1, *(0,) * 11)
    pixel = struct.pack("<II4s5I", 32, 4, b"DX10", *(0,) * 5)
    caps = struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    dx10 = struct.pack("<5I", 0x47 if fmt == 0x48 else fmt, 3, 0, 1, 0)
    with Image.open(io.BytesIO(b"DDS " + header + pixel + caps + dx10 + blocks)) as image:
        return image.convert("RGBA")
