# Potrace (vendored)

Bitmap tracing: a black-and-white bitmap to smooth outlines (straight corners and cubic Bezier
curves). Setsquare uses its library (not its program) for **Trace Image** (src/app/Trace.cpp).

- Source: https://potrace.sourceforge.net/, release 1.16 (`potrace-1.16.tar.gz`,
  SHA-256 `be8248a17dedd6ccbaab2fcc45835bb0502d062e40fbded3bc56028ce5eb7acc`; fetched as Debian's
  unmodified `potrace_1.16.orig.tar.gz`)
- Author: Peter Selinger
- License: GPL-2.0-or-later (see `LICENSE`; the README of the release: "either version 2 of the
  License, or (at your option) any later version")

Only the library's files are here (`src/`: `potracelib`, `curve`, `trace`, `decompose` and the
headers they use); the program, its backends and bitmap I/O aren't.

## Local modifications

None. There's no `config.h`: the sources include it only when `HAVE_CONFIG_H` is defined.
CMakeLists.txt gives what its configure script would: `VERSION` and `HAVE_INTTYPES_H`.

To update: copy the new release's files of the same names over `potrace/`, rebuild.
