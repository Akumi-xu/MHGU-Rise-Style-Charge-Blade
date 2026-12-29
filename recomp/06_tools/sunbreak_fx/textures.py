"""Switch EFX TEX.28, UV crop and scoped local ASTC decoder."""
from pathlib import Path
from contextlib import contextmanager
from tempfile import TemporaryDirectory
import ctypes
import _ctypes
import struct
import subprocess
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]

def crop(atlas, pattern):
    uv = pattern.left, pattern.top, pattern.right, pattern.bottom
    return atlas.crop(tuple(round(f * n) for f, n in zip(uv, atlas.size * 2)))


def unpack_effect_texture(data, decoder):
    magic, version, width, height, depth, _, fmt, layout = struct.unpack_from("<4sI4HII", data)
    if (magic, version, depth, layout) != (b"TEX\0", 28, 1, 1) or fmt not in (10, 28, 29, 0x40E, 0x40F):
        raise ValueError("Unexpected Switch effect texture format")
    offset, stored, padded = struct.unpack_from("<QII", data, 40)
    if not 0 < stored <= padded or offset + stored > len(data):
        raise ValueError("Incomplete Switch effect texture")
    raw = np.zeros(padded, np.uint8)
    raw[:stored] = np.frombuffer(data, np.uint8, stored, offset)
    rgba = fmt in (28, 29)
    block_width, block_height = (2, 1) if fmt == 10 else (4, 1) if rgba else (6, 6)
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
    if fmt == 10:
        # Packed RGBA16F, two pixels per 16-byte GOB unit.
        values = np.frombuffer(linear, '<f2').reshape(height, blocks_x*2, 4)[:, :width]
        if not np.isfinite(values).all():
            raise ValueError('Non-finite half float component')
        return Image.fromarray(np.rint(values.astype(np.float32).clip(0,1)*255).astype(np.uint8))
    if rgba:
        return Image.frombytes("RGBA", (blocks_x * 4, height), linear).crop((0, 0, width, height))
    out = ctypes.create_string_buffer(width * height * 4)
    decoder(linear, width, height, 6, 6, True, out)
    return Image.frombytes("RGBA", (width, height), out.raw)


@contextmanager
def astc_decoder(destination):
    host_cc = ROOT / ".tools/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    astc_source = ROOT / "05_reference/MHGURecomp/runtime/nvn/astc.c"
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
            yield decoder
        finally:
            _ctypes.FreeLibrary(handle._handle)
