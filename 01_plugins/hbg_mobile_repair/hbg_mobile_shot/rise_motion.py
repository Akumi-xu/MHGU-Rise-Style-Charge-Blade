"""Bounded reader for this Rise MOTLIST528 / MOT495 build.

Format references and pinned revisions are recorded in research/format_sources.json.
No unknown compression is silently replaced with an identity pose.
"""
from bisect import bisect_right
import math
import struct


def read(data, fmt, offset):
    size = struct.calcsize("<" + fmt)
    if offset < 0 or offset + size > len(data):
        raise ValueError(("out of bounds", offset, size, len(data)))
    return struct.unpack_from("<" + fmt, data, offset)


def wide(data, offset):
    if not 0 <= offset < len(data):
        raise ValueError(("string pointer", offset))
    for end in range(offset, min(len(data) - 1, offset + 8192), 2):
        if data[end:end + 2] == bytes(2):
            return data[offset:end].decode("utf-16le")
    raise ValueError(("unterminated string", offset))


def qnorm(q):
    length = math.sqrt(sum(x * x for x in q))
    if not 0.9 < length < 1.1:
        raise ValueError(("invalid quaternion", q, length))
    return tuple(x / length for x in q)


def qmul(a, b):
    x,y,z,w = a; X,Y,Z,W = b
    return (w*X+x*W+y*Z-z*Y, w*Y-x*Z+y*W+z*X, w*Z+x*Y-y*X+z*W, w*W-x*X-y*Y-z*Z)


def qrotate(q, v):
    return qmul(qmul(q, (*v, 0)), (-q[0], -q[1], -q[2], q[3]))[:3]


def qslerp(a, b, t):
    dot = sum(x * y for x, y in zip(a, b))
    if dot < 0:
        b = tuple(-x for x in b); dot = -dot
    if dot > 0.9995:
        return qnorm(tuple(x + (y - x) * t for x, y in zip(a, b)))
    angle = math.acos(min(1, dot))
    wa, wb = math.sin((1 - t) * angle) / math.sin(angle), math.sin(t * angle) / math.sin(angle)
    return qnorm(tuple(wa * x + wb * y for x, y in zip(a, b)))


def packed(raw, bits):
    mask = (1 << bits) - 1
    return tuple(((raw >> (bits * i)) & mask) / mask for i in range(3))


def decode_value(data, offset, compression, rotation, u):
    def get(fmt):
        return read(data, fmt, offset)
    if compression == 0:
        return get("4f" if rotation else "3f"), 16 if rotation else 12
    if compression in (0xb0000, 0xc0000) and rotation:
        v, size = get("3f"), 12
    elif compression in (0x41000, 0x42000, 0x43000):
        axis = (compression - 0x41000) // 0x1000
        v = [0.0] * 3 if rotation else list(u[:3])
        v[axis] = get("f")[0]; size = 4
    elif compression in (0x21000, 0x22000, 0x23000):
        axis = (compression - 0x21000) // 0x1000
        v = [0.0] * 3 if rotation else list(u[1:4])
        v[axis] = u[0] * get("H")[0] / 65535 + (u[1] if rotation else u[axis + 1])
        size = 2
    elif not rotation and compression == 0x44000:
        v, size = get("f") * 3, 4
    elif not rotation and compression == 0x24000:
        v, size = (u[0] * get("H")[0] / 65535 + u[1],) * 3, 2
    else:
        if compression == 0x20000:
            f, size = packed(get("H")[0], 5), 2
        elif compression == 0x30000 and rotation:
            f, size = tuple(v / 255 for v in get("3B")), 3
        elif compression == 0x40000:
            f, size = packed(get("I")[0], 10), 4
        elif compression == 0x50000 and rotation:
            raw = data[offset:offset + 5]
            if len(raw) != 5: raise ValueError("truncated quaternion")
            f, size = packed(int.from_bytes(raw, "big"), 13), 5
        elif compression == 0x60000 and rotation:
            f, size = tuple(v / 65535 for v in get("3H")), 6
        elif compression == 0x70000 and rotation:
            # MOT495 packs three unsigned 18-bit quaternion components in 7 bytes.
            raw = data[offset:offset + 7]
            if len(raw) != 7: raise ValueError("truncated quaternion")
            f, size = packed(int.from_bytes(raw, "big"), 18), 7
        elif compression == 0x80000:
            f, size = packed(get("Q")[0], 21), 8
        else:
            raise ValueError(("unsupported compression", hex(compression), rotation))
        v = tuple(u[i] * f[i] + u[i + (4 if rotation else 3)] for i in range(3))
    if rotation:
        w2 = 1 - sum(x * x for x in v)
        if w2 < -0.001: raise ValueError(("invalid quaternion xyz", v))
        v = (*v, math.sqrt(max(0, w2)))
    return tuple(v), size


class Curve:
    def __init__(self, data, base, offset, rotation):
        flags, count, fi, fd, up = read(data, "5I", base + offset)
        if not 0 < count < 10000: raise ValueError(("key count", count))
        if flags >> 20 not in (2, 4, 5): raise ValueError(("key format", hex(flags)))
        fmt = {2: "B", 4: "H", 5: "I"}[flags >> 20]
        self.times = read(data, str(count) + fmt, base + fi) if fi else (0,) * count
        if any(a >= b for a, b in zip(self.times, self.times[1:])):
            raise ValueError(("non-increasing keys", self.times))
        u = read(data, "8f", base + up) if up else (0,) * 8
        pos = base + fd
        self.values, self.rotation = [], rotation
        for _ in range(count):
            value, size = decode_value(data, pos, flags & 0xff000, rotation, u)
            if not all(math.isfinite(v) for v in value): raise ValueError("non-finite key")
            self.values.append(qnorm(value) if rotation else value)
            pos += size

    def sample(self, frame):
        i = bisect_right(self.times, frame) - 1
        if i < 0: return self.values[0]
        if i >= len(self.times) - 1: return self.values[-1]
        t = (frame - self.times[i]) / (self.times[i + 1] - self.times[i])
        a, b = self.values[i:i + 2]
        return qslerp(a, b, t) if self.rotation else tuple(x + (y - x) * t for x, y in zip(a, b))


class MotionList:
    def __init__(self, data):
        if read(data, "I", 0)[0] != 528 or data[4:8] != b"mlst":
            raise ValueError("expected MOTLIST528")
        ptr, ids = read(data, "QQ", 16)
        count = read(data, "I", 48)[0]
        if not 0 < count < 10000: raise ValueError(("motion count", count))
        self.data, self.motions, self.bones = data, {}, []
        for i in range(count):
            offset = read(data, "Q", ptr + 8 * i)[0]
            mid = read(data, "H", ids + 72 * i + 8)[0]
            if not offset: continue
            if data[offset + 4:offset + 8] != b"mot ": continue
            if read(data, "I", offset)[0] != 495: raise ValueError("expected MOT495")
            assert mid not in self.motions
            self.motions[mid] = dict(offset=offset, name=wide(data, offset + read(data, "Q", offset + 88)[0]),
                                     frames=read(data, "f", offset + 96)[0], fps=read(data, "H", offset + 120)[0])
            if not self.bones:
                bh = offset + read(data, "Q", offset + 16)[0]
                bp, nb = read(data, "QQ", bh)
                assert nb == read(data, "H", offset + 112)[0] and nb < 1000
                for j in range(nb):
                    b = offset + bp + 80 * j
                    no, parent = read(data, "QQ", b)
                    pi = (parent - bp) // 80 if parent else -1
                    assert -1 <= pi < j
                    self.bones.append(dict(name=wide(data, offset + no), parent=pi,
                                           pos=read(data, "3f", b + 32), quat=read(data, "4f", b + 48),
                                           hash=read(data, "I", b + 68)[0]))
        assert self.motions and self.bones

    def curves(self, mid, names, *, kinds=(0, 1, 2), allow_scale=False):
        data = self.data; base = self.motions[mid]["offset"]
        bones = self.skeleton(mid)
        by_hash = {b["hash"]: b for b in bones}
        bp = read(data, "Q", base + 24)[0]; count = read(data, "H", base + 114)[0]
        out = {}
        for j in range(count):
            bi, flags, bhash, offset = read(data, "HHII", base + bp + 12 * j)
            assert bi < len(bones) and bhash in by_hash
            name = by_hash[bhash]["name"]
            for kind in range(3):
                if flags & (1 << kind):
                    if name in names and kind in kinds:
                        if kind == 2 and not allow_scale: raise ValueError("scaled mapped bone requires review")
                        out[name, kind] = Curve(data, base, offset, kind == 1)
                    offset += 20
        return out

    def skeleton(self, mid):
        data = self.data; base = self.motions[mid]["offset"]
        bh = base + read(data, "Q", base + 16)[0]
        bp, count = read(data, "QQ", bh)
        if count != read(data, "H", base + 112)[0]:
            return self.bones
        assert count < 1000
        bones = []
        for i in range(count):
            off = base + bp + 80 * i
            no, parent = read(data, "QQ", off)
            pi = (parent - bp) // 80 if parent else -1
            assert -1 <= pi < i
            bones.append(dict(name=wide(data, base + no), parent=pi, pos=read(data, "3f", off + 32),
                              quat=read(data, "4f", off + 48), hash=read(data, "I", off + 68)[0]))
        return bones
