// Plugins: scripts that ask for values (app.ask), and the macros folder's plugins.

#include "Document.h"
#include "Plugins.h"
#include "PythonHost.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

using namespace core;

TEST_CASE("app.ask: a form's fields from their defaults; what's entered comes back; cancelled, None", "[plugins]")
{
    Document doc;
    script::setDocument(&doc);
    std::vector<script::AskField> seen;
    bool cancel = false;
    script::UiHooks hooks;
    hooks.ask = [&](const QString& title, const QString& description, std::vector<script::AskField>& fields) {
        CHECK(title == "Spur gear");
        CHECK(description == "An involute gear");
        seen = fields;
        if (cancel) {
            return false;
        }
        fields[0].value = 2.5;  // (as if typed in)
        fields[1].value = 30;
        fields[4].value = QStringLiteral("stub");
        return true;
    };
    script::setUiHooks(hooks);
    const script::RunResult r = script::runConsole(QStringLiteral(
        "v = app.ask('Spur gear', 'An involute gear', module=1.0, teeth=20, metric=True, name='G1', "
        "profile=['standard', 'stub'])\n"
        "assert v == {'module': 2.5, 'teeth': 30, 'metric': True, 'name': 'G1', 'profile': 'stub'}, v"));
    INFO(r.error.toStdString());
    CHECK(r.ok);
    REQUIRE(seen.size() == 5);
    CHECK(seen[0].kind == script::AskField::Kind::Number);
    CHECK(seen[0].label == "Module");
    CHECK(seen[1].kind == script::AskField::Kind::Whole);
    CHECK(seen[2].kind == script::AskField::Kind::Check);
    CHECK(seen[3].kind == script::AskField::Kind::Text);
    CHECK(seen[4].kind == script::AskField::Kind::Choice);
    CHECK(seen[4].choices == QStringList{"standard", "stub"});

    // Asked again: it starts from what was entered last.
    script::runConsole(QStringLiteral("app.ask('Spur gear', 'An involute gear', module=1.0, teeth=20, metric=True, "
                                      "name='G1', profile=['standard', 'stub'])"));
    CHECK(seen[0].value.toDouble() == 2.5);
    CHECK(seen[4].value.toString() == "stub");

    // ...except the fields named fresh (defaults worked out just now: from the selection, say).
    const script::RunResult f = script::runConsole(QStringLiteral(
        "v = app.ask('Spur gear', 'An involute gear', module=7.5, teeth=20, metric=True, name='G1', "
        "profile=['standard', 'stub'], fresh=['module'])\n"
        "assert 'fresh' not in v, v"));
    INFO(f.error.toStdString());
    CHECK(f.ok);
    REQUIRE(seen.size() == 5);  // (fresh isn't a field)
    CHECK(seen[0].value.toDouble() == 7.5);
    CHECK(seen[1].value.toInt() == 30);  // (the rest as last time)

    cancel = true;
    const script::RunResult c = script::runConsole(QStringLiteral(
        "assert app.ask('Spur gear', 'An involute gear', module=1.0) is None"));
    INFO(c.error.toStdString());
    CHECK(c.ok);
    script::setUiHooks({});
    script::setDocument(nullptr);
}


TEST_CASE("Plugins: a header says what a script is; scanned by menu and name; installed with its icon", "[plugins]")
{
    QTemporaryDir from, into;
    auto write = [](const QString& path, const QByteArray& text) {
        QFile f(path);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(text);
    };
    write(from.filePath("gear.py"), "#!/usr/bin/env python\n"
                                    "# name: Spur Gear\n"
                                    "# description: An involute spur gear\n"
                                    "#   menu : Gears\n"
                                    "# version: 1.2\n"
                                    "# toolbar: yes\n"
                                    "\n"
                                    "v = app.ask('Spur gear', teeth=20)\n"
                                    "# name: not this (after the code)\n");
    write(from.filePath("gear.svg"), "<svg xmlns='http://www.w3.org/2000/svg'/>");
    write(from.filePath("plain.py"), "s.line((0, 0), (1, 1))\n");
    write(from.filePath("cam.py"), "# name: Disc Cam\n# menu: gears\n");

    const plugins::Plugin gear = plugins::read(from.filePath("gear.py"));
    CHECK(gear.hasHeader);
    CHECK(gear.name == "Spur Gear");
    CHECK(gear.description == "An involute spur gear");
    CHECK(gear.menu == "Gears");
    CHECK(gear.version == "1.2");
    CHECK(gear.toolbar);
    CHECK(QFileInfo(gear.icon).fileName() == "gear.svg");  // (beside it, by its name)
    const plugins::Plugin plain = plugins::read(from.filePath("plain.py"));
    CHECK(!plain.hasHeader);
    CHECK(plain.name == "plain");

    // By menu (none first), then name.
    const std::vector<plugins::Plugin> all = plugins::scan(from.path());
    REQUIRE(all.size() == 3);
    CHECK(all[0].name == "plain");
    CHECK(all[1].name == "Disc Cam");
    CHECK(all[2].name == "Spur Gear");

    QString error;
    const QString installed = plugins::install(from.filePath("gear.py"), into.path(), &error);
    REQUIRE(!installed.isEmpty());
    CHECK(QFileInfo::exists(into.filePath("gear.py")));
    CHECK(QFileInfo::exists(into.filePath("gear.svg")));
    CHECK(plugins::scan(into.path()).front().name == "Spur Gear");
    CHECK(plugins::install(from.filePath("gear.svg"), into.path(), &error).isEmpty());
    CHECK(error.contains(".py"));
}

TEST_CASE("Plugins: one that needs a newer Setsquare isn't installed or run, and says so", "[plugins]")
{
    QTemporaryDir from, into;
    auto write = [](const QString& path, const QByteArray& text) {
        QFile f(path);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(text);
    };
    write(from.filePath("future.py"), "# name: Future\n# requires: 99.1\ns.point(1, 2)\n");
    write(from.filePath("old.py"), "# name: Old\n# requires: 0.1\ns.point(1, 2)\n");
    write(from.filePath("odd.py"), "# name: Odd\n# requires: soon\ns.point(1, 2)\n");

    const plugins::Plugin future = plugins::read(from.filePath("future.py"));
    CHECK(future.needs == "99.1");
    QString why;
    CHECK(!plugins::fits(future, &why));
    CHECK(why.contains("99.1"));
    CHECK(why.contains(plugins::appVersion()));
    CHECK(plugins::fits(plugins::read(from.filePath("old.py"))));
    CHECK(plugins::fits(plugins::read(from.filePath("odd.py"))));  // (unreadable: not held against it)
    CHECK(!plugins::appVersion().isEmpty());

    QString error;
    CHECK(plugins::install(from.filePath("future.py"), into.path(), &error).isEmpty());
    CHECK(error.contains("needs Setsquare 99.1"));
    CHECK(!QFileInfo::exists(into.filePath("future.py")));
    CHECK(!plugins::install(from.filePath("old.py"), into.path(), &error).isEmpty());

    Document doc;
    script::setDocument(&doc);
    const auto points = [&] { return doc.sketch().entities().size(); };
    const size_t before = points();
    const script::RunResult r = script::runPlugin(from.filePath("future.py"), {});
    CHECK(!r.ok);
    CHECK(r.error.contains("needs Setsquare"));
    CHECK(points() == before);  // (not run)
    CHECK(script::runPlugin(from.filePath("old.py"), {}).ok);
    CHECK(points() == before + 1);
    script::setDocument(nullptr);
}