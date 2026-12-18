"""Read the Switch Sunbreak pad patterns and emit GU-compatible SDK waveforms."""
import struct

from build_weapon_audio import RISE_PAK, read_dump


LIST = "vibration/userdata/vibrationlistdata.user.2"
PATTERNS = {
    7: ("condensed", "d02_thump2"),
    10: ("guard_saw", "p10_simpledamped4"),
    14: ("charge_confirm", "t02_tap2"),  # substitute for the unparameterized Lv2 event
    15: ("airdash_burst", "b06_bump1"),
    19: ("discharge", "b08_boom1"),
    21: ("phial_burst", "b12_boom5"),
    25: ("windup", "b02_bu2"),
}


def vibration_list(data):
    # Switch CRC FA286D6C stores a resource string and priority per row.
    # The PC-only curve and loop fields are absent from this layout.
    rsz, = struct.unpack_from("<Q", data, 32)
    if data[:4] != b"USR\0" or data[rsz:rsz+8] != b"RSZ\0\x10\0\0\0":
        raise ValueError("Unexpected Rise vibration list header")
    objects, instances = struct.unpack_from("<2I", data, rsz + 8)
    info, payload = struct.unpack_from("<QQ", data, rsz + 24)
    if (objects, instances) != (1, 39):
        raise ValueError("Unexpected Rise vibration list size")
    cursor = rsz + payload
    names = []
    for i in range(1, instances - 1):
        if struct.unpack_from("<2I", data, rsz + info + 8*i) != (0x5030c944, 0xfa286d6c):
            raise ValueError("Unexpected Switch vibration row type")
        length, = struct.unpack_from("<I", data, cursor)
        cursor += 4
        name = data[cursor:cursor+2*length].decode("utf-16le").rstrip("\0").lower()
        cursor = (cursor + 2*length + 3) & ~3
        priority, = struct.unpack_from("<I", data, cursor)
        if priority not in (1, 2):
            raise ValueError("Unexpected Switch vibration priority")
        cursor += 4
        names.append(name)
    refs = struct.unpack_from("<38I", data, cursor)
    if refs != (37, *range(1, 38)):
        raise ValueError("Switch vibration list references changed")
    return names


def write_rumble_data(output, patterns=PATTERNS):
    names = {ident: f"vibration/assets/{asset}.hapvib" for ident, (_, asset) in patterns.items()}
    ext = ".1807190270"
    resources = read_dump(RISE_PAK.parent, (LIST, *(name + ext for name in names.values())))
    mapped = vibration_list(resources[LIST])
    lines = ["/* Switch Sunbreak HID waves in the SDK layout used by GU. */"]
    for ident, (symbol, _) in patterns.items():
        name = names[ident]
        if mapped[ident] != name:
            raise ValueError(f"Switch PadVibration {ident} no longer points to {name}")
        data = resources[name + ext]
        magic, version, flags, size = struct.unpack_from("<4s3I", data)
        body = data[16:16+size]
        head, kind, rate, length = struct.unpack_from("<I2HI", body)
        if ((magic, version, flags) != (b"VIB\0", 1, 0) or len(data) != 32 + size or
                struct.unpack_from("<4f", data, 16+size) != (1., 1., 1., 1.) or
                (head, kind, rate, length) != (4, 3, 200, len(body) - 12) or not length or length % 4):
            raise ValueError(f"Unexpected Switch haptic wave {name}")
        words = [f"0x{word:08x}u" for word, in struct.iter_unpack("<I", body)]
        lines.append(f"static const uint32_t rumble_{symbol}[] = {{ /* {ident}, {length // 4 * 5} ms */")
        lines.extend("    " + ", ".join(words[i:i+8]) + "," for i in range(0, len(words), 8))
        lines.append("};")
        print(f"PadVibration {ident}: {name}, {length // 4 * 5} ms, priority 2")
    output.write_text("\n".join(lines) + "\n", encoding="ascii")
