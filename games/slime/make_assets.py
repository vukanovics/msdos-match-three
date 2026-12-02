"""Generate the original indexed Slime Shift sprites and a DOS asset archive."""
import pathlib
import struct
import sys

COLORS = [
    "0B1021", "101A2D", "14243A", "1A2D46", "243B56", "365470",
    "62809A", "9DB1C4", "E5F1EF", "72E7CE", "DDB672", "F18D92",
    "080F19", "22273C", "F7DA9E", "A5C9E8",
]
RAMPS = [
    ("164B43", "248267", "44C884", "7BE7A4", "BAF8BD"),
    ("233F74", "2C6AA5", "4EA5D8", "83D1F5", "C5F1FF"),
    ("64263F", "A33B50", "D85864", "F5867F", "FFBDB0"),
    ("704623", "A9762E", "DCA649", "F7CB68", "FBE8A2"),
    ("483069", "754D9C", "A477CA", "C99EE5", "E9CFFD"),
    ("652E5F", "A34982", "DA6AA3", "F791C3", "FFC6DB"),
]
NAMES = ["MOSS", "DOZE", "EMBER", "ZEST", "WISP", "BUBBLE"]


def slime(kind, face, squat=False):
    cols = [0] * 576
    base = 16 + kind * 5

    def pixel(x, y, color):
        if 0 <= x < 24 and 0 <= y < 24:
            cols[y * 24 + x] = color

    height = [15, 12, 16, 15, 17, 14][kind] - (3 if squat else 0)
    wide = [10.3, 11.0, 9.7, 9.3, 9.0, 10.4][kind] + (0.8 if squat else 0)
    for y in range(23):
        for x in range(24):
            # A flat base, rounded belly, and a character-specific crown.
            center = 11.5 + (0.55 if kind == 4 else 0)
            crown = 19 - height
            if kind == 2:
                crown -= max(0, 3 - abs(x - 8))
            if kind == 3:
                crown -= max(0, 3 - abs(x - 13))
            if kind == 5:
                crown -= max(0, 3 - abs(x - 15))
            radius = ((x - center) / wide) ** 2
            if y < 13:
                radius += ((13 - y) / (13 - crown + 1)) ** 2
            elif y > 18:
                radius += ((y - 18) / 4) ** 2
            if y in (21, 22) and abs(x - 11.5) < 10:
                pixel(x, y, 12)
            if radius > 1 or y > 21:
                continue
            tone = 2
            if radius > .84 or y == 21:
                tone = 0
            elif radius > .69 or y >= 18:
                tone = 1
            elif y < 11 and x < 14:
                tone = 3
            if y in (7, 8, 9) and x in (7, 8) and tone == 3:
                tone = 4
            pixel(x, y, base + tone)

    look = -2 if face == 2 else 2 if face == 3 else 0
    eye_y = 13 + int(squat)
    for eye in (8 + look, 15 + look):
        if face == 1 or kind == 1:
            for dx in (-1, 0, 1):
                pixel(eye + dx, eye_y, 12)
        else:
            pixel(eye, eye_y - 1, 8)
            pixel(eye, eye_y, 12)
            pixel(eye, eye_y + 1, 12)
        if kind == 2 and face != 1:
            pixel(eye + (1 if eye < 12 else -1), eye_y - 2, 12)
    mouth = [(11, 16), (12, 16)]
    if kind in (0, 3):
        mouth += [(10, 15), (13, 15)]
    if kind == 5:
        mouth += [(11, 17), (12, 17)]
    for x, y in mouth:
        pixel(x + look, y + int(squat), 12)
    pixel(5 + look, 16 + int(squat), base + 3)
    pixel(18 + look, 16 + int(squat), base + 3)
    return cols


def bitmap(pattern, mapping):
    return [mapping.get(c, 0) for row in pattern for c in row]


def planar(pixels, w, h):
    assert len(pixels) == w * h
    return bytes(pixels[y * w + x] if x < w else 0
                 for p in range(4) for y in range(h)
                 for x in range(p, (w + 3) // 4 * 4, 4))


def main():
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    sprites = []
    for kind, name in enumerate(NAMES):
        for face, label in enumerate(("IDLE", "BLINK", "LEFT", "RIGHT", "DRAG")):
            sprites.append((name + "_" + label, 24, 24,
                            slime(kind, face, face == 4)))
    sprites.append(("CURSOR", 8, 10, bitmap([
        "x.......", "xx......", "xox.....", "xoox....", "xooox...",
        "xoooox..", "xooooox.", "xoxxxxx.", "xx.x....", "x..xx...",
    ], {"x": 12, "o": 8})))
    sprites.append(("LOCK", 8, 8, bitmap([
        "..xxxx..", "..x..x..", "..x..x..", ".xxxxxx.", ".xooxox.",
        ".xoooox.", ".xxxxxx.", "........",
    ], {"x": 12, "o": 14})))
    # Shared VGA palette. Index zero is transparent for sprites.
    colors = COLORS + [c for ramp in RAMPS for c in ramp]
    palette = bytes.fromhex("".join(colors)).ljust(768, b"\0")
    data = bytearray()
    entries = bytearray()
    offset = 774 + len(sprites) * 8
    ids = []
    for i, (name, width, height, pixels) in enumerate(sprites, 1):
        packed = planar(pixels, width, height)
        entries.extend(struct.pack("<HHHBB", i, offset + len(data), len(packed),
                                   width, height))
        data.extend(packed)
        ids.append(f"  ART_{name} = {i},")
    (out / "SLIME.DAT").write_bytes(b"SSP1" + struct.pack("<H", len(sprites))
                                   + palette + entries + data)
    (out / "art_ids.h").write_text("#ifndef SLIME_ART_IDS_H\n#define SLIME_ART_IDS_H\n"
                                    "enum {\n" + "\n".join(ids) + "\n};\n#endif\n")


if __name__ == "__main__":
    main()
