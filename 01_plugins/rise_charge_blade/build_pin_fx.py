"""Transcode the Sunbreak Firing Pin core and lightning for the GU hit effect."""
import _ctypes
import ctypes
from math import cos, sin
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image, ImageChops, ImageOps

from build_counter_bursts import MESH_VERSION, MeshFile, document_data, read_efx
from build_motions import ROOT, RISE_PAK
from build_scroll_hud import UvsFile, read_dump
from file_handlers.rsz.inspection import instance_records
from file_handlers.rsz.rsz_file import RszFile
from utils.type_registry import TypeRegistry

sys.path.insert(0, str(ROOT / "06_tools/appearance_studio/vendor"))
from texwrite import encode_tex

PIN_EFX = "vfx/editor/efd_pl/efd_c-axe/efd_0004_c-axe_20_0051.efx.2818730"
PIN_TEXTURES = ("vfx/mtu/tex_0004_cm_01_0100_alba.tex.28", "vfx/mtu/tex_0004_cm_07_2000_iam.tex.28")


def crop(atlas, pattern):
    uv = pattern.left, pattern.top, pattern.right, pattern.bottom
    return atlas.crop(tuple(round(f * n) for f, n in zip(uv, atlas.size * 2)))


def unpack_effect_texture(data, decoder):
    magic, version, width, height, depth, _, fmt, layout = struct.unpack_from("<4sI4HII", data)
    if (magic, version, depth, layout) != (b"TEX\0", 28, 1, 1) or fmt not in (28, 29, 0x40E, 0x40F):
        raise ValueError("Unexpected Switch effect texture format")
    offset, stored, padded = struct.unpack_from("<QII", data, 40)
    if not 0 < stored <= padded or offset + stored > len(data):
        raise ValueError("Incomplete Switch effect texture")
    raw = np.zeros(padded, np.uint8)
    raw[:stored] = np.frombuffer(data, np.uint8, stored, offset)
    rgba = fmt in (28, 29)
    block_width, block_height = (4, 1) if rgba else (6, 6)
    blocks_x = (width + block_width - 1) // block_width
    blocks_y = (height + block_height - 1) // block_height
    y, x = np.indices((blocks_y, blocks_x))
    group_x, group_y = 1 << data[33], 1 << (data[32] & 15)
    stride = group_x * 4
    region = y // (8 * group_y) * ((blocks_x + stride - 1) // stride) + x // stride
    gob = (region * group_x * group_y + x // 4 % group_x * group_y + y // 8 % group_y)
    within = ((x & 2) << 3) | ((x & 1) << 1) | ((y & 6) << 1) | (y & 1)
    offsets = (gob * 32 + within) * 16
    if offsets.max() + 16 > padded:
        raise ValueError("Switch effect texture blocks exceed mip")
    linear = raw[offsets[..., None] + np.arange(16)].tobytes()
    if rgba:
        return Image.frombytes("RGBA", (blocks_x * 4, height), linear).crop((0, 0, width, height))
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
        art = crop(unpack_effect_texture(resources[path], decoder), pattern).convert("RGB").convert("L")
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
        pixels = unpack_effect_texture(read_dump(RISE_PAK.parent, [texture])[texture], decoder)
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
    image = crop(unpack_effect_texture(resources[texture], decoder), frame)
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


def counter_charge_ring_art(decoder):
    effect = PIN_EFX.replace("20_0051", "40_0002")
    doc = document_data(read_efx(read_dump(RISE_PAK.parent, [effect])[effect], effect))
    group, = (group for group in doc["groups"] if group["name"] == "カウンターチャージ")
    ring, = (doc["entries"][i] for i in group["indices"] if doc["entries"][i]["name"] == "チャージ虹")
    attrs = {attr["type"]: attr["fields"] for attr in ring["attributes"]}
    source = attrs["UVSequence"]
    path = source["UVSPath"].lower() + ".7"
    uvs = UvsFile()
    uvs.read(read_dump(RISE_PAK.parent, [path])[path], 7)
    pattern = uvs.sequences[source["SequenceNo"][0]].patterns[source["PatternNo"][0]]
    texture = uvs.textures[pattern.texture_index].path.lower() + ".28"
    art = crop(unpack_effect_texture(read_dump(RISE_PAK.parent, [texture])[texture], decoder), pattern)
    art = art.resize((256, 256), Image.Resampling.LANCZOS)
    if not art.getchannel("A").getbbox():
        raise ValueError("The source Counter Peak Performance ring is empty")
    return encode_tex(art, fmt="RGBA8", mip_count=1), attrs["TypeBillboard3D"]["Color"]


# REasy names for the directly transferable layers of these player effects.
# The sizes fit the GU billboard's camera scale, in the order used by BodyCue.
SOURCE_BODY_LAYERS = (
    ("9900", "sign_light", "SWITCH_SIGN", 18.0),
    ("9900", "line2", "SWITCH_LINE", 24.0),
    ("9900", "core", "SWITCH_CORE", 20.0),
    ("0502", "待ち受け1", "AIKI_READY", 2.8),
    ("0502", "発動1", "AIKI_LINE", 72.0),
    ("0502", "発動2", "AIKI_CORE", 16.0),
    ("40_0000", "火花　中心5", "PHIAL_CASING_FLASH", 10.0),
    ("41_0000", "中心_赤1", "WEAPON_SPARK_FLASH", 8.0),
    ("20_0040", "インパクト0", "AIRDASH_PHIAL_RING", 2.8),
    ("20_0040", "インパクト1", "AIRDASH_PHIAL_FLASH", 2.2),
    ("20_0020", "榴弾_電気2", "PIN_PHIAL_BURST", 1.70),
    ("20_0000", "溜め_電気1", "AED_PHIAL_BUILDUP", 1.20),
    ("9130", "Emitter0", "CPP_CHARGE_HALO", 15.2),
    ("9130", "Emitter3", "CPP_CHARGE_FLASH", 4.6),
    ("20_0030", "榴弾_電気2", "SAED_IMPACT_ELECTRIC", 3.40),
    ("20_0000", "溜め_電気1", "AED_ELEMENT_BUILDUP", 1.20),
)

# The primary sprites are shared by 250:21x, 22x and 23x. The keys use
# GU weapon property 17, where Dragon is 4 and Ice is 5.
SOURCE_PHIAL_SPRITES = (
    (1, "属性_火1"),
    (2, "属性_水1"),
    (3, "属性_雷1"),
    (4, "属性_龍1"),
    (5, "属性_氷1"),
)


def source_player_effects():
    efx = {tag: f"vfx/editor/efd_cm/efd_0004_cm_00_{tag}.efx.2818730"
           for tag in dict.fromkeys(row[0] for row in SOURCE_BODY_LAYERS)}
    for tag in ("40_0000", "41_0000", "20_0040", "20_0030", "20_0020", "20_0000"):
        efx[tag] = PIN_EFX.replace("20_0051", tag)
    blobs = read_dump(RISE_PAK.parent, efx.values())
    return {tag: {row["name"]: {a["type"]: a["fields"] for a in row["attributes"]}
                  for row in document_data(read_efx(blobs[path], path))["entries"]}
            for tag, path in efx.items()}


def source_particle_pattern(src, decoder):
    path = src["UVSPath"].lower() + ".7"
    uvs = UvsFile()
    uvs.read(read_dump(RISE_PAK.parent, [path])[path], 7)
    pattern = uvs.sequences[src["SequenceNo"][0]].patterns[src["PatternNo"][0]]
    texture = uvs.textures[pattern.texture_index].path.lower() + ".28"
    raw = read_dump(RISE_PAK.parent, [texture])[texture]
    return crop(unpack_effect_texture(raw, decoder), pattern)


def source_elemental_phial_art(decoder):
    effects = [PIN_EFX.replace("20_0051", tag) for tag in ("20_0030", "20_0020", "20_0040", "20_0050")]
    raw = read_dump(RISE_PAK.parent, effects)
    entries, *shared = [
        {entry["name"]: {a["type"]: a["fields"] for a in entry["attributes"]}
         for entry in document_data(read_efx(raw[path], path))["entries"]}
        for path in effects
    ]
    core = entries["榴弾_コア"]
    mesh = core["TypeMesh"]
    if not mesh["MeshPath"].endswith("cm_01_2005.mesh"):
        raise ValueError("The impact phial core geometry changed")
    paths = [path.lower() + ".28" for path in mesh["texPaths"]]
    source = read_dump(RISE_PAK.parent, paths)
    base, noise = [
        unpack_effect_texture(source[path], decoder).getchannel("A") for path in paths
    ]
    # The source core is a half-meter-radius sphere. Project its front
    # hemisphere and sample the material masks in the original UV domain.
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, -axis)
    radius_squared = x * x + y * y
    z = np.sqrt(np.clip(1 - radius_squared, 0, 1))
    u = (.5 + np.arctan2(x, z) / (2 * np.pi)) % 1
    v = np.arccos(y) / np.pi
    base_alpha = np.asarray(base)[(v * base.height).astype(int), (u * base.width).astype(int)]
    noise_alpha = np.asarray(noise)[(v * noise.height).astype(int), (u * noise.width).astype(int)]
    mask = (np.maximum(base_alpha, noise_alpha) * z).astype(np.uint8)
    if not mask.any():
        raise ValueError("Empty primary impact phial sprite")
    rgba = Image.new("RGBA", (256, 256), (255, 255, 255, 0))
    rgba.putalpha(Image.fromarray(mask))
    life = core["Life"]
    impact = (encode_tex(rgba, fmt="RGBA8", mip_count=1), mesh["Color"],
              life["KeepFrame"][0], life["VanishFrame"][0])
    for element, name in SOURCE_PHIAL_SPRITES:
        attrs = entries[name]
        for group in shared:
            other = group[name]
            if any(attrs.get(kind) != other.get(kind) for kind in ("UVSequence", "Life", "TypeBillboard3D", "Distortion")) or (
                attrs["Spawn"]["EmitterDelayFrame"] != other["Spawn"]["EmitterDelayFrame"]
            ):
                raise ValueError(f"Phial variants require a separate source atlas or timing for {name}")
        sprite = attrs["TypeBillboard3D"]
        image = source_particle_pattern(attrs["UVSequence"], decoder)
        image.thumbnail((256, 256), Image.Resampling.LANCZOS)
        xy = ((256 - image.width) // 2, (256 - image.height) // 2)
        refraction = attrs.get("Distortion")
        canvas = Image.new("RGBA", (256, 256))
        if refraction:
            # Preserve the source displacement channels for the scene sampler.
            canvas.paste(image, xy)
        else:
            coverage = ImageChops.multiply(image.convert("L"), image.getchannel("A"))
            white = Image.new("RGBA", image.size, (255, 255, 255))
            white.putalpha(coverage)
            canvas.paste(white, xy)
        if not canvas.getchannel("A").getbbox():
            raise ValueError(f"Empty primary phial sprite {name}")
        color = sprite["Color"]
        rgb = [(color >> shift) & 255 for shift in (0, 8, 16)]
        if sprite["ColorRate"] > 1:
            rgb = [round(255 * (channel / max(rgb)) ** .5) for channel in rgb]
        tint = (color & 0xff000000) | sum(channel << shift for channel, shift in zip(rgb, (0, 8, 16)))
        life = attrs["Life"]
        delay = attrs["Spawn"]["EmitterDelayFrame"][0]
        yield (element, encode_tex(canvas, fmt="RGBA8", mip_count=1), tint,
               delay, life["AppearFrame"][0], life["KeepFrame"][0], life["VanishFrame"][0], refraction)
    texture, color, keep, fade = impact
    yield (0, texture, color, 0, 0, keep, fade, None)


def project_effect_mesh(shape, decoder, axes=(0, 1), wrap_uv=False):
    mesh_path = shape["MeshPath"].lower() + f".{MESH_VERSION}"
    texture_paths = [path.lower() + ".28" for path in shape["texPaths"]]
    source = read_dump(RISE_PAK.parent, [mesh_path, *texture_paths])
    mesh = MeshFile()
    mesh.read(source[mesh_path], file_version=MESH_VERSION)
    vertices = mesh.mesh_buffer
    points = np.asarray(vertices.positions).reshape(-1, 3)
    uv = np.asarray(vertices.uv0).reshape(-1, 2)
    alpha = np.asarray(vertices.colors).reshape(-1, 4)[:, 3] / 255
    textures = [unpack_effect_texture(source[path], decoder) for path in texture_paths]
    materials = [np.asarray(ImageChops.multiply(texture.getchannel("A"), texture.convert("L"))
                            if wrap_uv else texture.getchannel("A")) / 255 for texture in textures]

    projected = points[:, axes]
    if wrap_uv:
        # The pressure cone is offset down its axis in the source mesh.
        projected = projected - (np.min(projected, axis=0) + np.max(projected, axis=0)) * .5
    radius = np.max(np.abs(projected if wrap_uv else points))
    axis = (np.arange(256) + .5) / 128 * radius - radius
    x, y = np.meshgrid(axis, -axis)
    coverage = np.zeros(x.shape)
    for face in np.asarray(vertices.faces).reshape(-1, 3):
        start, across, up = projected[face]
        second, third = across - start, up - start
        determinant = second[0] * third[1] - second[1] * third[0]
        if abs(determinant) < 1e-8:
            continue
        dx, dy = x - start[0], y - start[1]
        b = (dx * third[1] - dy * third[0]) / determinant
        c = (second[0] * dy - second[1] * dx) / determinant
        a = 1 - b - c
        inside = (a >= 0) & (b >= 0) & (c >= 0)
        weights = np.stack([a[inside], b[inside], c[inside]], axis=1)
        tex = (weights @ uv[face]).T
        tex_u, tex_v = tex % 1 if wrap_uv else tex.clip(0, 1)
        mask = weights @ alpha[face]
        for material in materials:
            v = np.minimum((tex_v * material.shape[0]).astype(int), material.shape[0] - 1)
            u = np.minimum((tex_u * material.shape[1]).astype(int), material.shape[1] - 1)
            mask *= material[v, u]
        coverage[inside] = np.maximum(coverage[inside], mask)
    rgba = Image.new("RGBA", coverage.shape, (255, 255, 255, 0))
    rgba.putalpha(Image.fromarray(np.rint(255 * coverage).astype(np.uint8)))
    return rgba


def source_body_layer_colors():
    path = "vfx/provider/epv_pl/epv_c-axe/epvs_0004_c-axe_00_0000.pfb.17"
    doc = RszFile()
    doc.filepath = path
    doc.type_registry = TypeRegistry(str(ROOT / ".tools/reasy-8c35b7c/source/resources/data/dumps/rszmhrise.json"))
    doc.read(read_dump(RISE_PAK.parent, [path])[path], validate_type_registry=True)
    rows = {row["instance"]: {name: field["value"] for name, field in row["fields"].items()}
            for row in instance_records(doc, {})}
    colors = {}
    # These mesh emitters bind their primary tint directly to EPV's Color.
    # The large impact core uses Color separately in its rim material.
    bindings = (
        ("AED_PHIAL_BUILDUP", "20_0000", (200,)),
        ("AED_ELEMENT_BUILDUP", "20_0000", (201,)),
        ("PIN_PHIAL_BURST", "20_0020", (210, 220, 510)),
        ("SAED_IMPACT_ELECTRIC", "20_0030", (230,)),
    )
    for label, tag, effect_ids in bindings:
        effect_path = PIN_EFX.replace("20_0051", tag).removesuffix(".2818730")
        source_tints = []
        for effect_id in effect_ids:
            entry, = (row for row in rows.values() if row.get("ID") == effect_id and
                      row.get("v0") == [effect_path])
            color, = (rows[i]["Color"] for i in entry["ExternParameters"] if rows[i]["Name"] == "Color")
            source_tints.append(int.from_bytes(bytes(color[channel] for channel in "rgba"), "little"))
        if len(set(source_tints)) != 1:
            raise ValueError(f"Phial effects {effect_ids} need separate color resources")
        colors[label] = source_tints[0]
    return colors


def source_body_layer_art(decoder, documents):
    external_colors = source_body_layer_colors()
    for tag, name, label, scale in SOURCE_BODY_LAYERS:
        attrs = documents[tag][name]
        mesh = attrs.get("TypeMesh")
        art = project_effect_mesh(mesh, decoder) if mesh else source_particle_pattern(attrs["UVSequence"], decoder)
        # Preserve the native UV rectangle's aspect ratio on the square GU quad.
        fit = ImageOps.contain(art, (256, 256), Image.Resampling.LANCZOS)
        # The RE effect uses additive light. Transfer intensity into GU's
        # alpha-blended quad so the dark parts of the atlas stay transparent.
        coverage = ImageChops.multiply(fit.convert("L"), fit.getchannel("A"))
        coverage = coverage.point([round(255 * (value / 255) ** .72) for value in range(256)])
        rgba = Image.new("RGBA", (256, 256), (255, 255, 255, 0))
        mask = Image.new("L", rgba.size)
        mask.paste(coverage, ((256-fit.width)//2, (256-fit.height)//2))
        rgba.putalpha(mask)
        if not rgba.getchannel("A").getbbox():
            raise ValueError(f"Empty texture for {tag} {name}")
        sprite = mesh if mesh else attrs["TypeBillboard3D"]
        tint = sprite["Color"]
        # Convert the authored HDR tint to a bounded display color for GU.
        rgb = [(tint >> shift) & 255 for shift in (0, 8, 16)]
        if sprite["ColorRate"] > 1 and max(rgb):
            strongest = max(rgb)
            rgb = [round(255 * (channel / strongest) ** .5) for channel in rgb]
        tint = (tint & 0xff000000) | sum(channel << shift for channel, shift in zip(rgb, (0, 8, 16)))
        tint = external_colors.get(label, tint)
        life = attrs["Life"]
        delay = (40 if tag == "9900" else 0) + attrs["Spawn"]["EmitterDelayFrame"][0]
        rate = .9 if tag == "9130" else 1.
        yield (label, encode_tex(rgba, fmt="RGBA8", mip_count=1), tint, scale,
               round(delay / rate), *(round(life[key][0] / rate)
                                      for key in ("AppearFrame", "KeepFrame", "VanishFrame")))


def source_ribbon_art(decoder, attrs):
    pattern = source_particle_pattern(attrs["UVSequence"], decoder).resize((64, 64), Image.Resampling.LANCZOS)
    mask = ImageChops.multiply(pattern.convert("L"), pattern.getchannel("A"))
    pattern.putalpha(mask)
    return encode_tex(pattern, fmt="RGBA8", mip_count=1), attrs


def source_saw_ribbon(decoder):
    effect = PIN_EFX.replace("20_0051", "30_0000")
    raw = read_dump(RISE_PAK.parent, [effect])[effect]
    strand, = (entry for entry in document_data(read_efx(raw, effect))["entries"]
               if entry["name"] == "火花　固い用_タテ2")
    attrs = {a["type"]: a["fields"] for a in strand["attributes"]}
    return source_ribbon_art(decoder, attrs)


def steam_plume_layers():
    effect = PIN_EFX.replace("20_0051", "10_0000")
    raw = read_dump(RISE_PAK.parent, [effect])[effect]
    layers = {entry["name"]: {a["type"]: a["fields"] for a in entry["attributes"]}
              for entry in document_data(read_efx(raw, effect))["entries"]}
    cones = [layers[name] for name in ("10_1110", "10_1111", "10_1107", "10_1108", "10_1109")]
    if any(row["ParentOptions"]["BoneName"] != "_j004" or row["ParentOptions"]["ParticleUseLocal"] != 1
           for row in cones):
        raise ValueError("The source pressure jets changed")
    return cones, layers["ブラー"]


def write_source_steam_data(destination, cones=(), flash=None):
    centers = []
    life = (1, 25)
    flash_life = (1, 8)
    if cones:
        mesh_path, = {row["TypeMesh"]["MeshPath"] for row in cones}
        path = f"{mesh_path}.{MESH_VERSION}"
        mesh = MeshFile()
        mesh.read(read_dump(RISE_PAK.parent, [path])[path], file_version=MESH_VERSION)
        center_z = min(mesh.mesh_buffer.positions[2::3]) * .5 * 100.
        for layer in cones:
            transform, shape = layer["Transform3D"], layer["TypeMesh"]
            pitch, yaw, roll = transform["LocalRotation"]
            if transform["RotationOrder"] != 2 or roll != 0. or shape["FrontAxis"] != 2:
                raise ValueError("Changed pressure jet orientation")
            if layer["Life"]["KeepFrame"] != [life[0]] * 2 or layer["Life"]["VanishFrame"] != [life[1]] * 2:
                raise ValueError("Changed pressure jet life")
            # Center the GU sprite along the sampled cone's negative Z axis.
            reach = center_z * shape["ScaleZ"][0] * shape["ScaleMultiplier"][0]
            x, y, z = transform["LocalPosition"]
            centers.append((100*x + reach*sin(yaw)*cos(pitch),
                            100*y - reach*sin(pitch), 100*z + reach*cos(yaw)*cos(pitch)))
        if flash["ParentOptions"]["BoneName"] != "_j004" or flash["Life"]["KeepFrame"] != [flash_life[0]] * 2 or (
                flash["Life"]["VanishFrame"] != [flash_life[1]] * 2):
            raise ValueError("Changed pressure flash mount or life")
    rows = [f"    {{{', '.join(f'{n:.6f}f' for n in center)}}}," for center in centers] or ["    {0},"]
    destination.write_text("\n".join([
        "/* Source 50:100 plume centers and life, sampled from the local dump. */",
        f"enum {{ SOURCE_STEAM_JETS = {len(centers)}, SOURCE_STEAM_KEEP = {life[0]}, SOURCE_STEAM_FADE = {life[1]},",
        f"       SOURCE_STEAM_FLASH_KEEP = {flash_life[0]}, SOURCE_STEAM_FLASH_FADE = {flash_life[1]} }};",
        "static const float source_steam_centers[][3] = {", *rows, "};", "",
    ]), encoding="ascii")


def source_steam_texture(decoder, cones):
    shapes = [row["TypeMesh"] for row in cones]
    signatures = {(shape["MeshPath"], *shape["texPaths"]) for shape in shapes}
    if len(signatures) != 1:
        raise ValueError("The source pressure jets no longer share a mesh and material")
    rgba = project_effect_mesh(shapes[0], decoder, axes=(0, 2), wrap_uv=True)
    if not rgba.getchannel("A").getbbox():
        raise ValueError("Empty source pressure-jet projection")
    return encode_tex(rgba, fmt="RGBA8", mip_count=1)


def build_weapon_mark_atlases(destination, local_source_feedback=False):
    host_cc = ROOT / ".tools/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    astc_source = ROOT / "05_reference/MHGURecomp/runtime/nvn/astc.c"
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
            ring = counter_charge_ring_art(decoder) if local_source_feedback else None
            documents = source_player_effects() if local_source_feedback else {}
            body_layers = tuple(source_body_layer_art(decoder, documents)) if documents else ()
            ribbon = source_ribbon_art(decoder, documents["0502"]["待ち受け2"]) if documents else None
            phial_layers = tuple(source_elemental_phial_art(decoder)) if local_source_feedback else ()
            saw = source_saw_ribbon(decoder) if local_source_feedback else None
            cones, flash = steam_plume_layers() if local_source_feedback else ((), None)
            write_source_steam_data(destination / "source_steam_data.h", cones, flash)
            steam = source_steam_texture(decoder, cones) if local_source_feedback else None
            return (pin_art(resources, decoder), shield_spark_art(decoder), shield_phial_art(resources, decoder),
                    ring, body_layers, ribbon, phial_layers, saw, steam)
        finally:
            _ctypes.FreeLibrary(handle._handle)
