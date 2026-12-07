#pragma once

#include "Geometry.h"
#include "Sketch.h"

#include <map>
#include <string>
#include <vector>

// Drawings into drawings: part of one saved as a drawing of its own (extract), and a whole drawing
// brought into another (insert), with everything a drawing has (geometry, constraints and
// dimensions, patterns and offsets, strokes, fills, text, annotations, images, layers and
// sublayers, parameters), every id given anew. Nothing stays linked: once in, it's ordinary.

namespace core::merge
{

// Where an inserted drawing's parts go.
enum class Into
{
    Sublayer,      // all into the active sublayer (its annotations: the active layer's own sublayer for them)
    NewSublayers,  // each of its sublayers a new one in the active layer
    NewLayers,     // each of its layers a new layer on top (in its order), with its sublayers; more
                   // than one, in a folder of their own (named `name`; its own folders not kept:
                   // folders don't hold folders)
};

struct Options
{
    Into into = Into::NewLayers;
    // What a lone new layer or sublayer is called (the file's name); with more, theirs.
    std::string name;
    // Moved by this. Moved at all, what was tied to its origin and axes is tied to a point of its
    // own instead (and construction lines through it, held level and upright, for the axes): one
    // in each layer it goes into, where the origin was, free to be put where it's wanted.
    Vec2 shift{0, 0};
    // Stand-ins for its origin and axes even if not moved (pasting: it follows the cursor).
    bool standIns = false;
    // Its parameters named as one of the drawing's are the drawing's (pasting), rather than refused.
    bool reuseParameters = false;
};

struct Report
{
    std::map<Id, Id> ids;      // the inserted drawing's ids -> the new ones
    std::vector<Id> layers;     // made (top first)
    Id folder = kNoId;          // made for them: more than one layer, new layers
    std::vector<Id> sublayers;  // made (or used)
    std::vector<Id> origins;    // points made to stand for its origin
    std::vector<Id> standIns;   // everything made to stand for its origin, axes and page frame
    int pageFrames = 0;         // stand-ins made for its page's frame (one a layer that uses it)
    int curves = 0, constraints = 0, fills = 0, texts = 0, images = 0, annotations = 0, parameters = 0;
    int dropped = 0;  // constraints and annotations on what isn't there (an axis's hidden end)
};

// Names of `part`'s parameters that `drawing` has too (ignoring case, as names are).
std::vector<std::string> clashingParameters(const Sketch& drawing, const Sketch& part);

// Puts all of `part` into `drawing` (an undoable edit's working copy), but its page. What was on its
// page's frame goes onto the drawing's, left where it was on a page the same; else onto a stand-in
// (see Options::shift). Throws SketchError if a parameter's name is taken (saying which), or if
// there's nothing in it.
Report insert(Sketch& drawing, const Sketch& part, const Options& options);

// The middle of a drawing's extent (its points; not the origin, axes or page frame).
Vec2 center(const Sketch& sketch);

// What's chosen, as a drawing of its own: items (geometry, texts, fills, annotations, images,
// constraints) with what they're built on, and whole sublayers and layers; the constraints, fills
// and annotations among them, and the parameters they use. Its layers and sublayers keep their
// names. Where it is stays as it was (constraints to the origin and axes too). Its page comes too,
// so what's on the page's frame can come with it (see insert: the page itself isn't brought in).
// Throws SketchError if there's nothing in it. Its ids are its own (`ids`, if given: from's -> its).
Sketch extract(const Sketch& from, const std::vector<Id>& items, const std::vector<Id>& sublayers = {},
               const std::vector<Id>& layers = {}, std::map<Id, Id>* ids = nullptr);

// Pasting: all of `fragment` (from extract) into the active sublayer, centred at `at`, its
// parameters the drawing's where it has them; its origin a point of its own, and its axes level and
// upright construction lines through that point across its extent.
Report paste(Sketch& drawing, const Sketch& fragment, Vec2 at);

}  // namespace core::merge
