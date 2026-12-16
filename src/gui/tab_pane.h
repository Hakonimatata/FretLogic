#pragma once
// The tab editor area: an editing toolbar above three interchangeable views of the
// same tab - "Timeline" (time-proportional, lines up with the waveform), "Page" (A4
// sheets exactly as printed) and "Piano Roll" (notes by pitch on the waveform's time
// axis; the tab fingers them). Timeline and Page share one TabEditor (caret,
// selection, keyboard commands).

#include <QWidget>

class QAction;
class QComboBox;
class QScrollArea;
class QStackedWidget;
class QToolBar;
class QLabel;

namespace fl::ui {

class Controller;
class PageView;
class Inspector;
class PianoRollView;
class TabEditor;
class TabView;
class TimelineModel;

class TabPane : public QWidget {
    Q_OBJECT
public:
    TabPane(Controller* c, TimelineModel* timeline, QWidget* parent = nullptr);
    TabEditor* editor() const { return editor_; }
    TabView* timelineView() const { return tab_; }
    PageView* pageView() const { return page_; }
    PianoRollView* pianoRoll() const { return roll_; }
    Inspector* noteBar() const { return noteBar_; }
    bool pageMode() const;
    void setPageMode(bool page);
    enum View { TimelineView = 0, PageMode = 1, PianoRoll = 2 };
    View view() const;
    void setView(View v);
    void setFollowPlayhead(bool on);
    void layoutChanged();  // the page layout settings changed elsewhere (the PDF dialog)
    // Zoom follows the view: the shared time axis in Timeline and Piano Roll (the waveform
    // zooms with it), the sheet in Page. Fit: the whole song, or the page width.
    void zoomIn();
    void zoomOut();
    void fit();
    void focusEditor();
    // Edit > Paste: after the selected note, else at the caret (tab views) or at the
    // playhead (piano roll, which has no caret).
    void paste();
    // "Expand": the editor takes the height the waveform had (the waveform shrinks to a strip).
    bool expanded() const;
    void setExpanded(bool on);

signals:
    void hint(const QString& text);
    void pageModeChanged(bool page);
    void expandToggled(bool on);

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    void setPagePaper(bool paper);  // the page area's backdrop follows the paper (theme.cpp)
    void updateActions();
    Controller* c_;
    TabEditor* editor_;
    TabView* tab_;
    PageView* page_;
    PianoRollView* roll_;
    Inspector* noteBar_ = nullptr;
    QComboBox* snap_;
    QAction* rollAct_;
    QAction* snapAct_;
    QAction *rowsTallerAct_, *rowsShorterAct_, *expandAct_, *laneAct_;
    QScrollArea* pageScroll_;
    QStackedWidget* stack_;
    QToolBar* bar_;
    QAction *timelineAct_, *pageAct_, *paperAct_, *zoomOutAct_, *zoomInAct_, *fitAct_, *zoomLabelAct_;
    QAction* layoutAct_ = nullptr;  // the page layout menu (page view only)
    QAction* compactAct_ = nullptr;  // Compact (page view only)
    // The note tools (techniques, durations, legato, lock, delete) show only with a selection;
    // without one a short hint stands in their place. They are the last items in the bar, so
    // nothing else moves when they come and go.
    QList<QAction*> noteActs_;
    QAction* noteHintAct_ = nullptr;
    bool notesShown_ = true;
    TimelineModel* timeline_;
    QLabel* zoomLabel_;
    bool fitPending_ = true;
};

}  // namespace fl::ui
