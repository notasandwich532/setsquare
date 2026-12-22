#include "Document.h"

#include "TextShapes.h"

#include <core/Annotations.h>
#include <core/Dimensions.h>
#include <core/Features.h>
#include <core/Groups.h>
#include <core/Parameters.h>
#include <core/Expression.h>
#include <core/Regions.h>
#include <core/Merge.h>
#include <core/Serialize.h>

#include <QDir>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <QFile>
#include <QFontDatabase>
#include <QImageWriter>
#include <QFileInfo>
#include <QPageLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSvgRenderer>

namespace
{
constexpr size_t kMaxUndo = 200;

// A Python string literal for a file path.
QString pyString(const QString& s)
{
    QString escaped = QDir::fromNativeSeparators(s);
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString errorText(const core::SketchError& e)
{
    return QString::fromStdString(e.what());
}
}  // namespace

Document::Document(QObject* parent)
    : QObject(parent)
{
    m_pages = {StoredPage{tr("Page 1")}};
    m_sketch.ensureOrigin();
    resolve();
}

Document::~Document() = default;

// ---------------------------------------------------------------------------------------------
// Edits
// ---------------------------------------------------------------------------------------------

void Document::modify(const QString& /*label*/, const std::function<void(core::Sketch&)>& fn)
{
    core::Sketch working = m_sketch;
    fn(working);  // may throw; m_sketch is untouched in that case
    const core::Sketch before = m_sketch;
    commit(std::move(working));
    resolve(&before);
    notifyChanged();
}

void Document::edit(const QString& /*label*/, const std::function<void(Editor&)>& fn)
{
    core::Sketch working = m_sketch;
    QStringList python;
    Editor editor(working, &python);
    try {
        fn(editor);  // may throw; m_sketch is untouched in that case
    }
    catch (...) {
        m_nextMergeKey.clear();  // (it was for this edit)
        throw;
    }
    const core::Sketch before = m_sketch;
    commit(std::move(working));
    resolve(&before);
    notifyChanged();
    record(python.join(QLatin1Char('\n')));
}

core::Id Document::addConstraint(core::ConstraintType type, std::vector<core::Id> refs, double value,
                                 QString* error, double labelX, double labelY, std::uint8_t flip)
{
    core::Sketch working = m_sketch;
    core::Id id = core::kNoId;
    const std::vector<core::Id> asked = refs;
    try {
        id = working.addConstraint(type, std::move(refs), value);
        if (labelX != 0.0 || labelY != 0.0) {
            working.setConstraintLabel(id, labelX, labelY);
        }
        if (flip != 0) {
            working.setConstraintFlip(id, flip);
        }
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = errorText(e);
        }
        return core::kNoId;
    }
    core::placeForDimension(working, id);
    const core::Sketch unsolved = working;
    if (!commitChecked(std::move(working), error)) {
        if (type == core::ConstraintType::Midpoint) {
            return midpointOnLine(asked, error);
        }
        if (type == core::ConstraintType::Collinear) {
            return collinearByPoint(asked, error);
        }
        if (core::isDimension(type)) {
            // Over-constraining as a driving one: driven, measuring what's there.
            core::Sketch driven = unsolved;
            driven.setConstraintDriven(id, true);
            QString unused;
            if (commitChecked(std::move(driven), &unused)) {
                if (error) {
                    *error = tr("Added as a driven dimension, in brackets: it measures, holding nothing. (As a "
                                "driving one: %1)")
                                 .arg(error->isEmpty() ? tr("it would over-constrain the sketch") : *error);
                }
                record(Editor::constraintCall(m_sketch, id));
                record(QStringLiteral("%1.driven = True").arg(Editor::name(m_sketch, id)));
                return id;
            }
        }
        return core::kNoId;
    }
    record(Editor::constraintCall(m_sketch, id));
    return id;
}

core::Id Document::collinearByPoint(const std::vector<core::Id>& refs, QString* error)
{
    // Two lines already kept parallel (both horizontal, say: a rectangle's side and a text box's)
    // would have that said twice by collinear. Then an end of one kept on the other is enough to
    // put them in line; check they do end up so.
    if (refs.size() != 2 || m_sketch.entity(refs[0]).kind() != core::EntityKind::Line
        || m_sketch.entity(refs[1]).kind() != core::EntityKind::Line) {
        return core::kNoId;
    }
    for (int k = 0; k < 4; ++k) {
        const core::Id line = refs[k / 2], other = refs[1 - k / 2];
        const core::Id end = k % 2 == 0 ? m_sketch.line(line).p1 : m_sketch.line(line).p2;
        core::Sketch probe = m_sketch;
        core::Id id = core::kNoId;
        try {
            id = probe.addConstraint(core::ConstraintType::Coincident, {end, other});
        }
        catch (const core::SketchError&) {
            continue;
        }
        core::Sketch solved = probe;
        if (!core::solve(solved).ok) {
            continue;
        }
        auto off = [&](core::Id p) {  // from the other line, carried on
            const core::Line& l = solved.line(other);
            const core::Point& a = solved.point(l.p1);
            const core::Point& b = solved.point(l.p2);
            const core::Point& q = solved.point(p);
            const double len = std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-12);
            return std::abs((b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x)) / len;
        };
        const core::Line& mine = solved.line(line);
        if (off(mine.p1) > 1e-6 || off(mine.p2) > 1e-6) {
            continue;  // not in line after all
        }
        QString unused;
        if (!commitChecked(std::move(probe), &unused)) {
            continue;
        }
        if (error) {
            error->clear();
        }
        record(Editor::constraintCall(m_sketch, id));
        return id;
    }
    return core::kNoId;  // (the original refusal stands)
}

core::Id Document::midpointOnLine(const std::vector<core::Id>& refs, QString* error)
{
    // Other constraints may already put the point halfway along the line (a symmetric shape,
    // say), so a midpoint would say that twice. Then keeping the point on the line is enough;
    // check it does end up at the middle.
    core::Sketch probe = m_sketch;
    core::Id id = core::kNoId;
    try {
        std::vector<core::Id> ordered = refs;
        if (probe.entity(ordered[0]).kind() != core::EntityKind::Point) {
            std::swap(ordered[0], ordered[1]);
        }
        id = probe.addConstraint(core::ConstraintType::Coincident, ordered);
    }
    catch (const core::SketchError&) {
        return core::kNoId;
    }
    core::Sketch solved = probe;
    if (!core::solve(solved).ok) {
        return core::kNoId;
    }
    const core::Constraint& c = solved.constraint(id);
    const core::Line& l = solved.line(c.refs[1]);
    const core::Point& p = solved.point(c.refs[0]);
    const core::Point& a = solved.point(l.p1);
    const core::Point& b = solved.point(l.p2);
    const double len = std::hypot(b.x - a.x, b.y - a.y);
    if (std::hypot(p.x - (a.x + b.x) / 2, p.y - (a.y + b.y) / 2) > 1e-6 * std::max(1.0, len)) {
        return core::kNoId;  // not at the middle: the original refusal stands
    }
    QString unused;
    if (!commitChecked(std::move(probe), &unused)) {
        return core::kNoId;
    }
    if (error) {
        error->clear();
    }
    record(Editor::constraintCall(m_sketch, id));
    return id;
}

core::Id Document::addGroup(const std::vector<core::Id>& items, QString* error)
{
    // (named as they are now: a group among them is taken into the new one)
    QStringList names;
    for (core::Id item : items) {
        const bool group = m_sketch.hasConstraint(item) && m_sketch.constraint(item).type == core::ConstraintType::Group;
        if ((m_sketch.hasEntity(item) && !m_sketch.isReference(item)) || group) {
            names << Editor::name(m_sketch, item);
        }
    }
    core::Sketch working = m_sketch;
    core::Id id = core::kNoId;
    try {
        id = core::group::create(working, items);
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = errorText(e);
        }
        return core::kNoId;
    }
    if (!commitChecked(std::move(working), error, {}, {id})) {
        return core::kNoId;
    }
    record(QStringLiteral("%1 = s.group([%2])").arg(Editor::name(m_sketch, id), names.join(QStringLiteral(", "))));
    return id;
}

bool Document::setFixed(const std::vector<core::Id>& ids, bool fixed, QString* error)
{
    core::Sketch working = m_sketch;
    QStringList python;
    try {
        Editor ed(working, &python);
        for (core::Id id : ids) {
            if (!working.isReference(id)) {
                ed.setFixed(id, fixed);
            }
        }
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = errorText(e);
        }
        return false;
    }
    if (!commitChecked(std::move(working), error, {}, ids, true)) {
        return false;
    }
    record(python.join(QLatin1Char('\n')));
    return true;
}

bool Document::setDimensionValue(core::Id dimension, double value, QString* error)
{
    if (m_sketch.hasConstraint(dimension) && m_sketch.constraint(dimension).driven) {
        if (error) {
            *error = tr("It's a driven dimension: it measures, so it can't be set (make it driving first)");
        }
        return false;
    }
    if (core::group::holder(m_sketch, dimension) != core::kNoId) {
        if (error) {
            *error = tr("It's inside a group, which holds its size: ungroup it (delete the group) to change it");
        }
        return false;
    }
    core::Sketch working = m_sketch;
    std::vector<core::Id> hold;
    try {
        working.setConstraintExpression(dimension, {});  // (a value now, not worked out)
        auto settings = working.constraint(dimension).settings;  // (likewise a pattern's or offset's value)
        for (const char* key : {"spacing", "angle", "distance"}) {
            settings.erase(key);
        }
        working.setConstraintSettings(dimension, settings);
        working.setConstraintValue(dimension, value);
        const core::Constraint& c = working.constraint(dimension);
        if (core::isFeature(c.type)) {
            hold = core::feature::sourcePoints(working, c);
            if (c.type != core::ConstraintType::Offset) {
                core::feature::placeCopies(working, dimension);
            }
        }
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = errorText(e);
        }
        return false;
    }
    if (!commitChecked(std::move(working), error, hold, {dimension})) {
        return false;
    }
    record(QStringLiteral("%1.value = %2").arg(Editor::name(m_sketch, dimension), Editor::number(value)));
    return true;
}

bool Document::setDimensionExpression(core::Id dimension, const QString& expression, QString* error)
{
    const std::string text = expression.trimmed().toStdString();
    bool plain = false;
    expression.trimmed().toDouble(&plain);
    if (plain || text.empty()) {
        // (Just a number: a plain value.)
        double value = 0.0;
        std::string why;
        if (!core::tryEvaluate(text, value, &why)) {
            if (error) {
                *error = QString::fromStdString(why);
            }
            return false;
        }
        return setDimensionValue(dimension, value, error);
    }
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (!m_sketch.hasConstraint(dimension) || !core::hasValue(m_sketch.constraint(dimension).type)) {
        return fail(tr("That isn't a dimension"));
    }
    if (m_sketch.constraint(dimension).driven) {
        return fail(tr("It's a driven dimension: it measures, so it can't be set (make it driving first)"));
    }
    // A pattern's or offset's value (its spacing, total angle or distance): that setting.
    const char* setting = nullptr;
    switch (m_sketch.constraint(dimension).type) {
        case core::ConstraintType::LinearPattern: setting = "spacing"; break;
        case core::ConstraintType::CircularPattern: setting = "angle"; break;
        case core::ConstraintType::Offset: setting = "distance"; break;
        default: break;
    }
    if (core::isFeature(m_sketch.constraint(dimension).type) && !setting) {
        if (core::namesIn(text).empty()) {
            double value = 0.0;
            std::string why;
            if (!core::tryEvaluate(text, value, &why)) {
                return fail(QString::fromStdString(why));
            }
            return setDimensionValue(dimension, value, error);  // (a divide's count: worked out)
        }
        return fail(tr("A divide's settings can't use parameters"));
    }
    if (core::group::holder(m_sketch, dimension) != core::kNoId) {
        return fail(tr("It's inside a group, which holds its size: ungroup it (delete the group) to change it"));
    }
    core::Sketch working = m_sketch;
    try {
        if (setting) {
            auto settings = working.constraint(dimension).settings;
            settings[setting] = text;
            working.setConstraintSettings(dimension, settings);
        }
        else {
            working.setConstraintExpression(dimension, text);
        }
        core::parameters::update(working);
    }
    catch (const core::SketchError& e) {
        return fail(errorText(e));
    }
    if (!commitChecked(std::move(working), error, {}, {dimension})) {
        return false;
    }
    record(QStringLiteral("%1.value = %2").arg(Editor::name(m_sketch, dimension), pyString(QString::fromStdString(text))));
    return true;
}

bool Document::setDimensionDriven(core::Id dimension, bool driven, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (!m_sketch.hasConstraint(dimension) || !core::isDimension(m_sketch.constraint(dimension).type)) {
        return fail(tr("That isn't a dimension"));
    }
    if (m_sketch.constraint(dimension).driven == driven) {
        return true;
    }
    core::Sketch working = m_sketch;
    try {
        if (!driven) {
            // Driving again: holding what it measures now.
            const core::Constraint& c = working.constraint(dimension);
            working.setConstraintValue(dimension, core::measure(working, c.type, c.refs, c.flip));
        }
        working.setConstraintDriven(dimension, driven);
        core::parameters::update(working);  // (a driven parameter of it: an ordinary one it uses now)
    }
    catch (const core::SketchError& e) {
        return fail(errorText(e));
    }
    if (!commitChecked(std::move(working), error, {}, {dimension})) {
        return false;
    }
    record(QStringLiteral("%1.driven = %2").arg(Editor::name(m_sketch, dimension),
                                                 driven ? QStringLiteral("True") : QStringLiteral("False")));
    return true;
}

bool Document::dimensionToParameter(core::Id dimension, const QString& name, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (!m_sketch.hasConstraint(dimension) || !core::isDimension(m_sketch.constraint(dimension).type)) {
        return fail(tr("That isn't a dimension"));
    }
    const std::string n = name.trimmed().toStdString();
    std::string why;
    if (!core::parameters::validName(n, &why)) {
        return fail(QString::fromStdString(why));
    }
    if (core::parameters::find(m_sketch, n) >= 0) {
        return fail(tr("There's already a parameter called %1").arg(name.trimmed()));
    }
    const core::Constraint& c = m_sketch.constraint(dimension);
    if (!c.driven && core::group::holder(m_sketch, dimension) != core::kNoId) {
        return fail(tr("It's inside a group, which holds its size: ungroup it (delete the group) to change it"));
    }
    core::Sketch working = m_sketch;
    std::vector<core::Parameter> all = working.parameters();
    core::Parameter p;
    p.name = n;
    p.value = c.value;
    if (c.driven) {
        p.source = dimension;  // (always what it measures)
        p.sourcePage = working.pageId();
    }
    else {
        p.expression = c.expression.empty() ? Editor::number(c.value).toStdString() : c.expression;
    }
    all.push_back(p);
    try {
        working.setParameters(all);
        if (!c.driven) {
            working.setConstraintExpression(dimension, n);
        }
        core::parameters::update(working);
    }
    catch (const core::SketchError& e) {
        return fail(errorText(e));
    }
    if (!commitChecked(std::move(working), error, {}, {dimension})) {
        return false;
    }
    record(QStringLiteral("%1.to_parameter(%2)").arg(Editor::name(m_sketch, dimension), pyString(QString::fromStdString(n))));
    return true;
}

bool Document::setParameter(const QString& name, const QString& expression, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    const std::string n = name.trimmed().toStdString();
    const std::string text = expression.trimmed().toStdString();
    std::string why;
    if (!core::parameters::validName(n, &why)) {
        return fail(QString::fromStdString(why));
    }
    if (text.empty()) {
        return fail(tr("%1 needs a value (a number, or a sum using other parameters)").arg(name.trimmed()));
    }
    core::Sketch working = m_sketch;
    std::vector<core::Parameter> all = working.parameters();
    const int at = core::parameters::find(working, n);
    if (at >= 0 && all[static_cast<size_t>(at)].source != core::kNoId) {
        return fail(tr("%1 is driven: it's what a driven dimension measures, so it can't be set")
                        .arg(QString::fromStdString(all[static_cast<size_t>(at)].name)));
    }
    if (at >= 0) {
        all[static_cast<size_t>(at)].expression = text;
    }
    else {
        all.push_back({n, text});
    }
    working.setParameters(all);
    try {
        core::parameters::update(working);
    }
    catch (const core::SketchError& e) {
        return fail(errorText(e));
    }
    // The other pages: they have to work with it too (unless they didn't before).
    for (int i = 0; i < pageCount(); ++i) {
        if (i == m_shown) {
            continue;
        }
        core::Sketch before = pageSketch(i);
        core::Sketch page = before;
        page.setParameters(working.parameters());
        try {
            core::parameters::update(page);
        }
        catch (const core::SketchError& e) {
            return fail(tr("On %1: %2").arg(pageName(i), errorText(e)));
        }
        if (!core::solve(page).ok && core::solve(before).ok) {
            return fail(tr("On %1, the drawing can't be solved like that").arg(pageName(i)));
        }
    }
    // What plugins made with it: run again, in the same undo step.
    const std::vector<core::Id> rerun = m_rerun ? core::parameters::usersOf(m_sketch, n).generated : std::vector<core::Id>{};
    if (!rerun.empty()) {
        beginTransaction();
    }
    const bool done = commitChecked(std::move(working), error, {}, core::parameters::usersOf(m_sketch, n).dimensions);
    if (done) {
        record(QStringLiteral("s.parameter(%1, %2)").arg(pyString(QString::fromStdString(n)), pyString(QString::fromStdString(text))));
        for (core::Id g : rerun) {
            if (m_sketch.generated().contains(g)) {
                m_rerun(g);
            }
        }
    }
    if (!rerun.empty()) {
        endTransaction();
    }
    return done;
}

bool Document::renameParameter(const QString& from, const QString& to, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    const std::string a = from.trimmed().toStdString(), b = to.trimmed().toStdString();
    const int at = core::parameters::find(m_sketch, a);
    if (at < 0) {
        return fail(tr("There's no parameter called %1").arg(from.trimmed()));
    }
    std::string why;
    if (!core::parameters::validName(b, &why)) {
        return fail(QString::fromStdString(why));
    }
    const int taken = core::parameters::find(m_sketch, b);
    if (taken >= 0 && taken != at) {
        return fail(tr("There's already a parameter called %1").arg(to.trimmed()));
    }
    // Its name, and everywhere it's used.
    const std::string was = m_sketch.parameters()[static_cast<size_t>(at)].name;
    core::Sketch working = m_sketch;
    core::parameters::rename(working, was, b);
    try {
        core::parameters::update(working);
    }
    catch (const core::SketchError& e) {
        return fail(errorText(e));
    }
    if (!commitChecked(std::move(working), error)) {
        return false;
    }
    // The other pages: where they use it too (part of the same step: undo puts them back).
    forOtherPages([&](core::Sketch& page) { core::parameters::rename(page, was, b); });
    record(QStringLiteral("s.rename_parameter(%1, %2)").arg(pyString(QString::fromStdString(was)), pyString(QString::fromStdString(b))));
    return true;
}

bool Document::deleteParameter(const QString& name, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    const int at = core::parameters::find(m_sketch, name.trimmed().toStdString());
    if (at < 0) {
        return fail(tr("There's no parameter called %1").arg(name.trimmed()));
    }
    const std::string was = m_sketch.parameters()[static_cast<size_t>(at)].name;
    const core::parameters::Users users = core::parameters::usersOf(m_sketch, was);
    if (!users.empty()) {
        QStringList uses;
        for (const std::string& p : users.parameters) {
            uses << QString::fromStdString(p);
        }
        for (core::Id d : users.dimensions) {
            uses << Editor::name(m_sketch, d);
        }
        for (core::Id t : users.texts) {
            uses << Editor::name(m_sketch, t);
        }
        for (core::Id g : users.generated) {
            uses << QString::fromStdString(m_sketch.generated().at(g).name);
        }
        return fail(tr("%1 is used by %2: change those first").arg(QString::fromStdString(was), uses.join(QStringLiteral(", "))));
    }
    for (int i = 0; i < pageCount(); ++i) {  // (and on the other pages)
        if (i != m_shown && !core::parameters::usersOf(*m_pages[static_cast<size_t>(i)].sketch, was).empty()) {
            return fail(tr("%1 is used on %2: change that first").arg(QString::fromStdString(was), pageName(i)));
        }
    }
    core::Sketch working = m_sketch;
    std::vector<core::Parameter> all = working.parameters();
    all.erase(all.begin() + at);
    working.setParameters(all);
    if (!commitChecked(std::move(working), error)) {
        return false;
    }
    record(QStringLiteral("s.delete_parameter(%1)").arg(pyString(QString::fromStdString(was))));
    return true;
}
namespace
{
}  // namespace

std::vector<core::Id> Document::blockersOf(const core::Sketch& s, const std::vector<core::Id>& constraints)
{
    // The constraints, then the fixed geometry linked to them (through shared points and other
    // constraints): what holds things still when a change can't be made.
    std::vector<core::Id> out;
    auto add = [&](core::Id id) {
        if (std::ranges::find(out, id) == out.end()) {
            out.push_back(id);
        }
    };
    for (core::Id k : constraints) {
        if (s.hasConstraint(k)) {
            add(k);
        }
    }
    // Which entities each point belongs to, and which constraints reference each entity.
    std::map<core::Id, std::vector<core::Id>> owners, usedBy;
    for (const auto& [id, e] : s.entities()) {
        for (core::Id p : s.definingPoints(id)) {
            owners[p].push_back(id);
        }
    }
    for (const auto& [id, c] : s.constraints()) {
        for (core::Id r : c.refs) {
            usedBy[r].push_back(id);
        }
    }
    std::set<core::Id> seen;
    std::vector<core::Id> todo;
    for (core::Id k : constraints) {
        if (s.hasConstraint(k)) {
            for (core::Id r : s.constraint(k).refs) {
                todo.push_back(r);
            }
        }
    }
    while (!todo.empty()) {
        const core::Id id = todo.back();
        todo.pop_back();
        if (!s.hasEntity(id) || s.isReference(id) || !seen.insert(id).second) {
            continue;
        }
        if (s.entity(id).fixed) {
            add(id);
        }
        for (core::Id p : s.definingPoints(id)) {
            for (core::Id o : owners[p]) {
                todo.push_back(o);
            }
        }
        for (core::Id k : usedBy[id]) {
            for (core::Id r : s.constraint(k).refs) {
                todo.push_back(r);
            }
        }
    }
    return out;
}
QString Document::describeItem(const core::Sketch& s, core::Id id)
{
    if (s.hasConstraint(id)) {
        return QStringLiteral("%1 %2").arg(QString::fromLatin1(core::toString(s.constraint(id).type)),
                                           Editor::name(s, id));
    }
    if (s.hasEntity(id)) {
        return tr("fixed %1").arg(Editor::name(s, id));
    }
    return Editor::name(s, id);
}

void Document::setActiveSublayer(core::Id sublayer)
{
    if (sublayer == m_sketch.activeSublayer() || !m_sketch.hasSublayer(sublayer)) {
        return;
    }
    m_sketch.setActiveSublayer(sublayer);
    notifyChanged();
    announce(QStringLiteral("s.sublayer = %1").arg(Editor::sublayerName(m_sketch, sublayer)));
}

void Document::setSublayerVisible(core::Id sublayer, bool visible)
{
    if (!m_sketch.hasSublayer(sublayer) || m_sketch.sublayer(sublayer).visible == visible) {
        return;
    }
    m_sketch.setSublayerVisible(sublayer, visible);
    notifyChanged();
    announce(QStringLiteral("s.show_sublayer(%1, %2)")
                 .arg(Editor::sublayerName(m_sketch, sublayer), visible ? QStringLiteral("True") : QStringLiteral("False")));
}

void Document::followProjections()
{
    // Projections in other layers follow what's being dragged (their layers solved again), and
    // offsets of ellipses and splines follow their sources.
    const bool projected = m_sketch.syncProjections();
    const bool placed = core::feature::placeOffsetPoints(m_sketch);
    if (projected || placed) {
        core::solve(m_sketch);
    }
}

void Document::setActiveLayer(core::Id layer)
{
    if (layer == m_sketch.activeLayer() || !m_sketch.hasLayer(layer)) {
        return;
    }
    m_sketch.setActiveLayer(layer);
    notifyChanged();
    announce(QStringLiteral("s.layer = %1").arg(Editor::layerName(m_sketch, layer)));
}

void Document::setLayerVisible(core::Id layer, bool visible)
{
    if (!m_sketch.hasLayer(layer) || m_sketch.layer(layer).visible == visible) {
        return;
    }
    m_sketch.setLayerVisible(layer, visible);
    notifyChanged();
    announce(QStringLiteral("s.show_layer(%1, %2)")
                 .arg(Editor::layerName(m_sketch, layer), visible ? QStringLiteral("True") : QStringLiteral("False")));
}

namespace
{
// A solve that couldn't go straight to new sizes (from far off, the solver may not find its way:
// ten times as big, say), tried again in steps: the dimensions that changed taken from where they
// were to where they're going (by the same factor each step, for sizes), solved as each goes. Their
// expressions are left off on the way (or what follows the parameters would put them straight back).
// True if it got there: `working` solved, at its own sizes.
bool solveInSteps(const core::Sketch& before, core::Sketch& working)
{
    struct Change
    {
        core::Id id;
        double from, to;
        std::string expression;
    };
    std::vector<Change> changes;
    for (const auto& [id, c] : working.constraints()) {
        if (!core::hasValue(c.type) || core::isFeature(c.type) || c.driven || !before.hasConstraint(id)) {
            continue;
        }
        const double was = before.constraint(id).value;
        if (std::abs(was - c.value) > 1e-9 * std::max(1.0, std::abs(c.value))) {
            changes.push_back({id, was, c.value, c.expression});
        }
    }
    if (changes.empty()) {
        return false;
    }
    for (const int steps : {8, 32}) {
        core::Sketch s = working;
        for (const Change& c : changes) {
            s.setConstraintExpression(c.id, {});
        }
        bool ok = true;
        for (int i = 1; i <= steps && ok; ++i) {
            const double t = static_cast<double>(i) / steps;
            for (const Change& c : changes) {
                const double v = c.from > 0 && c.to > 0 ? c.from * std::pow(c.to / c.from, t) : c.from + (c.to - c.from) * t;
                try {
                    s.setConstraintValue(c.id, i == steps ? c.to : v);
                }
                catch (const core::SketchError&) {
                    ok = false;  // (a value on the way it can't have)
                }
            }
            ok = ok && core::solve(s).ok;
        }
        if (ok) {
            for (const Change& c : changes) {
                s.setConstraintExpression(c.id, c.expression);
            }
            working = std::move(s);
            return true;
        }
    }
    return false;
}
}  // namespace

bool Document::commitChecked(core::Sketch working, QString* error, const std::vector<core::Id>& hold,
                             const std::vector<core::Id>& edited, bool allowRedundant)
{
    // Writes back on success. (An involute's dimension changed: its points put to suit first.)
    for (core::Id id : edited) {
        core::placeForDimension(working, id);
    }
    if (inBatch() && hold.empty() && stillSolved(&m_sketch, working)) {
        // In a batch, and nothing moves: checked with the rest of the batch, at its end.
        textshapes::refreshPathTexts(working);
        if (textshapes::fitBoxes(working)) {
            core::solve(working);
            textshapes::refreshPathTexts(working);
        }
        commit(std::move(working));  // (its fills catch up at the batch's end)
        m_resultStale = true;
        m_batchSolved = true;
        notifyChanged();
        return true;
    }
    core::SolveResult result = hold.empty() ? core::solve(working) : core::solveHolding(working, hold);
    if (result.failedLayers.contains(working.activeLayer()) && !result.unsettled && solveInSteps(m_sketch, working)) {
        result = hold.empty() ? core::solve(working) : core::solveHolding(working, hold);
    }
    QString problem;
    std::vector<core::Id> blamed;  // the constraints in the way
    auto newOnes = [](const std::vector<core::Id>& now, const std::vector<core::Id>& before) {
        std::vector<core::Id> out;
        for (core::Id id : now) {
            if (std::ranges::find(before, id) == before.end()) {
                out.push_back(id);
            }
        }
        return out;
    };
    // Judged by the layer being edited: other layers are solved apart, and what's amiss there
    // (or how their solver counts it) isn't this edit's doing.
    const core::Id layer = working.activeLayer();
    auto mine = [layer](const core::Sketch& s, const std::vector<core::Id>& ids) {
        std::vector<core::Id> out;
        for (core::Id id : ids) {
            if (s.layerOf(id) == layer) {
                out.push_back(id);
            }
        }
        return out;
    };
    const std::vector<core::Id> conflictingNow = mine(working, result.conflicting);
    const std::vector<core::Id> conflictingBefore = mine(m_sketch, solveResult().conflicting);
    const std::vector<core::Id> redundantNow = mine(working, result.redundant);
    const std::vector<core::Id> redundantBefore = mine(m_sketch, m_result.redundant);
    if (conflictingNow.size() > conflictingBefore.size()) {
        problem = tr("That would conflict with existing constraints");
        blamed = newOnes(conflictingNow, conflictingBefore);
    }
    else if (!allowRedundant && redundantNow.size() > redundantBefore.size()) {
        problem = tr("That would over-constrain the sketch");
        blamed = newOnes(redundantNow, redundantBefore);
    }
    else if (result.failedLayers.contains(layer)) {
        problem = tr("The sketch can't be solved like that");
        blamed = edited;  // (nothing else to go on: what holds it still is linked to it)
    }
    if (!problem.isEmpty()) {
        const std::vector<core::Id> blockers = blockersOf(working, blamed);
        if (!blockers.empty()) {
            QStringList names;
            for (core::Id id : blockers) {
                names << describeItem(working, id);
            }
            problem += tr(": %1").arg(names.join(QStringLiteral(", ")));
        }
        if (error) {
            *error = problem;
        }
        emit blocked(blockers);
        return false;
    }
    textshapes::refreshPathTexts(working);
    if (textshapes::fitBoxes(working)) {
        result = core::solve(working);
        textshapes::refreshPathTexts(working);
    }
    core::regions::carryFills(working, m_sketch);  // (a filled shape moved: its fill with it)
    core::regions::refreshFills(working);
    commit(std::move(working));
    m_batchSolved = true;  // (solved: see stillSolved)
    m_result = std::move(result);
    m_resultStale = false;
    notifyChanged();
    return true;
}

// ---------------------------------------------------------------------------------------------
// Dimension labels
// ---------------------------------------------------------------------------------------------

void Document::beginLabelDrag()
{
    m_beforeDrag = m_sketch;
    m_labelDragging = true;
    m_dragMoved = false;
    m_labelDimension = core::kNoId;
}

void Document::moveLabel(core::Id dimension, double dx, double dy)
{
    if (m_sketch.hasDrawnDimension(dimension)) {
        core::DrawnDimension d = m_sketch.drawnDimension(dimension);
        d.labelX = dx;
        d.labelY = dy;
        m_sketch.setDrawnDimension(d);
    }
    else if (m_sketch.hasConstraint(dimension)) {
        m_sketch.setConstraintLabel(dimension, dx, dy);
    }
    else {
        return;
    }
    m_dragMoved = true;
    m_labelDimension = dimension;
    notifyChanged();
}

void Document::endLabelDrag()
{
    if (m_labelDragging && m_dragMoved) {
        core::Sketch before = std::move(m_beforeDrag);
        core::Sketch now = std::move(m_sketch);
        m_sketch = std::move(before);
        commit(std::move(now));
        if (m_sketch.hasConstraint(m_labelDimension)) {
            const core::Constraint& c = m_sketch.constraint(m_labelDimension);
            record(QStringLiteral("%1.label = (%2, %3)")
                       .arg(Editor::name(m_sketch, c.id), Editor::number(c.labelX), Editor::number(c.labelY)));
        }
        else if (m_sketch.hasDrawnDimension(m_labelDimension)) {
            const core::annotation::Graphics g =
                core::annotation::graphics(m_sketch, m_sketch.drawnDimension(m_labelDimension));
            record(QStringLiteral("s.edit_annotation(%1, at=%2)")
                       .arg(Editor::name(m_sketch, m_labelDimension), Editor::pair(g.label)));
        }
    }
    m_beforeDrag = {};
    m_labelDragging = false;
}

// ---------------------------------------------------------------------------------------------
// Dragging geometry
// ---------------------------------------------------------------------------------------------

void Document::beginDrag(const std::vector<core::Id>& points)
{
    m_beforeDrag = m_sketch;
    m_dragMoved = false;
    m_dragPoints = points;
    m_dragEdge = core::kNoId;
    m_dragDx = m_dragDy = 0.0;
    m_dragIsMove = false;
    m_dragAngle = 0.0;
    m_dragAbout = {};
    m_dragDropped.clear();
    // Texts placed at a dragged point: turned with them by a move's rotation (see dragMove).
    m_dragTexts.clear();
    for (const auto& [id, t] : m_sketch.texts()) {
        if (t.path == core::kNoId && !t.inBox() && std::ranges::find(points, t.anchor) != points.end()) {
            m_dragTexts.emplace_back(id, t.angle);
        }
    }
    m_dragSolver = std::make_unique<core::Solver>(m_sketch, m_sketch.activeLayer());
    m_dragSolver->beginDrag(points);
}

std::vector<core::Id> Document::levelConstraints(const core::Sketch& s, const std::vector<core::Id>& points)
{
    const std::set<core::Id> moving(points.begin(), points.end());
    std::vector<core::Id> out;
    for (const auto& [id, c] : s.constraints()) {
        if (c.type != core::ConstraintType::Horizontal && c.type != core::ConstraintType::Vertical) {
            continue;
        }
        const bool within = std::ranges::all_of(c.refs, [&](core::Id r) {
            if (!s.hasEntity(r)) {
                return false;
            }
            const std::vector<core::Id> defining = s.definingPoints(r);
            return std::ranges::all_of(defining, [&](core::Id p) { return moving.contains(p); });
        });
        if (within) {
            out.push_back(id);
        }
    }
    return out;
}

void Document::beginDragEdge(core::Id roundEntity, double x, double y)
{
    m_beforeDrag = m_sketch;
    m_dragMoved = false;
    m_dragPoints.clear();
    m_dragEdge = roundEntity;
    m_dragGrabX = x;
    m_dragGrabY = y;
    m_dragDx = m_dragDy = 0.0;
    m_dragIsMove = false;
    m_dragSolver = std::make_unique<core::Solver>(m_sketch, m_sketch.activeLayer());
    m_dragSolver->beginDragEdge(roundEntity, x, y);
}

void Document::dragTo(double dx, double dy)
{
    if (!m_dragSolver) {
        return;
    }
    if (m_dragSolver->dragTo(dx, dy)) {
        m_dragSolver->writeBack(m_sketch);
        followDriven([&] { return m_dragSolver->dragTo(dx, dy); });
        core::regions::carryFills(m_sketch, m_beforeDrag);  // (a filled shape: its fill along, as it goes)
        followProjections();
        textshapes::refreshPathTexts(m_sketch);
        m_dragMoved = true;
        m_dragDx = dx;
        m_dragDy = dy;
        notifyChanged();
    }
}

void Document::dragMove(double dx, double dy, double angle, core::Vec2 about)
{
    if (!m_dragSolver) {
        return;
    }
    // Turned other than by half turns, the horizontal and vertical constraints held within what's
    // moving would stop it turning: dropped (see droppedByTurn), the drag started again without
    // them from where it began. Turned back to a half turn, they're kept again. (So the angle it
    // ends at decides, and s.move(...) does the same again.)
    const bool turned = std::abs(std::remainder(angle, 180.0)) > 1e-9;
    std::vector<core::Id> dropping = turned ? levelConstraints(m_beforeDrag, m_dragPoints) : std::vector<core::Id>();
    if (dropping != m_dragDropped) {
        m_sketch = m_beforeDrag;
        for (core::Id id : dropping) {
            m_sketch.remove(id);
        }
        m_dragDropped = std::move(dropping);
        m_dragMoved = false;  // (back where it began, for now)
        m_dragSolver = std::make_unique<core::Solver>(m_sketch, m_sketch.activeLayer());
        m_dragSolver->beginDrag(m_dragPoints);
        notifyChanged();
    }
    const core::Affine t = Editor::moveMap(dx, dy, angle, about);
    if (m_dragSolver->dragMap([&](core::Vec2 p) { return t.apply(p); })) {
        m_dragSolver->writeBack(m_sketch);
        followDriven([&] { return m_dragSolver->dragMap([&](core::Vec2 p) { return t.apply(p); }); });
        for (const auto& [id, was] : m_dragTexts) {
            if (m_sketch.hasText(id)) {
                core::Text onPoint = m_sketch.text(id);
                onPoint.angle = was + angle;
                if (std::abs(std::remainder(angle, 360.0)) > 1e-9) {
                    onPoint.settings.erase("angle");  // (turned: no longer what a parameter says)
                }
                m_sketch.setText(onPoint);  // (its letters are the same: they're drawn turned)
            }
        }
        core::regions::carryFills(m_sketch, m_beforeDrag);
        followProjections();
        textshapes::refreshPathTexts(m_sketch);
        m_dragMoved = true;
        m_dragIsMove = true;
        m_dragDx = dx;
        m_dragDy = dy;
        m_dragAngle = angle;
        m_dragAbout = about;
        notifyChanged();
    }
}

void Document::followDriven(const std::function<bool()>& dragAgain)
{
    // Driven dimensions and parameters measured as the drag goes; what uses a driven parameter that
    // changed worked out, its dimensions' new values put to the drag's solver, and dragged again,
    // until it settles (a few passes, as core::solve does). (Patterns and offsets: at the end.)
    for (int pass = 0; pass < 8 && core::parameters::measure(m_sketch); ++pass) {
        try {
            core::parameters::update(m_sketch, false);
        }
        catch (const core::SketchError&) {
            return;
        }
        bool changed = false;
        for (const auto& [id, c] : m_sketch.constraints()) {
            if (!c.expression.empty() && !c.driven) {
                changed = m_dragSolver->setValue(id, c.value) || changed;
            }
        }
        if (!changed || !dragAgain()) {
            return;
        }
        m_dragSolver->writeBack(m_sketch);
    }
}

void Document::endDrag()
{
    if (!m_dragSolver) {
        return;
    }
    m_dragSolver.reset();
    if (m_dragMoved) {
        core::Sketch now = std::move(m_sketch);
        m_sketch = std::move(m_beforeDrag);
        const core::Sketch& before = m_sketch;  // name things as they were when the drag began
        QString python;
        if (m_dragEdge != core::kNoId) {
            python = QStringLiteral("s.drag_edge(%1, (%2, %3), %4, %5)")
                         .arg(Editor::name(before, m_dragEdge), Editor::number(m_dragGrabX),
                              Editor::number(m_dragGrabY), Editor::number(m_dragDx), Editor::number(m_dragDy));
        }
        else if (m_dragIsMove) {
            python = QStringLiteral("s.move(%1%2)")
                         .arg(Editor::list(before, m_dragPoints),
                              Editor::moveArgs(m_dragDx, m_dragDy, m_dragAngle, m_dragAbout));
        }
        else {
            python = QStringLiteral("s.drag(%1, %2, %3)")
                         .arg(Editor::list(before, m_dragPoints), Editor::number(m_dragDx), Editor::number(m_dragDy));
        }
        commit(std::move(now));
        record(python);
    }
    else {
        m_sketch = std::move(m_beforeDrag);  // (nothing moved: no constraint dropped either)
    }
    m_beforeDrag = {};
    m_dragDropped.clear();
    resolve();
    notifyChanged();
}

void Document::cancelDrag()
{
    if (!m_dragSolver) {
        return;
    }
    m_dragSolver.reset();
    m_sketch = std::move(m_beforeDrag);
    m_beforeDrag = {};
    m_dragDropped.clear();
    resolve();
    notifyChanged();
}

// ---------------------------------------------------------------------------------------------
// History
// ---------------------------------------------------------------------------------------------

void Document::undo()
{
    if (m_undo.empty() || isDragging() || inTransaction()) {
        return;
    }
    m_redo.push_back({std::move(m_sketch), m_revision, std::move(m_history), m_pages, m_shown});
    m_sketch = std::move(m_undo.back().sketch);
    m_revision = m_undo.back().revision;
    m_history = std::move(m_undo.back().history);  // the undone commands come off the history
    m_pages = std::move(m_undo.back().pages);  // (the pages as they were: the one it was on shown)
    m_shown = m_undo.back().shown;
    m_undo.pop_back();
    resolve();
    emit pagesChanged();
    notifyChanged();
    emit undoStateChanged();
    emit fileStateChanged();
    announce(QStringLiteral("doc.undo()"));
}

void Document::redo()
{
    if (m_redo.empty() || isDragging() || inTransaction()) {
        return;
    }
    m_undo.push_back({std::move(m_sketch), m_revision, std::move(m_history), m_pages, m_shown});
    m_sketch = std::move(m_redo.back().sketch);
    m_revision = m_redo.back().revision;
    m_history = std::move(m_redo.back().history);
    m_pages = std::move(m_redo.back().pages);
    m_shown = m_redo.back().shown;
    m_redo.pop_back();
    resolve();
    emit pagesChanged();
    notifyChanged();
    emit undoStateChanged();
    emit fileStateChanged();
    announce(QStringLiteral("doc.redo()"));
}

void Document::beginTransaction()
{
    if (m_transactionDepth++ == 0) {
        m_beforeTransaction = m_sketch;
        m_historyBeforeTransaction = m_history;
        m_pagesBeforeTransaction = m_pages;
        m_shownBeforeTransaction = m_shown;
        m_revisionBeforeTransaction = m_revision;
        m_transactionChanged = false;
    }
}

void Document::endTransaction()
{
    if (m_transactionDepth == 0 || --m_transactionDepth > 0) {
        return;
    }
    if (std::exchange(m_abandon, false)) {
        // As it was before it: nothing of it kept, nor an undo step for it.
        m_dragSolver.reset();
        m_sketch = std::move(m_beforeTransaction);
        m_history = std::move(m_historyBeforeTransaction);
        const bool pagesMoved = m_pages.size() != m_pagesBeforeTransaction.size() || m_shown != m_shownBeforeTransaction;
        m_pages = std::move(m_pagesBeforeTransaction);
        m_shown = m_shownBeforeTransaction;
        m_revision = m_revisionBeforeTransaction;
        m_beforeTransaction = {};
        m_historyBeforeTransaction = {};
        m_pagesBeforeTransaction = {};
        m_transactionChanged = false;
        m_resultStale = true;
        m_changedPending = false;
        if (pagesMoved) {
            emit pagesChanged();
        }
        emit changed();
        emit fileStateChanged();
        return;
    }
    if (m_transactionChanged) {
        m_revision = m_revisionBeforeTransaction;  // undo returns to the pre-transaction state
        // (one step: the pages as they were before it too)
        std::swap(m_pages, m_pagesBeforeTransaction);
        std::swap(m_shown, m_shownBeforeTransaction);
        pushUndo(std::move(m_beforeTransaction), std::move(m_historyBeforeTransaction));
        std::swap(m_pages, m_pagesBeforeTransaction);
        std::swap(m_shown, m_shownBeforeTransaction);
    }
    m_beforeTransaction = {};
    m_historyBeforeTransaction = {};
    m_pagesBeforeTransaction = {};
    m_transactionChanged = false;
    if (m_resultStale) {
        solveResult();  // (what the edits in it left: worked out once, now)
        m_changedPending = true;
    }
    if (std::exchange(m_changedPending, false)) {
        emit changed();  // (once, for all its edits: see notifyChanged)
    }
}

bool Document::stillSolved(const core::Sketch* before, core::Sketch& now)
{
    // In a batch, with what it was as solving leaves it: from what the edit added, if it can be
    // told that way (quick, however big the drawing).
    if (inBatch() && m_batchSolved && before) {
        if (const std::optional<bool> solved = core::solvedAfterAdding(*before, now)) {
            return *solved;
        }
    }
    return core::alreadySolved(now);
}

void Document::beginBatch()
{
    if (m_batchDepth++ > 0) {
        return;
    }
    m_batchSolved = false;  // (found out by its first edit)
    beginTransaction();  // (one undo step; and edits in it are taken the quick way)
    m_beforeBatch = m_sketch;
    m_historyBeforeBatch = m_history;
    const core::Id layer = m_sketch.activeLayer();
    m_redundantBeforeBatch.clear();
    m_conflictingBeforeBatch.clear();
    for (core::Id id : solveResult().redundant) {
        if (m_sketch.layerOf(id) == layer) {
            m_redundantBeforeBatch.push_back(id);
        }
    }
    for (core::Id id : solveResult().conflicting) {
        if (m_sketch.layerOf(id) == layer) {
            m_conflictingBeforeBatch.push_back(id);
        }
    }
}

std::optional<QString> Document::endBatch(bool ok)
{
    if (m_batchDepth == 0 || --m_batchDepth > 0) {
        return std::nullopt;
    }
    std::optional<QString> problem;
    if (!ok) {
        problem = tr("It went wrong");
        m_sketch = std::move(m_beforeBatch);
        m_history = std::move(m_historyBeforeBatch);
        m_resultStale = true;
        notifyChanged();
    }
    else {
        const core::Id layer = m_sketch.activeLayer();
        auto added = [&](const std::vector<core::Id>& now, const std::vector<core::Id>& before) {
            std::vector<core::Id> out;
            for (core::Id id : now) {
                if (m_sketch.layerOf(id) == layer && std::ranges::find(before, id) == before.end()) {
                    out.push_back(id);
                }
            }
            return out;
        };
        const core::SolveResult& result = solveResult();
        std::vector<core::Id> blamed = added(result.conflicting, m_conflictingBeforeBatch);
        QString what = tr("That would conflict with existing constraints");
        if (blamed.empty()) {
            blamed = added(result.redundant, m_redundantBeforeBatch);
            what = tr("That would over-constrain the sketch");
        }
        if (!blamed.empty()) {
            const std::vector<core::Id> blockers = blockersOf(m_sketch, blamed);
            QStringList names;
            for (core::Id id : blockers) {
                names << describeItem(m_sketch, id);
            }
            if (!names.isEmpty()) {
                what += tr(": %1").arg(names.join(QStringLiteral(", ")));
            }
            problem = what;
            // Undone: as it was before the batch.
            m_sketch = std::move(m_beforeBatch);
            m_history = std::move(m_historyBeforeBatch);
            m_resultStale = true;
            notifyChanged();
        }
    }
    if (!problem) {
        // The fills, caught up (see resolve): carried with what moved, their areas found again.
        core::regions::carryFills(m_sketch, m_beforeBatch);
        core::regions::refreshFills(m_sketch);
        notifyChanged();
    }
    m_beforeBatch = {};
    m_historyBeforeBatch = {};
    if (problem && m_transactionDepth == 1) {
        abandonTransaction();  // (the batch was all of it: no undo step for nothing)
    }
    endTransaction();
    return problem;
}

void Document::notifyChanged()
{
    // In a transaction (a script or plugin running), the panels and the view hear of it once, at
    // its end: each edit rebuilding them all would take longer than the edits.
    if (inTransaction()) {
        m_changedPending = true;
        return;
    }
    emit changed();
}

void Document::commit(core::Sketch next)
{
    core::Sketch before = std::move(m_sketch);
    m_sketch = std::move(next);
    if (inTransaction()) {
        m_transactionChanged = true;
        return;
    }
    const QString key = std::exchange(m_nextMergeKey, QString());
    if (!key.isEmpty() && key == m_lastMergeKey && m_revision == m_lastMergeRevision && !m_undo.empty()) {
        // The same edit again, straight after (typing on in a field): one step, one command. The
        // step before it stays what undo goes back to; its command replaces the last one's.
        m_history = m_undo.back().history;
        m_redo.clear();
        m_revision = m_nextRevision++;
        emit fileStateChanged();
    }
    else {
        pushUndo(std::move(before), m_history);  // (the edit's own commands are recorded after this)
    }
    m_lastMergeKey = key;
    m_lastMergeRevision = m_revision;
}

void Document::pushUndo(core::Sketch snapshot, QStringList history)
{
    m_undo.push_back({std::move(snapshot), m_revision, std::move(history), m_pages, m_shown});
    if (m_undo.size() > kMaxUndo) {
        m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
    m_revision = m_nextRevision++;  // pushUndo always precedes a new current state
    emit undoStateChanged();
    emit fileStateChanged();
}

void Document::reset(core::Sketch sketch)
{
    m_dragSolver.reset();
    m_sketch = std::move(sketch);
    m_sketch.ensureOrigin();
    m_pages = {StoredPage{tr("Page 1")}};  // (one page; open() adds the file's others)
    m_shown = 0;
    m_history.clear();
    m_historyRecorder = core::kRecorderVersion;
    m_undo.clear();
    m_redo.clear();
    m_revision = m_savedRevision = m_nextRevision++;
    if (inTransaction()) {
        // A script opened a file / started over: the transaction continues from the new sketch.
        m_beforeTransaction = m_sketch;
        m_historyBeforeTransaction = m_history;
        m_pagesBeforeTransaction = m_pages;
        m_shownBeforeTransaction = m_shown;
        m_revisionBeforeTransaction = m_revision;
        m_transactionChanged = false;
    }
    resolve();
    emit pagesChanged();
    notifyChanged();
    emit undoStateChanged();
    emit fileStateChanged();
}

const core::SolveResult& Document::solveResult() const
{
    if (m_resultStale) {
        core::Sketch copy = m_sketch;  // (solved already: only what the solve reports is wanted)
        m_result = core::solve(copy);
        m_resultStale = false;
    }
    return m_result;
}

void Document::resolve(const core::Sketch* before)
{
    core::feature::syncPatternTexts(m_sketch);  // (patterns' text copies, as their originals are)
    // In a transaction (a script or plugin running: edit after edit), an edit that leaves
    // everything solved (new geometry where it belongs) isn't diagnosed now: that's most of a
    // solve's time, and grows with the drawing. What it would report is worked out when asked.
    if (inTransaction() && stillSolved(before, m_sketch)) {
        m_resultStale = true;
    }
    else {
        m_result = core::solve(m_sketch);
        m_resultStale = false;
    }
    m_batchSolved = true;  // (either way, as solving leaves it: see stillSolved)
    textshapes::refreshPathTexts(m_sketch);  // text along a curve follows it
    if (textshapes::fitBoxes(m_sketch)) {    // boxes that grow with their text (a new width: new lines)
        m_result = core::solve(m_sketch);
        m_resultStale = false;
        textshapes::refreshPathTexts(m_sketch);
    }
    if (inBatch()) {
        return;  // (fills catch up at its end: finding their areas each edit was most of a batch's time)
    }
    if (before) {
        core::regions::carryFills(m_sketch, *before);  // a filled shape moved: its fill with it
    }
    core::regions::refreshFills(m_sketch);   // fills keep track of their areas as edits go on
}

void Document::settle(core::Sketch& sketch)
{
    core::feature::syncPatternTexts(sketch);
    core::solve(sketch);
    textshapes::refreshPathTexts(sketch);
    if (textshapes::fitBoxes(sketch)) {
        core::solve(sketch);
        textshapes::refreshPathTexts(sketch);
    }
    core::regions::refreshFills(sketch);
}

void Document::record(const QString& python)
{
    if (python.isEmpty()) {
        return;
    }
    // Calls made from Python are kept too (in the same form): it's what built the sketch.
    m_history << python;
    if (m_silence == 0) {
        emit recorded(python);
    }
}

void Document::collapseHistory(qsizetype from, const QString& line)
{
    if (from < 0 || from > m_history.size()) {
        return;
    }
    m_history.erase(m_history.begin() + from, m_history.end());
    if (!line.isEmpty()) {
        record(line);
    }
}

void Document::announce(const QString& python)
{
    if (m_silence == 0 && !python.isEmpty()) {
        emit recorded(python);
    }
}
// ---------------------------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------------------------

bool Document::saveCopy(const QString& path, QString* error) const
{
    QSaveFile file(path);  // writes to a temp file and renames, so a failed save can't truncate
    // Every page, each with the shared parameters (as they are now); the history (the whole
    // file's) with the first.
    std::vector<core::Sketch> sketches(m_pages.size());
    std::vector<std::string> history;
    for (const QString& entry : m_history) {
        history.push_back(entry.toStdString());
    }
    std::vector<core::PageOut> pages;
    for (size_t i = 0; i < m_pages.size(); ++i) {
        const bool shown = static_cast<int>(i) == m_shown;
        if (!shown) {
            sketches[i] = *m_pages[i].sketch;
            sketches[i].setParameters(m_sketch.parameters());
        }
        pages.push_back({m_pages[i].name.toStdString(), shown ? &m_sketch : &sketches[i], i == 0 ? &history : nullptr,
                         m_historyRecorder});
    }
    const std::string json = core::toJson(pages, m_shown);
    if (!file.open(QIODevice::WriteOnly) || file.write(json.data(), qint64(json.size())) != qint64(json.size())
        || !file.commit()) {
        if (error) {
            *error = tr("Couldn't save %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    return true;
}

bool Document::save(const QString& path, QString* error)
{
    if (!saveCopy(path, error)) {
        return false;
    }
    m_filePath = path;
    m_savedRevision = m_revision;
    emit fileStateChanged();
    announce(QStringLiteral("doc.save(%1)").arg(pyString(path)));
    return true;
}

bool Document::openRecovered(const QString& copy, const QString& original, QString* error)
{
    if (!open(copy, error)) {
        return false;
    }
    // Unsaved work on `original` (or on an untitled drawing): saving goes there, not to the copy.
    m_filePath = original;
    m_savedRevision = kNeverSaved;
    emit fileStateChanged();
    return true;
}

namespace
{
// The letters' outlines are kept in the file for where the font isn't installed; where it is,
// they're made afresh.
void remakeLetters(core::Sketch& sketch)
{
    std::vector<core::Text> remade;
    for (const auto& [id, t] : sketch.texts()) {
        if (QFontDatabase::hasFamily(QString::fromStdString(t.font))) {
            remade.push_back(t);
        }
    }
    for (core::Text& t : remade) {
        textshapes::update(t, &sketch);
        sketch.setText(t);
    }
}
}  // namespace

bool Document::open(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = tr("Couldn't open %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    std::vector<core::PageData> loaded;
    int shown = 0;
    try {
        loaded = core::pagesFromJson(file.readAll().toStdString(), &shown);
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = tr("Couldn't read %1: %2").arg(path, errorText(e));
        }
        return false;
    }
    for (core::PageData& page : loaded) {
        remakeLetters(page.sketch);
    }
    auto historyOf = [](const std::vector<std::string>& entries) {
        QStringList out;
        for (const std::string& entry : entries) {
            out << QString::fromStdString(entry);
        }
        return out;
    };
    reset(std::move(loaded[static_cast<size_t>(shown)].sketch));
    m_history = historyOf(loaded.front().history);  // (the whole file's: with the first page)
    const int recorder = loaded.front().recorder;
    m_historyRecorder = m_history.empty() ? core::kRecorderVersion : recorder;  // (the oldest part decides)
    // The other pages, kept as they are (each settled when it's shown).
    m_pages.clear();
    for (size_t i = 0; i < loaded.size(); ++i) {
        StoredPage p;
        p.name = loaded[i].name.empty() ? tr("Page %1").arg(i + 1) : QString::fromStdString(loaded[i].name);
        if (static_cast<int>(i) != shown) {
            p.sketch = std::make_shared<const core::Sketch>(std::move(loaded[i].sketch));
        }
        m_pages.push_back(std::move(p));
    }
    m_shown = shown;
    emit pagesChanged();
    if (inTransaction()) {
        m_historyBeforeTransaction = m_history;
        m_pagesBeforeTransaction = m_pages;
        m_shownBeforeTransaction = m_shown;
    }
    m_filePath = path;
    emit fileStateChanged();
    announce(QStringLiteral("doc.open(%1)").arg(pyString(path)));
    return true;
}

bool Document::writeExport(const QString& path, const std::function<std::string()>& make, QString* error)
{
    std::string text;
    try {
        text = make();
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = tr("Couldn't export: %1").arg(errorText(e));
        }
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.data(), qint64(text.size())) != qint64(text.size())
        || !file.commit()) {
        if (error) {
            *error = tr("Couldn't write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    return true;
}

namespace
{
QString pyBool(bool b)
{
    return b ? QStringLiteral("True") : QStringLiteral("False");
}
}  // namespace

bool Document::savePart(const QString& path, const std::vector<core::Id>& items, const std::vector<core::Id>& sublayers,
                        const std::vector<core::Id>& layers, QString* error)
{
    if (!writeExport(path, [&] { return core::toJson(core::merge::extract(m_sketch, items, sublayers, layers)); }, error)) {
        if (error) {
            error->replace(tr("Couldn't export"), tr("Couldn't save that"));
        }
        return false;
    }
    QStringList args{pyString(path)};
    if (!items.empty()) {
        args << QStringLiteral("items=") + Editor::list(m_sketch, items);
    }
    auto names = [&](const std::vector<core::Id>& ids, bool sublayer) {
        QStringList out;
        for (core::Id id : ids) {
            out << (sublayer ? Editor::sublayerName(m_sketch, id) : Editor::layerName(m_sketch, id));
        }
        return QLatin1Char('[') + out.join(QStringLiteral(", ")) + QLatin1Char(']');
    };
    if (!sublayers.empty()) {
        args << QStringLiteral("sublayers=") + names(sublayers, true);
    }
    if (!layers.empty()) {
        args << QStringLiteral("layers=") + names(layers, false);
    }
    announce(QStringLiteral("doc.save_part(%1)").arg(args.join(QStringLiteral(", "))));
    return true;
}

bool Document::exportSvg(const QString& path, const core::exporter::SvgOptions& o, QString* error)
{
    if (!writeExport(path, [&] { return core::exporter::toSvg(m_sketch, o); }, error)) {
        return false;
    }
    announce(QStringLiteral("doc.export_svg(%1, fills=%2, undecorated=%3, construction=%4, margin=%5%6%7%8)")
                 .arg(pyString(path), pyBool(o.fills), pyBool(o.undecorated), pyBool(o.construction),
                      Editor::number(o.margin), o.textAsOutlines ? QStringLiteral(", text_as_outlines=True") : QString(),
                      o.hatchLines ? QStringLiteral(", hatch_lines=True") : QString(),
                      o.dimensions ? QString() : QStringLiteral(", dimensions=False")));
    return true;
}

bool Document::exportDxf(const QString& path, const core::exporter::DxfOptions& o, QString* error)
{
    if (!writeExport(path, [&] { return core::exporter::toDxf(m_sketch, o); }, error)) {
        return false;
    }
    announce(QStringLiteral("doc.export_dxf(%1, styles=%2, construction=%3%4%5%6)")
                 .arg(pyString(path), pyBool(o.styles), pyBool(o.construction),
                      o.fills ? QString() : QStringLiteral(", fills=False"),
                      o.textAsOutlines ? QStringLiteral(", text_as_outlines=True") : QString(),
                      o.dimensions ? QString() : QStringLiteral(", dimensions=False")));
    return true;
}

namespace
{
// The SVG export in pieces, its text cut out to be drawn in its font (see SvgPieces), and its size
// in mm. Hatches as lines: Qt's SVG renderer doesn't draw <pattern>s.
bool exportPieces(const core::Sketch& sketch, const core::exporter::SvgOptions& options,
                  core::exporter::SvgPieces& pieces, QSizeF& mm, QString* error)
{
    core::exporter::SvgOptions o = options;
    o.hatchLines = true;
    o.canvas.reset();
    try {
        pieces = core::exporter::toSvgPieces(sketch, o);
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = Document::tr("Couldn't export: %1").arg(errorText(e));
        }
        return false;
    }
    mm = QSvgRenderer(QByteArray::fromStdString(pieces.svgs.front())).viewBoxF().size();
    if (mm.isEmpty()) {
        if (error) {
            *error = Document::tr("Couldn't export: there's nothing to put on the page");
        }
        return false;
    }
    return true;
}

// Draws the pieces, each followed by its texts in their fonts, `perMm` device pixels to the mm
// (from the painter's top left).
void paintPieces(QPainter& painter, const core::exporter::SvgPieces& pieces, const QSizeF& mm, double perMm)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    const QRectF pageRect(0, 0, mm.width() * perMm, mm.height() * perMm);
    for (size_t i = 0; i < pieces.svgs.size(); ++i) {
        if (i < pieces.clips.size() && !pieces.clips[i].empty()) {
            QPainterPath outline;
            outline.setFillRule(Qt::OddEvenFill);
            for (const auto& loop : pieces.clips[i]) {
                QPolygonF polygon;
                polygon.reserve(static_cast<qsizetype>(loop.size()));
                for (const core::Vec2& p : loop) {
                    polygon << QPointF(p.x * perMm, p.y * perMm);
                }
                outline.addPolygon(polygon);
                outline.closeSubpath();
            }
            painter.save();
            painter.setClipPath(outline, Qt::IntersectClip);
            QSvgRenderer(QByteArray::fromStdString(pieces.svgs[i])).render(&painter, pageRect);
            painter.restore();
            continue;  // (a hatch: no text after it)
        }
        QSvgRenderer(QByteArray::fromStdString(pieces.svgs[i])).render(&painter, pageRect);
        for (const core::exporter::PlacedTextRun& r : pieces.texts[i]) {
            if (r.size <= 0.0 || r.text.empty()) {
                continue;
            }
            // At a 100 px font, scaled down to its size (fonts take whole pixel sizes).
            painter.save();
            painter.scale(perMm, perMm);
            painter.translate(r.x, r.y);
            painter.rotate(r.rotation);
            painter.scale(r.size / 100.0, r.size / 100.0);
            QFont font(QString::fromStdString(r.font));
            font.setPixelSize(100);
            font.setBold(r.bold);
            font.setItalic(r.italic);
            painter.setFont(font);
            painter.setPen(QColor(r.color.r, r.color.g, r.color.b, r.color.a));
            const QString text = QString::fromStdString(r.text);
            const QFontMetricsF metrics(font, painter.device());
            const double extra = r.tracking * 100.0 / r.size;
            // Where it starts: its left end at (x, y), or its middle, or its right end.
            double x = 0.0;
            if (r.align != 0) {
                const QList<uint> letters = text.toUcs4();
                const double width = metrics.horizontalAdvance(text) + extra * std::max<qsizetype>(letters.size() - 1, 0);
                x = -width * r.align / 2.0;
            }
            if (std::abs(r.tracking) < 1e-9) {
                painter.drawText(QPointF(x, 0), text);
            }
            else {
                // Letter by letter, each moved on by its advance and the tracking (QFont's own
                // letter spacing goes by the device's pixels, not the font's).
                for (char32_t c : text.toUcs4()) {
                    const QString letter = QString::fromUcs4(&c, 1);
                    painter.drawText(QPointF(x, 0), letter);
                    x += metrics.horizontalAdvance(letter) + extra;
                }
            }
            painter.restore();
        }
    }
}

QSize pixelsFor(const QSizeF& mm, double dpi)
{
    return QSize(std::max(1, static_cast<int>(std::lround(mm.width() * dpi / 25.4))),
                 std::max(1, static_cast<int>(std::lround(mm.height() * dpi / 25.4))));
}
}  // namespace

bool Document::exportPdf(const QString& path, const core::exporter::SvgOptions& o, QString* error)
{
    // Every page of the drawing, each a page of the PDF (its own size). Empty ones are left out.
    struct Sheet
    {
        core::exporter::SvgPieces pieces;
        QSizeF mm;
    };
    std::vector<Sheet> sheets;
    QString why;
    for (int i = 0; i < pageCount(); ++i) {
        Sheet sheet;
        QString pageWhy;
        if (exportPieces(pageSketch(i), o, sheet.pieces, sheet.mm, &pageWhy)) {
            sheets.push_back(std::move(sheet));
        }
        else if (why.isEmpty()) {
            why = pageCount() > 1 ? tr("%1: %2").arg(pageName(i), pageWhy) : pageWhy;
        }
    }
    if (sheets.empty()) {
        if (error) {
            *error = why;
        }
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = tr("Couldn't write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    {
        QPdfWriter pdf(&file);
        pdf.setTitle(QFileInfo(path).completeBaseName());
        pdf.setCreator(QStringLiteral("Setsquare"));
        pdf.setResolution(1200);
        // Each page exactly its drawing's size (a landscape one as it is, not turned), no margins.
        auto layoutFor = [](const QSizeF& mm) {
            return QPageLayout(QPageSize(mm, QPageSize::Millimeter, QString(), QPageSize::ExactMatch),
                               QPageLayout::Portrait, QMarginsF());
        };
        pdf.setPageLayout(layoutFor(sheets.front().mm));
        QPainter painter;
        if (!painter.begin(&pdf)) {
            if (error) {
                *error = tr("Couldn't write %1").arg(path);
            }
            return false;
        }
        for (size_t i = 0; i < sheets.size(); ++i) {
            if (i > 0) {
                pdf.setPageLayout(layoutFor(sheets[i].mm));
                pdf.newPage();
            }
            // True size: millimetres from the resolution (the page itself is whole points, as Qt
            // writes it, so up to half a point off the drawing's size; the drawing isn't stretched).
            paintPieces(painter, sheets[i].pieces, sheets[i].mm, pdf.resolution() / 25.4);
        }
        painter.end();
    }
    if (!file.commit()) {
        if (error) {
            *error = tr("Couldn't write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    announce(QStringLiteral("doc.export_pdf(%1, fills=%2, undecorated=%3, construction=%4, margin=%5%6%7%8)")
                 .arg(pyString(path), pyBool(o.fills), pyBool(o.undecorated), pyBool(o.construction),
                      Editor::number(o.margin), o.page ? QString() : QStringLiteral(", page=False"),
                      o.textAsOutlines ? QStringLiteral(", text_as_outlines=True") : QString(),
                      o.dimensions ? QString() : QStringLiteral(", dimensions=False")));
    return true;
}

QSize Document::exportImageSize(const core::exporter::SvgOptions& o, double dpi) const
{
    core::exporter::SvgPieces pieces;
    QSizeF mm;
    if (!exportPieces(m_sketch, o, pieces, mm, nullptr)) {
        return {};
    }
    return pixelsFor(mm, dpi);
}

bool Document::exportImage(const QString& path, const core::exporter::SvgOptions& o, const ImageOptions& image,
                           QString* error)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool jpeg = suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg");
    if (!jpeg && suffix != QStringLiteral("png")) {
        if (error) {
            *error = tr("Couldn't export: an image is .png, .jpg or .jpeg, not .%1").arg(suffix);
        }
        return false;
    }
    if (!(image.dpi >= 1.0 && image.dpi <= 10000.0)) {
        if (error) {
            *error = tr("Couldn't export: the resolution has to be between 1 and 10000 dpi");
        }
        return false;
    }
    core::exporter::SvgPieces pieces;
    QSizeF mm;
    core::exporter::SvgOptions sealed = o;
    sealed.fillSeal = 25.4 / image.dpi;  // (a pixel: fills that meet leave no seam)
    if (!exportPieces(m_sketch, sealed, pieces, mm, error)) {
        return false;
    }
    const QSize pixels = pixelsFor(mm, image.dpi);
    if (pixels.width() > kMaxImageSide || pixels.height() > kMaxImageSide
        || qint64(pixels.width()) * pixels.height() > kMaxImagePixels) {
        if (error) {
            *error = tr("Couldn't export: %1 × %2 pixels is too big (at most %3 pixels a side, and %4 million in all). "
                        "Try a lower resolution.")
                         .arg(pixels.width())
                         .arg(pixels.height())
                         .arg(kMaxImageSide)
                         .arg(kMaxImagePixels / 1000000);
        }
        return false;
    }
    QImage picture(pixels, QImage::Format_ARGB32_Premultiplied);
    if (picture.isNull()) {
        if (error) {
            *error = tr("Couldn't export: not enough memory for %1 × %2 pixels").arg(pixels.width()).arg(pixels.height());
        }
        return false;
    }
    // (A JPEG has no transparency: white behind it. A page's own colour is drawn over this anyway.)
    picture.fill(image.transparent && !jpeg ? QColor(Qt::transparent) : QColor(Qt::white));
    const int perMetre = static_cast<int>(std::lround(image.dpi / 0.0254));
    picture.setDotsPerMeterX(perMetre);  // (so it prints at true size)
    picture.setDotsPerMeterY(perMetre);
    {
        QPainter painter(&picture);
        paintPieces(painter, pieces, mm, image.dpi / 25.4);
    }
    if (jpeg) {
        picture = picture.convertToFormat(QImage::Format_RGB32);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = tr("Couldn't write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    QImageWriter writer(&file, jpeg ? QByteArrayLiteral("jpg") : QByteArrayLiteral("png"));
    if (jpeg) {
        writer.setQuality(std::clamp(image.quality, 1, 100));
    }
    if (!writer.write(picture) || !file.commit()) {
        if (error) {
            *error = tr("Couldn't write %1: %2")
                         .arg(path, writer.error() != QImageWriter::UnknownError ? writer.errorString() : file.errorString());
        }
        return false;
    }
    announce(QStringLiteral("doc.export_image(%1, dpi=%2, fills=%3, undecorated=%4, construction=%5, margin=%6%7%8%9)")
                 .arg(pyString(path), Editor::number(image.dpi), pyBool(o.fills), pyBool(o.undecorated),
                      pyBool(o.construction), Editor::number(o.margin),
                      o.page ? QString() : QStringLiteral(", page=False"),
                      o.dimensions ? QString() : QStringLiteral(", dimensions=False"),
                      (image.transparent && !jpeg ? QStringLiteral(", transparent=True") : QString())
                          + (jpeg && image.quality != 92 ? QStringLiteral(", quality=%1").arg(image.quality) : QString())));
    return true;
}
void Document::newSketch()
{
    reset();
    m_filePath.clear();
    emit fileStateChanged();
    announce(QStringLiteral("doc.new()"));
}

// ---------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------

QString Document::pageName(int index) const
{
    return index >= 0 && index < pageCount() ? m_pages[static_cast<size_t>(index)].name : QString();
}

core::Id Document::newPageId() const
{
    core::Id top = m_sketch.pageId();
    for (const StoredPage& p : m_pages) {
        if (p.sketch) {
            top = std::max(top, p.sketch->pageId());
        }
    }
    return top + 1;
}

void Document::stashShown()
{
    StoredPage& p = m_pages[static_cast<size_t>(m_shown)];
    p.sketch = std::make_shared<const core::Sketch>(std::move(m_sketch));
    m_sketch = {};
}

void Document::bringOut(int index, std::vector<core::Parameter> shared, QString* error)
{
    StoredPage& p = m_pages[static_cast<size_t>(index)];
    m_sketch = *p.sketch;
    p.sketch.reset();
    m_shown = index;
    // The shared parameters, as they are now, worked out here.
    m_sketch.setParameters(std::move(shared));
    try {
        core::parameters::update(m_sketch);
    }
    catch (const core::SketchError& e) {
        if (error) {
            *error = tr("On %1 the parameters don't work out: %2").arg(p.name, errorText(e));
        }
    }
    resolve();
}

void Document::pageEdit(const std::function<void()>& change)
{
    if (inTransaction()) {
        change();
        m_transactionChanged = true;
    }
    else {
        pushUndo(m_sketch, m_history);  // (with the pages as they are: change them after)
        change();
    }
    emit pagesChanged();
    notifyChanged();
}

void Document::forOtherPages(const std::function<void(core::Sketch&)>& change)
{
    for (size_t i = 0; i < m_pages.size(); ++i) {
        if (static_cast<int>(i) == m_shown || !m_pages[i].sketch) {
            continue;
        }
        core::Sketch s = *m_pages[i].sketch;
        change(s);
        m_pages[i].sketch = std::make_shared<const core::Sketch>(std::move(s));
    }
}

core::Sketch Document::pageSketch(int index) const
{
    if (index == m_shown || index < 0 || index >= pageCount()) {
        return m_sketch;
    }
    core::Sketch s = *m_pages[static_cast<size_t>(index)].sketch;
    s.setParameters(m_sketch.parameters());
    try {
        core::parameters::update(s);
    }
    catch (const core::SketchError&) {
        // (as it was left)
    }
    settle(s);
    return s;
}

bool Document::showPage(int index, QString* error)
{
    if (index < 0 || index >= pageCount()) {
        if (error) {
            *error = tr("There's no page %1").arg(index + 1);
        }
        return false;
    }
    if (index == m_shown) {
        return true;
    }
    if (isDragging()) {
        if (error) {
            *error = tr("Finish the drag first");
        }
        return false;
    }
    std::vector<core::Parameter> shared = m_sketch.parameters();
    stashShown();
    bringOut(index, std::move(shared), error);
    emit pagesChanged();
    notifyChanged();
    recordShown();
    return true;
}

void Document::recordShown()
{
    // (In the history, so replaying it puts what follows on this page; a run of them is one.)
    const QString line = QStringLiteral("doc.show_page(%1)").arg(pyString(pageName(m_shown)));
    if (!m_history.isEmpty() && m_history.back().startsWith(QStringLiteral("doc.show_page("))) {
        m_history.back() = line;
        if (m_silence == 0) {
            emit recorded(line);
        }
        return;
    }
    record(line);
}

namespace
{
bool samePageName(const QString& a, const QString& b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}
}  // namespace

int Document::addPage(const QString& name, QString* error)
{
    QString n = name.trimmed();
    if (n.isEmpty()) {
        for (int k = pageCount() + 1;; ++k) {
            n = tr("Page %1").arg(k);
            if (std::ranges::none_of(m_pages, [&](const StoredPage& p) { return samePageName(p.name, n); })) {
                break;
            }
        }
    }
    else if (std::ranges::any_of(m_pages, [&](const StoredPage& p) { return samePageName(p.name, n); })) {
        if (error) {
            *error = tr("There's already a page called %1").arg(n);
        }
        return -1;
    }
    if (isDragging()) {
        return -1;
    }
    const int at = m_shown + 1;
    pageEdit([&] {
        core::Sketch fresh;
        fresh.ensureOrigin();
        fresh.setPageId(newPageId());
        std::vector<core::Parameter> shared = m_sketch.parameters();
        stashShown();
        m_pages.insert(m_pages.begin() + at, StoredPage{n, std::make_shared<const core::Sketch>(std::move(fresh))});
        bringOut(at, std::move(shared), nullptr);
    });
    record(QStringLiteral("doc.add_page(%1)").arg(pyString(n)));
    return at;
}

int Document::duplicatePage(int index, QString* error)
{
    if (index < 0 || index >= pageCount() || isDragging()) {
        if (error) {
            *error = tr("There's no page %1").arg(index + 1);
        }
        return -1;
    }
    QString n;
    for (int k = 1;; ++k) {
        n = k == 1 ? tr("%1 copy").arg(pageName(index)) : tr("%1 copy %2").arg(pageName(index)).arg(k);
        if (std::ranges::none_of(m_pages, [&](const StoredPage& p) { return samePageName(p.name, n); })) {
            break;
        }
    }
    const int at = index + 1;
    pageEdit([&] {
        core::Sketch copy = index == m_shown ? m_sketch : *m_pages[static_cast<size_t>(index)].sketch;
        copy.setPageId(newPageId());  // (its driven parameters stay the original's: measured there)
        std::vector<core::Parameter> shared = m_sketch.parameters();
        stashShown();
        m_pages.insert(m_pages.begin() + at, StoredPage{n, std::make_shared<const core::Sketch>(std::move(copy))});
        bringOut(at, std::move(shared), nullptr);
    });
    record(QStringLiteral("doc.duplicate_page(%1)").arg(pyString(pageName(index))));
    return at;
}

bool Document::renamePage(int index, const QString& name, QString* error)
{
    const QString n = name.trimmed();
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (index < 0 || index >= pageCount()) {
        return fail(tr("There's no page %1").arg(index + 1));
    }
    if (n.isEmpty()) {
        return fail(tr("A page needs a name"));
    }
    if (n == m_pages[static_cast<size_t>(index)].name) {
        return true;
    }
    for (int i = 0; i < pageCount(); ++i) {
        if (i != index && samePageName(m_pages[static_cast<size_t>(i)].name, n)) {
            return fail(tr("There's already a page called %1").arg(n));
        }
    }
    const QString was = m_pages[static_cast<size_t>(index)].name;
    pageEdit([&] { m_pages[static_cast<size_t>(index)].name = n; });
    record(QStringLiteral("doc.rename_page(%1, %2)").arg(pyString(was), pyString(n)));
    return true;
}

bool Document::deletePage(int index, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (index < 0 || index >= pageCount()) {
        return fail(tr("There's no page %1").arg(index + 1));
    }
    if (pageCount() == 1) {
        return fail(tr("A drawing has at least one page"));
    }
    if (isDragging()) {
        return fail(tr("Finish the drag first"));
    }
    const QString was = pageName(index);
    pageEdit([&] {
        const core::Id gone = index == m_shown ? m_sketch.pageId() : m_pages[static_cast<size_t>(index)].sketch->pageId();
        if (index == m_shown) {
            // (another shown first: the one before it, or after)
            std::vector<core::Parameter> shared = m_sketch.parameters();
            stashShown();
            bringOut(index > 0 ? index - 1 : index + 1, std::move(shared), nullptr);
        }
        m_pages.erase(m_pages.begin() + index);
        if (m_shown > index) {
            --m_shown;
        }
        // Parameters measured on it: plain values from now on (what they last measured).
        std::vector<core::Parameter> shared = m_sketch.parameters();
        for (core::Parameter& p : shared) {
            if (p.source != core::kNoId && p.sourcePage == gone) {
                p.source = core::kNoId;
                p.expression = QString::number(p.value, 'g', 12).toStdString();
            }
        }
        m_sketch.setParameters(std::move(shared));
    });
    record(QStringLiteral("doc.delete_page(%1)").arg(pyString(was)));
    return true;
}

bool Document::movePage(int from, int to, QString* error)
{
    if (from < 0 || from >= pageCount() || to < 0 || to >= pageCount()) {
        if (error) {
            *error = tr("There's no such page");
        }
        return false;
    }
    if (from == to) {
        return true;
    }
    const QString name = pageName(from);
    pageEdit([&] {
        const QString shownName = pageName(m_shown);
        StoredPage p = std::move(m_pages[static_cast<size_t>(from)]);
        m_pages.erase(m_pages.begin() + from);
        m_pages.insert(m_pages.begin() + to, std::move(p));
        for (int i = 0; i < pageCount(); ++i) {
            if (m_pages[static_cast<size_t>(i)].name == shownName) {
                m_shown = i;  // (the one shown, wherever it is now)
            }
        }
    });
    record(QStringLiteral("doc.move_page(%1, %2)").arg(pyString(name)).arg(to));
    return true;
}

bool Document::importPages(const QString& path, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (isDragging()) {
        return fail(tr("Finish the drag first"));
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return fail(tr("Couldn't open %1: %2").arg(path, file.errorString()));
    }
    std::vector<core::PageData> loaded;
    try {
        loaded = core::pagesFromJson(file.readAll().toStdString());
    }
    catch (const core::SketchError& e) {
        return fail(tr("Couldn't read %1: %2").arg(path, errorText(e)));
    }
    // Pages of their own here: new ids (and the parameters measured on them, measured there still).
    std::map<core::Id, core::Id> ids;
    core::Id next = newPageId();
    for (core::PageData& page : loaded) {
        ids[page.sketch.pageId()] = next;
        page.sketch.setPageId(next++);
        remakeLetters(page.sketch);
    }
    std::vector<core::Parameter> theirs = loaded.front().sketch.parameters();
    for (core::Parameter& p : theirs) {
        if (p.source != core::kNoId) {
            if (const auto it = ids.find(p.sourcePage); it != ids.end()) {
                p.sourcePage = it->second;
            }
        }
    }
    // Theirs join the drawing's; those it shares by name are the drawing's.
    std::vector<core::Parameter> shared = m_sketch.parameters();
    for (const core::Parameter& p : theirs) {
        if (core::parameters::find(m_sketch, p.name) < 0) {
            shared.push_back(p);
        }
    }
    const QString base = QFileInfo(path).completeBaseName();
    std::vector<StoredPage> pages;
    for (size_t i = 0; i < loaded.size(); ++i) {
        QString n = loaded.size() == 1 ? base
                                       : QStringLiteral("%1 - %2").arg(base, loaded[i].name.empty() ? tr("Page %1").arg(i + 1)
                                                                                           : QString::fromStdString(loaded[i].name));
        const QString wanted = n;
        for (int k = 2; std::ranges::any_of(m_pages, [&](const StoredPage& p) { return samePageName(p.name, n); })
                        || std::ranges::any_of(pages, [&](const StoredPage& p) { return samePageName(p.name, n); });
             ++k) {
            n = QStringLiteral("%1 (%2)").arg(wanted).arg(k);
        }
        pages.push_back({n, std::make_shared<const core::Sketch>(std::move(loaded[i].sketch))});
    }
    const int at = m_shown + 1;
    pageEdit([&] {
        stashShown();
        m_pages.insert(m_pages.begin() + at, pages.begin(), pages.end());
        bringOut(at, std::move(shared), error);
    });
    record(QStringLiteral("doc.import_pages(%1)").arg(pyString(path)));
    return true;
}