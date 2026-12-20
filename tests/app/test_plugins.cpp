// Plugins: scripts that ask for values (app.ask), and the macros folder's plugins.

#include "Document.h"
#include "PythonHost.h"

#include <catch2/catch_test_macros.hpp>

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

    cancel = true;
    const script::RunResult c = script::runConsole(QStringLiteral(
        "assert app.ask('Spur gear', 'An involute gear', module=1.0) is None"));
    INFO(c.error.toStdString());
    CHECK(c.ok);
    script::setUiHooks({});
    script::setDocument(nullptr);
}
