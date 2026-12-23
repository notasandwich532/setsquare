// Trace Image: a picture traced (Potrace) into lines, arcs, circles and splines where they fit, of
// the pixels picked (dark, light, near a colour), in an area of it; the tool that does it.

#include "BrowserPanel.h"
#include "CommandPanel.h"
#include "Document.h"
#include "Images.h"
#include "SketchView.h"
#include "Trace.h"
#include "tools/TraceTool.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QMouseEvent>
#include <QTimer>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <functional>
#include <numbers>
#include <QRandomGenerator>

using namespace core;
using Catch::Approx;

namespace
{

// 400 x 300, white: a black disc (centre (100, 150), radius 60) and a black rectangle
// (200, 80)-(360, 220) with a round hole (centre (280, 150), radius 30); a red square
// (20, 20)-(60, 60) in the corner, light red.
QString makePicture(const QTemporaryDir& dir)
{
    QImage picture(400, 300, QImage::Format_RGB32);
    picture.fill(Qt::white);
    QPainter p(&picture);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    p.drawEllipse(QPointF(100, 150), 60, 60);
    p.drawRect(QRectF(200, 80, 160, 140));
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(280, 150), 30, 30);
    p.setBrush(QColor(240, 120, 120));  // (light: not among the dark parts)
    p.drawRect(QRectF(20, 20, 40, 40));
    p.end();
    const QString path = dir.filePath(QStringLiteral("shapes.png"));
    picture.save(path);
    return path;
}

struct Fixture
{
    QTemporaryDir dir;
    Document doc;
    SketchView view{doc};
    Id image = kNoId;

    // 40 mm wide round the origin: 0.1 mm a pixel, pixel (x, y) at ((x - 200) / 10, (150 - y) / 10).
    Fixture()
    {
        view.resize(900, 700);
        view.show();
        view.resetView();
        core::Image im = images::load(makePicture(dir));
        im.width = 40;
        im.x = im.y = 0;
        REQUIRE(view.tryEdit("insert", [&](Editor& ed) { image = ed.addImage(im); }));
        view.fitAll();
    }
    const core::Image& im() const { return doc.sketch().image(image); }
};

std::vector<const trace::Piece*> ofKind(const trace::Result& r, trace::Piece::Kind kind)
{
    std::vector<const trace::Piece*> out;
    for (const auto& o : r.outlines) {
        for (const auto& p : o.pieces) {
            if (p.kind == kind) {
                out.push_back(&p);
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("Trace: dark shapes become circles and lines where they are, holes included", "[trace]")
{
    Fixture f;
    const QImage picture = trace::decode(f.im());
    REQUIRE(picture.size() == QSize(400, 300));
    trace::Options o;  // (dark parts)
    const trace::Result r = trace::trace(f.im(), picture, {}, o);
    CHECK(r.circles == 2);  // the disc, and the hole in the rectangle
    CHECK(r.lines == 4);
    CHECK(r.arcs == 0);
    CHECK(r.splines == 0);
    const auto circles = ofKind(r, trace::Piece::Kind::Circle);
    REQUIRE(circles.size() == 2);
    const trace::Piece* disc = circles[0]->radius > circles[1]->radius ? circles[0] : circles[1];
    const trace::Piece* hole = circles[0]->radius > circles[1]->radius ? circles[1] : circles[0];
    CHECK(disc->center.x == Approx(-10).margin(0.05));
    CHECK(disc->center.y == Approx(0).margin(0.05));
    CHECK(disc->radius == Approx(6).margin(0.02));  // (0.2 px: the edge found between pixels)
    CHECK(hole->center.x == Approx(8).margin(0.05));
    CHECK(hole->radius == Approx(3).margin(0.02));
    // The rectangle's sides, where they are (within a pixel: 0.1 mm).
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    for (const trace::Piece* l : ofKind(r, trace::Piece::Kind::Line)) {
        for (Vec2 p : l->points) {
            x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
        }
    }
    CHECK(x0 == Approx(0).margin(0.1));
    CHECK(x1 == Approx(16).margin(0.1));
    CHECK(y0 == Approx(-7).margin(0.1));
    CHECK(y1 == Approx(7).margin(0.1));
    CHECK(r.insides.size() == 2);  // (the disc, the rectangle round its hole: the hole isn't one)
    CHECK(r.colour.lightness() < 40);
    CHECK(r.worst < 0.5);  // (pixels: how far it strays from the edge)
    CHECK(r.rms < 0.2);
}

TEST_CASE("Trace: only an area of the picture; a colour picked out; turned and mirrored images", "[trace]")
{
    Fixture f;
    const QImage picture = trace::decode(f.im());
    trace::Options o;
    // The left half (on the drawing): the disc only.
    const QRect left = trace::areaOf(f.im(), picture, {-20, 15}, {-1, -15});
    CHECK(left == QRect(0, 0, 190, 300));
    trace::Result r = trace::trace(f.im(), picture, left, o);
    CHECK(r.circles == 1);
    CHECK(r.lines == 0);

    // Near red: the red square, its four sides.
    o.pick = trace::Pick::Colour;
    o.colour = trace::colourAt(f.im(), picture, {-16, 11});  // (in the red square)
    CHECK(o.colour.red() > 200);
    r = trace::trace(f.im(), picture, {}, o);
    CHECK(r.lines == 4);
    CHECK(r.circles == 0);
    CHECK(r.colour.red() > 200);

    // Turned 90 degrees and mirrored: the disc where the image now shows it.
    core::Image turned = f.im();
    turned.angle = 90;
    turned.flipH = true;
    r = trace::trace(turned, picture, {}, trace::Options{});
    const Vec2 expect = trace::toDrawing(turned, picture, 100, 150);
    bool found = false;
    for (const trace::Piece* c : ofKind(r, trace::Piece::Kind::Circle)) {
        if (std::hypot(c->center.x - expect.x, c->center.y - expect.y) < 0.05 && std::abs(c->radius - 6) < 0.1) {
            found = true;
        }
    }
    CHECK(found);
}

TEST_CASE("Trace: rounded corners are arcs between lines, ending where the lines do", "[trace]")
{
    QTemporaryDir dir;
    QImage picture(300, 200, QImage::Format_RGB32);
    picture.fill(Qt::white);
    {
        QPainter p(&picture);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawRoundedRect(QRectF(40, 40, 220, 120), 30, 30);
    }
    const QString path = dir.filePath("rounded.png");
    picture.save(path);
    core::Image im = images::load(path);
    im.width = 30;
    const trace::Result r = trace::trace(im, trace::decode(im), {}, trace::Options{});
    CHECK(r.lines == 4);
    CHECK(r.arcs == 4);
    CHECK(r.splines == 0);
    for (const trace::Piece* a : ofKind(r, trace::Piece::Kind::Arc)) {
        CHECK(a->radius == Approx(3).margin(0.03));  // (30 px at 0.1 mm)
        // A quarter turn each: from where the sides touch it, not into them.
        const Vec2 s0 = a->points[0], s1 = a->points[1];
        const double turn = std::abs(std::remainder(std::atan2(s1.y - a->center.y, s1.x - a->center.x)
                                                        - std::atan2(s0.y - a->center.y, s0.x - a->center.x),
                                                    2 * std::numbers::pi));
        CHECK(turn == Approx(std::numbers::pi / 2).margin(0.03));
        // Both ends on it exactly (made so: the ends are shared with the lines).
        for (Vec2 p : a->points) {
            CHECK(std::hypot(p.x - a->center.x, p.y - a->center.y) == Approx(a->radius).epsilon(1e-9));
        }
    }
    // None the long way round (an arc drawn round the far side of its circle: a huge loop).
    for (const trace::Drawn& d : trace::drawn(r, 1.0)) {
        for (Vec2 p : d.points) {
            CHECK(std::abs(p.x) < 11.1);
            CHECK(std::abs(p.y) < 6.1);
        }
    }
    // Each piece starts where the one before ends.
    REQUIRE(r.outlines.size() == 1);
    const auto& pieces = r.outlines[0].pieces;
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Vec2 end = pieces[i].points.back(), next = pieces[(i + 1) % pieces.size()].points.front();
        CHECK(std::hypot(end.x - next.x, end.y - next.y) < 1e-9);
    }
}

TEST_CASE("Trace Image tool: the image's preview; a box for part of it; OK makes it (filled if asked: Fill is off at first) in a new sublayer", "[trace]")
{
    Fixture f;
    f.view.setTool(ToolKind::Trace);
    auto* tool = dynamic_cast<TraceTool*>(f.view.tool());
    REQUIRE(tool != nullptr);
    CHECK(tool->image() == f.image);  // (the only one)
    CHECK(tool->preview().circles == 2);
    // A box round the rectangle (dragged on the canvas): just it.
    const QPointF a = f.view.toScreen({-1, 9}), b = f.view.toScreen({17.5, -9});
    QTest::mousePress(&f.view, Qt::LeftButton, {}, a.toPoint());
    QTest::mouseMove(&f.view, ((a + b) / 2).toPoint());
    QTest::mouseMove(&f.view, b.toPoint());
    QTest::mouseRelease(&f.view, Qt::LeftButton, {}, b.toPoint());
    CHECK(!tool->area().isEmpty());
    const trace::Result& r = tool->preview();
    CHECK(r.lines == 4);
    CHECK(r.circles == 1);  // (its hole)

    auto* fill = tool->panel()->findChild<QCheckBox*>("traceFill");
    REQUIRE(fill != nullptr);
    CHECK(!fill->isChecked());  // (off at first)
    fill->setChecked(true);
    const Id before = f.doc.sketch().activeSublayer();
    REQUIRE(tool->make());
    const core::Sketch& s = f.doc.sketch();
    CHECK(s.activeSublayer() != before);
    CHECK(QString::fromStdString(s.sublayer(s.activeSublayer()).name).startsWith("Trace"));
    int lines = 0, circles = 0;
    for (const auto& [id, e] : s.entities()) {
        if (s.isReference(id) || s.sublayerOf(id) != s.activeSublayer()) {
            continue;
        }
        lines += e.kind() == EntityKind::Line;
        circles += e.kind() == EntityKind::Circle;
    }
    CHECK(lines == 4);
    CHECK(circles == 1);
    CHECK(s.constraints().empty());  // (unconstrained)
    REQUIRE(s.fills().size() == 1);  // (the rectangle round its hole)
    CHECK(s.fills().begin()->second.color.r < 60);
    CHECK(f.view.toolKind() == ToolKind::Select);  // (done)
}

namespace
{
// A picture drawn by `draw` at 4x and shrunk (edges smoothed as a camera's are), then blurred and
// given noise if asked, as a 0.1 mm a pixel image.
core::Image drawn(const QTemporaryDir& dir, QSize size, const std::function<void(QPainter&)>& draw, double noise = 0,
                  QColor paper = Qt::white)
{
    QImage big(size * 4, QImage::Format_RGB32);
    big.fill(paper);
    {
        QPainter p(&big);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(4, 4);
        draw(p);
    }
    QImage picture = big.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    if (noise > 0) {
        QRandomGenerator random(7);
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x) {
                const QColor c = picture.pixelColor(x, y);
                auto grain = [&](int v) { return std::clamp(v + static_cast<int>((random.generateDouble() - 0.5) * 2 * noise), 0, 255); };
                picture.setPixelColor(x, y, QColor(grain(c.red()), grain(c.green()), grain(c.blue())));
            }
        }
    }
    const QString path = dir.filePath(QStringLiteral("drawn%1.png").arg(QRandomGenerator::global()->generate()));
    picture.save(path);
    core::Image im = images::load(path);
    im.width = size.width() / 10.0;
    return im;
}
}  // namespace

TEST_CASE("Trace: a slot in a noisy, turned photo is still two lines and two arcs, the right size", "[trace]")
{
    QTemporaryDir dir;
    const core::Image im = drawn(dir, {300, 200}, [](QPainter& p) {
        p.translate(150, 100);
        p.rotate(17);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(40, 40, 40));
        p.drawRoundedRect(QRectF(-95, -35, 190, 70), 35, 35);  // (centres 120 apart, radius 35 px)
    }, 30);
    trace::Options o;
    o.blur = 1;
    const trace::Result r = trace::trace(im, trace::decode(im), {}, o);
    CHECK(r.lines == 2);
    CHECK(r.arcs == 2);
    CHECK(r.splines == 0);
    for (const trace::Piece* a : ofKind(r, trace::Piece::Kind::Arc)) {
        CHECK(a->radius == Approx(3.5).margin(0.07));  // (2%)
    }
    for (const trace::Piece* l : ofKind(r, trace::Piece::Kind::Line)) {
        const double length = std::hypot(l->points[1].x - l->points[0].x, l->points[1].y - l->points[0].y);
        CHECK(length == Approx(12).margin(0.25));
    }
    CHECK(r.worst < 1.0);
}

TEST_CASE("Trace: the threshold found from the picture; gaps closed if asked", "[trace]")
{
    QTemporaryDir dir;
    // Mid grey shapes on a lighter grey (not black on white: the fixed 128 would miss them).
    const core::Image grey = drawn(dir, {200, 100}, [](QPainter& p) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(150, 150, 150));
        p.drawRect(QRectF(20, 20, 60, 60));
        p.drawEllipse(QPointF(140, 50), 30, 30);
    }, 0, QColor(215, 215, 215));
    trace::Options o;  // (threshold found)
    trace::Result r = trace::trace(grey, trace::decode(grey), {}, o);
    CHECK(r.threshold > 150);
    CHECK(r.threshold < 215);
    CHECK(r.lines == 4);
    CHECK(r.circles == 1);
    o.threshold = 128;  // (given: nothing that dark)
    CHECK(trace::trace(grey, trace::decode(grey), {}, o).outlines.empty());

    // Two squares 2 px apart: two outlines; gaps closed: one.
    const core::Image gap = drawn(dir, {200, 100}, [](QPainter& p) {
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawRect(QRectF(20, 20, 60, 60));
        p.drawRect(QRectF(82, 20, 60, 60));
    });
    trace::Options g;
    CHECK(trace::trace(gap, trace::decode(gap), {}, g).outlines.size() == 2);
    g.close = 2;
    const trace::Result closed = trace::trace(gap, trace::decode(gap), {}, g);
    CHECK(closed.outlines.size() == 1);
    CHECK(closed.lines == 4);
}

TEST_CASE("Trace Image tool: the box stays, and its sides and middle drag; Whole Image clears it", "[trace]")
{
    Fixture f;
    f.view.setTool(ToolKind::Trace);
    auto* tool = dynamic_cast<TraceTool*>(f.view.tool());
    REQUIRE(tool != nullptr);
    auto drag = [&](Vec2 from, Vec2 to) {
        const QPoint a = f.view.toScreen(from).toPoint(), b = f.view.toScreen(to).toPoint();
        QTest::mousePress(&f.view, Qt::LeftButton, {}, a);
        QTest::mouseMove(&f.view, (a + b) / 2);
        QTest::mouseMove(&f.view, b);
        QTest::mouseRelease(&f.view, Qt::LeftButton, {}, b);
    };
    // A box round the disc: (-17, 7) to (-3, -7) on the drawing: pixels (30, 80) to (170, 220).
    drag({-17, 7}, {-3, -7});
    const QRect first = tool->area();
    CHECK(std::abs(first.left() - 30) <= 1);
    CHECK(std::abs(first.right() + 1 - 170) <= 1);
    // Its right side dragged out to take in the rectangle: wider, the left where it was.
    CHECK(tool->grabAt(f.view.toScreen({-3, 0})) == TraceTool::Grab::Right);
    drag({-3, 0}, {17.5, 0});
    CHECK(tool->area().left() == first.left());
    CHECK(std::abs(tool->area().right() + 1 - 375) <= 1);
    CHECK(tool->preview().lines == 4);
    // Its middle dragged: moved, the same size.
    const QRect wide = tool->area();
    CHECK(tool->grabAt(f.view.toScreen({0, 0})) == TraceTool::Grab::Move);
    drag({0, 0}, {0, 1});
    CHECK(tool->area().size() == wide.size());
    CHECK(tool->area().top() == wide.top() - 10);
    // A right-click (or Esc) doesn't lose it; Whole Image does.
    QTest::mouseClick(&f.view, Qt::RightButton, {}, f.view.toScreen({30, 0}).toPoint());
    CHECK(!tool->area().isEmpty());
    tool->wholeImage();
    CHECK(tool->area().isEmpty());
}

TEST_CASE("Trace: where the box cuts through a shape, its edge isn't traced", "[trace]")
{
    Fixture f;
    const QImage picture = trace::decode(f.im());
    // Through the middle of the disc (centre (-10, 0) on the drawing): its right half, cut along x = -10.
    const QRect half = trace::areaOf(f.im(), picture, {-10, 10}, {-1, -10});
    const trace::Result r = trace::trace(f.im(), picture, half, trace::Options{});
    CHECK(r.lines == 0);  // (nothing along the cut)
    REQUIRE(r.outlines.size() == 1);
    CHECK(r.outlines[0].open);
    CHECK(r.arcs >= 1);
    for (const trace::Piece* a : ofKind(r, trace::Piece::Kind::Arc)) {
        CHECK(a->radius == Approx(6).margin(0.05));
    }
    CHECK(r.insides.empty());  // (nothing closed to fill)
    // Made: the arc(s), ending on points of their own at the cut, unfilled.
    REQUIRE(f.view.tryEdit("trace", [&](Editor& ed) { trace::add(ed, r, Qt::black, f.image, trace::Options{}); }));
    CHECK(f.doc.sketch().fills().empty());
}

TEST_CASE("Trace: an outline of one piece all the way round is made (an arc: its circle), not refused", "[trace]")
{
    // (Seen on a busy photo: one arc from its one joint back round to it, which can't be an arc.)
    Fixture f;
    trace::Result r;
    trace::Outline arc;
    trace::Piece p;
    p.kind = trace::Piece::Kind::Arc;
    p.center = {20, 20};
    p.radius = 3;
    p.points = {{23, 20}, {23, 20}};
    arc.pieces.push_back(p);
    r.outlines.push_back(arc);
    trace::Outline spline;
    trace::Piece q;
    q.kind = trace::Piece::Kind::Spline;
    q.points = {{30, 0}, {34, 2}, {32, 5}, {29, 3}, {30, 0}};
    spline.pieces.push_back(q);
    r.outlines.push_back(spline);
    trace::Outline line;  // (and a line from a point to itself: nothing)
    trace::Piece l;
    l.points = {{40, 0}, {40, 0}};
    line.pieces.push_back(l);
    r.outlines.push_back(line);
    auto linesNow = [&] {
        return std::ranges::count_if(f.doc.sketch().entities(), [](const auto& kv) { return kv.second.kind() == core::EntityKind::Line; });
    };
    const auto linesBefore = linesNow();
    REQUIRE(f.view.tryEdit("trace", [&](Editor& ed) { trace::add(ed, r, QColor(), f.image, trace::Options{}); }));
    const core::Sketch& s = f.doc.sketch();
    int circles = 0, closed = 0;
    for (const auto& [id, e] : s.entities()) {
        if (const auto* c = std::get_if<core::Circle>(&e.geom)) {
            ++circles;
            CHECK(c->radius == Approx(3));
        }
        else if (const auto* sp = std::get_if<core::Spline>(&e.geom)) {
            closed += sp->closed && sp->points.size() == 4;
        }
    }
    CHECK(circles == 1);
    CHECK(closed == 1);
    CHECK(linesNow() == linesBefore);
}

TEST_CASE("Trace Image tool: recorded as one s.trace(...); its sublayer's Info in the Browser says how", "[trace]")
{
    Fixture f;
    BrowserPanel browser(f.doc, f.view);
    f.view.setTool(ToolKind::Trace);
    auto* tool = dynamic_cast<TraceTool*>(f.view.tool());
    REQUIRE(tool != nullptr);
    const qsizetype before = f.doc.history().size();
    REQUIRE(tool->make());
    const QStringList added = f.doc.history().mid(before);
    REQUIRE(added.size() == 1);  // (not its points and lines)
    CHECK(added[0].startsWith("s.trace(i"));
    CHECK(added[0].contains("threshold=None"));  // (found, as it was)
    const Id traced = f.doc.sketch().activeSublayer();
    CHECK(!f.doc.sketch().sublayer(traced).info.empty());

    QStringList shown;
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        REQUIRE(dialog != nullptr);
        CHECK(dialog->objectName() == "sublayerInfo");
        for (QLabel* label : dialog->findChildren<QLabel*>()) {
            shown << label->text();
        }
        dialog->reject();
    });
    browser.showSublayerInfo(traced);
    CHECK(shown.contains("Trace Image"));
    CHECK(shown.contains("shapes.png"));
    CHECK(shown.contains("Dark parts"));
    CHECK(std::ranges::any_of(shown, [](const QString& t) { return t.startsWith("s.trace("); }));
    CHECK(std::ranges::any_of(shown, [](const QString& t) { return t.contains("2 circles"); }));
}

TEST_CASE("Trace: curves as tangent splines; a thin curved sliver isn't taken for a circle", "[trace]")
{
    QTemporaryDir dir;
    const core::Image rounded = drawn(dir, {300, 200}, [](QPainter& p) {
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        p.drawRoundedRect(QRectF(40, 40, 220, 120), 30, 30);
    });
    trace::Options o;
    o.splineCurves = true;
    const trace::Result r = trace::trace(rounded, trace::decode(rounded), {}, o);
    CHECK(r.lines == 4);
    CHECK(r.splines == 4);
    CHECK(r.arcs == 0);
    REQUIRE(r.outlines.size() == 1);
    const auto& pieces = r.outlines[0].pieces;
    for (size_t i = 0; i < pieces.size(); ++i) {
        const trace::Piece& p = pieces[i];
        if (p.kind != trace::Piece::Kind::Spline) {
            continue;
        }
        CHECK(p.control);
        // Each end leaves along the line it meets: its next control point on that line's way.
        const trace::Piece& before = pieces[(i + pieces.size() - 1) % pieces.size()];
        const trace::Piece& after = pieces[(i + 1) % pieces.size()];
        REQUIRE(before.kind == trace::Piece::Kind::Line);
        REQUIRE(after.kind == trace::Piece::Kind::Line);
        auto unit = [](Vec2 v) { const double l = std::hypot(v.x, v.y); return Vec2{v.x / l, v.y / l}; };
        const Vec2 lineIn = unit({before.points[1].x - before.points[0].x, before.points[1].y - before.points[0].y});
        const Vec2 leaves = unit({p.points[1].x - p.points[0].x, p.points[1].y - p.points[0].y});
        CHECK(lineIn.x * leaves.x + lineIn.y * leaves.y == Approx(1).margin(1e-9));
        const size_t n = p.points.size();
        const Vec2 lineOut = unit({after.points[1].x - after.points[0].x, after.points[1].y - after.points[0].y});
        const Vec2 arrives = unit({p.points[n - 1].x - p.points[n - 2].x, p.points[n - 1].y - p.points[n - 2].y});
        CHECK(lineOut.x * arrives.x + lineOut.y * arrives.y == Approx(1).margin(1e-9));
    }
    CHECK(r.worst < 1.5);

    // A thin crescent sliver (2 px across, curving round a large circle): no circle.
    const core::Image sliver = drawn(dir, {300, 300}, [](QPainter& p) {
        p.setPen(QPen(Qt::black, 2.5));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(10, 10, 280, 280), 30 * 16, 60 * 16);  // (a 60 degree arc of a 140 px radius)
    });
    const trace::Result s = trace::trace(sliver, trace::decode(sliver), {}, trace::Options{});
    CHECK(s.circles == 0);
    for (const trace::Piece* a : ofKind(s, trace::Piece::Kind::Arc)) {
        CHECK(a->radius < 16);  // (no arc round the far side of a big circle either: 14 mm is its own)
    }
}

TEST_CASE("Trace Image tool: a press on its panel starts no box; a drag whose release went elsewhere ends", "[trace]")
{
    Fixture f;
    f.view.setTool(ToolKind::Trace);
    auto* tool = dynamic_cast<TraceTool*>(f.view.tool());
    REQUIRE(tool != nullptr);
    REQUIRE(tool->panel() != nullptr);
    auto moveWithout = [&](QPointF at) {  // (a move with no button held)
        QMouseEvent move(QEvent::MouseMove, at, f.view.mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&f.view, &move);
    };
    // Pressed where the panel is (passed on to the canvas), then moved off it: no box follows.
    const QPoint onPanel = tool->panel()->geometry().center();
    QTest::mousePress(&f.view, Qt::LeftButton, {}, onPanel);
    moveWithout(f.view.toScreen({0, 0}));
    QTest::mouseRelease(&f.view, Qt::LeftButton, {}, f.view.toScreen({0, 0}).toPoint());
    CHECK(tool->area().isEmpty());

    // A box being dragged out whose release never came (the button let go over a menu): the next
    // move with no button held ends it, nothing changed; the next press starts afresh.
    const QPoint a = f.view.toScreen({-15, 10}).toPoint();
    QTest::mousePress(&f.view, Qt::LeftButton, {}, a);
    QTest::mouseMove(&f.view, f.view.toScreen({-5, 0}).toPoint());
    moveWithout(f.view.toScreen({5, -5}));
    CHECK(tool->area().isEmpty());
    CHECK(tool->grabAt(f.view.toScreen({5, -5})) == TraceTool::Grab::None);
}
