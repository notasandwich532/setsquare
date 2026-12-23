# s.trace: a reference image traced into geometry (lines, arcs, circles where they fit), in a new
# sublayer, unconstrained; part of it by area; by colour.
import os, struct, tempfile, zlib


def png(path, w, h, pixel):
    """A PNG of w x h, each pixel's (r, g, b) from pixel(x, y)."""
    rows = b"".join(b"\0" + bytes(c for x in range(w) for c in pixel(x, y)) for y in range(h))
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


# 120 x 80: a black square (10..50, 20..60), a blue disc (centre (85, 40), radius 20) on white.
def pixel(x, y):
    if 10 <= x < 50 and 20 <= y < 60:
        return (0, 0, 0)
    if (x + 0.5 - 85) ** 2 + (y + 0.5 - 40) ** 2 <= 20 ** 2:
        return (30, 60, 220)
    return (255, 255, 255)


path = os.path.join(tempfile.mkdtemp(), "shapes.png")
png(path, 120, 80, pixel)
im = s.image(path, at=(0, 0), width=12)  # (0.1 mm a pixel)

# Dark: the square only (the blue's brightness is over the threshold), four lines, filled.
r = s.trace(im, pick="dark", threshold=60)
assert (r["lines"], r["arcs"], r["circles"], r["splines"]) == (4, 0, 0, 0), r
assert r["sublayer"] == "Trace" and s.sublayer.name == "Trace", r
lines = [l for l in s.lines if l.sublayer.name == "Trace"]
assert len(lines) == 4
xs = sorted({round(p.x, 3) for l in lines for p in (l.p1, l.p2)})
ys = sorted({round(p.y, 3) for l in lines for p in (l.p1, l.p2)})
# (The pixels' edges at 0.1 mm, give or take where the brightness crosses the threshold between
# pixels: a quarter of one, with 60 of 255 and edges this sharp.)
want_x, want_y = [-5.0, -1.0], [-2.0, 2.0]
assert len(xs) == 2 and len(ys) == 2 and all(abs(a - b) < 0.03 for a, b in zip(xs + ys, want_x + want_y)), (xs, ys)
assert len(s.fills) == 1 and s.fills[0].color.lower() == "#000000", s.fills
assert s.solve().ok and not s.constraints

# By colour, only the right half: the disc, a circle.
r = s.trace(im, pick="color", color="#1e3cdc", closeness=40, area=((0.5, 4), (6, -4)), fill=False)
assert (r["circles"], r["lines"], r["arcs"], r["splines"]) == (1, 0, 0, 0), r
c = s.circles[-1]
assert abs(c.center.x - 2.5) < 0.05 and abs(c.center.y) < 0.05 and abs(c.radius - 2) < 0.1, (c.center.pos, c.radius)
assert r["sublayer"] == "Trace 2", r

try:
    s.trace(im, area=((100, 100), (110, 110)))
    raise AssertionError("an area off the image was taken")
except ValueError:
    pass

# Recorded as one s.trace(...) each (not their points and lines), and noted with their sublayers.
traces = [h for h in doc.history if h.startswith("s.trace(")]
assert len(traces) == 2, doc.history
assert not any(h.startswith(("p", "l", "a", "c", "sp")) and "= s." in h for h in doc.history), doc.history
assert 'pick="color"' in traces[1] and 'color="#1e3cdc"' in traces[1] and "area=(" in traces[1], traces[1]
info = s.sublayers[1].info
assert info["Made by"] == "Trace Image" and info["Image"] == "shapes.png", info
assert info["Trace"] == "Dark parts" and info["Threshold"] == "60", info
assert info["Made"] == "4 lines" and info["Command"] == traces[0], info
assert s.sublayers[2].info["Trace"] == "A colour: #1e3cdc" and "of 120 x 80 px" in s.sublayers[2].info["Area"], s.sublayers[2].info
assert s.sublayers[0].info == {}  # (drawn: nothing noted)

# Replayed, the history traces them again: the same geometry, noted the same.
made = (len(s.lines), len(s.circles), len(s.fills))
history = list(doc.history)
doc.new()
names = {"doc": doc, "s": s, "app": app}
for line in history:
    exec(line, names)
assert (len(s.lines), len(s.circles), len(s.fills)) == made, ((len(s.lines), len(s.circles), len(s.fills)), made)
assert s.sublayers[1].info == info

# Saved and opened: the notes kept.
saved = os.path.join(os.path.dirname(path), "traced.setsq")
doc.save(saved)
doc.open(saved)
assert s.sublayers[1].info == info
# Level lines (off unless asked): the square turned 1.5 degrees, traced within 2: its sides held
# horizontal and vertical (and made so); turned 10, none.
for turn, held in ((1.5, 4), (10, 0)):
    doc.new()
    tilted = s.image(path, at=(0, 0), width=12, angle=turn)
    r = s.trace(tilted, pick="dark", threshold=60, level=2)
    kinds = sorted(c.type for c in s.constraints)
    assert len(kinds) == held and (held == 0 or kinds == ["horizontal", "horizontal", "vertical", "vertical"]), (turn, kinds)
    assert s.solve().ok
    if held:
        for l in s.lines:
            assert abs(l.p1.x - l.p2.x) < 1e-9 or abs(l.p1.y - l.p2.y) < 1e-9, (l.p1.pos, l.p2.pos)
        assert s.sublayer.info["Levelled"].startswith("4 lines"), s.sublayer.info
    assert "level=2" in [h for h in doc.history if h.startswith("s.trace(")][0]
doc.new()
s.trace(s.image(path, at=(0, 0), width=12, angle=1.5), pick="dark", threshold=60)
assert not s.constraints  # (off by default)

print("ok")
