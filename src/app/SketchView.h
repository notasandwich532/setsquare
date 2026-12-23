#pragma once

#include "tools/DrawTools.h"
#include "tools/Tool.h"

#include <core/Dimensions.h>
#include <core/Geometry.h>
#include <core/Gradient.h>
#include <core/Hatch.h>
#include <core/Regions.h>

#include "Images.h"

#include <QPainterPath>

#include <QElapsedTimer>
#include <QImage>
#include <QRegion>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <QWidget>

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Document;
class QMenu;
class QPainter;

// The sketch canvas. World coordinates are millimetres with +Y up; the view keeps a
// world->screen transform made of a pan offset and a uniform zoom factor. Input is forwarded to
// the active tool; the view itself handles panning (middle mouse), zooming (wheel) and keys.
class SketchView : public QWidget
{
    Q_OBJECT

public:
    explicit SketchView(Document& document, QWidget* parent = nullptr);
    ~SketchView() override;

    Document& document() const { return m_doc; }

    // --- transform ---
    QPointF toScreen(core::Vec2 world) const;
    core::Vec2 toWorld(QPointF screen) const;
    double zoom() const { return m_zoom; }  // pixels per world unit
    QPointF pan() const { return m_pan; }   // where the world's origin is on screen
    void setView(double zoom, QPointF pan);  // (as if the user had: no fitting it to the drawing after)
    void resetView();
    // Zooming by the wheel, when the drawing's slow to paint (at least `ms` a frame): the last
    // picture is shown stretched while the wheel turns, painted sharp once it stops (see
    // paintEvent). 0 always does; infinity never.
    void setQuickZoomFrom(double ms) { m_quickZoomFromMs = ms; }
    bool showingQuickZoom() const { return m_showingQuickZoom; }  // the last paint was stretched
    // The margin round the window and the overview painted (see paintIdle), for the view as it is.
    bool paintedAhead() const { return !m_base.isNull() && m_baseValid == QRegion(m_base.rect()) && overviewCurrent(); }
    // How many threads paint the drawing at once (see paintAreas): 1 by default, at most as many
    // as the computer has cores.
    void setPaintThreads(int threads);
    void fitAll();  // zoom to show the whole drawing (or reset when it's empty)

    // --- tools ---
    void setTool(ToolKind kind);
    ToolKind toolKind() const { return m_toolKind; }
    Tool* tool() const { return m_tool.get(); }  // (the active tool: for tests)
    ToolKind previousTool() const { return m_previousTool; }  // the one before this (not the eyedropper)
    QString hint() const;
    void refreshTool();  // repaint and re-publish the tool's hint

    // --- picking ---
    // Constraint symbols and dimension labels first (when annotations is true), then points,
    // then curves.
    // What's under the cursor. Hidden sublayers are never picked; `editable`: only what's in the
    // active sublayer (to select, drag, delete or change), not the others shown as references.
    core::Id pickAt(QPointF screen, bool annotations = true, bool editable = false) const;
    core::Id textAt(QPointF screen, bool editable = false) const;  // a text whose box is under the cursor
    // Pick options for changing things: only the active sublayer.
    core::PickOptions editableOptions(double pixels) const;
    // Where a drawing tool should put a point: an existing point, a line midpoint, a spot on a
    // curve, or free space (in that order of preference).
    Snap snap(QPointF screen) const;

    // --- dimensions ---
    void editDimension(core::Id dimension);  // inline value editor at the label
    // A dimension's or feature's value, in an inline editor centred at `at` (screen).
    void editValue(core::Id constraint, QPointF at);
    // Patterns: their command, editing them; offsets: the inline distance editor.
    void editFeature(core::Id feature);
    void editText(core::Id text);  // the Text tool, on it
    // The Gradient tool, editing an item's gradient (a fill, a curve's stroke or a text).
    void editGradient(core::Id item);
    // The Hatch tool, editing a fill's hatch.
    void editHatch(core::Id fill);
    // The Image tool, on a reference image.
    void editImage(core::Id image);
    // The Trace Image tool, on a reference image.
    void traceImage(core::Id image);
    // An image drawn in place of the one with its id (an edit in progress, e.g. while dragging it).
    void setImagePreview(std::optional<core::Image> image);
    const std::optional<core::Image>& imagePreview() const { return m_imagePreview; }
    core::Id imageAt(core::Vec2 world) const;  // the topmost shown image of the active layer there

    // Drawn dimensions (core::DrawnDimension): one drawn in `color` (its own, unless given); the
    // topmost under the cursor (its text, or with `textOnly` false anywhere on it), of the active
    // layer (any shown, in presentation view); the Annotate tool, editing one.
    void drawAnnotation(QPainter& painter, const core::DrawnDimension& d, std::optional<QColor> color = std::nullopt) const;
    core::Id annotationAt(QPointF screen, bool textOnly = false) const;
    // The drawn dimensions a box (screen corners) takes: all of each inside it, or (`crossing`) any
    // part of each, as box selection takes curves.
    std::vector<core::Id> annotationsInBox(QPointF corner1, QPointF corner2, bool crossing) const;
    void editAnnotation(core::Id dimension);
    class AnnotateTool* annotateTool() const;

    // What Paste places (set before switching to ToolKind::Paste).
    void setPasteFragment(core::Sketch fragment);
    QString formatDimension(const core::Constraint& c) const;
    void drawDimension(QPainter& painter, const core::DimensionLayout& layout, const QString& text,
                       const QColor& color, QRectF* textRect = nullptr) const;

    // --- selection ---
    const std::set<core::Id>& selection() const { return m_selection; }
    void setSelection(std::set<core::Id> ids);
    void setHovered(core::Id id);
    void selectAll();
    void deleteSelection();
    // The selection moved into a sublayer (of any layer: then what ties it to what stays, the
    // constraints, is dropped; a fill whose outline all goes goes with it). Says what happened;
    // false (and why, said) if it couldn't be.
    bool moveSelectionTo(core::Id sublayer);
    // A "Move To" submenu: each layer's sublayers (and a new one in each), for the selection.
    void addMoveToMenu(QMenu* menu);

    // Performance overlay: paint rate, input rate and per-frame costs.
    void setShowStats(bool show);
    bool showStats() const { return m_showStats; }

    // Runs a document edit; on failure shows the error and returns false.
    bool tryEdit(const QString& label, const std::function<void(Editor&)>& edit);

    // --- overlay drawing helpers for tools ---
    void drawPreviewLine(QPainter& painter, core::Vec2 a, core::Vec2 b) const;
    void drawPreviewCircle(QPainter& painter, core::Vec2 center, double radius) const;
    void drawPreviewArc(QPainter& painter, const core::ArcShape& arc) const;
    void drawSnapMarker(QPainter& painter, const Snap& snap) const;
    // Draws the entities of `sketch` with ids above `after`, in the preview style.
    void drawPreviewSketch(QPainter& painter, const core::Sketch& sketch, core::Id after) const;
    // Draws the entities of `sketch` that `include` picks, in the preview style.
    void drawPreviewSketch(QPainter& painter, const core::Sketch& sketch,
                           const std::function<bool(core::Id)>& include) const;

    // --- tool options ---
    int polygonSides() const { return m_polygonSides; }
    void setPolygonSides(int sides);

    // Settings for the modify tools, from the toolbar: default sizes for fillets and chamfers
    // (each is then editable as a dimension), and the move/scale/pattern/offset options.
    struct ModifyOptions
    {
        double filletRadius = 5.0;
        double chamferDistance = 5.0;
        double chamferDistance2 = 5.0;
        double chamferAngle = 45.0;

        bool copy = false;  // move/rotate copy the selection rather than moving it
        double scaleFactor = 2.0;
        int patternCount = 3;
        double patternSpacing = 10.0;
        double patternAngle = 0.0;
        int patternCount2 = 1;
        double patternSpacing2 = 10.0;
        int circularCount = 6;
        double circularAngle = 360.0;
        double offsetDistance = 5.0;
        bool offsetBothSides = false;
        bool offsetCaps = true;
        bool divideByRatio = false;
        int divideCount = 3;
        QString divideRatio = QStringLiteral("3:2:1");
        QString textFont;  // empty: the default
        double textHeight = 5.0;
        bool textBold = false;
        bool textItalic = false;
        int textOutline = 0;  // core::TextOutline
        double textMinThickness = 0.0;
        double textSpacing = 0.0;
    };
    ModifyOptions& modifyOptions() { return m_modifyOptions; }
    const ModifyOptions& modifyOptions() const { return m_modifyOptions; }

    // --- appearance ---
    // Presentation view shows the drawing as it will look: strokes at full strength, with no
    // constraint symbols, dimensions or points (undecorated curves still show as geometry).
    // Sketch view, the default, fades strokes under the geometry. Picking a drawing or
    // constraint tool goes back to sketch view.
    bool presentation() const { return m_presentation; }
    void setPresentation(bool on);

    // The current paint, as in MS Paint: colour 1 for strokes, colour 2 for fills, plus the
    // line width and style that new strokes get.
    struct Paint
    {
        core::Color color1{0xff, 0xff, 0xff};
        core::Color color2{0x4d, 0xa3, 0xff};
        double width = 0.35;
        core::Dash dash = core::Dash::Solid;

        core::StrokeStyle stroke() const { return {color1, width, dash, {}}; }  // (plain: no gradient)
        bool operator==(const Paint&) const = default;
    };
    const Paint& paint() const { return m_paint; }
    void setPaint(const Paint& paint);
    // Which of Colour 1 and 2 is selected in the colour bar (0: neither), as in Paint: the next
    // palette colour or eyedropped one goes to it. It lasts for one click (see ColorBar).
    int selectedColor() const { return m_selectedColor; }
    void setSelectedColor(int which);
    // A colour picked in the colour bar: true if the current tool took it (see Tool::takeColor).
    bool offerColor(const core::Color& color, bool second);
    // The gradient tool's gradient (kept while switching tools).
    const core::Gradient& gradient() const { return m_gradient; }
    void setGradient(const core::Gradient& gradient);
    class GradientTool* gradientTool() const;  // the current tool, if it's the gradient tool
    // The hatch tool's hatch (kept while switching tools; at first, ANSI31).
    const core::Hatch& hatch() const { return m_hatch; }
    void setHatch(const core::Hatch& hatch);
    class HatchTool* hatchTool() const;  // the current tool, if it's the hatch tool

    // How a stroke style is drawn at the current zoom.
    QPen strokePen(const core::StrokeStyle& style) const;
    // A gradient placed by its sketch geometry (see core/Gradient.h), on screen; `alpha` scales
    // its opacity (faded while sketching). Its average colour while its geometry is missing.
    QBrush gradientBrush(const core::Gradient& g, double alpha = 1.0) const;
    // A closed area (with its holes) on screen, for filling.
    QPainterPath regionPath(const core::regions::Region& region) const;
    std::vector<QPolygonF> regionPolygons(const core::regions::Region& region) const;  // (regionPath's, even-odd)
    // A hatched fill's lines over its area (its shade, where they're too close together to show).
    void drawHatch(QPainter& painter, const core::Fill& fill, const core::regions::Region& region) const;
    QPainterPath textPath(const core::Text& text) const;  // its letters, on screen
    QPolygonF textBox(const core::Text& text) const;      // round its letters, on screen

    // Constraint symbols on the canvas (dimensions are always shown).
    bool showConstraints() const { return m_showConstraints; }
    void setShowConstraints(bool show);
    void drawLabel(QPainter& painter, core::Vec2 at, const QString& text) const;

signals:
    void cursorMoved(QPointF world);
    void hintChanged(const QString& hint);
    void toolChanged(ToolKind kind);
    void selectionChanged();
    void message(const QString& text);
    void polygonSidesChanged(int sides);
    void recentToolsRequested(QPoint globalPos);  // right-click with nothing to cancel
    void presentationChanged(bool on);
    void paintChanged();
    void selectedColorChanged();
    void gradientChanged();
    void colorSampled(const core::Color& color);  // taken with the eyedropper

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void drawGrid(QPainter& painter) const;
    void drawPage(QPainter& painter) const;  // the sheet (see core::Page)
    // What's behind the drawing: the background, reference images, the grid and the page.
    void drawBackdrop(QPainter& painter) const;
    // Paints parts of `base` (a picture of the whole canvas; device pixels) afresh: what's behind,
    // then the drawing, in bands painted by several threads at once.
    // origin: where the window's top left is in `base` (device pixels); `backdrop`: what's
    // behind too (else only the drawing, on whatever's there).
    void paintAreas(QImage& base, const std::vector<QRect>& areas, QPoint origin, bool backdrop);
    // While nothing's happening: the picture's margin painted, a strip at a time, then the
    // overview (a small picture of the whole drawing, for zooming out past the margin).
    void paintIdle();
    bool paintOverview();  // (a strip of it; true once it's all done)
    bool overviewCurrent() const;  // (made of the drawing as it is, as the picture is)
    QRectF drawingExtent() const;  // in world units: all of it, the origin and page too
    // In world units: what presentation view shows (no construction, hidden layers, origin or
    // page); empty with nothing. Remembered for the document as it is (bands paint at once).
    QRectF presentedExtent() const;
    void drawBackground(QPainter& painter) const;  // (no page: its background colour, if any)
    // Right-click on a dimension: edit it, make it driven or driving, save it as a parameter.
    void showDimensionMenu(core::Id id, QPoint at);
    // Right-click on what a plugin made: edit it (its form again), run it again, or make it plain.
    void showGeneratedMenu(core::Id generated, QPoint at);
    // Right-click on what's selected: what can be done with the selection (move it to a sublayer).
    void showSelectionMenu(QPoint at);
    QString suggestedParameterName(core::Id id) const;  // (radius1, length2, ...: not taken)
    QRectF measureExtent(bool presented) const;
    mutable std::mutex m_presentedMutex;
    mutable std::optional<std::pair<quint64, QRectF>> m_presented;  // (the document stamp it's of)
    // The part of the canvas (widget coordinates) painter paints: the whole, or a band.
    QRectF shownArea(const QPainter& painter) const;
    class QThreadPool* m_painters = nullptr;
    mutable bool m_fillsFound = false;  // (while paintAreas' bands paint: fillRegions only reads)
    int m_paintThreads = 1;
    void drawImages(QPainter& painter, core::Id layer) const;  // a layer's reference images
    // `only`: just that item (drawn over the cached picture as it's hovered), not the rest.
    void drawSketch(QPainter& painter, core::Id only = core::kNoId) const;
    void drawAnnotations(QPainter& painter, core::Id only = core::kNoId) const;  // constraint symbols + dimensions
    void drawArcPath(QPainter& painter, const core::ArcShape& arc) const;
    // Ellipses, elliptical arcs and splines (any curve, really), as their path.
    QPainterPath curvePath(const core::Sketch& sketch, core::Id curve) const;
    // A control-point spline's control polygon (faint), while sketching.
    // (`always`: however small it is on screen; else not when it would only be a smudge)
    void drawControlPolygon(QPainter& painter, const core::Sketch& sketch, core::Id spline, bool always = false) const;
    ToolEvent makeEvent(const QMouseEvent* event) const;
    void onDocumentChanged();

    Document& m_doc;

    QPointF m_pan;        // screen position of the world origin
    double m_zoom = 4.0;  // pixels per world unit
    bool m_panning = false;
    QPointF m_lastMouse;

    // Until the user pans or zooms, the last fit/reset is re-applied when the canvas resizes
    // (first layout, DPI changes, window resizes right after opening a file).
    enum class AutoView
    {
        None,
        Reset,
        Fit,
    } m_autoView = AutoView::Reset;

    std::unique_ptr<Tool> m_tool;
    ToolKind m_toolKind = ToolKind::Select;
    ToolKind m_previousTool = ToolKind::Select;

    std::set<core::Id> m_selection;
    core::Id m_hovered = core::kNoId;
    int m_polygonSides = 6;
    ModifyOptions m_modifyOptions;
    bool m_showConstraints = true;
    core::Sketch m_pasteFragment;
    bool m_presentation = false;
    Paint m_paint;
    int m_selectedColor = 0;
    core::Gradient m_gradient;
    core::Hatch m_hatch = *core::hatch::builtin("ANSI31");
    mutable images::Cache m_imageCache;
    // Each layer's fill areas as last found, so a paint needn't find them again while its
    // geometry stays as it was (or only moves as a whole: then they're moved with it).
    struct FillCache
    {
        std::uint64_t key = 0;  // the layer's geometry and fills, measured in that frame
        core::Vec2 anchor;      // its first point, when the areas were found
        core::Vec2 axis{1, 0};  // from there towards its farthest point
        std::map<core::Id, std::optional<core::regions::Region>> regions;
    };
    mutable std::map<core::Id, FillCache> m_fillCache;
    const std::map<core::Id, std::optional<core::regions::Region>>& fillRegions(core::Id layer) const;
    // Texts' outlines as last drawn at this zoom (by what they are and where: see textPath), only
    // as fine as the screen shows: a text of thousands of points needn't be built, or filled, from
    // all of them each paint.
    // Without the pan; also as its contours and their boxes, to be filled a square at a time (see
    // TiledFill.h).
    struct TextOutline
    {
        QPainterPath whole;
        std::vector<QPolygonF> polygons;
        std::vector<QRectF> boxes;
    };
    mutable std::unordered_map<std::uint64_t, std::shared_ptr<const TextOutline>> m_textPaths;
    std::shared_ptr<const TextOutline> textOutline(const core::Text& text, std::uint64_t key) const;
    // Guards the caches above and below: the canvas is painted by several threads at once.
    mutable std::mutex m_cacheLock;
    std::uint64_t textKey(const core::Text& text) const;  // what it is, where, and the zoom
    // A text's letters filled, and outlined if `edge`; from a picture of them kept while nothing
    // about them changes (`keep`: the fill is one a key can tell apart, i.e. not a gradient).
    void drawText(QPainter& painter, const core::Text& text, const QBrush& fill, const std::optional<QPen>& edge,
                  bool keep) const;
    struct TextPicture
    {
        QImage picture;
        QPoint at;  // its top left, in device pixels from the pan's whole pixels
    };
    mutable std::unordered_map<std::uint64_t, TextPicture> m_textPictures;
    // Pictures asked for once and not yet made: one's only made the second time it's wanted, so
    // zooming (a new zoom each frame) doesn't make a picture each frame only to throw it away.
    mutable std::unordered_set<std::uint64_t> m_textPicturesWanted;
    mutable qint64 m_textPictureBytes = 0;
    std::optional<core::Image> m_imagePreview;
    // The drawing as last painted (background, images, grid, page, sketch: all but the tool's
    // overlay), with nothing hovered: while only the hover changes (the mouse moving over it), a
    // paint copies it and draws the hovered item over it. Painted again when anything it shows
    // changes: the document, the view, the selection, the view's settings.
    struct BaseKey
    {
        quint64 document = 0;
        quint64 preview = 0;
        double zoom = 0.0;
        QPointF pan;
        QSize size;
        qreal ratio = 0.0;
        bool presentation = false;
        bool showConstraints = false;
        std::set<core::Id> selection;
        bool operator==(const BaseKey&) const = default;
    };
    QImage m_base;  // (the window and a margin round it)
    std::optional<BaseKey> m_baseKey;
    QPoint m_baseOrigin;  // where the window's top left is in it (device pixels)
    QRegion m_baseValid;  // what of it has been painted
    QImage m_overview;    // the whole drawing, small, on nothing
    BaseKey m_overviewKey;  // (its own zoom and pan)
    QImage m_overviewNext;  // the next, being painted
    BaseKey m_overviewNextKey;
    int m_overviewNextRow = 0;
    class QTimer* m_idle = nullptr;
    double m_baseMs = 0.0;  // how long it took to paint
    // Zooming by the wheel (see setQuickZoomFrom): on until the wheel's been still a moment.
    double m_quickZoomFromMs = 8.0;
    bool m_wheelZooming = false;
    bool m_showingQuickZoom = false;
    class QTimer* m_wheelSettled = nullptr;
    quint64 m_documentStamp = 0;  // counts the document's changes
    core::Id m_pageShown = 0;     // (which page: another shown, the view starts afresh on it)
    quint64 m_previewStamp = 0;   // and the image preview's
    core::Id m_editFeature = core::kNoId;  // the pattern the next pattern command edits
    // Settings panel for the tools that have settings but no command (fillet, polygon, ...).
    class CommandPanel* m_optionsPanel = nullptr;
    void showOptionsPanel(ToolKind kind);

    // Constraint symbols and dimension labels, laid out in screen space. Computed on demand for
    // both painting and picking, so picking never sees a stale layout.
    struct Annotation
    {
        core::Id id = core::kNoId;
        bool isDimension = false;
        QRectF rect;  // symbol box or dimension text box
        QString text;
        core::DimensionLayout dimension;
        QString icon;  // symbols drawn as a tool icon (features, fixed items) rather than text
    };
    std::vector<Annotation> layoutAnnotations() const;
    QColor annotationColor(core::Id constraint, const QColor& normal) const;

    class QLineEdit* m_editor = nullptr;

    // Events per second over a sliding one-second window.
    struct RateCounter
    {
        std::deque<qint64> stamps;
        void tick(qint64 nowMs);
        int rate(qint64 nowMs);
    };
    void drawStats(QPainter& painter);

    // Repaints are paced to the display's vblank rather than painted as input arrives.
    void scheduleRepaint();
    class FrameClock* m_frameClock = nullptr;
    bool m_inPaint = false;

    bool m_showStats = false;
    QElapsedTimer m_clock;
    RateCounter m_paintRate;
    RateCounter m_inputRate;
    double m_paintMs = 0.0;  // last paint
    double m_inputMs = 0.0;  // last mouse-move handling (tool + solve)
};
