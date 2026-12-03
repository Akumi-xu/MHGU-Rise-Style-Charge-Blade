"""Transcode the Sunbreak Firing Pin core and lightning for the GU hit effect."""
import _ctypes
import ctypes
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image, ImageChops

from build_counter_bursts import document_data, read_efx
from build_motions import ROOT, RISE_PAK
from build_scroll_hud import UvsFile, read_dump

sys.path.insert(0, str(ROOT / "06_tools/appearance_studio/vendor"))
from texwrite import encode_tex

PIN_EFX = "vfx/editor/efd_pl/efd_c-axe/efd_0004_c-axe_20_0051.efx.2818730"
PIN_TEXTURES = ("vfx/mtu/tex_0004_cm_01_0100_alba.tex.28", "vfx/mtu/tex_0004_cm_07_2000_iam.tex.28")


def crop(atlas, pattern):
    uv = pattern.left, pattern.top, pattern.right, pattern.bottom
    return atlas.crop(tuple(round(f * n) for f, n in zip(uv, atlas.size * 2)))


def unpack_astc(data, decoder):
    magic, version, width, height, depth, _, fmt, layout = struct.unpack_from("<4sI4HII", data)
    if (magic, version, depth, fmt, layout) != (b"TEX\0", 28, 1, 0x40F, 1):
        raise ValueError("Unexpected Switch Firing Pin texture format")
    offset, stored, padded = struct.unpack_from("<QII", data, 40)
    if not 0 < stored <= padded or offset + stored > len(data):
        raise ValueError("Incomplete Firing Pin texture")
    raw = np.zeros(padded, np.uint8)
    raw[:stored] = np.frombuffer(data, np.uint8, stored, offset)
    blocks_x, blocks_y = (width + 5) // 6, (height + 5) // 6
    y, x = np.indices((blocks_y, blocks_x))
    group_x, group_y = 1 << data[33], 1 << (data[32] & 15)
    stride = group_x * 4
    region = y // (8 * group_y) * ((blocks_x + stride - 1) // stride) + x // stride
    gob = (region * group_x * group_y + x // 4 % group_x * group_y + y // 8 % group_y)
    within = ((x & 2) << 3) | ((x & 1) << 1) | ((y & 6) << 1) | (y & 1)
    offsets = (gob * 32 + within) * 16
    if offsets.max() + 16 > padded:
        raise ValueError("Firing Pin texture blocks exceed mip")
    linear = raw[offsets[..., None] + np.arange(16)].tobytes()
    out = ctypes.create_string_buffer(width * height * 4)
    decoder(linear, width, height, 6, 6, True, out)
    return Image.frombytes("RGBA", (width, height), out.raw)


def pin_art(resources, decoder):
    entries = document_data(read_efx(resources[PIN_EFX], PIN_EFX))["entries"]
    source = {e["name"]: {a["type"]: a["fields"] for a in e["attributes"]} for e in entries}
    core = source["core"]["UVSequence"]
    lightning = next(fields["UVSequence"] for fields in source.values() if "TypeLightning3D" in fields)
    uv_paths = tuple(entry["UVSPath"].lower() + ".7" for entry in (core, lightning))
    dumps = read_dump(RISE_PAK.parent, uv_paths)
    pieces = []
    for name, path, frame in zip(uv_paths, PIN_TEXTURES, (core["PatternNo"][0] + 2, 0)):
        uv = UvsFile()
        uv.read(dumps[name], 7)
        pattern = uv.sequences[0].patterns[frame]
        if uv.textures[pattern.texture_index].path.lower() + ".28" != path:
            raise ValueError("Firing Pin texture binding changed")
        art = crop(unpack_astc(resources[path], decoder), pattern).convert("RGB").convert("L")
        pieces.append(art.crop(art.getbbox()))
    body, spark = pieces
    # Bake the authored core and lightning as a camera-facing sprite.
    body = body.resize((167, 167), Image.Resampling.LANCZOS).point(lambda x: min(255, x * 2))
    spark = spark.resize((42, 182), Image.Resampling.LANCZOS).rotate(-28, Image.Resampling.BICUBIC, expand=True)
    mask = Image.new("L", (256, 256))
    for piece in (body, spark):
        layer = Image.new("L", mask.size)
        layer.paste(piece, ((256 - piece.width) // 2, (256 - piece.height) // 2))
        mask = ImageChops.lighter(mask, layer)
    art = Image.new("RGBA", mask.size, (255, 255, 255, 255))
    art.putalpha(mask)
    return encode_tex(art, fmt="RGBA8", mip_count=1)


def shield_spark_art(decoder):
    effect = PIN_EFX.replace("20_0051", "41_0000")
    doc = document_data(read_efx(read_dump(RISE_PAK.parent, [effect])[effect], effect))
    group, = [g for g in doc["groups"] if g["name"] == "継続火花"]
    layers = []
    color = None
    for i in group["indices"]:
        entry = doc["entries"][i]
        fields = {attr["type"]: attr["fields"] for attr in entry["attributes"]}
        sprite = fields.get("TypeBillboard3D")
        if not sprite:
            continue
        source = fields["UVSequence"]
        path = source["UVSPath"].lower() + ".7"
        sequence = UvsFile()
        sequence.read(read_dump(RISE_PAK.parent, [path])[path], 7)
        frame = sequence.sequences[0].patterns[source["PatternNo"][0]]
        texture = sequence.textures[frame.texture_index].path.lower() + ".28"
        pixels = unpack_astc(read_dump(RISE_PAK.parent, [texture])[texture], decoder)
        image = crop(pixels, frame)
        # The ALBA sprite stores grey colour even in fully transparent
        # texels. Preserve coverage when reducing each RGBA sheet to a mask.
        mask = ImageChops.multiply(image.convert("RGB").convert("L"), image.getchannel("A"))
        size = 256 if "_alpg." in texture else 112
        layer = Image.new("L", (256, 256))
        layer.paste(mask.resize((size, size), Image.Resampling.LANCZOS), ((256-size)//2,) * 2)
        layers.append(layer)
        if color is not None and sprite["Color"] != color:
            raise ValueError("Changed 50:502 spark colours")
        if sprite["ColorRate"] != 200:
            raise ValueError("Changed 50:502 HDR colour rate")
        color = sprite["Color"]
    if len(layers) != 2:
        raise ValueError("Changed 50:502 billboard layers")
    mask = ImageChops.lighter(*layers)
    if not mask.getbbox() or mask.getextrema()[0] == mask.getextrema()[1]:
        raise ValueError("Empty or constant 50:502 shield spark")
    art = Image.new("RGBA", mask.size, (255, 255, 255, 255))
    art.putalpha(mask)
    # Rise uses an HDR ColorRate of 200 on the dark red base (76,26,15).
    # GU's alpha-blended pass takes bytes. Preserve the channel ratios and
    # put the centre at the top of its available display range.
    rgb = [(color >> shift) & 255 for shift in (0, 8, 16)]
    peak = max(rgb)
    display = color & 0xff000000
    for shift, channel in zip((0, 8, 16), rgb):
        display |= round(channel * 255 / peak) << shift
    return encode_tex(art, fmt="RGBA8", mip_count=1), display


def shield_phial_art(resources, decoder):
    effect = PIN_EFX.replace("20_0051", "50_0001")
    doc = document_data(read_efx(read_dump(RISE_PAK.parent, [effect])[effect], effect))
    sources = set()
    for group in doc["groups"]:
        for index in group["indices"]:
            attrs = {a["type"]: a["fields"] for a in doc["entries"][index]["attributes"]}
            if "TypeLightning3D" in attrs:
                sources.add(attrs["UVSequence"]["UVSPath"].lower() + ".7")
    path, = sources
    uvs = UvsFile()
    uvs.read(read_dump(RISE_PAK.parent, [path])[path], 7)
    frame = uvs.sequences[0].patterns[0]
    texture = uvs.textures[frame.texture_index].path.lower() + ".28"
    image = crop(unpack_astc(resources[texture], decoder), frame)
    mask = image.convert("RGB").convert("L")
    if not mask.getbbox():
        raise ValueError("Missing shield lightning pixels")
    bolt = mask.crop(mask.getbbox()).resize((26, 164), Image.Resampling.LANCZOS)
    # Fold the lightning strip into two converging filaments on GU's quad.
    result = Image.new("L", (256, 256))
    for angle, offset in ((-32, (44, 36)), (41, (88, 63))):
        stroke = bolt.rotate(angle, Image.Resampling.BICUBIC, expand=True)
        layer = Image.new("L", result.size)
        layer.paste(stroke, offset)
        result = ImageChops.lighter(result, layer)
    art = Image.new("RGBA", result.size, (255, 255, 255, 255))
    art.putalpha(result)
    return encode_tex(art, fmt="RGBA8", mip_count=1)


def build_weapon_mark_atlases(destination):
    host_cc = ROOT / ".tools/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    astc_source = ROOT / ".cache/gu-native/runtime/nvn/astc.c"
    resources = read_dump(RISE_PAK.parent, [PIN_EFX, *PIN_TEXTURES])
    destination.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=destination) as work:
        work = Path(work)
        library = work / "rise_astc.dll"
        memory = work / "memory.c"
        (work / "string.h").write_text(
            "#include <stddef.h>\nvoid *memcpy(void *, const void *, size_t);\n"
            "void *memset(void *, int, size_t);\n", encoding="ascii")
        memory.write_text(
            '#include "string.h"\n'
            "void *memcpy(void *dest, const void *src, size_t size) {\n"
            "    unsigned char *out = dest;\n    const unsigned char *in = src;\n"
            "    while (size--) *out++ = *in++;\n    return dest;\n}\n"
            "void *memset(void *dest, int value, size_t size) {\n"
            "    unsigned char *out = dest;\n"
            "    while (size--) *out++ = (unsigned char)value;\n    return dest;\n}\n", encoding="ascii")
        objects = []
        for source in (astc_source, memory):
            obj = work / (source.stem + ".obj")
            subprocess.run([str(host_cc), "--target=x86_64-pc-windows-msvc", "-O2", "-ffreestanding",
                            "-fno-stack-protector", "-c", "-I", str(work), str(source), "-o", str(obj)], check=True)
            objects.append(str(obj))
        subprocess.run([str(host_cc.with_name("ld.lld.exe")), "-flavor", "link", "/dll", "/noentry",
                        "/nodefaultlib", "/export:astc_decode_ldr", f"/out:{library}", *objects], check=True)
        handle = ctypes.CDLL(str(library.resolve()))
        decoder = handle.astc_decode_ldr
        decoder.argtypes = [ctypes.c_char_p, *[ctypes.c_uint32] * 4, ctypes.c_bool, ctypes.c_void_p]
        decoder.restype = None
        try:
            return pin_art(resources, decoder), shield_spark_art(decoder), shield_phial_art(resources, decoder)
        finally:
            _ctypes.FreeLibrary(handle._handle)
