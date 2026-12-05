// Folders of layers: only to keep them tidy, but always of layers next to each other, whatever
// changes the order; stepping layers in and out of them, and folders past each other; saved and
// loaded; an imported drawing of more than one layer in a folder of its own.

#include <core/Merge.h>
#include <core/Serialize.h>

#include <catch2/catch_test_macros.hpp>

using namespace core;

namespace
{
// Layers A..E, top first.
struct Five
{
    Sketch s;
    Id a, b, c, d, e;
    Five()
    {
        s.renameLayer(s.layers().front().id, "E");
        e = s.layers().front().id;
        d = s.addLayer("D", "1");
        c = s.addLayer("C", "1");
        b = s.addLayer("B", "1");
        a = s.addLayer("A", "1");
    }
    std::string order() const
    {
        std::string out;
        Id folder = kNoId;
        for (const Layer& l : s.layers()) {
            if (l.folder != folder) {
                out += folder != kNoId ? "]" : "";
                out += l.folder != kNoId ? "[" : "";
                folder = l.folder;
            }
            out += l.name;
        }
        return out + (folder != kNoId ? "]" : "");
    }
};
}  // namespace

TEST_CASE("Folders: of layers next to each other, kept so whatever moves", "[folders]")
{
    Five f;
    CHECK(f.order() == "ABCDE");
    const Id folder = f.s.addFolder("Mid", {f.c, f.b});
    CHECK(f.order() == "A[BC]DE");
    CHECK(f.s.layersIn(folder) == std::vector<Id>{f.b, f.c});
    CHECK_THROWS_AS(f.s.addFolder("Apart", {f.a, f.e}), SketchError);  // (not next to each other)
    CHECK_THROWS_AS(f.s.addFolder("Again", {f.c, f.d}), SketchError);  // (C is in one already)

    // Moved into the middle of it (by index, as a script may): it joins.
    f.s.addFolder("Pair", {f.d, f.e});
    CHECK(f.order() == "A[BC][DE]");
    f.s.moveLayer(f.a, 1);
    CHECK(f.order() == "[BAC][DE]");
    // Moved away from it: it leaves.
    f.s.moveLayer(f.a, 3);  // (between D and E: inside the other folder)
    CHECK(f.order() == "[BC][DAE]");
    // To its end: still beside its folder, so still in it; out by saying so.
    f.s.moveLayer(f.a, 4);
    CHECK(f.order() == "[BC][DEA]");
    f.s.setLayerFolder(f.a, kNoId);
    CHECK(f.order() == "[BC][DE]A");
    // Away from it altogether (to the top): out of it.
    f.s.setLayerFolder(f.a, f.s.layer(f.d).folder);
    f.s.moveLayer(f.a, 0);
    CHECK(f.order() == "A[BC][DE]");
    f.s.moveLayer(f.a, 4);  // (in no folder, to the end: beside one, but not inside it)
    // A new layer goes on top, in no folder.
    const Id g = f.s.addLayer("G", "1");
    CHECK(f.order() == "G[BC][DE]A");
    f.s.setLayerFolder(f.a, kNoId);
    f.s.removeLayer(g);
    f.s.removeFolder(folder);  // (its layers stay, on their own)
    CHECK(f.order() == "BC[DE]A");
    CHECK(f.s.folders().size() == 1);
    f.s.setLayerFolder(f.d, kNoId);
    f.s.setLayerFolder(f.e, kNoId);
    CHECK(f.s.folders().empty());  // (none left in it: gone)
}

TEST_CASE("Folders: Move Up and Down step in and out of them; folders step past whole folders", "[folders]")
{
    Five f;
    const Id mid = f.s.addFolder("Mid", {f.b, f.c});
    CHECK(f.order() == "A[BC]DE");
    // D up: into the folder above it (at its end), then up through it.
    CHECK(f.s.stepLayer(f.d, -1));
    CHECK(f.order() == "A[BCD]E");
    CHECK(f.s.stepLayer(f.d, -1));
    CHECK(f.order() == "A[BDC]E");
    CHECK(f.s.stepLayer(f.d, -1));
    CHECK(f.s.stepLayer(f.d, -1));  // (at its top end: out of it, where it is)
    CHECK(f.order() == "AD[BC]E");
    CHECK(f.s.stepLayer(f.d, -1));
    CHECK(f.order() == "DA[BC]E");
    CHECK_FALSE(f.s.stepLayer(f.d, -1));  // (the top)

    // The folder: past A, then past the whole of another folder.
    f.s.addFolder("Last", {f.e});
    CHECK(f.order() == "DA[BC][E]");
    CHECK(f.s.stepFolder(mid, 1));
    CHECK(f.order() == "DA[E][BC]");
    CHECK_FALSE(f.s.stepFolder(mid, 1));
    CHECK(f.s.stepFolder(mid, -1));
    CHECK(f.s.stepFolder(mid, -1));
    CHECK(f.order() == "D[BC]A[E]");

    // Into a folder it's beside: where it is; from anywhere else, to just after its layers.
    f.s.setLayerFolder(f.d, mid);
    CHECK(f.order() == "[DBC]A[E]");
    f.s.setLayerFolder(f.a, mid);
    CHECK(f.order() == "[DBCA][E]");
    // Out of one: from its end, where it is; from the middle, to just after it.
    f.s.setLayerFolder(f.a, kNoId);
    CHECK(f.order() == "[DBC]A[E]");
    f.s.setLayerFolder(f.b, kNoId);
    CHECK(f.order() == "[DC]BA[E]");
}

TEST_CASE("Folders: saved and loaded; parts of drawings into folders of their own", "[folders]")
{
    Five f;
    f.s.addFolder("Mid", {f.b, f.c});
    const Sketch back = fromJson(toJson(f.s));
    REQUIRE(back.folders().size() == 1);
    CHECK(back.folders().front().name == "Mid");
    CHECK(back.layersIn(back.folders().front().id) == std::vector<Id>{f.b, f.c});

    // Something in each layer, so they come.
    Sketch part = f.s;
    for (const Layer& l : f.s.layers()) {
        part.setActiveLayer(l.id);
        part.addPoint(0, 0);
    }
    // Brought into another as new layers: all in one folder named for it (its own folder not kept:
    // folders don't hold folders).
    Sketch drawing;
    merge::Options o;
    o.name = "five";
    const merge::Report r = merge::insert(drawing, part, o);
    REQUIRE(r.folder != kNoId);
    CHECK(drawing.folders().size() == 1);
    CHECK(drawing.folder(r.folder).name == "five");
    CHECK(drawing.layersIn(r.folder) == r.layers);
    CHECK(drawing.layers().back().folder == kNoId);  // (the drawing's own)
    // Again: a folder named apart.
    Sketch more = drawing;
    part.setParameters({});
    const merge::Report again = merge::insert(more, part, o);
    CHECK(more.folder(again.folder).name == "five (2)");
    // One layer: no folder.
    Sketch single;
    const merge::Report one = merge::insert(single, merge::extract(part, {}, {}, {f.a}), o);
    CHECK(one.folder == kNoId);
    CHECK(single.folders().empty());

    // A folder's layers saved as a part: the folder comes with them.
    const Sketch saved = merge::extract(part, {}, {}, {f.b, f.c});
    REQUIRE(saved.folders().size() == 1);
    CHECK(saved.folders().front().name == "Mid");
}
