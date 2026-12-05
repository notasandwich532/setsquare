# Parts of drawings saved as drawings of their own (doc.save_part) and brought into others
# (s.import_file of a .setsq): everything comes, ids anew; refused when a parameter's name is taken;
# moved, what was on its origin is on a point of its own.
import os
import tempfile

folder = tempfile.mkdtemp()

# A plate on the origin, its width a parameter, a hole, a fill, a note and an annotation; and a
# guide on a layer of its own.
s.parameter("w", 30)
bottom, right, top, left = s.rectangle(s.origin, (30, 20))
s.horizontal_distance(bottom, value=30).value = "w"
s.vertical_distance(right, value=20)
hole = s.circle((10, 10), 3)
s.diameter(hole, value=6)
s.distance(hole.center, left, value=10)
s.distance(hole.center, bottom, value=10)
s.stroke([hole], color="#ff0000", width=0.5)
s.fill((25, 5), color="#336699")
s.annotate("center_mark", hole)
s.annotate("horizontal", bottom, at=(15, -8))
assert s.solve().dof == 0, s.solve().dof
s.text("Plate", at=(2, 22), height=3)
s.add_layer("Guides")
guide = s.line((0, 40), (30, 40))
s.horizontal(guide)

plate_path = os.path.join(folder, "plate.setsq")
doc.save_part(plate_path, items=[bottom, right, top, left, hole])
guides_path = os.path.join(folder, "guides.setsq")
doc.save_part(guides_path, layers=["Guides"])
assert os.path.getsize(plate_path) > 0 and os.path.getsize(guides_path) > 0

# Into a new drawing, as in the file: what it was, fully constrained on the origin still.
doc.new()
before = len(s.layers)
report = s.import_file(plate_path, into="new_layer")
assert len(s.layers) == before + 1, [l.name for l in s.layers]
assert report["curves"] == 5, report
assert report["fills"] == 1, report
assert s.parameter("w") == 30
assert len(s.annotations) == 2, len(s.annotations)
assert len(s.texts) == 0  # (the note wasn't chosen)
assert s.solve().ok and s.solve().dof == 0, s.solve().dof
assert len(doc.history) >= 1 and "import_file" in doc.history[-1], doc.history[-1:]
s.parameter("w", 50)  # (still its parameter)
xs = sorted(p.x for p in s.points if p != s.origin)
assert abs(xs[-1] - 50) < 1e-6, xs

# Again: refused (its parameter w is here already), and nothing changes.
count = len(s.entities)
try:
    s.import_file(plate_path)
    raise AssertionError("should have been refused")
except ValueError as e:
    assert "w" in str(e), e
assert len(s.entities) == count

# A layer of guides, into new sublayers here; history isn't brought in.
report = s.import_file(guides_path, into="new_sublayer")
assert report["sublayers"] == ["guides"], report  # (a lone sublayer: named after the file, as SVG imports are)

# Moved: centred elsewhere, what was on its origin is on a point of its own.
doc.new()
report = s.import_file(plate_path, placement="center", at=(100, 100))
assert any("point of its own" in n for n in report["notes"]), report
result = s.solve()
assert result.ok and result.dof == 2, result.dof  # (that point: free to put where it's wanted)
xs = [p.x for p in s.points if p != s.origin]
assert min(xs) > 50, xs
print("ok")
