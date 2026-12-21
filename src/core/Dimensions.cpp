#include "Dimensions.h"

#include "Curves.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace core
{

namespace
{
constexpr double kPi = std::numbers::pi;

Vec2 pos(const Sketch& s, Id point)
{
    const Point& p = s.point(point);
    return {p.x, p.y};
}

Vec2 sub(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 add(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
Vec2 mul(Vec2 a, double k) { return {a.x * k, a.y * k}; }
double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
double norm(Vec2 a) { return std::hypot(a.x, a.y); }
Vec2 mid(Vec2 a, Vec2 b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }

Vec2 unit(Vec2 a, Vec2 fallback = {1, 0})
{
    const double n = norm(a);
    return n > 1e-12 ? Vec2{a.x / n, a.y / n} : fallback;
}

double wrapPi(double a)
{
    while (a > kPi) {
        a -= 2 * kPi;
    }
    while (a <= -kPi) {
        a += 2 * kPi;
    }
    return a;
}

void lineEnds(const Sketch& s, Id line, Vec2& a, Vec2& b)
{
    const Line& l = s.line(line);
    a = pos(s, l.p1);
    b = pos(s, l.p2);
}

// Endpoints of a two-point measurement: (point, point) or (line).
void measuredPoints(const Sketch& s, const std::vector<Id>& refs, Vec2& a, Vec2& b)
{
    if (refs.size() == 1) {
        lineEnds(s, refs[0], a, b);
    }
    else {
        a = pos(s, refs[0]);
        b = pos(s, refs[1]);
    }
}

// Foot of the perpendicular from p onto the infinite line through a-b.
Vec2 foot(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 d = sub(b, a);
    const double l2 = dot(d, d);
    if (l2 == 0.0) {
        return a;
    }
    return add(a, mul(d, dot(sub(p, a), d) / l2));
}

double roundRadius(const Sketch& s, Id id)
{
    const Entity& e = s.entity(id);
    if (e.kind() == EntityKind::Circle) {
        return std::get<Circle>(e.geom).radius;
    }
    if (s.isElliptic(id)) {  // (its major semi-axis)
        const std::array<Id, 3> ax = s.ellipseAxes(id);
        const Vec2 c = pos(s, ax[0]), m = pos(s, ax[1]);
        return std::hypot(m.x - c.x, m.y - c.y);
    }
    if (const auto* iv = std::get_if<Involute>(&e.geom)) {  // (its base circle's)
        return norm(sub(pos(s, iv->base), pos(s, iv->center)));
    }
    return s.arcRadius(id);
}

Vec2 roundCenter(const Sketch& s, Id id)
{
    const Entity& e = s.entity(id);
    if (e.kind() == EntityKind::Circle) {
        return pos(s, std::get<Circle>(e.geom).center);
    }
    if (s.isElliptic(id)) {
        return pos(s, s.ellipseAxes(id)[0]);
    }
    if (const auto* iv = std::get_if<Involute>(&e.geom)) {
        return pos(s, iv->center);
    }
    return pos(s, std::get<Arc>(e.geom).center);
}

double lineAngle(const Sketch& s, Id line)
{
    Vec2 a, b;
    lineEnds(s, line, a, b);
    return std::atan2(b.y - a.y, b.x - a.x);
}

// Directions of the two rays an angle dimension measures between.
void rayAngles(const Sketch& s, const std::vector<Id>& refs, std::uint8_t flip, double& r1, double& r2)
{
    r1 = lineAngle(s, refs[0]) + ((flip & 1) ? kPi : 0.0);
    r2 = lineAngle(s, refs[1]) + ((flip & 2) ? kPi : 0.0);
}

bool intersect(const Sketch& s, Id l1, Id l2, Vec2& x)
{
    Vec2 a1, b1, a2, b2;
    lineEnds(s, l1, a1, b1);
    lineEnds(s, l2, a2, b2);
    const Vec2 d1 = sub(b1, a1), d2 = sub(b2, a2);
    const double cross = d1.x * d2.y - d1.y * d2.x;
    if (std::abs(cross) < 1e-12 * norm(d1) * norm(d2)) {
        return false;
    }
    const double t = ((a2.x - a1.x) * d2.y - (a2.y - a1.y) * d2.x) / cross;
    x = add(a1, mul(d1, t));
    return true;
}
}  // namespace

std::uint8_t angleFlipAt(const Sketch& s, Id line1, Id line2, Vec2 at)
{
    Vec2 x;
    if (!intersect(s, line1, line2, x)) {
        return 0;
    }
    const double m = std::atan2(at.y - x.y, at.x - x.x);
    // The sector between the two rays (the smaller way round) that contains the mouse.
    for (std::uint8_t flip = 0; flip < 4; ++flip) {
        double r1, r2;
        rayAngles(s, {line1, line2}, flip, r1, r2);
        const double sweep = wrapPi(r2 - r1);
        const double toMouse = wrapPi(m - r1);
        if ((sweep >= 0 && toMouse >= 0 && toMouse <= sweep) || (sweep < 0 && toMouse <= 0 && toMouse >= sweep)) {
            return flip;
        }
    }
    return 0;
}

double measure(const Sketch& s, ConstraintType type, const std::vector<Id>& refs, std::uint8_t flip)
{
    switch (type) {
        case ConstraintType::Distance: {
            if (refs.size() == 1 && s.entity(refs[0]).kind() == EntityKind::Involute) {
                return 2 * kPi * roundRadius(s, refs[0]);  // (the spacing of its turns)
            }
            if (refs.size() == 2 && s.isRound(refs[0]) && s.isRound(refs[1])) {
                return std::abs(roundRadius(s, refs[0]) - roundRadius(s, refs[1]));  // the gap between them
            }
            if (refs.size() == 2 && s.entity(refs[1]).kind() == EntityKind::Line) {
                Vec2 a, b;
                lineEnds(s, refs[1], a, b);
                const Vec2 p = pos(s, refs[0]);
                return norm(sub(p, foot(p, a, b)));
            }
            Vec2 a, b;
            measuredPoints(s, refs, a, b);
            return norm(sub(b, a));
        }
        case ConstraintType::HorizontalDistance:
        case ConstraintType::VerticalDistance: {
            Vec2 a, b;
            measuredPoints(s, refs, a, b);
            return type == ConstraintType::HorizontalDistance ? std::abs(b.x - a.x) : std::abs(b.y - a.y);
        }
        case ConstraintType::Radius: return roundRadius(s, refs[0]);
        case ConstraintType::Diameter: return 2.0 * roundRadius(s, refs[0]);
        case ConstraintType::Angle: {
            if (refs.size() == 1) {  // an involute: how far it's unwound to its end
                const Involute& iv = s.involute(refs[0]);
                return curve::Path::involuteRoll(roundRadius(s, refs[0]), norm(sub(pos(s, iv.end), pos(s, iv.center))))
                    * 180.0 / kPi;
            }
            double r1, r2;
            rayAngles(s, refs, flip, r1, r2);
            return std::abs(wrapPi(r2 - r1)) * 180.0 / kPi;
        }
        case ConstraintType::Ratio: {
            // First over second: lengths of lines, or radii.
            auto size = [&](Id id) {
                if (s.entity(id).kind() == EntityKind::Line) {
                    Vec2 a, b;
                    lineEnds(s, id, a, b);
                    return std::hypot(b.x - a.x, b.y - a.y);
                }
                return roundRadius(s, id);
            };
            const double second = size(refs[1]);
            return second > 0.0 ? size(refs[0]) / second : 1.0;
        }
        default: return 0.0;
    }
}

DimensionLayout layoutDimension(const Sketch& s, const Constraint& c)
{
    DimensionLayout L;
    const Vec2 offset{c.labelX, c.labelY};
    const bool defaultLabel = c.labelX == 0.0 && c.labelY == 0.0;

    switch (c.type) {
        case ConstraintType::Distance:
        case ConstraintType::HorizontalDistance:
        case ConstraintType::VerticalDistance: {
            L.style = DimensionLayout::Style::Linear;
            if (c.type == ConstraintType::Distance && c.refs.size() == 2 && s.isRound(c.refs[0]) && s.isRound(c.refs[1])) {
                // The gap between two circles' radii: across it, along the way out from the (first
                // one's) centre to the label; the label as placed, from that centre.
                const Vec2 centre = roundCenter(s, c.refs[0]);
                L.anchor = centre;
                L.label = defaultLabel ? add(centre, mul(Vec2{std::sqrt(0.5), std::sqrt(0.5)}, roundRadius(s, c.refs[0]) + 4.0))
                                       : add(centre, offset);
                L.dir = unit(sub(L.label, centre), Vec2{std::sqrt(0.5), std::sqrt(0.5)});
                L.a = add(roundCenter(s, c.refs[1]), mul(L.dir, roundRadius(s, c.refs[1])));
                L.b = add(centre, mul(L.dir, roundRadius(s, c.refs[0])));
                L.valid = true;
                break;
            }
            if (c.type == ConstraintType::Distance && c.refs.size() == 2
                && s.entity(c.refs[1]).kind() == EntityKind::Line) {
                Vec2 la, lb;
                lineEnds(s, c.refs[1], la, lb);
                L.a = pos(s, c.refs[0]);
                L.b = foot(L.a, la, lb);
                L.bOnLine = true;
                L.lineA = la;
                L.lineB = lb;
                const Vec2 lineDir = unit(sub(lb, la));
                // A line the point ends, running the same way: the point's extension line can
                // start from that line's end the same way.
                for (const auto& [id, e] : s.entities()) {
                    const auto* l = std::get_if<Line>(&e.geom);
                    if (!l || id == c.refs[1] || (l->p1 != c.refs[0] && l->p2 != c.refs[0])) {
                        continue;
                    }
                    const Vec2 p = pos(s, l->p1), q = pos(s, l->p2);
                    const Vec2 d = sub(q, p);
                    const Vec2 u = unit(d);
                    if (norm(d) > 1e-9 && std::abs(u.x * lineDir.y - u.y * lineDir.x) < 1e-6) {
                        L.aOnLine = true;
                        L.aLineA = p;
                        L.aLineB = q;
                        break;
                    }
                }
                L.dir = unit(sub(L.b, L.a), Vec2{-lineDir.y, lineDir.x});
            }
            else if (c.refs.size() == 1 && s.entity(c.refs[0]).kind() == EntityKind::Involute) {
                // The spacing of its turns: from its end back along the string (square to every turn)
                // to the turn inside (or where it would be).
                const Involute& iv = s.involute(c.refs[0]);
                const Vec2 o = pos(s, iv.center), e = pos(s, iv.end);
                const double rb = roundRadius(s, c.refs[0]);
                const double u = curve::Path::involuteRoll(rb, norm(sub(e, o)));
                const double phi = std::atan2(pos(s, iv.base).y - o.y, pos(s, iv.base).x - o.x) + (iv.clockwise ? -u : u);
                const Vec2 touch = add(o, mul(Vec2{std::cos(phi), std::sin(phi)}, rb));  // (where the string leaves)
                L.a = e;
                L.b = add(e, mul(unit(sub(touch, e), unit(sub(o, e))), 2 * kPi * rb));
                L.dir = unit(sub(L.b, L.a));
            }
            else {
                measuredPoints(s, c.refs, L.a, L.b);
                if (c.type == ConstraintType::HorizontalDistance) {
                    L.dir = {1, 0};
                }
                else if (c.type == ConstraintType::VerticalDistance) {
                    L.dir = {0, 1};
                }
                else {
                    L.dir = unit(sub(L.b, L.a));
                }
            }
            L.anchor = mid(L.a, L.b);
            if (defaultLabel) {
                const Vec2 n{-L.dir.y, L.dir.x};
                const double away = std::max(norm(sub(L.b, L.a)) * 0.2, 5.0);
                L.label = add(L.anchor, mul(n, away));
            }
            else {
                L.label = add(L.anchor, offset);
            }
            L.valid = true;
            break;
        }

        case ConstraintType::Radius:
        case ConstraintType::Diameter: {
            L.style = c.type == ConstraintType::Radius ? DimensionLayout::Style::Radius : DimensionLayout::Style::Diameter;
            L.center = roundCenter(s, c.refs[0]);
            L.radius = roundRadius(s, c.refs[0]);
            L.anchor = L.center;
            if (defaultLabel) {
                const double k = L.radius * 1.3 / std::sqrt(2.0);
                L.label = add(L.center, {k, k});
            }
            else {
                L.label = add(L.anchor, offset);
            }
            L.valid = true;
            break;
        }

        case ConstraintType::Angle: {
            L.style = DimensionLayout::Style::Angle;
            if (c.refs.size() == 1) {
                // An involute: round its centre from where it leaves its circle, as far as it's
                // unwound (where the string leaves the circle now).
                const Involute& iv = s.involute(c.refs[0]);
                L.center = pos(s, iv.center);
                L.anchor = L.center;
                const double rb = roundRadius(s, c.refs[0]);
                const double u = curve::Path::involuteRoll(rb, norm(sub(pos(s, iv.end), L.center)));
                L.startAngle = std::atan2(pos(s, iv.base).y - L.center.y, pos(s, iv.base).x - L.center.x);
                L.sweep = iv.clockwise ? -u : u;
                if (defaultLabel) {
                    const double mid = L.startAngle + L.sweep / 2;
                    L.label = add(L.center, {0.6 * rb * std::cos(mid), 0.6 * rb * std::sin(mid)});
                }
                else {
                    L.label = add(L.anchor, offset);
                }
                L.radius = norm(sub(L.label, L.center));
                L.valid = true;
                break;
            }
            Vec2 a1, b1, a2, b2;
            lineEnds(s, c.refs[0], a1, b1);
            lineEnds(s, c.refs[1], a2, b2);
            const Vec2 d1 = sub(b1, a1), d2 = sub(b2, a2);
            const double cross = d1.x * d2.y - d1.y * d2.x;
            if (std::abs(cross) < 1e-12 * norm(d1) * norm(d2)) {
                return L;  // parallel: no vertex to draw around
            }
            // Intersection of the two infinite lines.
            const double t = ((a2.x - a1.x) * d2.y - (a2.y - a1.y) * d2.x) / cross;
            L.center = add(a1, mul(d1, t));
            L.anchor = L.center;
            // The arc runs between the two rays this dimension measures (see Constraint::flip).
            double r1, r2;
            rayAngles(s, c.refs, c.flip, r1, r2);
            L.startAngle = r1;
            L.sweep = wrapPi(r2 - r1);
            if (defaultLabel) {
                const double r = std::max(std::min(norm(d1), norm(d2)) * 0.4, 5.0);
                const double bisector = L.startAngle + L.sweep / 2;
                L.label = add(L.center, {r * std::cos(bisector), r * std::sin(bisector)});
            }
            else {
                L.label = add(L.anchor, offset);
            }
            L.radius = norm(sub(L.label, L.center));
            L.valid = true;
            break;
        }

        default: break;
    }
    return L;
}

void placeForDimension(Sketch& s, Id id)
{
    if (!s.hasConstraint(id)) {
        return;
    }
    const Constraint& c = s.constraint(id);
    if (c.driven || c.refs.size() != 1 || !s.hasEntity(c.refs[0]) || s.entity(c.refs[0]).kind() != EntityKind::Involute) {
        return;
    }
    const Involute iv = s.involute(c.refs[0]);
    const Vec2 o = pos(s, iv.center), b = pos(s, iv.base);
    double rb = norm(sub(b, o));
    if (!(rb > 0.0)) {
        return;
    }
    const double a0 = std::atan2(b.y - o.y, b.x - o.x);
    double u = curve::Path::involuteRoll(rb, norm(sub(pos(s, iv.end), o)));
    const double u0 = iv.isPiece() ? curve::Path::involuteRoll(rb, norm(sub(pos(s, iv.start), o))) : 0.0;
    switch (c.type) {
        case ConstraintType::Angle: u = c.value * kPi / 180.0; break;
        case ConstraintType::Distance: rb = c.value / (2 * kPi); break;
        case ConstraintType::Radius: rb = c.value; break;
        case ConstraintType::Diameter: rb = c.value / 2; break;
        default: return;
    }
    if (!(rb > 0.0) || !(u >= 0.0)) {
        return;
    }
    const curve::Path p = curve::Path::involute(o, rb, a0, iv.clockwise, 0.0, 0.0);
    auto put = [&](Id point, Vec2 q) {
        if (!s.entity(point).fixed && !s.isReference(point)) {
            s.point(point) = Point{q.x, q.y};
        }
    };
    put(iv.base, add(o, mul(Vec2{std::cos(a0), std::sin(a0)}, rb)));
    put(iv.end, p.at(u));
    if (iv.isPiece()) {
        put(iv.start, p.at(u0));
    }
}

Vec2 labelOffsetFor(const Sketch& s, const Constraint& c, Vec2 label)
{
    Constraint probe = c;
    probe.labelX = 1.0;  // any non-default offset, so the anchor is all we read back
    const DimensionLayout L = layoutDimension(s, probe);
    Vec2 off = sub(label, L.anchor);
    if (off.x == 0.0 && off.y == 0.0) {
        off.x = 1e-9;  // keep it distinguishable from "default"
    }
    return off;
}

}  // namespace core
