# Pages: drawings of their own in one file, sharing parameters.
import os, re, tempfile

tmp = tempfile.gettempdir()
assert doc.pages == ["Page 1"] and doc.page == "Page 1"
s.parameter("w", 40)
a = s.rectangle((0, 0), (40, 20))
wa = s.distance(a[0], value=40)
wa.value = "w"

assert doc.add_page("Template") == "Template"
assert doc.pages == ["Page 1", "Template"] and doc.page == "Template"
assert len(s.lines) == 0                       # a drawing of its own
assert s.parameter("w") == 40                  # the parameters: shared
b = s.circle((0, 0), 5)
rb = s.radius(b, value=5)
rb.value = "w / 8"
assert abs(b.radius - 5) < 1e-9
s.parameter("hole", 2)
s.radius(s.circle((30, 0), 2), value=2).value = "hole"

s.parameter("w", 80)                           # here: the circle follows
assert abs(b.radius - 10) < 1e-9
doc.show_page("Page 1")                        # there: the rectangle did too
assert len(s.lines) == 4 and abs(a[0].length - 80) < 1e-9

# A parameter used on another page can't be deleted; one that would break a page can't be set.
s.parameter("spare", 1)
s.delete_parameter("spare")
try:
    s.delete_parameter("w")
    raise AssertionError("w is used")
except ValueError as e:
    assert "used" in str(e), e
try:
    s.parameter("hole", -1)                    # (a radius of -1 on Template; nothing here uses it)
    raise AssertionError("Template's radius would be negative")
except ValueError as e:
    assert "Template" in str(e), e
assert s.parameter("hole") == 2

# Renamed: everywhere.
s.rename_parameter("w", "width")
doc.show_page(1)
assert [c.expression for c in s.constraints if c.expression] == ["width / 8", "hole"]

# Pages: renamed, duplicated, moved, deleted.
doc.rename_page("Template", "Gasket")
assert doc.duplicate_page("Gasket") == "Gasket copy"
assert doc.pages == ["Page 1", "Gasket", "Gasket copy"]
doc.move_page("Gasket copy", 0)
assert doc.pages == ["Gasket copy", "Page 1", "Gasket"] and doc.page == "Gasket copy"
assert len(s.circles) == 2
doc.delete_page("Gasket copy")
assert doc.pages == ["Page 1", "Gasket"]
for bad in [lambda: doc.rename_page("Gasket", "page 1"), lambda: doc.show_page("Nope"),
            lambda: doc.add_page("GASKET")]:
    try:
        bad()
        raise AssertionError("should be refused")
    except ValueError:
        pass

# Saved and opened: every page, the one shown, the shared parameters.
doc.show_page("Gasket")
path = os.path.join(tmp, "setsquare_pages.setsq")
doc.save(path)
doc.new()
assert doc.pages == ["Page 1"]
doc.open(path)
assert doc.pages == ["Page 1", "Gasket"] and doc.page == "Gasket" and len(s.circles) == 2
s.parameter("width", 40)
doc.show_page("Page 1")
assert abs([l for l in s.lines][0].length - 40) < 1e-9 or abs(sorted(l.length for l in s.lines)[-1] - 40) < 1e-9

# The PDF: a page each.
pdf = os.path.join(tmp, "setsquare_pages.pdf")
doc.export_pdf(pdf)
pages = len(re.findall(rb"/Type\s*/Page[^s]", open(pdf, "rb").read()))
assert pages == 2, pages

# Another file's pages imported as new pages; its parameters join (the drawing's win by name).
doc.new()
s.parameter("width", 10)
s.parameter("own", 3)
c = s.circle((0, 0), 1)
s.radius(c, value=1).value = "own"
other = os.path.join(tmp, "setsquare_pages_part.setsq")
doc.save(other)
doc.open(path)
doc.import_pages(other)
assert doc.pages == ["Page 1", "Gasket", "setsquare_pages_part"] and doc.page == "setsquare_pages_part", doc.pages
assert s.parameter("width") == 80 and s.parameter("own") == 3   # (width: as that file was saved)
assert abs(s.circles[0].radius - 3) < 1e-9
for f in (path, pdf, other):
    os.remove(f)
print("ok")
