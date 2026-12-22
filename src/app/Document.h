#pragma once

#include "Editor.h"

#include <core/Export.h>
#include <core/Serialize.h>
#include <core/Sketch.h>
#include <core/Solver.h>

#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// Owns the sketch being edited. Every change goes through modify() (or a drag session), which
// snapshots the sketch for undo, re-solves, and notifies listeners.
class Document : public QObject
{
    Q_OBJECT

public:
    explicit Document(QObject* parent = nullptr);
    ~Document() override;

    const core::Sketch& sketch() const { return m_sketch; }
    // (In a transaction, an edit that left everything solved isn't diagnosed: what this says is
    // worked out when it's asked for, or the transaction ends.)
    const core::SolveResult& solveResult() const;

    // Applies an edit as one undoable step. Exceptions from the edit (e.g. SketchError) leave
    // the sketch untouched and propagate to the caller. Not recorded: for tests and internals.
    void modify(const QString& label, const std::function<void(core::Sketch&)>& edit);

    // Same, through the recording Editor: the UI's way of changing geometry. The Python
    // equivalent of the edit is emitted via recorded().
    void edit(const QString& label, const std::function<void(Editor&)>& fn);
    // The next edit (only) merges into the last one if that had the same key and nothing has
    // happened since: one undo step and one recorded command for a run of them (each key typed
    // into a field is an edit).
    void setMergeKey(const QString& key) { m_nextMergeKey = key; }

    // Groups everything until endTransaction() into one undo step (e.g. a whole script).
    // Nests; undo/redo are refused while one is open.
    void beginTransaction();
    void endTransaction();
    bool inTransaction() const { return m_transactionDepth > 0; }
    // Everything since the (outermost) transaction began is undone when it ends: as if it never
    // happened (a script cancelled).
    void abandonTransaction() { m_abandon = inTransaction(); }

    // A batch of edits (in a transaction: a script's `with s.batch():`) checked together: an edit
    // in it that leaves everything solved isn't checked then for over-constraining or conflicts
    // (that check is most of an edit's time, and grows with the drawing). endBatch() checks them
    // all at once: if they would, everything since beginBatch() is undone, and it says why.
    // Nests (the outermost checks). endBatch(false): it went wrong (an error in it), all of it
    // undone unchecked.
    void beginBatch();
    std::optional<QString> endBatch(bool ok = true);  // (the problem, if it was undone)
    bool inBatch() const { return m_batchDepth > 0; }

    // While alive, nothing is emitted through recorded() (it still goes into the history); used
    // for calls made from Python, which is already code.
    class SilentRecording
    {
    public:
        explicit SilentRecording(Document& d)
            : m_doc(d)
        {
            ++m_doc.m_silence;
        }
        ~SilentRecording() { --m_doc.m_silence; }
        SilentRecording(const SilentRecording&) = delete;
        SilentRecording& operator=(const SilentRecording&) = delete;

    private:
        Document& m_doc;
    };

    // Adds a constraint unless it would over-constrain the sketch (conflicting or redundant
    // with what's there), as Fusion does. Returns the new id, or kNoId with *error set.
    // A midpoint whose "halfway" part is already implied becomes point-on-line instead (check
    // the returned constraint's type). A dimension that would over-constrain is added driven
    // instead (measuring only), with *error saying so.
    core::Id addConstraint(core::ConstraintType type, std::vector<core::Id> refs, double value = 0.0,
                           QString* error = nullptr, double labelX = 0.0, double labelY = 0.0,
                           std::uint8_t flip = 0);

    // Changes a dimension or feature value (pattern spacing/angle, offset distance), rejecting
    // values the solver can't satisfy. A feature's source geometry stays put.
    bool setDimensionValue(core::Id dimension, double value, QString* error = nullptr);  // (no longer an expression)
    // A dimension worked out from a sum or the parameters ("120 / 3", "width / 2"; see
    // core/Parameters.h), kept to be edited again. Just a number: a value. Recorded as
    // d12.value = "width / 2".
    bool setDimensionExpression(core::Id dimension, const QString& expression, QString* error = nullptr);
    // A dimension made driven (measuring only, holding nothing) or driving again (holding what it
    // measures now). Recorded as d12.driven = True.
    bool setDimensionDriven(core::Id dimension, bool driven, QString* error = nullptr);
    // A new parameter `name` from a dimension. Driving: the parameter takes its value (or sum),
    // and the dimension then uses the parameter. Driven: a driven parameter, always what the
    // dimension measures. Recorded as d12.to_parameter("name").
    bool dimensionToParameter(core::Id dimension, const QString& name, QString* error = nullptr);
    // (While dragging: what follows driven parameters, as it goes. See dragTo.)
    void followDriven(const std::function<bool()>& dragAgain);

    // The drawing's parameters. Each change works out again everything that uses them and
    // re-solves; false (with why, nothing changed) if that can't be done. Recorded as
    // s.parameter("width", "120"), s.rename_parameter(...), s.delete_parameter(...).
    bool setParameter(const QString& name, const QString& expression, QString* error = nullptr);  // (new: added)
    bool renameParameter(const QString& from, const QString& to, QString* error = nullptr);  // (and where it's used)
    bool deleteParameter(const QString& name, QString* error = nullptr);  // (not while something uses it)
    // Fixes (or frees) geometry: refused (with why) if that conflicts with its constraints (it
    // would have to move); constraints it makes redundant are allowed, and reported (see
    // core::SolveResult::redundant). Recorded as p12.fixed = True.
    bool setFixed(const std::vector<core::Id>& ids, bool fixed, QString* error = nullptr);
    // Groups items (curves, points) so they keep their places relative to each other (see
    // core/Groups.h). Checked like a constraint; kNoId (and why) if it can't be.
    core::Id addGroup(const std::vector<core::Id>& items, QString* error = nullptr);

    // Sublayers: which one is being edited, and which are shown. Not undo steps (like scrolling
    // the view), but saved with the drawing. (Adding, renaming, deleting and moving things between
    // sublayers are edits: see Editor.)
    void setActiveSublayer(core::Id sublayer);
    void setSublayerVisible(core::Id sublayer, bool visible);
    // Layers likewise.
    void setActiveLayer(core::Id layer);
    void setLayerVisible(core::Id layer, bool visible);

    // Moving a dimension label (no solve); one undo step per drag.
    void beginLabelDrag();
    void moveLabel(core::Id dimension, double dx, double dy);
    void endLabelDrag();

    // Interactive drag; the whole drag is one undo step.
    void beginDrag(const std::vector<core::Id>& points);
    void beginDragEdge(core::Id roundEntity, double x, double y);
    void dragTo(double dx, double dy);
    // The drag is stuck on something that looks free but is held exactly (see
    // core::Solver::dragLocked).
    bool dragLocked() const { return m_dragSolver && m_dragSolver->dragLocked(); }
    // Moves the dragged points rigidly: turned by `angle` degrees about `about`, then shifted.
    // Recorded as s.move(...).
    void dragMove(double dx, double dy, double angle, core::Vec2 about);
    // The horizontal/vertical constraints the move under way has dropped: turned other than by
    // half turns, they'd stop it (ids as they were before the drag). Empty if none.
    const std::vector<core::Id>& droppedByTurn() const { return m_dragDropped; }
    // The horizontal and vertical constraints held entirely within these points.
    static std::vector<core::Id> levelConstraints(const core::Sketch& sketch, const std::vector<core::Id>& points);
    void endDrag();
    void cancelDrag();  // restores the sketch to how it was when the drag began
    bool isDragging() const { return m_dragSolver != nullptr; }

    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    void undo();
    void redo();

    // Replaces the sketch wholesale (new document / load); clears history. Every sketch gets
    // an origin point.
    void reset(core::Sketch sketch = {});

    // --- command history ---
    // The Python commands that built the drawing (every page: page operations are among them), oldest first, one per edit: what the
    // recorder writes for UI actions and for calls made from scripts and the console. Undo takes
    // the undone commands off (redo puts them back), so replaying the history on a new sketch
    // rebuilds this one. Saved in .setsq files.
    const QStringList& history() const { return m_history; }
    // The history from `from` on (what a plugin's run recorded) as one line instead (empty: none).
    void collapseHistory(qsizetype from, const QString& line);
    // Runs again what a plugin made (see core::Generated), silently: set by the script host, used
    // when a parameter its answers use changes.
    void setRerun(std::function<void(core::Id generated)> rerun) { m_rerun = std::move(rerun); }
    // The history (or its first part) was recorded by an older version of the app, whose commands
    // made other things: replayed now, it may not rebuild the drawing exactly (see kRecorderVersion).
    bool historyFromOlderVersion() const { return !m_history.isEmpty() && m_historyRecorder < core::kRecorderVersion; }

    // Changes with every committed edit (not while a drag is in progress).
    quint64 revision() const { return m_revision; }

    // --- files ---
    QString filePath() const { return m_filePath; }  // empty until saved or opened
    bool isModified() const { return m_revision != m_savedRevision; }
    bool save(const QString& path, QString* error = nullptr);
    bool open(const QString& path, QString* error = nullptr);
    // Writes the drawing to `path` as save does, but as a copy: the document's own file and its
    // saved state stay as they were (for autosave; see Recovery).
    bool saveCopy(const QString& path, QString* error = nullptr) const;
    // Opens a copy autosaved before a crash as unsaved changes to `original` (empty: untitled), so
    // saving goes to the original.
    bool openRecovered(const QString& copy, const QString& original, QString* error = nullptr);
    // Writes part of the drawing as a drawing of its own (see core::merge::extract): items, whole
    // sublayers and layers. Doesn't change the document.
    bool savePart(const QString& path, const std::vector<core::Id>& items, const std::vector<core::Id>& sublayers,
                  const std::vector<core::Id>& layers, QString* error = nullptr);
    // Writes the drawing as SVG (see core/Export.h). Doesn't change the document.
    bool exportSvg(const QString& path, const core::exporter::SvgOptions& options, QString* error = nullptr);
    bool exportDxf(const QString& path, const core::exporter::DxfOptions& options, QString* error = nullptr);
    // A PDF of the drawing as the SVG export makes it (the page, at true size; or fitted round the
    // drawing): vectors, and text as text in its embedded font. Hatches are always their lines.
    bool exportPdf(const QString& path, const core::exporter::SvgOptions& options, QString* error = nullptr);
    // A PNG or JPEG (by the path's suffix) of the drawing as the PDF export draws it, at `dpi`
    // (saved in it, so it prints at true size). Text in its font; hatches as their lines.
    struct ImageOptions
    {
        double dpi = 300.0;
        bool transparent = false;  // PNG: nothing behind the drawing (else white; a page's colour shows anyway)
        int quality = 92;          // JPEG, 1-100
    };
    bool exportImage(const QString& path, const core::exporter::SvgOptions& options, const ImageOptions& image,
                     QString* error = nullptr);
    // How big exportImage would make it (pixels); empty if there's nothing to export.
    QSize exportImageSize(const core::exporter::SvgOptions& options, double dpi) const;
    static constexpr int kMaxImageSide = 32768;
    static constexpr qint64 kMaxImagePixels = 268'000'000;  // (about 1 GB while drawing it)
    void newSketch();

    // --- pages ---
    // A file holds pages: drawings of their own (geometry, layers, page setup, history), sharing
    // the parameters. The one shown is sketch(); the PDF export has them all.
    int pageCount() const { return static_cast<int>(m_pages.size()); }
    int currentPage() const { return m_shown; }
    QString pageName(int index) const;
    // Another page shown. Not an undo step (undo goes back to where an edit was, showing it).
    bool showPage(int index, QString* error = nullptr);
    // Undo steps. A new page is empty (named "Page n" unless given), after the one shown, and shown.
    int addPage(const QString& name = {}, QString* error = nullptr);
    int duplicatePage(int index, QString* error = nullptr);  // (its copy after it, shown)
    bool renamePage(int index, const QString& name, QString* error = nullptr);
    bool deletePage(int index, QString* error = nullptr);  // (not the only one)
    bool movePage(int from, int to, QString* error = nullptr);
    // A .setsq file's pages as new pages after the one shown (the first of them shown), named after
    // the file. Its parameters join the drawing's (those it shares by name: the drawing's).
    bool importPages(const QString& path, QString* error = nullptr);
    // A page's drawing as it is now: the shown one's sketch(); another's with the shared
    // parameters worked out, and solved.
    core::Sketch pageSketch(int index) const;

signals:
    // Geometry and/or structure changed; listeners should repaint and re-query.
    void changed();
    void undoStateChanged();
    void fileStateChanged();  // path or modified flag
    // Python equivalent of a user action that just happened (one or more lines).
    void recorded(const QString& python);
    // An edit was refused: these constraints, and fixed geometry they act on, are in its way.
    void blocked(const std::vector<core::Id>& items);
    // Pages added, renamed, deleted, moved, or another shown.
    void pagesChanged();

private:
    // The pages: the one shown has its sketch in m_sketch (its entry's is empty); the others' are
    // kept as they were left (shared by the undo steps holding them). The history is the whole
    // file's: page operations are in it (doc.add_page(...), doc.show_page(...)), so it rebuilds
    // every page.
    struct StoredPage
    {
        QString name;
        std::shared_ptr<const core::Sketch> sketch;
    };
    void recordShown();  // (doc.show_page(...): one for a run of them with nothing between)
    std::vector<StoredPage> m_pages{StoredPage{}};
    int m_shown = 0;
    // The page shown kept (into m_pages), and another brought out to be shown, with the shared
    // parameters (from the one before); *error if they don't work out there (it's shown anyway).
    void stashShown();
    void bringOut(int index, std::vector<core::Parameter> shared, QString* error);
    // A change to the pages as one undo step (or part of the open transaction).
    void pageEdit(const std::function<void()>& change);
    // Applied to each page not shown (kept changed: part of the edit under way).
    void forOtherPages(const std::function<void(core::Sketch&)>& change);
    core::Id newPageId() const;
    static void settle(core::Sketch& sketch);  // (solved, and what follows it brought up to date)

    void pushUndo(core::Sketch snapshot, QStringList history);
    // Replaces the current sketch with a new state as one undo step (or folds it into the
    // open transaction).
    void commit(core::Sketch next);
    void record(const QString& python);      // an edit: recorded and kept in the history
    void announce(const QString& python);    // recorded but not history (undo, save, ...)
    // Commits a solved working copy if it isn't more over-constrained than the current sketch.
    // `hold`: points to keep in place where the sketch leaves a choice.
    // edited: what the change was to (blamed, with what holds it, if the solve just fails).
    // `allowRedundant`: more constraints made redundant is fine (fixing what's constrained: the
    // constraints are then implied, as in Fusion); only a conflict or no solution refuses it.
    bool commitChecked(core::Sketch working, QString* error, const std::vector<core::Id>& hold = {},
                       const std::vector<core::Id>& edited = {}, bool allowRedundant = false);
    static std::vector<core::Id> blockersOf(const core::Sketch& s, const std::vector<core::Id>& constraints);
    static QString describeItem(const core::Sketch& s, core::Id id);
    core::Id midpointOnLine(const std::vector<core::Id>& refs, QString* error);
    core::Id collinearByPoint(const std::vector<core::Id>& refs, QString* error);
    // Writes an export (made by `make`, which may throw SketchError) to `path`.
    bool writeExport(const QString& path, const std::function<std::string()>& make, QString* error);
    // Solves and brings what follows the geometry up to date (texts on curves, fitted boxes,
    // fills); given how it was before an edit, fills go along with shapes that moved.
    void resolve(const core::Sketch* before = nullptr);
    void followProjections();  // while dragging

    core::Sketch m_sketch;
    mutable core::SolveResult m_result;
    mutable bool m_resultStale = false;  // (see solveResult)
    bool m_changedPending = false;       // (see notifyChanged)
    bool m_abandon = false;              // (see abandonTransaction)
    void notifyChanged();

    // Each history entry remembers its revision so undoing back to the saved state counts as
    // unmodified.
    struct Snapshot
    {
        core::Sketch sketch;
        quint64 revision;
        QStringList history;  // the commands that built `sketch`
        std::vector<StoredPage> pages;  // (and the pages then, the one shown)
        int shown = 0;
    };
    std::vector<Snapshot> m_undo;
    std::vector<Snapshot> m_redo;
    quint64 m_revision = 0;       // identifies the current state
    quint64 m_nextRevision = 1;
    quint64 m_savedRevision = 0;  // state last saved/opened
    static constexpr quint64 kNeverSaved = ~quint64(0);  // (no state is: recovered work is unsaved)
    QString m_filePath;

    std::unique_ptr<core::Solver> m_dragSolver;
    core::Sketch m_beforeDrag;
    bool m_dragMoved = false;
    bool m_labelDragging = false;
    QString m_nextMergeKey;
    QString m_lastMergeKey;
    quint64 m_lastMergeRevision = 0;

    // What the current drag is, for recording it when it ends.
    std::vector<core::Id> m_dragPoints;
    core::Id m_dragEdge = core::kNoId;
    double m_dragGrabX = 0.0, m_dragGrabY = 0.0;
    double m_dragDx = 0.0, m_dragDy = 0.0;
    bool m_dragIsMove = false;  // dragMove() rather than dragTo()
    double m_dragAngle = 0.0;
    core::Vec2 m_dragAbout;
    std::vector<core::Id> m_dragDropped;
    std::vector<std::pair<core::Id, double>> m_dragTexts;  // texts on dragged points, and their angles then
    core::Id m_labelDimension = core::kNoId;

    // Whether solving `now` would change nothing. In a batch, when the last edit left the sketch as
    // solving leaves it (m_batchSolved), only what this one added is looked at (see
    // core::solvedAfterAdding): quick, however big the drawing.
    bool stillSolved(const core::Sketch* before, core::Sketch& now);
    bool m_batchSolved = false;
    int m_batchDepth = 0;
    core::Sketch m_beforeBatch;
    QStringList m_historyBeforeBatch;
    std::vector<core::Id> m_redundantBeforeBatch, m_conflictingBeforeBatch;

    int m_transactionDepth = 0;
    core::Sketch m_beforeTransaction;
    QStringList m_historyBeforeTransaction;
    std::vector<StoredPage> m_pagesBeforeTransaction;
    int m_shownBeforeTransaction = 0;
    quint64 m_revisionBeforeTransaction = 0;
    bool m_transactionChanged = false;

    int m_silence = 0;
    std::function<void(core::Id)> m_rerun;
    QStringList m_history;
    int m_historyRecorder = core::kRecorderVersion;  // (saved with it; older: see historyFromOlderVersion)
};
