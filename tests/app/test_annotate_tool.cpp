// The Annotate tool: dimensions and notes made by clicking, edited from its panel, recoloured by
// the stroke brush; selected, dragged and deleted from the Select tool.

#include "ColorBar.h"
#include "CommandPanel.h"
#include "Document.h"
#include "NumberInput.h"
#include "SketchView.h"
#include "Snapshot.h"
#include "tools/AnnotateTool.h"

#include <core/Annotations.h>
#include <core/Builders.h>

#include <catch2/catch_test_macros.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QTest>

using namespace core;

namespace
{
struct Fixture
{
    Document doc;
    SketchView view{doc};
    ColorBar bar{view};
    build::Rectangle box;
    Id circle = kNoId;

    Fixture()
    {
        view.resize(900, 650);
        view.show();
        view.resetView();
        doc.modify("geometry", [&](Sketch& s) {
            box = build::rectangle(s, s.addPoint(10, 10), s.addPoint(40, 30));
            circle = s.addCircle(60, 20, 5);
        });
        SketchView::Paint paint = view.paint();
        paint.color1 = Color{0x11, 0x22, 0x33, 255};
        view.setPaint(paint);
        view.setTool(ToolKind::Annotate);
        // (The tool keeps its last settings between uses: start from the usual ones.)
        tool().setKind(AnnotateTool::Kind::Auto);
        input<QDoubleSpinBox>("annotateTextHeight")->setValue(3.5);
        input<QDoubleSpinBox>("annotateWidth")->setValue(0.25);
        input<QComboBox>("annotateTolerance")->setCurrentIndex(0);
    }
    ~Fixture() { saveSnapshot(view); }

    QPoint at(double x, double y) const { return view.toScreen({x, y}).toPoint(); }
    void click(double x, double y, Qt::KeyboardModifiers mods = {})
    {
        QTest::mouseMove(&view, at(x, y));
        QTest::mouseClick(&view, Qt::LeftButton, mods, at(x, y));
    }
    AnnotateTool& tool() const { return *view.annotateTool(); }
    template <typename T>
    T* input(const char* name) const
    {
        T* w = tool().panel()->findChild<T*>(QLatin1String(name));
        REQUIRE(w);
        return w;
    }
    const Sketch& sketch() const { return doc.sketch(); }
    const DrawnDimension& only() const
    {
        REQUIRE(sketch().drawnDimensions().size() == 1);
        return sketch().drawnDimensions().begin()->second;
    }
    std::string label(const DrawnDimension& d) const { return annotation::label(sketch(), d); }
    // Where its text is (to click it).
    Vec2 textAt(const DrawnDimension& d) const { return annotation::graphics(sketch(), d).text.at; }
};
}  // namespace

TEST_CASE("Annotate: pick, then place; uncoloured, with the panel's settings", "[annotate]")
{
    Fixture f;
    f.click(25, 10);  // the bottom side
    CHECK(f.sketch().drawnDimensions().empty());  // (not yet: where does it go?)
    f.click(25, 3);   // below it (clear of the x axis, which it would take as a second pick)
    const DrawnDimension& d = f.only();
    CHECK((d.kind == DrawnDimensionKind::Horizontal || d.kind == DrawnDimensionKind::Aligned));
    CHECK(f.label(d) == "30.00");
    CHECK_FALSE(d.hasColor);  // (none of its own, as a curve without a stroke: black when exported)
    CHECK(d.textHeight == 3.5);
    CHECK(f.tool().current() == d.id);  // (the panel now edits it)

    // The panel changes it: decimals, its text, sizes.
    f.input<QComboBox>("annotateDecimals")->setCurrentIndex(2);  // 1 place
    CHECK(f.label(f.only()) == "30.0");
    auto* text = f.input<QLineEdit>("annotateText");
    text->setFocus();
    QTest::keyClicks(text, "<> TYP");
    CHECK(f.label(f.only()) == "30.0 TYP");
    f.input<QDoubleSpinBox>("annotateTextHeight")->setValue(5);
    f.input<QDoubleSpinBox>("annotateWidth")->setValue(0.5);
    CHECK(f.only().textHeight == 5);
    CHECK(f.only().style.width == 0.5);

    // The drawing's decimals: for the ones that don't say.
    f.input<QComboBox>("annotateDecimals")->setCurrentIndex(0);
    f.input<QSpinBox>("annotateDrawingDecimals")->setValue(3);
    CHECK(f.sketch().dimensionDecimals() == 3);
    CHECK(f.label(f.only()) == "30.000 TYP");
}

TEST_CASE("Annotate: circles, kinds from the panel, leaders", "[annotate]")
{
    Fixture f;
    f.click(65, 20);  // the circle
    f.click(75, 30);
    CHECK(f.label(f.only()) == "\xC3\x98" "10.00");  // a diameter
    f.doc.undo();

    f.tool().setKind(AnnotateTool::Kind::Radius);
    f.click(65, 20);
    f.click(75, 30);
    CHECK(f.label(f.only()) == "R5.00");
    f.doc.undo();

    // An ordinate: x and y, from the origin; then from a point picked with the panel's Origin.
    f.tool().setKind(AnnotateTool::Kind::Ordinate);
    f.click(40, 30);  // a corner
    f.click(50, 45);
    CHECK(f.label(f.only()) == "X40.00  Y30.00");
    auto* origin = f.input<QPushButton>("annotateOrigin");
    CHECK(origin->isVisible());
    QTest::mouseClick(origin, Qt::LeftButton);
    f.click(10, 10);  // the opposite corner
    CHECK(f.label(f.only()) == "X30.00  Y20.00");  // (the one being edited follows)
    CHECK(f.tool().origin() != kNoId);
    QTest::mouseClick(f.input<QToolButton>("annotateOriginReset"), Qt::LeftButton);
    CHECK(f.label(f.only()) == "X40.00  Y30.00");
    f.doc.undo();
    f.doc.undo();
    f.doc.undo();
    CHECK(f.sketch().drawnDimensions().empty());

    // An angle, chosen in the panel: one line, then the other (the first isn't refused on its own).
    f.tool().setKind(AnnotateTool::Kind::Angle);
    f.click(25, 10);  // the bottom
    f.click(10, 20);  // the left side
    f.click(15, 15);  // inside the corner
    CHECK(f.only().kind == DrawnDimensionKind::Angle);
    CHECK(f.label(f.only()) == "90.00\xC2\xB0");
    f.doc.undo();

    // A leader: where it points, then where its note goes; then the note is typed.
    f.tool().setKind(AnnotateTool::Kind::Leader);
    f.click(10, 30);  // a corner
    f.click(0, 45);
    CHECK(f.only().kind == DrawnDimensionKind::Leader);
    CHECK(f.label(f.only()) == "Note");
    auto* text = f.input<QLineEdit>("annotateText");
    CHECK(text->hasFocus());
    QTest::keyClicks(text, "Polish this");
    CHECK(f.label(f.only()) == "Polish this");
    // (The typing is one undo step, and one recorded command.)
    const QStringList history = f.doc.history();
    CHECK(history.filter(QStringLiteral("edit_annotation")).size() == 1);
    f.doc.undo();
    CHECK(f.label(f.only()) == "Note");

    // What a kind can't measure isn't picked.
    f.doc.undo();
    f.tool().setKind(AnnotateTool::Kind::ArcLength);
    f.click(25, 10);  // a line: no
    f.click(25, 3);
    CHECK(f.sketch().drawnDimensions().empty());
}

TEST_CASE("Drawn dimensions: the stroke brush recolours them; Select picks, drags and deletes them", "[annotate]")
{
    Fixture f;
    f.click(25, 10);
    f.click(25, 3);
    const Id id = f.only().id;

    SketchView::Paint paint = f.view.paint();
    paint.color1 = Color{0xff, 0, 0, 255};
    paint.width = 0.7;
    f.view.setPaint(paint);
    f.view.setTool(ToolKind::StrokeBrush);
    const Vec2 t = f.textAt(f.only());
    CHECK_FALSE(f.only().hasColor);
    f.click(t.x, t.y + 1);
    CHECK(f.only().hasColor);
    CHECK(f.only().style.color == (Color{0xff, 0, 0, 255}));
    CHECK(f.only().style.width == 0.7);
    f.click(t.x, t.y + 1, Qt::ControlModifier);  // (Ctrl: its colour off again)
    CHECK_FALSE(f.only().hasColor);
    f.click(t.x, t.y + 1);

    f.view.setTool(ToolKind::Select);
    f.click(t.x, t.y + 1);
    CHECK(f.view.selection() == std::set<Id>{id});
    // Dragged: its label moves (what it measures doesn't).
    const Vec2 before = annotation::graphics(f.sketch(), f.only()).label;
    QTest::mousePress(&f.view, Qt::LeftButton, {}, f.at(t.x, t.y + 1));
    QTest::mouseMove(&f.view, f.at(t.x, t.y - 4));
    QTest::mouseMove(&f.view, f.at(t.x, t.y - 9));
    QTest::mouseRelease(&f.view, Qt::LeftButton, {}, f.at(t.x, t.y - 9));
    const Vec2 after = annotation::graphics(f.sketch(), f.only()).label;
    CHECK(after.y < before.y - 5);
    CHECK(f.label(f.only()) == "30.00");
    // Double-click: into the tool, editing it.
    const Vec2 t2 = f.textAt(f.only());
    QTest::mouseDClick(&f.view, Qt::LeftButton, {}, f.at(t2.x, t2.y + 1));
    REQUIRE(f.view.toolKind() == ToolKind::Annotate);
    CHECK(f.tool().current() == id);
    // Deleted.
    f.view.setTool(ToolKind::Select);
    f.view.setSelection({id});
    f.view.deleteSelection();
    CHECK(f.sketch().drawnDimensions().empty());
}

TEST_CASE("Annotate: centre marks, one a click, on circles; their size and centre lines in the panel", "[annotate]")
{
    Fixture f;
    f.tool().setKind(AnnotateTool::Kind::CenterMark);
    CHECK(f.input<QDoubleSpinBox>("annotateTextHeight")->value() == 2.5);  // (its size: its arms)
    CHECK_FALSE(f.input<QLineEdit>("annotateText")->isVisibleTo(f.tool().panel()));  // (no text)
    f.click(65, 20);  // the circle's right side: marked at once
    const DrawnDimension& d = f.only();
    CHECK(d.kind == DrawnDimensionKind::CenterMark);
    CHECK(d.refs == std::vector<Id>{f.circle});
    CHECK(d.textHeight == 2.5);
    CHECK(d.centerLines);
    CHECK_FALSE(d.hasColor);
    CHECK(annotation::graphics(f.sketch(), d).lines.size() == 8);
    saveSnapshot(f.view, QStringLiteral(" (centre mark)"));

    // The one just made is edited by the panel: no centre lines, bigger.
    QCheckBox* lines = f.input<QCheckBox>("annotateCenterLines");
    CHECK(lines->isVisibleTo(f.tool().panel()));
    lines->setChecked(false);
    f.input<QDoubleSpinBox>("annotateTextHeight")->setValue(3);
    CHECK_FALSE(f.only().centerLines);
    CHECK(f.only().textHeight == 3);
    CHECK(annotation::graphics(f.sketch(), f.only()).lines.size() == 4);

    // A line can't have one (nothing made); the box's corner point can.
    f.click(25, 10);
    CHECK(f.sketch().drawnDimensions().size() == 1);
    f.click(10, 10);
    CHECK(f.sketch().drawnDimensions().size() == 2);

    // Back to dimensions: the text height is theirs again.
    lines->setChecked(true);
    f.tool().setKind(AnnotateTool::Kind::Auto);
    f.tool().setCurrent(kNoId);
    CHECK(f.input<QDoubleSpinBox>("annotateTextHeight")->value() == 3.5);
    CHECK(f.input<QLineEdit>("annotateText")->isVisibleTo(f.tool().panel()));
}
TEST_CASE("Drawn dimensions: a stroke brush box takes them too (window: all inside; crossing: touched)", "[annotate]")
{
    Fixture f;
    f.click(25, 10);
    f.click(25, 3);  // a dimension under the box's bottom side
    REQUIRE_FALSE(f.only().hasColor);
    SketchView::Paint paint = f.view.paint();
    paint.color1 = Color{0, 0x80, 0, 255};
    paint.width = 0.5;
    f.view.setPaint(paint);
    f.view.setTool(ToolKind::StrokeBrush);
    auto drag = [&](Vec2 from, Vec2 to, Qt::KeyboardModifiers mods = {}) {
        QTest::mousePress(&f.view, Qt::LeftButton, mods, f.at(from.x, from.y));
        QTest::mouseMove(&f.view, f.at((from.x + to.x) / 2, (from.y + to.y) / 2));
        QTest::mouseMove(&f.view, f.at(to.x, to.y));
        QTest::mouseRelease(&f.view, Qt::LeftButton, mods, f.at(to.x, to.y));
    };

    // Window, left to right, round only the top of the box: neither the dimension nor its side.
    drag({0, 35}, {50, 12});
    CHECK_FALSE(f.only().hasColor);
    // Round all of it: the box's sides and the dimension, in one undo step.
    drag({0, 35}, {50, -10});
    CHECK(f.only().hasColor);
    CHECK(f.only().style.color == (Color{0, 0x80, 0, 255}));
    CHECK(f.only().style.width == 0.5);
    REQUIRE(f.sketch().stroke(f.box.sides[0]));
    f.doc.undo();
    CHECK_FALSE(f.only().hasColor);
    CHECK_FALSE(f.sketch().stroke(f.box.sides[0]));
    f.doc.redo();

    // Crossing (right to left) over just its middle, with Ctrl: its colour off.
    drag({27, 1}, {23, 5}, Qt::ControlModifier);
    CHECK_FALSE(f.only().hasColor);
}

TEST_CASE("Annotate: a tolerance (from a parameter) and a font, from the panel", "[annotate]")
{
    Fixture f;
    REQUIRE(f.doc.setParameter("tol", "0.05"));
    f.click(25, 10);
    f.click(25, 3);
    REQUIRE(f.tool().current() != kNoId);

    // Deviation: the panel's upper typed as a parameter, the lower as a number.
    f.input<QComboBox>("annotateTolerance")->setCurrentIndex(static_cast<int>(Tolerance::Deviation));
    CHECK(f.only().tolerance == Tolerance::Deviation);
    auto* upper = f.input<ExpressionSpinBox>("annotateUpper");
    upper->setFocus();
    upper->selectAll();
    QTest::keyClicks(upper, "tol * 2");
    QTest::keyClick(upper, Qt::Key_Tab);
    auto* lower = f.input<ExpressionSpinBox>("annotateLower");
    lower->setFocus();
    lower->selectAll();
    QTest::keyClicks(lower, "-0.02");
    QTest::keyClick(lower, Qt::Key_Tab);
    CHECK(f.only().settings.at("upper") == "tol * 2");
    CHECK(f.label(f.only()) == "30.00 +0.10/-0.02");
    // Stacked: drawn as pieces (the value, then the two lines over each other, smaller).
    const annotation::Graphics g = annotation::graphics(f.sketch(), f.only());
    REQUIRE(g.parts.size() == 3);
    CHECK(g.parts[0].text == "30.00");
    CHECK(g.parts[1].text == "+0.10");
    CHECK(g.parts[2].text == "-0.02");
    CHECK(g.parts[1].height < g.parts[0].height);
    CHECK(g.parts[1].at.x == g.parts[2].at.x);    // (one over the other)
    CHECK(g.parts[1].at.y > g.parts[2].at.y);
    CHECK(g.parts[1].at.x > g.parts[0].at.x);     // (after the value)

    // It follows the parameter.
    REQUIRE(f.doc.setParameter("tol", "0.1"));
    CHECK(f.label(f.only()) == "30.00 +0.20/-0.02");

    // Symmetric: one line; limits: in place of the value.
    f.input<QComboBox>("annotateTolerance")->setCurrentIndex(static_cast<int>(Tolerance::Symmetric));
    CHECK(f.label(f.only()) == "30.00 \xC2\xB1" "0.20");
    CHECK(annotation::graphics(f.sketch(), f.only()).parts.empty());
    f.input<QComboBox>("annotateTolerance")->setCurrentIndex(static_cast<int>(Tolerance::Limits));
    CHECK(f.label(f.only()) == "30.20/29.98");

    // The font.
    auto* fonts = f.input<QListWidget>("fonts");
    REQUIRE(fonts->count() > 1);
    QListWidgetItem* other = fonts->item(0)->text() == QString::fromStdString(f.only().font) ? fonts->item(1) : fonts->item(0);
    fonts->setCurrentItem(other);
    CHECK(f.only().font == other->text().toStdString());

    // Opened again: what the tolerance is worked out from.
    const Id id = f.only().id;
    f.tool().setCurrent(kNoId);
    f.tool().setCurrent(id);
    CHECK(f.input<ExpressionSpinBox>("annotateUpper")->expression() == "tol * 2");
    CHECK(f.input<QComboBox>("annotateTolerance")->currentIndex() == static_cast<int>(Tolerance::Limits));

    // (For the snapshot: deviation, on the canvas.)
    f.input<QComboBox>("annotateTolerance")->setCurrentIndex(static_cast<int>(Tolerance::Deviation));
    f.tool().panel()->hide();
    f.view.fitAll();
}