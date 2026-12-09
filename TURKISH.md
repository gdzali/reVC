# Turkish language support (Türkçe)

reVC can show **Turkish** in *Options > Language* when two files are in your game folder:

| File | Made from |
| --- | --- |
| `TEXT/turkish.gxt` | a Turkish text file, compiled with `utils/gxt/gxt.py --lang turkish` |
| `models/fonts_t.txd` | your own `models/fonts.txd`, via `utils/fonts/make_turkish_font.py` |

If either file is missing, the Turkish option does not show up.

## How it works

The game font has no glyphs for **Ğ ğ Ş ş İ ı**. Ç ç Ö ö Ü ü (and Â Î Û) are already in it.
`make_turkish_font.py` redraws six Latin-1 slots that Turkish never needs:

| Turkish | Reused slot |
| --- | --- |
| Ğ / ğ | Ò / ò |
| Ş / ş | È / è |
| İ / ı | Ì / ì |

The new glyphs are built from the font's own G, g, S, s, I and i, plus a drawn breve, cedilla or dot.
`gxt.py --lang turkish` writes those letters into the same slots, and the game measures them with the normal (EFIGS) font widths.

## Build the files

```bash
# 1. Font, from your own copy of the game
python3 utils/fonts/make_turkish_font.py "<GTA VC>/models/fonts.txd" "<GTA VC>/models/fonts_t.txd" --preview /tmp/fontprev

# 2. Text: utils/gxt/turkish.txt uses the same format as american.txt
python3 utils/gxt/gxt.py --lang turkish utils/gxt/turkish.txt "<GTA VC>/TEXT/turkish.gxt"
```

A `turkish.txt` needs every key from `american.txt`, since a missing key shows up empty in the game. Write it in plain UTF-8, using ğ ş ı İ directly.

`utils/gxt/gxt.py` replaces the Windows-only `gxt.exe`. It produces byte-identical output for the
five shipped languages (`utils/gxt/build.sh` rebuilds them).
