#!/usr/bin/env python3
"""Build models/fonts_t.txd (Turkish font) from your own GTA VC models/fonts.txd.

Turkish needs six letters the game font lacks: Ğ ğ Ş ş İ ı. This tool redraws
six Latin-1 glyph slots Turkish never uses (Ò ò È è Ì ì) with those letters,
composed from the font's own base letters plus a drawn breve / cedilla / dot.
utils/gxt/gxt.py --lang turkish writes the Turkish letters to the same slots.

Usage: make_turkish_font.py <path/to/fonts.txd> <out/fonts_t.txd> [--preview DIR]
No game data is shipped with reVC: point it at the fonts.txd of your own copy.
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import txdfont  # noqa: E402

# Game codes from CFont foreign_table for the reused Latin-1 slots (glyph index = code - 32).
SLOTS = [
    # (turkish letter, base letter, diacritic, game code of reused slot)
    ("Ğ", "G", "breve", 142),    # Ò
    ("ğ", "g", "breve", 165),    # ò
    ("Ş", "S", "cedilla", 134),  # È
    ("ş", "s", "cedilla", 157),  # è
    ("İ", "I", "dot", 138),      # Ì
    ("ı", "i", "dotless", 161),  # ì
]


def find_new_character(c):
    """Mirror of CFont::FindNewCharacter (glyph index in the heading half of font1)."""
    if 16 <= c <= 26: return c + 128
    if 8 <= c <= 9: return c + 86
    if c == 4: return c + 89
    if c == 7: return 206
    if c == 14: return 207
    if 33 <= c <= 58: return c + 122
    if 65 <= c <= 90: return c + 90
    if 96 <= c <= 118: return c + 85
    if 119 <= c <= 140: return c + 62
    if 141 <= c <= 142: return 204
    if c == 143: return 205
    if c == 1: return 208
    return c


class Cell:
    """Alpha (0..255) of one glyph cell, plus helpers."""

    def __init__(self, tex, idx):
        # CFont::PrintChar: 16 columns, 12.8 rows per texture (32x40 cells at 512x512)
        self.tex, self.idx = tex, idx
        self.w = tex.w // 16
        self.h = int(round(tex.h / 12.8))
        self.x0, self.y0 = (idx % 16) * self.w, int(round((idx // 16) * tex.h / 12.8))
        self.h = min(self.h, tex.h - self.y0)  # the 13th row is cut short
        self.a = [[tex.rgba[((self.y0 + y) * tex.w + self.x0 + x) * 4 + 3] for x in range(self.w)] for y in range(self.h)]

    def copy_from(self, other):
        self.a = [row[:] for row in other.a]

    def bbox(self, thr=64):
        ys = [y for y in range(self.h) if max(self.a[y]) > thr]
        xs = [x for x in range(self.w) if max(self.a[y][x] for y in range(self.h)) > thr]
        if not ys:
            return None
        return min(xs), min(ys), max(xs), max(ys)

    def components(self, thr=64):
        seen, comps = set(), []
        for y in range(self.h):
            for x in range(self.w):
                if self.a[y][x] > thr and (x, y) not in seen:
                    stack, comp = [(x, y)], []
                    seen.add((x, y))
                    while stack:
                        cx, cy = stack.pop()
                        comp.append((cx, cy))
                        for nx, ny in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                            if 0 <= nx < self.w and 0 <= ny < self.h and (nx, ny) not in seen and self.a[ny][nx] > thr:
                                seen.add((nx, ny))
                                stack.append((nx, ny))
                    comps.append(comp)
        return comps

    def stroke_width(self):
        runs = []
        for row in self.a:
            run = 0
            for v in row + [0]:
                if v > 128:
                    run += 1
                elif run:
                    runs.append(run)
                    run = 0
        runs.sort()
        return max(1.5, runs[len(runs) // 2] if runs else 2)

    def squash(self, top, bottom, new_top):
        """Scale rows top..bottom vertically into new_top..bottom (bottom anchored)."""
        old = [row[:] for row in self.a]
        for y in range(top, bottom + 1):
            self.a[y] = [0] * self.w
        h_old, h_new = bottom - top + 1, bottom - new_top + 1
        for y in range(new_top, bottom + 1):
            f = top + (y - new_top + 0.5) * h_old / h_new - 0.5
            y0 = int(math.floor(f))
            t = f - y0
            r0 = old[max(top, min(bottom, y0))]
            r1 = old[max(top, min(bottom, y0 + 1))]
            self.a[y] = [int(round(r0[x] * (1 - t) + r1[x] * t)) for x in range(self.w)]

    def draw(self, dist_fn, half_width):
        """Antialiased paint of a shape given by a distance function (4x4 supersampling)."""
        for y in range(self.h):
            for x in range(self.w):
                cov = 0
                for sy in range(4):
                    for sx in range(4):
                        if dist_fn(x + (sx + 0.5) / 4, y + (sy + 0.5) / 4) <= half_width:
                            cov += 1
                if cov:
                    self.a[y][x] = max(self.a[y][x], cov * 255 // 16)

    def store(self):
        t = self.tex
        for y in range(self.h):
            for x in range(self.w):
                q = ((self.y0 + y) * t.w + self.x0 + x) * 4
                al = self.a[y][x]
                t.rgba[q:q + 4] = bytes((255, 255, 255, al)) if al else bytes((0, 0, 0, 0))


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy or 1)))
    return math.hypot(px - (ax + t * dx), py - (ay + t * dy))


def poly_dist(points):
    def d(px, py):
        return min(seg_dist(px, py, *points[i], *points[i + 1]) for i in range(len(points) - 1))
    return d


def make_letter(tex, dst_idx, src_idx, mark, dot_src=None):
    src = Cell(tex, src_idx)
    box = src.bbox()
    if box is None:
        return False
    dst = Cell(tex, dst_idx)
    dst.copy_from(src)
    x0, y0, x1, y1 = box
    sw = src.stroke_width()
    cx = (x0 + x1) / 2
    gap = max(1, round(sw * 0.5))

    if mark == "dotless":
        comps = dst.components()
        if len(comps) > 1:
            main = max(comps, key=len)
            main_top = min(y for _, y in main)
            for comp in comps:
                if comp is not main and max(y for _, y in comp) < main_top:
                    for x, y in comp:
                        dst.a[y][x] = 0
            # also clear the antialiased fringe above the stem
            for y in range(0, main_top - 1):
                dst.a[y] = [0] * dst.w
        dst.store()
        return True

    if mark == "dot":
        comps = dst.components()
        if len(comps) > 1:
            main = max(comps, key=len)
            if any(max(y for _, y in c) < min(y for _, y in main) for c in comps if c is not main):
                dst.store()  # this font's I already carries a dot (e.g. the heading font)
                return True

    if mark in ("breve", "dot"):
        mark_h = max(3, round(sw * (1.6 if mark == "breve" else 1.2)))
        need_top = mark_h + gap + 1
        if y0 < need_top:  # not enough room above: squash the letter down
            dst.squash(y0, y1, need_top)
            y0 = need_top
        top = y0 - gap - mark_h
        if mark == "breve":
            w = max(4.0, (x1 - x0) * 0.5)
            pts = []
            for i in range(13):
                t = math.pi * i / 12
                pts.append((cx - w / 2 * math.cos(t), top + mark_h * 0.15 + (mark_h * 0.7) * math.sin(t)))
            dst.draw(poly_dist(pts), max(0.6, sw * 0.38))
        else:
            if dot_src is not None:
                # reuse the font's own dot (from 'i'), centred above the letter
                comps = dot_src.components()
                main = max(comps, key=len)
                mtop = min(y for _, y in main)
                dot = [p for c in comps if c is not main and max(y for _, y in c) < mtop for p in c]
                if dot:
                    dx0 = min(x for x, _ in dot); dx1 = max(x for x, _ in dot)
                    dy0 = min(y for _, y in dot); dy1 = max(y for _, y in dot)
                    ox = round(cx - (dx0 + dx1) / 2)
                    oy = top - dy0
                    for y in range(max(0, dy0 - 1), min(dot_src.h, dy1 + 2)):
                        for x in range(max(0, dx0 - 1), min(dot_src.w, dx1 + 2)):
                            tx, ty = x + ox, y + oy
                            if 0 <= tx < dst.w and 0 <= ty < dst.h:
                                dst.a[ty][tx] = max(dst.a[ty][tx], dot_src.a[y][x])
                    dst.store()
                    return True
            r = mark_h / 2
            dst.draw(lambda px, py: math.hypot(px - cx, py - (top + r)), r)
    elif mark == "cedilla":
        # small hook under the bottom of the letter
        base = y1 + 1
        room = dst.h - 1 - base
        h = max(2.5, min(sw * 1.5, room))
        hx = cx + sw * 0.2
        pts = [(hx, base - 0.5), (hx, base + h * 0.35), (hx + h * 0.45, base + h * 0.55),
               (hx + h * 0.4, base + h * 0.95), (hx - h * 0.45, base + h)]
        dst.draw(poly_dist(pts), max(0.55, sw * 0.26))
    dst.store()
    return True


def borrow_cedilla(tex, dst_idx, base_idx, c_idx, ccedilla_idx):
    """base letter + the tail of the font's own c with cedilla"""
    dst, base, ced = Cell(tex, dst_idx), Cell(tex, base_idx), Cell(tex, ccedilla_idx)
    cb, bb, eb = Cell(tex, c_idx).bbox(), base.bbox(), ced.bbox()
    dst.copy_from(base)
    # the letter may sit a few rows lower in the cell of the one with the tail
    tail = [x for x in range(ced.w) if max(ced.a[y][x] for y in range(cb[3] + 1, eb[3] + 1)) > 64]
    ox = round((bb[0] + bb[2]) / 2 - (tail[0] + tail[-1]) / 2)
    for y in range(cb[3] + 1, ced.h):
        for x in range(ced.w):
            if x >= tail[0] - 1 and x <= tail[-1] + 1 and 0 <= x + ox < dst.w and y + bb[3] - cb[3] < dst.h:
                q = y + bb[3] - cb[3]
                dst.a[q][x + ox] = max(dst.a[q][x + ox], ced.a[y][x])
    dst.store()


def heading_breve(tex, dst_idx, base_idx):
    """blocky like the heading font's other accents: six rows on top of the letter"""
    dst, base = Cell(tex, dst_idx), Cell(tex, base_idx)
    x0, y0, x1, _ = base.bbox()
    dst.copy_from(base)
    s = tex.w / 512
    left, right, top = x0 + round(1 * s), x1 - round(1 * s), max(0, y0 - round(6 * s))
    for y in range(top, y0 - round(1 * s)):
        r = (y - top) / s
        for x in range(left, right + 1):
            edge = min(x - left, right - x) / s
            if (edge < 5 if r < 2 else edge >= (0 if r < 4 else 2)):
                dst.a[y][x] = 255
    dst.store()


def build(src_path, out_path, preview_dir=None):
    _, textures = txdfont.read_txd(src_path)
    names = {t.name.lower(): t for t in textures}
    if "font1" not in names or "font2" not in names:
        sys.exit("%s does not look like GTA VC's fonts.txd (font1/font2 missing)" % src_path)
    for tex in textures:
        for letter, base, mark, code in SLOTS:
            dot_src = Cell(tex, ord("i") - 32) if mark == "dot" else None
            make_letter(tex, code - 32, ord(base) - 32, mark, dot_src)
        if tex.name.lower() == "font1":
            n = find_new_character
            g = {ch: ord(ch) - 32 for ch in "cCgGsS"}
            borrow_cedilla(tex, 125, g["s"], g["c"], 124)
            borrow_cedilla(tex, 102, g["S"], g["C"], 101)
            # heading font in the lower half of font1 (capitals only). Slot 181
            # because the last row is too low for a G (see CFont::FindNewCharacter).
            borrow_cedilla(tex, n(102), n(g["S"]), n(g["C"]), n(101))
            heading_breve(tex, 181, n(g["G"]))
            make_letter(tex, n(106), n(ord("I") - 32), "dot")
            # Its I has a dot. The dotless one gets a slot of its own (see
            # CFont::FindNewCharacter): as tall as the other capitals, the gap filled.
            src, dst = Cell(tex, find_new_character(ord("I") - 32)), Cell(tex, 192)
            _, top, _, bottom = src.bbox()
            full = src.a[(bottom + top) // 2]
            for y in range(dst.h):
                dst.a[y] = src.a[y][:] if y < src.h else [0] * dst.w
                if top < y < bottom and max(src.a[y]) < 250:
                    dst.a[y] = full[:]
                # the rows around the gap are half faded
                elif top < y < bottom and sum(src.a[y]) < 0.9 * sum(full):
                    dst.a[y] = full[:]
            dst.store()
    txdfont.write_txd(out_path, textures)
    if preview_dir:
        os.makedirs(preview_dir, exist_ok=True)
        for tex in textures:
            v = bytearray(tex.rgba)
            for i in range(0, len(v), 4):
                a = v[i + 3]
                v[i:i + 4] = bytes((v[i] * a // 255, v[i + 1] * a // 255, v[i + 2] * a // 255, 255))
            txdfont.write_png(os.path.join(preview_dir, tex.name + "_t.png"), tex.w, tex.h, v)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("fonts_txd")
    ap.add_argument("out_txd")
    ap.add_argument("--preview", metavar="DIR", help="also write PNG previews of the textures")
    a = ap.parse_args()
    build(a.fonts_txd, a.out_txd, a.preview)


if __name__ == "__main__":
    main()
