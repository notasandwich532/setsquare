# Folders of layers from Python: made, renamed, stepped in and out of, shown and hidden together;
# imports of more than one layer in a folder of their own.
import os
import tempfile

s.rename_layer(s.layers[0], "C")
s.add_layer("B")
s.add_layer("A")
f = s.add_folder("Pair", ["A", "B"])
assert [l.name for l in f.layers] == ["A", "B"]
assert s.layers[0].folder == f and s.layers[2].folder is None
assert "s.add_folder(\"Pair\", [\"A\", \"B\"])" in doc.history[-1], doc.history[-1]

# C up: into the folder; again: up through it.
assert s.step_layer("C", -1)
assert [l.name for l in f.layers] == ["A", "B", "C"]
s.set_layer_folder("A", None)  # (from its end: where it is)
assert [l.name for l in s.layers] == ["A", "B", "C"] and s.layers[0].folder is None
try:
    s.add_folder("Apart", ["A", "C"])
    raise AssertionError("should have been refused")
except ValueError:
    pass

f.visible = False
assert not s.layers[1].visible and not s.layers[2].visible and s.layers[0].visible
f.visible = True
f.name = "Parts"
assert s.folders[0].name == "Parts"

# Saved and opened: still there.
folder = tempfile.mkdtemp()
path = os.path.join(folder, "folders.setsq")
for l in s.layers:
    s.layer = l
    s.point(0, 0)
doc.save(path)
doc.open(path)
assert [x.name for x in s.folders] == ["Parts"]

# Imported (three layers): in a folder of its own, named after the file.
doc.new()
s.import_file(path, into="new_layer")
assert [x.name for x in s.folders] == ["folders"], [x.name for x in s.folders]
assert len(s.folders[0].layers) == 3

s.delete_folder("folders")
assert s.folders == []
print("ok")