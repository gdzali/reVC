#!/usr/bin/env python3
"""Cross-platform GXT compiler for GTA Vice City text files (replaces gxt.exe).

Input format (UTF-8, as in utils/gxt/*.txt):
    [KEY]            entry in the MAIN table
    [KEY:TABLE]      entry in mission table TABLE
    text line        the entry's text (one line)
    { ... }          comment, ignored

Characters are encoded the way the game's font expects them: ASCII as-is,
Latin-1 letters through the font's foreign table (see CFont::character_code),
and, with --lang turkish, the Turkish letters G/g with breve, S/s with cedilla,
dotted I and dotless i are mapped onto glyph slots whose Latin-1 letters Turkish
does not use. Those slots are redrawn in models/fonts_t.txd (see make_turkish_font.py).

Usage: gxt.py [--lang turkish] input.txt output.gxt
"""
import argparse
import struct
import sys

# Mirror of foreign_table[] in src/renderer/Font.cpp (Latin-1 0x80..0xFF -> game code).
FOREIGN_TABLE = [
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 176, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 177, 0, 0, 0, 0, 0, 95, 0, 0, 0, 0, 175,
    128, 129, 130, 0, 131, 0, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141,
    0, 173, 142, 143, 144, 0, 145, 0, 0, 146, 147, 148, 149, 0, 0, 150,
    151, 152, 153, 0, 154, 0, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164,
    0, 174, 165, 166, 167, 0, 168, 0, 0, 169, 170, 171, 172, 0, 0, 0,
]

# Turkish letters missing from the EFIGS font, and the Latin-1 letter whose glyph
# slot each one takes over in fonts_t.txd. Keep in sync with make_turkish_font.py.
TURKISH_SLOTS = {
    "\u011e": "\u00d2",  # Ğ -> Ò (O-wide slot, fits G)
    "\u011f": "\u00f2",  # ğ -> ò
    "\u015e": "\u00c8",  # Ş -> È
    "\u015f": "\u00e8",  # ş -> è
    "\u0130": "\u00cc",  # İ -> Ì
    "\u0131": "\u00ec",  # ı -> ì
}


def encode_char(ch, lang, key):
    if lang == "turkish" and ch in TURKISH_SLOTS:
        ch = TURKISH_SLOTS[ch]
    if ch == "\u00a1":
        return ord("^")  # gxt.exe writes the inverted exclamation mark as '^'
    o = ord(ch)
    if o < 0x80:
        return o
    if o <= 0xFF and FOREIGN_TABLE[o - 0x80]:
        return FOREIGN_TABLE[o - 0x80]
    raise ValueError("[%s]: character %r (U+%04X) has no glyph in the game font" % (key, ch, o))


def parse(path):
    """Return {table: [(key, text), ...]} in file order; MAIN first."""
    tables = {"MAIN": []}
    key = last_key = None
    with open(path, encoding="utf-8-sig") as f:
        text = f.read()
    # Drop { comments }, which may span lines or follow a [KEY] on its line.
    out, depth = [], 0
    for ch in text:
        if ch == "{":
            depth += 1
        elif ch == "}" and depth:
            depth -= 1
        elif not depth:
            out.append(ch)
    for lineno, raw in enumerate("".join(out).split("\n"), 1):
        line = raw.rstrip("\r")
        if not line.strip():
            continue
        if line.startswith("[") and line.rstrip().endswith("]"):
            name = line.strip()[1:-1]
            table = "MAIN"
            if ":" in name:
                name, table = name.split(":", 1)
            key = (name, table)
            last_key = key
            continue
        if key is None:
            if last_key is not None and last_key[0] == "DUMMY":
                continue  # the DUMMY label's text runs over several lines
            raise ValueError("%s:%d: text without a [KEY]" % (path, lineno))
        name, table = key
        tables.setdefault(table, []).append((name, line))
        last_key, key = key, None
    # Like gxt.exe, the file's last label is not compiled: the source files end
    # with a [DUMMY] entry for that reason.
    if last_key is not None:
        name, table = last_key
        tables[table] = [e for e in tables[table] if e[0] != name]
    return tables


def build_table(entries, lang):
    data = bytearray()
    keys = []
    seen = set()
    for name, text in entries:
        if len(name) > 7:
            raise ValueError("key %s is longer than 7 characters" % name)
        if name in seen:
            continue
        seen.add(name)
        keys.append((name, len(data)))
        for ch in text:
            data += struct.pack("<H", encode_char(ch, lang, name))
        data += b"\0\0"
    keys.sort(key=lambda k: k[0].encode("ascii"))
    tkey = b"".join(struct.pack("<I8s", off, n.encode("ascii")) for n, off in keys)
    out = b"TKEY" + struct.pack("<I", len(tkey)) + tkey
    out += b"TDAT" + struct.pack("<I", len(data)) + bytes(data)
    return out


def build(tables, lang):
    names = ["MAIN"] + sorted(t for t in tables if t != "MAIN")
    tabl_size = 12 * len(names)
    blobs = []
    pos = 8 + tabl_size
    offsets = []
    for i, name in enumerate(names):
        blob = build_table(tables[name], lang)
        if name != "MAIN":
            blob = name.encode("ascii").ljust(8, b"\0") + blob
        offsets.append(pos)
        if i + 1 < len(names):
            blob += b"\0" * (-len(blob) % 4)
        blobs.append(blob)
        pos += len(blob)
    tabl = b"".join(struct.pack("<8sI", n.encode("ascii"), o) for n, o in zip(names, offsets))
    return b"TABL" + struct.pack("<I", tabl_size) + tabl + b"".join(blobs)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--lang", default="efigs", choices=["efigs", "turkish"])
    ap.add_argument("input")
    ap.add_argument("output")
    a = ap.parse_args()
    try:
        out = build(parse(a.input), a.lang)
    except ValueError as e:
        sys.exit("gxt.py: %s" % e)
    with open(a.output, "wb") as f:
        f.write(out)


if __name__ == "__main__":
    main()
