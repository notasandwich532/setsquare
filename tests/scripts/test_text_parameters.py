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
