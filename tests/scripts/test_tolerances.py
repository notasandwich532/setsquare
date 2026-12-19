# Annotations' tolerances (from parameters too) and fonts.
import os, tempfile

r = s.rectangle((0, 0), (50, 20))
a = s.annotate("horizontal", r[0], at=(25, -8), tolerance="symmetric", upper=0.1)
assert a.shown == "50.00 ±0.10", a.shown
b = s.annotate("horizontal", r[2], at=(25, 30), tolerance="deviation", upper=0.1, lower=-0.05)
assert b.shown == "50.00 +0.10/-0.05", b.shown
c = s.annotate("vertical", r[1], at=(62, 10), tolerance="limits", upper=0.2, lower=-0.1)
assert c.shown == "20.20/19.90", c.shown
hole = s.circle((90, 10), 8)
d = s.annotate("diameter", hole, at=(110, 25), text="<> H7", tolerance="deviation", upper=0.015, lower=0, decimals=3)
assert d.shown == "16.000 +0.015/0 H7", d.shown          # (a zero deviation: just 0)
ang = s.annotate("angle", [r[0], r[1]], tolerance="symmetric", upper=0.5)
assert ang.shown.endswith("° ±0.50°"), ang.shown  # (degrees on both)

# From a parameter: followed, renamed with it, and saved.
s.parameter("tol", 0.05)
e = s.annotate("aligned", r[3], at=(-10, 10), tolerance="symmetric", upper="tol * 2", font="Times New Roman")
assert e.shown == "20.00 ±0.10" and e.font == "Times New Roman"
s.parameter("tol", 0.1)
assert e.shown == "20.00 ±0.20", e.shown
s.rename_parameter("tol", "fit")
s.parameter("fit", 0.2)
assert e.shown == "20.00 ±0.40", e.shown
try:
    s.delete_parameter("fit")
    raise AssertionError("fit is used by a tolerance")
except ValueError as err:
    assert "used by" in str(err), err

s.edit_annotation(e, tolerance="none")
assert e.shown == "20.00"
s.edit_annotation(e, tolerance="limits", lower=-0.1)          # (upper: still fit * 2)
assert e.shown == "20.40/19.90", e.shown
for bad, says in [(lambda: s.annotate("leader", tip=(0, 0), tolerance="symmetric"), "tolerance"),
                  (lambda: s.edit_annotation(e, tolerance="loose"), "tolerance")]:
    try:
        bad()
        raise AssertionError("should be refused: " + says)
    except ValueError as err:
        assert says in str(err), err

path = os.path.join(tempfile.gettempdir(), "setsquare_tolerances.setsq")
doc.save(path)
doc.open(path)
loaded = [x for x in s.annotations if x.font == "Times New Roman"][0]
assert loaded.shown == "20.40/19.90" and loaded.tolerance == "limits", loaded.shown
s.parameter("fit", 0.1)
assert loaded.shown == "20.20/19.90", loaded.shown

# Exported: the stacked lines as their own texts.
svg = s.to_svg() if hasattr(s, "to_svg") else doc.to_svg()
assert ">+0.10<" in svg and ">-0.05<" in svg, svg[-2000:]
os.remove(path)
print("ok")
