// Pages: drawings of their own in one document; undo across them; saved and opened.

#include "BrowserPanel.h"
#include "Document.h"
#include "PythonHost.h"
#include "SketchView.h"
#include "Snapshot.h"

#include <core/Builders.h>
#include <core/Parameters.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QCoreApplication>
#include <QListWidget>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>

using namespace core;
using Catch::Approx;

namespace
{
size_t lines(const Sketch& s)
{
    return static_cast<size_t>(std::ranges::count_if(s.entities(), [&](const auto& kv) {
        return kv.second.kind() == EntityKind::Line && !s.isReference(kv.first);
    }));
}
}  // namespace

TEST_CASE("Pages: undo goes back across them, showing the page the edit was on", "[pages]")
{
    Document doc;
    doc.modify("line", [](Sketch& s) { s.addLine(0, 0, 10, 0); });
    REQUIRE(doc.addPage("Two") == 1);
    CHECK(doc.pageCount() == 2);
    CHECK(doc.currentPage() == 1);
    CHECK(lines(doc.sketch()) == 0);
    doc.modify("lines", [](Sketch& s) {
        s.addLine(0, 0, 0, 10);
        s.addLine(0, 10, 5, 10);
    });
    REQUIRE(doc.showPage(0));  // (not an undo step)
    CHECK(lines(doc.sketch()) == 1);

    doc.undo();  // the two lines: on page Two, shown again
    CHECK(doc.currentPage() == 1);
    CHECK(lines(doc.sketch()) == 0);
    doc.undo();  // adding page Two
    CHECK(doc.pageCount() == 1);
    CHECK(lines(doc.sketch()) == 1);
    doc.redo();
    doc.redo();  // (back as it was before undoing: page 1 shown)
    CHECK(doc.pageCount() == 2);
    CHECK(doc.currentPage() == 0);
    CHECK(lines(doc.pageSketch(1)) == 2);
    REQUIRE(doc.showPage(1));

    // Deleting a page: undone, it's back.
    REQUIRE(doc.deletePage(1));
    CHECK(doc.pageCount() == 1);
    CHECK(lines(doc.sketch()) == 1);
    doc.undo();
    CHECK(doc.pageCount() == 2);
    CHECK(doc.pageName(1) == "Two");
    CHECK(!doc.deletePage(5));
}

TEST_CASE("Pages: a parameter renamed on one is renamed on all; undone, on all", "[pages]")
{
    Document doc;
    QString error;
    REQUIRE(doc.setParameter("w", "30", &error));
    REQUIRE(doc.addPage("Two") == 1);
    Id d = kNoId, line = kNoId;
    doc.modify("line", [&](Sketch& s) {
        line = s.addLine(0, 0, 10, 0);
        s.entity(s.line(line).p1).fixed = true;
        d = s.addConstraint(ConstraintType::Distance, {line}, 10.0);
    });
    REQUIRE(doc.setDimensionExpression(d, "w / 3", &error));
    REQUIRE(doc.showPage(0));
    REQUIRE(doc.renameParameter("w", "width", &error));
    CHECK(doc.pageSketch(1).constraint(d).expression == "width / 3");
    REQUIRE(doc.setParameter("width", "60", &error));
    const Sketch two = doc.pageSketch(1);
    const Line& l = two.line(line);
    CHECK(std::hypot(two.point(l.p2).x - two.point(l.p1).x, two.point(l.p2).y - two.point(l.p1).y) == Approx(20.0));
    doc.undo();  // width = 60
    doc.undo();  // the rename
    CHECK(doc.sketch().parameters().front().name == "w");
    CHECK(doc.pageSketch(1).constraint(d).expression == "w / 3");
}

TEST_CASE("Pages: saved and opened, with the one shown", "[pages]")
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("pages.setsq"));
    {
        Document doc;
        doc.modify("line", [](Sketch& s) { s.addLine(0, 0, 10, 0); });
        doc.addPage("Two");
        doc.modify("lines", [](Sketch& s) {
            s.addLine(0, 0, 0, 10);
            s.addLine(0, 10, 5, 10);
        });
        doc.addPage("Three");
        REQUIRE(doc.showPage(1));
        REQUIRE(doc.save(path));
        CHECK(!doc.isModified());
    }
    Document doc;
    REQUIRE(doc.open(path));
    CHECK(doc.pageCount() == 3);
    CHECK(doc.pageName(0) == "Page 1");
    CHECK(doc.pageName(2) == "Three");
    CHECK(doc.currentPage() == 1);
    CHECK(lines(doc.sketch()) == 2);
    CHECK(lines(doc.pageSketch(0)) == 1);
    CHECK(!doc.canUndo());
    // An older single page file is one page.
    const Sketch single = fromJson(toJson(doc.sketch()));
    CHECK(lines(single) == 2);
}


TEST_CASE("Pages in the browser: listed, shown by clicking, renamed, added and deleted", "[pages][ui]")
{
    Document doc;
    SketchView view(doc);
    BrowserPanel browser(doc, view);
    browser.resize(260, 500);
    browser.show();
    view.resize(800, 600);
    view.show();
    QListWidget* pages = browser.pagesList();
    REQUIRE(pages->count() == 1);
    CHECK(pages->item(0)->text() == "Page 1");
    auto* box = browser.findChild<QWidget*>("pagesBox");
    REQUIRE(box != nullptr);
    CHECK(box->isHidden());  // (one page: nothing to choose between)

    doc.modify("line", [](Sketch& s) { s.addLine(0, 0, 10, 0); });
    view.setSelection({doc.sketch().entities().rbegin()->first});
    browser.addPage();
    REQUIRE(pages->count() == 2);
    CHECK(!box->isHidden());
    QCoreApplication::processEvents();
    // (The layers' tree takes the height left over: the pages' list is only as tall as its pages.)
    auto* tree = browser.findChild<QWidget*>("browser");
    REQUIRE(tree != nullptr);
    CHECK(tree->height() > browser.height() / 2);
    CHECK(box->height() < browser.height() / 4);
    CHECK(doc.currentPage() == 1);
    CHECK(pages->currentRow() == 1);
    CHECK(view.selection().empty());  // (what was picked was on the other page)

    pages->setCurrentRow(0);  // clicked: shown
    CHECK(doc.currentPage() == 0);
    CHECK(lines(doc.sketch()) == 1);

    pages->item(1)->setText(QStringLiteral("Template"));  // (renamed in place)
    CHECK(doc.pageName(1) == "Template");
    QString warned;
    QTimer::singleShot(0, [&] {  // (the warning: read and closed)
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            warned = box->text();
            box->close();
        }
    });
    pages->item(1)->setText(QStringLiteral("page 1"));  // taken: refused, as it was
    CHECK(warned.contains("already"));
    CHECK(doc.pageName(1) == "Template");
    QCoreApplication::processEvents();

    browser.deletePage(1, false);
    CHECK(doc.pageCount() == 1);
    CHECK(pages->count() == 1);
    CHECK(box->isHidden());
    doc.undo();
    CHECK(pages->count() == 2);
    saveSnapshot(browser, "_browser");
}

TEST_CASE("Pages: the history has the page operations, and replayed it makes every page", "[pages]")
{
    Document doc;
    doc.edit("line", [](Editor& ed) { ed.line(ed.point(0, 0), ed.point(10, 0)); });
    REQUIRE(doc.addPage("Template") == 1);
    doc.edit("lines", [](Editor& ed) {
        ed.line(ed.point(0, 0), ed.point(0, 10));
        ed.line(ed.point(0, 10), ed.point(5, 10));
    });
    REQUIRE(doc.showPage(0));
    REQUIRE(doc.showPage(1));
    REQUIRE(doc.showPage(0));  // (a run of them: one line)
    doc.edit("line", [](Editor& ed) { ed.line(ed.point(20, 0), ed.point(30, 0)); });
    REQUIRE(doc.duplicatePage(1) == 2);
    REQUIRE(doc.renamePage(2, "Spare"));
    REQUIRE(doc.movePage(2, 0));
    REQUIRE(doc.addPage("Gone") >= 0);
    REQUIRE(doc.deletePage(doc.currentPage()));
    const QStringList history = doc.history();
    CHECK(history.count(QStringLiteral("doc.show_page(\"Page 1\")")) == 1);
    INFO(history.join('\n').toStdString());

    Document replay;
    script::setDocument(&replay);
    const script::RunResult r = script::runConsole(history.join('\n'));
    script::setDocument(nullptr);
    INFO(r.error.toStdString());
    REQUIRE(r.ok);
    REQUIRE(replay.pageCount() == doc.pageCount());
    for (int i = 0; i < doc.pageCount(); ++i) {
        CHECK(replay.pageName(i) == doc.pageName(i));
        CHECK(lines(replay.pageSketch(i)) == lines(doc.pageSketch(i)));
    }
    CHECK(replay.pageName(replay.currentPage()) == doc.pageName(doc.currentPage()));

    // Undone: the page operation comes off the history with it.
    const qsizetype before = doc.history().size();
    doc.undo();  // (adding and deleting "Gone": the delete)
    CHECK(doc.history().size() == before - 1);
}
