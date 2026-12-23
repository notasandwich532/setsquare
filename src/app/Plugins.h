#pragma once

#include <QString>

#include <vector>

// Plugins: Python scripts in the macros folder that say what they are in a header, a few comment
// lines at the top of the file, read without running it:
//
//     # name: Spur Gear
//     # description: An involute spur gear, from its module and teeth
//     # menu: Gears                (a submenu of Macros to list it in)
//     # version: 1.0
//     # icon: gear.svg             (next to it; else <file>.svg or <file>.png if there is one)
//     # toolbar: yes               (a button on the Plugins toolbar too)
//     # requires: 0.7              (the Setsquare it needs, or later: an older one won't install
//                                   or run it, and says so)
//
// A script without one is a plain macro, listed by its file's name. Either way it runs as one undo
// step, with `setsquare`, `doc`, `s` and `app` predefined (app.ask asks for its values).
namespace plugins
{

struct Plugin
{
    QString path;         // the .py file
    QString name;         // as listed
    QString description;  // (empty: none)
    QString menu;         // the submenu it's listed in (empty: Macros itself)
    QString version;
    QString icon;         // an image file (empty: none)
    QString needs;        // the Setsquare version it needs (its `requires`; empty: any)
    bool toolbar = false;
    bool hasHeader = false;  // (a plugin rather than a plain macro)
};

// A script's plugin header (a plain macro: its file's name, nothing else).
Plugin read(const QString& path);

// This Setsquare's version ("0.7.0").
QString appVersion();

// Whether this Setsquare is new enough for it (its `requires`); if not, *why says so.
bool fits(const Plugin& plugin, QString* why = nullptr);

// The plugins and macros in a folder (its .py files), by menu then name.
std::vector<Plugin> scan(const QString& folder);

// Copies a plugin into a folder (with its icon, if it has one next to it). Returns the new path,
// or empty with *error set (one that needs a newer Setsquare isn't). An existing one of the same
// file name is replaced.
QString install(const QString& path, const QString& folder, QString* error = nullptr);

}  // namespace plugins
