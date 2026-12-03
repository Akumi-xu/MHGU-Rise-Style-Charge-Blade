#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""MHGU (MT Framework) .arc 重打包工具：只替换指定条目，其余原样拷贝。

用法：
    python arc_pack.py patch  in.arc  out.arc  <条目子串>  patch.bin
    python arc_pack.py roundtrip in.arc out.arc

格式见 arc_tool.py：0x0C 头 + 0x50/条 + zlib 数据区。
未改动的条目直接拷原始压缩字节，保证和原包一字节不差；只有目标条目会被
重新 zlib 压缩。
"""

import os
import struct
import sys
import zlib

HDR = 0x0C
ENT = 0x50
NAME = 0x40


def parse(path):
    d = open(path, 'rb').read()
    if d[:4] != b'ARC\0':
        raise SystemExit('不是 ARC: %r' % d[:4])
    ver, cnt = struct.unpack_from('<HH', d, 4)
    out = []
    for i in range(cnt):
        off = HDR + i * ENT
        name = d[off:off + NAME].split(b'\0')[0].decode('utf-8', 'replace')
        h, csize, sz, foff = struct.unpack_from('<4I', d, off + NAME)
        out.append({
            'name': name, 'hash': h, 'csize': csize,
            'dsize': sz & 0x3FFFFFFF, 'flags': sz & 0xC0000000,
            'blob': d[foff:foff + csize],
        })
    return ver, out


def write(path, ver, entries):
    cnt = len(entries)
    table_end = HDR + cnt * ENT
    start = (table_end + 0xFF) & ~0xFF
    out = bytearray(start)
    struct.pack_into('<4sHHI', out, 0, b'ARC\0', ver, cnt, 0)
    off = start
    body = bytearray()
    for i, e in enumerate(entries):
        nb = e['name'].encode('utf-8')
        if len(nb) >= NAME:
            raise SystemExit('名字太长: ' + e['name'])
        base = HDR + i * ENT
        out[base:base + NAME] = nb.ljust(NAME, b'\0')
        sz = e['dsize'] | e['flags']
        struct.pack_into('<4I', out, base + NAME, e['hash'], len(e['blob']), sz, off)
        body += e['blob']
        off += len(e['blob'])
    open(path, 'wb').write(bytes(out) + bytes(body))
    return len(out) + len(body)


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 1
    cmd = argv[1]
    if cmd == 'roundtrip':
        ver, entries = parse(argv[2])
        n = write(argv[3], ver, entries)
        print('roundtrip -> %s (%d 字节, %d 条)' % (argv[3], n, len(entries)))
        return 0
    if cmd == 'patch':
        if len(argv) < 6:
            print(__doc__)
            return 1
        src, dst, needle, newdata = argv[2], argv[3], argv[4], argv[5]
        ver, entries = parse(src)
        hit = None
        for e in entries:
            if needle in e['name']:
                hit = e
        if not hit:
            print('没找到条目: ' + needle)
            return 1
        data = zlib.decompress(hit['blob'])
        print('目标: %s  原始 %d -> 解压 %d' % (hit['name'], len(data), len(data)))
        patched = open(newdata, 'rb').read()
        hit['blob'] = zlib.compress(patched, 9)
        hit['dsize'] = len(patched)
        n = write(dst, ver, entries)
        print('已写出 %s (%d 字节)' % (dst, n))
        return 0
    print(__doc__)
    return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
