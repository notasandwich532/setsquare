// Parts: File > Save Selection As writes what's selected as a drawing of its own, and File > Import
// brings a .setsq in (its dialog: what's in it; refused, saying why, if a parameter's name is taken).

#include "Document.h"
#include "ImportDialog.h"
#include "SketchView.h"

#include <core/Builders.h>
#include <core/Merge.h>
#include <core/Serialize.h>

#include <catch2/catch_test_macros.hpp>

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QTemporaryDir>

using namespace core;

TEST_CASE("Parts: a selection saved, then imported through the dialog's options", "[parts]")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("plate.setsq"));

    Document doc;
    build::Rectangle plate;
    doc.modify("plate", [&](Sketch& s) {
        s.setParameters({{"w", "30", 0, ""}});
        plate = build::rectangle(s, s.addPoint(0, 0), s.addPoint(30, 20));
        const Id wide = s.addConstraint(ConstraintType::HorizontalDistance, {plate.sides[0]}, 30);
        s.setConstraintExpression(wide, "w");
        s.addCircle(60, 10, 3);  // (not saved)
    });
    QString error;
    REQUIRE(doc.savePart(path, {plate.sides.begin(), plate.sides.end()}, {}, {}, &error));
    QFile file(path);
    REQUIRE(file.open(QIODevice::ReadOnly));
    const Sketch saved = fromJson(file.readAll().toStdString());
    CHECK(std::ranges::none_of(saved.entities(), [](const auto& kv) { return kv.second.kind() == EntityKind::Circle; }));
    CHECK(saved.parameters().size() == 1);

    // Into a drawing that has a w of its own: the dialog won't, and says why.
    {
        ImportDialog dialog(path, QStringLiteral("Sublayer 1"), false, &doc.sketch());
        CHECK_FALSE(dialog.readable());
        CHECK(dialog.error().contains(QStringLiteral("w")));
    }
    // Into one that hasn't: what's in it; new layers to start with; no SVG/DXF options.
    Document other;
    ImportDialog dialog(path, QStringLiteral("Sublayer 1"), false, &other.sketch());
    REQUIRE(dialog.readable());
    const QLabel* summary = dialog.findChild<QLabel*>(QStringLiteral("importSummary"));
    REQUIRE(summary);
    CHECK(summary->text().contains(QStringLiteral("4 curves")));
    CHECK(summary->text().contains(QStringLiteral("1 parameter")));
    CHECK(dialog.options().into == importer::Into::NewLayer);
    CHECK(dialog.findChild<QComboBox*>(QStringLiteral("importCurves"))->isHidden());
}
