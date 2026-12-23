# The QR Code plugin (plugins/qr_code.py), as released: its encoder (checked against a known code),
# what it draws (outlines with no stroke, filled, held as one), and placing it by the selection.
import math, os

QR = os.path.join(os.path.dirname(__file__), "..", "..", "plugins", "qr_code.py")


def close(a, b, tol=1e-6):
    return abs(a - b) <= tol * max(1.0, abs(a), abs(b))


def newest():
    return max(s.generated, key=lambda f: f["id"])


def square_of(f):
    return sorted((round(l.p1.x, 6), round(l.p1.y, 6)) for l in f["items"]
                  if type(l).__name__ == "Line" and l.construction)


def healthy():
    r = s.solve()
    assert r.ok and not r.redundant and not r.conflicting, (r.redundant, r.conflicting)


# The encoder alone (the plugin's code up to its form).
source = open(QR, encoding="utf-8").read()
encoder = {}
exec(source[:source.index("def placed_by_selection")], encoder)
encode = encoder["encode"]
# Version 1-M "HELLO WORLD" isn't byte mode; this is: "Hello" in byte mode, level L, version 1.
# Its function patterns are fixed; check them, and the format bits read back for level L.
grid = encode("Hello", "L")
n = len(grid)
assert n == 21
finder = ["1111111", "1000001", "1011101", "1011101", "1011101", "1000001", "1111111"]
for cx, cy in ((0, 0), (n - 7, 0), (0, n - 7)):
    for y in range(7):
        assert "".join("1" if grid[cy + y][cx + x] else "0" for x in range(7)) == finder[y]
assert all(grid[6][x] == (x % 2 == 0) for x in range(8, n - 8))  # (timing)
assert grid[n - 8][8]  # (the dark module)
bits = 0
for i in range(15):  # (format bits, around the top-left finder: bit i)
    x, y = (8, i) if i < 6 else (8, 7) if i == 6 else (8, 8) if i == 7 else (7, 8) if i == 8 else (14 - i, 8)
    bits |= grid[y][x] << i
bits ^= 0x5412
assert bits >> 13 == 1, bin(bits)  # (level L)
# Bigger: the version grows with the text; every level fits.
assert len(encode("x" * 300, "L")) == 11 * 4 + 17
for level in "LMQH":
    assert len(encode("https://example.com", level)) >= 21

# Drawn: outlines (no stroke) filled, a construction square round it, one group, kept level.
doc.run_plugin(QR, values={"text": "https://example.com", "size": 30.0, "x": 10.0, "y": 5.0})
q = newest()
assert q["name"] == "QR Code"
assert square_of(q) == [(10.0, 5.0), (10.0, 35.0), (40.0, 5.0), (40.0, 35.0)], square_of(q)
outline = [l for l in q["items"] if type(l).__name__ == "Line" and not l.construction]
assert len(outline) > 100 and all(l.stroke and l.stroke["width"] == "none" for l in outline)
assert sum(1 for x in q["items"] if type(x).__name__ == "Fill") > 10
assert sum(1 for c in q["items"] if type(c).__name__ == "Constraint" and c.type == "group") == 1
healthy()
corner = outline[0].p1
was = corner.pos
s.drag([corner], 4, 6)
assert close(corner.x - was[0], 4) and close(corner.y - was[1], 6)
assert square_of(newest())[0] == (14.0, 11.0), square_of(newest())  # (all of it moved, level)

# Placed by a square selected at an angle: in it, turned with it; the square made construction.
a = math.radians(25)
corners = [(100 + 20 * (u * math.cos(a) - w * math.sin(a)), 20 * (u * math.sin(a) + w * math.cos(a)))
           for u, w in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
picked = s.polyline(corners, closed=True)
app.selection = picked
doc.run_plugin(QR, values={"text": "turned"})
t = newest()
assert square_of(t) == sorted((round(x, 6), round(y, 6)) for x, y in corners), square_of(t)
assert float(t["inputs"]["angle"]) == 25 and all(l.construction for l in picked)
healthy()
# Edited with something else selected: it stays where it is.
app.selection = [s.point(500, 500), s.point(600, 650)]
where = square_of(t)
doc.run_plugin(QR, values={"text": "turned, edited"}, replacing=t["id"])
assert square_of([f for f in s.generated if f["id"] == t["id"]][0]) == where

# By 2 corners: upright, the largest square between them, centred.
app.selection = [s.point(200, 0), s.point(240, 30)]
doc.run_plugin(QR, values={"text": "corners"})
assert square_of(newest()) == [(205.0, 0.0), (205.0, 30.0), (235.0, 0.0), (235.0, 30.0)], square_of(newest())

# 4 lines that aren't a square: refused.
app.selection = s.polyline([(300, 0), (340, 0), (340, 20), (300, 20)], closed=True)
count = len(s.generated)
try:
    doc.run_plugin(QR, values={"text": "no"})
    raise AssertionError("a rectangle was taken for a square")
except ValueError:
    pass
assert len(s.generated) == count
app.selection = []
healthy()
print("ok")
