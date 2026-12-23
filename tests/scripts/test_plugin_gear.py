# The Gear plugin (plugins/gear.py), as released: spur, internal and rack; grouped, with its pitch
# circle (line) as construction; clearance and backlash; run again where it was moved to.
import math, os

GEAR = os.path.join(os.path.dirname(__file__), "..", "..", "plugins", "gear.py")


def close(a, b, tol=1e-6):
    return abs(a - b) <= tol * max(1.0, abs(a), abs(b))


def dist(p, c):
    return math.hypot(p.x - c[0], p.y - c[1])


def newest():
    return max(s.generated, key=lambda f: f["id"])


def kinds(f, name):
    return [x for x in f["items"] if type(x).__name__ == name]


def healthy():
    r = s.solve()
    assert r.ok and not r.redundant and not r.conflicting, (r.redundant, r.conflicting)


# Spur: 2 involutes a tooth, tips at m (z/2 + 1), roots (1 + c) m inside the pitch circle.
doc.run_plugin(GEAR, values={"kind": "spur", "module": 2.0, "teeth": 12, "clearance": 0.25, "x": 0.0, "y": 0.0})
g = newest()
assert g["name"] == "Gear"
ivs = kinds(g, "Involute")
assert len(ivs) == 24, len(ivs)
assert all(close(dist(iv.end, (0, 0)), 14) for iv in ivs)
assert any(c.construction and close(c.radius, 12) for c in kinds(g, "Circle"))  # (the pitch circle)
assert sum(1 for c in kinds(g, "Constraint") if c.type == "group") == 1
assert not kinds(g, "Text")  # (labelled: off by default)
healthy()
# One rigid piece: dragged by a tooth, it moves whole.
tip = ivs[0].end
reach = dist(tip, ivs[0].center.pos)
s.drag([tip], 5, 5)
assert close(dist(tip, ivs[0].center.pos), reach)

# Edited: where it was dragged to.
at = ivs[0].center.pos
doc.run_plugin(GEAR, values={"teeth": 16}, replacing=g["id"])
g = [f for f in s.generated if f["id"] == g["id"]][0]
ivs = kinds(g, "Involute")
assert len(ivs) == 32 and all(close(math.dist(iv.center.pos, at), 0) for iv in ivs), at
assert len(s.involutes) == 32  # (the old ones gone)

# Internal: teeth pointing in; its rim outside its roots.
doc.run_plugin(GEAR, values={"kind": "internal", "module": 2.0, "teeth": 30, "rim": 3.0, "x": 0.0, "y": 150.0,
                             "labelled": True, "label": "R"})
r = newest()
ivs = kinds(r, "Involute")
assert len(ivs) == 60 and all(close(dist(iv.end, (0, 150)), 32.5) for iv in ivs)
assert any(not c.construction and close(c.radius, 38.5) for c in kinds(r, "Circle"))
assert len(kinds(r, "Text")) == 1  # (labelled)

# Rack: a construction pitch line; tips m above, roots (1 + c) m below; backlash thins the teeth.
doc.run_plugin(GEAR, values={"kind": "rack", "module": 2.0, "teeth": 6, "x": 100.0, "y": 150.0,
                             "clearance": 0.5, "backlash": 0.4})
k = newest()
lines = kinds(k, "Line")
pitch = [l for l in lines if l.construction]
assert len(pitch) == 1 and close(pitch[0].length, 6 * math.pi * 2)
ys = sorted({round(p.y, 9) for l in lines if not l.construction for p in (l.p1, l.p2)})
assert close(ys[-1], 152) and close(ys[1], 147), ys
tips = sorted(l.length for l in lines if close(l.p1.y, 152) and close(l.p2.y, 152))
assert close(tips[0], math.pi - 0.2 - 2 * 2 * math.tan(math.radians(20))), tips
healthy()

# Asking too much: said so, nothing made.
before = len(s.generated)
try:
    doc.run_plugin(GEAR, values={"kind": "spur", "teeth": 3})
    raise AssertionError("3 teeth were allowed")
except ValueError:
    pass
assert len(s.generated) == before
print("ok")
