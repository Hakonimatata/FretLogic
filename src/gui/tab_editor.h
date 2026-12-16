#pragma once
// Editing logic shared by the timeline tab view and the page view: the caret,
// note selection helpers, keyboard commands and the note context menu. Views
// only translate mouse positions to (tick, string) and paint.

#include <QElapsedTimer>
#include <QObject>
#include <functional>
#include <string>
#include <vector>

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
    // Ctrl+Left/Right (or Alt): the selection one step along the grid (stepNotes).
    void stepSelection(int direction);
    // New notes (double-click, a digit at the caret) get the length of the last note you added
    // or the last length you set (note values, + - .); before that one grid step (at least a 1/16).
    Tick newNoteLength() const;
    static QString lengthName(Tick t);  // "eighth", "dotted quarter", ... or "1.25 beats"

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
    void escape();  // hide the positions, then clear the selection, then the loop range

    // Positions (A, or the button in the note bar): the other strings the selected note can be
    // played on are shown in the tab (Timeline and Page), and a click on one moves the note
    // there. It stays on while you click other notes, until A or Esc.
    struct PositionChoice {
        FretPosition position;
        double cost = 0.0;     // extra playing difficulty for the passage, against the easiest
        bool easiest = false;  // the fingering optimiser's choice
    };
    bool showPositions() const { return showPositions_; }
    void setShowPositions(bool on);
    // The other positions of the selected note (its current one left out). Empty unless the
    // positions are shown and exactly one note is selected.
    const std::vector<PositionChoice>& positionChoices() const { return choices_; }
    const std::string& positionsNote() const { return choicesNote_; }
    void choosePosition(const FretPosition& pos);

    // Select Alike (Ctrl+Shift+A): every bar with the same notes at the same place in the bar
    // joins the selection (app/alike.h). Edits then go to all of them; a fret typed on one note
    // and Ctrl+Up/Down change the same note in each place.
    void selectAlike();
    // Highlight Alike (off by default): while notes are selected, the other places with the
    // same notes get a soft outline in the tab, without selecting them.
    bool showAlike() const { return showAlike_; }
    void setShowAlike(bool on);
    const IdSet& alikeHighlight() const { return alikeShown_; }  // empty unless shown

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
    void positionsChanged();  // shown, hidden, or other choices (another note, an edit)
    void alikeChanged();      // other notes to outline (Highlight Alike)

private:
    void updateChoices();
    void refreshAlike(bool announce);
    // The notes an edit of the primary note goes to: its part in every alike place after
    // Select Alike, else just the primary note.
    std::vector<std::string> primaryRole() const;
    void rememberLength();  // the selected note's length becomes the length of new notes
    void scaleLength(const QString& label, double factor);
    Controller* c_;
    Tick lastLength_ = 0;  // 0: one grid step
    Tick caretTick_ = 0;
    int caretString_ = 1;
    QString digitBuffer_;
    QElapsedTimer digitTimer_;
    bool showPositions_ = false;
    std::vector<PositionChoice> choices_;
    std::string choicesNote_;
    std::vector<std::vector<std::string>> alikeGroups_;  // after Select Alike, while that selection lasts
    bool showAlike_ = false;
    IdSet alikeShown_;
};

}  // namespace fl::ui
