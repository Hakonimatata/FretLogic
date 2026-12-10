#pragma once
// Editing logic shared by the timeline tab view and the page view: the caret,
// note selection helpers, keyboard commands and the note context menu. Views
// only translate mouse positions to (tick, string) and paint.

#include <QElapsedTimer>
#include <QObject>
#include <functional>

#include "app/editing.h"
#include "core/notes.h"

class QKeyEvent;
class QWheelEvent;
class QMenu;

namespace fl::ui {

class Controller;

class TabEditor : public QObject {
    Q_OBJECT
public:
    explicit TabEditor(Controller* c, QObject* parent = nullptr);

    Tick caretTick() const { return caretTick_; }
    int caretString() const { return caretString_; }
    const QString& digitBuffer() const { return digitBuffer_; }
    void setCaret(Tick t, int string);
    void clearDigits() { digitBuffer_.clear(); }

    void selectNote(const std::string& id, bool add, bool toggle);
    void moveSelectionInTime(int direction);
    void moveVertical(int direction);
    void enterDigit(int digit);
    void editSelection(const QString& label, const std::function<void(Project&, const IdSet&)>& fn);
    void addNoteAt(Tick t, int string, int fret = 0);

    void deleteSelection();
    void splitSelection();
    void mergeSelection();
    void toggleLock();
    void selectAll();
    void cut();
    void paste();
    // Copies of the selection right after it (whole beats or bars later); the copies are selected.
    void duplicateSelection();
    void setTechnique(Technique t);
    void toggleLetRing();
    void toggleMute();  // M: muted notes are grey, not played and not exported
    void setDuration(Tick ticks);
    void legato();  // quick legato (Ctrl+L): only the selected notes
    void escape();  // clear the selection, then the loop range

    // Returns true when the key was handled.
    bool handleKey(QKeyEvent* e);
    // Alt+wheel over a note (FL Studio): changes its velocity, or the selection's when the
    // note is selected. Returns true when the wheel was used for that.
    bool velocityWheel(const TabNote* hit, QWheelEvent* e);
    // Fills a context menu for the note under the mouse (or the caret position when hit is null).
    void fillContextMenu(QMenu& m, const TabNote* hit);

signals:
    void caretChanged();
    void ensureVisible(Tick t);
    void hint(const QString& text);

private:
    Controller* c_;
    Tick caretTick_ = 0;
    int caretString_ = 1;
    QString digitBuffer_;
    QElapsedTimer digitTimer_;
};

}  // namespace fl::ui
