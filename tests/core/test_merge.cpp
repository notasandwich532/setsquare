// Drawings into drawings: part of one saved as its own (extract), a whole one brought into another
// (insert), with everything a drawing has, ids anew; its origin replaced by a point of its own when
// it's moved; refused when a parameter's name is taken.

#include <core/Builders.h>
#include <core/Features.h>
#include <core/Merge.h>
#include <core/Parameters.h>
#include <core/Serialize.h>
#include <core/Solver.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace core;
using Catch::Approx;

namespace
{
// A bracket: a 30 x 20 plate (its corner on the origin, its width the parameter w, the height a
// dimension), a hole in it (stroked, its diameter set), patterned twice along; the plate filled,
// a note on it and its width annotated; and on a second layer, a line level with the X axis.
struct Bracket
{
    Sketch s;
    build::Rectangle plate;
    Id hole = kNoId, pattern = kNoId, fill = kNoId, note = kNoId, width = kNoId, line = kNoId;
    Id top = kNoId;  // the second layer

    Bracket()
    {
        s.setParameters({{"w", "30", 0, ""}});
        s.ensureOrigin();
        plate = build::rectangle(s, s.addPoint(0, 0), s.addPoint(30, 20));
        s.addConstraint(ConstraintType::Coincident, {plate.corners[0], s.origin()});
        const Id wide = s.addConstraint(ConstraintType::HorizontalDistance, {plate.sides[0]}, 30);
        s.setConstraintExpression(wide, "w");
        s.addConstraint(ConstraintType::VerticalDistance, {plate.sides[1]}, 20);
        hole = s.addCircle(6, 10, 2);
        s.addConstraint(ConstraintType::Diameter, {hole}, 4);
        s.addConstraint(ConstraintType::Distance, {s.circle(hole).center, plate.sides[3]}, 6);
        s.addConstraint(ConstraintType::Distance, {s.circle(hole).center, plate.sides[0]}, 10);
        s.setStroke(hole, StrokeStyle{{0xff, 0, 0, 255}, 0.5, Dash::Solid, {}});
        pattern = feature::linearPattern(s, {hole}, {3, 8.0});
        Fill f;
        f.color = Color{0, 0x80, 0xff, 255};
        f.seed = Point{25, 3};
        f.layer = s.activeLayer();
        f.boundary.assign(plate.sides.begin(), plate.sides.end());  // (as the app finds it)
        fill = s.addFill(f);
        Text t;
        t.anchor = s.addPoint(2, 22);
        t.text = "Bracket";
        t.font = "Arial";
        note = s.addText(t);
        DrawnDimension d;
        d.kind = DrawnDimensionKind::Aligned;
        d.refs = {plate.sides[0]};
        width = s.addDrawnDimension(d);
        top = s.addLayer("Top", "Guides");
        s.setActiveLayer(top);
        line = s.addLine(0, 40, 30, 40);
        s.addConstraint(ConstraintType::Parallel, {line, s.xAxis()});
        s.setActiveLayer(s.layers().back().id);
        REQUIRE(solve(s).ok);
    }
};

Vec2 at(const Sketch& s, Id point)
{
    return {s.point(point).x, s.point(point).y};
}
}  // namespace

TEST_CASE("Merge: a whole drawing into another, everything it has, ids anew", "[merge]")
{
    Bracket b;
    const Sketch part = fromJson(toJson(b.s));
    const int dof = solve(const_cast<Sketch&>(b.s)).dof;

    Sketch drawing;
    drawing.addLine(-50, -50, -10, -10);  // (something there already: its ids are taken)
    merge::Options o;
    o.name = "bracket";
    const merge::Report r = merge::insert(drawing, part, o);

    // Two new layers, in the file's order (its top on top), with their sublayers and names.
    REQUIRE(r.layers.size() == 2);
    CHECK(drawing.layers().front().name == "Top");
    CHECK(drawing.layers()[1].name == "Layer 1 (2)");  // (taken: this drawing's own)
    CHECK(drawing.layers().back().name == "Layer 1");
    CHECK(drawing.annotationSublayer(drawing.layers()[1].id) != kNoId);  // (its annotations' own, still)
    // Everything came, nothing of the drawing's was touched.
    CHECK(r.curves == static_cast<int>(std::ranges::count_if(part.entities(), [&](const auto& kv) {
              return kv.second.kind() != EntityKind::Point && !part.isReference(kv.first);
          })));
    CHECK(r.constraints == static_cast<int>(part.constraints().size()));
    CHECK(r.fills == 1);
    CHECK(r.texts == 1);
    CHECK(r.annotations == 1);
    CHECK(r.dropped == 0);
    CHECK(r.origins.empty());  // (left where it was: on the drawing's origin)
    REQUIRE(drawing.parameters().size() == 1);
    CHECK(drawing.parameters()[0].name == "w");
    const Id hole = r.ids.at(b.hole);
    REQUIRE(drawing.stroke(hole));
    CHECK(drawing.stroke(hole)->color == (Color{0xff, 0, 0, 255}));
    CHECK(drawing.text(r.ids.at(b.note)).text == "Bracket");
    CHECK(drawing.drawnDimension(r.ids.at(b.width)).refs == std::vector<Id>{r.ids.at(b.plate.sides[0])});
    CHECK(drawing.fill(r.ids.at(b.fill)).layer == drawing.layerOf(hole));
    CHECK(drawing.layerOf(r.ids.at(b.line)) == drawing.layers().front().id);

    // Solved as it was, its width still the parameter's: change w and it follows.
    SolveResult solved = solve(drawing);
    CHECK(solved.ok);
    CHECK(solved.dof == dof + 4);  // (and the drawing's own line)
    CHECK(at(drawing, r.ids.at(b.plate.corners[2])).x == Approx(30));
    drawing.setParameters({{"w", "40", 0, ""}});
    parameters::update(drawing);
    REQUIRE(solve(drawing).ok);
    CHECK(at(drawing, r.ids.at(b.plate.corners[2])).x == Approx(40));
    // (And saves and opens.)
    CHECK(fromJson(toJson(drawing)).constraints().size() == drawing.constraints().size());
}

TEST_CASE("Merge: moved, its origin becomes a point of its own (and its axes, lines held level and upright)", "[merge]")
{
    Bracket b;
    const Sketch part = fromJson(toJson(b.s));
    Sketch drawing;
    merge::Options o;
    o.shift = {100, 50};
    const merge::Report r = merge::insert(drawing, part, o);
    REQUIRE(r.origins.size() == 2);  // (one in each layer that used it)
    CHECK(r.dropped == 0);
    const SolveResult solved = solve(drawing);
    REQUIRE(solved.ok);
    // Where it was moved to, its corner on its own origin point.
    const Id corner = r.ids.at(b.plate.corners[0]);
    CHECK(at(drawing, corner).x == Approx(100));
    CHECK(at(drawing, corner).y == Approx(50));
    const Id origin = r.origins.front();
    CHECK(drawing.layerOf(origin) == drawing.layerOf(corner));
    // That point is free: moved, the plate comes with it.
    drawing.point(origin).x = 120;
    REQUIRE(solveHolding(drawing, {origin}).ok);  // (as dragging it)
    CHECK(at(drawing, corner).x == Approx(120));
    CHECK(at(drawing, r.ids.at(b.plate.corners[2])).x == Approx(150));
    // The guide line is still level (parallel to its layer's own X axis line).
    const Line& guide = drawing.line(r.ids.at(b.line));
    CHECK(at(drawing, guide.p1).y == Approx(at(drawing, guide.p2).y));
}

TEST_CASE("Merge: refused when a parameter's name is in use", "[merge]")
{
    Bracket b;
    const Sketch part = fromJson(toJson(b.s));
    Sketch drawing;
    drawing.setParameters({{"W", "5", 0, ""}});  // (names ignore case)
    try {
        merge::insert(drawing, part, {});
        FAIL("should have been refused");
    }
    catch (const SketchError& e) {
        CHECK(std::string(e.what()).find("w") != std::string::npos);
    }
    CHECK(merge::clashingParameters(drawing, part) == std::vector<std::string>{"w"});
}

TEST_CASE("Merge: into the sublayer being edited, or new sublayers", "[merge]")
{
    Bracket b;
    const Sketch part = fromJson(toJson(b.s));
    Sketch drawing;
    merge::Options o;
    o.into = merge::Into::Sublayer;
    merge::Report r = merge::insert(drawing, part, o);
    CHECK(drawing.layers().size() == 1);
    CHECK(drawing.sublayerOf(r.ids.at(b.hole)) == drawing.activeSublayer());
    CHECK(drawing.sublayerOf(r.ids.at(b.width)) == drawing.annotationSublayer(drawing.activeLayer()));
    CHECK(solve(drawing).ok);

    Sketch more;
    o.into = merge::Into::NewSublayers;
    o.name = "bracket";
    r = merge::insert(more, part, o);
    CHECK(more.layers().size() == 1);
    CHECK(more.sublayer(more.sublayerOf(r.ids.at(b.hole))).name == "Layer 1 - Sublayer 1");
    CHECK(more.sublayer(more.sublayerOf(r.ids.at(b.line))).name == "Top - Guides");
    CHECK(solve(more).ok);
}

TEST_CASE("Merge: part of a drawing as its own, with what it's built on and needs", "[merge]")
{
    Bracket b;
    // The hole alone: its centre comes; the plate, the dimensions to it, w and the pattern don't.
    Sketch hole = merge::extract(b.s, {b.hole});
    CHECK(std::ranges::count_if(hole.entities(), [&](const auto& kv) { return !hole.isReference(kv.first); }) == 2);
    CHECK(hole.parameters().empty());
    CHECK(hole.constraints().size() == 1);  // (its diameter: on it alone)
    CHECK(hole.strokes().size() == 1);
    CHECK(hole.layers().size() == 1);
    CHECK(hole.layers().front().name == "Layer 1");
    CHECK(hole.page() == std::nullopt);

    // The plate's sides: the dimensions among them, the one tied to w (so w comes), its fill,
    // its annotation; tied to the origin as it was.
    std::vector<Id> sides(b.plate.sides.begin(), b.plate.sides.end());
    Sketch plate = merge::extract(b.s, sides);
    REQUIRE(plate.parameters().size() == 1);
    CHECK(plate.parameters()[0].name == "w");
    CHECK(plate.fills().size() == 1);
    CHECK(plate.drawnDimensions().size() == 1);
    CHECK(plate.texts().empty());  // (not chosen)
    CHECK(plate.origin() != kNoId);
    const SolveResult solved = solve(plate);
    CHECK(solved.ok);
    CHECK(solved.dof == 0);  // (the corner on the origin, the sizes: as it was)

    // A whole layer.
    Sketch top = merge::extract(b.s, {}, {}, {b.top});
    CHECK(top.layers().size() == 1);
    CHECK(top.layers().front().name == "Top");
    CHECK(top.sublayers().front().name == "Guides");
    CHECK(top.constraints().size() == 1);  // (level with the X axis, still)

    // Saved and brought back where it was: what it was.
    const Sketch reread = fromJson(toJson(plate));
    Sketch again;
    const merge::Report r = merge::insert(again, reread, {});
    CHECK(r.constraints == static_cast<int>(plate.constraints().size()));
    CHECK(solve(again).dof == 0);

    CHECK_THROWS_AS(merge::extract(b.s, {}), SketchError);  // (nothing)
}

TEST_CASE("Merge: what's on the page's frame comes too (onto the drawing's, or a stand-in)", "[merge]")
{
    // A line from the page's bottom-left corner, its other end at the middle of its top edge.
    Sketch s;
    s.setPage(Page{});
    const Id corner = s.pageCorners()[0];
    const Id end = s.addPoint(100, 297);
    const Id line = s.addLine(corner, end);
    s.addConstraint(ConstraintType::Midpoint, {end, s.pageEdges()[2]});
    REQUIRE(solve(s).ok);
    REQUIRE(solve(s).dof == 0);
    const Sketch part = fromJson(toJson(merge::extract(s, {line})));
    REQUIRE(part.page());
    Id inPart = kNoId;  // (its ids are its own)
    for (const auto& [id, e] : part.entities()) {
        if (e.kind() == EntityKind::Line && !part.isReference(id)) {
            inPart = id;
        }
    }
    REQUIRE(inPart != kNoId);

    // Into a drawing with the same page: onto its frame.
    Sketch same;
    same.setPage(Page{});
    merge::Report r = merge::insert(same, part, {});
    CHECK(r.pageFrames == 0);
    CHECK(r.constraints == 1);
    CHECK(same.line(r.ids.at(inPart)).p1 == same.pageCorners()[0]);
    CHECK(solve(same).dof == 0);

    // Into one without a page: onto a fixed stand-in where its page was; as constrained as it was.
    Sketch none;
    r = merge::insert(none, part, {});
    CHECK(r.pageFrames == 1);
    CHECK(r.constraints == 1);
    CHECK(r.curves == 1);
    SolveResult solved = solve(none);
    CHECK(solved.ok);
    CHECK(solved.dof == 0);
    CHECK(none.point(none.line(r.ids.at(inPart)).p2).x == Approx(105));  // (the middle of the top: 210 / 2)

    // Moved: the stand-in comes too, level, free to be put where it's wanted.
    Sketch moved;
    merge::Options o;
    o.shift = {50, 50};
    r = merge::insert(moved, part, o);
    CHECK(r.pageFrames == 1);
    solved = solve(moved);
    CHECK(solved.ok);
    CHECK(solved.dof == 2);  // (where it goes; it's level)
    const Line& l = moved.line(r.ids.at(inPart));
    CHECK(moved.point(l.p1).x == Approx(50));
    CHECK(moved.point(l.p2).x == Approx(155));
    CHECK(moved.point(l.p2).y == Approx(347));
}
TEST_CASE("Merge: pasting, with constraints, expressions, texts, annotations and fixed points; stand-ins for the origin and axes", "[merge][paste]")
{
    Bracket b;
    Sketch& s = b.s;
    const Id pin = s.addPoint(-5, -5);
    s.entity(pin).fixed = true;
    std::vector<Id> items(b.plate.sides.begin(), b.plate.sides.end());
    items.insert(items.end(), {b.hole, b.note, b.width, b.line, pin});
    std::map<Id, Id> taken;
    const Sketch fragment = fromJson(toJson(merge::extract(s, items, {}, {}, &taken)));  // (as the clipboard has it)

    // Into the drawing it came from: its parameter is the drawing's, not refused.
    const Id active = s.activeSublayer();
    merge::Report r = merge::paste(s, fragment, {200, 100});
    const std::map<Id, Id> inFragment = taken;
    for (auto& [id, made] : taken) {
        made = r.ids.at(made);  // (from the original to what was pasted)
    }
    r.ids = taken;
    CHECK(s.parameters().size() == 1);
    CHECK(r.parameters == 0);
    CHECK(r.dropped == 0);
    CHECK(r.constraints == static_cast<int>(fragment.constraints().size()));
    CHECK(r.texts == 1);
    CHECK(r.annotations == 1);
    CHECK(s.text(r.ids.at(b.note)).text == "Bracket");
    CHECK(s.drawnDimension(r.ids.at(b.width)).refs == std::vector<Id>{r.ids.at(b.plate.sides[0])});
    CHECK(s.entity(r.ids.at(pin)).fixed);
    // All into the sublayer being edited (the guide line too, from the other layer).
    CHECK(s.entity(r.ids.at(b.line)).sublayer == active);
    CHECK(s.entity(r.ids.at(b.hole)).sublayer == active);

    // Its origin a point of its own, where the corner on it went; its axes construction lines
    // through that point, level and upright, across its extent (x -5..30, y -5..40).
    REQUIRE(r.origins.size() == 1);
    const Id origin = r.origins.front();
    REQUIRE(solve(s).ok);
    const Id corner = r.ids.at(b.plate.corners[0]);
    CHECK(at(s, corner).x == Approx(at(s, origin).x));
    CHECK(at(s, corner).y == Approx(at(s, origin).y));
    CHECK(at(s, origin).x == Approx(200 - 12.5));  // (centred: its extent is -5..30 by -5..40)
    std::vector<Id> lines;
    for (Id id : r.standIns) {
        if (s.entity(id).kind() == EntityKind::Line) {
            lines.push_back(id);
            CHECK(s.entity(id).construction);
        }
    }
    REQUIRE(lines.size() == 2);
    const Line& xLine = s.line(lines[0]);
    const Line& yLine = s.line(lines[1]);
    CHECK(at(s, xLine.p1).y == Approx(at(s, origin).y));
    CHECK(at(s, xLine.p2).y == Approx(at(s, origin).y));
    CHECK(at(s, xLine.p2).x - at(s, xLine.p1).x == Approx(35));
    CHECK(at(s, yLine.p1).x == Approx(at(s, origin).x));
    CHECK(at(s, yLine.p2).y - at(s, yLine.p1).y == Approx(45));

    // Both widths still the parameter's.
    CHECK(std::ranges::count_if(s.constraints(), [](const auto& kv) { return kv.second.expression == "w"; }) == 2);
    s.setParameters({{"w", "40", 0, ""}});
    parameters::update(s);
    REQUIRE(solve(s).ok);
    CHECK(at(s, b.plate.corners[2]).x == Approx(40));
    CHECK(at(s, r.ids.at(b.plate.corners[2])).x - at(s, corner).x == Approx(40));
    // Its origin point is free: moved, what's on it comes along.
    s.point(origin).x += 10;
    REQUIRE(solveHolding(s, {origin}).ok);
    CHECK(at(s, corner).x == Approx(at(s, origin).x));
    const Line& guide = s.line(r.ids.at(b.line));
    CHECK(at(s, guide.p1).y == Approx(at(s, guide.p2).y));  // (still level with its X axis line)

    // Into another drawing: its parameters come where it hasn't them, else are that drawing's.
    Sketch other;
    merge::paste(other, fragment, {0, 0});
    REQUIRE(other.parameters().size() == 1);
    CHECK(other.parameters()[0].expression == "30");
    Sketch wider;
    wider.setParameters({{"W", "50", 0, ""}});
    const merge::Report w = merge::paste(wider, fragment, {0, 0});
    CHECK(w.parameters == 0);
    REQUIRE(solve(wider).ok);
    const Id c0 = w.ids.at(inFragment.at(b.plate.corners[0])), c2 = w.ids.at(inFragment.at(b.plate.corners[2]));
    CHECK(at(wider, c2).x - at(wider, c0).x == Approx(50));
}
