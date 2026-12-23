#pragma once

#include <core/Sketch.h>

#include <QWidget>

#include <functional>
#include <set>

class Document;
class QListWidget;
class QTreeWidget;
class QTreeWidgetItem;
class SketchView;

// The drawing's pages first (click one to show it; double-click to rename; the + button and the
// right-click menu add, duplicate, import, reorder and delete them). Then a Fusion-style browser of
// the page shown: its layers (the first on top), and under each its sublayers.
// Each row has an eye (show/hide) and a marker for the active one: click it, or the name, to edit
// that layer / sublayer. Other layers' geometry can't be used except by projecting it (Project);
// other sublayers of the active layer show faded, as references. Double-click a name (or F2) to
// rename; the + button and the right-click menu add, delete, reorder, and move the selection into
// a sublayer. Each layer also lists its reference images (Insert Image): click one to place it,
// the eye to hide it. Layers can be kept in folders (only to keep things tidy): a folder's eye
// shows or hides all its layers; Move Up / Move Down take a layer out of its folder at its end, and
// into a folder beside it.
class BrowserPanel : public QWidget
{
    Q_OBJECT

public:
    BrowserPanel(Document& doc, SketchView& view, QWidget* parent = nullptr);

    // The rows for a layer / sublayer (for tests).
    QTreeWidgetItem* rowForLayer(core::Id layer) const;
    QTreeWidgetItem* rowFor(core::Id sublayer) const;
    QTreeWidgetItem* rowForImage(core::Id image) const;
    QTreeWidgetItem* rowForFolder(core::Id folder) const;

    // Actions, as the buttons and menu do them.
    void addLayer();
    void addSublayer();  // in the active layer
    void deleteLayer(core::Id layer, bool ask = true);
    void deleteSublayer(core::Id sublayer, bool ask = true);
    void moveSelectionTo(core::Id sublayer);
    // What's noted about a sublayer (what made it, how: a trace's settings), and what's in it.
    void showSublayerInfo(core::Id sublayer);
    void addFolder();  // with the active layer in it (if it's in none)
    void setFolderVisible(core::Id folder, bool visible);  // all its layers
    // Pages, as the buttons and menu do them.
    void addPage();
    void duplicatePage(int index);
    void deletePage(int index, bool ask = true);
    void importPages();
    QListWidget* pagesList() const { return m_pages; }

private:
    void rebuild();
    void rebuildPages();
    void showPagesMenu(const QPoint& at);
    void say(const QString& problem);  // (a page refused: why)
    void showMenu(const QPoint& at);
    // A layer, sublayer or folder (its layers), as a drawing of its own (asks where).
    enum class Part { Layer, Sublayer, Folder };
    void savePart(core::Id id, Part part);
    bool isLayerRow(const QTreeWidgetItem* item) const;
    bool isFolderRow(const QTreeWidgetItem* item) const;
    // The first row (any depth) that `match` says.
    QTreeWidgetItem* findRow(const std::function<bool(const QTreeWidgetItem*)>& match) const;

    Document& m_doc;
    SketchView& m_view;
    QTreeWidget* m_tree;
    QWidget* m_pagesBox = nullptr;  // (the pages' heading and list: shown with more than one)
    QListWidget* m_pages = nullptr;
    bool m_fillingPages = false;
    bool m_rebuilding = false;
    QString m_shownKey;  // what the tree shows (to skip needless rebuilds)
    std::set<core::Id> m_collapsed;  // folders closed (here only: not part of the drawing)
};
