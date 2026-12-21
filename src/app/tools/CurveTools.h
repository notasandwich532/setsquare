#pragma once

#include "ShapeTools.h"

#include <core/Sketch.h>

#include <vector>

// Ellipse: click the centre, then the end of one semi-axis (its direction and length), then
// anywhere to set the other semi-axis (its distance from the first axis). The axis ends are
// points that can be dragged, snapped to and dimensioned.
class EllipseTool : public StepTool
{
public:
    using StepTool::StepTool;

protected:
    int steps() const override { return 3; }
    QString hintFor(size_t step) const override;
    QString label() const override { return QObject::tr("Ellipse"); }
    void build(Editor& ed, const std::vector<Snap>& clicks) override;
    bool snaps(size_t step) const override { return step < 2; }
};

// Involute (of a circle: a gear tooth's flank, or a spiral): click the centre of its circle, then
// where it leaves the circle (its radius and direction), then wind it out: the way the mouse goes
// round the centre is the way it unwinds, and each time round is another turn; it ends at its
// point nearest the mouse on that turn. Its end is a point kept on it, to drag or dimension.
class InvoluteTool : public StepTool
{
public:
    using StepTool::StepTool;
    void paintOverlay(QPainter& painter) override;

protected:
    int steps() const override { return 3; }
    QString hintFor(size_t step) const override;
    QString label() const override { return QObject::tr("Involute"); }
    void build(Editor& ed, const std::vector<Snap>& clicks) override;
    bool snaps(size_t step) const override { return step < 2; }
    void tracked(const Snap& cursor) override;

private:
    // How far it's unwound to end by `at` (radians; 0: not out from its circle), and which way.
    double rollTo(core::Vec2 centre, core::Vec2 base, core::Vec2 at, bool& clockwise) const;

    double m_sweep = 0.0;  // how far round the centre the mouse has gone from the base point (signed)
    double m_lastAngle = 0.0;
};

// Spline: click its points (each can snap to geometry, as a line's ends do). Through them (fit)
// or pulled by them (control). Enter or double-click finishes it; clicking the first point again
// closes it; Backspace takes the last point back; Esc throws it away.
class SplineTool : public Tool
{
public:
    SplineTool(SketchView& view, core::SplineKind kind)
        : Tool(view)
        , m_kind(kind)
    {}

    QString hint() const override;
    void press(const ToolEvent& e) override;
    void move(const ToolEvent& e) override;
    void doubleClick(const ToolEvent& e) override;
    bool cancel() override;
    bool keyPress(int key, const QString& text) override;
    void paintOverlay(QPainter& painter) override;

private:
    void finish(bool closed);
    void build(Editor& ed, const std::vector<Snap>& clicks, bool closed) const;
    bool closesAt(const Snap& snap) const;  // on the first point (with enough points to close)

    core::SplineKind m_kind;
    std::vector<Snap> m_clicks;
    Snap m_cursor;
};
