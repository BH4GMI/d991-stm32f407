import pathlib

from PIL import ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[1]
SIZE = 14
f = ImageFont.truetype(str(ROOT / "third_party" / "fonts" / "vonwaon" / "VonwaonBitmap-12px.ttf"), SIZE)
KEEP = {'+', '-', '=', '\u00d7', '\u00f7'}  # hand-drawn midline signs stay

def probe(ch):
    m = f.getmask(ch, mode="1")
    b = f.getbbox(ch)
    xs = [x for x in range(m.size[0]) for y in range(m.size[1]) if m.getpixel((x, y))]
    ys = [b[1] + y for x in range(m.size[0]) for y in range(m.size[1]) if m.getpixel((x, y))]
    if not xs:
        return None
    return m, min(xs), max(xs), min(ys), max(ys)

# The digits sit on the baseline, so their common ink bottom marks it.
baseline = max(probe(str(d))[4] for d in range(10))
print("baseline em row:", baseline)

entries = []
for cp in range(0x21, 0x7f):
    ch = chr(cp)
    if ch in KEEP:
        continue
    p = probe(ch)
    if p is None:
        continue
    m, x0, x1, y0, y1 = p
    w = x1 - x0 + 1
    h = y1 - y0 + 1
    depth = y1 - baseline          # rows below the baseline (descenders)
    adv = int(round(f.getlength(ch)))
    top_em = f.getbbox(ch)[1]
    rows = []
    for my in range(m.size[1]):
        em = top_em + my
        if em < y0 or em > y1:
            continue
        v = 0
        for cx in range(w):
            if m.getpixel((x0 + cx, my)):
                v |= 1 << (w - 1 - cx)
        rows.append(v)
    entries.append((cp, w, adv, h, depth, rows))

for cp, w, adv, h, depth, rows in entries:
    if chr(cp) in '01xg(':
        print(chr(cp), 'w', w, 'adv', adv, 'h', h, 'depth', depth)

out = []
for cp, w, adv, h, depth, rows in entries:
    hexes = ', '.join('0x%02x' % v for v in rows)
    ch = chr(cp)
    label = "'%s'" % (ch if ch not in "\\'" else '\\' + ch)
    out.append("    /* %s U+%04X */ {0x%02x, 0x%02x, 0x%02x, 0x%02x, %du, %du, %d, {%s}}," % (label, cp, w, adv, h, depth if depth >= 0 else 0, w, adv, depth, hexes))
OUT_DIR = ROOT / "tmp"
OUT_DIR.mkdir(exist_ok=True)
(OUT_DIR / "vonwaon_table.inc").write_text('\n'.join(out), encoding="utf-8")
print('entries', len(entries))
