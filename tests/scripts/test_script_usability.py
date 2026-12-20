# Things that were awkward from a script.

# Every corner of a rectangle filleted at once, the radius following a parameter.
s.parameter("r", 3)
rect = s.rectangle((0, 0), (40, 20))
s.distance(rect[0], value=40)
s.distance(rect[1], value=20)
arcs = s.fillet_corners(rect, "r")
assert len(arcs) == 4 and all(abs(a.radius - 3) < 1e-9 for a in arcs)
s.parameter("r", 5)
assert all(abs(a.radius - 5) < 1e-9 for a in arcs)
solid = [l for l in s.lines if not l.construction]
assert len(solid) == 4 and abs(sum(l.length for l in solid) - (2 * 30 + 2 * 10)) < 1e-6

# A single fillet's radius, and a chamfer's distance, from a parameter.
s.parameter("c", 2)
a = s.line((100, 0), (130, 0))
b = s.line(a.p2, (130, 30))
f = s.fillet(a, b, "r * 2")
assert abs(f.radius - 10) < 1e-9
s.parameter("r", 4)
assert abs(f.radius - 8) < 1e-9
c1 = s.line((150, 0), (180, 0))
c2 = s.line(c1.p2, (180, 30))
ch = s.chamfer(c1, c2, "c")
assert abs(ch.length - 2 * 2 ** 0.5) < 1e-6
for bad, kind in [(lambda: s.fillet_corners([c1], 1), ValueError),
                  (lambda: s.fillet(c1, c2, None), TypeError)]:
    try:
        bad()
        raise AssertionError("should be refused")
    except kind:
        pass
print("ok, fillets")

# A radius tied to a line's length: equal, or in a ratio (either way round).
mn = s.line((0, 100), (12, 100))
s.horizontal(mn)
mn.p1.fixed = True
s.distance(mn, value=12)
hole = s.circle((40, 100), 3)
s.equal(mn, hole)
assert abs(hole.radius - 12) < 1e-9
other = s.circle((80, 100), 2)
s.ratio(other, mn, value=0.25)        # other's radius a quarter of MN
assert abs(other.radius - 3) < 1e-9
arc = s.arc((120, 100), (125, 100), (120, 105))
s.ratio(mn, arc, value=2)             # MN twice the arc's radius
assert abs(arc.radius - 6) < 1e-9
print("ok, radius to length")
# Gradients: anchors as (x, y) pairs, and errors naming the argument.
import setsquare
sq = s.rectangle((200, 0), (220, 20))
g = setsquare.linear(["#ff0000", "#0000ff"], (200, 0), (220, 0))
s.fill((210, 10), g)
for bad, says in [(lambda: setsquare.linear(["#fff", "#000"], "a", (1, 1)), "start"),
                  (lambda: setsquare.linear(["#fff", "#000"], (0, 0), sq[0]), "end"),
                  (lambda: setsquare.radial(["#fff", "#000"], (0, 0)), "shape")]:
    try:
        bad()
        raise AssertionError("should be refused: " + says)
    except (TypeError, ValueError) as e:
        assert str(e).startswith(says), e

# A fill where nothing's closed: says where the nearest loose end is.
s.line((300, 0), (320, 0))
s.line((320, 0), (320, 20))
try:
    s.fill((310, 5), "#00ff00")
    raise AssertionError("not closed")
except ValueError as e:
    assert "nearest" in str(e) and "mm from another" in str(e), e

# Texts held where they're put; what can still move.
doc.new()
p0 = s.point(0, 0)
p0.fixed = True
assert s.dof == 0 and s.unconstrained() == []
s.text("Label", (10, 10), 5, fixed=True)
s.text("Boxed", box=((20, 0), (60, 10)), height=3, fixed=True)
assert s.dof == 0, s.dof
loose = s.line((0, 50), (10, 50))
assert {x.id for x in s.unconstrained()} >= {loose.id, loose.p1.id, loose.p2.id}

# An annotation's extents (as a text's bounds).
ln = s.line((0, 100), (40, 100))
ann = s.annotate("horizontal", ln, at=(20, 92))
x0, y0, x1, y1 = ann.bounds
assert x0 <= 0 + 1e-9 and x1 >= 40 - 1e-9 and y0 < 92 < y1
print("ok, gradients, fills, texts, bounds")
# An offset's distance from a parameter, from the start.
s.parameter("gap", 2)
base = s.line((0, 300), (30, 300))
o = s.offset(base, "gap", toward=(15, 310))
assert o.value == 2
s.parameter("gap", 5)
assert o.value == 5
print("ok, offset")