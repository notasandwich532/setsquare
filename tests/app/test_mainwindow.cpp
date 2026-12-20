// Main window behaviour: the right-click recent-tools menu.

#include "Document.h"
#include "MainWindow.h"
#include "PythonHost.h"
#include "SketchView.h"
#include "ToolSearch.h"

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCoreApplication>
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
    // Between Insert Image and Fillet, nothing else.
    const QWidget* image = nullptr;
    const QWidget* fillet = nullptr;
    for (QAction* a : bar->actions()) {
        if (a->text().contains(QStringLiteral("Insert Image"))) {
            image = bar->widgetForAction(a);
        }
        if (a->text() == QStringLiteral("Fillet")) {
            fillet = bar->widgetForAction(a);
        }
    }
    REQUIRE(image != nullptr);
    REQUIRE(fillet != nullptr);
    CHECK(divider->geometry().top() == image->geometry().top());
    CHECK(fillet->geometry().left() - image->geometry().right() <= divider->width() + 10);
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