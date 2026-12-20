# Bugs reported from using Setsquare from scripts.

# Tolerances: shown as precisely as they need, not rounded to the drawing's decimals.
s.dimension_decimals = 0
r = s.rectangle((0, 0), (50, 20))
a = s.annotate("horizontal", r[0], at=(25, -8), tolerance="deviation", upper=0.048, lower=0.035)
assert a.shown == "50 +0.048/+0.035", a.shown
b = s.annotate("vertical", r[1], at=(62, 10), tolerance="symmetric", upper=0.1)
assert b.shown == "20 ±0.1", b.shown
c = s.annotate("horizontal", r[2], at=(25, 30), tolerance="limits", upper=0.05, lower=-0.02)
assert c.shown == "50.05/49.98", c.shown
s.dimension_decimals = 2

# Fixing what a mirror holds: allowed (the mirror's rule is then implied), and reported as redundant;
# never a negative count of degrees of freedom.
line = s.line((100, 0), (110, 20))
axis = s.line((120, -10), (120, 30))
axis.fixed = True
copies = s.mirror([line], axis)
for p in (line.p1, line.p2):
    p.fixed = True
mirrored = [x for x in s.lines if x.id not in (line.id, axis.id) and abs(x.p1.x - 140) < 1e-6 or abs(x.p2.x - 140) < 1e-6]
for x in mirrored:
    for p in (x.p1, x.p2):
        p.fixed = True
result = s.solve()
assert s.dof >= 0 and result.dof >= 0, s.dof
assert len(result.redundant) > 0
print("ok")

# Dimensions given an expression when they're made: kept, and followed; a bad value says what's wrong.
s.parameter("w", 30)
ln = s.line((0, 200), (10, 200))
s.horizontal(ln)
ln.p1.fixed = True
d = s.distance(ln, value="w / 2")
assert d.expression == "w / 2" and abs(ln.length - 15) < 1e-9
s.parameter("w", 40)
assert abs(ln.length - 20) < 1e-9
c2 = s.circle((50, 200), 3)
r2 = s.diameter(c2, value="w / 4")
assert abs(c2.radius - 5) < 1e-9
for bad, kind, says in [(lambda: s.diameter(s.circle((70, 200), 2), value="nope"), ValueError, "nope"),
                        (lambda: s.diameter(s.circle((80, 200), 2), value=[1]), TypeError, "a number")]:
    try:
        bad()
        raise AssertionError("should be refused: " + says)
    except kind as e:
        assert says in str(e), e

# A handle held after what it was is deleted: says so, and why.
held = s.line((0, 300), (10, 300))
end = held.p2
s.delete(held)
try:
    s.line(end, (20, 300))
    raise AssertionError("the end point went with its line")
except ValueError as e:
    assert "point" in str(e) and "no longer exists" in str(e) and "deleted" in str(e), e

# Splines: a whole open one's ends are its first and last points; a closed one has none.
sp = s.spline([(0, 400), (10, 410), (20, 400)], kind="fit")
assert sp.start.id == sp.points[0].id and sp.end.id == sp.points[-1].id
loop = s.spline([(0, 500), (10, 510), (20, 500)], kind="fit", closed=True)
assert getattr(loop, "start", None) is None
print("ok, more")