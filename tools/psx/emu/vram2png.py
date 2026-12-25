#!/usr/bin/env python3
"""vram2png.py VRAM.bin OUT.png [x y w h]: a PCSX-Redux VRAM dump (16 bits a pixel, 1024 wide) as a PNG."""
import struct, sys, zlib
data = open(sys.argv[1], 'rb').read()
W = 1024; H = len(data) // 2 // W
x, y, w, h = (int(v) for v in sys.argv[3:7]) if len(sys.argv) > 6 else (0, 0, W, H)
rows = []
nonzero = 0
for r in range(y, y + h):
    px = struct.unpack_from('<%dH' % w, data, (r * W + x) * 2)
    row = bytearray([0])
    for p in px:
        if p & 0x7FFF: nonzero += 1
        row += bytes(((p & 31) * 255 // 31, ((p >> 5) & 31) * 255 // 31, ((p >> 10) & 31) * 255 // 31))
    rows.append(bytes(row))
def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(b''.join(rows), 6)) + chunk(b'IEND', b'')
open(sys.argv[2], 'wb').write(png)
print('%dx%d, %d of %d pixels not black' % (w, h, nonzero, w * h))
