#pragma once

#include "Features.h"
#include "Sketch.h"

#include <map>

#include <string>
#include <vector>

// The drawing's parameters: named values ("width" = "120", "hole" = "width / 10") that dimensions'
// expressions use ("width / 2 + 3"). Parameters may use other parameters; dimensions use
// parameters only. Names are matched ignoring case, as the expression's own names are.
namespace core::parameters
{

// Whether `name` can name a parameter: letters, digits and _, starting with a letter or _, and not
// one of the expression's own names (pi, mm, sqrt, ...). If not, *why says why.
bool validName(const std::string& name, std::string* why = nullptr);

// The parameter of that name (ignoring case), or -1.
int find(const Sketch& sketch, const std::string& name);

// Works out every parameter, in the order they use each other, then every dimension with an
// expression, setting their values. A driven parameter is its dimension's value as last measured
// (see measure). Its dimension gone, it's a plain value from then on; its dimension made driving,
// likewise, and the dimension then uses it (by name). Throws SketchError saying what's wrong: a name it doesn't
// know, parameters that use each other in a loop, or an expression that doesn't come out (or
// comes out as a value the dimension can't have).
// Without `features`: parameters and dimensions only (a drag going on: no pattern remade). Texts'
// settings worked out too (their letters are then remade by the app: textshapes::refreshPathTexts).
void update(Sketch& sketch, bool features = true);

// A text's settings worked out (Text::settings) into its fields; true if any changed. Throws
// SketchError saying which (a height not above 0, a thickness below 0, a name it doesn't know).
bool applyTextSettings(const Sketch& sketch, Text& text);
// An annotation's tolerance worked out (DrawnDimension::settings: "upper", "lower"); true if it
// changed. Throws SketchError saying which.
bool applyAnnotationSettings(const Sketch& sketch, DrawnDimension& d);

// Driven dimensions' values measured from the geometry as it is, and driven parameters' with them.
// True if a driven parameter that something uses changed: then update and solve again (core::solve
// does).
bool measure(Sketch& sketch);

// What `expression` comes to with the drawing's parameters as they are. Throws SketchError.
double valueOf(const Sketch& sketch, const std::string& expression);

// A pattern's settings with those given as expressions (Constraint::settings) worked out; a count
// that doesn't come out whole is an error. Throws SketchError.
void applySettings(const Sketch& sketch, const std::map<std::string, std::string>& settings,
                   feature::LinearPatternParams& params);
void applySettings(const Sketch& sketch, const std::map<std::string, std::string>& settings,
                   feature::CircularPatternParams& params);

// What uses a parameter: other parameters (by name), dimensions, patterns and offsets, and texts
// and annotations (as $name).
struct Users
{
    std::vector<std::string> parameters;
    std::vector<Id> dimensions;  // (and patterns and offsets)
    std::vector<Id> texts;       // (and annotations)
    std::vector<Id> generated;   // what plugins made, run with it (see core::Generated)
    bool empty() const { return parameters.empty() && dimensions.empty() && texts.empty() && generated.empty(); }
};
Users usersOf(const Sketch& sketch, const std::string& name);

// A parameter renamed, and everywhere it's used: other parameters, dimensions, patterns and offsets,
// texts and annotations (as $from, and their settings). (Its values aren't worked out again.)
void rename(Sketch& sketch, const std::string& from, const std::string& to);

// `expression` with the name `from` (whole, ignoring case) written as `to` instead. (A text
// parameter's: its $from.)
std::string renamed(const std::string& expression, const std::string& from, const std::string& to);

// Parameters in text: $name or ${name} is the parameter's value (a text parameter's text; a
// number as the drawing's dimensions show it, without trailing zeros); \$ is a $. A name the
// drawing hasn't got is left as written.
std::string substitute(const Sketch& sketch, const std::string& text);
// The names a text uses ($name, ${name}), as written, each once.
std::vector<std::string> referencedIn(const std::string& text);
// A text with $from (and ${from}) written as $to.
std::string renamedRefs(const std::string& text, const std::string& from, const std::string& to);
// Whether a text uses parameters at all (has a $ not written \$).
bool hasRefs(const std::string& text);

}  // namespace core::parameters
