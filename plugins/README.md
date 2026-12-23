# Plugins

Python plugins for Setsquare, released as separate files beside `Setsquare.zip` on each release.
To install one: save its `.py` (and its `.svg` icon, in the same folder), then in Setsquare
choose **Macros > Install Plugin...** and pick the `.py`.

| Plugin | File | What it makes |
|---|---|---|
| Gear | `gear.py` | An involute spur gear, internal (ring) gear or rack, with clearance and backlash; its pitch circle (or line) as construction; one rigid piece. |
| QR Code | `qr_code.py` | A QR code of a link or any text, as filled outlines; placed in a selected square (at any angle) or between 2 selected corners. |

What a plugin makes is kept as a generated feature: right-click it to edit it (its form again,
from its answers) or make it plain. Edited, it stays where it was moved to.

## For whoever changes them

- Each has a header (see `src/app/Plugins.h`): its name, menu, version, and `requires`, the oldest
  Setsquare it works with. Raise `requires` when a plugin starts using something new in the app;
  an older Setsquare then won't install or run it, and says why.
- Don't rename a released plugin's file: a drawing remembers which file made each generated
  feature (by name), and a renamed one can no longer be edited from it.
- Each has its test, `tests/scripts/test_plugin_<file>.py`, run with the others (`ctest`).
- `cmake --build --preset windows-msvc --target package_app` puts them in
  `build/windows-msvc/package/plugins/`, ready to attach to the release.
