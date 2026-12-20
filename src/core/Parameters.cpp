#include "Parameters.h"

#include "Dimensions.h"
#include "Expression.h"
#include "Features.h"

#include <cmath>
#include <cstdio>

#include <algorithm>
#include <cctype>
#include <optional>

namespace core::parameters
{

namespace
{
// A number as people write it (2.5, not 2.500000).
std::string number(double v)
{
    char text[32];
    std::snprintf(text, sizeof text, "%g", v);
    return text;
}

// A value kept as a parameter's expression: in full (12 significant figures).
std::string exact(double v)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.12g", v);
    return text;
}

bool sameName(const std::string& a, const std::string& b)
{
    return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

bool nameStart(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}
bool namePart(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// Goes through a text's $name and ${name}: each written as `ref` says (nothing: as it was). With
// `unescape`, \$ is written $ (else left as \$, as written).
using RefFn = std::function<std::optional<std::string>(const std::string& name, bool braced)>;
std::string walk(const std::string& s, bool unescape, const RefFn& ref)
{
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '\\' && i + 1 < s.size() && s[i + 1] == '$') {
            out += unescape ? "$" : "\\$";
            i += 2;
            continue;
        }
        if (c == '$') {
            std::string name;
            size_t next = i + 1;
            bool braced = false;
            if (i + 1 < s.size() && s[i + 1] == '{') {
                const size_t close = s.find('}', i + 2);
                if (close != std::string::npos) {
                    name = s.substr(i + 2, close - i - 2);
                    next = close + 1;
                    braced = true;
                }
            }
            else {
                size_t j = i + 1;
                if (j < s.size() && nameStart(s[j])) {
                    while (j < s.size() && namePart(s[j])) {
                        ++j;
                    }
                    name = s.substr(i + 1, j - i - 1);
                    next = j;
                }
            }
            const bool valid = !name.empty() && nameStart(name.front()) && std::ranges::all_of(name, namePart);
            if (valid) {
                if (const std::optional<std::string> with = ref(name, braced)) {
                    out += *with;
                    i = next;
                    continue;
                }
            }
            out += c;  // (not a parameter: as written)
            ++i;
            continue;
        }
        out += c;
        ++i;
    }
    return out;
}

// A number in a text: as the drawing's dimensions round it, without trailing zeros.
std::string shownNumber(const Sketch& sketch, double v)
{
    if (!std::isfinite(v) || std::abs(v) >= 1e15) {
        char huge[32];
        std::snprintf(huge, sizeof huge, "%g", v);  // (too long written out)
        return huge;
    }
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", std::max(0, sketch.dimensionDecimals()), v);
    std::string out = text;
    if (out.find('.') != std::string::npos) {
        while (out.back() == '0') {
            out.pop_back();
        }
        if (out.back() == '.') {
            out.pop_back();
        }
    }
    if (out == "-0") {
        out = "0";
    }
    return out;
}

std::string shown(const Sketch& sketch, const Parameter& p)
{
    return p.isText() ? p.text : shownNumber(sketch, p.value);
}

// A text parameter's expression without its quotes.
std::string unquoted(const Parameter& p)
{
    const std::string& e = p.expression;
    if (e.size() < 2 || e.back() != '"') {
        throw SketchError("a text parameter's value goes in double quotes, \"like this\"");  // (named by update)
    }
    return e.substr(1, e.size() - 2);
}

[[noreturn]] void notANumber(const std::string& name)
{
    throw SketchError(name + " is text: it goes in texts and annotations (as $" + name + "), not in sums");
}
}  // namespace

bool validName(const std::string& name, std::string* why)
{
    auto no = [&](const std::string& reason) {
        if (why) {
            *why = reason;
        }
        return false;
    };
    if (name.empty()) {
        return no("a parameter needs a name");
    }
    if (!nameStart(name.front()) || !std::ranges::all_of(name, namePart)) {
        return no("'" + name + "': a name is letters, digits and _, starting with a letter");
    }
    if (isBuiltInName(name)) {
        return no("'" + name + "' already means something in expressions (a constant, unit or function)");
    }
    return true;
}

int find(const Sketch& sketch, const std::string& name)
{
    const auto& all = sketch.parameters();
    for (size_t i = 0; i < all.size(); ++i) {
        if (sameName(all[i].name, name)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void update(Sketch& sketch, bool features)
{
    std::vector<Parameter> all = sketch.parameters();
    // Driven parameters whose dimension is gone, or drives now: ordinary ones, holding its value; a
    // dimension that drives then uses its parameter (so the link stays, and shows).
    for (Parameter& p : all) {
        if (p.source == kNoId || p.sourcePage != sketch.pageId()  // (measured on another page: as it was there)
            || (sketch.hasConstraint(p.source) && sketch.constraint(p.source).driven)) {
            continue;
        }
        if (sketch.hasConstraint(p.source)) {
            p.value = sketch.constraint(p.source).value;
            if (sketch.constraint(p.source).expression.empty()) {
                sketch.setConstraintExpression(p.source, p.name);
            }
        }
        p.expression = exact(p.value);
        p.source = kNoId;
    }
    enum class State { Todo, Working, Done };
    std::vector<State> state(all.size(), State::Todo);
    std::vector<std::string> path;  // (the parameters being worked out, for saying where a loop is)

    std::function<double(size_t)> valueOf = [&](size_t i) -> double {
        if (state[i] == State::Done) {
            return all[i].value;
        }
        if (state[i] == State::Working) {
            std::string loop;
            const auto from = std::ranges::find(path, all[i].name);
            for (auto it = from; it != path.end(); ++it) {
                loop += *it + " \xE2\x86\x92 ";  // →
            }
            throw SketchError("parameters use each other in a loop: " + loop + all[i].name);
        }
        if (all[i].source != kNoId) {
            // Driven: what its dimension measures (on another page: what it measured there).
            if (all[i].sourcePage == sketch.pageId()) {
                all[i].value = sketch.constraint(all[i].source).value;
            }
            state[i] = State::Done;
            return all[i].value;
        }
        state[i] = State::Working;
        path.push_back(all[i].name);
        try {
            if (all[i].isText()) {
                // Text: what's in its quotes, with the parameters it uses ($name) in it.
                all[i].text = walk(unquoted(all[i]), true, [&](const std::string& name, bool) -> std::optional<std::string> {
                    const int j = find(sketch, name);
                    if (j < 0) {
                        return std::nullopt;
                    }
                    valueOf(static_cast<size_t>(j));
                    return shown(sketch, all[static_cast<size_t>(j)]);
                });
                all[i].value = 0.0;
            }
            else {
                all[i].text.clear();
                all[i].value = evaluate(all[i].expression, [&](const std::string& name) -> std::optional<double> {
                    const int j = find(sketch, name);
                    if (j < 0) {
                        return std::nullopt;
                    }
                    if (all[static_cast<size_t>(j)].isText()) {
                        notANumber(all[static_cast<size_t>(j)].name);
                    }
                    return valueOf(static_cast<size_t>(j));
                });
            }
        }
        catch (const SketchError& e) {
            const std::string what = e.what();
            // (A loop's own message says where it is; others say which parameter.)
            throw SketchError(what.starts_with("parameters use") ? what : all[i].name + ": " + what);
        }
        path.pop_back();
        state[i] = State::Done;
        return all[i].value;
    };
    for (size_t i = 0; i < all.size(); ++i) {
        valueOf(i);
    }
    sketch.setParameters(all);

    // The dimensions: parameters only.
    auto lookup = [&](const std::string& name) -> std::optional<double> {
        const int j = find(sketch, name);
        if (j >= 0 && all[static_cast<size_t>(j)].isText()) {
            notANumber(all[static_cast<size_t>(j)].name);
        }
        return j < 0 ? std::nullopt : std::optional<double>(all[static_cast<size_t>(j)].value);
    };
    std::vector<std::pair<Id, std::string>> driven;
    for (const auto& [id, c] : sketch.constraints()) {
        if (!c.expression.empty() && !c.driven) {
            driven.emplace_back(id, c.expression);
        }
    }
    for (const auto& [id, expression] : driven) {
        try {
            sketch.setConstraintValue(id, evaluate(expression, lookup));
        }
        catch (const SketchError& e) {
            throw SketchError("dimension d" + std::to_string(id) + " (" + expression + "): " + e.what());
        }
    }

    // Texts' settings.
    std::vector<Text> resized;
    for (const auto& [id, t] : sketch.texts()) {
        if (!t.settings.empty()) {
            Text changed = t;
            if (applyTextSettings(sketch, changed)) {
                resized.push_back(std::move(changed));
            }
        }
    }
    for (Text& t : resized) {
        sketch.setText(std::move(t));
    }
    if (!resized.empty()) {
        feature::syncPatternTexts(sketch);  // (patterns' copies of them, as they are now: turned with them)
    }

    // Annotations' tolerances.
    std::vector<DrawnDimension> tolerances;
    for (const auto& [id, d] : sketch.drawnDimensions()) {
        if (d.settings.empty()) {
            continue;
        }
        DrawnDimension changed = d;
        if (applyAnnotationSettings(sketch, changed)) {
            tolerances.push_back(std::move(changed));
        }
    }
    for (const DrawnDimension& d : tolerances) {
        sketch.setDrawnDimension(d);
    }

    // Patterns' and offsets' settings. (A pattern given a new count is made again, with a new id.)
    if (!features) {
        return;
    }
    std::vector<Id> withSettings;
    for (const auto& [id, c] : sketch.constraints()) {
        if (!c.settings.empty()) {
            withSettings.push_back(id);
        }
    }
    for (Id id : withSettings) {
        const Constraint c = sketch.constraint(id);
        const std::string what = c.type == ConstraintType::Offset ? "offset" : "pattern";
        auto value = [&](const char* key, double& field) {
            const auto it = c.settings.find(key);
            if (it == c.settings.end()) {
                return;
            }
            try {
                field = evaluate(it->second, lookup);
            }
            catch (const SketchError& e) {
                throw SketchError(what + " k" + std::to_string(id) + " (" + key + " = "
                                  + it->second + "): " + e.what());
            }
        };
        auto whole = [&](const char* key, int& field) {
            double v = field;
            value(key, v);
            if (std::abs(v - std::round(v)) > 1e-9) {
                throw SketchError(what + " k" + std::to_string(id) + " (" + key + " = "
                                  + c.settings.at(key) + "): a count has to come out whole, not " + number(v));
            }
            field = static_cast<int>(std::lround(v));
        };
        if (c.type == ConstraintType::LinearPattern) {
            feature::LinearPatternParams p = feature::linearParams(c), was = p;
            whole("count", p.count);
            value("spacing", p.spacing);
            value("angle", p.angle);
            whole("count2", p.count2);
            value("spacing2", p.spacing2);
            if (p.count != was.count || p.spacing != was.spacing || p.angle != was.angle || p.count2 != was.count2
                || p.spacing2 != was.spacing2) {
                feature::setLinearPattern(sketch, id, p);
            }
        }
        else if (c.type == ConstraintType::CircularPattern) {
            feature::CircularPatternParams p = feature::circularParams(c), was = p;
            whole("count", p.count);
            value("angle", p.angle);
            if (p.count != was.count || p.angle != was.angle) {
                feature::setCircularPattern(sketch, id, p);
            }
        }
        else if (c.type == ConstraintType::Offset) {
            double d = c.value;
            value("distance", d);
            if (d != c.value) {
                sketch.setConstraintValue(id, d);
            }
        }
    }
}

bool measure(Sketch& sketch)
{
    std::vector<std::pair<Id, double>> measured;
    for (const auto& [id, c] : sketch.constraints()) {
        if (c.driven) {
            try {
                measured.emplace_back(id, core::measure(sketch, c.type, c.refs, c.flip));
            }
            catch (const SketchError&) {
                // (what it measures is gone or degenerate: as it was)
            }
        }
    }
    for (const auto& [id, v] : measured) {
        try {
            sketch.setConstraintValue(id, v);
        }
        catch (const SketchError&) {
            // (a value no dimension can have, e.g. two points together: as it was)
        }
    }
    // Driven parameters take what their dimensions measure now (whether or not anything uses them:
    // they're shown, and read by scripts); one something uses that changed needs working out again.
    bool stale = false, changed = false;
    std::vector<Parameter> all = sketch.parameters();
    for (Parameter& p : all) {
        if (p.source == kNoId || p.sourcePage != sketch.pageId()) {
            continue;
        }
        if (!sketch.hasConstraint(p.source) || !sketch.constraint(p.source).driven) {
            stale = true;  // (its dimension gone, or driving now: update makes it an ordinary one)
            continue;
        }
        const double now = sketch.constraint(p.source).value;
        if (std::abs(now - p.value) > 1e-9 * std::max(1.0, std::abs(p.value))) {
            changed = true;
            if (!usersOf(sketch, p.name).empty()) {
                stale = true;
            }
        }
        p.value = now;
    }
    if (changed) {
        sketch.setParameters(std::move(all));
    }
    return stale;
}

double valueOf(const Sketch& sketch, const std::string& expression)
{
    return evaluate(expression, [&](const std::string& name) -> std::optional<double> {
        const int at = find(sketch, name);
        if (at >= 0 && sketch.parameters()[static_cast<size_t>(at)].isText()) {
            notANumber(sketch.parameters()[static_cast<size_t>(at)].name);
        }
        return at < 0 ? std::nullopt : std::optional<double>(sketch.parameters()[static_cast<size_t>(at)].value);
    });
}

bool applyTextSettings(const Sketch& sketch, Text& t)
{
    const Text before = t;
    for (const auto& [key, expression] : t.settings) {
        double v = 0.0;
        try {
            v = valueOf(sketch, expression);
        }
        catch (const SketchError& e) {
            throw SketchError("text t" + std::to_string(t.id) + " (" + key + " = " + expression + "): " + e.what());
        }
        auto refuse = [&](const char* why) {
            throw SketchError("text t" + std::to_string(t.id) + " (" + key + " = " + expression + "): " + why + ", not "
                              + number(v));
        };
        if (key == "height") {
            if (!(v > 0.0)) {
                refuse("a height has to be more than 0");
            }
            t.height = v;
        }
        else if (key == "spacing") {
            t.spacing = v;
        }
        else if (key == "angle") {
            if (t.path == kNoId && !t.inBox()) {  // (a path or box sets its own)
                t.angle = v;
            }
        }
        else if (key == "min_thickness") {
            if (v < 0.0) {
                refuse("a thickness can't be less than 0");
            }
            t.minThickness = v;
        }
    }
    return t.height != before.height || t.spacing != before.spacing || t.angle != before.angle
        || t.minThickness != before.minThickness;
}

bool applyAnnotationSettings(const Sketch& sketch, DrawnDimension& d)
{
    const double upper = d.upper, lower = d.lower;
    for (const auto& [key, expression] : d.settings) {
        double v = 0.0;
        try {
            v = valueOf(sketch, expression);
        }
        catch (const SketchError& e) {
            throw SketchError("annotation a" + std::to_string(d.id) + " (" + key + " = " + expression + "): " + e.what());
        }
        (key == "lower" ? d.lower : d.upper) = v;
    }
    return d.upper != upper || d.lower != lower;
}

std::string substitute(const Sketch& sketch, const std::string& text)
{
    if (text.find('$') == std::string::npos) {
        return text;
    }
    return walk(text, true, [&](const std::string& name, bool) -> std::optional<std::string> {
        const int j = find(sketch, name);
        return j < 0 ? std::nullopt : std::optional<std::string>(shown(sketch, sketch.parameters()[static_cast<size_t>(j)]));
    });
}

std::vector<std::string> referencedIn(const std::string& text)
{
    std::vector<std::string> out;
    if (text.find('$') == std::string::npos) {
        return out;
    }
    walk(text, false, [&](const std::string& name, bool) -> std::optional<std::string> {
        if (std::ranges::none_of(out, [&](const std::string& n) { return sameName(n, name); })) {
            out.push_back(name);
        }
        return std::nullopt;
    });
    return out;
}

std::string renamedRefs(const std::string& text, const std::string& from, const std::string& to)
{
    if (text.find('$') == std::string::npos) {
        return text;
    }
    return walk(text, false, [&](const std::string& name, bool braced) -> std::optional<std::string> {
        if (!sameName(name, from)) {
            return std::nullopt;
        }
        return braced ? "${" + to + "}" : "$" + to;
    });
}

bool hasRefs(const std::string& text)
{
    return !referencedIn(text).empty();
}

namespace
{
void setting(const Sketch& s, const std::map<std::string, std::string>& settings, const char* key, double& field)
{
    if (const auto it = settings.find(key); it != settings.end()) {
        try {
            field = valueOf(s, it->second);
        }
        catch (const SketchError& e) {
            throw SketchError(std::string(key) + " (" + it->second + "): " + e.what());
        }
    }
}
void wholeSetting(const Sketch& s, const std::map<std::string, std::string>& settings, const char* key, int& field)
{
    double v = field;
    setting(s, settings, key, v);
    if (std::abs(v - std::round(v)) > 1e-9) {
        throw SketchError(std::string(key) + " (" + settings.at(key) + "): a count has to come out whole, not " + number(v));
    }
    field = static_cast<int>(std::lround(v));
}
}  // namespace

void applySettings(const Sketch& s, const std::map<std::string, std::string>& settings, feature::LinearPatternParams& p)
{
    wholeSetting(s, settings, "count", p.count);
    setting(s, settings, "spacing", p.spacing);
    setting(s, settings, "angle", p.angle);
    wholeSetting(s, settings, "count2", p.count2);
    setting(s, settings, "spacing2", p.spacing2);
}

void applySettings(const Sketch& s, const std::map<std::string, std::string>& settings, feature::CircularPatternParams& p)
{
    wholeSetting(s, settings, "count", p.count);
    setting(s, settings, "angle", p.angle);
}

Users usersOf(const Sketch& sketch, const std::string& name)
{
    Users out;
    auto uses = [&](const std::string& expression) {
        return std::ranges::any_of(namesIn(expression), [&](const std::string& n) { return sameName(n, name); });
    };
    auto refers = [&](const std::string& text) {
        return std::ranges::any_of(referencedIn(text), [&](const std::string& n) { return sameName(n, name); });
    };
    for (const Parameter& p : sketch.parameters()) {
        if (!sameName(p.name, name) && (p.isText() ? refers(p.expression) : uses(p.expression))) {
            out.parameters.push_back(p.name);
        }
    }
    for (const auto& [id, t] : sketch.texts()) {
        const bool setting = std::ranges::any_of(t.settings, [&](const auto& kv) { return uses(kv.second); });
        if (!t.isPatternCopy() && (refers(t.text) || setting)) {
            out.texts.push_back(id);
        }
    }
    for (const auto& [id, d] : sketch.drawnDimensions()) {
        const bool setting = std::ranges::any_of(d.settings, [&](const auto& kv) { return uses(kv.second); });
        if (refers(d.text) || setting) {
            out.texts.push_back(id);
        }
    }
    for (const auto& [id, g] : sketch.generated()) {
        if (std::ranges::any_of(g.inputs, [&](const GeneratedInput& in) { return uses(in.expression); })) {
            out.generated.push_back(id);
        }
    }
    for (const auto& [id, c] : sketch.constraints()) {
        const bool setting = std::ranges::any_of(c.settings, [&](const auto& kv) { return uses(kv.second); });
        if ((!c.expression.empty() && uses(c.expression)) || setting) {
            out.dimensions.push_back(id);
        }
    }
    return out;
}

void rename(Sketch& s, const std::string& was, const std::string& b)
{
    std::vector<Parameter> all = s.parameters();
    for (Parameter& p : all) {
        p.expression = renamed(p.expression, was, b);
        if (sameName(p.name, was)) {
            p.name = b;
        }
    }
    s.setParameters(all);
    std::vector<Id> constraints;
    for (const auto& [id, c] : s.constraints()) {
        constraints.push_back(id);
    }
    for (Id d : constraints) {
        const Constraint& c = s.constraint(d);
        if (!c.expression.empty()) {
            s.setConstraintExpression(d, renamed(c.expression, was, b));
        }
        if (!s.constraint(d).settings.empty()) {
            auto settings = s.constraint(d).settings;  // (a pattern's or offset's)
            for (auto& [key, expression] : settings) {
                expression = renamed(expression, was, b);
            }
            s.setConstraintSettings(d, settings);
        }
    }
    // Texts and annotations using it ($was): $b (pattern copies of texts too; what they show is the same).
    std::vector<Text> texts;
    for (const auto& [id, t] : s.texts()) {
        Text changed = t;
        changed.text = renamedRefs(t.text, was, b);
        for (auto& [key, expression] : changed.settings) {  // (its height, ..., worked out)
            expression = renamed(expression, was, b);
        }
        if (changed.text != t.text || changed.settings != t.settings) {
            texts.push_back(std::move(changed));
        }
    }
    for (const Text& t : texts) {
        s.setText(t);
    }
    std::vector<DrawnDimension> dims;
    for (const auto& [id, d] : s.drawnDimensions()) {
        DrawnDimension changed = d;
        changed.text = renamedRefs(d.text, was, b);
        for (auto& [key, expression] : changed.settings) {  // (its tolerance, worked out)
            expression = renamed(expression, was, b);
        }
        if (changed.text != d.text || changed.settings != d.settings) {
            dims.push_back(std::move(changed));
        }
    }
    for (const DrawnDimension& d : dims) {
        s.setDrawnDimension(d);
    }
    // What plugins made, run with it: the sums they'll be run with again.
    std::vector<Generated> generated;
    for (const auto& [id, g] : s.generated()) {
        Generated changed = g;
        for (GeneratedInput& in : changed.inputs) {
            in.expression = renamed(in.expression, was, b);
        }
        if (changed.inputs != g.inputs) {
            generated.push_back(std::move(changed));
        }
    }
    for (const Generated& g : generated) {
        s.setGenerated(g);
    }
}

std::string renamed(const std::string& expression, const std::string& from, const std::string& to)
{
    if (!expression.empty() && expression.front() == '"') {
        return renamedRefs(expression, from, to);  // (a text parameter's: its $from)
    }
    std::string out;
    size_t i = 0;
    const size_t n = expression.size();
    while (i < n) {
        const char c = expression[i];
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            // A number, with any exponent (so the e of 1e3 isn't taken for a name).
            const size_t start = i;
            while (i < n && (std::isdigit(static_cast<unsigned char>(expression[i])) || expression[i] == '.')) {
                ++i;
            }
            if (i < n && (expression[i] == 'e' || expression[i] == 'E')) {
                size_t q = i + 1;
                if (q < n && (expression[q] == '+' || expression[q] == '-')) {
                    ++q;
                }
                if (q < n && std::isdigit(static_cast<unsigned char>(expression[q]))) {
                    i = q;
                    while (i < n && std::isdigit(static_cast<unsigned char>(expression[i]))) {
                        ++i;
                    }
                }
            }
            out += expression.substr(start, i - start);
            continue;
        }
        if (nameStart(c)) {
            const size_t start = i;
            while (i < n && namePart(expression[i])) {
                ++i;
            }
            const std::string name = expression.substr(start, i - start);
            size_t after = i;
            while (after < n && std::isspace(static_cast<unsigned char>(expression[after]))) {
                ++after;
            }
            const bool function = after < n && expression[after] == '(';
            out += !function && sameName(name, from) ? to : name;
            continue;
        }
        out += c;
        ++i;
    }
    return out;
}

}  // namespace core::parameters
