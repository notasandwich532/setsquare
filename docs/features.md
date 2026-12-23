# Setsquare features

Every tool and feature in Setsquare: what it does, how it's used, and what its panel offers.
For driving the app from Python, see [scripting.md](scripting.md).

Keyboard shortcuts are shown in brackets after a tool's name. Tools with settings open a
**panel** on the canvas. While a tool is active, the status bar always says what to click next.
Right-click the canvas for your most recently used tools.

## Contents

- [The basics](#the-basics)
- [Drawing](#drawing)
- [Modifying](#modifying)
- [Copying, moving and patterns](#copying-moving-and-patterns)
- [Constraints](#constraints)
- [Dimensions and parameters](#dimensions-and-parameters)
- [Appearance](#appearance)
- [Annotating and measuring](#annotating-and-measuring)
- [Pages](#pages)
- [Layers, sublayers and folders](#layers-sublayers-and-folders)
- [Reference images](#reference-images)
- [Files: open, import, export and parts](#files-open-import-export-and-parts)
- [Scripting and macros](#scripting-and-macros)
- [Menus and shortcuts at a glance](#menus-and-shortcuts-at-a-glance)

---

## The basics

Setsquare is a parametric 2D drawing app. Everything you draw is **geometry** (points, lines,
arcs, circles, ellipses, splines) held in place by **constraints** (horizontal, tangent, equal...)
and **dimensions** (lengths, radii, angles). The solver keeps all of them true as you drag and edit.

- **Colours of geometry.** Blue geometry can still move; white is fully constrained (it can't move
  any more); red is in conflict (two constraints disagree).
- **Snapping.** While drawing, the cursor snaps to points, midpoints, centres and curves, and to
  horizontal and vertical lines. The constraint a snap implies is added for you.
- **Construction geometry** (Sketch → Toggle Construction, `X`) is dashed reference geometry. It
  helps build the drawing but isn't part of it: it isn't shown in presentation view or exports, and
  doesn't bound fills.
- **The origin and axes** are fixed and in every layer. You can snap and constrain to them.
- **Undo** (`Ctrl+Z`) and **Redo** (`Ctrl+Y`) cover every edit. A drawing is autosaved, and offered
  back if the app closes unexpectedly.

### <img src="../icons/select.svg" width="24" alt=""> Select (`Esc`)

Click to select (Shift adds to the selection). Drag geometry to move it; the solver keeps its
constraints. Drag on empty space for a box: left to right takes what's fully inside, right to left
takes everything it touches. Double-click a dimension to change its value, a pattern or divide to
edit it, or text to edit it. Delete removes what's selected.

---

## Drawing

### <img src="../icons/line.svg" width="24" alt=""> Line (`L`)

Click the start, then each next point: lines chain end to end. Esc, right-click or double-click
ends the chain.

### <img src="../icons/rectangle.svg" width="24" alt=""> Rectangles

| Tool | How |
|---|---|
| <img src="../icons/rectangle.svg" width="24" alt=""> **2-Point Rectangle** (`R`) | Click one corner, then the opposite corner. |
| <img src="../icons/rectangle_3point.svg" width="24" alt=""> **3-Point Rectangle** (`Alt+R`) | Click the first corner, the second (which sets the angle), then the width. |
| <img src="../icons/rectangle_center.svg" width="24" alt=""> **Center Rectangle** (`Shift+R`) | Click the centre, then a corner. |

Rectangles come with their horizontal/vertical (or parallel and perpendicular) constraints.

### <img src="../icons/circle.svg" width="24" alt=""> Circles

| Tool | How |
|---|---|
| <img src="../icons/circle.svg" width="24" alt=""> **Center Circle** (`C`) | Click the centre, then a point for the radius. |
| <img src="../icons/circle_2point.svg" width="24" alt=""> **2-Point Circle** | Click the two ends of a diameter. |
| <img src="../icons/circle_3point.svg" width="24" alt=""> **3-Point Circle** | Click three points it passes through. |
| <img src="../icons/circle_tangent2.svg" width="24" alt=""> **2-Tangent Circle** | Pick two lines, circles or arcs, then click to place it; the mouse sets the radius. |
| <img src="../icons/circle_tangent3.svg" width="24" alt=""> **3-Tangent Circle** | Pick three lines, circles or arcs, then click the side it goes on. |

### <img src="../icons/arc.svg" width="24" alt=""> Arcs

| Tool | How |
|---|---|
| <img src="../icons/arc.svg" width="24" alt=""> **Center Point Arc** (`A`) | Click the centre, the start (which sets the radius), then the end. The sweep follows the mouse. |
| <img src="../icons/arc3.svg" width="24" alt=""> **3-Point Arc** (`Shift+A`) | Click the start, the end, then a point it passes through. |
| <img src="../icons/arc_tangent.svg" width="24" alt=""> **Tangent Arc** | Start at the end of a line or arc; the arc carries on tangent to it. Click its end. |

### <img src="../icons/ellipse.svg" width="24" alt=""> Ellipse

Click the centre, then the end of one axis (its direction and half-length), then a point that sets
the other axis.

### <img src="../icons/spline.svg" width="24" alt=""> Splines

| Tool | How |
|---|---|
| <img src="../icons/spline.svg" width="24" alt=""> **Fit Point Spline** | A smooth curve through the points you click. |
| <img src="../icons/spline_control.svg" width="24" alt=""> **Control Point Spline** | A smooth curve pulled towards the points you click. |
| <img src="../icons/involute.svg" width="24" alt=""> **Involute** | The involute of a circle (a gear tooth's flank): click the circle's centre, then where it leaves the circle, then wind it out: it unwinds the way you move round the centre, a turn for each time round (the label shows how far), and ends at its point nearest the mouse. |

Enter or double-click finishes a spline; click the first point to close it; Backspace takes the last point back.

An involute is exact, not an approximation: its end is kept on it as you drag. The Dimension tool
gives it three sizes, by where you put the label: inside its circle, its **base radius**; by its
end, the **spacing of its turns** (2π × the base radius: its turns are parallel, that far apart);
anywhere else, **how far it's unwound** (degrees, any number of turns: 720° is two). Setting the
angle unwound winds it along the same curve; setting the spacing or radius keeps it unwound as far,
so a spiral is two numbers (a parameter of turns, say). It trims, breaks, fillets, offsets, mirrors
(unwinding the other way) and fills like the other curves. Trimmed where it meets a circle
outside its own (a gear's root circle), it starts there. SVG and DXF have no involutes, so it's
exported as Bézier curves or a spline that keeps within about a millionth of its base radius.

### <img src="../icons/polygon_circumscribed.svg" width="24" alt=""> Polygons

| Tool | How |
|---|---|
| <img src="../icons/polygon_circumscribed.svg" width="24" alt=""> **Circumscribed Polygon** | Click the centre, then the middle of a side. |
| <img src="../icons/polygon_inscribed.svg" width="24" alt=""> **Inscribed Polygon** | Click the centre, then a corner. |
| <img src="../icons/polygon_edge.svg" width="24" alt=""> **Edge Polygon** | Click both ends of one edge, then the side the polygon goes on. |

| Input | |
|---|---|
| Sides | How many sides (3 to 64). You can also type the number on the canvas while drawing. |

### <img src="../icons/slot.svg" width="24" alt=""> Slots

| Tool | How |
|---|---|
| <img src="../icons/slot.svg" width="24" alt=""> **Center to Center Slot** | Click the centres of both rounded ends, then the width. |
| <img src="../icons/slot_overall.svg" width="24" alt=""> **Overall Slot** | Click both outer ends, then the width. |
| <img src="../icons/slot_center_point.svg" width="24" alt=""> **Center Point Slot** | Click the slot's centre, then one end's centre, then the width. |
| <img src="../icons/arc_slot_3point.svg" width="24" alt=""> **Three Point Arc Slot** | Click the start and end of the curved centreline, a point it passes through, then the width. |
| <img src="../icons/arc_slot.svg" width="24" alt=""> **Center Point Arc Slot** | Click the centre, the start of the centreline (its radius), the end, then the width. |

### <img src="../icons/point.svg" width="24" alt=""> Point (`P`)

Click to place a point. Placed on a curve or a midpoint, it's constrained there.

### <img src="../icons/text.svg" width="24" alt=""> Text

Text is real geometry anchored to points, so it can be constrained and dragged. It's drawn from the
font's own outlines and kept in the file, so it looks the same on a computer without the font.

| Input | |
|---|---|
| Type | **Text box** (click two corners; the text fits inside it), **Along a path** (click a curve, or several joined end to end) or **At a point**. |
| Corner / Opposite corner / Path / Position | Where it goes, for the chosen type. |
| Text | What it says. Enter starts a new line; Ctrl+Enter (or OK) places it. |
| Font, Bold, Italic | The typeface. |
| Height | How tall the capital letters are, in mm. |
| Character spacing | Extra space between letters, as a share of the font size. |
| Angle | Which way the baseline runs. |
| Alignment, Vertical | Left/centre/right, and top/middle/bottom (along a path: which side of the curve). |
| Flip horizontally / vertically | Mirror the text. |
| Wrap text | Text box only: break lines between words to fit the box's width. |
| Box height | **Fixed**, or **Fits the text** (the box grows or shrinks with it). |
| Outline | **As designed**, **Merged** (overlapping strokes joined; holes like an "o" kept) or **Silhouette** (outside edge only). Useful for cutting. |
| Min thickness | Thickens any part of the letters thinner than this (e.g. for laser cutting). |

### <img src="../icons/project.svg" width="24" alt=""> Project

Click geometry in another layer to bring a linked copy into the layer you're editing. The copy is
fixed construction geometry that follows the original. Double-click takes a whole chain.
Sketch → Break Link turns a copy into ordinary geometry.

---

## Modifying

### <img src="../icons/fillet.svg" width="24" alt=""> Fillet (`F`)

Click two curves near the corner to round it.

| Input | |
|---|---|
| Radius | The fillet's radius. |

### <img src="../icons/chamfer.svg" width="24" alt=""> Chamfers

| Tool | Inputs |
|---|---|
| <img src="../icons/chamfer.svg" width="24" alt=""> **Equal Distance Chamfer** | **Distance**: how far back along each curve the corner is cut. |
| <img src="../icons/chamfer_2distances.svg" width="24" alt=""> **Distance-Distance Chamfer** | **Distance 1**, **Distance 2**: a different distance along each. |
| <img src="../icons/chamfer_angle.svg" width="24" alt=""> **Distance-Angle Chamfer** | **Distance** along the first, and the cut's **Angle**. |

Click two curves near the corner.

### <img src="../icons/trim.svg" width="24" alt=""> Trim (`T`) and <img src="../icons/trim_construction.svg" width="24" alt=""> Trim to Construction (`Shift+T`)

**Trim**: click the part of a curve to remove (between the curves that cross it), or drag across
several. **Trim to Construction** turns that part into construction geometry instead of removing
it. A line partly trimmed this way still counts as the whole line for Equal constraints.

### <img src="../icons/extend.svg" width="24" alt=""> Extend

Click near the end of a line or arc to extend it to the next curve. Elliptical arcs and spline
pieces extend along their curve.

### <img src="../icons/break.svg" width="24" alt=""> Break

Click a curve to split it where other curves cross it. A broken line still counts as the whole
line for Equal constraints.

---

## Copying, moving and patterns

These tools show handles on the canvas as well as their panel. Adjust either, then **OK** (Enter).
Esc cancels.

### <img src="../icons/move.svg" width="24" alt=""> Move/Copy

| Input | |
|---|---|
| Objects | The curves and texts to move. |
| Rotate about | The point to turn about (none: their centre). |
| X distance, Y distance | How far to move them. |
| Angle | How far to turn them. |
| Create copy | Move a copy, leaving the originals. |

### <img src="../icons/scale.svg" width="24" alt=""> Scale

| Input | |
|---|---|
| Objects | What to scale. |
| Point | The point to scale about. |
| Scale factor | How much bigger (or smaller, below 1). Lengths in dimensions scale too. |

### <img src="../icons/mirror.svg" width="24" alt=""> Mirror

| Input | |
|---|---|
| Objects | What to mirror. |
| Mirror line | The line (or axis) to mirror across. The copies stay symmetric to the originals. |

### <img src="../icons/rectangular_pattern.svg" width="24" alt=""> Rectangular Pattern

Copies in rows and columns, kept tied to the originals: change the originals and the copies follow.
Double-click its symbol later to edit it.

| Input | |
|---|---|
| Objects | What to repeat (texts too). |
| Direction/s | A line for the first direction (or OK for the X and Y axes). |
| Distribution | **Extent** (Distance is the whole run) or **Spacing** (Distance is between copies). |
| Quantity, Distance, Direction | For each direction: how many, how far, and **One Direction** or **Symmetric** (both ways). |

### <img src="../icons/circular_pattern.svg" width="24" alt=""> Circular Pattern

| Input | |
|---|---|
| Objects | What to repeat. |
| Center point | The point to repeat around. |
| Type | **Full** (evenly round a whole turn) or **Angle** (spread over the total angle). |
| Quantity | How many, including the original. |
| Total angle | The angle they're spread over (Angle type). |

Quantity, spacing and angle can use [parameters](#dimensions-and-parameters).

### <img src="../icons/offset.svg" width="24" alt=""> Offset

A copy of curves at a set distance from them, which follows them as they change.

| Input | |
|---|---|
| Curves | The curves to offset. |
| Offset position | The distance (negative: the other side). |
| Direction | **One Side** or **Both Sides**. |
| Cap ends | Close an open curve's offset round its ends, like a slot. |
| Chain selection | Clicking a curve takes the curves joined to it end to end. |

### <img src="../icons/divide.svg" width="24" alt=""> Divide

Points along a line, evenly or by ratio. They stay in place as the line changes.

| Input | |
|---|---|
| Line | The line to divide. |
| Spacing | **Evenly** or **Ratio**. |
| Points | How many points (Evenly). |
| Ratio | The gaps, e.g. `3:2:1` (two points, biggest gap first). |
| Reverse | Start from the other end (or click the arrow on the canvas). |

### Copy and paste

Edit → Copy / Cut / Paste (`Ctrl+C` / `Ctrl+X` / `Ctrl+V`). Paste follows the cursor: click to
place, Esc when done. Everything goes into the sublayer you're editing, and what was pasted is left
selected.

What comes with a copy:
- The selected geometry, texts and annotations, with what they're built on.
- Constraints and dimensions among them, with their expressions. Parameters the expressions use
  come too; any the drawing already has (by name) are the drawing's, so a copy pasted into the same
  drawing stays tied to the same parameters.
- Fixed geometry stays fixed (where it's pasted).
- Strokes, fills whose whole outline is copied, and patterns whose copies are copied.
- Constraints to the origin and axes: the origin becomes a point of the paste's own, and the axes
  construction lines through it, held level and upright, across the pasted shape. Move that point
  to place the copy; whatever was tied to the origin comes with it.

Constraints to geometry that wasn't copied are left behind.

---

## Constraints

Pick the tool, then the geometry. Constraints show as small symbols on the canvas. The
**Constraints** panel (View → Constraints; hidden at first) lists them all; select one there or on the canvas and press Delete to remove it.
View → Show Constraints (`Ctrl+K`) hides or shows the symbols.

| Tool | What it does |
|---|---|
| <img src="../icons/coincident.svg" width="24" alt=""> **Coincident** (`O`) | Two points together, or a point on a curve. |
| <img src="../icons/horizontal_vertical.svg" width="24" alt=""> **Horizontal/Vertical** (`H`) | A line level or upright (whichever it's nearer), or two points level or above one another. |
| <img src="../icons/parallel.svg" width="24" alt=""> **Parallel** | Two lines parallel. |
| <img src="../icons/perpendicular.svg" width="24" alt=""> **Perpendicular** | Two lines at right angles. |
| <img src="../icons/tangent.svg" width="24" alt=""> **Tangent** | A line and a circle/arc, or two circles/arcs, touching smoothly. Works with ellipses and splines too. |
| <img src="../icons/equal.svg" width="24" alt=""> **Equal** (`E`) | Two lines the same length, two circles/arcs the same radius, or a circle/arc's radius as long as a line. |
| <img src="../icons/ratio.svg" width="24" alt=""> **Ratio** | One line (or radius) a set number of times another (a line and a radius too); type the number. |
| <img src="../icons/midpoint.svg" width="24" alt=""> **Midpoint** | A point at the middle of a line. |
| <img src="../icons/concentric.svg" width="24" alt=""> **Concentric** | Two circles/arcs sharing a centre. |
| <img src="../icons/symmetric.svg" width="24" alt=""> **Symmetric** | Two points (or lines, circles, arcs) mirror images across a line. |
| <img src="../icons/collinear.svg" width="24" alt=""> **Collinear** | Two lines on the same straight line. |
| <img src="../icons/fix.svg" width="24" alt=""> **Fix/Unfix** (`Shift+F`) | Lock geometry where it is (a padlock shows), or unlock it. Picked together, they're all fixed (or all freed, if all are fixed). Refused if fixing would conflict with constraints; constraints it makes redundant show in the status bar. |
| <img src="../icons/group.svg" width="24" alt=""> **Group** (`Ctrl+G`) | Hold curves and points rigidly together: they keep their places relative to each other, moving and turning as one. Click them (or drag a box), then Enter. |

---

## Dimensions and parameters

### <img src="../icons/dimension.svg" width="24" alt=""> Dimension (`D`)

Pick a line (its length), a circle or arc (its radius or diameter), an ellipse (near the axis to
measure), or two points or lines (the distance or angle between them). Move to place the label and
click. Where you place it decides horizontal, vertical or aligned. A box opens to type its value.
Double-click a dimension later to change it.

A dimension's value can be a number, a sum (`20 + 5`), or an expression using parameters
(`width / 2`). Sums and expressions are kept: double-click the dimension to edit the sum again.
They show **ƒ** before the value. Type just a number to make it a plain value again.

Right-click a dimension to:

- **Edit Value...**
- **Driven**: switch it between driving (it sets the size) and driven (it only measures). A driven
  dimension is red and in brackets, like `(30.00)`, and follows the drawing. Made driving again,
  it holds what it measures then.
- **Save as Parameter...**: a new parameter with its value (or sum); the dimension then uses it.
  On a driven dimension, **Save as Driven Parameter...** makes a parameter that is always what the
  dimension measures, for other dimensions and parameters to use. The drawing is solved again until
  they settle; something that changes what it follows itself, and so never settles, is refused.

A new dimension that would over-constrain the drawing is added driven, with a message, instead of
being refused.

### Parameters

The **Parameters** panel (View → Parameters; hidden at first) holds named values (`width = 120`, `hole = width / 10`). Dimensions,
patterns, offsets and a text's height, character spacing, angle and minimum thickness can use them; change a parameter and everything using it updates. Names are
letters, digits and `_`, and don't care about case.
Driven parameters show what they're driven by, in red, and can't be typed into.

**Text parameters**: put the value in double quotes (`part = "Flange A"`). Texts and annotations
show any parameter, text or number, by writing `$name`, or `${name}` when letters follow it
(`${width}mm`). Write `\$` for a `$` itself. They update when the parameter changes, and renaming
a parameter renames it in them too. A text parameter can use others (`title = "$part rev $rev"`),
but not in sums. Numbers show as dimensions do, without trailing zeros. A `$name` the drawing has
no parameter for is shown as typed.

---

## Appearance

Geometry has no colour of its own until you give it one. **Presentation view** (`V`) shows the
drawing as it will be exported: strokes and fills at full strength, no constraints, dimensions or
points. Picking a drawing or constraint tool goes back to sketch view.

### The colour bar

On the Appearance toolbar:

| Input | |
|---|---|
| Colour 1, Colour 2 | Colour 1 is for strokes, Colour 2 for fills. Click a palette colour to set the selected one (Shift: Colour 2); right-click it for Colour 2. |
| Custom colour | Pick any colour. Custom colours are added to the palette. |
| Line width | In mm on the drawing (type any size). **None**: no line in the finished drawing, e.g. for a fill without an outline. |
| Line style | Solid, dashed, dotted, dash-dot, dash-dot-dot. |
| Reset stroke | Take the strokes off the selected curves. |

### <img src="../icons/stroke_brush.svg" width="24" alt=""> Stroke Brush (`B`)

Click a curve to give it Colour 1 and the current line width and style. Double-click takes its
whole chain; drag a box for many (left to right: fully inside; right to left: touched). Ctrl
removes strokes; Alt+click picks a stroke up. Works on annotations too.

### <img src="../icons/fill.svg" width="24" alt=""> Fill (`G`)

Click inside a closed area to fill it with Colour 2. Ctrl+click removes a fill; Alt+click picks its
colour up. Fills follow their outline as the geometry changes. If an area isn't closed, red rings
show the loose ends.

### <img src="../icons/gradient.svg" width="24" alt=""> Gradient (`Shift+G`)

Colours blending across a fill, stroke or text. They're placed on geometry, so they follow it.

| Input | |
|---|---|
| Paint | What gets the gradient: a fill, a stroke or text. |
| Type | **Linear** (from a start point to an end point) or **Radial** (from a centre out to a circle, arc or ellipse). |
| Start, End / Shape, Focal | The geometry that places it. A focal point moves the first colour off-centre. |
| Colours | The colours along it. |
| Selected | The selected colour: its colour (click it, or a palette colour), where it is along the gradient, and its opacity. |
| Past the ends | **Pad** (the end colours carry on), **Reflect** or **Repeat**. |
| Width | A stroke gradient's line width. |

### <img src="../icons/hatch.svg" width="24" alt=""> Hatch (`Shift+H`)

Fill areas with a pattern of lines instead of solid colour, in Colour 2.

| Input | |
|---|---|
| Pattern | One of the built-in patterns. (Scripts can define their own, AutoCAD `.pat` style.) |
| Angle | Turns the pattern. |
| Scale | Sizes the pattern. |
| Width | The hatch lines' width (0: hairlines). |
| Areas | The areas hatched. Click an area to add it, again to leave it out. |

### <img src="../icons/reset_fill.svg" width="24" alt=""> Reset Fill

Click a filled area to take its fill (colour, gradient or hatch) off.

### <img src="../icons/eyedropper.svg" width="24" alt=""> Eyedropper (`I`)

Click anything coloured (a stroke, fill, text or a reference image) to take its colour as
Colour 1. Right-click takes it as Colour 2.

---

## Annotating and measuring

### <img src="../icons/annotate.svg" width="24" alt=""> Annotate (`Shift+D`)

Dimensions and notes drawn on the drawing. They measure geometry but never drive it, and they're
shown in presentation view and exported. Pick what to measure, then click where the label goes.
Click an existing one to change it.

| Input | |
|---|---|
| Kind | **Auto** (as the Dimension tool would), **Aligned**, **Horizontal**, **Vertical**, **Radius**, **Diameter**, **Angle**, **Arc length**, **Ordinate (X, Y)**, **Leader (note)** or **Centre mark**. |
| Origin | Ordinates only: the point x and y are measured from (default: the sketch's origin). Alt+click a point to pick it. |
| Text | What it says; `<>` stands for the measured value (e.g. `4× Ø<> THRU`). Empty: the usual for its kind. A leader's text is its note. |
| Decimals | Places after the point, or the drawing's. |
| Tolerance | Not for ordinates, leaders or centre marks. **Symmetric** (`50.00 ±0.10`, on its line), **Deviation** (`+0.10` over `-0.05`, smaller, after the value) or **Limits** (the largest over the smallest, smaller, in place of the value). |
| Upper, Lower | The tolerance's deviations, signed (usually upper above 0, lower below; symmetric: one, ±). A number, a sum, or using [parameters](#dimensions-and-parameters), which they then follow. |
| Font | The font its text is in. |
| Text height | The capital letters' height, in mm. For a centre mark this is **Size**: how far the cross's arms reach. |
| Line width | The annotation's line width. |
| Centre lines | Centre marks only: lines out from the cross to past the curve (off: the cross alone). |
| Drawing's decimals | How many places annotations show unless they set their own. |

Annotations have no colour until you give them one (the stroke brush, or Colour 1 while one is
being edited); then they export in black, as uncoloured curves do. Ctrl+click with the stroke brush
takes a colour off again.

**Centre marks:** pick **Centre mark** as the Kind, then click circles, arcs, ellipses or points.
Each click makes one. An arc's centre lines are drawn only where the arc is; an ellipse's follow
its axes.

### <img src="../icons/measure.svg" width="24" alt=""> Measure (`M`)

Measures without changing anything. The panel shows what applies:

| Readout | Click |
|---|---|
| Length | A curve. Ctrl+click adds more curves to the total. |
| Angle | Two lines (Ctrl+click the second): the angle between them as drawn, and the other side of it. |
| Distance, ΔX, ΔY | Two points. |
| Area | Inside a closed area, less its holes. |

Starting it with geometry selected measures that.

---

## Pages

A drawing can have several **pages**, each a drawing of its own: its own geometry, layers and page
setup. With more than one, they're listed at the top of the Browser; the Layers **+** button adds
the second (New Page, or Import File as New Pages).

- Click a page to show it. Double-click it (or F2) to rename it.
- The **+** button adds a new page, duplicates the one shown, or imports a file's pages. Right-click
  a page to rename, duplicate, move it up or down, or delete it.
- **Parameters are shared** by every page: change one and each page using it follows. A change that
  would break another page is refused, naming the page. A parameter used on another page can't
  be deleted. Renaming one renames it on every page.
- A driven parameter is measured on its own page; the others use what it last measured there.
- Undo goes back across pages, showing the page each edit was on. Adding, deleting, renaming and
  moving pages are undone too.
- The command history (File → Command History) is the whole file's: page operations are in it
  (`doc.add_page(...)`, `doc.show_page(...)`), so replaying it rebuilds every page.
- The **PDF** export has every page, each at its own size. The other exports are of the page shown.
- File → **Import as New Pages...** (or Import, with Into: New pages) brings another `.setsq`'s pages
  in as new pages, named after the file. Its parameters join the drawing's; where it shares a name
  with one here, the one here is kept.

A file with one page is the same as before, and an older version of Setsquare opens a file with
several as its first page.

---

## Layers, sublayers and folders

The **Browser** panel lists the drawing's structure. Each row has an eye (show/hide) and a marker
for the one being edited.

- **Layers** are separate sketches drawn over the ones below. Geometry in one layer can't refer to
  another's, except by [projecting](#-project) it. Fills are found per layer.
- **Sublayers** split a layer into parts edited one at a time. The others show faded, as
  references you can still snap and constrain to. All of a layer's sublayers solve together.
  Annotations get their own sublayer in each layer.
- **Folders** keep layers together in the Browser. They're only for organising: drawing and solving
  don't change. A folder's eye hides or shows all its layers. A folder's layers always stay next to
  each other; folders don't hold folders.

Right-click a row for its menu:

| Row | Menu |
|---|---|
| Layer | Edit This Layer, Hide/Show, Rename, Save As File…, Move Up/Down, New Folder With This Layer, Move Into Folder ▸ / Take Out of Folder, Delete. |
| Sublayer | Edit This Sublayer, Hide/Show, Rename, Move Selection Here, Info… (what's in it, and what made it: a trace's image, area and settings), Save As File…, Move Up/Down, Delete. |
| Folder | Hide/Show Its Layers, Rename, Save As File…, Move Up/Down, Remove Folder (Keep Its Layers). |

**Move Up / Move Down** on a layer steps it out of its folder at the folder's end, and into a folder
beside it. A folder moves as a block. Double-click a name (or F2) to rename it. The **+** button adds
a layer, sublayer or folder.

**Moving geometry to another sublayer or layer:** select it, right-click on it and choose
**Move To ▸** a sublayer (with more than one layer, under its layer), or **New Sublayer** in a layer
to make one and move it there. A sublayer's **Move Selection Here** in the Browser does the same.
A curve takes its points along, a text the points it sits on. Into another layer, since layers can't
refer to each other, the constraints tying it to what stays are dropped (the message says how many),
and a fill whose whole outline moves goes with it. A point still shared with a curve that isn't
moving stops it: select that curve too.

---

## Reference images

### <img src="../icons/image.svg" width="24" alt=""> Image

File → Insert Image adds a picture to draw over (like Fusion's canvas): PNG, JPEG, WebP, TIFF, GIF,
BMP and more. It's kept in the drawing
file but isn't part of the drawing: it isn't in presentation view or exports. Click an image (or
its row in the Browser) to place it.

| Input | |
|---|---|
| File | The picture. |
| Opacity | How strongly it shows (0–100%). |
| Width, Height | Its size in mm (they keep its proportions). |
| Angle | How far it's turned. |
| Centre X, Centre Y | Where it sits. You can also drag it on the canvas. |
| Flip | **Left-right** or **Upside down**. |
| Calibrate | Click two points on the image, then type the **Real distance** between them: the image is scaled to true size. |

### <img src="../icons/trace.svg" width="24" alt=""> Trace Image

Turns an image (or part of it) into geometry: the outlines of its dark parts, light parts, or a
colour. Where they fit it uses **lines, arcs and circles** (a rounded rectangle traces as four lines
and four arcs, a hole as a circle), and splines only where nothing simpler does. The geometry is
unconstrained, its lines and arcs ending on shared points, so it's easy to constrain by hand. It
goes into a new sublayer, **Trace**, of the image's layer, unfilled unless you tick Fill (then
filled with the traced colour). Calibrate the image first and the geometry comes out at true size.

Pick it on the toolbar (beside Insert Image) or from an image's row in the Browser (**Trace...**),
then **drag a box on the image** to trace only that part. The box stays, bright green: drag its
corners or sides to resize it, or its middle to move it (**Whole Image** in the panel traces all of
it again). Where the box cuts through a shape, its edge isn't traced: the outline is left open
there (and unfilled). The outline it would make shows as you change the settings, each piece
coloured by how closely it follows the picture's edge (blue: well within the tolerance, amber:
within it, red: past it), and the panel says the furthest it strays and the average. **OK** (Enter)
makes it.

The edge is found between pixels (where the picture changes, not on the pixels' staircase), arcs
are fitted to the points' real distances, and joints go where a line touches an arc: a 30 pixel
rounded corner comes out within about 1% of its radius, a quarter turn exactly.

| Input | |
|---|---|
| Trace | **Dark parts**, **Light parts** or **A colour** (click the image to pick it). |
| Find threshold, Threshold | The brightness (0–255) dark and light are split at: found from the picture (what best splits it in two), or set. |
| Colour, Closeness | The colour picked out, and how different a pixel may look and still count (about 2 is just noticeable, 10 clearly different, 50 another colour). |
| Smooth first | Blur the picture by this many pixels before tracing (for a photo's grain). |
| Close gaps | Close gaps up to about twice this many pixels wide (slots that narrow close too). |
| Ignore specks | Areas (and holes) smaller than this many pixels are left out. |
| Corners | 0: everything sharp corners; 1.33: everything curves. |
| Simple geometry | Lines, arcs and circles where they fit; off: splines between Potrace's corners. |
| Curves | **Arcs where they fit**, or **Tangent splines**: each curve between lines one spline, meeting them tangent (as you'd draw a fingertip between its sides; a spline that meets a line smoothly is made tangent to it either way). |
| Tolerance | How far (in pixels) a line, arc or circle may stray from the traced outline. |
| Level lines, Within | Off unless ticked: lines within this many degrees of level or upright get a Horizontal or Vertical constraint (and are squared up; what they meet follows). |
| Fill | Fill what's traced with its average colour (off at first). |

The trace is one step in the command history: an `s.trace(...)` with all its settings, which makes it again. Its sublayer keeps a note of the image, the area, the settings and what it made: right-click the sublayer in the Browser, **Info…**.

Tracing uses [Potrace](https://potrace.sourceforge.net) by Peter Selinger. Scripts: `s.trace(image, ...)`.

---

## Files: open, import, export and parts

### Drawings

`.setsq` files hold everything, including a history of the commands that built the drawing
(File → Command History). File → Open Recent lists recent drawings. On Windows, File → Open .setsq
Files with Setsquare sets up double-clicking.

**Page Setup** gives the drawing a page (A0 to A5, Letter, Legal, Tabloid or custom), portrait or
landscape, with or without a paper colour. The page's frame can be snapped and constrained to.
With no page (an endless canvas), the paper colour is a background: presentation view shows it as
a sheet round what's drawn, fading out into the grid, and exports are filled with it. Handy for
templates to print and cut out.

### Import (`Ctrl+I`)

Imports an SVG, DXF or Setsquare drawing.

| Input | |
|---|---|
| Into | **The sublayer being edited**, **a new sublayer**, or **a new layer** (a Setsquare file: **new layers**, as they are). |
| Placement | **As in the file**, **Centred in the view**, or (with a page) **On the page**. |
| Layers | SVG/DXF: each of its layers in a sublayer of its own. |
| Use its page | SVG: the file's page becomes the drawing's. |
| Curves | SVG/DXF Bézier curves come in **Exact** (a spline per piece) or **Smooth** (fewer splines, a hair off). |
| Pixels / Units | SVG pixel size (96, 90 or 72 to the inch), or DXF units if the file doesn't say. |

**Setsquare files** come in with everything: constraints, dimensions and expressions, patterns,
strokes, fills, text, annotations, images, layers and parameters. Once in, it's ordinary geometry
with no link back to the file. More than one layer goes into a folder named after the file.

- Its command history is left behind.
- It's refused, naming them, if any of its parameters' names are already used in the drawing.
- **Moved** (centred elsewhere): anything that was on its origin goes onto a point of its own (with
  level and upright construction lines if its axes were used), free to be placed where you want.
- What was on its **page's frame** goes onto your page's frame if it's left in place on the same
  page; otherwise onto a construction frame of its own.

### Parts: saving part of a drawing

**File → Save Selection As…** saves what's selected as a drawing of its own. **Save As File…** on a
layer, sublayer or folder in the Browser saves that. Import it into other drawings with File → Import.

A part takes what you chose plus what it's built on, the constraints, fills and annotations among
it, and only the parameters it uses. It stays where it was; layers and sublayers keep their names.

### Export (File → Export)

| Format | What you get | Options |
|---|---|---|
| **SVG** | The drawing as presentation view shows it, in mm, exact curves, layers kept. | Fills; Curves without a stroke (thin black); Construction (grey, dashed); The page (what's off it is cut off) or fitted round the drawing with a Margin; Text as outlines; Hatches as lines (for plotters and cutters); Dimensions and notes. |
| **DXF** | AutoCAD 2004, mm, every curve exact, on your layers. | Stroke colours, line styles and weights; Fills (solid and hatched); Construction (own layer, switched off); Text as outlines; Dimensions and notes. |
| **PDF** | Every page, each at true size, with real, selectable text. | As SVG. |
| **PNG / JPG** | A picture at any resolution: the page, or the drawing with a margin round it. | Resolution (dpi, showing the size in pixels); Transparent background (where there's no page colour); Fills; Curves without a stroke; Construction; Dimensions and notes. |

Curves you never gave a stroke export as thin black lines (unless unticked), and so do
annotations without a colour.

---

## Scripting and macros

Everything the app does can be done from Python. See [scripting.md](scripting.md) for the full API.

- **Script console:** type Python and see the result. With **Record UI actions** ticked, it shows
  each thing you do in the app as Python.
- **Macros → Run Script…** (`Ctrl+Shift+R`) runs a `.py` file as one undo step.
- **Macros → Save Recording as Macro…** turns a recorded session into a reusable macro.
- The macros folder's **plugins and macros** are listed at the bottom of the Macros menu (and found
  by the tool search, `S`). **Install Plugin...** copies one in; **Open Macros Folder** shows them
  on disk.
- A **plugin** is a script with a few comment lines at its top saying what it is: its `name`,
  `description`, the `menu` to list it in (a submenu of Macros), `version`, `icon`, and `toolbar: yes`
  for a button on the Plugins toolbar. It can ask for its values in a form (`app.ask`). Things like
  gears and cams are meant to be plugins, with the app as their engine.
- What a plugin makes stays **its**: right-click any of it for **Edit <name>...** (its form again,
  starting from what it was made with; what it made is replaced), **Run Again**, or **Make Plain**
  (keep it as ordinary geometry). A number typed into its form as a parameter or a sum (`n`,
  `m * 2`) is followed: change the parameter and the plugin runs again by itself, in the same undo
  step. (Constraints from your own geometry onto what it made are lost when it's replaced: let
  the plugin take where it goes as one of its values.)
- A plugin, macro or console command taking more than half a second shows a notice saying what's
  running, with **Cancel** (or Esc): it stops at once, and everything it did is undone. Until it's
  done or cancelled, the rest of the window waits.
- `setsquare-cli script.py` runs scripts without the window, for batch jobs.

---

## Menus and shortcuts at a glance

| Shortcut | Does |
|---|---|
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` | New, Open, Save, Save As |
| `Ctrl+I` | Import |
| `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) | Undo, Redo |
| `Ctrl+A` / `Delete` | Select All, Delete |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | Copy, Cut, Paste |
| `Esc` | Select tool (or cancel what's in progress) |
| `L`, `R`, `C`, `A`, `P` | Line, Rectangle, Circle, Arc, Point |
| `F`, `T`, `Shift+T` | Fillet, Trim, Trim to Construction |
| `D`, `O`, `H`, `E` | Dimension, Coincident, Horizontal/Vertical, Equal |
| `Shift+F`, `Ctrl+G` | Fix/Unfix, Group |
| `B`, `G`, `Shift+G`, `Shift+H`, `I` | Stroke Brush, Fill, Gradient, Hatch, Eyedropper |
| `Shift+D`, `M` | Annotate, Measure |
| `V` | Presentation view |
| `X` | Toggle construction |
| `Home` | Fit all |
| `Ctrl+K` | Show/hide constraint symbols |
| `S` | Search for a tool by name |
| `F12` | Performance stats |
| Right-click the canvas | Recent tools |
