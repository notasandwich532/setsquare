# Centre marks from Python: on circles, arcs and points, with or without centre lines; edited,
# saved, exported, and refused on what has no centre.
import os
import tempfile

hole = s.circle((10, 10), 4)
arc = s.arc((30, 10), (34, 10), (30, 14))
corner = s.point(50, 0)

m = s.annotate("center_mark", hole)
assert m.kind == "center_mark" and m.label == "" and m.lines, (m.kind, m.label)
assert m.text_height == 2.5  # (its arms)
assert m.refs == [hole]
a = s.annotate("center_mark", arc, lines=False, text_height=1.5, color="#ff0000")
assert not a.lines and a.text_height == 1.5 and a.color == "#ff0000"
p = s.annotate("center_mark", corner)
s.edit_annotation(m, lines=False)
assert not m.lines
s.edit_annotation(m, lines=True)
assert m.lines

for bad in (lambda: s.annotate("center_mark", s.line((0, 0), (5, 5))),
            lambda: s.annotate("center_mark", [hole, arc]),
            lambda: s.annotate("radius", hole, lines=False)):
    try:
        bad()
        raise AssertionError("should have been refused")
    except ValueError:
        pass

# Saved and opened again; in an SVG export (as lines).
folder = tempfile.mkdtemp()
path = os.path.join(folder, "marks.setsq")
doc.save(path)
doc.open(path)
marks = [x for x in s.annotations if x.kind == "center_mark"]
assert len(marks) == 3, len(marks)
assert sorted(x.lines for x in marks) == [False, True, True]
svg = os.path.join(folder, "marks.svg")
doc.export_svg(svg)
assert os.path.getsize(svg) > 0
dxf = os.path.join(folder, "marks.dxf")
doc.export_dxf(dxf)
assert os.path.getsize(dxf) > 0

# Deleting the circle deletes its mark.
s.delete(s[hole.id])
assert len([x for x in s.annotations if x.kind == "center_mark"]) == 2
print("ok")
