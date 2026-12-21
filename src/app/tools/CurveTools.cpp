#include "CurveTools.h"

#include "../Document.h"
#include "../SketchView.h"

#include <QPainter>

#include <core/Curves.h>

#include <cmath>
#include <numbers>

using core::Id;
using core::kNoId;
using core::Vec2;

namespace
{
constexpr double kClosePixels = 8.0;  // a click this near the first point closes the spline
}  // namespace

// =============================================================================================
// Ellipse
// =============================================================================================

QString EllipseTool::hintFor(size_t step) const
{
    switch (step) {
        case 0: return QObject::tr("Ellipse: click the centre");
        case 1: return QObject::tr("Click the end of one axis (its direction and half-length)");
        default: return QObject::tr("Click to set the other axis");
    }
}

void EllipseTool::build(Editor& ed, const std::vector<Snap>& c)
{
    const Id centre = resolveSnap(ed, c[0]);
    const Id major = resolveSnap(ed, c[1]);
    const core::Point& pc = ed.sketch().point(centre);
    const core::Point& pa = ed.sketch().point(major);
    const Vec2 u{pa.x - pc.x, pa.y - pc.y};
    const double len = std::hypot(u.x, u.y);
    if (len <= 0.0) {
        throw core::SketchError("ellipse: the axis has no length");
    }
    // The other axis: at right angles, as far out as the third click is from the first axis.
    const Vec2 n{-u.y / len, u.x / len};
    const double b = (c[2].pos.x - pc.x) * n.x + (c[2].pos.y - pc.y) * n.y;
    if (std::abs(b) <= 1e-9 * len) {
        throw core::SketchError("ellipse: the other axis has no length");
    }
    const Id minor = ed.point(pc.x + n.x * b, pc.y + n.y * b);
    ed.ellipse(centre, major, minor);
}

// =============================================================================================
// Involute
// =============================================================================================

QString InvoluteTool::hintFor(size_t step) const
{
    switch (step) {
        case 0: return QObject::tr("Involute: click the centre of its circle");
        case 1: return QObject::tr("Click where it leaves the circle (its radius)");
        default: return QObject::tr("Wind it out round the centre (the way it unwinds; round again for more turns) and click");
    }
}

void InvoluteTool::tracked(const Snap& cursor)
{
    if (m_clicks.empty()) {
        return;
    }
    const Vec2 c = m_clicks[0].pos;
    const double angle = std::atan2(cursor.pos.y - c.y, cursor.pos.x - c.x);
    if (m_clicks.size() == 1) {
        // (choosing where it leaves the circle: measured from there)
        m_sweep = 0.0;
    }
    else if (m_clicks.size() == 2) {
        m_sweep += std::remainder(angle - m_lastAngle, 2 * std::numbers::pi);
    }
    m_lastAngle = angle;
}

double InvoluteTool::rollTo(Vec2 o, Vec2 b, Vec2 at, bool& clockwise) const
{
    using core::curve::Path;
    const double r = std::hypot(b.x - o.x, b.y - o.y);
    if (!(r > 0.0)) {
        return 0.0;
    }
    const double a0 = std::atan2(b.y - o.y, b.x - o.x);
    // The way round, and how far: its point in the mouse's direction on the turn the mouse has
    // wound to (seen from the centre it's turned u - atan u, unwound u)...
    clockwise = m_sweep < 0;
    const double turned = std::abs(m_sweep);
    auto unwoundFor = [](double turn) {  // (u - atan u = turn)
        if (turn <= 0.0) {
            return 0.0;
        }
        double u = turn < 1 ? std::cbrt(3 * turn) : turn + 1;
        for (int i = 0; i < 60; ++i) {
            const double f = u - std::atan(u) - turn, df = u * u / (1 + u * u);
            if (df < 1e-12) {
                break;
            }
            u = std::max(0.0, u - f / df);
        }
        return u;
    };
    // ... then its point nearest the mouse on that turn: within half a turn round the centre
    // either side of it (a short gear flank's end goes as far out as the mouse is).
    const Path p = Path::involute(o, r, a0, clockwise, 0.0, 0.0);
    const double lo = unwoundFor(turned - std::numbers::pi), hi = unwoundFor(turned + std::numbers::pi);
    auto gap = [&](double v) { const Vec2 q = p.at(v); return std::hypot(q.x - at.x, q.y - at.y); };
    constexpr int kSteps = 400;
    double best = lo, bestGap = gap(lo);
    for (int i = 1; i <= kSteps; ++i) {
        const double v = lo + (hi - lo) * i / kSteps;
        if (const double g = gap(v); g < bestGap) {
            best = v;
            bestGap = g;
        }
    }
    double a = std::max(lo, best - (hi - lo) / kSteps), z = std::min(hi, best + (hi - lo) / kSteps);
    for (int i = 0; i < 60; ++i) {
        const double m1 = a + (z - a) / 3, m2 = z - (z - a) / 3;
        (gap(m1) < gap(m2) ? z : a) = gap(m1) < gap(m2) ? m2 : m1;
    }
    return (a + z) / 2;
}

void InvoluteTool::build(Editor& ed, const std::vector<Snap>& c)
{
    const Id centre = resolveSnap(ed, c[0]);
    const Id base = resolveSnap(ed, c[1]);
    const core::Point& pc = ed.sketch().point(centre);
    const core::Point& pb = ed.sketch().point(base);
    const Vec2 o{pc.x, pc.y}, b{pb.x, pb.y};
    const double r = std::hypot(b.x - o.x, b.y - o.y);
    if (!(r > 0.0)) {
        throw core::SketchError("involute: its circle has no size");
    }
    bool clockwise = false;
    const double u = rollTo(o, b, c[2].pos, clockwise);
    if (u < 1e-6) {
        throw core::SketchError("involute: wind it out from its circle");
    }
    const Vec2 e = core::curve::Path::involute(o, r, std::atan2(b.y - o.y, b.x - o.x), clockwise, 0.0, 0.0).at(u);
    ed.involute(centre, base, ed.point(e.x, e.y), clockwise);
}

void InvoluteTool::paintOverlay(QPainter& painter)
{
    StepTool::paintOverlay(painter);
    if (m_clicks.size() == 2) {
        // How far it's unwound: degrees, and turns.
        bool clockwise = false;
        const double u = rollTo(m_clicks[0].pos, m_clicks[1].pos, m_cursor.pos, clockwise);
        const double degrees = u * 180.0 / std::numbers::pi;
        QString text = QString::number(degrees, 'f', 1) + QChar(0x00B0);
        if (degrees >= 360.0) {
            text += QObject::tr(" (%1 turns)").arg(degrees / 360.0, 0, 'f', 2);
        }
        view().drawLabel(painter, m_cursor.pos, text);
    }
}
// =============================================================================================
// Spline
// =============================================================================================

QString SplineTool::hint() const
{
    const QString what = m_kind == core::SplineKind::Fit ? QObject::tr("Spline (through points)")
                                                         : QObject::tr("Spline (control points)");
    if (m_clicks.empty()) {
        return what + QObject::tr(": click its first point");
    }
    if (closesAt(m_cursor)) {
        return what + QObject::tr(": click to close it");
    }
    return what + QObject::tr(": click the next point; Enter or double-click to finish, the first point to close it, "
                              "Backspace to take one back");
}

bool SplineTool::closesAt(const Snap& snap) const
{
    if (m_clicks.size() < 3) {
        return false;
    }
    const Snap& first = m_clicks.front();
    if (first.point != kNoId && snap.point == first.point) {
        return true;
    }
    const QPointF a = view().toScreen(first.pos), b = view().toScreen(snap.pos);
    return std::hypot(a.x() - b.x(), a.y() - b.y()) <= kClosePixels;
}

void SplineTool::press(const ToolEvent& e)
{
    if (e.button != Qt::LeftButton) {
        if (m_clicks.size() >= 2) {
            finish(false);  // right-click: done
        }
        else {
            cancel();
        }
        return;
    }
    m_cursor = view().snap(e.screen);
    if (closesAt(m_cursor)) {
        finish(true);
        return;
    }
    // (the same spot twice in a row adds nothing: e.g. the first click of a double-click)
    if (!m_clicks.empty()) {
        const QPointF a = view().toScreen(m_clicks.back().pos), b = e.screen;
        if (std::hypot(a.x() - b.x(), a.y() - b.y()) < 2.0) {
            return;
        }
    }
    m_clicks.push_back(m_cursor);
    refresh();
}

void SplineTool::move(const ToolEvent& e)
{
    m_cursor = view().snap(e.screen);
    refresh();
}

void SplineTool::doubleClick(const ToolEvent&)
{
    if (m_clicks.size() >= 2) {
        finish(false);
    }
}

bool SplineTool::cancel()
{
    if (m_clicks.empty()) {
        return false;
    }
    m_clicks.clear();
    refresh();
    return true;
}

bool SplineTool::keyPress(int key, const QString&)
{
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        if (m_clicks.size() >= 2) {
            finish(false);
        }
        return true;
    }
    if (key == Qt::Key_Backspace && !m_clicks.empty()) {
        m_clicks.pop_back();
        refresh();
        return true;
    }
    return false;
}

void SplineTool::build(Editor& ed, const std::vector<Snap>& clicks, bool closed) const
{
    std::vector<Id> points;
    for (const Snap& c : clicks) {
        const Id p = resolveSnap(ed, c);
        if (std::ranges::find(points, p) == points.end()) {  // (an existing point used twice)
            points.push_back(p);
        }
    }
    ed.spline(points, m_kind, closed && points.size() >= 3);
}

void SplineTool::finish(bool closed)
{
    const std::vector<Snap> clicks = std::move(m_clicks);
    m_clicks.clear();
    if (clicks.size() >= 2) {
        view().tryEdit(m_kind == core::SplineKind::Fit ? QObject::tr("Spline") : QObject::tr("Control point spline"),
                       [&](Editor& ed) { build(ed, clicks, closed); });
    }
    refresh();
}

void SplineTool::paintOverlay(QPainter& painter)
{
    if (!m_clicks.empty()) {
        const bool closing = closesAt(m_cursor);
        std::vector<Snap> clicks = m_clicks;
        if (!closing) {
            clicks.push_back(m_cursor);
        }
        if (clicks.size() >= 2) {
            drawPreviewEdit(view(), painter, [&](Editor& ed) { build(ed, clicks, closing); });
        }
    }
    view().drawSnapMarker(painter, m_cursor);
}
