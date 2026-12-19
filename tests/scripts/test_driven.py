# Driven dimensions and driven parameters from Python; and sums kept as expressions.
r = s.rectangle((0, 0), (100, 50))
w = s.distance(r[0], value=100)
h = s.distance(r[1], value=50)
w.value = "200 / 2"                             # a sum: kept, to edit again
assert w.expression == "200 / 2" and abs(r[0].length - 100) < 1e-6

d = s.distance(r[2])                            # the top: already held by the rectangle
assert d.driven and abs(d.value - 100) < 1e-6   # so added driven (measuring only)
try:
    d.driven = False
    raise AssertionError("driving, it over-constrains: should be refused")
except ValueError as e:
    assert "over-constrain" in str(e), e

d.to_parameter("top")                           # a driven parameter: what it measures
assert abs(s.parameter("top") - 100) < 1e-6
h.value = "top / 4"
assert abs(r[1].length - 25) < 1e-6
w.value = 160                                   # the top follows, and what uses it
assert abs(s.parameter("top") - 160) < 1e-6 and abs(r[1].length - 40) < 1e-6
try:
    s.parameter("top", 3)
    raise AssertionError("a driven parameter isn't set")
except ValueError as e:
    assert "driven" in str(e), e

# Copied with its dimension into another drawing: still driven, the parameter still measuring.
data = s.extract(r)
doc.new()
s.paste(data, (0, 0))
driven = [c for c in s.constraints if c.driven]
assert len(driven) == 1 and abs(s.parameter("top") - 160) < 1e-6
bottom = [c for c in s.constraints if c.value is not None and not c.driven and c.expression is None
          and abs(c.value - 160) < 1e-6][0]
bottom.value = 120
assert abs(s.parameter("top") - 120) < 1e-6
assert abs([c for c in s.constraints if c.expression == "top / 4"][0].value - 30) < 1e-6
print("ok")

# (Found hunting bugs.) A driven parameter's dimension deleted: a plain value, at once.
r2 = s.rectangle((0, 300), (40, 320))
s.distance(r2[0], value=40)
d2 = s.distance(r2[2])
assert d2.driven
d2.to_parameter("gone")
s.delete(d2)
p = [p for p in s.parameters if p.name == "gone"][0]
assert p.expression != "" and abs(p.value - s.parameter("gone")) < 1e-9, (p.expression, p.value)
print("ok, deleted")