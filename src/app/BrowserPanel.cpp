#include "BrowserPanel.h"

#include "Document.h"
#include "Icons.h"
#include "SketchView.h"

#include <QFileInfo>

#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

using core::Id;

namespace
{
enum Column
{
    kName,
    kEye,
    kActive,
};
constexpr int kIdRole = Qt::UserRole;
constexpr int kIsLayerRole = Qt::UserRole + 1;
constexpr int kIsImageRole = Qt::UserRole + 2;
constexpr int kIsFolderRole = Qt::UserRole + 3;

// Small icons drawn here: an eye (open, or shut with a slash) and the active marker (a filled dot,
// or a ring for the others).
QIcon eyeIcon(bool open)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor c = open ? QColor(0xd5, 0xd9, 0xde) : QColor(0xd5, 0xd9, 0xde, 110);
    p.setPen(QPen(c, 2.6));
    QPainterPath lids;
    lids.moveTo(4, 16);
    lids.quadTo(16, 4, 28, 16);
    lids.quadTo(16, 28, 4, 16);
    p.drawPath(lids);
    if (open) {
        p.setBrush(c);
        p.drawEllipse(QPointF(16, 16), 4.2, 4.2);
    }
    else {
        p.drawLine(QPointF(7, 26), QPointF(25, 6));
    }
    return QIcon(pm);
}

QIcon activeIcon(bool active)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor c(0x4d, 0xa3, 0xff);
    p.setPen(QPen(active ? c : QColor(0xd5, 0xd9, 0xde, 140), 2.4));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(16, 16), 9, 9);
    if (active) {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QPointF(16, 16), 5, 5);
    }
    return QIcon(pm);
}

// How many things a sublayer holds (geometry, constraints, texts), for its tooltip.
QString contents(const core::Sketch& s, Id sublayer)
{
    int curves = 0, points = 0, constraints = 0, texts = 0;
    for (const auto& [id, e] : s.entities()) {
        if (e.sublayer == sublayer) {
            (e.kind() == core::EntityKind::Point ? points : curves)++;
        }
    }
    for (const auto& [id, c] : s.constraints()) {
        constraints += c.sublayer == sublayer;
    }
    for (const auto& [id, t] : s.texts()) {
        texts += t.sublayer == sublayer;
    }
    int annotations = 0;
    for (const auto& [id, d] : s.drawnDimensions()) {
        annotations += d.sublayer == sublayer;
    }
    if (s.hasSublayer(sublayer) && s.sublayer(sublayer).annotations) {
        return QObject::tr("This layer's annotations (dimensions and notes): %1").arg(annotations);
    }
    QString out = QObject::tr("%1 curves, %2 points, %3 constraints, %4 texts").arg(curves).arg(points).arg(constraints).arg(texts);
    if (annotations > 0) {
        out += QObject::tr(", %1 annotations").arg(annotations);
    }
    return out;
}

bool sublayerEmpty(const core::Sketch& s, Id sublayer)
{
    return std::ranges::none_of(s.entities(), [&](const auto& kv) { return kv.second.sublayer == sublayer; })
        && std::ranges::none_of(s.texts(), [&](const auto& kv) { return kv.second.sublayer == sublayer; })
        && std::ranges::none_of(s.drawnDimensions(), [&](const auto& kv) { return kv.second.sublayer == sublayer; });
}
}  // namespace

BrowserPanel::BrowserPanel(Document& doc, SketchView& view, QWidget* parent)
    : QWidget(parent)
    , m_doc(doc)
    , m_view(view)
    , m_tree(new QTreeWidget(this))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    // The pages: drawings of their own; the one shown is what's below. (Only with more than one:
    // the layers' + adds the second.)
    m_pagesBox = new QWidget(this);
    m_pagesBox->setObjectName(QStringLiteral("pagesBox"));
    auto* pagesLayout = new QVBoxLayout(m_pagesBox);
    pagesLayout->setContentsMargins(0, 0, 0, 0);
    pagesLayout->setSpacing(2);
    auto* pagesBar = new QHBoxLayout;
    pagesBar->setContentsMargins(6, 2, 4, 0);
    auto* pagesLabel = new QLabel(tr("Pages"), this);
    pagesLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    pagesBar->addWidget(pagesLabel);
    pagesBar->addStretch();
    auto* addPageButton = new QToolButton(this);
    addPageButton->setObjectName(QStringLiteral("addPage"));
    addPageButton->setText(QStringLiteral("+"));
    addPageButton->setToolTip(tr("New page"));
    addPageButton->setAutoRaise(true);
    addPageButton->setPopupMode(QToolButton::InstantPopup);
    auto* pageMenu = new QMenu(addPageButton);
    pageMenu->addAction(tr("New Page"), this, &BrowserPanel::addPage);
    pageMenu->addAction(tr("Duplicate This Page"), this, [this] { duplicatePage(m_doc.currentPage()); });
    pageMenu->addAction(tr("Import File as New Pages..."), this, &BrowserPanel::importPages);
    addPageButton->setMenu(pageMenu);
    pagesBar->addWidget(addPageButton);
    pagesLayout->addLayout(pagesBar);
    m_pages = new QListWidget(this);
    m_pages->setObjectName(QStringLiteral("pages"));
    m_pages->setContextMenuPolicy(Qt::CustomContextMenu);
    m_pages->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_pages->setToolTip(tr("Click a page to show it; double-click (or F2) to rename it. Each page is a drawing of "
                           "its own; the parameters are shared by all of them."));
    pagesLayout->addWidget(m_pages);
    m_pagesBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);  // (as tall as its pages: the tree takes the rest)
    layout->addWidget(m_pagesBox);
    connect(m_pages, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_fillingPages || row < 0 || row == m_doc.currentPage()) {
            return;
        }
        QString why;
        m_doc.showPage(row, &why);
        say(why);
    });
    connect(m_pages, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (m_fillingPages) {
            return;
        }
        QString why;
        if (!m_doc.renamePage(m_pages->row(item), item->text(), &why)) {
            say(why);
            rebuildPages();
        }
    });
    connect(m_pages, &QListWidget::customContextMenuRequested, this, &BrowserPanel::showPagesMenu);
    connect(&m_doc, &Document::pagesChanged, this, &BrowserPanel::rebuildPages);

    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 0);
    auto* add = new QToolButton(this);
    add->setObjectName(QStringLiteral("add"));
    add->setText(QStringLiteral("+"));
    add->setToolTip(tr("New layer, sublayer, folder or page"));
    add->setAutoRaise(true);
    add->setPopupMode(QToolButton::InstantPopup);
    auto* addMenu = new QMenu(add);
    addMenu->addAction(tr("New Layer"), this, &BrowserPanel::addLayer);
    addMenu->addAction(tr("New Sublayer"), this, &BrowserPanel::addSublayer);
    addMenu->addAction(tr("New Folder (with this layer)"), this, &BrowserPanel::addFolder);
    addMenu->addSeparator();
    addMenu->addAction(tr("New Page"), this, &BrowserPanel::addPage);
    addMenu->addAction(tr("Import File as New Pages..."), this, &BrowserPanel::importPages);
    add->setMenu(addMenu);
    auto* layersLabel = new QLabel(tr("Layers"), this);
    layersLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    bar->setContentsMargins(6, 4, 4, 0);
    bar->addWidget(layersLabel);
    bar->addStretch();
    bar->addWidget(add);
    layout->addLayout(bar);
    layout->addWidget(m_tree, 1);  // (all the height left over)

    m_tree->setObjectName(QStringLiteral("browser"));
    m_tree->setColumnCount(3);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIconSize(QSize(16, 16));
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(kName, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(kEye, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(kActive, QHeaderView::ResizeToContents);

    connect(&m_doc, &Document::changed, this, &BrowserPanel::rebuild);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &BrowserPanel::showMenu);
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int column) {
        if (m_rebuilding || !item) {
            return;
        }
        const Id id = item->data(kName, kIdRole).toUInt();
        const core::Sketch& s = m_doc.sketch();
        if (isFolderRow(item)) {
            if (column == kEye && s.hasFolder(id)) {
                const std::vector<Id> in = s.layersIn(id);
                setFolderVisible(id, std::ranges::none_of(in, [&](Id l) { return s.layer(l).visible; }));
            }
            return;
        }
        if (item->data(kName, kIsImageRole).toBool()) {
            if (!s.hasImage(id)) {
                return;
            }
            if (column == kEye) {
                core::Image im = s.image(id);
                im.visible = !im.visible;
                m_view.tryEdit(im.visible ? tr("Show image") : tr("Hide image"), [&](Editor& ed) { ed.setImage(im); });
            }
            else if (s.image(id).visible) {
                // Placing it: in its layer.
                m_doc.setActiveLayer(s.image(id).layer);
                m_view.editImage(id);
            }
            return;
        }
        if (isLayerRow(item)) {
            if (column == kEye) {
                m_doc.setLayerVisible(id, !s.layer(id).visible);
            }
            else {
                m_doc.setActiveLayer(id);
            }
        }
        else if (column == kEye) {
            m_doc.setSublayerVisible(id, !s.sublayer(id).visible);
        }
        else {
            m_doc.setActiveSublayer(id);  // the marker or the name: edit this one (and its layer)
        }
    });
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (m_rebuilding || column != kName || item->data(kName, kIsImageRole).toBool()) {
            return;
        }
        const Id id = item->data(kName, kIdRole).toUInt();
        const QString name = item->text(kName).trimmed();
        const core::Sketch& s = m_doc.sketch();
        if (isFolderRow(item)) {
            if (!s.hasFolder(id) || name.isEmpty() || name.toStdString() == s.folder(id).name) {
                m_shownKey.clear();
                rebuild();
                return;
            }
            m_view.tryEdit(tr("Rename folder"), [&](Editor& ed) { ed.renameFolder(id, name); });
            return;
        }
        const std::string was = isLayerRow(item) ? s.layer(id).name : s.sublayer(id).name;
        if (name.isEmpty() || name.toStdString() == was) {
            m_shownKey.clear();
            rebuild();
            return;
        }
        if (isLayerRow(item)) {
            m_view.tryEdit(tr("Rename layer"), [&](Editor& ed) { ed.renameLayer(id, name); });
        }
        else {
            m_view.tryEdit(tr("Rename sublayer"), [&](Editor& ed) { ed.renameSublayer(id, name); });
        }
    });
    // (A folder opened or closed: remembered here, for when the tree is made again.)
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        if (!m_rebuilding && isFolderRow(item)) {
            m_collapsed.insert(item->data(kName, kIdRole).toUInt());
        }
    });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        if (!m_rebuilding && isFolderRow(item)) {
            m_collapsed.erase(item->data(kName, kIdRole).toUInt());
        }
    });
    rebuild();
    rebuildPages();
}

bool BrowserPanel::isLayerRow(const QTreeWidgetItem* item) const
{
    return item && item->data(kName, kIsLayerRole).toBool();
}

bool BrowserPanel::isFolderRow(const QTreeWidgetItem* item) const
{
    return item && item->data(kName, kIsFolderRole).toBool();
}

QTreeWidgetItem* BrowserPanel::findRow(const std::function<bool(const QTreeWidgetItem*)>& match) const
{
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        if (match(*it)) {
            return *it;
        }
    }
    return nullptr;
}

QTreeWidgetItem* BrowserPanel::rowForLayer(Id layer) const
{
    return findRow([&](const QTreeWidgetItem* r) { return isLayerRow(r) && r->data(kName, kIdRole).toUInt() == layer; });
}

QTreeWidgetItem* BrowserPanel::rowForFolder(Id folder) const
{
    return findRow([&](const QTreeWidgetItem* r) { return isFolderRow(r) && r->data(kName, kIdRole).toUInt() == folder; });
}

QTreeWidgetItem* BrowserPanel::rowForImage(Id image) const
{
    return findRow([&](const QTreeWidgetItem* r) {
        return r->data(kName, kIsImageRole).toBool() && r->data(kName, kIdRole).toUInt() == image;
    });
}

QTreeWidgetItem* BrowserPanel::rowFor(Id sublayer) const
{
    return findRow([&](const QTreeWidgetItem* r) {
        return !isLayerRow(r) && !isFolderRow(r) && !r->data(kName, kIsImageRole).toBool()
            && r->data(kName, kIdRole).toUInt() == sublayer;
    });
}

void BrowserPanel::rebuild()
{
    const core::Sketch& s = m_doc.sketch();
    // Rebuilt only when the layers or sublayers change (not on every edit): just tooltips then.
    QString key = QString::number(s.activeSublayer());
    for (const core::Folder& f : s.folders()) {
        key += QStringLiteral("|F%1:%2").arg(f.id).arg(QString::fromStdString(f.name));
    }
    for (const core::Layer& l : s.layers()) {
        key += QStringLiteral("|L%1:%2:%3:%4").arg(l.id).arg(QString::fromStdString(l.name)).arg(l.visible).arg(l.folder);
        for (Id id : s.sublayersOf(l.id)) {
            const core::Sublayer& sub = s.sublayer(id);
            key += QStringLiteral("|S%1:%2:%3").arg(id).arg(QString::fromStdString(sub.name)).arg(sub.visible);
        }
    }
    for (const auto& [id, im] : s.images()) {
        key += QStringLiteral("|I%1:%2:%3").arg(id).arg(im.layer).arg(im.visible);
    }
    if (key == m_shownKey) {
        for (const core::Sublayer& l : s.sublayers()) {
            if (QTreeWidgetItem* row = rowFor(l.id)) {
                row->setToolTip(kName, contents(s, l.id));
            }
        }
        return;
    }
    m_shownKey = key;

    m_rebuilding = true;
    m_tree->clear();
    const Id activeLayer = s.activeLayer();
    QTreeWidgetItem* folderRow = nullptr;
    for (const core::Layer& l : s.layers()) {
        // A folder: a row of its own, its layers (next to each other) under it.
        if (l.folder == core::kNoId) {
            folderRow = nullptr;
        }
        else if (!folderRow || folderRow->data(kName, kIdRole).toUInt() != l.folder) {
            const std::vector<Id> in = s.layersIn(l.folder);
            const bool anyShown = std::ranges::any_of(in, [&](Id id) { return s.layer(id).visible; });
            folderRow = new QTreeWidgetItem(m_tree);
            folderRow->setData(kName, kIdRole, l.folder);
            folderRow->setData(kName, kIsFolderRole, true);
            folderRow->setText(kName, QString::fromStdString(s.folder(l.folder).name));
            folderRow->setIcon(kName, icons::forName(QStringLiteral("folder")));
            folderRow->setToolTip(kName, tr("A folder of layers: only to keep them together here (it changes nothing "
                                            "about how they're drawn). %n layer(s)", nullptr, static_cast<int>(in.size())));
            folderRow->setIcon(kEye, eyeIcon(anyShown));
            folderRow->setToolTip(kEye, anyShown ? tr("Click to hide all its layers") : tr("Click to show all its layers"));
            folderRow->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
            if (!anyShown) {
                folderRow->setForeground(kName, QColor(0xd5, 0xd9, 0xde, 110));
            }
        }
        auto* layerRow = folderRow ? new QTreeWidgetItem(folderRow) : new QTreeWidgetItem(m_tree);
        const bool layerActive = l.id == activeLayer;
        layerRow->setData(kName, kIdRole, l.id);
        layerRow->setData(kName, kIsLayerRole, true);
        layerRow->setText(kName, QString::fromStdString(l.name));
        layerRow->setToolTip(kName, tr("A layer: its own sketch, drawn over the ones below it. Other layers' "
                                       "geometry can be used here only by projecting it (Project)."));
        layerRow->setIcon(kEye, eyeIcon(l.visible));
        layerRow->setToolTip(kEye, l.visible ? tr("Shown: click to hide") : tr("Hidden: click to show"));
        layerRow->setIcon(kActive, activeIcon(layerActive));
        layerRow->setToolTip(kActive, layerActive ? tr("Being edited") : tr("Click to edit this layer"));
        layerRow->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
        QFont layerFont = layerRow->font(kName);
        layerFont.setBold(layerActive);
        layerRow->setFont(kName, layerFont);
        if (!l.visible) {
            layerRow->setForeground(kName, QColor(0xd5, 0xd9, 0xde, 110));
        }
        for (Id id : s.sublayersOf(l.id)) {
            const core::Sublayer& sub = s.sublayer(id);
            auto* row = new QTreeWidgetItem(layerRow);
            const bool active = id == s.activeSublayer();
            row->setData(kName, kIdRole, id);
            row->setData(kName, kIsLayerRole, false);
            row->setText(kName, QString::fromStdString(sub.name));
            row->setIcon(kEye, eyeIcon(sub.visible));
            row->setToolTip(kEye, sub.visible ? tr("Shown: click to hide") : tr("Hidden: click to show"));
            row->setIcon(kActive, activeIcon(active));
            row->setToolTip(kActive, active ? tr("Being edited") : tr("Click to edit this sublayer"));
            row->setToolTip(kName, contents(s, id));
            row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
            QFont font = row->font(kName);
            font.setBold(active);
            row->setFont(kName, font);
            if (!sub.visible || !l.visible || !layerActive) {
                row->setForeground(kName, QColor(0xd5, 0xd9, 0xde, layerActive ? 110 : 150));
            }
            if (active) {
                m_tree->setCurrentItem(row, kName);
            }
        }
        // Its reference images, after its sublayers.
        for (const auto& [id, im] : s.images()) {
            if (im.layer != l.id) {
                continue;
            }
            auto* row = new QTreeWidgetItem(layerRow);
            row->setData(kName, kIdRole, id);
            row->setData(kName, kIsLayerRole, false);
            row->setData(kName, kIsImageRole, true);
            row->setText(kName, QFileInfo(QString::fromStdString(im.source)).fileName());
            row->setIcon(kName, icons::forName(QStringLiteral("image")));
            row->setToolTip(kName, tr("A reference image (not part of the drawing): click to place it, or calibrate it"));
            row->setIcon(kEye, eyeIcon(im.visible));
            row->setToolTip(kEye, im.visible ? tr("Shown: click to hide") : tr("Hidden: click to show"));
            row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            if (!im.visible || !l.visible) {
                row->setForeground(kName, QColor(0xd5, 0xd9, 0xde, 110));
            }
        }
        layerRow->setExpanded(true);
    }
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        if (isFolderRow(*it)) {
            (*it)->setExpanded(!m_collapsed.contains((*it)->data(kName, kIdRole).toUInt()));
        }
    }
    m_rebuilding = false;
}

void BrowserPanel::addLayer()
{
    m_view.tryEdit(tr("New layer"), [&](Editor& ed) {
        ed.addLayer(tr("Layer %1").arg(m_doc.sketch().layers().size() + 1));
    });
}

void BrowserPanel::addSublayer()
{
    m_view.tryEdit(tr("New sublayer"), [&](Editor& ed) {
        ed.addSublayer(tr("Sublayer %1").arg(m_doc.sketch().sublayersOf(m_doc.sketch().activeLayer()).size() + 1));
    });
}

void BrowserPanel::deleteLayer(Id layer, bool ask)
{
    const core::Sketch& s = m_doc.sketch();
    if (!s.hasLayer(layer) || s.layers().size() < 2) {
        emit m_view.message(tr("The last layer can't be deleted"));
        return;
    }
    const std::vector<Id> own = s.sublayersOf(layer);
    const bool empty = std::ranges::all_of(own, [&](Id id) { return sublayerEmpty(s, id); })
        && std::ranges::none_of(s.fills(), [&](const auto& kv) { return kv.second.layer == layer; });
    if (ask && !empty
        && QMessageBox::question(this, tr("Delete layer"),
                                 tr("Delete \"%1\" and everything in it?").arg(QString::fromStdString(s.layer(layer).name)))
            != QMessageBox::Yes) {
        return;
    }
    m_view.tryEdit(tr("Delete layer"), [&](Editor& ed) { ed.removeLayer(layer); });
}

void BrowserPanel::deleteSublayer(Id sublayer, bool ask)
{
    const core::Sketch& s = m_doc.sketch();
    if (!s.hasSublayer(sublayer) || s.sublayersOf(s.layerOfSublayer(sublayer)).size() < 2) {
        emit m_view.message(tr("A layer's last sublayer can't be deleted"));
        return;
    }
    if (ask && !sublayerEmpty(s, sublayer)
        && QMessageBox::question(this, tr("Delete sublayer"),
                                 tr("Delete \"%1\" and everything in it?").arg(QString::fromStdString(s.sublayer(sublayer).name)))
            != QMessageBox::Yes) {
        return;
    }
    m_view.tryEdit(tr("Delete sublayer"), [&](Editor& ed) { ed.removeSublayer(sublayer); });
}

void BrowserPanel::showSublayerInfo(Id sublayer)
{
    const core::Sketch& s = m_doc.sketch();
    const core::Sublayer& l = s.sublayer(sublayer);
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("sublayerInfo"));
    dialog.setWindowTitle(tr("Info: %1").arg(QString::fromStdString(l.name)));
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto row = [&](const QString& key, const QString& value) {
        auto* label = new QLabel(value);
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);  // (copyable: the command, say)
        form->addRow(key + QLatin1Char(':'), label);
    };
    // What's in it.
    int curves = 0, points = 0, constraints = 0, texts = 0;
    for (const auto& [id, e] : s.entities()) {
        if (s.sublayerOf(id) == sublayer && !s.isReference(id)) {
            (e.kind() == core::EntityKind::Point ? points : curves) += 1;
        }
    }
    for (const auto& [id, c] : s.constraints()) {
        constraints += s.sublayerOf(id) == sublayer;
    }
    for (const auto& [id, t] : s.texts()) {
        texts += s.sublayerOf(id) == sublayer;
    }
    row(tr("Holds"), tr("%1 curves, %2 points, %3 constraints, %4 texts").arg(curves).arg(points).arg(constraints).arg(texts));
    for (const auto& [key, value] : l.info) {
        row(QString::fromStdString(key), QString::fromStdString(value));
    }
    if (l.info.empty()) {
        row(tr("Made by"), tr("(nothing noted: drawn here)"));
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addLayout(form);
    layout->addWidget(buttons);
    dialog.resize(480, dialog.sizeHint().height());
    dialog.exec();
}

void BrowserPanel::moveSelectionTo(Id sublayer)
{
    m_view.moveSelectionTo(sublayer);  // (as the canvas's right-click Move To does)
}

void BrowserPanel::addFolder()
{
    const core::Sketch& s = m_doc.sketch();
    const Id layer = s.activeLayer();
    if (s.layer(layer).folder != core::kNoId) {
        emit m_view.message(tr("That layer is in a folder already (folders don't hold folders)"));
        return;
    }
    m_view.tryEdit(tr("New folder"), [&](Editor& ed) { ed.addFolder(tr("Folder"), {layer}); });
}

void BrowserPanel::setFolderVisible(Id folder, bool visible)
{
    if (!m_doc.sketch().hasFolder(folder)) {
        return;
    }
    for (Id layer : m_doc.sketch().layersIn(folder)) {
        m_doc.setLayerVisible(layer, visible);
    }
}

void BrowserPanel::savePart(Id id, Part part)
{
    const core::Sketch& s = m_doc.sketch();
    const QString name = QString::fromStdString(part == Part::Layer      ? s.layer(id).name
                                                : part == Part::Sublayer ? s.sublayer(id).name
                                                                         : s.folder(id).name);
    const QString folder = m_doc.filePath().isEmpty() ? QString() : QFileInfo(m_doc.filePath()).absolutePath();
    const QString title = part == Part::Layer      ? tr("Save Layer As")
                        : part == Part::Sublayer ? tr("Save Sublayer As")
                                                 : tr("Save Folder As");
    const QString path = QFileDialog::getSaveFileName(this, title, QDir(folder).filePath(name + QStringLiteral(".setsq")),
                                                      tr("Setsquare drawings (*.setsq)"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    const bool saved = part == Part::Layer      ? m_doc.savePart(path, {}, {}, {id}, &error)
                     : part == Part::Sublayer ? m_doc.savePart(path, {}, {id}, {}, &error)
                                              : m_doc.savePart(path, {}, {}, s.layersIn(id), &error);
    if (!saved) {
        QMessageBox::warning(this, tr("Save As File"), error);
    }
}

void BrowserPanel::showMenu(const QPoint& at)
{
    QTreeWidgetItem* item = m_tree->itemAt(at);
    QMenu menu(this);
    menu.addAction(tr("New Layer"), this, &BrowserPanel::addLayer);
    menu.addAction(tr("New Sublayer"), this, &BrowserPanel::addSublayer);
    const core::Sketch& s = m_doc.sketch();
    if (item && isFolderRow(item)) {
        const Id id = item->data(kName, kIdRole).toUInt();
        const std::vector<Id> in = s.layersIn(id);
        const bool anyShown = std::ranges::any_of(in, [&](Id l) { return s.layer(l).visible; });
        const auto& all = s.layers();
        const bool top = !in.empty() && all.front().id == in.front();
        const bool bottom = !in.empty() && all.back().id == in.back();
        menu.addSeparator();
        menu.addAction(anyShown ? tr("Hide Its Layers") : tr("Show Its Layers"), this,
                       [this, id, anyShown] { setFolderVisible(id, !anyShown); });
        menu.addAction(tr("Rename"), this, [this, item] { m_tree->editItem(item, kName); });
        menu.addAction(tr("Save As File..."), this, [this, id] { savePart(id, Part::Folder); });
        menu.addSeparator();
        menu.addAction(tr("Move Up"), this, [this, id] {
                m_view.tryEdit(tr("Move folder"), [&](Editor& ed) { ed.stepFolder(id, -1); });
            })->setEnabled(!top);
        menu.addAction(tr("Move Down"), this, [this, id] {
                m_view.tryEdit(tr("Move folder"), [&](Editor& ed) { ed.stepFolder(id, 1); });
            })->setEnabled(!bottom);
        menu.addSeparator();
        menu.addAction(tr("Remove Folder (Keep Its Layers)"), this,
                       [this, id] { m_view.tryEdit(tr("Remove folder"), [&](Editor& ed) { ed.removeFolder(id); }); });
    }
    else if (item && isLayerRow(item)) {
        const Id id = item->data(kName, kIdRole).toUInt();
        const auto& all = s.layers();
        const int index = static_cast<int>(std::ranges::find_if(all, [&](const core::Layer& l) { return l.id == id; }) - all.begin());
        const Id folder = s.layer(id).folder;
        menu.addSeparator();
        menu.addAction(tr("Edit This Layer"), this, [this, id] { m_doc.setActiveLayer(id); });
        menu.addAction(s.layer(id).visible ? tr("Hide") : tr("Show"), this,
                       [this, id] { m_doc.setLayerVisible(id, !m_doc.sketch().layer(id).visible); });
        menu.addAction(tr("Rename"), this, [this, item] { m_tree->editItem(item, kName); });
        menu.addAction(tr("Save As File..."), this, [this, id] { savePart(id, Part::Layer); });
        menu.addSeparator();
        // (Up and down step out of its folder at its end, and into a folder beside it.)
        menu.addAction(tr("Move Up"), this, [this, id] {
                m_view.tryEdit(tr("Move layer"), [&](Editor& ed) { ed.stepLayer(id, -1); });
            })->setEnabled(index > 0 || folder != core::kNoId);
        menu.addAction(tr("Move Down"), this, [this, id] {
                m_view.tryEdit(tr("Move layer"), [&](Editor& ed) { ed.stepLayer(id, 1); });
            })->setEnabled(index + 1 < static_cast<int>(all.size()) || folder != core::kNoId);
        if (folder == core::kNoId) {
            menu.addAction(tr("New Folder With This Layer"), this, [this, id] {
                m_view.tryEdit(tr("New folder"), [&](Editor& ed) { ed.addFolder(tr("Folder"), {id}); });
            });
            QMenu* into = menu.addMenu(tr("Move Into Folder"));
            for (const core::Folder& f : s.folders()) {
                const Id fid = f.id;
                into->addAction(QString::fromStdString(f.name), this, [this, id, fid] {
                    m_view.tryEdit(tr("Move into folder"), [&](Editor& ed) { ed.setLayerFolder(id, fid); });
                });
            }
            into->setEnabled(!s.folders().empty());
        }
        else {
            menu.addAction(tr("Take Out of Folder"), this, [this, id] {
                m_view.tryEdit(tr("Take out of folder"), [&](Editor& ed) { ed.setLayerFolder(id, core::kNoId); });
            });
        }
        menu.addSeparator();
        menu.addAction(tr("Delete"), this, [this, id] { deleteLayer(id); })->setEnabled(all.size() > 1);
    }
    else if (item && item->data(kName, kIsImageRole).toBool()) {
        const Id id = item->data(kName, kIdRole).toUInt();
        if (s.hasImage(id)) {
            const bool visible = s.image(id).visible;
            menu.addSeparator();
            menu.addAction(tr("Place / Calibrate"), this, [this, id] {
                    m_doc.setActiveLayer(m_doc.sketch().image(id).layer);
                    m_view.editImage(id);
                })->setEnabled(visible);
            menu.addAction(tr("Trace..."), this, [this, id] {
                    m_doc.setActiveLayer(m_doc.sketch().image(id).layer);
                    m_view.traceImage(id);
                })->setEnabled(visible);
            menu.addAction(visible ? tr("Hide") : tr("Show"), this, [this, id] {
                core::Image im = m_doc.sketch().image(id);
                im.visible = !im.visible;
                m_view.tryEdit(im.visible ? tr("Show image") : tr("Hide image"), [&](Editor& ed) { ed.setImage(im); });
            });
            menu.addSeparator();
            menu.addAction(tr("Delete"), this,
                           [this, id] { m_view.tryEdit(tr("Delete image"), [&](Editor& ed) { ed.remove(id); }); });
        }
    }
    else if (item) {
        const Id id = item->data(kName, kIdRole).toUInt();
        const std::vector<Id> siblings = s.sublayersOf(s.layerOfSublayer(id));
        const int index = static_cast<int>(std::ranges::find(siblings, id) - siblings.begin());
        menu.addSeparator();
        menu.addAction(tr("Edit This Sublayer"), this, [this, id] { m_doc.setActiveSublayer(id); });
        menu.addAction(s.sublayer(id).visible ? tr("Hide") : tr("Show"), this,
                       [this, id] { m_doc.setSublayerVisible(id, !m_doc.sketch().sublayer(id).visible); });
        menu.addAction(tr("Rename"), this, [this, item] { m_tree->editItem(item, kName); });
        menu.addAction(tr("Move Selection Here"), this, [this, id] { moveSelectionTo(id); })
            ->setEnabled(!m_view.selection().empty());
        menu.addAction(tr("Info..."), this, [this, id] { showSublayerInfo(id); });
        menu.addAction(tr("Save As File..."), this, [this, id] { savePart(id, Part::Sublayer); });
        menu.addSeparator();
        menu.addAction(tr("Move Up"), this, [this, id, index] {
                m_view.tryEdit(tr("Move sublayer"), [&](Editor& ed) { ed.moveSublayer(id, index - 1); });
            })->setEnabled(index > 0);
        menu.addAction(tr("Move Down"), this, [this, id, index] {
                m_view.tryEdit(tr("Move sublayer"), [&](Editor& ed) { ed.moveSublayer(id, index + 1); });
            })->setEnabled(index + 1 < static_cast<int>(siblings.size()));
        menu.addSeparator();
        menu.addAction(tr("Delete"), this, [this, id] { deleteSublayer(id); })->setEnabled(siblings.size() > 1);
    }
    menu.exec(m_tree->viewport()->mapToGlobal(at));
}

// ---------------------------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------------------------

void BrowserPanel::rebuildPages()
{
    m_fillingPages = true;
    m_pages->clear();
    for (int i = 0; i < m_doc.pageCount(); ++i) {
        auto* item = new QListWidgetItem(m_doc.pageName(i), m_pages);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        if (i == m_doc.currentPage()) {
            QFont bold = item->font();
            bold.setBold(true);
            item->setFont(bold);
        }
    }
    m_pages->setCurrentRow(m_doc.currentPage());
    m_pagesBox->setVisible(m_doc.pageCount() > 1);
    // As tall as its pages (up to six; then it scrolls).
    int height = 2 * m_pages->frameWidth() + 2;
    for (int i = 0; i < std::min(m_pages->count(), 6); ++i) {
        height += std::max(m_pages->sizeHintForRow(i), m_pages->fontMetrics().height() + 4);
    }
    m_pages->setFixedHeight(height);
    m_pagesBox->updateGeometry();
    m_fillingPages = false;
}

void BrowserPanel::say(const QString& problem)
{
    if (!problem.isEmpty()) {
        QMessageBox::warning(this, tr("Pages"), problem);
    }
}

void BrowserPanel::addPage()
{
    QString why;
    if (m_doc.addPage({}, &why) < 0) {
        say(why);
        return;
    }
    m_view.fitAll();
    // (named "Page n": rename it straight away)
    if (QListWidgetItem* item = m_pages->item(m_doc.currentPage())) {
        m_pages->editItem(item);
    }
}

void BrowserPanel::duplicatePage(int index)
{
    QString why;
    if (m_doc.duplicatePage(index, &why) < 0) {
        say(why);
    }
}

void BrowserPanel::deletePage(int index, bool ask)
{
    if (ask && QMessageBox::question(this, tr("Delete page"),
                                     tr("Delete the page %1 and everything on it?").arg(m_doc.pageName(index)))
                   != QMessageBox::Yes) {
        return;
    }
    QString why;
    if (!m_doc.deletePage(index, &why)) {
        say(why);
    }
}

void BrowserPanel::importPages()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Import as New Pages"), QString(),
                                                      tr("Setsquare drawings (*.setsq)"));
    if (path.isEmpty()) {
        return;
    }
    const int before = m_doc.pageCount();
    QString why;
    m_doc.importPages(path, &why);
    say(why);
    if (m_doc.pageCount() != before) {
        m_view.fitAll();
    }
}

void BrowserPanel::showPagesMenu(const QPoint& at)
{
    QListWidgetItem* item = m_pages->itemAt(at);
    const int index = item ? m_pages->row(item) : m_doc.currentPage();
    QMenu menu(this);
    menu.addAction(tr("New Page"), this, &BrowserPanel::addPage);
    menu.addAction(tr("Import File as New Pages..."), this, &BrowserPanel::importPages);
    if (item) {
        menu.addSeparator();
        menu.addAction(tr("Rename"), this, [this, item] { m_pages->editItem(item); });
        menu.addAction(tr("Duplicate"), this, [this, index] { duplicatePage(index); });
        QAction* up = menu.addAction(tr("Move Up"), this, [this, index] {
            QString why;
            m_doc.movePage(index, index - 1, &why);
            say(why);
        });
        up->setEnabled(index > 0);
        QAction* down = menu.addAction(tr("Move Down"), this, [this, index] {
            QString why;
            m_doc.movePage(index, index + 1, &why);
            say(why);
        });
        down->setEnabled(index + 1 < m_doc.pageCount());
        menu.addSeparator();
        QAction* remove = menu.addAction(tr("Delete"), this, [this, index] { deletePage(index); });
        remove->setEnabled(m_doc.pageCount() > 1);
    }
    menu.exec(m_pages->viewport()->mapToGlobal(at));
}