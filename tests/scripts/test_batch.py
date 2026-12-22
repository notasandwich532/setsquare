# s.batch(): edits checked together at its end (quick for many); over-constraining or conflicting,
# or an error in it: all of it undone. s.polyline: lines end to end, in one go. s.fill with a list
# of places.
import time

# A polyline: lines sharing their ends; closed, back to the first.
open_one = s.polyline([(0, 0), (10, 0), (10, 5)])
assert len(open_one) == 2 and open_one[0].p2 == open_one[1].p1
square = s.polyline([(20, 0), (30, 0), (30, 10), (20, 10)], closed=True)
assert len(square) == 4 and square[3].p2 == square[0].p1
try:
    s.polyline([(0, 0), (1, 1)], closed=True)
    raise AssertionError("a closed polyline of two points was allowed")
except ValueError:
    pass

# Fills, several at once: each area its own fill; two places in one area: one fill.
other = s.polyline([(40, 0), (50, 0), (50, 10), (40, 10)], closed=True)
fills = s.fill(at=[(25, 5), (45, 5), (44, 4)], color="#336699")
assert len(fills) == 3 and fills[1] == fills[2] and fills[0] != fills[1], fills
assert len(s.fills) == 2
assert s.fill(at=(25, 5), color="#ff0000") == fills[0]  # (one place, as before: recoloured)

# A batch: a grid of points, each lined up with its neighbours (constraints they already meet),
# and lines between them; checked once, at the end.
doc.new()
cols, rows = 30, 10
t = time.time()
with s.batch():
    grid = [[s.point(x * 2.0, y * 3.0) for x in range(cols)] for y in range(rows)]
    for y in range(rows):
        for x in range(cols):
            if x:
                s.horizontal(grid[y][x], grid[y][x - 1])
            if y:
                s.vertical(grid[y][x], grid[y - 1][x])
        s.polyline(grid[y])
took = time.time() - t
r = s.solve()
assert r.ok and not r.redundant and not r.conflicting, (r.redundant, r.conflicting)
made = (len(s.points), len(s.lines), len(s.constraints))
assert made[0] == cols * rows and made[1] == rows * (cols - 1), made
print("a batch of %d points, %d constraints: %.2f s" % (made[0], made[2], took))

# Over-constraining in a batch (each met as it's made, so not checked then): found at its end;
# everything in it undone; ValueError.
try:
    with s.batch():
        extra = s.point(5, 60)
        s.horizontal(extra, grid[0][0])  # (not met: the point moves, so this one's checked then)
        a = s.line((0, 70), (10, 70))
        s.horizontal(a)
        s.horizontal(a.p1, a.p2)  # (met, but the line's says it already: redundant)
    raise AssertionError("a redundant constraint in a batch went unnoticed")
except ValueError as e:
    assert "undone" in str(e), e
assert (len(s.points), len(s.lines), len(s.constraints)) == made

# A conflict (refused as it's made: it can't be met): the error goes up, the batch undone.
try:
    with s.batch():
        b = s.line((0, 80), (10, 80))
        s.horizontal(b)
        s.distance(b, value=10)
        s.vertical(b.p1, b.p2)  # (horizontal and vertical, yet 10 long: can't be)
    raise AssertionError("a conflicting constraint in a batch went unnoticed")
except ValueError:
    pass
assert (len(s.points), len(s.lines), len(s.constraints)) == made

# Any error in the block: it goes up as it is, the batch undone.
try:
    with s.batch():
        s.point(1, 90)
        raise KeyError("mine")
except KeyError:
    pass
assert (len(s.points), len(s.lines), len(s.constraints)) == made

# Nested: the outermost checks (and undoes it all).
try:
    with s.batch():
        c = s.line((0, 100), (10, 100))
        with s.batch():
            s.horizontal(c)
            s.horizontal(c.p1, c.p2)
    raise AssertionError("a redundant constraint in a nested batch went unnoticed")
except ValueError as e:
    assert "undone" in str(e), e
assert (len(s.points), len(s.lines), len(s.constraints)) == made

# Fills already there catch up at the end: a filled square split by a line made in a batch.
box = s.polyline([(200, 0), (210, 0), (210, 10), (200, 10)], closed=True)
paint = s.fill(at=(202, 2), color="#00aa00")
assert abs(paint.area - 100) < 1e-6, paint.area
with s.batch():
    s.line(box[0].p1, box[1].p2)  # (corner to corner)
assert abs(paint.area - 50) < 1e-6, paint.area
print("ok")
