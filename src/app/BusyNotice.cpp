#include "BusyNotice.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

BusyNotice::BusyNotice(QWidget* window)
    : QFrame(window)
{
    setObjectName(QStringLiteral("busyNotice"));
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);  // (opaque: the drawing under it isn't repainted with it)
    m_label = new QLabel(this);
    m_bar = new QProgressBar(this);
    m_bar->setRange(0, 0);  // (no end known: it moves to say it's alive)
    m_bar->setTextVisible(false);
    m_bar->setMaximumHeight(6);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_cancel->setObjectName(QStringLiteral("busyCancel"));
    m_cancel->setToolTip(tr("Stop it (Esc): what it did so far is undone"));
    connect(m_cancel, &QPushButton::clicked, this, [this] { m_cancelled = true; });
    auto* text = new QVBoxLayout;
    text->addWidget(m_label);
    text->addWidget(m_bar);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(12, 8, 8, 8);
    row->addLayout(text, 1);
    row->addWidget(m_cancel);
    hide();
}

bool BusyNotice::pump(const QString& what)
{
    if (!m_active) {
        m_active = true;
        m_cancelled = false;
        qApp->installEventFilter(this);
        QApplication::setOverrideCursor(Qt::BusyCursor);
        place();
        show();
        raise();
    }
    const QString text = tr("Running %1...").arg(what);
    if (m_label->text() != text) {
        m_label->setText(text);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    return !m_cancelled;
}

void BusyNotice::finish()
{
    if (!m_active) {
        return;
    }
    m_active = false;
    qApp->removeEventFilter(this);
    QApplication::restoreOverrideCursor();
    hide();
}

void BusyNotice::place()
{
    QWidget* window = parentWidget();
    adjustSize();
    const int width = std::max(320, sizeHint().width());
    resize(width, sizeHint().height());
    move((window->width() - width) / 2, window->height() / 4);
}

bool BusyNotice::mine(QObject* object) const
{
    for (; object; object = object->parent()) {
        if (object == this) {
            return true;
        }
    }
    return false;
}

bool BusyNotice::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
                m_cancelled = true;
                return true;
            }
            [[fallthrough]];
        case QEvent::KeyRelease:
        case QEvent::ShortcutOverride:
        case QEvent::Shortcut:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
        case QEvent::Wheel:
        case QEvent::ContextMenu:
        case QEvent::Drop:
            return !mine(watched);  // (the notice's own: Cancel)
        case QEvent::Close:
            event->ignore();  // (not with a script running: Cancel it first)
            return true;
        default:
            return false;
    }
}
