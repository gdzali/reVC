"""Minimal reader/writer for GTA VC PC font TXDs (D3D8 native textures, DXT3 or
32-bit raster). Pure Python, no dependencies. Used by make_turkish_font.py."""
import struct

RW_STRUCT, RW_EXTENSION, RW_TEXDICT, RW_TEXNATIVE = 0x1, 0x3, 0x16, 0x15


class Texture:
    def __init__(self, header, name, w, h, rgba, compression, raw_tail):
        self.header = header          # bytes of the struct up to (excluding) the data size field
        self.name = name
        self.w, self.h = w, h
        self.rgba = rgba              # bytearray w*h*4, RGBA
        self.compression = compression
        self.raw_tail = raw_tail      # bytes after the level data inside the struct


def _chunks(d, o, end):
    while o < end:
        t, s, v = struct.unpack_from("<III", d, o)
        yield t, s, v, o + 12
        o += 12 + s


def _rgb565(c):
    r, g, b = (c >> 11) & 31, (c >> 5) & 63, c & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def dxt3_decode(data, w, h):
    out = bytearray(w * h * 4)
    p = 0
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            alpha = struct.unpack_from("<Q", data, p)[0]
            c0, c1, bits = struct.unpack_from("<HHI", data, p + 8)
            p += 16
            a, b = _rgb565(c0), _rgb565(c1)
            pal = [a, b,
                   tuple((2 * x + y) // 3 for x, y in zip(a, b)),
                   tuple((x + 2 * y) // 3 for x, y in zip(a, b))]
            for i in range(16):
                px, py = bx + (i & 3), by + (i >> 2)
                col = pal[(bits >> (2 * i)) & 3]
                al = (alpha >> (4 * i)) & 15
                q = (py * w + px) * 4
                out[q:q + 4] = bytes((col[0], col[1], col[2], al * 17))
    return out


def _to565(c):
    return (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | (c[2] >> 3)


def dxt3_encode(rgba, w, h):
    out = bytearray()
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            px = []
            for i in range(16):
                q = ((by + (i >> 2)) * w + bx + (i & 3)) * 4
                px.append(rgba[q:q + 4])
            alpha = 0
            for i, p in enumerate(px):
                alpha |= ((p[3] * 15 + 127) // 255) << (4 * i)
            # Colour endpoints: brightest and darkest pixel (fonts are near-greyscale).
            lum = [p[0] * 3 + p[1] * 6 + p[2] for p in px]
            hi, lo = px[lum.index(max(lum))], px[lum.index(min(lum))]
            c0, c1 = _to565(hi), _to565(lo)
            if c0 < c1:
                c0, c1 = c1, c0
            a, b = _rgb565(c0), _rgb565(c1)
            pal = [a, b,
                   tuple((2 * x + y) // 3 for x, y in zip(a, b)),
                   tuple((x + 2 * y) // 3 for x, y in zip(a, b))]
            bits = 0
            if c0 != c1:
                for i, p in enumerate(px):
                    best = min(range(4), key=lambda k: sum((p[j] - pal[k][j]) ** 2 for j in range(3)))
                    bits |= best << (2 * i)
            out += struct.pack("<QHHI", alpha, c0, c1, bits)
    return bytes(out)


def read_txd(path):
    d = open(path, "rb").read()
    t, s, v = struct.unpack_from("<III", d, 0)
    if t != RW_TEXDICT:
        raise ValueError("%s is not a texture dictionary" % path)
    textures = []
    for t, s, v, body in _chunks(d, 12, 12 + s):
        if t != RW_TEXNATIVE:
            continue
        for t2, s2, v2, b2 in _chunks(d, body, body + s):
            if t2 != RW_STRUCT:
                continue
            plat = struct.unpack_from("<I", d, b2)[0]
            if plat != 8:
                raise ValueError("only D3D8 (PC) textures are supported, got platform %d" % plat)
            name = d[b2 + 8:b2 + 40].split(b"\0")[0].decode()
            rf, alpha, w, h, depth, levels, rtype, comp = struct.unpack_from("<IIHHBBBB", d, b2 + 72)
            o = b2 + 88
            if depth == 8:
                raise ValueError("palettised font textures are not supported")
            size = struct.unpack_from("<I", d, o)[0]
            data = d[o + 4:o + 4 + size]
            if comp == 3:
                rgba = dxt3_decode(data, w, h)
            elif comp == 0 and depth == 32:
                rgba = bytearray(len(data))
                rgba[0::4], rgba[1::4], rgba[2::4], rgba[3::4] = data[2::4], data[1::4], data[0::4], data[3::4]
            else:
                raise ValueError("unsupported texture format (compression %d, depth %d)" % (comp, depth))
            tail = d[o + 4 + size:b2 + s2]
            header = bytearray(d[b2:o])
            header[85] = 1  # we write a single mip level
            textures.append(Texture(bytes(header), name, w, h, rgba, comp, b""))
    return d, textures


def _chunk(t, payload, version):
    return struct.pack("<III", t, len(payload), version) + payload


def write_txd(path, textures, version=0x1003FFFF):
    parts = [_chunk(RW_STRUCT, struct.pack("<HH", len(textures), 0), version)]
    for tx in textures:
        if tx.compression == 3:
            data = dxt3_encode(tx.rgba, tx.w, tx.h)
        else:
            data = bytearray(len(tx.rgba))
            data[0::4], data[1::4], data[2::4], data[3::4] = tx.rgba[2::4], tx.rgba[1::4], tx.rgba[0::4], tx.rgba[3::4]
            data = bytes(data)
        st = tx.header + struct.pack("<I", len(data)) + data
        parts.append(_chunk(RW_TEXNATIVE, _chunk(RW_STRUCT, st, version) + _chunk(RW_EXTENSION, b"", version), version))
    parts.append(_chunk(RW_EXTENSION, b"", version))
    with open(path, "wb") as f:
        f.write(_chunk(RW_TEXDICT, b"".join(parts), version))


def write_png(path, w, h, rgba):
    """Dependency-free PNG writer (for previews)."""
    import zlib
    raw = b"".join(b"\0" + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)
