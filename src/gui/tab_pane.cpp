#include "gui/tab_pane.h"

#include <QActionGroup>
#include <QComboBox>
#include <QLabel>
#include <QMenu>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/inspector.h"
#include "gui/motion.h"
#include "gui/page_view.h"
#include "gui/piano_roll.h"
#include "gui/tab_editor.h"
#include "gui/tab_view.h"
#include "gui/theme.h"
#include "gui/timeline.h"

namespace fl::ui {

namespace {

// The page's scroll area. When the page (which has the focus) is hidden by a switch to another
// view, Qt moves the focus on and QScrollArea then scrolls to show the focused widget: the whole
// page, which centres it and moved the page every time you came back. The focus moves, the page
// stays where it was.
class PageScrollArea : public QScrollArea {
protected:
    bool focusNextPrevChild(bool next) override { return QWidget::focusNextPrevChild(next); }
};

}  // namespace

TabPane::TabPane(Controller* c, TimelineModel* timeline, QWidget* parent) : QWidget(parent), c_(c), timeline_(timeline) {
    editor_ = new TabEditor(c_, this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    bar_ = new QToolBar;
    bar_->setIconSize(QSize(18, 18));
    bar_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    bar_->setObjectName("editorBar");  // styled by the theme (theme.cpp), so it follows a theme switch
    v->addWidget(bar_);

    stack_ = new QStackedWidget;
    tab_ = new TabView(c_, timeline, editor_);
    page_ = new PageView(c_, editor_);
    pageScroll_ = new PageScrollArea;
    pageScroll_->setWidget(page_);
    pageScroll_->setWidgetResizable(false);
    pageScroll_->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    pageScroll_->setFrameShape(QFrame::NoFrame);
    pageScroll_->setObjectName("pageScroll");
    roll_ = new PianoRollView(c_, timeline);
    roll_->setEditor(editor_);
    stack_->addWidget(tab_);
    stack_->addWidget(pageScroll_);
    stack_->addWidget(roll_);
    v->addWidget(stack_, 1);
    // The selected note on one line under every view (it replaced the side panel's Note box).
    noteBar_ = new Inspector(c_, editor_);
    v->addWidget(noteBar_);

    // ---- view switch
    auto* group = new QActionGroup(this);
    timelineAct_ = bar_->addAction(tr("Timeline"));
    setIcon(timelineAct_, "timeline");
    timelineAct_->setToolTip(tr("Timeline view: tab under the waveform, time-proportional"));
    pageAct_ = bar_->addAction(tr("Page"));
    setIcon(pageAct_, "page");
    pageAct_->setToolTip(tr("Page view: A4 sheets exactly as they will be printed"));
    rollAct_ = bar_->addAction(tr("Piano Roll"));
    setIcon(rollAct_, "pianoroll");
    rollAct_->setToolTip(tr("Piano roll: draw and move notes by pitch on the waveform's time axis; the tab finds where "
                            "to play them"));
    for (QAction* a : {timelineAct_, pageAct_, rollAct_}) {
        a->setCheckable(true);
        group->addAction(a);
        if (auto* b = qobject_cast<QToolButton*>(bar_->widgetForAction(a))) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    }
    connect(timelineAct_, &QAction::triggered, this, [this] { setPageMode(false); });
    connect(pageAct_, &QAction::triggered, this, [this] { setPageMode(true); });
    connect(rollAct_, &QAction::triggered, this, [this] { setView(PianoRoll); });
    paperAct_ = bar_->addAction(tr("White paper"));
    setIcon(paperAct_, "paper");
    paperAct_->setCheckable(true);
    paperAct_->setToolTip(tr("Show the tab in black on white, like printed paper"));
    connect(paperAct_, &QAction::toggled, this, [this](bool on) {
        tab_->setPaper(on);
        page_->setPaper(on);
        setPagePaper(on);
        QSettings().setValue("editor/paper", on);
    });

    zoomOutAct_ = bar_->addAction(tr("Zoom out"));
    setIcon(zoomOutAct_, "zoom-out");
    connect(zoomOutAct_, &QAction::triggered, this, &TabPane::zoomOut);
    zoomLabel_ = new QLabel;
    zoomLabel_->setMinimumWidth(40);
    zoomLabel_->setAlignment(Qt::AlignCenter);
    zoomLabel_->setObjectName("muted");
    zoomLabelAct_ = bar_->addWidget(zoomLabel_);
    zoomInAct_ = bar_->addAction(tr("Zoom in"));
    setIcon(zoomInAct_, "zoom-in");
    connect(zoomInAct_, &QAction::triggered, this, &TabPane::zoomIn);
    fitAct_ = bar_->addAction(tr("Fit"));
    setIcon(fitAct_, "fit");
    connect(fitAct_, &QAction::triggered, this, &TabPane::fit);
    connect(page_, &PageView::zoomChanged, this, [this](double z) { zoomLabel_->setText(QString("%1 %").arg(std::lround(z))); });
    // Page layout: repeats, bars per row and note values (the same settings as the PDF export).
    auto* layoutButton = new QToolButton;
    layoutButton->setObjectName("layoutButton");  // no menu indicator (theme.cpp): the text has its own arrow
    layoutButton->setText(tr("Layout ▾"));
    layoutButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    layoutButton->setPopupMode(QToolButton::InstantPopup);
    layoutButton->setToolTip(tr("Page layout: show or condense repeats, bars per row, note values.\n"
                                "The PDF export uses the same choices."));
    auto* layoutMenu = new QMenu(layoutButton);
    layoutButton->setMenu(layoutMenu);
    connect(layoutMenu, &QMenu::aboutToShow, this, [this, layoutMenu] {
        layoutMenu->clear();
        const PageLayoutSettings ls = PageLayoutSettings::load();
        auto change = [this](auto fn) {
            PageLayoutSettings l = PageLayoutSettings::load();
            fn(l);
            l.save();
            page_->relayout();
        };
        layoutMenu->addSection(tr("Repeats"));
        QAction* mark = layoutMenu->addAction(tr("Show What Repeats"), this,
                                              [change](bool on) { change([on](PageLayoutSettings& l) { l.markRepeats = on; }); });
        mark->setCheckable(true);
        mark->setChecked(ls.markRepeats);
        mark->setEnabled(!ls.condenseRepeats);
        mark->setToolTip(tr("Blue: a passage that is played again (x2, x3); green: a bar that repeats an earlier one (= 5)"));
        QAction* condense = layoutMenu->addAction(
            tr("Write Repeats Once (Repeat Signs)"), this,
            [change](bool on) { change([on](PageLayoutSettings& l) { l.condenseRepeats = on; }); });
        condense->setCheckable(true);
        condense->setChecked(ls.condenseRepeats);
        condense->setToolTip(tr("Repeated bars are written once between |: and :|; the playhead goes back to the repeat sign"));
        auto* tolGroup = new QActionGroup(layoutMenu);
        const QString tolNames[3] = {tr("Only Exactly Alike Bars"), tr("Also 1 Note Different"), tr("Also Up to 2 Notes Different")};
        for (int t = 0; t < 3; ++t) {
            QAction* a = layoutMenu->addAction(tolNames[t], this,
                                               [change, t] { change([t](PageLayoutSettings& l) { l.repeatTolerance = t; }); });
            a->setCheckable(true);
            a->setChecked(ls.repeatTolerance == t);
            tolGroup->addAction(a);
        }
        layoutMenu->addSection(tr("Bars per Row"));
        auto* rowGroup = new QActionGroup(layoutMenu);
        for (int n : {0, 2, 3, 4, 5, 6, 8}) {
            QAction* a = layoutMenu->addAction(n == 0 ? tr("Flowing (as many as fit)") : tr("%1 Bars").arg(n), this,
                                               [change, n] { change([n](PageLayoutSettings& l) { l.barsPerRow = n; }); });
            a->setCheckable(true);
            a->setChecked(ls.barsPerRow == n);
            rowGroup->addAction(a);
        }
        layoutMenu->addSection(tr("Notes"));
        QAction* rhythm = layoutMenu->addAction(tr("Show Note Values (Rhythm)"), this,
                                                [change](bool on) { change([on](PageLayoutSettings& l) { l.rhythm = on; }); });
        rhythm->setCheckable(true);
        rhythm->setChecked(ls.rhythm);
        rhythm->setToolTip(tr("Stems, beams and rests under the tab; off: only the fret numbers"));
    });
    layoutAct_ = bar_->addWidget(layoutButton);
    // Piano roll snapping
    snap_ = new QComboBox;
    snap_->addItems(PianoRollView::snapNames());
    snap_->setToolTip(tr("Snap notes to this grid in the piano roll (hold Alt while dragging for none)"));
    snap_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(snap_, &QComboBox::currentIndexChanged, this, [this](int i) {
        roll_->setSnap(i);
        QSettings().setValue("pianoRoll/snap", i);
    });
    snapAct_ = bar_->addWidget(snap_);
    // Piano roll key height (also Alt+wheel on the keys or empty space).
    rowsShorterAct_ = bar_->addAction(tr("Shorter keys"));
    setIcon(rowsShorterAct_, "rows-shorter");
    rowsShorterAct_->setToolTip(tr("Shorter piano-roll keys: more pitches in view (Alt+wheel on the keys)"));
    connect(rowsShorterAct_, &QAction::triggered, this, [this] { roll_->zoomRows(1 / 1.2); });
    rowsTallerAct_ = bar_->addAction(tr("Taller keys"));
    setIcon(rowsTallerAct_, "rows-taller");
    rowsTallerAct_->setToolTip(tr("Taller piano-roll keys: bigger notes (Alt+wheel on the keys)"));
    connect(rowsTallerAct_, &QAction::triggered, this, [this] { roll_->zoomRows(1.2); });
    laneAct_ = bar_->addAction(tr("Velocity lane"));
    setIcon(laneAct_, "velocity");
    laneAct_->setCheckable(true);
    laneAct_->setChecked(roll_->velocityLane());
    laneAct_->setToolTip(tr("Velocity lane under the piano roll: drag in it to draw velocities (as FL Studio's event editor)"));
    connect(laneAct_, &QAction::toggled, roll_, &PianoRollView::setVelocityLane);
    // Expand: the editor gets the waveform's height, like maximising FL Studio's piano roll.
    expandAct_ = bar_->addAction(tr("Expand editor"));
    setIcon(expandAct_, "expand");
    expandAct_->setCheckable(true);
    expandAct_->setToolTip(tr("Expand the editor over the waveform's height (F7); click again to restore.\nWith no recording the lanes are hidden completely: only the transport bar stays."));
    connect(expandAct_, &QAction::toggled, this, &TabPane::expandToggled);
    bar_->addSeparator();

    // ---- note tools (shown only with a selection; the hint stands in for them)
    auto* noteHint = new QLabel(tr("Select notes for techniques, note values and legato"));
    noteHint->setObjectName("muted");
    noteHint->setContentsMargins(6, 0, 6, 0);
    noteHintAct_ = bar_->addWidget(noteHint);
    auto noteAct = [this](const QString& iconName, const QString& text, const QString& tip, auto fn) {
        QAction* a = bar_->addAction(text);
        setIcon(a, iconName);
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, fn);
        noteActs_.append(a);
        return a;
    };
    noteAct("hammer", tr("Hammer-on / pull-off"), tr("Hammer-on / pull-off from the previous note on the string (H)"),
            [this] { editor_->setTechnique(Technique::HammerOn); });
    noteAct("slide", tr("Slide"), tr("Slide from the previous note on the string (/)"),
            [this] { editor_->setTechnique(Technique::Slide); });
    noteAct("bend", tr("Bend"), tr("Bend (B)"), [this] { editor_->setTechnique(Technique::Bend); });
    noteAct("harmonic", tr("Natural harmonic"), tr("Natural harmonic, written <12> (N)"),
            [this] { editor_->setTechnique(Technique::Harmonic); });
    noteAct("letring", tr("Let ring"), tr("Let ring (R)"), [this] { editor_->toggleLetRing(); });
    noteActs_.append(bar_->addSeparator());
    const std::pair<QString, Tick> durations[] = {{"1/1", 4 * kPPQ}, {"1/2", 2 * kPPQ}, {"1/4", kPPQ},
                                                  {"1/8", kPPQ / 2}, {"1/16", kPPQ / 4}};
    const QString durNames[] = {tr("Whole note"), tr("Half note"), tr("Quarter note"), tr("Eighth note"), tr("Sixteenth note")};
    for (int i = 0; i < 5; ++i) {
        const Tick t = durations[i].second;
        QAction* a = bar_->addAction(durations[i].first);
        a->setToolTip(tr("%1 (+ / - double or halve, . dotted)").arg(durNames[i]));
        connect(a, &QAction::triggered, this, [this, t] { editor_->setDuration(t); });
        noteActs_.append(a);
    }
    // Quick legato (FL Studio's Ctrl+L): the selected notes only (Description.md "Runde 14").
    noteAct("legato", tr("Quick legato"), tr("Quick legato: each selected note lasts until the next one starts (Ctrl+L)"),
            [this] { editor_->legato(); });
    noteActs_.append(bar_->addSeparator());
    noteAct("lock", tr("Lock position"), tr("Lock string/fret so re-optimizing keeps it (L)"), [this] { editor_->toggleLock(); });
    noteAct("delete", tr("Delete"), tr("Delete the selected notes (Del)"), [this] { editor_->deleteSelection(); });

    connect(tab_, &TabView::hint, this, &TabPane::hint);
    connect(page_, &PageView::hint, this, &TabPane::hint);
    connect(roll_, &PianoRollView::hint, this, &TabPane::hint);
    connect(editor_, &TabEditor::hint, this, &TabPane::hint);
    connect(page_, &PageView::requestVisible, this, [this](const QRect& r) {
        pageScroll_->ensureVisible(r.center().x(), r.center().y(), r.width() / 2 + 10, r.height() / 2 + 10);
    });
    connect(c_, &Controller::selectionChanged, this, &TabPane::updateActions);

    QSettings s;
    const bool paper = s.value("editor/paper", false).toBool();
    paperAct_->setChecked(paper);
    tab_->setPaper(paper);
    page_->setPaper(paper);
    setPagePaper(paper);
    snap_->setCurrentIndex(s.value("pianoRoll/snap", 0).toInt());
    setView(static_cast<View>(s.value("editor/view", s.value("editor/page", false).toBool() ? 1 : 0).toInt()));
    updateActions();
}

bool TabPane::pageMode() const { return stack_->currentIndex() == 1; }

void TabPane::setPageMode(bool page) { setView(page ? PageMode : TimelineView); }

TabPane::View TabPane::view() const { return static_cast<View>(stack_->currentIndex()); }

void TabPane::setPagePaper(bool paper) {
    pageScroll_->setProperty("paper", paper);
    for (QWidget* w : {static_cast<QWidget*>(pageScroll_), pageScroll_->viewport()}) {
        w->style()->unpolish(w);
        w->style()->polish(w);
    }
}

void TabPane::setView(View v) {
    if (v < TimelineView || v > PianoRoll) v = TimelineView;
    const bool page = v == PageMode;
    if (stack_->currentIndex() != static_cast<int>(v)) motion::crossfade(stack_, 170);  // the views blend
    stack_->setCurrentIndex(static_cast<int>(v));
    timelineAct_->setChecked(v == TimelineView);
    pageAct_->setChecked(page);
    rollAct_->setChecked(v == PianoRoll);
    layoutAct_->setVisible(page);
    zoomLabelAct_->setVisible(page);
    zoomOutAct_->setToolTip(page ? tr("Smaller page (Ctrl+-)") : tr("Zoom out the time axis (Ctrl+-, or Ctrl+wheel)"));
    zoomInAct_->setToolTip(page ? tr("Larger page (Ctrl++)") : tr("Zoom in the time axis (Ctrl++, or Ctrl+wheel)"));
    fitAct_->setToolTip(page ? tr("Fit the page width (Ctrl+0)") : tr("Fit the whole song (Ctrl+0)"));
    snapAct_->setVisible(v == PianoRoll);
    rowsShorterAct_->setVisible(v == PianoRoll);
    rowsTallerAct_->setVisible(v == PianoRoll);
    laneAct_->setVisible(v == PianoRoll);
    noteBar_->setPositionsAvailable(v != PianoRoll);
    QSettings().setValue("editor/view", static_cast<int>(v));
    if (page && fitPending_) {
        fitPending_ = false;
        QTimer::singleShot(0, this, [this] { page_->fitWidth(pageScroll_->viewport()->width()); });
    }
    zoomLabel_->setText(QString("%1 %").arg(std::lround(page_->zoom())));
    focusEditor();
    // Usage hint in the status bar (keeps the toolbar free for the tools).
    emit hint(v == PianoRoll ? tr("Click to add a note, drag to move it, Ctrl+drag to select several, Shift+drag to "
                                  "draw a longer note or copy one - the tab finds the string and fret")
                             : tr("Click a string and type a fret number - Esc clears the selection"));
    emit pageModeChanged(page);
}

void TabPane::setFollowPlayhead(bool on) { page_->setFollowPlayhead(on); }

void TabPane::zoomIn() {
    if (pageMode()) page_->setZoom(page_->zoom() * 1.15);
    else timeline_->zoom(1.4, c_->positionS());
}

void TabPane::zoomOut() {
    if (pageMode()) page_->setZoom(page_->zoom() / 1.15);
    else timeline_->zoom(1 / 1.4, c_->positionS());
}

void TabPane::fit() {
    if (pageMode()) page_->fitWidth(pageScroll_->viewport()->width());
    else timeline_->fitAll();
}

bool TabPane::expanded() const { return expandAct_->isChecked(); }

void TabPane::setExpanded(bool on) { expandAct_->setChecked(on); }  // emits expandToggled when it changes

void TabPane::focusEditor() {
    if (view() == PianoRoll) roll_->setFocus();
    else if (pageMode()) page_->setFocus();
    else tab_->setFocus();
}

void TabPane::paste() {
    if (view() == PianoRoll && !c_->primaryTabNote()) {
        const auto& tm = c_->project().tempoMap;
        const Tick g = gridTicks(c_->project().settings.grid);
        const double t = tm.secondsToTicks(c_->positionS());
        c_->paste(std::max<Tick>(0, static_cast<Tick>(std::llround(t / static_cast<double>(g))) * g));
        return;
    }
    editor_->paste();
}

void TabPane::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (pageMode() && fitPending_) {
        fitPending_ = false;
        page_->fitWidth(pageScroll_->viewport()->width());
    }
}

void TabPane::updateActions() {
    const bool any = !c_->selection().empty();
    if (any == notesShown_) return;
    notesShown_ = any;
    if (isVisible()) motion::crossfade(bar_, 120);  // the tools fade in where the hint was
    for (QAction* a : noteActs_) a->setVisible(any);
    noteHintAct_->setVisible(!any);
}

}  // namespace fl::ui
