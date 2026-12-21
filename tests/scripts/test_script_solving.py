# While a script runs, edits that leave everything solved aren't diagnosed straight away (it's
# most of a solve's time): what the solve reports is worked out when asked for. Check that a
# script still sees it right at every step.
lines = []
for i in range(40):
    lines.append(s.line((i * 3, 0), (i * 3, 10)))
    if i % 10 == 9:
        assert s.solve().dof == 4 * (i + 1), (i, s.solve().dof)
assert not lines[0].fully_constrained

# A dimension moves things at once (solved, not deferred), and what's fully held shows.
l = lines[0]
l.p1.fixed = True
s.vertical(l)
s.distance(l, value=25)
assert abs(l.length - 25) < 1e-9, l.length
assert l.fully_constrained
assert s.solve().dof == 4 * 39, s.solve().dof

# Saying something twice is still reported.
k = s.vertical(lines[1])
r = s.solve()
assert r.ok and not r.redundant, r.redundant
try:
    s.vertical(lines[1])
except ValueError:
    pass  # (refused: says it again)
assert not s.solve().redundant

# More geometry after that: the count carries on from the right place.
for i in range(5):
    s.circle((200 + i * 10, 0), 3)
assert s.solve().dof == 4 * 38 + 3 + 5 * 3, s.solve().dof
print("ok")
