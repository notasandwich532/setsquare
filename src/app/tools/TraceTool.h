#pragma once

#include "Tool.h"

#include "../CommandPanel.h"
#include "../Trace.h"

#include <core/Sketch.h>

#include <QImage>
#include <QPointer>
#include <QPolygonF>
#include <QRect>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QTimer;
class QToolButton;

// Trace Image: an image's picture traced into geometry (see trace::trace). Click an image (or
// it's the one you right-clicked), then drag a box on it to trace only that part (else all of
// it): the box stays, bright green, and its sides, corners and middle drag to change it (Whole
// Image in the panel: back to all of it). Which pixels are traced: dark ones, light ones, or those
// near a colour (click the image to pick it). The outline shows as it would be made; OK (Enter)
// makes it, in a new sublayer.
class TraceTool : public Tool
{
public:
    explicit TraceTool(SketchView& view);
    ~TraceTool() override;

    QString hint() const override;
    void activate() override;
    void press(const ToolEvent& e) override;
    void move(const ToolEvent& e) override;
    void release(const ToolEvent& e) override;
    bool cancel() override;
    bool keyPress(int key, const QString& text) override;
    void paintOverlay(QPainter& painter) override;

    // --- for tests and scripts ---
    CommandPanel* panel() const { return m_panel; }
    core::Id image() const { return m_image; }
    void setImage(core::Id image);
    QRect area() const { return m_area; }       // the picture's pixels (empty: all of it)
    void setArea(core::Vec2 a, core::Vec2 b);   // a box on the drawing (two opposite corners)
    void wholeImage();                          // all of it again

    // What of the box a press grabs (or a new box: on the image, off the box).
    enum class Grab
    {
        None,
        New,
        Move,
        Left,
        Right,
        Top,
        Bottom,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
    };
    Grab grabAt(QPointF screen) const;
    trace::Options options() const;
    const trace::Result& preview();  // (traced now, if a change is waiting)
    bool make();                     // what the preview shows, into the drawing

private:
    void syncPanel();
    void retraceSoon();
    void retrace();
    void pickColour(QColor colour);

    core::Id m_image = core::kNoId;
    QImage m_picture;
    QRect m_area;
    trace::Result m_result;
    bool m_stale = false;

    // The box being dragged: what of it, from where (the picture's pixels), as it was then, as it is.
    QPolygonF boxOnScreen(const QRectF& box) const;  // its corners: top left, top right, bottom right, bottom left
    QRectF draggedBox(core::Vec2 world) const;
    Grab m_grab = Grab::None;
    Grab m_hover = Grab::None;
    bool m_dragged = false;
    core::Vec2 m_pressPicture;
    core::Vec2 m_pressWorld;
    QPointF m_pressScreen;
    QRectF m_startBox, m_box;

    QPointer<CommandPanel> m_panel;
    QTimer* m_timer = nullptr;
    QLabel* m_file = nullptr;
    QLabel* m_areaNote = nullptr;
    QComboBox* m_pick = nullptr;
    QSpinBox* m_threshold = nullptr;
    QCheckBox* m_autoThreshold = nullptr;
    QSpinBox* m_close = nullptr;
    QToolButton* m_colour = nullptr;
    QSpinBox* m_closeness = nullptr;
    QDoubleSpinBox* m_blur = nullptr;
    QSpinBox* m_despeckle = nullptr;
    QDoubleSpinBox* m_smoothness = nullptr;
    QCheckBox* m_simple = nullptr;
    QComboBox* m_curves = nullptr;
    QCheckBox* m_level = nullptr;
    QDoubleSpinBox* m_levelWithin = nullptr;
    QDoubleSpinBox* m_tolerance = nullptr;
    QCheckBox* m_fill = nullptr;
    QLabel* m_summary = nullptr;
    QColor m_picked = Qt::black;
    bool m_syncing = false;
};
