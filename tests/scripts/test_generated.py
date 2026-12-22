# Plugins whose geometry is kept as a generated feature: run again with other values, or when a
# parameter they use changes; saved; made plain.
import os, tempfile

folder = tempfile.mkdtemp()
plugin = os.path.join(folder, "ring.py")
with open(plugin, "w") as f:
    f.write("# name: Ring\n"
            "# menu: Test\n"
            "v = app.ask('Ring', radius=5.0, count=1, label='R')\n"
            "if v is not None:\n"
            "    for i in range(v['count']):\n"
            "        s.circle((i * 30, 0), v['radius'] + i)\n")

def circles():
    return sorted(round(c.radius, 6) for c in s.circles)

# Run with its answers given: what it made is one generated feature.
doc.run_plugin(plugin, values={"radius": 4.0, "count": 2})
assert circles() == [4, 5], circles()
g = s.generated
assert len(g) == 1 and g[0]["name"] == "Ring" and g[0]["inputs"]["count"] == "2", g
assert len(g[0]["items"]) >= 2
assert doc.history[-1].startswith("doc.run_plugin(") and "replacing" not in doc.history[-1], doc.history[-1]

# Run again with another value: what it made replaced, the rest as they were.
doc.run_plugin(plugin, values={"count": 3}, replacing=g[0]["id"])
assert circles() == [4, 5, 6], circles()
assert len(s.generated) == 1

# A number given as a parameter: followed (run again when it changes).
s.parameter("r", 10)
doc.run_plugin(plugin, values={"radius": "r / 2"}, replacing=s.generated[0]["id"])
assert circles() == [5, 6, 7], circles()
s.parameter("r", 20)
assert circles() == [10, 11, 12], circles()
try:
    s.delete_parameter("r")
    raise AssertionError("r is used by the Ring")
except ValueError as e:
    assert "Ring" in str(e), e
s.rename_parameter("r", "size")
assert s.generated[0]["inputs"]["radius"] == "size / 2"
s.parameter("size", 2)
assert circles() == [1, 2, 3], circles()

# Saved and opened: still generated, still following.
path = os.path.join(folder, "rings.setsq")
doc.save(path)
doc.open(path)
assert len(s.generated) == 1 and s.generated[0]["inputs"]["radius"] == "size / 2"
s.parameter("size", 6)
assert circles() == [3, 4, 5], circles()

# The history: each run one call (none for the runs a parameter change made), so replaying it makes
# them again, still generated and following.
lines = [l for l in doc.history if l.startswith("doc.run_plugin(")]
assert len(lines) == 3, doc.history
history = list(doc.history)
doc.new()
for line in history:
    exec(line, {"doc": doc, "s": s, "app": app})
assert len(s.generated) == 1 and circles() == [3, 4, 5], (circles(), s.generated)
s.parameter("size", 4)
assert circles() == [2, 3, 4], circles()

# Made plain: the circles stay, no longer followed.
s.make_plain(s.generated[0])
assert s.generated == []
s.parameter("size", 8)
assert circles() == [2, 3, 4], circles()

# Moved and turned, then run again: what it makes is where it had been put, turned as it was.
doc.new()
arm = os.path.join(folder, "arm.py")
with open(arm, "w") as f:
    f.write("# name: Arm\n"
            "v = app.ask('Arm', length=10.0)\n"
            "if v is not None:\n"
            "    c = s.point(0, 0)\n"
            "    l = s.line(c, (v['length'], 0))\n"
            "    s.group([c, l])\n")
doc.run_plugin(arm, values={"length": 10.0})
line = s.lines[-1]
s.move([line], dx=50, dy=20, angle=90, about=(0, 0))
def ends():
    assert len(s.lines) == 1, s.lines
    l = s.lines[0]
    return [(round(p.x, 6), round(p.y, 6)) for p in (l.p1, l.p2)]
assert ends() == [(50, 20), (50, 30)], ends()
doc.run_plugin(arm, values={"length": 4.0}, replacing=s.generated[0]["id"])
assert ends() == [(50, 20), (50, 24)], ends()
assert s.solve().dof == 3, s.solve().dof
# Again, not moved since: it stays.
doc.run_plugin(arm, values={"length": 6.0}, replacing=s.generated[0]["id"])
assert ends() == [(50, 20), (50, 26)], ends()
# Saved and opened: still knows where it was put.
s.move([s.lines[-1]], dx=-50)
doc.save(path)
doc.open(path)
doc.run_plugin(arm, values={"length": 2.0}, replacing=s.generated[0]["id"])
assert ends() == [(0, 20), (0, 22)], ends()

# A filled one, run again: its fill made anew (not lost to the old one, gone first), and moved
# away then run again with something drawn where the plugin puts it: filled as it was, where it is.
# The plugin can tell it's run again (app.replacing), and reads the selection (kept headless).
doc.new()
tile = os.path.join(folder, "tile.py")
with open(tile, "w") as f:
    f.write("# name: Tile\n"
            "v = app.ask('Tile', size=10.0)\n"
            "if v is not None:\n"
            "    print('replacing' if app.replacing is not None else 'new', len(app.selection))\n"
            "    k = v['size']\n"
            "    sq = s.polyline([(0, 0), (k, 0), (k, k), (0, k)], closed=True)\n"
            "    s.fill(at=(1, 1), color='#ff0000')\n"
            "    s.group(sq)\n")
app.selection = [s.point(100, 100)]
doc.run_plugin(tile, values={"size": 10.0})
assert [p.x for p in app.selection] == [100]
def tile_fill():
    fs = [x for x in s.generated[0]["items"] if type(x).__name__ == "Fill"]
    assert len(fs) == 1 and len(s.fills) == 1, (fs, s.fills)
    return fs[0]
assert abs(tile_fill().area - 100) < 1e-6
doc.run_plugin(tile, values={"size": 8.0}, replacing=s.generated[0]["id"])
assert abs(tile_fill().area - 64) < 1e-6, tile_fill().area
s.move([s.lines[0]], dx=40)
s.line((4, -5), (4, 20))  # (across where the plugin draws it)
doc.run_plugin(tile, values={"size": 6.0}, replacing=s.generated[0]["id"])
assert abs(tile_fill().area - 36) < 1e-6, tile_fill().area
assert 40 < tile_fill().at[0] < 46, tile_fill().at  # (where the tile is now)
# A run that fails: what it replaced is back.
with open(tile, "a") as f:
    f.write("    if v['size'] > 50: raise ValueError('too big')\n")
items = len(s.generated[0]["items"])
try:
    doc.run_plugin(tile, values={"size": 60.0}, replacing=s.generated[0]["id"])
except Exception:
    pass
assert len(s.generated) == 1 and len(s.generated[0]["items"]) == items and abs(tile_fill().area - 36) < 1e-6
print("ok")
