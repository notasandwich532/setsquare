#pragma once

#include <QFrame>

class QLabel;
class QProgressBar;
class QPushButton;

// The notice over the window while a script or plugin takes a while: what's running, and a
// Cancel button (Esc too). While it's up, the window's other input is held back: nothing can be
// edited (or the window closed) under a running script. The script host calls pump() from inside
// the script every tenth of a second or so (see script::UiHooks::busy).
class BusyNotice : public QFrame
{
public:
    explicit BusyNotice(QWidget* window);

    // Shows it (if it isn't up), and handles the window's events for a moment. False once it's
    // been cancelled.
    bool pump(const QString& what);
    void finish();  // the run is over: gone

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void place();
    bool mine(QObject* object) const;

    QLabel* m_label;
    QProgressBar* m_bar;
    QPushButton* m_cancel;
    bool m_active = false;
    bool m_cancelled = false;
};
