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
