# Involutes of circles: made, solved (their ends kept on them), dimensioned, constrained, trimmed,
# mirrored, saved and exported.
import math, os, tempfile
from math import isclose


def healthy(label):
    """Solves with nothing redundant, and every point that isn't fixed (or placed along an offset)
    still drags."""
    r = s.solve()
    assert r.ok and not r.redundant and not r.conflicting, (label, r.redundant, r.conflicting)
    placed = {p.id for sp in s.splines for p in sp.points[1:-1]}
    for p in s.points:
        if p.fixed or p.id in placed:
            continue
        x0, y0 = p.pos
        s.drag([p], 0.3, 0.2)
        assert p.pos != (x0, y0), (label, "stuck", p)


def on_it(iv, p, tol=1e-6):
    """p is on the involute: at its distance from the centre, its angle is as far round as unwound."""
    c, b = iv.center, iv.base
    r = math.hypot(b.x - c.x, b.y - c.y)
    d = math.hypot(p.x - c.x, p.y - c.y)
    u = math.sqrt(max(0.0, d * d / (r * r) - 1))
    turn = (u - math.atan(u)) * (-1 if iv.clockwise else 1)
    want = math.atan2(b.y - c.y, b.x - c.x) + turn
    got = math.atan2(p.y - c.y, p.x - c.x)
    return abs(math.remainder(got - want, 2 * math.pi)) * d < tol


# Made: unwound counter-clockwise from (10, 0) out to 15 from the centre.
iv = s.involute((0, 0), (10, 0), 15)
u = math.sqrt(15 ** 2 / 10 ** 2 - 1)
assert isclose(iv.end.x, 10 * (math.cos(u) + u * math.sin(u)), abs_tol=1e-9)
assert isclose(iv.end.y, 10 * (math.sin(u) - u * math.cos(u)), abs_tol=1e-9)
assert iv.base_radius == 10 and not iv.clockwise and iv.start == iv.base
assert s.solve().dof == 5, s.solve().dof  # centre 2, base point 2, end 1 (along it)
s.drag([iv.end], 3, 1)
assert on_it(iv, iv.end), iv.end
s.drag([iv.base], 0, 2)  # turning it (and its circle growing)
assert on_it(iv, iv.end), iv.end
healthy("involute")

# Its base radius as a dimension; a point kept on it; a line touching it.
doc.new()
iv = s.involute((0, 0), (10, 0), 40)
iv.center.fixed = True
s.radius(iv, value=12)
assert isclose(iv.base_radius, 12)
assert on_it(iv, iv.end)
p = s.point(20, 10)
s.coincident(p, iv)
assert on_it(iv, p), p
healthy("dimensioned")

doc.new()
iv = s.involute((0, 0), (10, 0), 40)
iv.center.fixed = True
iv.base.fixed = True
l = s.line((-40, 30), (-10, 30))
s.horizontal(l)
s.tangent(l, iv)
# (it's level, facing back across the centre, a half turn unwound: there it's r pi up)
assert isclose(l.p1.y, 10 * math.pi, rel_tol=1e-6), l.p1.y
healthy("tangent")

# Spirals: how far it's unwound (degrees, any number of turns) and the spacing of its turns, as
# dimensions. Setting either keeps the other: the end goes round the same curve; the circle
# changes size, unwound as far.
doc.new()
iv = s.involute((0, 0), (10, 0), 40)
unwound = s.angle(iv)
assert isclose(unwound.value, math.degrees(math.sqrt(40 ** 2 / 100 - 1)), rel_tol=1e-9)
unwound.value = 720
assert isclose(iv.base_radius, 10) and isclose(math.hypot(iv.end.x, iv.end.y), 10 * math.sqrt(1 + (4 * math.pi) ** 2))
assert on_it(iv, iv.end)
spacing = s.distance(iv)
assert isclose(spacing.value, 20 * math.pi)
spacing.value = 30
assert isclose(iv.base_radius, 30 / (2 * math.pi)) and isclose(unwound.value, 720)
assert isclose(math.hypot(iv.end.x, iv.end.y), iv.base_radius * math.sqrt(1 + (4 * math.pi) ** 2))
s.parameter("turns", 3)
unwound.value = "turns * 360"
assert isclose(math.hypot(iv.end.x, iv.end.y), iv.base_radius * math.sqrt(1 + (6 * math.pi) ** 2))
s.parameter("turns", 1.5)
assert isclose(math.hypot(iv.end.x, iv.end.y), iv.base_radius * math.sqrt(1 + (3 * math.pi) ** 2))
assert s.solve().dof == 3, s.solve().dof  # (the centre 2, the turn of the circle 1)
healthy("spiral")
path = os.path.join(tempfile.mkdtemp(), "spiral.setsq")
doc.save(path)
doc.open(path)
assert sorted(k.type for k in s.constraints) == ["angle", "distance"]
assert isclose(s.involutes[0].base_radius, 30 / (2 * math.pi))
# (a radius as well says the size twice: added driven)
extra = s.radius(s.involutes[0])
assert extra.driven

# Copied and pasted: a new one, on points of its own (unwinding the same way, trimmed the same).
doc.new()
iv = s.involute((0, 0), (10, 0), 15, clockwise=True, start=12)
s.angle(iv)
data = s.extract([iv])
made = s.paste(data, (50, 50))
pasted = [x for x in s.involutes if x != iv]
assert len(pasted) == 1, s.entities
p = pasted[0]
assert p.clockwise and p.start != p.base
assert {p.center.id, p.base.id, p.end.id, p.start.id}.isdisjoint({iv.center.id, iv.base.id, iv.end.id, iv.start.id})
assert isclose(p.base_radius, 10) and on_it(p, p.end) and on_it(p, p.start)
assert isclose(p.center.x - iv.center.x, p.base.x - iv.base.x)  # (moved as one)
assert sum(1 for k in s.constraints if k.type == "angle") == 2
healthy("pasted")

# Clockwise: the mirror image.
doc.new()
cw = s.involute((0, 0), (10, 0), 15, clockwise=True)
assert cw.clockwise and isclose(cw.end.y, -10 * (math.sin(u) - u * math.cos(u)), abs_tol=1e-9)
assert on_it(cw, cw.end)

# Trimmed at a circle outside its own: it starts there (a piece of it), still on it.
doc.new()
iv = s.involute((0, 0), (10, 0), 20)
ring = s.circle((0, 0), 13)
s.trim(iv, near=iv.base.pos)
iv = [x for x in s.entities if type(x).__name__ == "Involute"][0]
assert iv.start != iv.base
assert isclose(math.hypot(iv.start.x, iv.start.y), 13, rel_tol=1e-6)
assert on_it(iv, iv.start) and on_it(iv, iv.end)
healthy("trimmed")
# ... and the other end: back to the ring.
doc.new()
iv = s.involute((0, 0), (10, 0), 20)
ring = s.circle((0, 0), 13)
s.trim(iv, near=iv.end.pos)
assert iv.start == iv.base and isclose(math.hypot(iv.end.x, iv.end.y), 13, rel_tol=1e-6)
healthy("trimmed end")
# Broken there: two pieces of the same curve, the first from its circle.
doc.new()
iv = s.involute((0, 0), (10, 0), 20)
ring = s.circle((0, 0), 13)
pieces = s.break_curve(iv, near=iv.end.pos)
assert len(pieces) == 2
for k in pieces:
    assert on_it(k, k.start) and on_it(k, k.end)
healthy("broken")

# Mirrored: unwinding the other way.
doc.new()
iv = s.involute((0, 0), (10, 0), 15)
axis = s.line((0, -20), (0, 20))
copies = s.mirror([iv], axis)
made = [x for x in s.entities if type(x).__name__ == "Involute" and x != iv]
assert len(made) == 1 and made[0].clockwise
assert on_it(made[0], made[0].end)
assert isclose(made[0].end.x, -iv.end.x, abs_tol=1e-6) and isclose(made[0].end.y, iv.end.y, abs_tol=1e-6)

# Filled: between it and the radii to its ends (swept from the centre: r^2 u^3 / 6).
doc.new()
iv = s.involute((0, 0), (10, 0), 15)
s.line(iv.center, iv.base)
s.line(iv.center, iv.end)
inside = s.fill(at=(10.5, 0.3), color="#ff0000")
assert isclose(inside.area, 100 * u ** 3 / 6, rel_tol=0.003), (inside.area, 100 * u ** 3 / 6)

# Offset (a spline kept beside it), and rounded off where it meets a line.
doc.new()
iv = s.involute((0, 0), (10, 0), 20)
s.offset(iv, 1, toward=(15, 5))
assert len(s.splines) == 1
healthy("offset")
doc.new()
iv = s.involute((0, 0), (10, 0), 20)
l = s.line(iv.end, (25, 20))
s.fillet(iv, l, 1)
# (the original kept as construction; the piece up to the rounding, a piece of the same curve)
solid = [x for x in s.involutes if not x.construction]
assert len(s.involutes) == 2 and len(solid) == 1 and len(s.arcs) == 1, s.entities
assert solid[0].base == iv.base and on_it(solid[0], solid[0].end)
healthy("filleted")

# Made as a piece: starting part way out.
doc.new()
iv = s.involute((0, 0), (10, 0), 15, start=12)
assert isclose(math.hypot(iv.start.x, iv.start.y), 12)
assert iv.start != iv.base and on_it(iv, iv.start)
assert s.solve().dof == 6, s.solve().dof
healthy("piece")

# Saved and opened; exported (approximated: a spline in DXF, Bezier curves in SVG).
doc.new()
iv = s.involute((0, 0), (10, 0), 15, clockwise=True, start=11)
folder = tempfile.mkdtemp()
path = os.path.join(folder, "involute.setsq")
doc.save(path)
doc.open(path)
iv = [x for x in s.entities if type(x).__name__ == "Involute"][0]
assert iv.clockwise and iv.start != iv.base and on_it(iv, iv.end) and on_it(iv, iv.start)
dxf = os.path.join(folder, "involute.dxf")
doc.export_dxf(dxf)
assert "SPLINE" in open(dxf).read()
svg = os.path.join(folder, "involute.svg")
doc.export_svg(svg)
text = open(svg).read()
assert " C" in text, text
print("ok")
