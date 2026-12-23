#pragma once

#include "Style.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace core
{

class SketchError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// ---------------------------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------------------------

struct Point
{
    double x = 0.0;
    double y = 0.0;
    bool operator==(const Point&) const = default;
};

struct Line
{
    Id p1 = kNoId;
    Id p2 = kNoId;
    bool operator==(const Line&) const = default;
};

struct Circle
{
    Id center = kNoId;
    double radius = 1.0;
    bool operator==(const Circle&) const = default;
};

// Counter-clockwise from start to end. Radius and angles are derived from the three points;
// the solver keeps start and end on the circle through them.
struct Arc
{
    Id center = kNoId;
    Id start = kNoId;
    Id end = kNoId;
    bool operator==(const Arc&) const = default;
};

// An ellipse: its centre, the end of one semi-axis (`major`, which sets its direction) and the
// end of the other (`minor`), which the solver keeps at right angles to it. (Either can be the
// longer: they're named for the order they're drawn in.)
struct Ellipse
{
    Id center = kNoId;
    Id major = kNoId;
    Id minor = kNoId;
    bool operator==(const Ellipse&) const = default;
};

// Part of an ellipse, counter-clockwise from start to end (both kept on it by the solver).
struct EllipseArc
{
    Id center = kNoId;
    Id major = kNoId;
    Id minor = kNoId;
    Id start = kNoId;
    Id end = kNoId;
    bool operator==(const EllipseArc&) const = default;
};

// The involute of a circle (a gear tooth's flank): the path of the end of a string unwound from
// it. Its centre is the circle's; `base` is on the circle (giving its radius, the base radius,
// and where it leaves it), and it unwinds counter-clockwise or clockwise from there (as the
// string goes round: the curve turns away the other way). It runs from there to `end`, kept on
// it; or, trimmed, from `start` (also kept on it: kNoId, from `base`).
struct Involute
{
    Id center = kNoId;
    Id base = kNoId;
    Id end = kNoId;
    bool clockwise = false;
    Id start = kNoId;
    Id first() const { return start != kNoId ? start : base; }  // where it starts
    bool isPiece() const { return start != kNoId; }
    bool operator==(const Involute&) const = default;
};

enum class SplineKind
{
    Fit,      // passes through its points (a centripetal Catmull-Rom curve)
    Control,  // pulled towards its points, through the first and last (a cubic B-spline)
};
const char* toString(SplineKind kind);
bool splineKindFromString(const std::string& name, SplineKind& out);

// A smooth curve defined by its points (at least two; three for a closed one). A piece of one
// (left by a trim) keeps all of them, so it keeps its shape, and runs from `start` to `end`:
// points the solver keeps on the whole curve. Without them it's the whole curve.
struct Spline
{
    std::vector<Id> points;
    SplineKind kind = SplineKind::Fit;
    bool closed = false;
    Id start = kNoId;
    Id end = kNoId;

    bool isPiece() const { return start != kNoId && end != kNoId; }
    bool operator==(const Spline&) const = default;
};

enum class EntityKind
{
    Point,
    Line,
    Circle,
    Arc,
    Ellipse,
    EllipseArc,
    Spline,
    Involute,
};

// A part of the drawing edited on its own: its geometry, constraints and text show (and can be
// changed) while it's the active sublayer; the others show faded, as references that can still be
// snapped to and constrained against. All of them are solved together, so they can depend on each
// other, and colours apply to them all as one (fills find their areas across sublayers).
struct Sublayer
{
    Id id = kNoId;  // its own id space (not the items')
    std::string name;
    bool visible = true;
    Id layer = 1;  // the layer it's part of
    // Its layer's annotations' own (see Sketch::addDrawnDimension): made with the first of them.
    bool annotations = false;
    // What made it and how, as named values in order (a trace's settings, say): shown in the
    // Browser (Info...), saved with it. Empty: nothing noted.
    std::vector<std::pair<std::string, std::string>> info;
};

// A sketch of its own, drawn over the layers below it (the first in the list is the top). Its
// geometry is solved, constrained and coloured apart from the other layers': nothing in it may
// refer to another layer's geometry, except through projections (Project), linked copies that
// follow the original but are fixed here. Its sublayers are edited one at a time.
struct Layer
{
    Id id = kNoId;  // its own id space
    std::string name;
    bool visible = true;
    Id activeSublayer = kNoId;  // the sublayer last edited in it
    Id folder = kNoId;          // the folder it's shown in (none: on its own)
};

// Layers next to each other in the order, shown together in the Browser under a name. Only to keep
// things tidy: it changes nothing about how they're drawn or solved. Folders don't hold folders.
struct Folder
{
    Id id = kNoId;  // its own id space
    std::string name;
};

// Where the sketch origin is on the page.
enum class PageOrigin
{
    BottomLeft,
    Center,
    TopLeft,
};
const char* toString(PageOrigin origin);  // "bottom_left", "center", "top_left"
bool pageOriginFromString(const std::string& name, PageOrigin& out);

// The sheet the drawing is on (optional): shown on the canvas, and what the SVG export is the
// size of. Millimetres; width and height as it's turned (landscape: width > height).
struct Page
{
    std::string size = "A4";  // a standard size's name (see pageSizes()), or "custom"
    double width = 210.0;
    double height = 297.0;
    PageOrigin origin = PageOrigin::BottomLeft;
    bool hasColor = false;
    Color color{0xff, 0xff, 0xff, 255};  // the paper's colour, when it has one

    bool landscape() const { return width > height; }
    std::array<double, 4> rect() const;  // in sketch coordinates: x0, y0, x1, y1
    bool operator==(const Page&) const = default;
};

struct PageSize
{
    const char* name;
    double width, height;  // portrait, mm
};
const std::vector<PageSize>& pageSizes();  // A0..A5, Letter, Legal, Tabloid
// A standard size by name (either way round); false if there's none.
bool pageSizeByName(const std::string& name, double& width, double& height);

struct Entity
{
    Id id = kNoId;
    std::variant<Point, Line, Circle, Arc, Ellipse, EllipseArc, Spline, Involute> geom;
    bool construction = false;  // reference geometry, not part of the drawing
    bool fixed = false;         // locked in place (Fusion's "Fix")
    Id sublayer = kNoId;        // which sublayer it's in (none: the origin and axes)
    // A projection: a linked copy of this entity from another layer, kept where the original is
    // (and fixed). If the original is deleted, the copy stays put, unlinked.
    Id projectedFrom = kNoId;

    EntityKind kind() const { return static_cast<EntityKind>(geom.index()); }
    bool operator==(const Entity&) const = default;
};

const char* toString(EntityKind kind);

// ---------------------------------------------------------------------------------------------
// Constraints and dimensions
// ---------------------------------------------------------------------------------------------

enum class ConstraintType
{
    // Geometric
    Coincident,     // (point, point) or (point, curve)
    Horizontal,     // (line) or (point, point)
    Vertical,       // (line) or (point, point)
    Parallel,       // (line, line)
    Perpendicular,  // (line, line)
    Tangent,        // (line, circle|arc) or (circle|arc, circle|arc)
    Equal,          // (line, line) lengths, (circle|arc, circle|arc) radii, or (point, a, b):
                    // a and b the same distance from the point (an equal-distance chamfer's legs)
    Midpoint,       // (point, line)
    Concentric,     // (circle|arc, circle|arc)
    Symmetric,      // (a, b, line): a and b mirror images in the line; two points, two lines, two
                    // circles or two arcs
    Collinear,      // (line, line)
    Group,          // (points..., circles...): held rigidly together (they move and turn as one);
                    // params = {anchor distance, then each further point's place from the
                    // anchors, then each circle's radius} (see core/Groups.h)
    Ratio,          // (line, line) lengths, or (circle|arc, circle|arc) radii: the first is 
                    // `value` times the second (value > 0; editable like a dimension's)

    // Dimensions (driving, carry a value)
    Distance,            // (point, point), (point, line), (line) for its length, or (involute):
                         // the spacing of its turns (2 pi times its base radius)
    HorizontalDistance,  // (point, point) or (line)
    VerticalDistance,    // (point, point) or (line)
    Radius,              // (circle|arc)
    Diameter,            // (circle|arc)
    Angle,               // (line, line), degrees, measured from the first to the second; or
                         // (involute): how far it's unwound to its end (any number of turns)

    // Features: generated geometry kept tied to its source by one constraint. They carry a
    // value (edited like a dimension) and further settings in Constraint::params. See
    // core/Features.h for the layout of the references.
    Offset,           // (sources..., offsets...): value = distance
    LinearPattern,    // (sources..., copies...): value = spacing;
                      // params = {count, angle, count2, spacing2, symmetric, symmetric2}
    CircularPattern,  // (centre point, sources..., copies...): value = total angle; params = {count}
    Divide,           // (line, points...): value = the number of points;
                      // params = {by ratio, reversed, parts...} (see feature::DivideParams)
};

const char* toString(ConstraintType type);
bool isDimension(ConstraintType type);  // a dimension drawn on the canvas
bool isFeature(ConstraintType type);    // offset, pattern or divide
bool hasValue(ConstraintType type);     // dimensions, features and ratios
bool constraintTypeFromString(const std::string& name, ConstraintType& out);

struct Constraint
{
    Id id = kNoId;
    ConstraintType type = ConstraintType::Coincident;
    std::vector<Id> refs;
    double value = 0.0;  // dimensions only; lengths are positive, angles in degrees

    // Dimensions only: where the label sits, as an offset from the dimension's anchor (see
    // layoutDimension). Zero means "choose a default".
    double labelX = 0.0;
    double labelY = 0.0;

    // Angle only: which of the four angles between the lines is meant. The angle is measured
    // between rays along each line; bit 0 / bit 1 reverse the first / second line's ray
    // (normally p1 -> p2). The UI picks these from where the label is placed.
    std::uint8_t flip = 0;

    // Features only: settings beyond the value (see ConstraintType).
    std::vector<double> params;

    // Dimensions only: worked out ("width / 2", "120 / 3"), or empty for a plain value. `value`
    // then holds what it comes to (see core/Parameters.h).
    std::string expression;

    // Dimensions only: driven (a reference dimension). It holds nothing: the solver leaves it out,
    // and its value is measured from the geometry after each solve (see parameters::measure).
    bool driven = false;

    // Patterns only: texts repeated with it (their copies linked: see core::feature::syncPatternTexts).
    std::vector<Id> texts;

    // Patterns and offsets: settings worked out from the drawing's parameters, by name ("count",
    // "spacing", "angle", "count2", "spacing2"; an offset's "distance"), as expressions (see
    // core/Parameters.h). Settings not here are plain values.
    std::map<std::string, std::string> settings;

    Id sublayer = kNoId;  // the sublayer it was made in (its symbol shows while that's active)
    bool operator==(const Constraint&) const = default;
};

// A named value of the drawing ("width" = "120"), for dimensions' expressions to use. Its
// expression may use other parameters; `value` is what it comes to (see core/Parameters.h).
struct Parameter
{
    std::string name;
    std::string expression;
    double value = 0.0;
    std::string comment;
    // A driven parameter: measured by this dimension (a driven one), its value always that
    // dimension's; `expression` is then unused. kNoId: worked out from `expression`.
    Id source = kNoId;
    Id sourcePage = 0;  // (the page that dimension is on: see Sketch::pageId; elsewhere, its value as last measured)
    // A text parameter: its expression in double quotes ("Flange $rev"), for texts and annotations
    // to use as $name; `text` is what it comes to (see core/Parameters.h), `value` unused.
    std::string text;
    bool isText() const { return expression.size() >= 1 && expression.front() == '"'; }
};

// A colour filling a closed area of the drawing, as a paint bucket would. The area isn't stored:
// it's found from the geometry (see core/Regions.h), first as the one outlined by `boundary`,
// else the one around `seed`. So a fill follows its outline when the geometry moves, and comes
// back if its outline is broken and then mended.
struct Fill
{
    Id id = kNoId;
    Color color;
    Gradient gradient;         // when active: filled with this rather than `color`
    Hatch hatch;               // when active: drawn with its lines in `color` rather than filled
    Point seed;                // a point inside the area
    Id layer = kNoId;          // the layer whose geometry outlines it
    std::vector<Id> boundary;  // the curves around it when it was last found (sorted)
};

// Text in the drawing, anchored at a point (the start of its baseline), so it can be constrained
// and dragged like any other geometry. The letter shapes come from the font through the app (they
// need Qt) and are kept here as outlines, so the core can draw, save and export text without
// fonts, and a file opens with its text where the font isn't installed.
enum class TextOutline
{
    AsDesigned,  // the font's own contours, overlaps and all
    Merged,      // overlapping strokes joined into one outline (holes like an "o" kept)
    Silhouette,  // only the outside edge: nothing inside the letters at all
};
const char* toString(TextOutline outline);
bool textOutlineFromString(const std::string& name, TextOutline& out);

// Which part of the text sits on its anchor. Along a path: horizontally, where on the curve it
// goes (its start, middle or end); vertically, which side of the curve (letters standing on it,
// centred on it, or hanging below it).
enum class TextAlign
{
    Left,
    Center,
    Right,
};
enum class TextVAlign
{
    Baseline,  // the first line's baseline (along a path: standing on it)
    Top,       // the top of the first line's capitals (along a path: hanging below it)
    Middle,    // halfway between those (along a path: centred on it)
    Bottom,    // the last line's baseline
};
const char* toString(TextAlign align);
const char* toString(TextVAlign align);
bool textAlignFromString(const std::string& name, TextAlign& out);
bool textVAlignFromString(const std::string& name, TextVAlign& out);

// One closed outline of the letters, as the font draws it: from points[0], each of `ops` a line
// to the next point ('L') or a cubic Bezier curve through the next three ('C').
struct TextContour
{
    std::vector<Point> points;
    std::string ops;
};
// A stretch of a text written as text (not as its letters' outlines), for exporting it so other
// programs can edit it: a line of it, or (along a path) one letter. In text space, as the letters.
struct TextRun
{
    std::string text;
    Point at;                    // the start of its baseline
    double angle = 0.0;          // degrees, its baseline's direction (in text space)
    double size = 0.0;           // the font's size (its em, as CSS's font-size), mm
    double tracking = 0.0;       // extra space after each letter, mm
    std::vector<double> glyphs;  // where each letter (code point) starts along it from `at`, mm
};

// Whether a cubic is really a quadratic (as TrueType letters' curves are), and its one control
// point if so: written as that, it takes a point less.
bool quadraticOf(const Point& from, const Point& c1, const Point& c2, const Point& to, Point& control);
// The contours as closed polylines, within `tolerance` of the curves.
std::vector<std::vector<Point>> flattenLetters(const std::vector<TextContour>& letters, double tolerance);
// The tolerance a text's letters are flattened to for drawing (finer than can be seen).
double letterTolerance(double height);

struct Text
{
    Id id = kNoId;
    Id anchor = kNoId;  // a point: the left end of the baseline
    std::string text;
    std::string font;  // family
    bool bold = false;
    bool italic = false;
    double height = 10.0;  // capital letter height, mm
    double angle = 0.0;    // degrees, baseline direction from +x
    TextOutline outline = TextOutline::AsDesigned;
    double minThickness = 0.0;  // mm; 0 = as the font has it
    double spacing = 0.0;       // extra space between letters, % of the font size (may be negative)
    TextAlign align = TextAlign::Left;
    TextVAlign valign = TextVAlign::Baseline;
    bool flipH = false;  // mirrored left to right (along a path: running the other way)
    bool flipV = false;  // mirrored top to bottom (along a path: on the other side of it)
    // Text along a curve (any: a line, arc, circle, ellipse, spline) instead of in lines: it follows
    // the curve as it moves. Its anchor is then the curve's first point, and the shape is remade as
    // it changes. Along a chain of curves joined end to end: `path` the first, `pathMore` the rest,
    // in order.
    Id path = kNoId;
    std::vector<Id> pathMore;
    // Text in a box (a construction rectangle): anchor is its corner at the start of the bottom
    // side, boxSide the other end of that side, boxCorner the corner opposite the anchor. The
    // text is aligned in it (left/centre/right; top/middle/bottom), turned with it, and remade as
    // it changes.
    Id boxSide = kNoId;
    Id boxCorner = kNoId;
    // In a box: lines broken between words to fit its width (`wrap`), and with that, the box made
    // as tall as the text (`grow`: the side away from where it's aligned moves; both halfway for
    // the middle).
    bool wrap = false;
    bool grow = false;
    Id sublayer = kNoId;
    bool inBox() const { return boxSide != kNoId && boxCorner != kNoId; }
    // A pattern's copy of another text (core::feature::syncPatternTexts keeps it so): the original,
    // the pattern, and which of its instances (1 on). Not edited on its own.
    Id copyOf = kNoId;
    Id copyFeature = kNoId;
    int copyInstance = 0;
    bool isPatternCopy() const { return copyOf != kNoId; }
    std::size_t layoutKey = 0;  // (not saved) what the shape was last made from, to skip remaking
    bool hasColor = false;
    Color color;  // when set: filled in this colour in the drawing (else like plain geometry)
    Gradient gradient;  // when active (hasColor too): filled with this rather than `color`
    // Settings worked out from the drawing's parameters (or a sum), by name: "height", "spacing",
    // "angle" (at a point only), "min_thickness"; the field then holds what it comes to (see
    // core::parameters::applyTextSettings). Settings not here are plain values.
    std::map<std::string, std::string> settings;

    // The letters: closed contours in text space (mm; x along the baseline from the anchor, y
    // up), filled by the non-zero winding rule. Made by the app from the settings above, as the
    // font's curves (`letters`: saved, and exported as curves) and those flattened (`shape`: for
    // drawing and picking; made from `letters` again when loaded).
    std::vector<TextContour> letters;
    std::vector<std::vector<Point>> shape;
    // The same as text, in runs (made with the letters, saved). Empty where it can't be written as
    // text, only as its outlines: mirrored, its outlines merged or thickened.
    std::vector<TextRun> runs;
};

// The points a text sits on: its anchor, and a box text's box corners (all four). Moving them all
// moves the text; deleting the text deletes its box.
std::vector<Id> textPoints(const class Sketch& sketch, const Text& text);

// The world position of a point in a text's own space.
Point textToWorld(const Point& anchor, double angleDeg, const Point& local);

// A picture placed in the drawing as a reference to draw over (like Fusion's canvas): shown on
// the canvas under its layer's geometry, never part of the drawing itself (not in presentation
// view or the exports). The file is kept in the drawing (so it travels with it), shared between
// copies of the sketch (undo steps) rather than copied.
struct Image
{
    Id id = kNoId;
    Id layer = kNoId;
    std::string source;  // the file it came from (where it was inserted from)
    std::shared_ptr<const std::string> data;  // the file's bytes (PNG, JPEG, ...)
    int pixelWidth = 1;
    int pixelHeight = 1;
    double x = 0.0, y = 0.0;  // its centre
    double width = 100.0;     // mm (its height follows, keeping its proportions)
    double angle = 0.0;       // degrees, counter-clockwise
    double opacity = 0.5;     // 0..1
    bool flipH = false;
    bool flipV = false;
    bool visible = true;

    double height() const { return width * pixelHeight / pixelWidth; }
    // A place on it, (0, 0) its bottom-left corner and (1, 1) its top-right (as shown, before
    // flipping), in sketch coordinates; and back.
    Point at(double u, double v) const;
    Point fractions(const Point& world) const;
    bool contains(const Point& world) const;
    bool operator==(const Image&) const = default;
};

// A dimension (or a note) drawn on the drawing: it measures the geometry, never drives it, and is
// shown and exported with the drawing (in its own colour and line width) rather than being part
// of the sketch's constraints. See core/Annotations.h for measuring and laying it out.
enum class DrawnDimensionKind
{
    Aligned,     // (point, point), (point, line), or (line): the distance between, along them
    Horizontal,  // (point, point) or (line)
    Vertical,    // (point, point) or (line)
    Radius,      // (circle|arc|ellipse)
    Diameter,    // (circle|arc)
    Angle,       // (line, line): which of the four angles by `flip` (as a Constraint's)
    ArcLength,   // (arc): the length along it
    Ordinate,    // (point, origin point): the point's x and y from the origin's, on a leader to it
    Leader,      // an arrow to (point), to (curve) at parameter `along`, or to `tip` (no refs); its
                 // text is a note
    CenterMark,  // (circle|arc|ellipse|elliptical arc|point): a cross at its centre, its arms
                 // `textHeight` long, and (`centerLines`) centre lines out past the curve; no text
};
const char* toString(DrawnDimensionKind kind);
bool drawnDimensionKindFromString(const std::string& name, DrawnDimensionKind& out);

// A drawn dimension's tolerance (see DrawnDimension::tolerance).
enum class Tolerance
{
    None,
    Symmetric,  // value ±upper, on its line
    Deviation,  // value, then +upper over lower, stacked and smaller
    Limits,     // value + upper over value + lower, stacked and smaller, in place of the value
};
const char* toString(Tolerance tolerance);  // "none", "symmetric", "deviation", "limits"
bool toleranceFromString(const std::string& name, Tolerance& out);

struct DrawnDimension
{
    Id id = kNoId;
    DrawnDimensionKind kind = DrawnDimensionKind::Aligned;
    std::vector<Id> refs;
    double labelX = 0.0;  // the label's offset from where it's anchored (zero: a default place)
    double labelY = 0.0;
    std::uint8_t flip = 0;  // Angle: which of the four (see Constraint::flip)
    double along = 0.0;     // Leader on a curve: where on it (the curve's parameter)
    Point tip;              // Leader with nothing to point at: where it points
    // What it says, <> standing for the measured value (an Ordinate's: both, "X.. Y.."; <x> and <y>
    // each on its own); a Leader's: its note.
    std::string text = "<>";
    std::string font;         // family
    int decimals = -1;        // places after the point; -1: the drawing's (Sketch::dimensionDecimals)
    double textHeight = 3.5;  // capital letter height, mm (a CenterMark's: its cross's arms)
    bool centerLines = true;  // CenterMark: with centre lines out past the curve (else the cross alone)
    // Colour (lines, arrows and text; only when `hasColor`) and line width. Without a colour of its
    // own it's drawn as plain geometry is: black when exported, the canvas's own colour on screen.
    StrokeStyle style;
    bool hasColor = false;
    // Its tolerance (the kinds that measure a size: not ordinates, leaders or centre marks). The
    // deviations are signed, as written: upper usually above 0, lower below (symmetric: upper only).
    Tolerance tolerance = Tolerance::None;
    double upper = 0.1;
    double lower = -0.1;
    // "upper" and "lower" worked out from the drawing's parameters (or a sum); see
    // core::parameters::update. Those not here are plain values.
    std::map<std::string, std::string> settings;
    Id sublayer = kNoId;
};

// What a plugin made (see the app's Plugins.h): the items, and the values it was run with, so it
// can be run again (with other values, or when a parameter they use changes) and replace them.
struct GeneratedInput
{
    std::string name;
    std::string value;       // as entered: a number, true/false, or text
    std::string expression;  // a number given as a sum or using parameters (else empty)
    bool operator==(const GeneratedInput&) const = default;
};
struct Generated
{
    Id id = kNoId;
    std::string plugin;  // its file
    std::string name;    // as it calls itself (its header's name)
    std::vector<GeneratedInput> inputs;
    std::vector<Id> items;  // (any kind: geometry, constraints, texts, fills, annotations)
    // Where it was made: up to two of its points, where the plugin put them. Run again, what it
    // makes is moved (and turned) as these have been since, so it stays where it was put.
    struct Anchor
    {
        Id point = kNoId;
        double x = 0.0, y = 0.0;
        bool operator==(const Anchor&) const = default;
    };
    std::vector<Anchor> anchors;
};

// ---------------------------------------------------------------------------------------------
// Sketch: owns geometry and constraints. Solving lives in Solver.
// ---------------------------------------------------------------------------------------------

class Sketch
{
public:
    // --- geometry ---
    Id addPoint(double x, double y);
    Id addLine(Id p1, Id p2);
    Id addLine(double x1, double y1, double x2, double y2);  // creates both endpoints
    Id addCircle(Id center, double radius);
    Id addCircle(double cx, double cy, double radius);
    Id addArc(Id center, Id start, Id end);
    Id addArc(double cx, double cy, double radius, double startDeg, double endDeg);
    Id addEllipse(Id center, Id major, Id minor);
    Id addEllipseArc(Id center, Id major, Id minor, Id start, Id end);
    Id addSpline(const Spline& spline);  // a whole curve or a piece (see Spline)
    Id addInvolute(Id center, Id base, Id end, bool clockwise = false, Id start = kNoId);

    // --- constraints ---
    // Validates the references for the type; throws SketchError when they don't fit.
    Id addConstraint(ConstraintType type, std::vector<Id> refs, double value = 0.0, std::vector<double> params = {});
    void setConstraintValue(Id constraint, double value);
    void setConstraintParams(Id constraint, std::vector<double> params);  // features
    void setConstraintLabel(Id constraint, double dx, double dy);
    void setConstraintFlip(Id constraint, std::uint8_t flip);  // see Constraint::flip
    // A dimension's expression (empty: a plain value). Unchecked: see core::parameters::update.
    void setConstraintExpression(Id constraint, std::string expression);
    // A dimension driven (measuring only) or driving; driven, it has no expression.
    void setConstraintDriven(Id constraint, bool driven);
    // A pattern's texts (copied with it: see Constraint::texts).
    void setConstraintTexts(Id constraint, std::vector<Id> texts);
    // A pattern's or offset's settings worked out from parameters (see Constraint::settings).
    void setConstraintSettings(Id constraint, std::map<std::string, std::string> settings);

    // --- parameters (named values; see core/Parameters.h) ---
    const std::vector<Parameter>& parameters() const { return m_parameters; }
    void setParameters(std::vector<Parameter> parameters) { m_parameters = std::move(parameters); }

    // Whether addConstraint would accept these references (value checks use a valid
    // placeholder unless one is given). On failure, *why receives the reason.
    bool canAddConstraint(ConstraintType type, std::vector<Id> refs, std::string* why = nullptr) const;

    // Removes an entity or constraint. Removing geometry also removes everything that depends
    // on it (curves using a deleted point, constraints referencing deleted ids) and the
    // endpoints of deleted curves that nothing else uses. The origin can't be removed.
    void remove(Id id);
    void clear();

    // --- low-level editing (used by trim, fillet, ...) ---
    // Makes `curve` use `newPoint` where it used `oldPoint` (line ends, arc start/end/centre).
    void rebindPoint(Id curve, Id oldPoint, Id newPoint);
    // Whether any curve is built on this point.
    bool isPointUsed(Id point) const;
    // Removes a point if no curve uses it (and it isn't the origin/axes); returns whether it did.
    bool removeIfUnused(Id point);
    // Moves every constraint reference from one entity to another (e.g. a circle that became an
    // arc). Throws SketchError, changing nothing, if a constraint wouldn't be valid afterwards.
    void retarget(Id from, Id to);

    // --- appearance (presentation only; the solver ignores it) ---
    // A curve's stroke in the drawing. Curves without one are drawn as plain sketch geometry.
    // Strokes go with their curve: deleting the curve deletes its stroke.
    void setStroke(Id curve, const StrokeStyle& style);  // throws unless `curve` is a user curve
    void clearStroke(Id curve);
    const StrokeStyle* stroke(Id curve) const;  // nullptr if it has none
    const std::map<Id, StrokeStyle>& strokes() const { return m_strokes; }
    void copyStroke(Id from, Id to);  // gives `to` the stroke of `from` (if it has one)

    // Fills share the id space with entities and constraints; later ones draw on top. Deleting
    // curves doesn't delete fills (they wait to be found again); remove() deletes a fill.
    Id addFill(const Fill& fill);  // fill.id is ignored; returns the new id
    void setFill(const Fill& fill);  // replaces an existing fill (by id)
    void insertFill(const Fill& fill);  // with its id (loading)
    bool hasFill(Id id) const { return m_fills.contains(id); }
    const Fill& fill(Id id) const;
    const std::map<Id, Fill>& fills() const { return m_fills; }

    // Texts share the id space too. Removing a text's anchor point removes the text; remove()
    // deletes a text (and its anchor, if nothing else uses it).
    Id addText(const Text& text);     // text.id is ignored; returns the new id
    Id addText(const Text& text, Id sublayer);  // into that sublayer rather than the active one
    void setText(const Text& text);   // replaces an existing text (by id)
    void insertText(const Text& text);  // with its id (loading)
    bool hasText(Id id) const { return m_texts.contains(id); }
    void eraseText(Id id) { m_texts.erase(id); }  // just the text (remove() also tidies what it was on)
    const Text& text(Id id) const;
    const std::map<Id, Text>& texts() const { return m_texts; }

    // Images (references to draw over) share the id space too; remove() deletes one.
    Id addImage(const Image& image);  // image.id is ignored (layer: the active one if unset)
    void setImage(const Image& image);  // replaces an existing image (by id)
    void insertImage(const Image& image);  // with its id (loading)
    bool hasImage(Id id) const { return m_images.contains(id); }
    const Image& image(Id id) const;
    const std::map<Id, Image>& images() const { return m_images; }

    // Drawn dimensions share the id space too. Deleting what one measures deletes it; remove()
    // deletes one. Their references are checked (and put in order) as a dimension's would be.
    // New ones go in their layer's own sublayer for them (an "Annotations" one, made with the
    // first; the active sublayer stays as it is), so they're shown, hidden and kept apart together.
    Id addDrawnDimension(const DrawnDimension& dimension);  // .id ignored; in the active layer
    Id annotationSublayer(Id layer) const;  // that sublayer (kNoId: none yet)
    void setDrawnDimension(const DrawnDimension& dimension);  // replaces an existing one (by id)
    void insertDrawnDimension(const DrawnDimension& dimension);  // with its id (loading)
    bool hasDrawnDimension(Id id) const { return m_drawnDimensions.contains(id); }
    const DrawnDimension& drawnDimension(Id id) const;
    const std::map<Id, DrawnDimension>& drawnDimensions() const { return m_drawnDimensions; }
    // How many places after the point drawn dimensions show unless they say (0 to 6).
    int dimensionDecimals() const { return m_dimensionDecimals; }
    void setDimensionDecimals(int places);

    // --- what plugins made (see Generated) ---
    const std::map<Id, Generated>& generated() const { return m_generated; }
    Id addGenerated(Generated generated);       // .id ignored
    void setGenerated(const Generated& generated);  // replaces one (by id); with no items left: gone
    void insertGenerated(const Generated& generated);  // with its id (loading)
    void eraseGenerated(Id id) { m_generated.erase(id); }
    // The one an item was made by (kNoId: none).
    Id generatedOf(Id item) const;

    // --- which page of its file this is (see the app's Document; 0: the only one) ---
    // Parameters are shared by a file's pages; a driven one is measured on one of them
    // (Parameter::sourcePage), and only there.
    Id pageId() const { return m_pageId; }
    void setPageId(Id id) { m_pageId = id; }

    // --- sublayers ---
    // Always at least one. New items go into the active one.
    const std::vector<Sublayer>& sublayers() const { return m_sublayers; }
    bool hasSublayer(Id id) const;
    const Sublayer& sublayer(Id id) const;
    Id activeSublayer() const { return m_activeSublayer; }
    void setActiveSublayer(Id id);
    Id addSublayer(const std::string& name);  // after the others; returns its id
    void renameSublayer(Id id, const std::string& name);
    void setSublayerVisible(Id id, bool visible);
    void setSublayerInfo(Id id, std::vector<std::pair<std::string, std::string>> info);  // (see Sublayer::info)
    void moveSublayer(Id id, size_t index);  // to that place in the order
    // Deletes a sublayer and everything in it (not the last one).
    void removeSublayer(Id id);
    // Which sublayer an item (entity, constraint or text) is in; kNoId for the origin/axes, fills
    // and anything unknown.
    Id sublayerOf(Id item) const;
    void setSublayerOf(Id item, Id sublayer);
    // Whether an item is in a sublayer that's shown (the origin and axes always are).
    bool isShown(Id item) const;
    // Loading: replaces the list (and the active one).
    void setSublayers(std::vector<Sublayer> sublayers, Id active);

    // --- layers ---
    // Always at least one, each with at least one sublayer. The first is drawn on top. The active
    // layer is the active sublayer's; new sublayers go into it.
    const std::vector<Layer>& layers() const { return m_layers; }
    bool hasLayer(Id id) const;
    const Layer& layer(Id id) const;
    Id activeLayer() const;
    void setActiveLayer(Id id);  // (its last active sublayer becomes the active one)
    // A new layer (on top), with one sublayer; returns its id. Not made active.
    Id addLayer(const std::string& name, const std::string& sublayerName);
    void renameLayer(Id id, const std::string& name);
    void setLayerVisible(Id id, bool visible);
    void moveLayer(Id id, size_t index);
    // Deletes a layer, its sublayers and everything in them, and its fills (not the last layer).
    // Projections of its geometry in other layers stay, unlinked.
    void removeLayer(Id id);
    std::vector<Id> sublayersOf(Id layer) const;  // in order
    // The layer an item is in (entity, constraint, text: through its sublayer; fill: its own);
    // kNoId for the origin and axes (which belong to every layer) and anything unknown.
    Id layerOf(Id item) const;
    Id layerOfSublayer(Id sublayer) const;
    // Loading: replaces the list (sublayers must already name these layers; folders, these folders).
    void setLayers(std::vector<Layer> layers);

    // --- folders ---
    // A folder's layers are always next to each other in the order. Whatever changes the order
    // keeps them so: a layer moved into the middle of a folder's layers joins it, one moved away
    // from them leaves it; a folder left with no layers goes.
    const std::vector<Folder>& folders() const { return m_folders; }
    bool hasFolder(Id id) const;
    const Folder& folder(Id id) const;
    std::vector<Id> layersIn(Id folder) const;  // in order
    // A folder of these layers (next to each other, in no folder yet); throws SketchError otherwise.
    Id addFolder(const std::string& name, const std::vector<Id>& layers);
    void renameFolder(Id id, const std::string& name);
    void removeFolder(Id id);  // its layers stay, on their own
    // Into a folder (moved to just after its layers, unless already beside them), or out of one
    // (kNoId; from the middle of it: moved to just after it).
    void setLayerFolder(Id layer, Id folder);
    // One place up (-1) or down (+1), as the Browser's Move Up/Down: at the end of its folder, out
    // of it; beside a folder, into it; else past the layer beside it. False if it can't go further.
    bool stepLayer(Id layer, int direction);
    // A folder's layers one place up or down together, past the layer or folder beside them.
    bool stepFolder(Id folder, int direction);
    void setFolders(std::vector<Folder> folders);  // loading (then setLayers, which tidies them)

    // --- page ---
    const std::optional<Page>& page() const { return m_page; }
    void setPage(std::optional<Page> page);  // throws unless its size is positive
    // With no page (an endless canvas): the colour behind the drawing, if any. Presentation view
    // shows it as a sheet round what's drawn, fading into the grid; exports fill their background
    // with it. Kept only while there's no page (a page has its own colour).
    const std::optional<Color>& background() const { return m_background; }
    void setBackground(std::optional<Color> color) { m_background = color; }
    // What the drawing is on: the page's colour, or with no page the background; none: nothing.
    std::optional<Color> paperColor() const;

    // --- projections ---
    // Copies `source` (an entity in another layer, with the points it's built on) into the active
    // layer, as fixed construction geometry linked to it; returns the copy. Already projected
    // here: the existing copy. Refuses what would make layers depend on each other in a circle.
    Id project(Id source);
    bool isProjection(Id id) const;  // projected (linked or not)
    bool isLinked(Id id) const;      // projected, and the original is still there
    // Makes a projection ordinary geometry (no longer fixed or following the original), with the
    // points it's built on.
    void breakLink(Id id);
    // Moves projections (in `layer`, or everywhere) to where their originals are now; returns
    // whether anything moved.
    bool syncProjections(Id layer = kNoId);
    // Whether `layer` uses geometry of `other` (directly or through other layers).
    bool dependsOn(Id layer, Id other) const;

    // --- origin and axes ---
    // A fixed point at (0, 0) plus fixed X and Y axis lines through it, which geometry can snap
    // to and be constrained/dimensioned against (e.g. an angle to the X axis). Created on
    // demand; they can't be moved, unfixed or deleted. Each axis is an ordinary line from the
    // origin to a hidden fixed point at (1, 0) / (0, 1); the UI draws it as infinite.
    Id ensureOrigin();  // also creates the axes
    Id origin() const { return m_origin; }
    Id xAxis() const { return m_axes[0]; }
    Id yAxis() const { return m_axes[1]; }
    bool isOrigin(Id id) const { return id != kNoId && id == m_origin; }
    bool isAxis(Id id) const { return id != kNoId && (id == m_axes[0] || id == m_axes[1]); }
    // The page's frame (with a page): its corners (bottom left, bottom right, top right, top left)
    // and edges (bottom, right, top, left), fixed construction geometry in every layer, so points
    // can be put on the edges, at their middles, and so on. Made, moved and taken away with the
    // page.
    const std::array<Id, 4>& pageCorners() const { return m_pageCorners; }
    const std::array<Id, 4>& pageEdges() const { return m_pageEdges; }
    bool isPageFrame(Id id) const
    {
        return id != kNoId && (std::ranges::find(m_pageCorners, id) != m_pageCorners.end()
                               || std::ranges::find(m_pageEdges, id) != m_pageEdges.end());
    }
    // (loading: the frame as saved, before the page is set, which moves it there)
    void setPageFrame(const std::array<Id, 4>& corners, const std::array<Id, 4>& edges);
    // Origin, axes and the axes' hidden end points, and the page's frame: permanent, not user
    // geometry.
    bool isReference(Id id) const;
    // The axes' hidden end points: never shown or picked.
    bool isHiddenReference(Id id) const { return id != kNoId && (id == m_axisEnds[0] || id == m_axisEnds[1]); }

    // --- loading ---
    // Insert items with known ids (e.g. from a file). Points must go in before the curves that
    // use them, and geometry before constraints. Throws SketchError on bad references.
    void insertEntity(const Entity& entity);
    void insertConstraint(const Constraint& constraint);
    void setOrigin(Id point);           // marks an existing point as the origin
    void setAxes(Id xAxis, Id yAxis);   // marks existing lines (from the origin) as the axes

    // --- lookup ---
    bool hasEntity(Id id) const { return m_entities.contains(id); }
    bool hasConstraint(Id id) const { return m_constraints.contains(id); }
    const Entity& entity(Id id) const;
    Entity& entity(Id id);
    const Constraint& constraint(Id id) const;

    const Point& point(Id id) const;
    Point& point(Id id);
    const Line& line(Id id) const;
    const Circle& circle(Id id) const;
    Circle& circle(Id id);
    const Arc& arc(Id id) const;
    const Ellipse& ellipse(Id id) const;
    const EllipseArc& ellipseArc(Id id) const;
    const Spline& spline(Id id) const;
    const Involute& involute(Id id) const;
    // Ellipse or elliptical arc: its centre, major and minor points.
    bool isElliptic(Id id) const;
    std::array<Id, 3> ellipseAxes(Id id) const;  // centre, major, minor

    // The largest id handed out so far; anything added later has a higher id.
    Id highestId() const { return m_nextId - 1; }

    const std::map<Id, Entity>& entities() const { return m_entities; }
    const std::map<Id, Constraint>& constraints() const { return m_constraints; }

    // Point ids that define an entity (the point itself, a line's endpoints, a circle's centre,
    // an arc's centre/start/end).
    std::vector<Id> definingPoints(Id entity) const;

    // Ids of constraints that reference the given entity.
    std::vector<Id> constraintsOn(Id entity) const;

    // Arc helpers (derived from its points).
    double arcRadius(Id arc) const;
    bool isRound(Id id) const;  // circle or arc

private:
    Id nextId() { return m_nextId++; }
    EntityKind kindOf(Id id) const;
    bool isCurve(Id id) const;
    void normalize(ConstraintType type, std::vector<Id>& refs) const;
    void validate(ConstraintType type, const std::vector<Id>& refs, double value,
                  const std::vector<double>& params = {}) const;
    void validateFeature(ConstraintType type, const std::vector<Id>& refs, double value,
                         const std::vector<double>& params) const;
    bool referencesPoint(const Entity& e, Id point) const;
    void checkGeometry(const Entity& e) const;  // a curve's points exist and are distinct points

    std::map<Id, Entity> m_entities;
    std::map<Id, Constraint> m_constraints;
    std::map<Id, StrokeStyle> m_strokes;
    std::map<Id, Fill> m_fills;
    std::map<Id, Text> m_texts;
    std::map<Id, Image> m_images;
    std::map<Id, DrawnDimension> m_drawnDimensions;
    std::map<Id, Generated> m_generated;
    int m_dimensionDecimals = 2;
    Id m_pageId = 0;
    std::vector<Parameter> m_parameters;
    void checkDrawnDimension(DrawnDimension& d) const;  // throws unless valid; puts refs in order
    // Throws unless every one of these items is in `layer` (or is the origin/axes).
    void requireLayer(const std::vector<Id>& items, Id layer) const;

    std::vector<Sublayer> m_sublayers{{1, "Sublayer 1", true, 1}};
    Id m_activeSublayer = 1;
    std::vector<Layer> m_layers{{1, "Layer 1", true, 1}};
    std::vector<Folder> m_folders;
    void tidyFolders();  // each folder's layers one run (the first, if not); empty folders gone
    size_t layerIndex(Id layer) const;
    std::optional<Page> m_page;
    std::optional<Color> m_background;  // (no page only)
    Id m_nextId = 1;
    Id m_origin = kNoId;
    std::array<Id, 2> m_axes{kNoId, kNoId};
    std::array<Id, 2> m_axisEnds{kNoId, kNoId};
    std::array<Id, 4> m_pageCorners{kNoId, kNoId, kNoId, kNoId};
    std::array<Id, 4> m_pageEdges{kNoId, kNoId, kNoId, kNoId};
    void syncPageFrame();  // made, moved to the page, or taken away with it
};

}  // namespace core
