#!/usr/bin/env python3
import struct
import sys
import zlib
def rgba(path):
    d = open(path, 'rb').read()
    assert d[:8] == b'\x89PNG\r\n\x1a\n', path
    p, idat, w = (8, b'', 0)
    while p < len(d):
        n, kind = struct.unpack('>I4s', d[p:p + 8])
        body = d[p + 8:p + 8 + n]
        if kind == b'IHDR':
            w, h, depth, ctype, _, _, lace = struct.unpack('>IIBBBBB', body)
            assert depth == 8 and ctype == 6 and (lace == 0), path + ': not 8-bit RGBA'
        elif kind == b'IDAT':
            idat += body
        p += 12 + n
    raw, out, prev, stride = (zlib.decompress(idat), bytearray(), bytearray(w * 4), w * 4)
    for y in range(h):
        f, row = (raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)]))
        for i in range(stride):
            a = row[i - 4] if i >= 4 else 0
            b, c = (prev[i], prev[i - 4] if i >= 4 else 0)
            if f == 1:
                row[i] = row[i] + a & 255
            elif f == 2:
                row[i] = row[i] + b & 255
            elif f == 3:
                row[i] = row[i] + (a + b) // 2 & 255
            elif f == 4:
                pa, pb, pc = (abs(b - c), abs(a - c), abs(a + b - 2 * c))
                row[i] = row[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c) & 255
        out += row
        prev = row
    return (w, h, out)
def main():
    o = bytearray()
    for path in sys.argv[2:]:
        w, h, px = rgba(path)
        o += struct.pack('>ii', w, h)
        for i in range(0, len(px), 4):
            o += bytes((px[i + 3], px[i], px[i + 1], px[i + 2]))
    open(sys.argv[1], 'wb').write(o)
if __name__ == '__main__':
    main()
