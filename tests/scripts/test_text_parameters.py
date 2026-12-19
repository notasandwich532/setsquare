# Text parameters, and parameters in texts and annotations as $name.
s.parameter("part", text="Flange A")
s.parameter("rev", '"B"')                                  # (the expression in double quotes)
s.parameter("width", 120.5)
s.parameter("title", '"$part rev ${rev}"')                 # text parameters may use others
assert s.parameter("title") == "Flange A rev B", s.parameter("title")
assert [p.value for p in s.parameters][0] == "Flange A"

t = s.text("$title: ${width}mm, \\$5, $nope", (0, 0), 5)
assert t.text == "$title: ${width}mm, \\$5, $nope"        # as typed
assert t.shown == "Flange A rev B: 120.5mm, $5, $nope", t.shown   # (an unknown name: as written)

r = s.rectangle((0, 20), (40, 40))
a = s.annotate("horizontal", r[0], at=(20, 15), text="<> $part")
assert a.shown == "40.00 Flange A", a.shown

s.parameter("part", text="Flange C")                       # everything showing it follows
assert t.shown.startswith("Flange C rev B") and a.shown.endswith("Flange C")

s.rename_parameter("part", "name")                         # and where it's used
assert a.text == "<> $name" and s.parameters[3].expression == '"$name rev ${rev}"'
assert t.shown.startswith("Flange C")

for bad, says in [(lambda: s.delete_parameter("rev"), "used by"),
                  (lambda: s.parameter("w2", "name * 2"), "is text"),
                  (lambda: s.parameter("q", '"unclosed'), "double quotes")]:
    try:
        bad()
        raise AssertionError("should have been refused: " + says)
    except ValueError as e:
        assert says in str(e), e
print("ok")

# A text's size from a parameter (or a sum): kept, and followed.
s.parameter("h", 8)
big = s.text("H", (0, 60), height="h / 2", spacing="h")
assert abs(big.height - 4) < 1e-9 and abs(big.spacing - 8) < 1e-9
tall = big.bounds[3] - big.bounds[1]
s.parameter("h", 16)
assert abs(big.height - 8) < 1e-9
assert big.bounds[3] - big.bounds[1] > 1.5 * tall          # its letters remade
s.rename_parameter("h", "size")
s.parameter("size", 6)
assert abs(big.height - 3) < 1e-9
try:
    s.parameter("size", -2)
    raise AssertionError("a height below 0 should be refused")
except ValueError as e:
    assert "height" in str(e), e
s.edit_text(big, height=5)                                 # a number: a plain value again
s.parameter("size", 20)
assert abs(big.height - 5) < 1e-9
print("ok, sizes")
# (Found hunting bugs.) Huge numbers shown short; a turned text stays turned; patterns' copies of a
# text follow its angle.
s.parameter("huge", "1e300")
assert s.text("$huge", (0, 90), 5).shown == "1e+300"
s.parameter("ang", 30)
turned = s.text("T", (0, 100), 5, angle="ang")
s.move([turned], 0, 0, angle=90, about=(0, 100))
s.parameter("ang", 45)
assert abs(turned.angle - 120) < 1e-9, turned.angle
x = s.text("X", (50, 200), 5, angle="ang")
s.circular_pattern([x], s.point(0, 200), count=4)
s.parameter("ang", 10)
angles = sorted(round(t.angle % 360, 6) for t in s.texts if t.text == "X")
assert angles == [10, 100, 190, 280], angles
print("ok, found")