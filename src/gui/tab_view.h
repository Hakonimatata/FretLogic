#pragma once

#include <QWidget>
#include <optional>
#include <string>
#include <unordered_set>

#include "app/editing.h"
#include "gui/tab_editor.h"
#include "core/notes.h"
#include "tab/rhythm.h"

namespace fl::ui {

class Controller;
class TabEditor;
class TimelineModel;

// Time-proportional tablature editor ("Timeline" view): string lines, fret
// numbers at their musical positions, bar lines, rhythm stems/beams, technique
// marks, selection and a caret for keyboard entry. Editing commands live in the
// shared TabEditor; all edits go through the Controller (undoable).
class TabView : public QWidget {
    Q_OBJECT
public:
    TabView(Controller* controller, TimelineModel* timeline, TabEditor* editor, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {800, 260}; }
    QSize minimumSizeHint() const override { return {200, 190}; }
    void setPaper(bool paper);  // white page colours instead of the dark theme
    bool paper() const { return paper_; }
    QRectF noteRect(const TabNote& n) const;  // where a note is drawn (also for the smoke tests)
    // The other positions of the selected note while they are shown (TabEditor::showPositions):
    // a fret number on each string it can be played on, in the note's column.
    struct PositionBox {
        QRectF rect;
        TabEditor::PositionChoice choice;
    };
    std::vector<PositionBox> positionBoxes() const;

signals:
    void hint(const QString& text);

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;

private:
    struct Colors {
        QColor bg, gutter, staff, bar, text, muted, faint, border;
    };
    Colors viewColors() const;

    int staffTop() const { return 40; }
    int lineGap() const;
    double stringY(int string) const { return staffTop() + (string - 1) * lineGap(); }
    int staffBottom() const;
    double tickX(Tick t) const;
    Tick tickAtX(double x, bool snap) const;
    int stringAtY(double y) const;
    const TabNote* noteAt(QPointF pos) const;
    // The note whose slide or slur mark (drawn before it) is under pos: a click on the mark
    // selects that note, so / or H removes the mark.
    const TabNote* techniqueNoteAt(QPointF pos) const;
    bool playheadHit(QPointF pos) const;

    void rebuildRhythm();
    void paintRhythm(QPainter& p, const Colors& col);
    void paintTechniques(QPainter& p, const Colors& col);
    void paintPositions(QPainter& p, const Colors& col);
    int positionAt(QPointF pos) const;  // index into positionBoxes(), or -1

    Controller* c_;
    TimelineModel* tl_;
    TabEditor* ed_;
    std::vector<Measure> measures_;
    std::vector<TabNote> sortedNotes_;  // visible notes, matching measures_
    bool paper_ = false;

    enum class Drag { None, Rubber, Move, Playhead, Pan };
    Drag drag_ = Drag::None;
    QPointF pressPos_;
    QRectF rubber_;
    Tick moveDelta_ = 0;
    bool pressedOnSelected_ = false;
    std::string pressedNote_;
    std::string toggleNote_;  // Ctrl+press on a note: toggled on release unless a rectangle is dragged
    IdSet rubberBase_;        // the selection when a Ctrl/Shift rectangle started
    double panScrollS_ = 0;
    double lastPlayheadX_ = -1;
    int hoverPosition_ = -1;
    std::unordered_set<std::string> sounding_;  // notes drawn as sounding (partial repaints while playing)
};

}  // namespace fl::ui
