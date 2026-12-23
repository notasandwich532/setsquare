#pragma once

#include <core/Geometry.h>
#include <core/Sketch.h>

#include <QColor>
#include <QImage>
#include <QRect>
#include <QSize>
#include <QString>

#include <vector>

class Editor;

// Tracing a reference image (core::Image) into geometry, with Potrace (third_party/potrace): the
// pixels picked (dark, light, or near a colour) in an area of it are outlined, and the outlines
// made of simple geometry where it fits (lines, arcs, circles), splines elsewhere. Unconstrained:
// lines and arcs end on shared points, so they're easy to constrain by hand.

namespace trace
{

enum class Pick
{
    Dark,    // darker than the threshold
    Light,   // lighter than it
    Colour,  // near a colour
};

struct Options
{
    Pick pick = Pick::Dark;
    int threshold = -1;          // Dark/Light: the brightness (0..255) it's split at; -1: found
                                 // from the picture (Otsu's method: what best splits it in two)
    QColor colour = Qt::black;   // Colour: the colour picked out
    double closeness = 20;       // Colour: how far from it still counts (CIE Lab distance: about
                                 // 2 just noticeable, 10 clearly different, 50 another colour)
    double blur = 0.0;           // pixels: the picture smoothed first (a photo's grain)
    int close = 0;               // pixels: gaps narrower than about twice this closed up
    int despeckle = 8;           // areas (or holes) of fewer pixels than this are left out
    double smoothness = 1.0;     // Potrace's corner threshold: 0 all corners .. 1.33 all curves
    bool simple = true;          // lines, arcs and circles where they fit (else splines and lines)
    bool splineCurves = false;   // simple: each curve between lines one spline, tangent to them
                                 // (not arcs): as you'd draw a fingertip between its sides
    double tolerance = 1.0;      // pixels: how far simple geometry may stray from the outline
    double level = 0.0;          // degrees: lines within this of level or upright (on the drawing)
                                 // are constrained horizontal or vertical (0: none, the default)
    bool subpixel = true;        // the outline moved onto the picture's edges between pixels
};

// One piece of an outline, in the drawing's coordinates.
struct Piece
{
    enum class Kind
    {
        Line,    // points: its ends
        Arc,     // points: start, end (counter-clockwise round center)
        Circle,  // center, radius (the whole outline)
        Spline,  // points: through them (fit), or pulled by them (control); the whole outline if closed
    };
    Kind kind = Kind::Line;
    std::vector<core::Vec2> points;
    core::Vec2 center;
    double radius = 0.0;
    bool closed = false;  // (a spline that's the whole outline)
    bool control = false;  // (a spline: pulled by its points, not through them; so it can leave a
                           // line along it: tangent where they meet)
    bool reversed = false;  // (an arc running against the outline: its start is the outline's later end)
    double error = 0.0;     // pixels: the furthest the traced edge is from it
};

// An outline: each piece ends where the next starts (closed: the last where the first starts).
struct Outline
{
    std::vector<Piece> pieces;
    bool hole = false;  // (round a hole in an area)
    bool open = false;  // (cut by the edge of the area traced: what ran along it isn't the picture's)
};

struct Result
{
    std::vector<Outline> outlines;
    std::vector<core::Vec2> insides;  // a point inside each traced area (not in its holes), to fill
    QColor colour;                    // the picked pixels' average
    int picked = 0;                   // pixels picked
    QRect area;                       // the picture's pixels traced
    QSize picture;                    // (all of them)
    int threshold = -1;               // Dark/Light: the brightness it split at (found, or given)
    // What it's made of.
    int lines = 0, arcs = 0, circles = 0, splines = 0;
    // How well it follows the traced edge (pixels): the furthest, and on average (RMS).
    double worst = 0.0, rms = 0.0;
    double perPixel = 0.0;  // mm a pixel (for saying it in mm)
};

// A piece of the result as points to draw, and how far it strays (its error / the tolerance).
struct Drawn
{
    std::vector<core::Vec2> points;
    double strays = 0.0;
};

// The image's picture (null if it can't be decoded).
QImage decode(const core::Image& image);

// The pixels of the picture under a box on the drawing (two opposite corners), along the image's
// own sides; empty if they miss it.
QRect areaOf(const core::Image& image, const QImage& picture, core::Vec2 a, core::Vec2 b);
// Where a pixel of the picture (corner coordinates: (0, 0) its top-left) is on the drawing; and
// back, where a place on the drawing is in the picture's pixels.
core::Vec2 toDrawing(const core::Image& image, const QImage& picture, double px, double py);
core::Vec2 toPicture(const core::Image& image, const QImage& picture, core::Vec2 at);
// The colour of the picture at a place on the drawing (invalid off it).
QColor colourAt(const core::Image& image, const QImage& picture, core::Vec2 at);

// Which pixels of `area` are picked (a mask: white where picked), for showing.
QImage picked(const QImage& picture, QRect area, const Options& options);

// Traces `area` of the image's picture (empty: all of it).
Result trace(const core::Image& image, const QImage& picture, QRect area, const Options& options);

// Each piece as points along it, to draw a preview; how far each strays, against `tolerance`.
std::vector<Drawn> drawn(const Result& result, double tolerance);

// Adds the traced outlines to the sketch, in a new sublayer of the active layer ("Trace"), filled
// with `fill` if it's valid. Recorded as the one s.trace(...) call that makes it again (not its
// thousands of points and lines), and noted with the sublayer (its Info: the image, the area, the
// settings, what it made). Returns the new sublayer.
core::Id add(Editor& ed, const Result& result, const QColor& fill, core::Id image, const Options& options);

// "12 lines, 4 arcs, 1 circle" (empty: nothing).
QString made(const Result& result);

}  // namespace trace
