// Main window behaviour: the right-click recent-tools menu.

#include "Document.h"
#include "MainWindow.h"
#include "PythonHost.h"
#include "SketchView.h"
#include "ToolSearch.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QDir>
#include <QPainter>
#include <QLineEdit>
#include <QMenu>
#include <QTest>
#include <QToolBar>
#include <QToolButton>

TEST_CASE("Right-click shows the recently used tools", "[mainwindow][tools]")
{
    MainWindow window;
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);

    for (ToolKind kind : {ToolKind::Line, ToolKind::Circle, ToolKind::Rectangle, ToolKind::Line,
                          ToolKind::Trim, ToolKind::Fillet, ToolKind::Dimension, ToolKind::Select}) {
        view->setTool(kind);
    }
    QTest::mouseClick(view, Qt::RightButton, {}, view->rect().center());
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    REQUIRE(menu != nullptr);

    QStringList items;
    for (QAction* a : menu->actions()) {
        if (!a->isSeparator()) {
            items << a->text();
        }
    }
    // The five most recent, newest first, no repeats; then Select.
    REQUIRE(items.size() == 6);
    CHECK(items[0] == "Dimension");
    CHECK(items[1] == "Fillet");
    CHECK(items[2] == "Trim");
    CHECK(items[3] == "Line");
    CHECK(items[4].contains("Rectangle"));
    CHECK(items[5] == "Select");

    menu->actions().at(1)->trigger();  // pick Fillet
    menu->close();
    CHECK(view->toolKind() == ToolKind::Fillet);
}

TEST_CASE("S opens a search box that finds and runs tools", "[mainwindow][tools]")
{
    MainWindow window;
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));  // shortcuts only reach the active window
    view->setFocus();
    QTest::keyClick(view, Qt::Key_S);
    auto* search = window.findChild<ToolSearch*>("toolSearch");
    REQUIRE(search != nullptr);
    CHECK(search->isVisible());

    // Ranking: names starting with the query first.
    const auto trims = search->matches(QStringLiteral("trim"));
    REQUIRE(trims.size() >= 2);
    CHECK(trims[0]->name == "Trim");
    const auto pattern = search->matches(QStringLiteral("circ pat"));
    REQUIRE(!pattern.empty());
    CHECK(pattern[0]->name == "Circular Pattern");

    auto* input = search->findChild<QLineEdit*>("toolSearchInput");
    REQUIRE(input != nullptr);
    QTest::keyClicks(input, "rect pat");
    QTest::keyClick(input, Qt::Key_Return);
    CHECK(!search->isVisible());
    CHECK(view->toolKind() == ToolKind::RectangularPattern);
}

TEST_CASE("The modify tools share the drawing tools' row, a tool button's width along", "[mainwindow][tools]")
{
    MainWindow window;
    window.resize(1280, 800);  // (the opening size on a normal screen)
    window.show();
    QApplication::processEvents();
    auto* bar = window.findChild<QToolBar*>(QStringLiteral("SketchToolbar"));
    REQUIRE(bar != nullptr);
    CHECK(window.findChild<QToolBar*>(QStringLiteral("ModifyToolbar")) == nullptr);  // (one toolbar)
    auto* divider = bar->findChild<QWidget*>(QStringLiteral("ModifyDivider"));
    REQUIRE(divider != nullptr);
    const QWidget* line = bar->widgetForAction(bar->actions().at(1));  // (a plain tool button)
    CHECK(divider->width() == line->width());
    // Insert Image, Trace Image beside it; between that and Fillet, nothing else.
    const QWidget* image = nullptr;
    const QWidget* trace = nullptr;
    const QWidget* fillet = nullptr;
    for (QAction* a : bar->actions()) {
        if (a->text().contains(QStringLiteral("Insert Image"))) {
            image = bar->widgetForAction(a);
        }
        if (a->text() == QStringLiteral("Trace Image")) {
            trace = bar->widgetForAction(a);
        }
        if (a->text() == QStringLiteral("Fillet")) {
            fillet = bar->widgetForAction(a);
        }
    }
    REQUIRE(image != nullptr);
    REQUIRE(trace != nullptr);
    REQUIRE(fillet != nullptr);
    CHECK(divider->geometry().top() == image->geometry().top());
    CHECK(trace->geometry().left() - image->geometry().right() <= 10);
    CHECK(fillet->geometry().left() - trace->geometry().right() <= divider->width() + 10);
    const QWidget* last = bar->widgetForAction(bar->actions().back());  // (Divide)
    REQUIRE(last != nullptr);
    CHECK(last->isVisible());  // all of it shows at the opening size (not in the overflow)
}

TEST_CASE("Tool shortcuts: each key starts its tool, and no two things share one", "[mainwindow][tools]")
{
    MainWindow window;
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);
    window.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&window));  // shortcuts only reach the active window

    // No key on two actions (Qt would run neither).
    std::map<QString, QString> taken;
    for (QAction* a : window.findChildren<QAction*>()) {
        for (const QKeySequence& key : a->shortcuts()) {
            const QString k = key.toString();
            const auto it = taken.find(k);
            INFO(k.toStdString() << ": " << a->text().toStdString() << " and "
                                 << (it != taken.end() ? it->second.toStdString() : std::string()));
            CHECK((it == taken.end() || it->second == a->text()));  // (one action listing a key twice is fine)
            taken[k] = a->text();
        }
    }

    const std::pair<QKeySequence, ToolKind> keys[] = {
        {QKeySequence(Qt::Key_F), ToolKind::Fillet},
        {QKeySequence(Qt::SHIFT | Qt::Key_F), ToolKind::Fix},
        {QKeySequence(Qt::Key_M), ToolKind::Measure},
        {QKeySequence(Qt::Key_R), ToolKind::Rectangle},
        {QKeySequence(Qt::SHIFT | Qt::Key_R), ToolKind::RectangleCenter},
        {QKeySequence(Qt::ALT | Qt::Key_R), ToolKind::Rectangle3Point},
    };
    for (const auto& [key, kind] : keys) {
        INFO(key.toString().toStdString());
        view->setTool(ToolKind::Select);
        view->setFocus();
        QTest::keySequence(view, key);
        CHECK(view->toolKind() == kind);
    }
}

TEST_CASE("The sketch toolbar shows one icon per kind of tool, the rest in its menu", "[mainwindow][tools]")
{
    MainWindow window;
    window.show();
    auto* view = window.findChild<SketchView*>();
    auto* bar = window.findChild<QToolBar*>(QStringLiteral("SketchToolbar"));
    REQUIRE(bar != nullptr);
    CHECK(bar->toolButtonStyle() == Qt::ToolButtonIconOnly);
    for (QToolButton* b : bar->findChildren<QToolButton*>()) {
        if (b->defaultAction() || b->menu()) {
            INFO(b->text().toStdString());
            CHECK_FALSE(b->icon().isNull());
        }
    }

    auto* circles = bar->findChild<QToolButton*>(QStringLiteral("circleButton"));
    REQUIRE(circles != nullptr);
    REQUIRE(circles->menu() != nullptr);
    CHECK(circles->menu()->actions().size() == 5);
    for (QAction* a : circles->menu()->actions()) {
        CHECK_FALSE(a->icon().isNull());  // the variants have their icons in the menu
    }

    // Clicking it starts the centre circle; picking another circle keeps it lit, and the icon.
    const QImage before = circles->icon().pixmap(24).toImage();
    QTest::mouseClick(circles, Qt::LeftButton, {}, QPoint(6, circles->height() / 2));
    CHECK(view->toolKind() == ToolKind::Circle);
    CHECK(circles->isChecked());
    circles->menu()->actions().at(2)->trigger();  // 3-point
    CHECK(view->toolKind() == ToolKind::Circle3Point);
    CHECK(circles->isChecked());
    CHECK(circles->icon().pixmap(24).toImage() == before);
    view->setTool(ToolKind::Line);
    CHECK_FALSE(circles->isChecked());
    // Clicking it while its tool is on leaves it on.
    QTest::mouseClick(circles, Qt::LeftButton, {}, QPoint(6, circles->height() / 2));
    QTest::mouseClick(circles, Qt::LeftButton, {}, QPoint(6, circles->height() / 2));
    CHECK(view->toolKind() == ToolKind::Circle);
    CHECK(circles->isChecked());

    if (const QString dir = qEnvironmentVariable("SETSQUARE_SNAPSHOT_DIR"); !dir.isEmpty()) {
        circles->menu()->popup(circles->mapToGlobal(QPoint(0, circles->height())));
        QImage shot = window.grab().toImage();
        QPainter painter(&shot);
        painter.drawPixmap(circles->mapTo(&window, QPoint(0, circles->height())), circles->menu()->grab());
        painter.end();
        circles->menu()->close();
        CHECK(shot.save(QDir(dir).filePath(QStringLiteral("toolbar.png"))));
    }
}

TEST_CASE("A script's form (app.ask): its fields shown, what's typed comes back", "[mainwindow][plugins]")
{
    MainWindow window;
    window.show();
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        REQUIRE(dialog != nullptr);
        CHECK(dialog->windowTitle() == "Spur gear");
        auto* module = dialog->findChild<QDoubleSpinBox*>("module");
        auto* teeth = dialog->findChild<QSpinBox*>("teeth");
        auto* profile = dialog->findChild<QComboBox*>("profile");
        REQUIRE(module != nullptr);
        REQUIRE(teeth != nullptr);
        REQUIRE(profile != nullptr);
        module->setValue(1.5);
        teeth->setValue(24);
        profile->setCurrentText("stub");
        dialog->accept();
    });
    const script::RunResult r = script::runConsole(QStringLiteral(
        "v = app.ask('Spur gear', module=1.0, teeth=20, profile=['standard', 'stub'])\n"
        "assert v == {'module': 1.5, 'teeth': 24, 'profile': 'stub'}, v"));
    INFO(r.error.toStdString());
    CHECK(r.ok);
}

TEST_CASE("What a plugin made: right-click, Edit: its form again, from what it was made with; replaced", "[mainwindow][plugins]")
{
    QTemporaryDir dir;
    const QString plugin = dir.filePath("ring.py");
    {
        QFile f(plugin);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("# name: Ring\n"
                "v = app.ask('Ring', radius=5.0)\n"
                "if v is not None:\n"
                "    s.circle((0, 0), v['radius'])\n");
    }
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);
    script::PluginOptions o;
    o.silent = true;
    o.values = {{"radius", "8", ""}};
    REQUIRE(script::runPlugin(plugin, o).ok);
    const Document& doc = view->document();
    REQUIRE(doc.sketch().generated().size() == 1);
    view->fitAll();
    QCoreApplication::processEvents();

    double shown = 0.0;
    QTimer::singleShot(0, [&] {  // the menu: Edit
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        REQUIRE(menu != nullptr);
        CHECK(menu->actions().front()->text() == "Edit Ring...");
        QTimer::singleShot(0, [&] {  // its form: from 8; made 12
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            REQUIRE(dialog != nullptr);
            auto* radius = dialog->findChild<QDoubleSpinBox*>("radius");
            REQUIRE(radius != nullptr);
            shown = radius->value();
            radius->setValue(12);
            dialog->accept();
        });
        menu->setActiveAction(menu->actions().front());
        QTest::keyClick(menu, Qt::Key_Return);
    });
    const QPoint rim = view->toScreen({8, 0}).toPoint();
    CHECK(view->rect().contains(rim));
    CHECK(doc.sketch().generatedOf(view->pickAt(rim, false)) != core::kNoId);
    CHECK(view->selection().empty());
    QTest::mouseClick(view, Qt::RightButton, {}, rim);
    CHECK(shown == 8.0);
    std::vector<double> radii;
    for (const auto& [id, e] : doc.sketch().entities()) {
        if (e.kind() == core::EntityKind::Circle) {
            radii.push_back(doc.sketch().circle(id).radius);
        }
    }
    CHECK(radii == std::vector<double>{12.0});
    CHECK(doc.sketch().generated().size() == 1);
}

TEST_CASE("A plugin making many things: the window hears of it once, at the end", "[mainwindow][plugins]")
{
    QTemporaryDir dir;
    const QString plugin = dir.filePath("many.py");
    {
        QFile f(plugin);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("# name: Many\n"
                "for i in range(150):\n"
                "    a = s.line((i, 0), (i, 10))\n"
                "    s.arc((i, 20), (i + 0.4, 20), (i, 20.4))\n");
    }
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);
    const Document& doc = view->document();
    int changes = 0;
    QObject::connect(&doc, &Document::changed, [&] { ++changes; });
    QElapsedTimer took;
    took.start();
    REQUIRE(script::runPlugin(plugin).ok);
    const qint64 ms = took.elapsed();
    WARN("300 curves made by a plugin in the window: " << ms << " ms");
    CHECK(changes == 1);
    CHECK(doc.solveResult().dof == 150 * 4 + 150 * 6 - 150);  // (lines 4; arcs: 3 points, ends on its circle)
    CHECK(doc.sketch().generated().size() == 1);
}

TEST_CASE("A plugin taking a while: a notice with Cancel; cancelled, what it did is undone", "[mainwindow][plugins]")
{
    const bool byKey = GENERATE(false, true);
    QTemporaryDir dir;
    const QString plugin = dir.filePath("slow.py");
    {
        QFile f(plugin);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("# name: Slow Thing\n"
                "import time\n"
                "s.line((0, 0), (10, 0))\n"
                "end = time.time() + 10\n"
                "while time.time() < end:\n"
                "    pass\n"  // (plain Python: no API calls to notice it by)
                "s.line((0, 5), (10, 5))\n");
    }
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);
    const Document& doc = view->document();
    const bool couldUndo = doc.canUndo();
    auto* notice = window.findChild<QWidget*>("busyNotice");
    REQUIRE(notice != nullptr);
    bool shown = false;
    QString said;
    QTimer::singleShot(900, [&] {  // (fires inside the script: the notice keeps the window going)
        shown = notice->isVisible();
        said = notice->findChild<QLabel*>()->text();
        if (byKey) {
            QTest::keyClick(view, Qt::Key_Escape);  // (Esc, wherever it's pressed)
        }
        else {
            QTest::mouseClick(notice->findChild<QPushButton*>("busyCancel"), Qt::LeftButton);
        }
    });
    QElapsedTimer took;
    took.start();
    const script::RunResult r = script::runPlugin(plugin);
    CHECK(took.elapsed() < 5000);  // (stopped, not run its ten seconds)
    CHECK(shown);
    CHECK(said.contains("Slow Thing"));
    CHECK(!r.ok);
    CHECK(!notice->isVisible());
    int lines = 0;
    for (const auto& [id, e] : doc.sketch().entities()) {
        lines += e.kind() == core::EntityKind::Line && !doc.sketch().isReference(id);
    }
    CHECK(lines == 0);  // (the first line undone too; the axes aren't counted)
    CHECK(doc.sketch().generated().empty());
    CHECK(doc.canUndo() == couldUndo);  // (no step for it)
}

TEST_CASE("A quick plugin: no notice", "[mainwindow][plugins]")
{
    QTemporaryDir dir;
    const QString plugin = dir.filePath("quick.py");
    {
        QFile f(plugin);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("# name: Quick\ns.line((0, 0), (10, 0))\n");
    }
    MainWindow window;
    window.show();
    auto* notice = window.findChild<QWidget*>("busyNotice");
    REQUIRE(notice != nullptr);
    bool everShown = false;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, [&] { everShown = everShown || notice->isVisible(); });
    poll.start(10);
    REQUIRE(script::runPlugin(plugin).ok);
    QCoreApplication::processEvents();
    CHECK(!everShown);
    CHECK(!notice->isVisible());
}
TEST_CASE("Right-click on what's selected: Move To another layer's sublayer (ties dropped, its fill with it)", "[mainwindow][layers]")
{
    MainWindow window;
    window.resize(1000, 700);
    window.show();
    auto* view = window.findChild<SketchView*>();
    REQUIRE(view != nullptr);
    Document& doc = view->document();
    // Layer 1: a filled square, and a line tied to it by a dimension. Layer 2, with a sublayer of its own.
    core::Id side = core::kNoId, other = core::kNoId, layer1 = doc.sketch().activeLayer(), target = core::kNoId;
    std::vector<core::Id> square;
    REQUIRE(view->tryEdit("setup", [&](Editor& ed) {
        const core::Id a = ed.point(0, 0), b = ed.point(20, 0), c = ed.point(20, 20), d = ed.point(0, 20);
        square = {ed.line(a, b), ed.line(b, c), ed.line(c, d), ed.line(d, a)};
        side = square[0];
        other = ed.line(ed.point(40, 0), ed.point(60, 0));
        ed.constrain(core::ConstraintType::HorizontalDistance, {b, ed.sketch().line(other).p1}, 20.0);
    }));
    REQUIRE(view->tryEdit("fill", [&](Editor& ed) { ed.fill({10, 10}, core::Color{0x33, 0x66, 0x99, 255}); }));
    REQUIRE(view->tryEdit("layer", [&](Editor& ed) {
        ed.addLayer("Upper");
        target = ed.addSublayer("Parts");
    }));
    doc.setActiveLayer(layer1);
    view->fitAll();
    QCoreApplication::processEvents();

    // The square selected; right-click on one of its sides: Move To > Upper > Parts.
    view->setSelection({square.begin(), square.end()});
    QString said;
    QObject::connect(view, &SketchView::message, [&](const QString& m) { said = m; });
    QStringList listed;
    QTimer::singleShot(0, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        REQUIRE(menu != nullptr);
        CHECK(menu->objectName() == "selectionMenu");
        QMenu* to = menu->findChild<QMenu*>("moveToMenu");
        REQUIRE(to != nullptr);
        QMenu* upper = nullptr;
        for (QAction* a : to->actions()) {
            listed << a->text();
            if (a->text() == "Upper") {
                upper = a->menu();
            }
        }
        REQUIRE(upper != nullptr);
        for (QAction* a : upper->actions()) {
            if (a->text() == "Parts") {
                a->trigger();
            }
        }
        menu->close();
    });
    const QPoint on = view->toScreen({10, 0}).toPoint();
    REQUIRE(view->pickAt(on, false) == side);
    QTest::mouseClick(view, Qt::RightButton, {}, on);
    CHECK(listed.contains("Upper"));
    const core::Sketch& s = doc.sketch();
    for (core::Id l : square) {
        CHECK(s.sublayerOf(l) == target);
        CHECK(s.layerOf(s.line(l).p1) == s.layerOfSublayer(target));
    }
    CHECK(s.layerOf(other) == layer1);  // (not selected: stays)
    CHECK(std::ranges::none_of(s.constraints(), [](const auto& c) {
        return c.second.type == core::ConstraintType::HorizontalDistance;
    }));  // (it tied the square to what stayed)
    CHECK(said.contains("Upper"));
    CHECK(said.contains("1 constraint"));
    REQUIRE(s.fills().size() == 1);
    CHECK(s.fills().begin()->second.layer == s.layerOfSublayer(target));  // (its outline went: it went too)
    CHECK(view->selection().empty());

    // Within a layer: Move To > New Sublayer, then back.
    doc.setActiveLayer(layer1);
    view->setSelection({other});
    QTimer::singleShot(0, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        REQUIRE(menu != nullptr);
        QMenu* to = menu->findChild<QMenu*>("moveToMenu");
        REQUIRE(to != nullptr);
        for (QAction* a : to->actions()) {
            if (a->menu() && a->text() != "Upper") {  // (this layer's)
                for (QAction* b : a->menu()->actions()) {
                    if (b->text() == "New Sublayer") {
                        b->trigger();
                    }
                }
            }
        }
        menu->close();
    });
    QTest::mouseClick(view, Qt::RightButton, {}, view->toScreen({50, 0}).toPoint());
    const core::Id made = s.sublayerOf(other);
    CHECK(s.layerOfSublayer(made) == layer1);
    CHECK(s.sublayersOf(layer1).size() == 2);
    CHECK(s.activeSublayer() == made);  // (the new one: edited)
}
