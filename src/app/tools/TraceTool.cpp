#include "TraceTool.h"

#include "../Document.h"
#include "../SketchView.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>

#include <cmath>

using core::Id;
using core::kNoId;

namespace
{
const QColor kBox(0x39, 0xff, 0x14);    // (the area: bright green, to stand out on any picture)
const QColor kClose(0x4d, 0xa3, 0xff);  // (the preview: follows the edge closely)
const QColor kNear(0xf2, 0xb3, 0x3d);   // (within the tolerance)
const QColor kFar(0xe8, 0x61, 0x5c);    // (strays past it)

QIcon swatch(const QColor& c)
{
    QPixmap p(16, 16);
    p.fill(c.isValid() ? c : Qt::transparent);
    return QIcon(p);
}
}  // namespace

TraceTool::TraceTool(SketchView& view)
    : Tool(view)
{}

TraceTool::~TraceTool()
{
    if (m_panel) {
        QObject::disconnect(&doc(), nullptr, m_panel, nullptr);
        for (QObject* child : m_panel->findChildren<QObject*>()) {
            child->disconnect(m_panel);
        }
        m_panel->disconnect();
        m_panel->hide();
        m_panel->deleteLater();
    }
}

QString TraceTool::hint() const
{
    if (m_image == kNoId) {
        return QObject::tr("Trace Image: click an image (File > Insert Image to add one)");
    }
    if (m_pick && m_pick->currentIndex() == 2) {
        return QObject::tr("Trace Image: click the image to pick the colour to trace; drag a box on it to trace only "
                           "that part. Enter: make it");
    }
    return QObject::tr("Trace Image: drag a box on the image to trace only that part (else all of it); set what's "
                       "traced in the panel. Enter: make it");
}

// ---------------------------------------------------------------------------------------------
// The panel
// ---------------------------------------------------------------------------------------------

void TraceTool::activate()
{
    m_panel = new CommandPanel(QObject::tr("Trace Image"), &view());
    m_file = new QLabel;
    m_file->setObjectName(QStringLiteral("traceFile"));
    m_panel->addWidget(QObject::tr("Image"), m_file);
    auto* areaRow = new QWidget;
    auto* areaLayout = new QHBoxLayout(areaRow);
    areaLayout->setContentsMargins(0, 0, 0, 0);
    m_areaNote = new QLabel(areaRow);
    m_areaNote->setObjectName(QStringLiteral("traceArea"));
    auto* whole = new QToolButton(areaRow);
    whole->setObjectName(QStringLiteral("traceWholeImage"));
    whole->setText(QObject::tr("Whole Image"));
    whole->setToolTip(QObject::tr("Trace all of it again (drag a box on it for part)"));
    areaLayout->addWidget(m_areaNote, 1);
    areaLayout->addWidget(whole);
    m_panel->addWidget(QObject::tr("Area"), areaRow);
    QObject::connect(whole, &QToolButton::clicked, m_panel, [this] { wholeImage(); });

    m_pick = m_panel->addChoice(QObject::tr("Trace"), "tracePick",
                                {QObject::tr("Dark parts"), QObject::tr("Light parts"), QObject::tr("A colour")});
    m_autoThreshold = m_panel->addCheck(QObject::tr("Find threshold"), "traceAutoThreshold", true);
    m_autoThreshold->setToolTip(QObject::tr("The brightness that best splits the picture in two (Otsu's method)"));
    m_threshold = m_panel->addCount(QObject::tr("Threshold"), "traceThreshold", 128, 0, 255);
    m_threshold->setToolTip(QObject::tr("The brightness (0-255) it's split at"));
    m_colour = new QToolButton;
    m_colour->setObjectName(QStringLiteral("traceColour"));
    m_colour->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_colour->setToolTip(QObject::tr("Click the image to pick it, or here to choose"));
    m_panel->addWidget(QObject::tr("Colour"), m_colour);
    m_closeness = m_panel->addCount(QObject::tr("Closeness"), "traceCloseness", 20, 0, 150);
    m_closeness->setToolTip(QObject::tr("How different from the colour a pixel may look and still count: about 2 is "
                                        "just noticeable, 10 clearly different, 50 another colour"));
    m_blur = m_panel->addNumber(QObject::tr("Smooth first"), "traceBlur", 0.0, 0.0, 20.0, QObject::tr(" px"));
    m_blur->setToolTip(QObject::tr("Blur the picture first, by this much: for a photo's grain"));
    m_close = m_panel->addCount(QObject::tr("Close gaps"), "traceClose", 0, 0, 50);
    m_close->setSuffix(QObject::tr(" px"));
    m_close->setToolTip(QObject::tr("Close gaps up to about twice this wide (careful: slots that narrow close too)"));
    m_despeckle = m_panel->addCount(QObject::tr("Ignore specks"), "traceDespeckle", 8, 0, 100000);
    m_despeckle->setSuffix(QObject::tr(" px"));
    m_despeckle->setToolTip(QObject::tr("Areas (and holes) of fewer pixels than this are left out"));
    m_smoothness = m_panel->addNumber(QObject::tr("Corners"), "traceSmoothness", 1.0, 0.0, 1.33, QString());
    m_smoothness->setSingleStep(0.1);
    m_smoothness->setToolTip(QObject::tr("0: all corners, sharp; 1.33: all curves. 1 is in between"));
    m_simple = m_panel->addCheck(QObject::tr("Simple geometry"), "traceSimple", true);
    m_simple->setToolTip(QObject::tr("Lines, arcs and circles where they fit, splines only where they don't"));
    m_curves = m_panel->addChoice(QObject::tr("Curves"), "traceCurves",
                                  {QObject::tr("Arcs where they fit"), QObject::tr("Tangent splines")});
    m_curves->setToolTip(QObject::tr("Tangent splines: each curve between lines one spline, meeting them tangent (as "
                                     "you'd draw a fingertip between its sides)"));
    m_tolerance = m_panel->addNumber(QObject::tr("Tolerance"), "traceTolerance", 1.0, 0.05, 20.0, QObject::tr(" px"));
    m_tolerance->setSingleStep(0.25);
    m_tolerance->setToolTip(QObject::tr("How far a line, arc or circle may stray from the traced outline"));
    m_level = m_panel->addCheck(QObject::tr("Level lines"), "traceLevel", false);
    m_level->setToolTip(QObject::tr("Constrain lines nearly level or upright horizontal or vertical"));
    m_levelWithin = m_panel->addNumber(QObject::tr("Within"), "traceLevelWithin", 2.0, 0.1, 45.0, QObject::tr(" °"));
    m_levelWithin->setSingleStep(0.5);
    m_levelWithin->setToolTip(QObject::tr("How far off level or upright a line may be and still be made so"));
    m_fill = m_panel->addCheck(QObject::tr("Fill"), "traceFill", false);
    m_fill->setToolTip(QObject::tr("Fill what's traced with its average colour"));
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("traceSummary"));
    m_summary->setWordWrap(true);
    m_panel->addWidget(QString(), m_summary);
    m_panel->addButtons();

    m_timer = new QTimer(m_panel);
    m_timer->setSingleShot(true);
    m_timer->setInterval(120);
    QObject::connect(m_timer, &QTimer::timeout, m_panel, [this] { retrace(); });
    QObject::connect(m_panel, &CommandPanel::changed, m_panel, [this] {
        if (!m_syncing) {
            syncPanel();
            retraceSoon();
        }
    });
    QObject::connect(m_colour, &QToolButton::clicked, m_panel, [this] {
        const QColor c = QColorDialog::getColor(m_picked, &view(), QObject::tr("Colour to trace"));
        if (c.isValid()) {
            pickColour(c);
        }
    });
    QObject::connect(m_panel, &CommandPanel::accepted, m_panel, [this] { make(); });
    QObject::connect(m_panel, &CommandPanel::rejected, m_panel, [this] { view().setTool(ToolKind::Select); });
    QObject::connect(&doc(), &Document::changed, m_panel, [this] {
        if (m_image != kNoId && !doc().sketch().hasImage(m_image)) {
            setImage(kNoId);
        }
    });
    m_panel->show();

    // One image (in the layer being edited, else anywhere): that one.
    if (m_image == kNoId) {
        Id only = kNoId;
        int count = 0;
        for (const auto& [id, im] : doc().sketch().images()) {
            if (im.visible) {
                ++count;
                only = id;
            }
        }
        if (count == 1) {
            setImage(only);
        }
    }
    syncPanel();
    view().setFocus();
}

void TraceTool::syncPanel()
{
    if (!m_panel) {
        return;
    }
    m_syncing = true;
    const bool colour = m_pick->currentIndex() == 2;
    m_panel->setRowVisible(m_autoThreshold, !colour);
    m_panel->setRowVisible(m_threshold, !colour);
    m_threshold->setEnabled(!m_autoThreshold->isChecked());
    if (m_autoThreshold->isChecked() && m_result.threshold >= 0) {
        m_threshold->setValue(m_result.threshold);  // (what it found)
    }
    m_panel->setRowVisible(m_colour, colour);
    m_panel->setRowVisible(m_closeness, colour);
    m_panel->setRowVisible(m_tolerance, m_simple->isChecked());
    m_panel->setRowVisible(m_curves, m_simple->isChecked());
    m_panel->setRowVisible(m_levelWithin, m_level->isChecked());
    m_colour->setIcon(swatch(m_picked));
    m_colour->setText(m_picked.name());
    const core::Sketch& s = doc().sketch();
    if (s.hasImage(m_image)) {
        m_file->setText(QFileInfo(QString::fromStdString(s.image(m_image).source)).fileName());
        m_areaNote->setText(m_area.isEmpty() ? QObject::tr("All of it (drag a box on it for part)")
                                             : QObject::tr("%1 x %2 px of it").arg(m_area.width()).arg(m_area.height()));
    }
    else {
        m_file->setText(QObject::tr("(click an image)"));
        m_areaNote->clear();
    }
    if (m_image == kNoId) {
        m_summary->clear();
    }
    else if (m_picture.isNull()) {
        m_summary->setText(QObject::tr("Its picture can't be read"));
    }
    else if (m_result.picked == 0) {
        m_summary->setText(QObject::tr("Nothing picked: change what's traced, or the threshold"));
    }
    else {
        QStringList made;
        auto count = [&](int n, const QString& one, const QString& many) {
            if (n > 0) {
                made << (n == 1 ? one : many.arg(n));
            }
        };
        count(m_result.lines, QObject::tr("1 line"), QObject::tr("%1 lines"));
        count(m_result.arcs, QObject::tr("1 arc"), QObject::tr("%1 arcs"));
        count(m_result.circles, QObject::tr("1 circle"), QObject::tr("%1 circles"));
        count(m_result.splines, QObject::tr("1 spline"), QObject::tr("%1 splines"));
        if (made.isEmpty()) {
            m_summary->setText(QObject::tr("No outlines (all specks?)"));
        }
        else {
            // How closely it follows the picture's edge (the preview is coloured by it).
            const double mm = m_result.perPixel;
            m_summary->setText(QObject::tr("%1\nWithin %2 px (%3 mm) of the edge, %4 px on average")
                                   .arg(made.join(QStringLiteral(", ")))
                                   .arg(m_result.worst, 0, 'f', 2)
                                   .arg(m_result.worst * mm, 0, 'g', 3)
                                   .arg(m_result.rms, 0, 'f', 2));
        }
    }
    m_syncing = false;
}

trace::Options TraceTool::options() const
{
    trace::Options o;
    if (!m_panel) {
        return o;
    }
    o.pick = m_pick->currentIndex() == 0 ? trace::Pick::Dark : m_pick->currentIndex() == 1 ? trace::Pick::Light : trace::Pick::Colour;
    o.threshold = m_autoThreshold->isChecked() ? -1 : m_threshold->value();
    o.colour = m_picked;
    o.closeness = m_closeness->value();
    o.blur = m_blur->value();
    o.close = m_close->value();
    o.despeckle = m_despeckle->value();
    o.smoothness = m_smoothness->value();
    o.simple = m_simple->isChecked();
    o.splineCurves = m_curves->currentIndex() == 1;
    o.level = m_level->isChecked() ? m_levelWithin->value() : 0.0;
    o.tolerance = m_tolerance->value();
    return o;
}

void TraceTool::setImage(Id image)
{
    const core::Sketch& s = doc().sketch();
    m_image = s.hasImage(image) ? image : kNoId;
    m_picture = m_image != kNoId ? trace::decode(s.image(m_image)) : QImage();
    m_area = {};
    m_result = {};
    retrace();
}

void TraceTool::setArea(core::Vec2 a, core::Vec2 b)
{
    if (m_image == kNoId || m_picture.isNull()) {
        return;
    }
    const QRect area = trace::areaOf(doc().sketch().image(m_image), m_picture, a, b);
    if (area.width() < 2 || area.height() < 2) {
        return;
    }
    m_area = area;
    retrace();
}

void TraceTool::wholeImage()
{
    m_area = {};
    retrace();
}

void TraceTool::pickColour(QColor colour)
{
    if (!colour.isValid()) {
        return;
    }
    m_picked = colour;
    if (m_pick && m_pick->currentIndex() != 2) {
        m_pick->setCurrentIndex(2);  // (changed: retraced)
    }
    syncPanel();
    retraceSoon();
}

void TraceTool::retraceSoon()
{
    m_stale = true;
    if (m_timer) {
        m_timer->start();
    }
}

void TraceTool::retrace()
{
    m_stale = false;
    if (m_timer) {
        m_timer->stop();
    }
    m_result = {};
    if (m_image != kNoId && !m_picture.isNull()) {
        m_result = trace::trace(doc().sketch().image(m_image), m_picture, m_area, options());
    }
    syncPanel();
    refresh();
}

const trace::Result& TraceTool::preview()
{
    if (m_stale) {
        retrace();
    }
    return m_result;
}

bool TraceTool::make()
{
    preview();
    if (m_image == kNoId || m_result.outlines.empty()) {
        emit view().message(m_image == kNoId ? QObject::tr("Click an image to trace first")
                                             : QObject::tr("Nothing to make: change what's traced"));
        return false;
    }
    const core::Image& im = doc().sketch().image(m_image);
    if (im.layer != doc().sketch().activeLayer()) {
        doc().setActiveLayer(im.layer);  // (traced into the image's layer)
    }
    const QColor fill = m_fill->isChecked() ? m_result.colour : QColor();
    const trace::Result made = m_result;
    Id sublayer = kNoId;
    const trace::Options settings = options();
    const Id image = m_image;
    if (!view().tryEdit(QObject::tr("Trace image"), [&](Editor& ed) { sublayer = trace::add(ed, made, fill, image, settings); })) {
        return false;
    }
    emit view().message(QObject::tr("Traced into %1: %2").arg(QString::fromStdString(doc().sketch().sublayer(sublayer).name),
                                                             m_summary->text().section(QLatin1Char('\n'), 0, 0)));
    view().setTool(ToolKind::Select);  // (this tool is gone after this)
    return true;
}

QPolygonF TraceTool::boxOnScreen(const QRectF& box) const
{
    const core::Image& im = doc().sketch().image(m_image);
    QPolygonF quad;
    for (const QPointF c : {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()}) {
        quad << view().toScreen(trace::toDrawing(im, m_picture, c.x(), c.y()));
    }
    return quad;
}

TraceTool::Grab TraceTool::grabAt(QPointF screen) const
{
    if (m_image == kNoId || m_picture.isNull() || m_area.isEmpty()) {
        return Grab::None;
    }
    const QPolygonF q = boxOnScreen(QRectF(m_area));
    auto near = [&](QPointF p, double reach) { return std::hypot(p.x() - screen.x(), p.y() - screen.y()) <= reach; };
    auto toSide = [&](QPointF a, QPointF b) {
        const QPointF d = b - a;
        const double l2 = d.x() * d.x() + d.y() * d.y();
        const double t = l2 > 0 ? std::clamp(((screen - a).x() * d.x() + (screen - a).y() * d.y()) / l2, 0.0, 1.0) : 0.0;
        const QPointF on = a + d * t;
        return std::hypot(on.x() - screen.x(), on.y() - screen.y());
    };
    // Corners first, then sides (a little way either side of them), then inside.
    const Grab corners[4] = {Grab::TopLeft, Grab::TopRight, Grab::BottomRight, Grab::BottomLeft};
    for (int k = 0; k < 4; ++k) {
        if (near(q[k], 9)) {
            return corners[k];
        }
    }
    const Grab sides[4] = {Grab::Top, Grab::Right, Grab::Bottom, Grab::Left};
    for (int k = 0; k < 4; ++k) {
        if (toSide(q[k], q[(k + 1) % 4]) <= 6) {
            return sides[k];
        }
    }
    if (q.containsPoint(screen, Qt::OddEvenFill)) {
        return Grab::Move;
    }
    return Grab::None;
}

QRectF TraceTool::draggedBox(core::Vec2 world) const
{
    const core::Image& im = doc().sketch().image(m_image);
    const core::Vec2 now = trace::toPicture(im, m_picture, world);
    const double dx = now.x - m_pressPicture.x, dy = now.y - m_pressPicture.y;
    double x0 = m_startBox.left(), y0 = m_startBox.top(), x1 = m_startBox.right(), y1 = m_startBox.bottom();
    switch (m_grab) {
        case Grab::New:
            x0 = m_pressPicture.x, y0 = m_pressPicture.y, x1 = now.x, y1 = now.y;
            break;
        case Grab::Move: {
            // (Kept on the picture: it slides along its edge.)
            const double mx = std::clamp(dx, -x0, m_picture.width() - x1), my = std::clamp(dy, -y0, m_picture.height() - y1);
            x0 += mx, x1 += mx, y0 += my, y1 += my;
            break;
        }
        case Grab::Left: x0 += dx; break;
        case Grab::Right: x1 += dx; break;
        case Grab::Top: y0 += dy; break;
        case Grab::Bottom: y1 += dy; break;
        case Grab::TopLeft: x0 += dx, y0 += dy; break;
        case Grab::TopRight: x1 += dx, y0 += dy; break;
        case Grab::BottomLeft: x0 += dx, y1 += dy; break;
        case Grab::BottomRight: x1 += dx, y1 += dy; break;
        case Grab::None: break;
    }
    return QRectF(QPointF(std::min(x0, x1), std::min(y0, y1)), QPointF(std::max(x0, x1), std::max(y0, y1)))
        .intersected(QRectF(m_picture.rect()));
}

// ---------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------

void TraceTool::press(const ToolEvent& e)
{
    if (e.button != Qt::LeftButton) {
        return;
    }
    // (A press on the panel, where nothing in it takes it (a label, its margin), comes on to the
    // canvas under it: not a box to start, whatever's under the panel.)
    if (m_panel && m_panel->isVisible() && m_panel->geometry().contains(e.screen.toPoint())) {
        return;
    }
    const Id hit = view().imageAt(e.world);
    const bool onOurs = m_image != kNoId && doc().sketch().image(m_image).contains({e.world.x, e.world.y});
    Grab grab = grabAt(e.screen);
    if (grab == Grab::None) {
        if (!onOurs) {
            if (hit != kNoId) {
                setImage(hit);  // (another image: that one)
            }
            return;
        }
        grab = Grab::New;
    }
    m_grab = grab;
    m_dragged = false;
    m_pressWorld = e.world;
    m_pressScreen = e.screen;
    m_pressPicture = trace::toPicture(doc().sketch().image(m_image), m_picture, e.world);
    m_startBox = m_box = QRectF(m_area);
}

void TraceTool::move(const ToolEvent& e)
{
    // A drag whose button isn't held any more: its release went elsewhere (to the panel, a menu
    // that closed): over, nothing changed.
    if (m_grab != Grab::None && !(e.buttons & Qt::LeftButton)) {
        m_grab = Grab::None;
        m_dragged = false;
        refresh();
    }
    if (m_grab == Grab::None) {
        const Grab hover = grabAt(e.screen);
        if (hover != m_hover) {
            m_hover = hover;
            refresh();
        }
        return;
    }
    const QPointF d = e.screen - m_pressScreen;
    if (!m_dragged && std::hypot(d.x(), d.y()) >= 4.0) {
        m_dragged = true;
    }
    if (m_dragged) {
        m_box = draggedBox(e.world);
        refresh();
    }
}

void TraceTool::release(const ToolEvent& e)
{
    if (e.button != Qt::LeftButton || m_grab == Grab::None) {
        return;
    }
    const QRectF box = m_dragged ? draggedBox(e.world) : QRectF();  // (while it's known what was grabbed)
    const Grab grab = std::exchange(m_grab, Grab::None);
    if (m_dragged) {
        m_dragged = false;
        const QRect area = box.toAlignedRect().intersected(m_picture.rect());
        if (area.width() >= 2 && area.height() >= 2) {
            m_area = area;  // (the box stays: drag its sides, corners or middle to change it)
            retrace();
        }
        else {
            refresh();
        }
        return;
    }
    // A click (on the image, not dragged): in colour mode, that colour.
    if ((grab == Grab::New || grab == Grab::Move) && m_pick->currentIndex() == 2 && m_image != kNoId) {
        pickColour(trace::colourAt(doc().sketch().image(m_image), m_picture, e.world));
    }
}

bool TraceTool::cancel()
{
    // (Only a drag going on is backed out of: the box stays, Whole Image in the panel clears it.)
    if (m_grab != Grab::None) {
        m_grab = Grab::None;
        m_dragged = false;
        refresh();
        return true;
    }
    return false;
}

bool TraceTool::keyPress(int key, const QString& /*text*/)
{
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        make();
        return true;
    }
    return false;
}

void TraceTool::paintOverlay(QPainter& painter)
{
    if (m_image == kNoId || m_picture.isNull() || !doc().sketch().hasImage(m_image)) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const bool dragging = m_grab != Grab::None && m_dragged;
    // What it would make, each piece coloured by how closely it follows the edge: blue within
    // half the tolerance, amber within it, red past it. (Not while the box is being dragged.)
    if (!dragging) {
        QPainterPath close, near, far;
        for (const trace::Drawn& d : trace::drawn(m_result, options().tolerance)) {
            if (d.points.empty()) {
                continue;
            }
            QPainterPath& path = d.strays <= 0.5 ? close : d.strays <= 1.0 ? near : far;
            path.moveTo(view().toScreen(d.points.front()));
            for (size_t i = 1; i < d.points.size(); ++i) {
                path.lineTo(view().toScreen(d.points[i]));
            }
        }
        painter.setPen(QPen(kClose, 1.6));
        painter.drawPath(close);
        painter.setPen(QPen(kNear, 1.6));
        painter.drawPath(near);
        painter.setPen(QPen(kFar, 1.8));
        painter.drawPath(far);
    }
    // The area: bright green, with handles on its corners and sides; the picture outside it dimmed.
    const QRectF box = dragging ? m_box : QRectF(m_area);
    if (!box.isEmpty()) {
        const QPolygonF quad = boxOnScreen(box);
        QPainterPath outside;
        outside.addPolygon(boxOnScreen(QRectF(m_picture.rect())));
        outside.addPolygon(quad);
        outside.setFillRule(Qt::OddEvenFill);
        painter.fillPath(outside, QColor(0, 0, 0, 90));
        painter.setPen(QPen(kBox, 2.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(quad);
        const Grab corners[4] = {Grab::TopLeft, Grab::TopRight, Grab::BottomRight, Grab::BottomLeft};
        const Grab sides[4] = {Grab::Top, Grab::Right, Grab::Bottom, Grab::Left};
        const Grab active = m_grab != Grab::None ? m_grab : m_hover;
        auto handle = [&](QPointF at, bool lit) {
            const double r = lit ? 5.5 : 4.0;
            painter.setPen(QPen(QColor(0, 0, 0, 160), 1.0));
            painter.setBrush(lit ? QColor(Qt::white) : kBox);
            painter.drawRect(QRectF(at.x() - r, at.y() - r, 2 * r, 2 * r));
        };
        for (int k = 0; k < 4; ++k) {
            handle(quad[k], active == corners[k]);
            handle((quad[k] + quad[(k + 1) % 4]) / 2, active == sides[k]);
        }
    }
    painter.restore();
}
