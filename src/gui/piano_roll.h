#pragma once

#include <QHash>
#include <QPixmap>
#include <QStaticText>
#include <QWidget>
#include <map>
#include <optional>
#include <string>

#include "app/editing.h"
#include "core/notes.h"

namespace fl::ui {

class Controller;
class TabEditor;
class TimelineModel;

// Piano roll: the tab's notes as bars on pitch rows, on the same time axis as the
// waveform. Notes are entered by pitch and the tab finds where to play them: notes
// drawn or moved here stay unlocked and the fingering is re-optimised (the string/fret
// it chose is written on each bar).
//   ruler: click or drag to seek
//   empty space: click to add a note (drag right for a longer one); new notes get the
//     length of the last note drawn, resized or clicked (as in FL Studio)
//   Ctrl+drag (anywhere, also from a note): select the notes in a rectangle, as in FL
//     Studio; Ctrl+Shift+drag adds to the selection; Shift+drag on empty space selects too
//   note: click to select (Ctrl or Shift toggles), drag to move in time and pitch, drag an
//     edge to change the start or length, Shift+drag a note to copy it
//   right-click a note: delete it; right-drag: delete every note it passes over (FL Studio)
//   Shift+right-click / Shift+right-drag: mute or unmute the notes (grey: not played or
//     exported); M does the same for the selection
//   velocity lane (bottom, toggled in the toolbar): drag to draw velocities, as in FL
//     Studio's event editor; with notes selected only those change
//   Alt while dragging: no snapping; the Snap box chooses the grid (or Off)
//   middle button: drag to pan in time and pitch
//   Del deletes, ↑/↓ moves a semitone (Shift or Ctrl: an octave), ←/→ one grid step; the tab
//   editor's letter keys (H, /, B, N, R, L, S, J, + - .) and Enter, Home, End work too.
//   wheel scrolls time, Shift+wheel scrolls pitch, Ctrl+wheel zooms time.
//   Alt+wheel over a note changes its velocity (the whole selection when the note is in
//   it; as in FL Studio); Alt+wheel elsewhere, or Ctrl+Alt+wheel anywhere, makes the key
//   rows taller or shorter. Each note shows its velocity as a bar along its bottom.
class PianoRollView : public QWidget {
    Q_OBJECT
public:
    PianoRollView(Controller* controller, TimelineModel* timeline, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {800, 320}; }
    QSize minimumSizeHint() const override { return {200, 160}; }

    // Snap grid: 0 = the project grid, 1 = off, then 1/4, 1/8, 1/16, 1/32, 1/8 and 1/16 triplets.
    static QStringList snapNames();
    void setSnap(int index);
    int snap() const { return snap_; }
    // The shared tab editor: technique, duration and navigation keys are passed on to it.
    void setEditor(TabEditor* editor);
    // Height of a key row in pixels (at least enough to fill the view), kept between sessions.
    double keyHeight() const { return keyH_; }
    void zoomRows(double factor, double anchorY = -1);  // anchorY: the pitch under it stays put
    // The velocity lane along the bottom (FL Studio's event editor), kept between sessions.
    bool velocityLane() const { return lane_; }
    int topVisiblePitch() const;  // the pitch of the top row on screen (smoke tests)
    int bottomVisiblePitch() const { return topVisiblePitch() - visibleRows() + 1; }
    int pitchAt(double y) const { return pitchAtY(y); }  // smoke tests
    double xAtTick(Tick t) const { return tickX(t); }     // smoke tests
    QRectF noteBox(const TabNote& n) const { return noteRect(n); }  // smoke tests
    void setVelocityLane(bool on);

signals:
    void hint(const QString& text);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    enum class Drag { None, Seek, Create, Move, ResizeLeft, ResizeRight, Rubber, Pan, Erase, Mute, Velocity, Junction };
    enum class Part { None, Body, LeftEdge, RightEdge };

    int lowPitch() const;
    int highPitch() const;
    int rows() const { return highPitch() - lowPitch() + 1; }
    double rowH() const;
    int visibleRows() const;
    int rollBottom() const;   // bottom of the pitch rows (the lane, when shown, is below)
    QRectF laneRect() const;  // the velocity lane; empty when hidden
    void swipe(QPointF from, QPointF to);  // right-drag: collects the notes passed over
    void drawVelocities(QPointF from, QPointF to);  // lane drag: sets the stems under the path
    double pitchTop(int pitch) const;  // y of the top of a pitch row
    int pitchAtY(double y) const;
    double tickX(Tick t) const;
    double ticksAtX(double x) const;
    Tick snapTicks() const;  // 0 = off
    Tick snapped(double ticks, bool free) const;  // nearest grid line
    Tick snapDown(double ticks, bool free) const;  // grid line at or before
    QRectF noteRect(const TabNote& n) const;
    const TabNote* noteAt(QPointF pos, Part* part = nullptr) const;
    void clampScroll();
    void selectOnly(const std::string& id);
    void centreOnNotes();
    void followLiveNotes();  // while recording: the live notes kept in view (vertically)
    bool anyNoteInView() const;  // some note row is on screen
    IdSet rubberSelection() const;  // what the selection becomes if the rubber band is released now
    void revealPrimary();           // scrolls a newly selected single note into view
    void setHoverPitch(int pitch);
    void showVelocity(const std::string& id, double velocity);  // brief label on the note

    Controller* c_;
    TimelineModel* tl_;
    TabEditor* ed_ = nullptr;
    int snap_ = 0;
    int scrollRow_ = 0;  // rows hidden above (from the highest pitch down)
    double keyH_ = 14;   // wanted row height (rowH() stretches it to fill the view)
    std::string velocityNote_;  // the note whose velocity label is shown
    double velocityShown_ = 0;
    int velocityTicket_ = 0;
    double lastPlayheadX_ = -1;
    bool lane_ = true;
    IdSet swiped_;            // notes a right-drag passed over (deleted or muted on release)
    QPointF lastSwipe_;
    int laneGesture_ = 0;

    Drag drag_ = Drag::None;
    QPointF pressPos_;
    bool moved_ = false;
    std::string dragNote_;
    Tick createStart_ = 0, createEnd_ = 0;
    int createPitch_ = 0;
    std::optional<Tuning> createTuning_;  // drawing below the tuning: the tuning that reaches the note
    bool createSizing_ = false;           // Shift: the drag sets the new note's length (else it moves it)
    Tick deltaTicks_ = 0;
    int deltaPitch_ = 0;
    Tick spanStart_ = 0, spanLength_ = 0;  // the dragged note's span while resizing
    Tick resizeMin_ = 0;                  // shortest length while resizing
    // A note's span while an edge is dragged: every selected note gets the dragged note's change
    // (right edge: the same added length; left edge: the same start shift), FL Studio style.
    std::pair<Tick, Tick> resizedSpan(const TabNote& n, const TabNote& dragged, bool leftEdge) const;
    // Paint caches: "string/fret" labels laid out once per font, and the velocity-lane dots.
    const QStaticText& fretLabel(int string, int fret) const;
    const QPixmap& laneDot(const QColor& c, bool big) const;
    mutable QHash<int, QStaticText> labels_;
    mutable QHash<quint64, QPixmap> dots_;
    QFont labelFont_;
    QRectF rubber_;
    bool rubberAdd_ = false;  // Ctrl+Shift: the rectangle adds to the selection
    IdSet rubberBase_;        // the selection when the rubber band started
    std::string toggleNote_;  // Ctrl/Shift+press on a note: toggles it when the mouse does not move
    bool clone_ = false;      // Shift+drag on a note copies it
    // Shift+drag on the edge where notes meet (FL Studio): the notes ending and starting
    // there, and their spans as the drag would leave them (drawn live, one edit on release).
    NoteJunction junction_;
    std::map<std::string, std::pair<Tick, Tick>> junctionPreview_;
    // The meeting point under the mouse when pos is on a note edge (with the notes taking
    // part: the selection, if the note is in a selection of several, else every note shown).
    std::optional<NoteJunction> junctionAt(QPointF pos) const;
    double seekTime(double x, bool free) const;  // where a click in the ruler puts the playhead
    Tick lastLength_ = 0;     // length of new notes (0 = one snap step)
    int hoverPitch_ = -1;
    double panScrollS_ = 0;
    int panRow_ = 0;
    int lastPreviewPitch_ = -1;
    bool centrePending_ = true;
    bool hadNotes_ = false;
    int lastHighPitch_ = -1;  // the top row's pitch: a new tuning keeps the rows where they were
};

}  // namespace fl::ui
