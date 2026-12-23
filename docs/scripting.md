# Scripting with Python

Everything you can do in the UI can be done from Python, and every UI action is recorded as the
Python that reproduces it.

The scripting is made with use by an LLM in mind: an AI assistant can build and change drawings
through `setsquare-cli`, read back what it made, and be told clearly what went wrong.

Python is bundled with the app: CPython 3.14, built by vcpkg and shipped as `python/` next to the
executables. It runs in isolated mode, so whatever Python is installed on the machine, and its
environment variables, never get involved.

## Where to run Python

| Where | How |
|---|---|
| **Console** | The *Python* dock (View → Python). Enter runs; Shift+Enter adds a line; Up/Down recall history. |
| **Macros** | Macros → Run Script… (Ctrl+Shift+R). Scripts in the macros folder are listed under Macros → Macros Folder. |
| **Startup** | `setsquare --script setup.py [part.setsq]` |
| **Headless** | `setsquare-cli script.py [args]`, `setsquare-cli --open part.setsq script.py`, or `setsquare-cli -c "print(s.dof)"`. The exit code is 0 on success and 1 on an uncaught exception, and a traceback goes to stderr. |

In all of these, `doc` (the document), `s` (its sketch), `app` (the window) and `setsquare` are
predefined. Elsewhere, start with `import setsquare; doc = setsquare.document(); s = doc.sketch`.

**Undo:**
- A script or macro run is **one undo step**.
- In the console, each call is its own step, just like the UI action it may have been recorded from.
- `with doc.transaction(): ...` groups any block into a single step.

## Plugins

A plugin is a script in the macros folder (Macros → Open Macros Folder) with a header: comment lines
at its top, read without running it. It's listed in the Macros menu by its name (in its `menu`),
found by the tool search, and can have a toolbar button. Macros → Install Plugin... copies one in
(with its icon).

```python
# name: Spur Gear
# description: An involute spur gear, from its module and teeth
# menu: Gears
# version: 1.0
# icon: gear.svg        (next to it; or gear.svg / gear.png by the file's name)
# toolbar: yes
# requires: 0.7         (the oldest Setsquare it works with: an older one won't install or run it)

v = app.ask("Spur gear", module=1.0, teeth=20, pressure_angle=20.0)
if v is not None:
    ...   # make it, as one undo step
```
A script without a header is a plain macro, listed by its file's name.

The plugins released with Setsquare (a gear maker, a QR code maker) are in `plugins/` in the
source, each a separate download on the Releases page: see `plugins/README.md`.

What a plugin makes is kept as a **generated feature**, with its answers, to run again:

```python
doc.run_plugin(path, values={"module": 1.5, "teeth": "n"})   # answers given: no form; a string for a
                                                               # number field is followed (a parameter)
s.generated                  # [{"id", "name", "plugin", "inputs", "items"}, ...]
doc.run_plugin(path, values={"teeth": 30}, replacing=s.generated[0])   # run again; what it made replaced
s.make_plain(s.generated[0]) # its items kept as ordinary geometry
```
A run is recorded in the history as one `doc.run_plugin(...)` call (its own commands left out), so
replaying the history makes it again, still a generated feature.

Run again, what it makes stays where the last run's work had been moved (and turned) to since: the
feature remembers where the plugin put two of its points (its first point, and the one farthest
from that), and the new geometry is moved as those have been. Its position fields (x, y) still
count, measured from where the work was first placed. What it made before is removed before it
runs (and put back if the run fails, is cancelled or makes nothing).

A plugin can be placed by what's selected (`app.selection`, which a script run without a window
can set too): the QR code plugin goes in a selected square, or between 2 selected corners. Run
again, it should go where it was instead: `app.replacing` is then the id of the generated feature
being replaced (else `None`).

A script running longer than half a second shows a notice in the window with **Cancel** (and Esc).
Cancelling raises `KeyboardInterrupt` in the script (between any two of its lines), and everything
the run did is undone (a console command: what it did so far stays, each call its own undo step).
Clean up with `try`/`finally` if a script holds anything outside the drawing; don't catch
`KeyboardInterrupt` (it's raised again until the script stops). Making many things is quick: while
a script runs, the panels are brought up to date once, at its end.

For thousands of items (a plugin drawing a QR code), check them together in a **batch**: each
constraint is otherwise checked as it's added for over-constraining the drawing, which takes
longer the bigger the drawing is.

```python
with s.batch():          # an edit leaving everything solved isn't checked then: all at the end
    lines = s.polyline(corners, closed=True)     # lines end to end, made in one go
    s.fill(at=[(1, 1), (5, 5), (9, 1)])          # several areas filled in one go
    ...
# Over-constraining or conflicting: everything in the block undone, ValueError. An error raised in
# it undoes it too. Fills already there catch up with what it changed at its end.
```

## The recorder

With *Record UI actions* ticked, the console shows each action as Python while you work:

```python
s.rectangle(s.origin, p7)
p12 = s.point(50, 0)
p13 = s.point(70, 0)
l14 = s.line(p12, p13)
k15 = s.horizontal(l14)
d16 = s.distance(l4, value=30, label=(0, -8))
d16.value = 40
s.drag([p7], 0, 10)
```

Items are named by id: `p` point, `l` line, `c` circle, `a` arc, `e` ellipse, `ea` elliptical arc,
`sp` spline, `iv` involute, `k` constraint, `d` dimension, `f` fill, `t` text.
In the console those names always resolve to the live item, so you can paste recorded lines back
in. Macros → Save Recording as Macro… writes the session out as a `.py` file.

## API

### Geometry
Wherever a point is expected, you can pass a `Point` or an `(x, y)` pair (which makes a new point).

```python
p = s.point(10, 5)
l = s.line(s.origin, (40, 0))            # returns a Line
ls = s.polyline([(0, 0), (10, 0), (10, 5)], closed=False)   # lines end to end (closed: back to the first)
c = s.circle((20, 20), 5)
a = s.arc(center, start, end)            # counter-clockwise from start to end
e = s.ellipse(center, (40, 0), 10)       # centre, one axis end, the other axis end (or its length)
e.center, e.major, e.minor               # points (the axes are kept at right angles)
e.major_radius, e.minor_radius, e.angle  # s.radius(e, value=30): the major semi-axis
sp = s.spline([(0, 0), (10, 10), (20, 0)])                    # through the points
sp = s.spline([p1, p2, p3, p4], kind="control", closed=True)  # pulled by them
sp.points, sp.kind, sp.closed, sp.length
iv = s.involute(center, (20, 0), 26)     # a circle's involute: centre, where it leaves the circle,
                                         # and its end (a point, or how far out it goes)
iv = s.involute(center, base, 26, clockwise=True, start=21)  # unwound the other way, from 21 out
iv.center, iv.base, iv.start, iv.end, iv.clockwise, iv.base_radius, iv.length
s.radius(iv, value=18)                   # its base radius
s.angle(iv, value=720)                    # how far it's unwound (degrees; 720: two turns)
s.distance(iv, value=30)                 # the spacing of its turns (2 pi x its base radius)
bottom, right, top, left = s.rectangle((0, 0), (30, 20))   # sides come H/V constrained
s.delete(l, c)                           # and whatever depends on them
```

An involute (`s.involute`) is the curve a gear tooth's flank follows: the path of the end of a
string unwound from a circle. `base` is on that circle (its radius, the base radius, and where the
curve leaves it); its end (and a trimmed one's `start`) are kept on it. A plugin making a gear
can give the tip and root circles' radii as `end` and `start`. Exported, it's Bézier curves (SVG)
or a spline (DXF), within about a millionth of its base radius.

Ellipses, splines and involutes work like the other curves: points can be kept on them (`s.coincident`),
they can be tangent to any curve (`s.tangent`, also where they join end to end), they close
areas for fills, cut and can be trimmed or broken (an ellipse becomes an elliptical arc,
`s.ellipse_arc`; a spline a piece of itself with `start` and `end` points), and copy, mirror
and pattern. Text can run along them. Fillets and chamfers work between any two open curves
(a whole ellipse or closed spline: trim it first); extend carries an elliptical arc round its
ellipse, a piece of a spline along it, and a whole spline on past its end (the point reached
becomes its new end point). An ellipse's or spline's offset is a spline through points at the
distance from it (placed from it, so they follow it exactly; only its ends join the solve).

Shapes come with their constraints, and each returns its outline curves:

```python
s.rectangle_3point(a, b, width_point)    # rotated
s.rectangle_center(center, corner)
s.circle_2point(a, b)                    s.circle_3point(a, b, c)
s.circle_tangent([l1, l2], near=(x, y), radius=5)     # or three curves, no radius
s.arc_tangent(line_or_arc, its_end_point, end)
s.polygon(center, vertex, sides=6)       s.polygon(center, side_mid, sides=6, circumscribed=True)
s.polygon_edge(a, b, sides=6, left=True)
s.slot(center1, center2, width)          s.slot_overall(end1, end2, width)
s.slot_center_point(center, cap_center, width)
s.arc_slot(center, start, end, width)    # counter-clockwise centreline
s.arc_slot_3point(start, end, through, width)
```

### Constraints
These are refused with `ValueError` when they'd over-constrain the sketch, the same as in the UI.

```python
s.coincident(p, q)        s.coincident(p, line_or_curve)
s.horizontal(l)           s.horizontal(p, q)        s.vertical(...)
s.parallel(l1, l2)        s.perpendicular(l1, l2)   s.equal(a, b)
s.tangent(line, circle)   s.tangent(circle1, arc2)  s.concentric(c1, c2)
s.midpoint(p, l)          s.symmetric(p, q, axis_line)     s.collinear(l1, l2)
k = s.ratio(a, b, value=1.5)   # a's length (or radius) is 1.5 times b's; k.value = 2 changes it
s.equal(line, circle)     # a radius as long as a line (and s.ratio(circle, line, value=0.5))
p.fixed = True            l.construction = True
s.unconstrained()         # the geometry that can still move (what's left for s.dof to reach 0)
s.solve().redundant       # constraints implied by others (fixing what's held already makes some)
```
Fixing is refused only if it conflicts (the geometry would have to move); `s.dof` never goes below
0, an over-constrained drawing shows in `s.solve().redundant`.

### Dimensions
`value=None` (the default) keeps the current size, as the Dimension tool does. A string is kept
as its expression (a sum, or using parameters) and followed, as `d.value = "..."` would.
`label=` is the label's offset from the dimension's anchor.

```python
s.distance(l)                 # a line's length
s.distance(p, q, value=25)    s.distance(p, line)
s.horizontal_distance(p, q)   s.vertical_distance(l)
s.radius(arc)                 s.diameter(circle, value=12)
s.distance(l, value="w / 2")  # following a parameter from the start
s.angle(l1, l2, value=30)     # degrees, from l1 to l2
d.value = 40                  # re-solves; ValueError if impossible
d.value = "120 / 3"           # a sum: kept as d.expression, to edit again
d.label = (0, -8)
d.driven = True               # driven: measures only (d.value follows the drawing); False: holds it again
# (a dimension added that would over-constrain the drawing is added driven)
```

### Parameters
Named values for dimensions to follow. A parameter's expression may use other parameters;
a dimension's may use parameters (not other dimensions). Changing a parameter works out again
everything using it and re-solves. Names are letters, digits and `_`, matched ignoring case.
```python
s.parameter("width", 120)                # set (or add); returns its value
s.parameter("hole", "width / 10")        # using another
s.parameter("width")                     # read: 120.0
d.value = "width / 2 + 3"                # the dimension follows it
d.expression                             # "width / 2 + 3" (None for a plain value)
d.value = 60                             # a plain value again
d.to_parameter("span")                   # a new parameter from a dimension: it then uses it; from a
                                         # driven one, a driven parameter (always what it measures)
s.rename_parameter("width", "w")         # and every expression using it
s.delete_parameter("hole")               # refused while something uses it
s.parameters                             # each with .name, .expression, .value
s.parameter("part", text="Flange A")     # a text parameter (or s.parameter("part", '"Flange A"'))
t = s.text("$part, ${width}mm, \\$5", (0, 0), 5)   # $name / ${name} in texts and annotations; \$ is a $
t.shown                                  # "Flange A, 120mm, $5" (t.text: as typed; an annotation's .shown too)
t = s.text("Title", (0, 0), height="h / 2")       # height, angle, spacing, min_thickness: a sum or parameters, followed
k = s.rectangular_pattern(items, count="holes", spacing="pitch")   # patterns follow them too
k = s.circular_pattern(items, s.origin, count="holes")              # (a count must come out whole)
k = s.set_pattern(k, spacing=12)         # a number: that setting is a plain value again
o.value = "gap"                          # an offset's distance (a pattern's value: its spacing or angle)
```
In the app, the **Parameters** panel lists them; type a name into a dimension, or into a pattern's or
offset's number boxes, to use one (they then show ƒ). Unknown names, loops (`a` using `b` using `a`) and values a dimension can't have are
refused, with nothing changed.
### Trimming and corners
`near` is where you would click; it picks the part of the curve that's meant.

```python
s.trim(curve, near=(x, y))          # remove the piece around near, up to the crossings
s.extend(line_or_arc, near=(x, y))  # stretch the nearer end to the next curve
s.break_curve(curve, near=(x, y))   # split at the crossings around near; returns the pieces
arc = s.fillet(l1, l2, 5)           # lines/arcs sharing a corner; originals become construction
arc = s.fillet(a, b, 5, near=((x1, y1), (x2, y2)))   # crossing curves: say which sides to keep
arc = s.fillet(l1, l2, "r")         # its radius dimension follows a parameter (chamfer: distance too)
arcs = s.fillet_corners(rect, "r")  # every corner of a chain (a rectangle's sides, in order): each
                                    # rounded between the solid pieces the one before left
cut = s.chamfer(l1, l2, 5)                 # equal distances
cut = s.chamfer(l1, l2, 5, distance2=8)    # two distances
cut = s.chamfer(l1, l2, 5, angle=30)       # distance + angle
```

### Moving things
```python
s.drag([p, q], dx, dy)        # like dragging with the mouse; constraints still hold
p.move_to(x, y)
s.drag_edge(circle, (x, y), dx, dy)   # grab a rim: resizes a free circle
s.move(items, dx=10, dy=0)            # rigidly, dragging the real geometry (attached things follow)
s.move(items, angle=30, about=(x, y)) # turn (then shift by dx, dy if given)
s.scale(items, 2, about=(x, y))       # dimensions between the items scale too
```

### Copies, mirrors, patterns and offsets
Copies made with `copy`/`paste` are independent; `mirror`, the patterns and `offset` stay linked to
their originals: edit the original and the copies follow. A pattern or offset is one feature
constraint `k`; set `k.value` (spacing, total angle, or distance) to move the copies, and delete
`k` to unlink them.

```python
new = s.copy(items, dx=50, dy=0, angle=0, about=(0, 0))  # with the constraints among them
images = s.mirror(items, line)          # symmetric constraints; points on the line are shared
k = s.rectangular_pattern(items, count=4, spacing=10, angle=0, count2=2, spacing2=15)
k = s.rectangular_pattern(items, count=3, spacing=10, symmetric=True)   # 3 each way (5 in all)
k = s.rectangular_pattern(items, count=2, count2=3, spacing2=-8)        # rows below, not above
k = s.circular_pattern(items, s.origin, count=6, angle=360)   # a full turn spaces them evenly
k = s.circular_pattern(items, s.origin, count=8, angle=157.5)  # less: angle is from the first to the
                                        # last (8 every 22.5 degrees); 360/count apart for a full turn
k.value = 12                            # spacing (rectangular) or total angle (circular)
k = s.set_pattern(k, count=5)           # a new count remakes the copies: use the returned pattern
k.sources, k.copies                     # originals, and per copy the matching items
o = s.offset(curve, 2, toward=(x, y))   # one curve offsets its whole chain; or pass a list
o = s.offset(curve, "gap", toward=(x, y))   # the distance following a parameter
o = s.offset(curve, 2, both_sides=True, caps=True)  # both sides, ends closed with half circles
o.value = 3                             # the distance; the originals stay put
s.chain(curve)                          # the curves joined end to end with it
data = s.extract(items)                 # JSON, as the clipboard holds it (geometry, texts, annotations)
pasted = s.paste(data, at=(x, y))       # centred at (x, y), into the active sublayer; parameters reused by name
```

### Dividing a line
Points along a line that stay at their places on it as it moves or stretches (the Divide tool).
Evenly, or by a ratio of the gaps from the line's start (`p1`) to its end: `3:2:1` makes two
points with the biggest gap first; `reversed=True` measures from the end instead.

```python
d = s.divide(line, count=3)                       # 3 points, 4 equal gaps
d = s.divide(line, ratio="3:2:1")                 # or ratio=[3, 2, 1]
d = s.divide(line, ratio="3:2:1", reversed=True)  # biggest gap at p2's end
d.copies[0]                                       # the points, in order from the start
d = s.set_divide(d, reversed=False)               # same number of points: the same divide
d = s.set_divide(d, count=5)                      # a new count remakes the points: use the returned one
```

### Text
Text sits in a box (a construction rectangle you can dimension), along a curve, or at a point, so it
can be constrained and dragged like other geometry. Its letters come from the font and are kept with the sketch (files open, and
export, where the font isn't installed).

```python
app.fonts("script")                       # installed families containing "script"
t = s.text("Hello", (10, 20), height=8, font="Arial")   # height: capital letters, mm
t = s.text("Hello", p, angle=30, bold=True, italic=False, color="#202020")
t = s.text("Scribble", p, font="Segoe Script", outline="merged")      # overlapping strokes joined
t = s.text("Scribble", p, font="Segoe Script", outline="silhouette")  # only the outside edge
t = s.text("Thin", p, font="Ink Free", min_thickness=0.8)  # parts narrower than 0.8 mm thickened
s.edit_text(t, text="Hi", height=10)      # any of the settings; the letters are remade
t = s.text("In a box", box=((0, 0), (60, 30)), align="center", valign="middle")
                                          # a construction rectangle the text sits in (top left by
                                          # default) and follows; t.box: its corners
t = s.text("Two\nlines", p, align="center", valign="top")  # which part sits on p
t = s.text("Spaced", p, spacing=20, flip_h=True)   # % of the size between letters; mirrored
t = s.text("Round we go", path=circle, align="center")  # along a line/arc/circle, following it
                                          # (align: its start/middle/end; a circle: its top)
t.anchor, t.contours, t.bounds            # its point; its outline as loops of (x, y); extent
t = s.text("Done", (10, 20), 5, fixed=True)   # held where it's put: its anchor (a box: two corners)
                                          # isn't left free, so a finished drawing comes to s.dof == 0
```
### Appearance (strokes)
How curves look in the finished drawing; the solver ignores it. Curves without a stroke draw as
plain sketch geometry.

```python
s.stroke(curves, color="#ed1c24", width=0.5, dash="dashed")  # any of these; the rest stay as they are
s.stroke(line, color=(0, 162, 232, 128))      # (r, g, b[, a]) works too
s.stroke(circle, width=0)                      # 0 (or "hairline") = always 1 pixel
s.stroke(outline, width="none")               # no line in the finished drawing (presentation, SVG):
                                               # e.g. a fill without an outline; still bounds fills
s.clear_stroke(curves)
line.stroke                                    # {'color': '#ed1c24', 'width': 0.5, 'dash': 'dashed'} or None
app.presentation = True                        # see the drawing as it will look
```
Line styles: `solid`, `dashed`, `dotted`, `dash_dot`, `dash_dot_dot`. Widths are millimetres on
the drawing. Copies, mirrors, patterns, offsets and trimmed or filleted pieces keep their stroke.

### Appearance (fills)
A fill colours the closed area around a point, like a paint bucket; islands inside it (a hole in
a plate) stay unfilled, and construction geometry doesn't count as an edge. The area is found
from the geometry each time, so a fill follows its outline, and one whose outline is opened waits
(`broken`) until it's closed again.

```python
f = s.fill(at=(5, 5), color="#ffc90e")   # ValueError if (5, 5) isn't enclosed (says where the
                                         # nearest loose end is, and its gap to the next; s.loose_ends())
fs = s.fill(at=[(5, 5), (25, 5)])        # a list of places: each area, in one go (a list of fills)
import setsquare
g = setsquare.linear(["#ff0000", "#0000ff"], p, q)       # from point p to point q (or (x, y) pairs:
s.fill((5, 5), g)                                        # fixed construction points made there)
g = setsquare.linear([(0, "#fff"), (0.3, "#888"), (1, "#000")], (0, 0), (40, 0), spread="reflect")
g = setsquare.radial(["#ffffff", "#000000"], circle, focal=p)   # from the centre out to the circle
s.stroke(curves, color=g)   s.text("Hi", p, color=g)          # strokes and text take them too
h = setsquare.hatch("ANSI31", angle=0, scale=2, width=0.1)   # built in: setsquare.hatch_patterns()
h = setsquare.hatch("mine", lines=[(45, 0, 0, 0, 3), (135, 0, 0, 0, 3)])   # angle, x, y, dx, dy[, dashes]
s.fill((5, 5), "#202020", hatch=h)                       # the area drawn with its lines instead
f.color = "#22b14c"                      # (filling the same area again recolours it too)
f.area, f.boundary, f.broken, f.at
s.fills                                  # bottom to top
s.loose_ends()                           # curve ends that meet nothing: where an outline is open
s.delete(f)
```

### Reference images and tracing

```python
im = s.image("plan.png", at=(0, 0), width=200)   # a picture to draw over (kept in the drawing)
s.edit_image(im, angle=5, opacity=0.4)            # placement, flips, visible
r = s.trace(im, area=((x0, y0), (x1, y1)),        # (two opposite corners on the drawing; else all)
            pick="dark", threshold=None,          # (None: found, Otsu); or pick="light"; or
                                                  # pick="color", color="#c8883a", closeness=20 (Lab)
            blur=0, close=0, despeckle=8,         # (pixels: smoothed; gaps closed; specks left out)
            smoothness=1.0,                       # 0 corners .. 1.33 curves
            simple=True, tolerance=1.0,           # lines, arcs, circles within tolerance (pixels)
            curves="arcs",                        # or "splines": curves between lines tangent splines
            level=0,                              # degrees: lines nearly level/upright constrained so
            subpixel=True,                        # the edge found between pixels
            fill=False)                           # unfilled; True: the traced colour; or a colour
r   # {"sublayer": "Trace", "lines": 12, "arcs": 8, "circles": 1, "splines": 0, "threshold": 131,
    #  "worst": 0.4, "rms": 0.1 (pixels: how far it strays from the edge), "worst_mm": 0.04, ...}
```
Tracing (Potrace) makes unconstrained geometry in a new sublayer of the image's layer, recorded as
this one call; the sublayer notes how: `s.sublayer.info` (`{"Made by": "Trace Image", "Image": ...,
"Threshold": ..., "Command": "s.trace(...)"}`; any sublayer's, empty if nothing's noted).

### Origin and axes
`s.origin`, `s.x_axis` and `s.y_axis` are fixed and permanent. Use them like any point or line:
`s.angle(s.x_axis, l, value=30)`, `s.distance(p, s.y_axis, value=5)`, `s.coincident(p, s.x_axis)`.
They aren't included in `s.entities` and the other lists.

### Sublayers
Everything (geometry, constraints, dimensions, texts) belongs to a sublayer; new items go to the
active one. All sublayers are solved together, so an item in one can be constrained to items in
another, and fills see the curves of every sublayer. In the app only the active sublayer is
selectable and editable; the others show faded, for snapping and constraining to (the Browser dock
on the left switches, hides, renames, reorders and deletes them).
```python
s.sublayers                       # in order: Sublayer handles
s.sublayer                        # the active one; s.sublayer = "Walls" (or a handle) switches
l = s.add_sublayer("Walls")       # becomes active; names are kept unique
l.name = "Outer"  l.visible = False  l.active  l.items
s.rename_sublayer("Outer", "Walls")   s.show_sublayer("Walls", False)
s.move_sublayer("Walls", 0)           # to that place in the order
s.move_to_sublayer([c, l2], "Walls")  # curves take their points; constraints wholly on them come too
s.delete_sublayer("Walls")            # and everything in it (not the last one)
item.sublayer
```
### Layers and projections
Layers sit above sublayers: each is a sketch of its own, drawn over the layers after it in
`s.layers` (the first is on top). Nothing in a layer may refer to another layer's geometry (lines,
constraints and texts on it are refused), except through **projections**: linked copies made with
`s.project`, which stay where their originals are (fixed), follow them when they change, and start
as construction (make them solid to bound fills). If an original is deleted its copies stay put,
unlinked. Fills are found per layer. The origin and axes are in every layer.
```python
s.layers                          # top first
s.layer                           # the active one; s.layer = "Top" (or a handle) switches
top = s.add_layer("Top")          # on top, with one sublayer; becomes active
top.name = "Detail"  top.visible = False  top.active  top.sublayers  top.fills
s.rename_layer("Detail", "Top")   s.show_layer("Top", False)   s.move_layer("Top", 1)
s.delete_layer("Top")             # and everything in it (not the last one)
# Folders: layers next to each other, shown together in the Browser (only to keep things tidy;
# they don't change how anything is drawn or solved, and don't hold folders). A folder's layers
# stay next to each other: a layer moved into the middle of one joins it, one moved away leaves.
f = s.add_folder("Parts", ["Bracket", "Bolts"])   # layers next to each other, in no folder
f.name  f.layers  f.visible = False                  # all its layers hidden (shown: any is)
top.folder                                        # its folder, or None
s.step_layer("Top", -1)           # as Move Up (1: Down): out of its folder at its end, into one beside it
s.step_folder(f, 1)               # the folder past the layer or folder below it
s.set_layer_folder("Top", f)      # into it (to just after its layers); None: out of its folder
s.rename_folder(f, "Kit")  s.delete_folder("Kit")    # its layers stay
s.folders
copies = s.project([l13, c14])    # into the active layer; points they share are projected once
k.projected  k.linked  k.source   # a copy, whether it still follows, its original
s.break_link([copy])              # ordinary geometry again
item.layer
```
`s.sublayers` is the active layer's. Sublayer names are unique within a layer; where two layers
have one of the same name, `"Layer/Sublayer"` says which.
### Reading
```python
s.origin, s[12], s.points, s.lines, s.circles, s.arcs, s.entities, s.constraints, s.dimensions
p.x, p.y, p.pos     l.p1, l.p2, l.length     c.center, c.radius     a.start, a.end, a.radius
k.type, k.refs, k.value, k.is_dimension, k.is_feature      item.id, item.name, item.exists
s.dof                 r = s.solve()  ->  r.ok, r.dof, r.conflicting, r.redundant, r.fully_constrained
e.fully_constrained
```

### Annotations (dimensions and notes on the drawing)
Driven: they measure the geometry and never change it. They're shown in presentation view and
exported (SVG, PDF, DXF; `dimensions=False` on an export leaves them out).
```python
n = s.annotate("horizontal", line, at=(20, -8))       # also "aligned", "vertical" (two points, a point and a line, or a line)
s.annotate("diameter", circle, text="2× Ø<> THRU")     # <> is the value; "radius", "angle" ([l1, l2], flip=0-3)
s.annotate("arc_length", arc)
s.annotate("ordinate", point, origin=corner)           # "X40.00  Y20.00" from corner (or the origin); text: <> both, <x>, <y>
s.annotate("leader", curve, along=0.5, text="Polish")  # or a point; or tip=(x, y) with no refs
s.annotate("center_mark", circle)                      # a cross at the centre (circle, arc, ellipse or point), and centre lines
s.annotate("center_mark", arc, lines=False, text_height=1.5)   # the cross alone; text_height: its arms (2.5 mm)
#   decimals= (None: the drawing's), text_height= (3.5 mm), width= (0.25 mm), color= (none: black when exported, like curves without a stroke; "none" takes it off), font=
s.annotate("horizontal", line, tolerance="deviation", upper=0.1, lower=-0.05, font="Arial")
#   tolerance: "none", "symmetric" (upper only), "deviation" or "limits"; upper/lower: numbers or strings ("tol * 2")
#   (tolerances show as many decimals as they need, at least the dimension's)
a.bounds                                               # (x0, y0, x1, y1): lines, arrows and text in its font
s.edit_annotation(n, at=(20, -12), decimals=3)         # any of annotate's settings
n.kind, n.refs, n.value, n.label, n.at, n.text, n.decimals, n.text_height, n.width, n.color, n.lines   # (an ordinate's value: (x, y))
s.annotations                                          # all of them
s.dimension_decimals = 1                               # the drawing's (2 to start with)
```

### Measuring
What the Measure tool shows. Nothing is changed.
```python
s.measure_length(curve)            # mm; a list of curves: their total (exact for arcs, ellipses, splines)
s.measure_angle(line1, line2)      # degrees between two lines as drawn (a corner's inside, a taper's narrow one); 0 if parallel
s.measure_between(a, b)            # (distance, dx, dy) from a to b: points, or (x, y)
s.measure_area(at=(x, y))          # mm^2 of the closed area there, its holes taken off; None if not enclosed
```

### Parts: drawings into drawings
Part of a drawing saved as a `.setsq` of its own, and a `.setsq` brought into another drawing with
everything it has (constraints, dimensions, patterns, strokes, fills, text, annotations, images,
layers, parameters). Nothing stays linked: once in, it's ordinary geometry. Its command history is
left behind, and it's refused (`ValueError`, naming them) if any of its parameters' names are
already used in the drawing.
```python
doc.save_part(path, items=[l1, c4])              # what it's built on, and the constraints, fills and
doc.save_part(path, sublayers=["Holes"])         #   annotations among it, and the parameters it uses
doc.save_part(path, layers=["Bracket"])          # (it stays where it is; layers keep their names)
s.import_file("part.setsq", into="new_layer")    # its layers as they are (more than one: in a folder
                                                 #   named after the file); "new_sublayer", "sublayer"
s.import_file("part.setsq", placement="center", at=(100, 50))
#   moved: what was on its origin (and axes) is on a point of its own (and level/upright lines
#   through it), free to be put where it's wanted. What was on its page's frame (lines from a
#   page corner, say) goes onto this drawing's, where it's left in place on a page the same; else
#   onto a construction frame of its own there (fixed; moved, held level with that point)
```
In the app: **File → Save Selection As…**, **Save As File…** on a layer or sublayer in the
Browser, and **File → Import…** for `.setsq` files.

### Document and window
```python
doc.save(path)  doc.open(path)  doc.new()  doc.undo()  doc.redo()  doc.path  doc.modified
doc.pages  doc.page                     # the pages' names, in order; the one shown (`s` is its drawing)
doc.show_page("Template")               # by name or index; doc.add_page(name=None), doc.duplicate_page(page),
doc.rename_page(page, name)  doc.delete_page(page)  doc.move_page(page, to)  doc.import_pages(path)
doc.export_svg(path, fills=True, undecorated=True, construction=False, margin=2)  # as presentation view, in mm
doc.export_dxf(path, styles=True, construction=False, fills=True)  # exact geometry, DXF 2004, mm
doc.export_pdf(path, fills=True, undecorated=True, construction=False, margin=2)  # every page, true size; text selectable
doc.export_image(path, dpi=300, transparent=False, quality=92)  # .png or .jpg, as the PDF draws it
                                         # (and fills=, undecorated=, construction=, margin=, page=, dimensions=)
#   (text_as_outlines=True on any of them: text as its letters' shapes)
doc.to_svg(...), doc.to_dxf(...)                       # the same, as strings
s.set_page("A4", orientation="landscape", color="#ffffff")  # a page (s.page: it, or None)
s.clear_page(color="#ffffff")   # no page; color: a background round the drawing (s.background)
doc.history      # the commands that built the sketch, one per edit (saved in the .setsq; undo
                 # takes commands off); run them in a new sketch to rebuild it
doc.to_json()
app.fit()  app.tool = "line"  app.message("hi")   # needs the UI
app.selection = [l, c]                   # (without a window: kept for the script)
v = app.ask("Spur gear", "An involute gear",          # a form; None if cancelled
            module=1.0, teeth=20, metric=True, name="G1", profile=["standard", "stub"])
#   each field's kind from its default: float a number box (sums and parameters worked out), int a
#   whole number, bool a tick box, str text, list a choice (the first the default). Remembers what
#   was entered last (this session), except in fields named by fresh=["x", "y"] (defaults worked
#   out just now, say from the selection). In setsquare-cli (no window) it returns the defaults.
```

`app.tool` accepts the tool names, which follow the API names:
- Geometry: select, line, point, project, rectangle, rectangle_3point, rectangle_center, circle, circle_2point, circle_3point, circle_tangent2, circle_tangent3, arc, arc3, arc_tangent
- Polygons and slots: polygon_inscribed, polygon_circumscribed, polygon_edge, slot, slot_overall, slot_center_point, arc_slot, arc_slot_3point
- Dimensions and constraints: dimension, coincident, horizontal_vertical, parallel, perpendicular, tangent, equal, midpoint, concentric, symmetric, collinear, fix

## Tests
Each `tests/scripts/test_*.py` is a CTest test run through `setsquare-cli`. The GUI test
*"Replaying recorded UI actions reproduces the sketch"* drives the real tools, replays what they
recorded, and checks the result is identical. It's there to keep "the UI and Python can do the
same things" true.
