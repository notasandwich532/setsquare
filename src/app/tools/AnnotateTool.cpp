#include "AnnotateTool.h"

#include "ConstraintTools.h"

#include "../Document.h"
#include "../Editor.h"
#include "../FontPicker.h"
#include "../NumberInput.h"
#include "../SketchView.h"
#include "../TextShapes.h"
#include "../Theme.h"

#include <core/Annotations.h>
#include <core/Curves.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>

#include <algorithm>

using core::DrawnDimension;
using core::DrawnDimensionKind;
using core::Id;
using core::kNoId;

namespace
{
// What the panel had last time (the tool is made afresh each time it's picked).
AnnotateTool::Kind s_kind = AnnotateTool::Kind::Auto;
double s_height = 3.5;
double s_markSize = 2.5;  // (a centre mark's arms)
bool s_centerLines = true;
double s_width = 0.25;
QString s_font;  // (empty: the default family)
core::Tolerance s_tolerance = core::Tolerance::None;
double s_upper = 0.1;
double s_lower = -0.1;

bool isPoint(const core::Sketch& s, Id id)
{
    return s.hasEntity(id) && s.entity(id).kind() == core::EntityKind::Point;
}

std::optional<DrawnDimensionKind> drawnKindOf(core::ConstraintType type)
{
    switch (type) {
        case core::ConstraintType::Distance: return DrawnDimensionKind::Aligned;
        case core::ConstraintType::HorizontalDistance: return DrawnDimensionKind::Horizontal;
        case core::ConstraintType::VerticalDistance: return DrawnDimensionKind::Vertical;
        case core::ConstraintType::Radius: return DrawnDimensionKind::Radius;
        case core::ConstraintType::Diameter: return DrawnDimensionKind::Diameter;
        case core::ConstraintType::Angle: return DrawnDimensionKind::Angle;
        default: return std::nullopt;
    }
}

core::ConstraintType constraintOf(DrawnDimensionKind kind)
{
    switch (kind) {
        case DrawnDimensionKind::Horizontal: return core::ConstraintType::HorizontalDistance;
        case DrawnDimensionKind::Vertical: return core::ConstraintType::VerticalDistance;
        case DrawnDimensionKind::Radius: return core::ConstraintType::Radius;
        case DrawnDimensionKind::Diameter: return core::ConstraintType::Diameter;
        case DrawnDimensionKind::Angle: return core::ConstraintType::Angle;
        default: return core::ConstraintType::Distance;
    }
}

DrawnDimensionKind drawnKindOf(AnnotateTool::Kind kind)
{
    switch (kind) {
        case AnnotateTool::Kind::Horizontal: return DrawnDimensionKind::Horizontal;
        case AnnotateTool::Kind::Vertical: return DrawnDimensionKind::Vertical;
        case AnnotateTool::Kind::Radius: return DrawnDimensionKind::Radius;
        case AnnotateTool::Kind::Diameter: return DrawnDimensionKind::Diameter;
        case AnnotateTool::Kind::Angle: return DrawnDimensionKind::Angle;
        case AnnotateTool::Kind::ArcLength: return DrawnDimensionKind::ArcLength;
        case AnnotateTool::Kind::Ordinate: return DrawnDimensionKind::Ordinate;
        case AnnotateTool::Kind::Leader: return DrawnDimensionKind::Leader;
        case AnnotateTool::Kind::CenterMark: return DrawnDimensionKind::CenterMark;
        default: return DrawnDimensionKind::Aligned;
    }
}
}  // namespace

AnnotateTool::AnnotateTool(SketchView& view)
    : Tool(view)
{
    // Ordinates go on from where the drawing's last one was measured from (else the origin).
    const core::Sketch& s = view.document().sketch();
    for (const auto& [id, d] : s.drawnDimensions()) {
        if (d.kind == DrawnDimensionKind::Ordinate && d.refs.size() == 2) {
            m_origin = d.refs[1] == s.origin() ? kNoId : d.refs[1];
        }
    }
}

AnnotateTool::~AnnotateTool()
{
    if (m_panel) {
        QObject::disconnect(&doc(), nullptr, m_panel, nullptr);  // (the panel goes later: not through it)
        for (QObject* child : m_panel->findChildren<QObject*>()) {
            child->disconnect(m_panel);
        }
        m_panel->hide();
        m_panel->deleteLater();
    }
}

QString AnnotateTool::hint() const
{
    const Kind k = kind();
    if (k == Kind::Leader) {
        return m_picks.empty() && !m_freeTip
            ? QObject::tr("Leader: click what it points at (a point, a curve, or anywhere)")
            : QObject::tr("Click where its note goes, then type the note in the panel");
    }
    if (k == Kind::CenterMark) {
        return QObject::tr("Centre mark: click a circle, arc, ellipse or point to mark its centre (each click makes one)");
    }
    if (m_pickingOrigin) {
        return QObject::tr("Click the point ordinates are measured from (Esc: as it was)");
    }
    if (k == Kind::Ordinate) {
        return QObject::tr("Ordinate: click a point, then where its x and y go. Measured from the %1 (the panel's "
                           "Origin to pick another; or Alt+click it)")
            .arg(origin() != kNoId ? QObject::tr("point you chose") : QObject::tr("sketch's origin"));
    }
    if (m_picks.empty()) {
        return QObject::tr("Annotate: pick what to measure (a line, circle, arc, two points or lines), then click where "
                           "the label goes. Click a dimension to change it. Its text, decimals, sizes: in the panel");
    }
    return QObject::tr("Move to place it and click (or pick a second thing)");
}

// ---------------------------------------------------------------------------------------------
// The panel
// ---------------------------------------------------------------------------------------------

void AnnotateTool::activate()
{
    m_panel = new CommandPanel(QObject::tr("Annotate"), &view());
    m_kind = m_panel->addChoice(QObject::tr("Kind"), "annotateKind",
                                {QObject::tr("Auto"), QObject::tr("Aligned"), QObject::tr("Horizontal"),
                                 QObject::tr("Vertical"), QObject::tr("Radius"), QObject::tr("Diameter"),
                                 QObject::tr("Angle"), QObject::tr("Arc length"), QObject::tr("Ordinate (X, Y)"),
                                 QObject::tr("Leader (note)"), QObject::tr("Centre mark")},
                                static_cast<int>(s_kind));
    // Ordinates' origin: a button to pick it (showing which it is), and one back to the sketch's.
    m_originRow = new QWidget;
    auto* originLayout = new QHBoxLayout(m_originRow);
    originLayout->setContentsMargins(0, 0, 0, 0);
    originLayout->setSpacing(4);
    m_originButton = new QPushButton;
    m_originButton->setObjectName(QStringLiteral("annotateOrigin"));
    m_originButton->setCheckable(true);
    m_originButton->setToolTip(QObject::tr("Click, then click the point ordinates are measured from"));
    m_originReset = new QToolButton;
    m_originReset->setObjectName(QStringLiteral("annotateOriginReset"));
    m_originReset->setText(QStringLiteral("×"));
    m_originReset->setToolTip(QObject::tr("Back to the sketch's origin"));
    originLayout->addWidget(m_originButton, 1);
    originLayout->addWidget(m_originReset);
    m_panel->addWidget(QObject::tr("Origin"), m_originRow);
    QObject::connect(m_originButton, &QPushButton::clicked, m_panel, [this](bool on) {
        if (on) {
            pickOrigin();
        }
        else {
            m_pickingOrigin = false;
            syncPanel();
            refresh();
        }
    });
    QObject::connect(m_originReset, &QToolButton::clicked, m_panel, [this] { setOrigin(kNoId); });
    m_text = m_panel->addText(QObject::tr("Text"), "annotateText", QString());
    m_text->setToolTip(QObject::tr("What it says: <> is the measured value (e.g. \"4× Ø<> THRU\"). Empty: the "
                                   "usual for its kind"));
    QStringList places{QObject::tr("The drawing's")};
    for (int i = 0; i <= 6; ++i) {
        places << QString::number(i);
    }
    m_decimals = m_panel->addChoice(QObject::tr("Decimals"), "annotateDecimals", places);
    m_tolerance = m_panel->addChoice(QObject::tr("Tolerance"), "annotateTolerance",
                                     {QObject::tr("None"), QObject::tr("Symmetric (±)"),
                                      QObject::tr("Deviation (stacked)"), QObject::tr("Limits (stacked)")},
                                     static_cast<int>(s_tolerance));
    m_tolerance->setToolTip(QObject::tr("Symmetric: 50.00 ±0.10. Deviation: +0.10 over -0.05 after the value. "
                                        "Limits: the largest over the smallest, in place of the value"));
    m_upper = m_panel->addNumber(QObject::tr("Upper"), "annotateUpper", s_upper, -1e4, 1e4);
    m_upper->setDecimals(4);
    m_upper->setToolTip(QObject::tr("How far above the value it may be (a number, a sum, or using parameters)"));
    m_lower = m_panel->addNumber(QObject::tr("Lower"), "annotateLower", s_lower, -1e4, 1e4);
    m_lower->setDecimals(4);
    m_lower->setToolTip(QObject::tr("How far below: usually negative (a number, a sum, or using parameters)"));
    m_font = new FontPicker;
    m_font->setObjectName(QStringLiteral("annotateFont"));
    m_font->setFamily(s_font.isEmpty() ? textshapes::defaultFamily() : s_font);
    m_panel->addWidget(QObject::tr("Font"), m_font);
    m_height = m_panel->addNumber(QObject::tr("Text height"), "annotateTextHeight", s_height, 0.1, 500.0);
    m_height->setDecimals(2);
    m_width = m_panel->addNumber(QObject::tr("Line width"), "annotateWidth", s_width, 0.0, 50.0);
    m_width->setDecimals(2);
    m_centerLines = m_panel->addCheck(QObject::tr("Centre lines"), "annotateCenterLines", s_centerLines);
    m_centerLines->setToolTip(QObject::tr("Lines out from the cross to past the curve (else the cross alone)"));
    m_drawingDecimals = m_panel->addCount(QObject::tr("Drawing's decimals"), "annotateDrawingDecimals",
                                          doc().sketch().dimensionDecimals(), 0, 6);
    m_drawingDecimals->setToolTip(QObject::tr("How many places dimensions in this drawing show unless they say"));

    QObject::connect(m_kind, &QComboBox::currentIndexChanged, m_panel, [this](int i) {
        if (m_syncing) {
            return;
        }
        s_kind = static_cast<Kind>(i);
        reset();
        syncPanel();
    });
    QObject::connect(m_text, &QLineEdit::textEdited, m_panel, [this] { applyPanel(); });
    QObject::connect(m_decimals, &QComboBox::currentIndexChanged, m_panel, [this] { applyPanel(); });
    QObject::connect(m_tolerance, &QComboBox::currentIndexChanged, m_panel, [this](int i) {
        if (m_syncing) {
            return;
        }
        s_tolerance = static_cast<core::Tolerance>(i);
        applyPanel();  // (first: the panel then shows the one being edited as it is now)
        syncPanel();
    });
    QObject::connect(m_upper, &QDoubleSpinBox::valueChanged, m_panel, [this](double v) {
        if (!m_syncing) {
            s_upper = v;
            applyPanel();
        }
    });
    QObject::connect(m_lower, &QDoubleSpinBox::valueChanged, m_panel, [this](double v) {
        if (!m_syncing) {
            s_lower = v;
            applyPanel();
        }
    });
    // (A sum or a parameter typed in: the value may be the same, but what it follows isn't.)
    QObject::connect(m_upper, &QAbstractSpinBox::editingFinished, m_panel, [this] { applyPanel(); });
    QObject::connect(m_lower, &QAbstractSpinBox::editingFinished, m_panel, [this] { applyPanel(); });
    QObject::connect(m_font, &FontPicker::familyChanged, m_panel, [this] {
        if (!m_syncing) {
            s_font = m_font->family();
            applyPanel();
        }
    });
    QObject::connect(m_height, &QDoubleSpinBox::valueChanged, m_panel, [this](double v) {
        (editingMark() ? s_markSize : s_height) = v;
        applyPanel();
    });
    QObject::connect(m_centerLines, &QCheckBox::toggled, m_panel, [this](bool on) {
        s_centerLines = on;
        applyPanel();
    });
    QObject::connect(m_width, &QDoubleSpinBox::valueChanged, m_panel, [this](double v) {
        s_width = v;
        applyPanel();
    });
    QObject::connect(m_drawingDecimals, &QSpinBox::valueChanged, m_panel, [this](int places) {
        if (m_syncing || places == doc().sketch().dimensionDecimals()) {
            return;
        }
        view().tryEdit(QObject::tr("Dimension decimals"), [&](Editor& ed) { ed.setDimensionDecimals(places); });
    });
    // Undo (or a script) may change or take away the one being edited.
    QObject::connect(&doc(), &Document::changed, m_panel, [this] {
        if (m_current != kNoId && !doc().sketch().hasDrawnDimension(m_current)) {
            m_current = kNoId;
        }
        syncPanel();
    });

    // Started with one selected: editing it; with geometry: measuring it.
    const core::Sketch& s = doc().sketch();
    std::vector<Id> geometry;
    for (Id id : view().selection()) {
        if (s.hasDrawnDimension(id)) {
            setCurrent(id);
            m_panel->show();
            return;
        }
        if (s.hasEntity(id) && !s.isReference(id)) {
            geometry.push_back(id);
        }
    }
    if (!geometry.empty() && geometry.size() <= 2) {
        bool incomplete = false;
        m_mouse = {0, 0};
        if (candidate(geometry, m_mouse, &incomplete) || incomplete) {
            m_picks = geometry;
        }
    }
    syncPanel();
    m_panel->show();
}

AnnotateTool::Kind AnnotateTool::kind() const
{
    return m_kind ? static_cast<Kind>(m_kind->currentIndex()) : s_kind;
}

void AnnotateTool::setKind(Kind kind)
{
    m_kind->setCurrentIndex(static_cast<int>(kind));
}

bool AnnotateTool::editingMark() const
{
    const core::Sketch& s = doc().sketch();
    if (m_current != kNoId && s.hasDrawnDimension(m_current)) {
        return s.drawnDimension(m_current).kind == DrawnDimensionKind::CenterMark;
    }
    return kind() == Kind::CenterMark;
}

void AnnotateTool::setCurrent(Id dimension)
{
    m_current = doc().sketch().hasDrawnDimension(dimension) ? dimension : kNoId;
    view().setSelection(m_current != kNoId ? std::set<Id>{m_current} : std::set<Id>{});
    syncPanel();
    refresh();
}

void AnnotateTool::syncPanel()
{
    if (!m_panel) {
        return;
    }
    m_syncing = true;
    const core::Sketch& s = doc().sketch();
    m_drawingDecimals->setValue(s.dimensionDecimals());
    m_decimals->setItemText(0, QObject::tr("The drawing's (%1)").arg(s.dimensionDecimals()));
    // The origin row: for ordinates (being made, or the one being edited).
    const bool ordinate = m_current != kNoId ? s.drawnDimension(m_current).kind == DrawnDimensionKind::Ordinate
                                             : kind() == Kind::Ordinate;
    m_panel->setRowVisible(m_originRow, ordinate);
    m_originButton->setChecked(m_pickingOrigin);
    const Id o = origin();
    m_originButton->setText(m_pickingOrigin ? QObject::tr("Click a point...")
                            : o == kNoId    ? QObject::tr("The sketch's origin")
                                            : QObject::tr("A point (%1)").arg(Editor::name(s, o)));
    m_originReset->setEnabled(o != kNoId);
    // A centre mark: no text; its size is its arms'.
    const bool mark = editingMark();
    m_panel->setRowVisible(m_text, !mark);
    m_panel->setRowVisible(m_decimals, !mark);
    m_panel->setRowVisible(m_centerLines, mark);
    m_panel->setRowVisible(m_font, !mark);
    // A tolerance: for those that measure a size.
    const DrawnDimensionKind shownKind = m_current != kNoId ? s.drawnDimension(m_current).kind : drawnKindOf(kind());
    const bool tolerable = core::annotation::tolerable(shownKind);
    const auto tolerance = static_cast<core::Tolerance>(m_current != kNoId
                                                            ? static_cast<int>(s.drawnDimension(m_current).tolerance)
                                                            : static_cast<int>(s_tolerance));
    m_panel->setRowVisible(m_tolerance, tolerable);
    m_panel->setRowVisible(m_upper, tolerable && tolerance != core::Tolerance::None);
    m_panel->setRowVisible(m_lower, tolerable && tolerance != core::Tolerance::None && tolerance != core::Tolerance::Symmetric);
    m_panel->setRowLabel(m_upper, tolerance == core::Tolerance::Symmetric ? QObject::tr("±") : QObject::tr("Upper"));
    m_panel->setRowLabel(m_height, mark ? QObject::tr("Size") : QObject::tr("Text height"));
    m_height->setToolTip(mark ? QObject::tr("How far the cross's arms reach from the centre (and the centre lines past "
                                            "the curve)")
                              : QString());
    if (m_current != kNoId) {
        // Its settings (its text only where it isn't the usual for its kind).
        const DrawnDimension& d = s.drawnDimension(m_current);
        const std::string usual = core::annotation::defaultText(d.kind);
        if (!m_text->hasFocus()) {
            m_text->setText(d.text == usual ? QString() : QString::fromStdString(d.text));
        }
        m_text->setPlaceholderText(QString::fromStdString(usual));
        m_decimals->setCurrentIndex(d.decimals + 1);
        m_height->setValue(d.textHeight);
        m_width->setValue(d.style.width);
        m_centerLines->setChecked(d.centerLines);
        m_font->setFamily(QString::fromStdString(d.font));
        m_tolerance->setCurrentIndex(static_cast<int>(d.tolerance));
        // (A tolerance worked out from parameters: what it's worked out from, to change.)
        for (const auto& [key, box] : {std::pair{"upper", m_upper}, std::pair{"lower", m_lower}}) {
            auto* e = static_cast<ExpressionSpinBox*>(box);
            if (box->hasFocus()) {
                continue;
            }
            if (const auto it = d.settings.find(key); it != d.settings.end()) {
                e->setExpression(QString::fromStdString(it->second));
            }
            else {
                e->clearExpression();
                box->setValue(key == std::string("upper") ? d.upper : d.lower);
            }
        }
    }
    else {
        m_height->setValue(mark ? s_markSize : s_height);
        m_centerLines->setChecked(s_centerLines);
        m_text->setPlaceholderText(QString::fromStdString(core::annotation::defaultText(drawnKindOf(kind()))));
    }
    m_syncing = false;
}

DrawnDimension AnnotateTool::fromPanel(DrawnDimension d) const
{
    const QString text = m_text ? m_text->text() : QString();
    d.text = text.isEmpty() ? core::annotation::defaultText(d.kind) : text.toStdString();
    d.decimals = m_decimals ? m_decimals->currentIndex() - 1 : -1;
    d.textHeight = m_height ? m_height->value() : (d.kind == DrawnDimensionKind::CenterMark ? s_markSize : s_height);
    d.centerLines = m_centerLines ? m_centerLines->isChecked() : s_centerLines;
    d.style.width = m_width ? m_width->value() : s_width;
    if (m_font) {
        d.font = m_font->family().toStdString();
    }
    if (m_tolerance) {
        d.tolerance = static_cast<core::Tolerance>(m_tolerance->currentIndex());
        d.upper = m_upper->value();
        d.lower = m_lower->value();
        d.settings.clear();
        for (const auto& [key, box] : {std::pair{"upper", m_upper}, std::pair{"lower", m_lower}}) {
            const QString e = static_cast<ExpressionSpinBox*>(box)->expression();
            if (!e.isEmpty()) {
                d.settings[key] = e.toStdString();
            }
        }
    }
    return d;
}

void AnnotateTool::applyPanel()
{
    if (m_syncing || m_current == kNoId || !doc().sketch().hasDrawnDimension(m_current)) {
        refresh();  // (a new one's preview)
        return;
    }
    const DrawnDimension d = fromPanel(doc().sketch().drawnDimension(m_current));
    // (Typing, or a spin box held down: one undo step for the run of them.)
    doc().setMergeKey(QStringLiteral("annotation %1").arg(m_current));
    view().tryEdit(QObject::tr("Edit annotation"), [&](Editor& ed) { ed.setAnnotation(d); });
}

Id AnnotateTool::origin() const
{
    const core::Sketch& s = doc().sketch();
    if (m_current != kNoId && s.hasDrawnDimension(m_current)) {
        const DrawnDimension& d = s.drawnDimension(m_current);
        if (d.kind == DrawnDimensionKind::Ordinate && d.refs.size() == 2) {
            return d.refs[1] == s.origin() ? kNoId : d.refs[1];  // (the one being edited's)
        }
    }
    return isPoint(s, m_origin) ? m_origin : kNoId;
}

void AnnotateTool::pickOrigin()
{
    m_pickingOrigin = true;
    syncPanel();
    refresh();
}

void AnnotateTool::setOrigin(Id point)
{
    const core::Sketch& s = doc().sketch();
    m_pickingOrigin = false;
    m_origin = isPoint(s, point) ? point : kNoId;
    // The one being edited, if it's an ordinate, is measured from there now too.
    if (m_current != kNoId && s.hasDrawnDimension(m_current)
        && s.drawnDimension(m_current).kind == DrawnDimensionKind::Ordinate) {
        DrawnDimension d = s.drawnDimension(m_current);
        const Id from = m_origin != kNoId ? m_origin : s.origin();
        if (from != kNoId && from != d.refs[0]) {
            d.refs.resize(1);
            d.refs.push_back(from);
            view().tryEdit(QObject::tr("Ordinate origin"), [&](Editor& ed) { ed.setAnnotation(d); });
        }
    }
    syncPanel();
    refresh();
}

bool AnnotateTool::takeColor(const core::Color& color, bool second)
{
    // Colour 1 colours the one being edited. (New ones have none of their own: black when
    // exported, as curves without a stroke are, until coloured here or by the stroke brush.)
    if (!second && m_current != kNoId && doc().sketch().hasDrawnDimension(m_current)) {
        DrawnDimension d = doc().sketch().drawnDimension(m_current);
        d.style.color = color;
        d.hasColor = true;
        view().tryEdit(QObject::tr("Colour"), [&](Editor& ed) { ed.setAnnotation(d); });
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Picking and placing
// ---------------------------------------------------------------------------------------------

std::optional<DrawnDimension> AnnotateTool::candidate(const std::vector<Id>& picks, core::Vec2 at, bool* incomplete) const
{
    if (incomplete) {
        *incomplete = false;
    }
    const core::Sketch& s = doc().sketch();
    const Kind k = kind();
    DrawnDimension d;
    d.kind = drawnKindOf(k);
    switch (k) {
        case Kind::ArcLength:
            if (picks.size() != 1 || !s.hasEntity(picks[0]) || s.entity(picks[0]).kind() != core::EntityKind::Arc) {
                return std::nullopt;
            }
            d.refs = picks;
            break;
        case Kind::Ordinate: {
            const Id from = isPoint(s, m_origin) ? m_origin : s.origin();
            if (picks.size() != 1 || !isPoint(s, picks[0]) || from == kNoId || from == picks[0]) {
                return std::nullopt;
            }
            d.refs = {picks[0], from};
            break;
        }
        case Kind::CenterMark: {
            if (picks.size() != 1 || !s.hasEntity(picks[0])) {
                return std::nullopt;
            }
            const core::EntityKind e = s.entity(picks[0]).kind();
            if (e == core::EntityKind::Line || e == core::EntityKind::Spline || e == core::EntityKind::Involute) {
                return std::nullopt;
            }
            d.refs = picks;
            break;
        }
        case Kind::Leader:
            if (picks.size() == 1) {
                d.refs = picks;
                d.along = m_along;
            }
            else if (m_freeTip) {
                d.tip = {m_freeTip->x, m_freeTip->y};
            }
            else {
                return std::nullopt;
            }
            break;
        default: {
            // As the Dimension tool would: then, unless Auto, the kind asked for if that fits.
            bool more = false;
            const auto c = DimensionTool::candidateFor(s, picks, at, &more);
            if (incomplete) {
                *incomplete = more;
            }
            if (!c) {
                return std::nullopt;
            }
            const auto made = drawnKindOf(c->type);
            if (!made) {
                return std::nullopt;
            }
            d.kind = *made;
            d.refs = c->refs;
            d.flip = c->flip;
            if (k != Kind::Auto) {
                const DrawnDimensionKind wanted = drawnKindOf(k);
                const bool linear = [](DrawnDimensionKind x) {
                    return x == DrawnDimensionKind::Aligned || x == DrawnDimensionKind::Horizontal
                        || x == DrawnDimensionKind::Vertical;
                }(wanted);
                const bool round = wanted == DrawnDimensionKind::Radius || wanted == DrawnDimensionKind::Diameter;
                const bool fits = linear ? (d.kind == DrawnDimensionKind::Aligned || d.kind == DrawnDimensionKind::Horizontal
                                            || d.kind == DrawnDimensionKind::Vertical)
                                 : round ? (d.kind == DrawnDimensionKind::Radius || d.kind == DrawnDimensionKind::Diameter)
                                         : d.kind == wanted;
                if (!fits || !s.canAddConstraint(constraintOf(wanted), d.refs)) {
                    // One line, for an angle: not wrong, just one short (it measures between two).
                    if (incomplete && wanted == DrawnDimensionKind::Angle && picks.size() == 1
                        && s.entity(picks[0]).kind() == core::EntityKind::Line) {
                        *incomplete = true;
                    }
                    return std::nullopt;
                }
                d.kind = wanted;
            }
            break;
        }
    }
    d = fromPanel(d);
    if (d.font.empty()) {
        d.font = textshapes::defaultFamily().toStdString();
    }
    const core::Vec2 off = core::annotation::labelOffsetFor(s, d, at);
    d.labelX = off.x;
    d.labelY = off.y;
    return d;
}

void AnnotateTool::reset()
{
    m_picks.clear();
    m_freeTip.reset();
    m_along = 0.0;
    refresh();
}

void AnnotateTool::press(const ToolEvent& e)
{
    if (e.button != Qt::LeftButton) {
        cancel();
        return;
    }
    m_mouse = e.world;
    const core::Sketch& s = doc().sketch();
    const Kind k = kind();

    // A dimension clicked (with nothing picked yet): edit it.
    if (m_picks.empty() && !m_freeTip) {
        if (const Id dim = view().annotationAt(e.screen); dim != kNoId) {
            setCurrent(dim);
            return;
        }
    }
    const Id hit = view().pickAt(e.screen, false);
    const bool geometry = s.hasEntity(hit) && !s.isHiddenReference(hit);

    // The origin for ordinates: picked (the panel's button), or Alt+click.
    if (m_pickingOrigin || (k == Kind::Ordinate && (e.modifiers & Qt::AltModifier))) {
        if (isPoint(s, hit)) {
            setOrigin(hit == s.origin() ? kNoId : hit);
            emit view().message(QObject::tr("Ordinates are measured from that point now"));
        }
        else {
            emit view().message(QObject::tr("Click a point for the origin"));
        }
        return;
    }
    // A centre mark: made on the spot, on what was clicked.
    if (k == Kind::CenterMark) {
        const auto d = geometry ? candidate({hit}, m_mouse) : std::nullopt;
        if (!d) {
            emit view().message(QObject::tr("A centre mark goes on a circle, an arc, an ellipse or a point"));
            return;
        }
        Id made = kNoId;
        view().tryEdit(QObject::tr("Centre mark"), [&](Editor& ed) { made = ed.annotate(*d); });
        reset();
        if (made != kNoId) {
            setCurrent(made);
        }
        return;
    }
    if (k == Kind::Leader && m_picks.empty() && !m_freeTip) {
        if (geometry && !s.isAxis(hit)) {
            m_picks = {hit};
            if (!isPoint(s, hit)) {
                m_along = core::curve::pathOf(s, hit).param(e.world);
            }
        }
        else {
            m_freeTip = e.world;
        }
        refresh();
        return;
    }
    // A pick that still makes (or could make) one.
    if (k != Kind::Leader && geometry && m_picks.size() < 2 && std::ranges::find(m_picks, hit) == m_picks.end()) {
        std::vector<Id> tentative = m_picks;
        tentative.push_back(hit);
        bool incomplete = false;
        if (candidate(tentative, m_mouse, &incomplete) || incomplete) {
            m_picks = std::move(tentative);
            view().setSelection({m_picks.begin(), m_picks.end()});
            refresh();
            return;
        }
        if (m_picks.empty()) {
            emit view().message(QObject::tr("Can't dimension that as a %1").arg(m_kind->currentText().toLower()));
            return;
        }
    }

    // Otherwise: place the one we have.
    const auto d = candidate(m_picks, m_mouse);
    if (!d) {
        reset();
        return;
    }
    Id made = kNoId;
    view().tryEdit(QObject::tr("Annotate"), [&](Editor& ed) { made = ed.annotate(*d); });
    reset();
    if (made != kNoId) {
        setCurrent(made);
        if (k == Kind::Leader) {
            m_text->setFocus();  // (type the note)
            m_text->selectAll();
        }
    }
}

void AnnotateTool::move(const ToolEvent& e)
{
    m_mouse = e.world;
    if (m_picks.empty() && !m_freeTip) {
        const Id dim = view().annotationAt(e.screen);
        m_hover = dim != kNoId ? kNoId : view().pickAt(e.screen, false);
        view().setHovered(dim != kNoId ? dim : m_hover);
    }
    refresh();
}

bool AnnotateTool::cancel()
{
    if (m_pickingOrigin) {
        m_pickingOrigin = false;
        syncPanel();
        refresh();
        return true;
    }
    if (!m_picks.empty() || m_freeTip) {
        reset();
        view().setSelection(m_current != kNoId ? std::set<Id>{m_current} : std::set<Id>{});
        return true;
    }
    if (m_current != kNoId) {
        setCurrent(kNoId);
        return true;
    }
    return false;
}

bool AnnotateTool::keyPress(int key, const QString&)
{
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && (!m_picks.empty() || m_freeTip)) {
        if (const auto d = candidate(m_picks, m_mouse)) {
            Id made = kNoId;
            view().tryEdit(QObject::tr("Annotate"), [&](Editor& ed) { made = ed.annotate(*d); });
            reset();
            setCurrent(made);
        }
        return true;
    }
    return false;
}

void AnnotateTool::paintOverlay(QPainter& painter)
{
    const core::Sketch& s = doc().sketch();
    // Where ordinates are measured from: ringed, with a cross (the sketch's origin too).
    const bool ordinate = m_current != kNoId && s.hasDrawnDimension(m_current)
        ? s.drawnDimension(m_current).kind == DrawnDimensionKind::Ordinate
        : kind() == Kind::Ordinate;
    const Id from = origin() != kNoId ? origin() : s.origin();
    if ((ordinate || m_pickingOrigin) && from != kNoId && s.hasEntity(from)) {
        const core::Point& o = s.point(from);
        const QPointF at = view().toScreen({o.x, o.y});
        painter.setPen(QPen(theme::canvas().dimension, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(at, 9.0, 9.0);
        painter.drawLine(at + QPointF(-14, 0), at + QPointF(14, 0));
        painter.drawLine(at + QPointF(0, -14), at + QPointF(0, 14));
    }
    // (A centre mark: shown on what it would go on.)
    const bool mark = kind() == Kind::CenterMark && m_picks.empty() && m_hover != kNoId;
    const auto d = mark ? candidate({m_hover}, m_mouse) : candidate(m_picks, m_mouse);
    if (!d) {
        return;
    }
    QColor color = theme::canvas().fullyConstrained;  // (as it'll show: it has no colour yet)
    color.setAlpha(170);
    view().drawAnnotation(painter, *d, color);
}
