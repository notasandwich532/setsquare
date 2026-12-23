#include "Merge.h"

#include "Expression.h"
#include "Groups.h"
#include "Parameters.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <functional>
#include <optional>
#include <set>

namespace core::merge
{

namespace
{

std::string lower(std::string s)
{
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// `name`, or with " (2)", " (3)"... if a layer (or sublayer) is called that already.
std::string unique(const std::string& name, const std::set<std::string>& taken)
{
    std::string out = name.empty() ? std::string("Imported") : name;
    for (int k = 2; taken.contains(lower(out)); ++k) {
        out = name + " (" + std::to_string(k) + ")";
    }
    return out;
}

std::set<std::string> layerNames(const Sketch& s)
{
    std::set<std::string> names;
    for (const Layer& l : s.layers()) {
        names.insert(lower(l.name));
    }
    return names;
}

std::set<std::string> sublayerNames(const Sketch& s)
{
    std::set<std::string> names;
    for (const Sublayer& l : s.sublayers()) {
        names.insert(lower(l.name));
    }
    return names;
}

// Marks a sublayer as its layer's own for annotations.
void markAnnotations(Sketch& s, Id sublayer)
{
    std::vector<Sublayer> all = s.sublayers();
    for (Sublayer& l : all) {
        if (l.id == sublayer) {
            l.annotations = true;
        }
    }
    s.setSublayers(std::move(all), s.activeSublayer());
}

// A layer's sublayer for annotations, made if it hasn't one. (Leaves the active sublayer as it was.)
Id annotationSublayerOf(Sketch& s, Id layer)
{
    if (const Id existing = s.annotationSublayer(layer); existing != kNoId) {
        return existing;
    }
    const Id active = s.activeSublayer();
    s.setActiveLayer(layer);
    const Id made = s.addSublayer(unique("Annotations", sublayerNames(s)));
    markAnnotations(s, made);
    s.setActiveSublayer(active);
    return made;
}

// Whether anything is in the sublayer (geometry, constraints, texts, annotations).
bool hasItems(const Sketch& s, Id sublayer, const std::set<Id>* keep)
{
    auto kept = [&](Id id) { return !keep || keep->contains(id); };
    return std::ranges::any_of(s.entities(), [&](const auto& kv) {
               return kv.second.sublayer == sublayer && !s.isReference(kv.first) && kept(kv.first);
           })
        || std::ranges::any_of(s.texts(), [&](const auto& kv) { return kv.second.sublayer == sublayer && kept(kv.first); })
        || std::ranges::any_of(s.drawnDimensions(),
                               [&](const auto& kv) { return kv.second.sublayer == sublayer && kept(kv.first); });
}

// Copying `from`'s items into `to`, every id anew.
class Copier
{
public:
    Copier(Sketch& to, const Sketch& from, const std::set<Id>* keep, std::map<Id, Id> sublayers, Vec2 shift, bool moved,
           Report& report)
        : m_to(to)
        , m_from(from)
        , m_keep(keep)
        , m_sublayers(std::move(sublayers))
        , m_shift(shift)
        , m_moved(moved)
        , m_report(report)
    {}

    void run()
    {
        makeFrames();
        m_offset = m_to.highestId();
        entities();
        strokes();
        constraints();
        fills();
        texts();
        drawnDimensions();
        images();
    }

private:
    Sketch& m_to;
    const Sketch& m_from;
    const std::set<Id>* m_keep;
    std::map<Id, Id> m_sublayers;  // from's -> to's
    Vec2 m_shift;
    bool m_moved;
    Report& m_report;
    Id m_offset = 0;
    std::set<Id> m_made;  // from's ids copied

    // What stands for the origin and axes in each layer it goes into (moved: its own).
    struct Frame
    {
        Id origin = kNoId, xAxis = kNoId, yAxis = kNoId;
        std::map<Id, Id> page;  // its page's frame (corners, edges) -> what stands for it here
    };
    std::map<Id, Frame> m_frames;  // by to's layer

    bool kept(Id id) const { return !m_keep || m_keep->contains(id); }
    Id sublayerFor(Id fromSublayer) const
    {
        const auto it = m_sublayers.find(fromSublayer);
        return it != m_sublayers.end() ? it->second : m_to.activeSublayer();
    }
    Id layerFor(Id fromSublayer) const { return m_to.layerOfSublayer(sublayerFor(fromSublayer)); }
    Id layerForLayer(Id fromLayer) const
    {
        for (Id sub : m_from.sublayersOf(fromLayer)) {
            if (m_sublayers.contains(sub)) {
                return layerFor(sub);
            }
        }
        return m_to.activeLayer();
    }
    Vec2 moved(double x, double y) const { return {x + m_shift.x, y + m_shift.y}; }

    // An id of `from` as it is in `to` (kNoId: not there). References to its origin and axes, in
    // the layer of `sublayer` (from's).
    Id map(Id id, Id fromSublayer) const
    {
        if (id == kNoId) {
            return kNoId;
        }
        if (m_from.isOrigin(id) || m_from.isAxis(id)) {
            if (!m_moved) {  // (the drawing's own, where it was)
                return m_from.isOrigin(id) ? m_to.origin() : id == m_from.xAxis() ? m_to.xAxis() : m_to.yAxis();
            }
            const Frame& f = frameFor(layerFor(fromSublayer));
            return m_from.isOrigin(id) ? f.origin : id == m_from.xAxis() ? f.xAxis : f.yAxis;
        }
        if (m_from.isPageFrame(id)) {
            // The page's frame: the drawing's (left where it was, on a page the same), else what
            // stands for it in that layer.
            if (pageMapsDirectly()) {
                for (size_t i = 0; i < 4; ++i) {
                    if (m_from.pageCorners()[i] == id) {
                        return m_to.pageCorners()[i];
                    }
                    if (m_from.pageEdges()[i] == id) {
                        return m_to.pageEdges()[i];
                    }
                }
                return kNoId;
            }
            const Frame& f = frameFor(layerFor(fromSublayer));
            const auto it = f.page.find(id);
            return it != f.page.end() ? it->second : kNoId;
        }
        return m_made.contains(id) ? id + m_offset : kNoId;
    }
    const Frame& frameFor(Id layer) const
    {
        static const Frame none;
        const auto it = m_frames.find(layer);
        return it != m_frames.end() ? it->second : none;
    }
    std::vector<Id> mapAll(const std::vector<Id>& ids, Id fromSublayer, bool* missing) const
    {
        std::vector<Id> out;
        for (Id id : ids) {
            const Id m = map(id, fromSublayer);
            if (m == kNoId) {
                *missing = true;
            }
            out.push_back(m);
        }
        return out;
    }

    // Gradients' geometry, as it is in `to` (what isn't there: none).
    Gradient mapped(Gradient g, Id fromSublayer) const
    {
        g.start = map(g.start, fromSublayer);
        g.end = map(g.end, fromSublayer);
        g.shape = map(g.shape, fromSublayer);
        g.focal = map(g.focal, fromSublayer);
        return g;
    }

    // Whether what's on its page's frame goes onto the drawing's: left where it was, onto a page the
    // same as its.
    bool pageMapsDirectly() const
    {
        return !m_moved && m_from.page() && m_to.page() && m_from.page()->rect() == m_to.page()->rect();
    }

    // The sublayers (of from's) whose items use what `isReference` says (its origin and axes, or its
    // page's frame).
    std::set<Id> usersOfReferences(const std::function<bool(Id)>& isReference) const
    {
        std::set<Id> out;
        auto refers = [&](const std::vector<Id>& ids) { return std::ranges::any_of(ids, isReference); };
        for (const auto& [id, e] : m_from.entities()) {
            if (!m_from.isReference(id) && kept(id) && refers(m_from.definingPoints(id))) {
                out.insert(e.sublayer);
            }
        }
        for (const auto& [id, c] : m_from.constraints()) {
            if (refers(c.refs) && std::ranges::all_of(c.refs, [&](Id r) { return m_from.isReference(r) || kept(r); })) {
                out.insert(c.sublayer);
            }
        }
        for (const auto& [id, f] : m_from.fills()) {
            if (f.gradient.active() && refers(f.gradient.refs()) && kept(id)) {
                out.insert(m_from.sublayersOf(f.layer).front());
            }
        }
        for (const auto& [id, d] : m_from.drawnDimensions()) {
            if (refers(d.refs) && kept(id)) {
                out.insert(d.sublayer);
            }
        }
        for (const auto& [id, t] : m_from.texts()) {
            if (refers({t.anchor}) && kept(id)) {
                out.insert(t.sublayer);
            }
        }
        auto gradientRefers = [&](const Gradient& g) { return g.active() && refers(g.refs()); };
        for (const auto& [id, st] : m_from.strokes()) {
            if (gradientRefers(st.gradient) && kept(id)) {
                out.insert(m_from.entity(id).sublayer);
            }
        }
        return out;
    }

    // What stands for the origin and axes: the drawing's own (left where it was), or a point of its
    // own in each layer (moved), with level and upright construction lines through it if the axes
    // are used, held together.
    void makeFrames()
    {
        makeOrigins();
        makePageFrames();
    }

    // What stands for its page's frame, where it isn't the drawing's: in each layer that uses it,
    // construction corners and edges where its page was: fixed, as a page is (left where it was);
    // moved, held together and level (with what stands for its origin there, if anything does), to
    // be put where it's wanted.
    void makePageFrames()
    {
        if (!m_from.page() || pageMapsDirectly()) {
            return;
        }
        const std::set<Id> users = usersOfReferences([&](Id r) { return m_from.isPageFrame(r); });
        const Id active = m_to.activeSublayer();
        for (Id sub : users) {
            const Id layer = layerFor(sub);
            Frame& f = m_frames[layer];
            if (!f.page.empty()) {
                continue;
            }
            m_to.setActiveSublayer(sublayerFor(sub));
            for (Id corner : m_from.pageCorners()) {
                const Vec2 at = moved(m_from.point(corner).x, m_from.point(corner).y);
                const Id p = m_to.addPoint(at.x, at.y);
                m_to.entity(p).construction = true;
                m_to.entity(p).fixed = !m_moved;
                f.page[corner] = p;
                m_report.standIns.push_back(p);
            }
            std::vector<Id> edges;
            for (Id edge : m_from.pageEdges()) {
                const Line& l = m_from.line(edge);
                const Id made = m_to.addLine(f.page.at(l.p1), f.page.at(l.p2));
                m_to.entity(made).construction = true;
                f.page[edge] = made;
                edges.push_back(made);
                m_report.standIns.push_back(made);
            }
            if (m_moved) {
                m_to.addConstraint(ConstraintType::Horizontal, {edges.front()});
                std::vector<Id> together = edges;
                if (f.origin != kNoId) {
                    together.push_back(f.origin);  // (and its axes' lines, in a group with it)
                }
                group::create(m_to, together);
            }
            ++m_report.pageFrames;
        }
        m_to.setActiveSublayer(active);
    }

    void makeOrigins()
    {
        const std::set<Id> users = usersOfReferences([&](Id r) { return m_from.isOrigin(r) || m_from.isAxis(r); });
        if (users.empty()) {
            return;
        }
        if (!m_moved) {
            m_to.ensureOrigin();
            for (Id sub : users) {
                m_frames[layerFor(sub)] = {m_to.origin(), m_to.xAxis(), m_to.yAxis(), {}};
            }
            return;
        }
        auto axesUsed = [&] {
            auto refersAxis = [&](const std::vector<Id>& ids) {
                return std::ranges::any_of(ids, [&](Id r) { return m_from.isAxis(r); });
            };
            return std::ranges::any_of(m_from.constraints(), [&](const auto& kv) { return refersAxis(kv.second.refs); })
                || std::ranges::any_of(m_from.drawnDimensions(), [&](const auto& kv) { return refersAxis(kv.second.refs); });
        }();
        // Its extent (with the origin), for the axes' lines to reach across.
        double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        for (const auto& [id, e] : m_from.entities()) {
            if (const auto* p = std::get_if<Point>(&e.geom); p && !m_from.isReference(id) && kept(id)) {
                x0 = std::min(x0, p->x);
                x1 = std::max(x1, p->x);
                y0 = std::min(y0, p->y);
                y1 = std::max(y1, p->y);
            }
        }
        if (x1 - x0 < 1e-9) {
            x1 = 10;
        }
        if (y1 - y0 < 1e-9) {
            y1 = 10;
        }
        const Id active = m_to.activeSublayer();
        for (Id sub : users) {
            const Id layer = layerFor(sub);
            if (m_frames.contains(layer)) {
                continue;
            }
            m_to.setActiveSublayer(sublayerFor(sub));
            Frame f;
            f.origin = m_to.addPoint(m_shift.x, m_shift.y);
            m_report.standIns.push_back(f.origin);
            if (axesUsed) {
                // An end at the origin is the point standing for it; else a point of its own.
                auto end = [&](double x, double y) {
                    if (x == 0 && y == 0) {
                        return f.origin;
                    }
                    const Id p = m_to.addPoint(m_shift.x + x, m_shift.y + y);
                    m_to.entity(p).construction = true;
                    m_report.standIns.push_back(p);
                    return p;
                };
                f.xAxis = m_to.addLine(end(x0, 0), end(x1, 0));
                f.yAxis = m_to.addLine(end(0, y0), end(0, y1));
                for (Id id : {f.xAxis, f.yAxis}) {
                    m_to.entity(id).construction = true;
                    m_report.standIns.push_back(id);
                }
                m_to.addConstraint(ConstraintType::Horizontal, {f.xAxis});
                group::create(m_to, {f.xAxis, f.yAxis, f.origin});
            }
            m_frames[layer] = f;
            m_report.origins.push_back(f.origin);
        }
        m_to.setActiveSublayer(active);
    }

    void entities()
    {
        // Points first: curves are built on them.
        for (const bool points : {true, false}) {
            for (const auto& [id, e] : m_from.entities()) {
                if ((e.kind() == EntityKind::Point) != points || m_from.isReference(id) || !kept(id)) {
                    continue;
                }
                Entity x = e;
                x.id = id + m_offset;
                x.sublayer = sublayerFor(e.sublayer);
                x.projectedFrom = m_made.contains(e.projectedFrom) ? e.projectedFrom + m_offset : kNoId;
                bool missing = false;
                auto at = [&](Id p) {
                    const Id m = map(p, e.sublayer);
                    missing = missing || m == kNoId;
                    return m;
                };
                std::visit(
                    [&](auto& g) {
                        using T = std::decay_t<decltype(g)>;
                        if constexpr (std::is_same_v<T, Point>) {
                            const Vec2 p = moved(g.x, g.y);
                            g = Point{p.x, p.y};
                        }
                        else if constexpr (std::is_same_v<T, Line>) {
                            g.p1 = at(g.p1);
                            g.p2 = at(g.p2);
                        }
                        else if constexpr (std::is_same_v<T, Circle>) {
                            g.center = at(g.center);
                        }
                        else if constexpr (std::is_same_v<T, Arc>) {
                            g.center = at(g.center);
                            g.start = at(g.start);
                            g.end = at(g.end);
                        }
                        else if constexpr (std::is_same_v<T, Ellipse>) {
                            g.center = at(g.center);
                            g.major = at(g.major);
                            g.minor = at(g.minor);
                        }
                        else if constexpr (std::is_same_v<T, EllipseArc>) {
                            g.center = at(g.center);
                            g.major = at(g.major);
                            g.minor = at(g.minor);
                            g.start = at(g.start);
                            g.end = at(g.end);
                        }
                        else if constexpr (std::is_same_v<T, Involute>) {
                            g.center = at(g.center);
                            g.base = at(g.base);
                            g.end = at(g.end);
                            if (g.isPiece()) {
                                g.start = at(g.start);
                            }
                        }
                        else if constexpr (std::is_same_v<T, Spline>) {
                            for (Id& p : g.points) {
                                p = at(p);
                            }
                            if (g.isPiece()) {
                                g.start = at(g.start);
                                g.end = at(g.end);
                            }
                        }
                    },
                    x.geom);
                if (missing) {
                    continue;  // (built on what isn't coming)
                }
                m_to.insertEntity(x);
                m_made.insert(id);
                m_report.ids[id] = x.id;
                if (!points) {
                    ++m_report.curves;
                }
            }
        }
    }

    void strokes()
    {
        for (const auto& [id, style] : m_from.strokes()) {
            if (!m_made.contains(id)) {
                continue;
            }
            StrokeStyle s = style;
            s.gradient = mapped(s.gradient, m_from.entity(id).sublayer);
            m_to.setStroke(id + m_offset, s);
        }
    }

    void constraints()
    {
        for (const auto& [id, c] : m_from.constraints()) {
            bool missing = false;
            Constraint x = c;
            x.refs = mapAll(c.refs, c.sublayer, &missing);
            if (missing) {
                // On what isn't coming (when part of a drawing is taken), or isn't there (a page).
                if (std::ranges::all_of(c.refs, [&](Id r) { return m_made.contains(r) || m_from.isReference(r); })) {
                    ++m_report.dropped;
                }
                continue;
            }
            x.id = id + m_offset;
            x.sublayer = sublayerFor(c.sublayer);
            x.texts.clear();  // (once they're in: see texts())
            try {
                m_to.insertConstraint(x);
            }
            catch (const SketchError&) {
                ++m_report.dropped;  // (what it was on isn't what it was: say, an axis no longer level)
                continue;
            }
            m_made.insert(id);
            m_report.ids[id] = x.id;
            ++m_report.constraints;
        }
    }

    void fills()
    {
        for (const auto& [id, f] : m_from.fills()) {
            const bool outlined = !f.boundary.empty()
                && std::ranges::all_of(f.boundary, [&](Id c) { return m_made.contains(c); });
            if (m_keep && !m_keep->contains(id) && !outlined) {
                continue;
            }
            Fill x = f;
            x.id = id + m_offset;
            x.layer = layerForLayer(f.layer);
            x.boundary.clear();
            for (Id c : f.boundary) {
                if (m_made.contains(c)) {
                    x.boundary.push_back(c + m_offset);
                }
            }
            const Vec2 seed = moved(f.seed.x, f.seed.y);
            x.seed = Point{seed.x, seed.y};
            x.gradient = mapped(f.gradient, m_from.sublayersOf(f.layer).front());
            m_to.insertFill(x);
            m_made.insert(id);
            m_report.ids[id] = x.id;
            ++m_report.fills;
        }
    }

    void texts()
    {
        // Originals first: a pattern's copies are of them.
        for (const bool copies : {false, true}) {
            for (const auto& [id, t] : m_from.texts()) {
                if (t.isPatternCopy() != copies) {
                    continue;
                }
                const bool wanted = copies ? m_made.contains(t.copyOf) && m_made.contains(t.copyFeature) : kept(id);
                if (!wanted) {
                    continue;
                }
                Text x = t;
                x.id = id + m_offset;
                x.sublayer = sublayerFor(t.sublayer);
                bool missing = false;
                x.anchor = map(t.anchor, t.sublayer);
                missing = x.anchor == kNoId;
                if (t.path != kNoId) {
                    x.path = map(t.path, t.sublayer);
                    x.pathMore = mapAll(t.pathMore, t.sublayer, &missing);
                    missing = missing || x.path == kNoId;
                }
                if (t.inBox()) {
                    x.boxSide = map(t.boxSide, t.sublayer);
                    x.boxCorner = map(t.boxCorner, t.sublayer);
                    missing = missing || x.boxSide == kNoId || x.boxCorner == kNoId;
                }
                if (copies) {
                    x.copyOf = t.copyOf + m_offset;
                    x.copyFeature = t.copyFeature + m_offset;
                }
                x.gradient = mapped(t.gradient, t.sublayer);
                x.layoutKey = 0;
                if (missing) {
                    continue;
                }
                try {
                    m_to.insertText(x);
                }
                catch (const SketchError&) {
                    continue;
                }
                m_made.insert(id);
                m_report.ids[id] = x.id;
                ++m_report.texts;
            }
        }
        // Patterns' texts, now they're in.
        for (const auto& [id, c] : m_from.constraints()) {
            if (c.texts.empty() || !m_made.contains(id)) {
                continue;
            }
            std::vector<Id> texts;
            for (Id t : c.texts) {
                if (m_made.contains(t)) {
                    texts.push_back(t + m_offset);
                }
            }
            m_to.setConstraintTexts(id + m_offset, std::move(texts));
        }
    }

    void drawnDimensions()
    {
        for (const auto& [id, d] : m_from.drawnDimensions()) {
            // Chosen, or (taking part of a drawing) on what's coming.
            if (m_keep && !m_keep->contains(id)
                && (d.refs.empty() || !std::ranges::all_of(d.refs, [&](Id r) { return m_made.contains(r) || m_from.isReference(r); }))) {
                continue;
            }
            bool missing = false;
            DrawnDimension x = d;
            x.refs = mapAll(d.refs, d.sublayer, &missing);
            if (missing) {
                ++m_report.dropped;
                continue;
            }
            x.id = id + m_offset;
            x.sublayer = sublayerFor(d.sublayer);
            const Vec2 tip = moved(d.tip.x, d.tip.y);
            x.tip = Point{tip.x, tip.y};
            try {
                m_to.insertDrawnDimension(x);
            }
            catch (const SketchError&) {
                ++m_report.dropped;
                continue;
            }
            m_made.insert(id);
            m_report.ids[id] = x.id;
            ++m_report.annotations;
        }
    }

    void images()
    {
        for (const auto& [id, im] : m_from.images()) {
            if (!kept(id)) {
                continue;
            }
            Image x = im;
            x.id = id + m_offset;
            x.layer = layerForLayer(im.layer);
            const Vec2 c = moved(im.x, im.y);
            x.x = c.x;
            x.y = c.y;
            m_to.insertImage(x);
            m_made.insert(id);
            m_report.ids[id] = x.id;
            ++m_report.images;
        }
    }
};

// The sublayers (and layers) that have something to bring.
std::vector<Id> usedSublayers(const Sketch& s, const std::set<Id>* keep)
{
    std::vector<Id> out;
    for (const Sublayer& l : s.sublayers()) {
        if (hasItems(s, l.id, keep)) {
            out.push_back(l.id);
        }
    }
    return out;
}

bool layerUsed(const Sketch& s, Id layer, const std::vector<Id>& sublayers, const std::set<Id>* keep)
{
    auto kept = [&](Id id) { return !keep || keep->contains(id); };
    return std::ranges::any_of(sublayers, [&](Id sub) { return s.layerOfSublayer(sub) == layer; })
        || std::ranges::any_of(s.fills(), [&](const auto& kv) { return kv.second.layer == layer && kept(kv.first); })
        || std::ranges::any_of(s.images(), [&](const auto& kv) { return kv.second.layer == layer && kept(kv.first); });
}

// Where each of `from`'s sublayers goes in `to`, made as `into` says.
std::map<Id, Id> placeSublayers(Sketch& to, const Sketch& from, const std::set<Id>* keep, Into into, const std::string& name,
                                Report& report, bool exactNames)
{
    const std::vector<Id> used = usedSublayers(from, keep);
    std::vector<Id> layers;  // used, top first
    for (const Layer& l : from.layers()) {
        if (layerUsed(from, l.id, used, keep)) {
            layers.push_back(l.id);
        }
    }
    if (layers.empty()) {
        throw SketchError("there's nothing in it");
    }
    std::map<Id, Id> out;
    switch (into) {
        case Into::Sublayer: {
            for (Id sub : used) {
                out[sub] = from.sublayer(sub).annotations ? annotationSublayerOf(to, to.activeLayer()) : to.activeSublayer();
            }
            report.sublayers.push_back(to.activeSublayer());
            break;
        }
        case Into::NewSublayers: {
            const Id layer = to.activeLayer();
            const size_t plain =
                static_cast<size_t>(std::ranges::count_if(used, [&](Id sub) { return !from.sublayer(sub).annotations; }));
            Id first = kNoId;
            for (Id sub : used) {
                const Sublayer& l = from.sublayer(sub);
                if (l.annotations) {
                    out[sub] = annotationSublayerOf(to, layer);
                    continue;
                }
                std::string called = plain == 1 && !name.empty() ? name : l.name;
                if (plain > 1 && layers.size() > 1) {
                    called = from.layer(l.layer).name + " - " + l.name;
                }
                const Id made = to.addSublayer(unique(called, sublayerNames(to)));
                out[sub] = made;
                report.sublayers.push_back(made);
                first = first == kNoId ? made : first;
            }
            if (first != kNoId) {
                to.setActiveSublayer(first);
            }
            break;
        }
        case Into::NewLayers: {
            // Bottom first: each new one goes on top.
            Id top = kNoId;
            std::map<Id, Id> madeLayers;  // from's -> to's
            for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
                const Layer& l = from.layer(*it);
                std::vector<Id> subs;
                for (Id sub : from.sublayersOf(l.id)) {
                    if (std::ranges::find(used, sub) != used.end()) {
                        subs.push_back(sub);
                    }
                }
                const std::string called = exactNames ? l.name
                                         : layers.size() == 1 && !name.empty() ? unique(name, layerNames(to))
                                                                               : unique(l.name, layerNames(to));
                auto subName = [&](const std::string& n) { return exactNames ? n : unique(n, sublayerNames(to)); };
                const std::string firstName = subName(subs.empty() ? std::string("Sublayer 1") : from.sublayer(subs.front()).name);
                const Id layer = to.addLayer(called, firstName);
                report.layers.push_back(layer);
                to.setActiveLayer(layer);
                const Id firstSub = to.activeSublayer();
                for (size_t k = 0; k < subs.size(); ++k) {
                    const Id made = k == 0 ? firstSub : to.addSublayer(subName(from.sublayer(subs[k]).name));
                    if (from.sublayer(subs[k]).annotations) {
                        markAnnotations(to, made);
                    }
                    to.setSublayerVisible(made, from.sublayer(subs[k]).visible);
                    to.setSublayerInfo(made, from.sublayer(subs[k]).info);  // (what made it, too)
                    out[subs[k]] = made;
                    report.sublayers.push_back(made);
                }
                to.setLayerVisible(layer, l.visible);
                madeLayers[l.id] = layer;
                top = layer;
            }
            std::ranges::reverse(report.layers);  // (top first)
            if (exactNames) {
                // (Saving part of a drawing: its folders, as far as they come.)
                for (const Folder& f : from.folders()) {
                    std::vector<Id> in;
                    for (Id layer : from.layersIn(f.id)) {
                        if (madeLayers.contains(layer)) {
                            in.push_back(madeLayers.at(layer));
                        }
                    }
                    if (!in.empty()) {
                        to.addFolder(f.name, in);
                    }
                }
            }
            else if (report.layers.size() > 1) {
                std::set<std::string> folders;
                for (const Folder& f : to.folders()) {
                    folders.insert(lower(f.name));
                }
                report.folder = to.addFolder(unique(name.empty() ? std::string("Imported") : name, folders), report.layers);
            }
            to.setActiveLayer(top);
            // (Its layers' own sublayer last edited, if it came: else the first.)
            const Id wasActive = from.layer(layers.front()).activeSublayer;
            if (out.contains(wasActive) && !to.sublayer(out.at(wasActive)).annotations) {
                to.setActiveSublayer(out.at(wasActive));
            }
            break;
        }
    }
    return out;
}

// Driven parameters' dimensions as they're numbered in the copy (on `fromPage`, the page they're
// copied from; on `toPage` now); one not copied, or on another page: a plain value.
void remapSources(std::vector<Parameter>& params, const std::map<Id, Id>& ids, Id fromPage, Id toPage)
{
    for (Parameter& p : params) {
        if (p.source == kNoId) {
            continue;
        }
        if (const auto it = ids.find(p.source); it != ids.end() && p.sourcePage == fromPage) {
            p.source = it->second;
            p.sourcePage = toPage;
        }
        else {
            p.source = kNoId;
            char text[32];
            std::snprintf(text, sizeof text, "%.12g", p.value);
            p.expression = text;
        }
    }
}

// Parameters the constraints use (their expressions and settings), and the ones those use; and
// driven ones measured by a dimension copied (`ids`: from's to made's).
std::vector<Parameter> parametersUsed(const Sketch& from, const Sketch& made, const std::map<Id, Id>& ids, Id toPage)
{
    std::set<std::string> names;
    std::vector<std::string> todo;
    auto use = [&](const std::string& expression) {
        for (const std::string& n : namesIn(expression)) {
            if (names.insert(lower(n)).second) {
                todo.push_back(n);
            }
        }
    };
    auto refer = [&](const std::string& text) {  // (texts' and annotations' $name)
        for (const std::string& n : parameters::referencedIn(text)) {
            if (names.insert(lower(n)).second) {
                todo.push_back(n);
            }
        }
    };
    for (const auto& [id, c] : made.constraints()) {
        use(c.expression);
        for (const auto& [setting, expression] : c.settings) {
            use(expression);
        }
    }
    for (const auto& [id, t] : made.texts()) {
        refer(t.text);
        for (const auto& [setting, expression] : t.settings) {
            use(expression);
        }
    }
    for (const auto& [id, d] : made.drawnDimensions()) {
        refer(d.text);
        for (const auto& [setting, expression] : d.settings) {
            use(expression);
        }
    }
    while (!todo.empty()) {
        const std::string n = todo.back();
        todo.pop_back();
        if (const int i = parameters::find(from, n); i >= 0) {
            const Parameter& p = from.parameters()[static_cast<size_t>(i)];
            if (p.isText()) {
                refer(p.expression);
            }
            else {
                use(p.expression);
            }
        }
    }
    std::vector<Parameter> out;
    for (const Parameter& p : from.parameters()) {
        if (names.contains(lower(p.name)) || (p.source != kNoId && p.sourcePage == from.pageId() && ids.contains(p.source))) {
            out.push_back(p);
        }
    }
    remapSources(out, ids, from.pageId(), toPage);
    return out;
}

}  // namespace

std::vector<std::string> clashingParameters(const Sketch& drawing, const Sketch& part)
{
    std::vector<std::string> out;
    for (const Parameter& p : part.parameters()) {
        if (parameters::find(drawing, p.name) >= 0) {
            out.push_back(p.name);
        }
    }
    return out;
}

Vec2 center(const Sketch& s)
{
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& [id, e] : s.entities()) {
        if (const auto* p = std::get_if<Point>(&e.geom); p && !s.isReference(id)) {
            x0 = std::min(x0, p->x);
            y0 = std::min(y0, p->y);
            x1 = std::max(x1, p->x);
            y1 = std::max(y1, p->y);
        }
    }
    for (const auto& [id, im] : s.images()) {
        x0 = std::min(x0, im.x);
        y0 = std::min(y0, im.y);
        x1 = std::max(x1, im.x);
        y1 = std::max(y1, im.y);
    }
    return x0 > x1 ? Vec2{0, 0} : Vec2{(x0 + x1) / 2, (y0 + y1) / 2};
}

Report insert(Sketch& drawing, const Sketch& part, const Options& options)
{
    const std::vector<std::string> clash = clashingParameters(drawing, part);
    if (!clash.empty() && !options.reuseParameters) {
        std::string names;
        for (const std::string& n : clash) {
            names += (names.empty() ? "" : ", ") + n;
        }
        throw SketchError("its parameter" + std::string(clash.size() > 1 ? "s " : " ") + names
                          + (clash.size() > 1 ? " are" : " is") + " already in this drawing (rename "
                          + (clash.size() > 1 ? "them" : "it") + " in one of them first)");
    }
    Report report;
    const std::map<Id, Id> sublayers = placeSublayers(drawing, part, nullptr, options.into, options.name, report, false);
    const bool moved = options.standIns || options.shift.x != 0.0 || options.shift.y != 0.0;
    Copier(drawing, part, nullptr, sublayers, options.shift, moved, report).run();
    // (Those it shares with the drawing by name: the drawing's.)
    std::vector<Parameter> all = drawing.parameters();
    std::vector<Parameter> added;
    for (const Parameter& p : part.parameters()) {
        if (parameters::find(drawing, p.name) < 0) {
            added.push_back(p);
            ++report.parameters;
        }
    }
    remapSources(added, report.ids, part.pageId(), drawing.pageId());
    all.insert(all.end(), added.begin(), added.end());
    if (report.parameters > 0) {
        drawing.setParameters(std::move(all));
    }
    parameters::update(drawing);
    return report;
}

Sketch extract(const Sketch& from, const std::vector<Id>& items, const std::vector<Id>& sublayers, const std::vector<Id>& layers,
               std::map<Id, Id>* ids)
{
    // What's taken: what's chosen, and what it's built on.
    std::set<Id> keep;
    auto entity = [&](Id id) {
        if (!from.hasEntity(id) || from.isReference(id)) {
            return;
        }
        keep.insert(id);
        for (Id p : from.definingPoints(id)) {
            if (!from.isReference(p)) {
                keep.insert(p);
            }
        }
    };
    auto item = [&](Id id) {
        if (from.hasEntity(id)) {
            entity(id);
        }
        else if (from.hasConstraint(id)) {
            keep.insert(id);
            for (Id r : from.constraint(id).refs) {
                entity(r);
            }
        }
        else if (from.hasText(id)) {
            const Text& t = from.text(id);
            keep.insert(id);
            const std::vector<Id> points = textPoints(from, t);
            for (Id p : points) {
                entity(p);
            }
            // (its box's sides, its path)
            for (const auto& [lid, e] : from.entities()) {
                if (const auto* l = std::get_if<Line>(&e.geom);
                    l && t.inBox() && std::ranges::find(points, l->p1) != points.end()
                    && std::ranges::find(points, l->p2) != points.end()) {
                    entity(lid);
                }
            }
            entity(t.path);
            for (Id c : t.pathMore) {
                entity(c);
            }
        }
        else if (from.hasFill(id)) {
            keep.insert(id);
            for (Id c : from.fill(id).boundary) {
                entity(c);
            }
        }
        else if (from.hasDrawnDimension(id)) {
            keep.insert(id);
            for (Id r : from.drawnDimension(id).refs) {
                entity(r);
            }
        }
        else if (from.hasImage(id)) {
            keep.insert(id);
        }
    };
    std::set<Id> wholeSublayers(sublayers.begin(), sublayers.end());
    for (Id layer : layers) {
        for (Id sub : from.sublayersOf(layer)) {
            wholeSublayers.insert(sub);
        }
        for (const auto& [id, f] : from.fills()) {
            if (f.layer == layer) {
                item(id);
            }
        }
        for (const auto& [id, im] : from.images()) {
            if (im.layer == layer) {
                item(id);
            }
        }
    }
    for (Id sub : wholeSublayers) {
        for (const auto& [id, e] : from.entities()) {
            if (e.sublayer == sub) {
                item(id);
            }
        }
        for (const auto& [id, c] : from.constraints()) {
            if (c.sublayer == sub) {
                item(id);
            }
        }
        for (const auto& [id, t] : from.texts()) {
            if (t.sublayer == sub) {
                item(id);
            }
        }
        for (const auto& [id, d] : from.drawnDimensions()) {
            if (d.sublayer == sub) {
                item(id);
            }
        }
    }
    for (Id id : items) {
        item(id);
    }
    if (keep.empty()) {
        throw SketchError("nothing chosen to save");
    }

    Sketch out;
    Report report;
    const std::map<Id, Id> placed = placeSublayers(out, from, &keep, Into::NewLayers, {}, report, true);
    // (The new drawing's own first layer: empty, gone.)
    out.removeLayer(out.layers().back().id);
    out.setPage(from.page());  // (its frame: for what's on it to come too)
    Copier(out, from, &keep, placed, {0, 0}, false, report).run();
    out.setDimensionDecimals(from.dimensionDecimals());
    out.setParameters(parametersUsed(from, out, report.ids, out.pageId()));
    parameters::update(out);
    if (ids) {
        *ids = report.ids;
    }
    return out;
}

Report paste(Sketch& drawing, const Sketch& fragment, Vec2 at)
{
    Options o;
    o.into = Into::Sublayer;
    const Vec2 c = center(fragment);
    o.shift = {at.x - c.x, at.y - c.y};
    o.standIns = true;
    o.reuseParameters = true;
    return insert(drawing, fragment, o);
}

}  // namespace core::merge
