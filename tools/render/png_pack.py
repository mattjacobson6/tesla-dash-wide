"""Recompress the renderer's stored-deflate PNGs (no third-party libraries). Usage: png_pack.py DIR"""
import struct, sys, zlib, pathlib

def chunks(b):
    i = 8
    while i < len(b):
        n, t = struct.unpack(">I4s", b[i:i + 8])
        yield t, b[i + 8:i + 8 + n]
        i += 12 + n

def pack(p):
    b = p.read_bytes()
    out, idat = [b[:8]], b""
    for t, d in chunks(b):
        if t == b"IDAT":
            idat += d
            continue
        if t == b"IEND":
            d2 = zlib.compress(zlib.decompress(idat), 9)
            out.append(struct.pack(">I", len(d2)) + b"IDAT" + d2 + struct.pack(">I", zlib.crc32(b"IDAT" + d2)))
        out.append(struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d)))
    p.write_bytes(b"".join(out))

for f in pathlib.Path(sys.argv[1]).glob("*.png"):
    pack(f)
