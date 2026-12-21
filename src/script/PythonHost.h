#pragma once

#include <core/Sketch.h>

#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>
#include <set>
#include <vector>

class Document;

// The embedded Python interpreter (one per process) and the `setsquare` module it exposes.
//
// Python is bundled with the app: initialise() points the interpreter at the standard library
// copied next to the executable, in isolated mode, so whatever Python is installed on the
// machine (or its environment variables) never gets involved.
namespace script
{

// A field of a form a script asks to be filled in (setsquare.app.ask).
struct AskField
{
    enum class Kind
    {
        Number,  // a float: a number box (sums and parameters worked out)
        Whole,   // an int
        Check,   // a bool
        Text,    // a str
        Choice,  // one of `choices` (a str)
    };
    QString name;   // as the script named it
    QString label;  // as shown
    Kind kind = Kind::Number;
    QVariant value;  // what it starts as; what was entered when the form's accepted
    QStringList choices;
    QString expression;  // a Number's, given as a sum or using parameters (else empty)
};

// UI hooks for `setsquare.app`; absent when running headless.
struct UiHooks
{
    // A form: false if it was cancelled (else `fields` hold what was entered).
    std::function<bool(const QString& title, const QString& description, std::vector<AskField>& fields)> ask;
    // A script running a while (half a second on): called every tenth of a second or so from
    // inside it, between its lines, to show that it's running (`what`) and keep the window
    // responsive. False: stop it (Cancel); it stops at once, and what it did is undone. `idle`:
    // it's over (or waiting on a form).
    std::function<bool(const QString& what)> busy;
    std::function<void()> idle;
    std::function<void()> fit;
    std::function<std::set<core::Id>()> selection;
    std::function<void(const std::set<core::Id>&)> select;
    std::function<QString()> tool;
    std::function<bool(const QString&)> setTool;  // false if the name is unknown
    std::function<void(const QString&)> message;
    std::function<bool()> presentation;  // presentation view on?
    std::function<void(bool)> setPresentation;
};

// Starts the interpreter. pythonHome defaults to "<executable dir>/python". Returns false (with
// *error set) if the standard library can't be found.
bool initialise(QString* error = nullptr, const QString& pythonHome = {});
void shutdown();
bool isInitialised();

// The document scripts act on (setsquare.document(), `doc` / `s` in scripts and the console).
void setDocument(Document* document);
Document* document();
void setUiHooks(UiHooks hooks);  // empty hooks = headless

// Where print() and tracebacks go. Unset: the process's stdout/stderr.
void setOutput(std::function<void(const QString& text, bool isError)> sink);

struct RunResult
{
    bool ok = true;
    int exitCode = 0;  // from sys.exit(), or 1 after an uncaught exception
    QString error;     // traceback text when !ok
};

// Runs a .py file with `setsquare`, `doc`, `s` and `app` predefined, as one undo step.
RunResult runFile(const QString& path, const QStringList& argv = {});

// Runs a plugin (a script with a header: see the app's Plugins.h) as runFile does, keeping what it
// made, with its answers to app.ask, as a generated feature of the sketch (core::Generated), all
// one undo step. `replacing`: a feature to run again (its form starts from its answers; what it
// made is replaced, if it makes anything). `silent`: without the form, its answers as they were
// (sums and parameters worked out again).
struct PluginOptions
{
    core::Id replacing = core::kNoId;
    bool silent = false;
    // Recorded in the history as doc.run_plugin(...) (its own commands left out). Off: nothing
    // recorded (run again because a parameter changed: replaying that change does it again).
    bool record = true;
    std::vector<core::GeneratedInput> values;  // answers to use (over a replaced one's), by field name
};
RunResult runPlugin(const QString& path, const PluginOptions& options = {});

// Runs source code the same way (name is used in tracebacks).
RunResult runSource(const QString& source, const QString& name = QStringLiteral("<script>"));

// Interactive console input: an expression's value is printed, names like p12 / l7 / d20
// resolve to sketch items, and variables persist between calls. One undo step per call.
RunResult runConsole(const QString& source);

// Forget console variables (e.g. after opening another file).
void resetConsole();

}  // namespace script
