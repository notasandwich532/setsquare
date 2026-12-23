#pragma once

#include <core/Geometry.h>
#include <core/Sketch.h>

#include <QColor>
#include <QImage>
#include <QRect>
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
    int threshold = 128;         // Dark/Light: the brightness (0..255) it's split at
    QColor colour = Qt::black;   // Colour: the colour picked out
    int closeness = 60;          // Colour: how far from it still counts (RGB distance, 0..442)
    double blur = 0.0;           // pixels: the picture smoothed first (a photo's grain)
    int despeckle = 8;           // areas (or holes) of fewer pixels than this are left out
    double smoothness = 1.0;     // Potrace's corner threshold: 0 all corners .. 1.33 all curves
    bool simple = true;          // lines, arcs and circles where they fit (else splines and lines)
    double tolerance = 1.0;      // pixels: how far simple geometry may stray from the outline
};

// One piece of an outline, in the drawing's coordinates.
struct Piece
{
    enum class Kind
    {
        Line,    // points: its ends
        Arc,     // points: start, end (counter-clockwise round center)
        Circle,  // center, radius (the whole outline)
        Spline,  // points: through them (fit); the whole outline if closed
    };
    Kind kind = Kind::Line;
    std::vector<core::Vec2> points;
    core::Vec2 center;
    double radius = 0.0;
    bool closed = false;  // (a spline that's the whole outline)
    bool reversed = false;  // (an arc running against the outline: its start is the outline's later end)
};

// A closed outline: each piece ends where the next starts.
struct Outline
{
    std::vector<Piece> pieces;
    bool hole = false;  // (round a hole in an area)
};

struct Result
{
    std::vector<Outline> outlines;
    std::vector<core::Vec2> insides;  // a point inside each traced area (not in its holes), to fill
    QColor colour;                    // the picked pixels' average
    int picked = 0;                   // pixels picked
    QRect area;                       // the picture's pixels traced
    // What it's made of.
    int lines = 0, arcs = 0, circles = 0, splines = 0;
};

// The image's picture (null if it can't be decoded).
QImage decode(const core::Image& image);

// The pixels of the picture under a box on the drawing (two opposite corners), along the image's
// own sides; empty if they miss it.
QRect areaOf(const core::Image& image, const QImage& picture, core::Vec2 a, core::Vec2 b);
// Where a pixel of the picture (corner coordinates: (0, 0) its top-left) is on the drawing.
core::Vec2 toDrawing(const core::Image& image, const QImage& picture, double px, double py);
// The colour of the picture at a place on the drawing (invalid off it).
QColor colourAt(const core::Image& image, const QImage& picture, core::Vec2 at);

// Which pixels of `area` are picked (a mask: white where picked), for showing.
QImage picked(const QImage& picture, QRect area, const Options& options);

// Traces `area` of the image's picture (empty: all of it).
Result trace(const core::Image& image, const QImage& picture, QRect area, const Options& options);

// Points along each outline's pieces, to draw a preview.
std::vector<std::vector<core::Vec2>> polylines(const Result& result);

// Adds the traced outlines to the sketch, in a new sublayer of the active layer ("Trace"), filled
// with `fill` if it's valid. Returns the new sublayer.
core::Id add(Editor& ed, const Result& result, const QColor& fill);

}  // namespace trace
