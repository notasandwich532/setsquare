// Trace Image: a picture traced (Potrace) into lines, arcs, circles and splines where they fit, of
// the pixels picked (dark, light, near a colour), in an area of it; the tool that does it.

#include "CommandPanel.h"
#include "Document.h"
#include "Images.h"
#include "SketchView.h"
#include "Trace.h"
#include "tools/TraceTool.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QComboBox>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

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
    CHECK(disc->radius == Approx(6).margin(0.1));
    CHECK(hole->center.x == Approx(8).margin(0.05));
    CHECK(hole->radius == Approx(3).margin(0.1));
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
        CHECK(a->radius == Approx(3).margin(0.15));  // (30 px at 0.1 mm)
        // Both ends on it exactly (made so: the ends are shared with the lines).
        for (Vec2 p : a->points) {
            CHECK(std::hypot(p.x - a->center.x, p.y - a->center.y) == Approx(a->radius).epsilon(1e-9));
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

TEST_CASE("Trace Image tool: the image's preview; a box for part of it; OK makes it, filled, in a new sublayer", "[trace]")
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
