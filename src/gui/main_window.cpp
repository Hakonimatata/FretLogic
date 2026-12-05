#include "gui/main_window.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <cmath>

#include "core/pitch.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/inspector.h"
#include "gui/midi_import_dialog.h"
#include "gui/panels.h"
#include "gui/record_dialog.h"
#include "gui/tab_editor.h"
#include "gui/tab_pane.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/transport_bar.h"
#include "gui/waveform_view.h"
#include "project/project_file.h"
#include "tab/rhythm.h"

#ifndef FL_VERSION
#define FL_VERSION "dev"
#endif

namespace fl::ui {

MainWindow::MainWindow(Controller* controller, QWidget* parent) : QMainWindow(parent), c_(controller) {
    setWindowIcon(appIcon());
    setAcceptDrops(true);
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowTabbedDocks);
    timeline_ = new TimelineModel(this);

    // Central editor: waveform over tab, sharing one time axis.
    auto* central = new QWidget;
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* split = new QSplitter(Qt::Vertical);
    split_ = split;
    // A 5 px handle that is easy to grab, drawn as a thin line that lights up on hover.
    split->setObjectName("editorSplit");
    split->setHandleWidth(5);
    split->setChildrenCollapsible(false);
    auto styleSplit = [split] {
        split->setStyleSheet(QString("QSplitter#editorSplit::handle { background: %1; border-top: 2px solid %2; "
                                     "border-bottom: 2px solid %2; } "
                                     "QSplitter#editorSplit::handle:hover { background: %3; }")
                                 .arg(colors().borderStrong.name(), colors().window.name(), colors().accent.name()));
    };
    styleSplit();
    connect(&ThemeNotifier::instance(), &ThemeNotifier::changed, split, styleSplit);
    waveform_ = new WaveformView(c_, timeline_);
    pane_ = new TabPane(c_, timeline_);
    // The playback controls sit as a slim bar on top of the audio they play.
    auto* audioPane = new QWidget;
    audioPane_ = audioPane;
    auto* av = new QVBoxLayout(audioPane);
    av->setContentsMargins(0, 0, 0, 0);
    av->setSpacing(0);
    av->addWidget(new TransportBar(c_));
    av->addWidget(waveform_, 1);
    split->addWidget(audioPane);
    split->addWidget(pane_);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    split->setSizes({210, 300});
    // Expand: the editor takes the waveform's height (the waveform keeps a strip); dragging
    // the handle down again ends it.
    connect(pane_, &TabPane::expandToggled, this, [this](bool on) {
        const QList<int> sizes = split_->sizes();
        const int total = sizes.value(0) + sizes.value(1);
        if (on) {
            splitBeforeExpand_ = sizes;
            const int strip = audioPane_->minimumSizeHint().height();
            split_->setSizes({strip, std::max(0, total - strip)});
        } else if (!splitDraggedOpen_ && splitBeforeExpand_.size() == 2) {
            split_->setSizes(splitBeforeExpand_);
        }
        splitDraggedOpen_ = false;
        expandRollAct_->setChecked(on && pane_->view() == TabPane::PianoRoll);
    });
    connect(split, &QSplitter::splitterMoved, this, [this](int, int) {
        if (pane_->expanded() && split_->sizes().value(0) > audioPane_->minimumSizeHint().height() + 24) {
            splitDraggedOpen_ = true;  // keep the size the user dragged to
            pane_->setExpanded(false);
        }
    });
    // Non-blocking suggestion after an analysis: "the notes fit capo 2 much better".
    auto* suggest = new QFrame;
    suggest->setObjectName("suggestBar");
    auto* sh = new QHBoxLayout(suggest);
    sh->setContentsMargins(14, 6, 10, 6);
    auto* suggestText = new QLabel;
    suggestText->setWordWrap(true);
    auto* useSuggestion = new QPushButton(tr("Use It"));
    useSuggestion->setObjectName("primary");
    auto* keepCurrent = new QPushButton(tr("Keep Current"));
    sh->addWidget(suggestText, 1);
    sh->addWidget(useSuggestion);
    sh->addWidget(keepCurrent);
    suggest->hide();
    v->addWidget(suggest);
    connect(useSuggestion, &QPushButton::clicked, c_, &Controller::applyInstrumentSuggestion);
    connect(keepCurrent, &QPushButton::clicked, c_, &Controller::dismissInstrumentSuggestion);
    connect(c_, &Controller::instrumentSuggestionChanged, this, [this, suggest, suggestText] {
        const auto& s = c_->instrumentSuggestion();
        suggest->setVisible(s.has_value());
        if (!s) return;
        auto describeInstrument = [this](const std::string& tuning, int capo) {
            return QString::fromStdString(tuning) + ", " + (capo == 0 ? tr("no capo") : tr("capo %1").arg(capo));
        };
        const Instrument& now = c_->project().instrument;
        suggestText->setText(tr("<b>The notes fit %1 much better</b> than the current %2: the tab gets easier to "
                                "play and uses more open strings.")
                                 .arg(describeInstrument(s->tuning.name, s->capo),
                                      describeInstrument(now.tuning.name, now.capo)));
    });
    v->addWidget(split, 1);
    hscroll_ = new QScrollBar(Qt::Horizontal);
    v->addWidget(hscroll_);
    setCentralWidget(central);

    buildActions();
    buildMenus();
    buildToolbar();
    buildDocks();
    if (QMenu* view = menuBar()->findChild<QMenu*>("viewMenu")) {
        view->addSeparator();
        QMenu* themes = view->addMenu(tr("&Theme"));
        auto* group = new QActionGroup(themes);
        for (const QString& name : themeNames()) {
            QAction* a = themes->addAction(name);
            a->setCheckable(true);
            a->setChecked(name == colors().name);
            group->addAction(a);
            connect(a, &QAction::triggered, this, [name] { setTheme(*qApp, name); });
        }
    }

    busy_ = new QLabel;
    busy_->setObjectName("busy");
    device_ = new QLabel;
    device_->setObjectName("muted");
    statusBar()->addPermanentWidget(busy_);
    statusBar()->addPermanentWidget(device_);
    device_->setText(c_->audioDeviceDescription());

    // Timeline <-> scrollbar
    connect(timeline_, &TimelineModel::changed, this, &MainWindow::updateScrollBar);
    connect(hscroll_, &QScrollBar::valueChanged, this, [this](int v) {
        if (!updatingScroll_) timeline_->setScroll(v / 100.0);
    });

    // Controller -> window
    connect(c_, &Controller::projectChanged, this, [this] {
        timeline_->setDuration(c_->durationS());
        updateActions();
    });
    connect(c_, &Controller::audioChanged, this, [this] {
        timeline_->setDuration(c_->durationS());
        if (c_->hasAudio()) timeline_->fitAll();
        updateActions();
    });
    connect(c_, &Controller::selectionChanged, this, &MainWindow::updateActions);
    connect(c_, &Controller::dirtyChanged, this, &MainWindow::updateTitle);
    connect(c_, &Controller::fileChanged, this, &MainWindow::updateTitle);
    connect(c_, &Controller::recentFilesChanged, this, &MainWindow::rebuildRecentMenu);
    connect(c_, &Controller::playbackSettingsChanged, this, &MainWindow::updateActions);
    connect(c_, &Controller::playStateChanged, this, &MainWindow::updateActions);
    connect(c_, &Controller::analysisStarted, this, &MainWindow::updateActions);
    connect(c_, &Controller::analysisProgress, this, [this](double p) {
        busy_->setText(tr("Transcribing… %1 %").arg(std::lround(p * 100)));
    });
    connect(c_, &Controller::analysisFinished, this, [this](bool ok, const QString& msg) {
        busy_->clear();
        if (ok) {
            // Zoom so that a sixteenth note is at least ~22 px wide (readable fret numbers).
            const auto& tm = c_->project().tempoMap;
            const double sixteenth = tm.ticksToSeconds(kPPQ / 4.0) - tm.ticksToSeconds(0);
            const double readable = 22.0 / std::max(0.02, sixteenth);
            if (timeline_->pixelsPerSecond() < readable) timeline_->setPixelsPerSecond(readable, c_->positionS());
        }
        statusBar()->showMessage(msg, 8000);
        if (!ok && msg != tr("Analysis cancelled")) QMessageBox::warning(this, tr("Analysis failed"), msg);
        updateActions();
    });
    connect(c_, &Controller::busyChanged, this, [this](const QString& what) {
        if (!c_->analysisRunning()) busy_->setText(what);
    });
    connect(c_, &Controller::status, this, [this](const QString& msg, int ms) { statusBar()->showMessage(msg, ms); });
    connect(c_, &Controller::errorOccurred, this,
            [this](const QString& title, const QString& msg) { QMessageBox::warning(this, title, msg); });
    connect(c_, &Controller::positionChanged, this, [this](double s) {
        if (followPlayhead_ && c_->isPlaying()) timeline_->ensureVisible(s, true);
    });
    connect(pane_, &TabPane::hint, this, [this](const QString& t) { statusBar()->showMessage(t, 5000); });

    QSettings s;
    restoreGeometry(s.value("window/geometry").toByteArray());
    restoreState(s.value("window/state").toByteArray());
    split_->restoreState(s.value("window/editorSplit").toByteArray());
    if (!s.contains("window/geometry")) resize(1480, 900);
    timeline_->setDuration(c_->durationS());
    updateTitle();
    updateActions();
    rebuildRecentMenu();
    statusBar()->showMessage(tr("Welcome to FretLogic — import a recording (Ctrl+I) to begin."), 8000);
    pane_->focusEditor();
}

// ------------------------------------------------------------------ actions

void MainWindow::buildActions() {
    auto act = [this](const QString& text, const QString& iconName, const QKeySequence& key, auto slot) {
        auto* a = new QAction(text, this);
        if (!iconName.isEmpty()) ui::setIcon(a, iconName);
        if (!key.isEmpty()) a->setShortcut(key);
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, slot);
        addAction(a);
        return a;
    };
    newAct_ = act(tr("&New Project"), "new", QKeySequence::New, [this] {
        if (confirmDiscard()) c_->newProject();
    });
    openAct_ = act(tr("&Open…"), "open", QKeySequence::Open, [this] { open(); });
    saveAct_ = act(tr("&Save"), "save", QKeySequence::Save, [this] { save(); });
    saveAsAct_ = act(tr("Save &As…"), "", QKeySequence::SaveAs, [this] { saveAs(); });
    importAct_ = act(tr("&Import Audio…"), "import", QKeySequence(Qt::CTRL | Qt::Key_I), [this] { importAudio(); });
    importMidiAct_ = act(tr("Import M&IDI…"), "midi", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), [this] { importMidi(); });
    importMidiAct_->setToolTip(tr("Put the notes of a MIDI file into the tab and the piano roll"));
    recordAct_ = act(tr("&Record…"), "record", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] { record(); });
    recordAct_->setToolTip(tr("Record from an audio input with live notes, then analyze the take"));
    relinkAct_ = act(tr("&Relink Audio…"), "", QKeySequence(), [this] { relinkAudio(); });
    exportPdfAct_ = act(tr("Export &PDF…"), "pdf", QKeySequence(Qt::CTRL | Qt::Key_P), [this] { exportPdf(); });
    exportMidiAct_ = act(tr("Export &MIDI…"), "midi", QKeySequence(), [this] { exportMidi(); });

    undoAct_ = act(tr("&Undo"), "undo", QKeySequence::Undo, [this] { c_->undo(); });
    redoAct_ = act(tr("&Redo"), "redo", QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { c_->redo(); });
    redoAct_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    cutAct_ = act(tr("Cu&t"), "", QKeySequence::Cut, [this] { pane_->editor()->cut(); });
    copyAct_ = act(tr("&Copy"), "", QKeySequence::Copy, [this] { c_->copySelection(); });
    pasteAct_ = act(tr("&Paste"), "", QKeySequence::Paste, [this] { pane_->paste(); });
    duplicateAct_ = act(tr("D&uplicate"), "", QKeySequence(Qt::CTRL | Qt::Key_D),
                        [this] { pane_->editor()->duplicateSelection(); });
    duplicateAct_->setToolTip(tr("Copy the selected notes to right after themselves (Ctrl+D)"));
    deleteAct_ = act(tr("&Delete Notes"), "", QKeySequence(), [this] { pane_->editor()->deleteSelection(); });
    selectAllAct_ = act(tr("Select &All"), "", QKeySequence::SelectAll, [this] { pane_->editor()->selectAll(); });
    splitAct_ = act(tr("&Split Note\tS"), "", QKeySequence(), [this] { pane_->editor()->splitSelection(); });
    mergeAct_ = act(tr("&Merge Notes\tJ"), "", QKeySequence(), [this] { pane_->editor()->mergeSelection(); });
    lockAct_ = act(tr("&Lock/Unlock Position\tL"), "lock", QKeySequence(), [this] { pane_->editor()->toggleLock(); });

    analyzeAct_ = act(tr("&Analyze Recording"), "analyze", QKeySequence(Qt::CTRL | Qt::Key_R), [this] { c_->analyze(); });
    analyzeLoopAct_ = act(tr("Analyze &Loop Range"), "", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R),
                          [this] { c_->analyze(c_->loopRange()); });
    cancelAct_ = act(tr("&Cancel Analysis"), "cancel", QKeySequence(), [this] { c_->cancelAnalysis(); });

    playAct_ = act(tr("&Play / Pause"), "play", QKeySequence(Qt::Key_Space), [this] { c_->togglePlay(); });
    stopAct_ = act(tr("&Stop"), "stop", QKeySequence(Qt::SHIFT | Qt::Key_Space), [this] { c_->stop(); });
    loopAct_ = act(tr("&Loop"), "loop", QKeySequence(Qt::CTRL | Qt::Key_L), [this] { c_->setLoopEnabled(!c_->loopEnabled()); });
    loopAct_->setCheckable(true);
    metronomeAct_ = act(tr("&Metronome"), "metronome", QKeySequence(Qt::CTRL | Qt::Key_K), [this] { c_->setMetronome(!c_->metronome()); });
    metronomeAct_->setCheckable(true);
    const QString modeNames[4] = {tr("Hear &Original"), tr("Hear &Tab"), tr("Hear &Both"), tr("&A/B Compare")};
    for (int i = 0; i < 4; ++i) {
        modeActs_[i] = act(modeNames[i], "", QKeySequence(Qt::CTRL | (Qt::Key_1 + i)),
                           [this, i] { c_->setMode(static_cast<PlaybackMode>(i)); });
        modeActs_[i]->setCheckable(true);
    }

    zoomInAct_ = act(tr("Zoom &In"), "zoom-in", QKeySequence(Qt::CTRL | Qt::Key_Equal),
                     [this] { timeline_->zoom(1.4, c_->positionS()); });
    zoomInAct_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)});
    zoomOutAct_ = act(tr("Zoom &Out"), "zoom-out", QKeySequence(Qt::CTRL | Qt::Key_Minus),
                      [this] { timeline_->zoom(1 / 1.4, c_->positionS()); });
    fitAct_ = act(tr("&Fit Song"), "fit", QKeySequence(Qt::CTRL | Qt::Key_0), [this] { timeline_->fitAll(); });
    followAct_ = act(tr("Follow &Playhead"), "follow", QKeySequence(), [this] {
        followPlayhead_ = followAct_->isChecked();
        pane_->setFollowPlayhead(followPlayhead_);
    });
    followAct_->setCheckable(true);
    followAct_->setChecked(true);
    // F7 opens the piano roll as in FL Studio, here over the full editor height.
    expandRollAct_ = act(tr("&Expanded Piano Roll"), "expand", QKeySequence(Qt::Key_F7), [this] {
        if (expandRollAct_->isChecked()) {
            pane_->setView(TabPane::PianoRoll);
            pane_->setExpanded(true);
        } else {
            pane_->setExpanded(false);
        }
    });
    expandRollAct_->setCheckable(true);
    connect(pane_, &TabPane::pageModeChanged, this,
            [this] { expandRollAct_->setChecked(pane_->expanded() && pane_->view() == TabPane::PianoRoll); });
}

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->addAction(newAct_);
    file->addAction(openAct_);
    recentMenu_ = file->addMenu(tr("Open &Recent"));
    file->addSeparator();
    file->addAction(saveAct_);
    file->addAction(saveAsAct_);
    file->addSeparator();
    file->addAction(importAct_);
    file->addAction(importMidiAct_);
    file->addAction(recordAct_);
    file->addAction(relinkAct_);
    file->addSeparator();
    file->addAction(exportPdfAct_);
    file->addAction(exportMidiAct_);
    file->addSeparator();
    file->addAction(tr("E&xit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(undoAct_);
    edit->addAction(redoAct_);
    edit->addSeparator();
    edit->addAction(cutAct_);
    edit->addAction(copyAct_);
    edit->addAction(pasteAct_);
    edit->addAction(duplicateAct_);
    edit->addAction(deleteAct_);
    edit->addAction(selectAllAct_);
    edit->addSeparator();
    edit->addAction(splitAct_);
    edit->addAction(mergeAct_);
    edit->addAction(lockAct_);
    edit->addSeparator();
    QAction* selectHard = edit->addAction(tr("Select &Hard-to-Play Notes"), this, [this] {
        const std::vector<std::string> ids = c_->hardNotes();
        if (ids.empty()) {
            statusBar()->showMessage(tr("No hard-to-play notes in the visible tab."), 5000);
            return;
        }
        c_->select(IdSet(ids.begin(), ids.end()), ids.front());
        statusBar()->showMessage(tr("%n hard-to-play note(s) selected - press Delete to remove them, or "
                                    "pick another position in the Note panel.", nullptr, static_cast<int>(ids.size())),
                                 8000);
    });
    selectHard->setToolTip(tr("Select notes that are hard or impossible to play as written"));
    // Review: jump from one doubtful or hard note to the next, hearing the recording and
    // then the tab at each, so a wrong note is easy to catch (then Delete, or fix it).
    auto review = [this](int dir) {
        if (!c_->reviewStep(dir)) {
            statusBar()->showMessage(tr("No doubtful or hard-to-play notes in the visible tab."), 5000);
            return;
        }
        const TabNote* n = c_->primaryTabNote();
        if (!n) return;
        QString why = n->confidence < Controller::kDoubtful && n->source == NoteSource::Detected
                          ? tr("doubtful (%1 % sure)").arg(qRound(100 * n->confidence))
                          : QString();
        if (c_->isHard(n->id)) why += (why.isEmpty() ? QString() : QStringLiteral(", ")) + tr("hard to play");
        statusBar()->showMessage(tr("%1 at %2 s: %3 - playing the recording, then the tab. Delete removes it; "
                                    "F3 goes on.")
                                     .arg(QString::fromStdString(noteName(n->pitch)))
                                     .arg(n->onsetS, 0, 'f', 2)
                                     .arg(why),
                                 10000);
    };
    QAction* reviewNext = edit->addAction(tr("Review &Next Doubtful or Hard Note"), this, [review] { review(1); });
    reviewNext->setShortcut(QKeySequence(Qt::Key_F3));
    reviewNext->setToolTip(tr("Select the next doubtful or hard-to-play note and play the recording, then the tab, "
                              "around it (F3)"));
    QAction* reviewPrev = edit->addAction(tr("Review &Previous Doubtful or Hard Note"), this, [review] { review(-1); });
    reviewPrev->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3));
    QAction* audition = edit->addAction(tr("&Compare Selected Note (Recording, Then Tab)"), this, [this] {
        if (const TabNote* n = c_->primaryTabNote()) c_->auditionNote(n->id);
    });
    audition->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F3));
    edit->addSeparator();
    QMenu* audio = edit->addMenu(tr("Audio &Clips"));
    QAction* splitClip = audio->addAction(tr("&Split at Playhead  (S in the waveform)"), this, [this] { c_->splitClips(); });
    setIcon(splitClip, "scissors");
    audio->addAction(tr("&Delete Selected Clip  (Del in the waveform)"), this,
                     [this] { c_->deleteClip(c_->selectedClip()); });
    QAction* muteClip = audio->addAction(tr("&Mute / Unmute Selected Clip  (M)"), this, [this] {
        for (const AudioClip& c : c_->clips())
            if (c.id == c_->selectedClip()) c_->setClipMuted(c.id, !c.muted);
    });
    setIcon(muteClip, "mute");
    audio->addAction(tr("&Cut Audio in Loop Range"), this, [this] { c_->cutLoopRange(); });
    QAction* layer = audio->addAction(tr("&Record a Layer…"), this, [this] { record(); });
    setIcon(layer, "layers");
    connect(audio, &QMenu::aboutToShow, this, [this, audio] {
        const bool has = c_->hasAudio(), sel = !c_->selectedClip().empty();
        const auto acts = audio->actions();
        acts[0]->setEnabled(has);
        acts[1]->setEnabled(sel);
        acts[2]->setEnabled(sel);
        acts[3]->setEnabled(has && c_->loopRange().has_value());
    });

    QMenu* analysis = menuBar()->addMenu(tr("&Analysis"));
    analysis->addAction(analyzeAct_);
    analysis->addAction(analyzeLoopAct_);
    analysis->addAction(cancelAct_);
    analysis->addSeparator();
    QAction* fromRepeats = analysis->addAction(tr("Suggest Notes from &Repeated Bars"), this,
                                               [this] { c_->suggestNotesFromRepeats(); });
    fromRepeats->setToolTip(tr("Find notes that the repeats of a bar have and this bar lacks, when the audio supports them"));

    QMenu* play = menuBar()->addMenu(tr("&Playback"));
    play->addAction(playAct_);
    play->addAction(stopAct_);
    play->addAction(loopAct_);
    play->addAction(metronomeAct_);
    play->addSeparator();
    for (QAction* a : modeActs_) play->addAction(a);

    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->addAction(zoomInAct_);
    view->addAction(zoomOutAct_);
    view->addAction(fitAct_);
    view->addAction(followAct_);
    QAction* hard = view->addAction(tr("&Highlight Hard-to-Play Notes"));
    hard->setCheckable(true);
    hard->setChecked(c_->highlightHard());
    connect(hard, &QAction::toggled, this, [this](bool on) { c_->setHighlightHard(on); });
    view->addSeparator();
    view->addAction(expandRollAct_);
    view->addSeparator();  // the panels (docks) follow
    view->setObjectName("viewMenu");

    QMenu* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&Keyboard Shortcuts"), this, &MainWindow::shortcuts);
    help->addAction(tr("&About FretLogic"), this, &MainWindow::about);
}

void MainWindow::buildToolbar() {
    auto* tb = addToolBar(tr("Main"));
    tb->setObjectName("mainToolbar");
    tb->setMovable(false);
    tb->setIconSize(QSize(20, 20));
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    for (QAction* a : {newAct_, openAct_, saveAct_}) tb->addAction(a);
    tb->addSeparator();
    tb->addAction(importAct_);
    tb->addAction(recordAct_);
    tb->addAction(analyzeAct_);
    tb->addSeparator();
    tb->addAction(undoAct_);
    tb->addAction(redoAct_);
    tb->addSeparator();
    tb->addAction(zoomOutAct_);
    tb->addAction(zoomInAct_);
    tb->addAction(fitAct_);
    tb->addAction(followAct_);
    auto* spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);
    tb->addAction(exportPdfAct_);
    tb->addAction(exportMidiAct_);
}

namespace {
// Keeps a dock at least as wide as its panel needs, so a panel never scrolls sideways or
// gets clipped. It follows the panel's layout as texts and rows change.
class DockWidthGuard : public QObject {
public:
    DockWidthGuard(QDockWidget* dock, QScrollArea* area, int floor) : QObject(dock), dock_(dock), area_(area), floor_(floor) {
        area->widget()->installEventFilter(this);
        update();
    }
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::LayoutRequest) update();
        return false;
    }

private:
    void update() {
        const int need = area_->widget()->minimumSizeHint().width() + area_->verticalScrollBar()->sizeHint().width() + 2;
        dock_->setMinimumWidth(std::max(floor_, need));
    }
    QDockWidget* dock_;
    QScrollArea* area_;
    int floor_;
};
}  // namespace

void MainWindow::buildDocks() {
    auto dock = [this](const QString& title, const QString& name, QWidget* w, Qt::DockWidgetArea area, bool scroll) {
        auto* d = new QDockWidget(title, this);
        d->setObjectName(name);
        d->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetFloatable);
        if (scroll) {
            auto* sa = new QScrollArea;
            sa->setObjectName("dockScroll");
            w->setObjectName("dockContent");
            sa->setWidget(w);
            sa->setWidgetResizable(true);
            sa->setFrameShape(QFrame::NoFrame);
            // Never sideways: DockWidthGuard (below) keeps the dock wide enough instead.
            sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            d->setWidget(sa);
        } else {
            d->setWidget(w);
        }
        addDockWidget(area, d);
        if (QMenu* view = menuBar()->findChild<QMenu*>("viewMenu")) {
            view->addAction(d->toggleViewAction());
        }
        return d;
    };
    auto* projectPanel = new ProjectPanel(c_);
    connect(projectPanel, &ProjectPanel::importRequested, this, &MainWindow::importAudio);
    auto* left = dock(tr("Project"), "projectDock", projectPanel, Qt::LeftDockWidgetArea, true);
    auto* insp = dock(tr("Note"), "inspectorDock", new Inspector(c_), Qt::RightDockWidgetArea, true);
    auto* tempo = dock(tr("Tempo && Fingering"), "tempoDock", new TempoPanel(c_), Qt::RightDockWidgetArea, true);
    new DockWidthGuard(left, static_cast<QScrollArea*>(left->widget()), 270);
    new DockWidthGuard(insp, static_cast<QScrollArea*>(insp->widget()), 280);
    new DockWidthGuard(tempo, static_cast<QScrollArea*>(tempo->widget()), 280);
    splitDockWidget(insp, tempo, Qt::Vertical);
    resizeDocks({left, insp}, {300, 310}, Qt::Horizontal);
}

// ------------------------------------------------------------------ state

void MainWindow::updateTitle() {
    setWindowTitle(QString("%1%2 — FretLogic").arg(c_->displayName(), c_->isDirty() ? "*" : ""));
    setWindowModified(c_->isDirty());
}

void MainWindow::updateActions() {
    const bool sel = !c_->selection().empty();
    undoAct_->setEnabled(c_->canUndo());
    undoAct_->setText(c_->canUndo() ? tr("&Undo %1").arg(c_->undoText()) : tr("&Undo"));
    redoAct_->setEnabled(c_->canRedo());
    redoAct_->setText(c_->canRedo() ? tr("&Redo %1").arg(c_->redoText()) : tr("&Redo"));
    for (QAction* a : {cutAct_, copyAct_, deleteAct_, splitAct_, lockAct_, duplicateAct_}) a->setEnabled(sel);
    mergeAct_->setEnabled(c_->selection().size() >= 2);
    pasteAct_->setEnabled(c_->canPaste());
    const bool running = c_->analysisRunning();
    analyzeAct_->setEnabled(c_->hasAudio() && !running);
    recordAct_->setEnabled(!running);
    analyzeLoopAct_->setEnabled(c_->hasAudio() && !running && c_->loopRange().has_value());
    cancelAct_->setEnabled(running);
    relinkAct_->setEnabled(c_->project().audio.has_value());
    const bool hasNotes = !c_->project().notes.empty();
    exportPdfAct_->setEnabled(hasNotes);
    exportMidiAct_->setEnabled(hasNotes);
    loopAct_->setChecked(c_->loopEnabled());
    metronomeAct_->setChecked(c_->metronome());
    for (int i = 0; i < 4; ++i) modeActs_[i]->setChecked(static_cast<int>(c_->mode()) == i);
    playAct_->setIcon(icon(c_->isPlaying() ? "pause" : "play"));
}

void MainWindow::updateScrollBar() {
    updatingScroll_ = true;
    const double visible = timeline_->visibleSeconds();
    const double max = std::max(0.0, timeline_->durationS() - visible * 0.9);
    hscroll_->setRange(0, static_cast<int>(max * 100));
    hscroll_->setPageStep(static_cast<int>(visible * 100));
    hscroll_->setSingleStep(std::max(1, static_cast<int>(visible * 10)));
    hscroll_->setValue(static_cast<int>(timeline_->scrollS() * 100));
    updatingScroll_ = false;
}

void MainWindow::rebuildRecentMenu() {
    if (!recentMenu_) return;
    recentMenu_->clear();
    const QStringList files = c_->recentFiles();
    for (const QString& f : files) {
        recentMenu_->addAction(QFileInfo(f).fileName() + "   " + QFileInfo(f).absolutePath(), this, [this, f] {
            if (confirmDiscard()) openPath(f);
        });
    }
    recentMenu_->setEnabled(!files.isEmpty());
}

// ------------------------------------------------------------------ files

QString MainWindow::lastDir() const { return QSettings().value("lastDir").toString(); }
void MainWindow::rememberDir(const QString& file) { QSettings().setValue("lastDir", QFileInfo(file).absolutePath()); }

bool MainWindow::confirmDiscard() {
    if (!c_->isDirty()) return true;
    const auto r = QMessageBox::question(this, tr("Unsaved changes"),
                                         tr("Save changes to “%1” before continuing?").arg(c_->displayName()),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (r == QMessageBox::Save) return save();
    return r == QMessageBox::Discard;
}

bool MainWindow::save() {
    if (!c_->filePath()) return saveAs();
    QString err;
    if (!c_->saveProject(QString::fromStdWString(c_->filePath()->wstring()), &err)) {
        QMessageBox::critical(this, tr("Save failed"), err);
        return false;
    }
    return true;
}

bool MainWindow::saveAs() {
    QString suggested = c_->filePath() ? QString::fromStdWString(c_->filePath()->wstring())
                                       : QDir(lastDir()).filePath(QString::fromStdString(c_->project().title) + ".fretlogic");
    const QString path =
        QFileDialog::getSaveFileName(this, tr("Save Project"), suggested, tr("FretLogic project (*.fretlogic)"));
    if (path.isEmpty()) return false;
    rememberDir(path);
    QString err;
    if (!c_->saveProject(path, &err)) {
        QMessageBox::critical(this, tr("Save failed"), err);
        return false;
    }
    return true;
}

void MainWindow::open() {
    if (!confirmDiscard()) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Open Project"), lastDir(),
                                                      tr("FretLogic project (*.fretlogic);;All files (*)"));
    if (!path.isEmpty()) openPath(path);
}

void MainWindow::openPath(const QString& path) {
    rememberDir(path);
    if (QFileInfo(path).suffix().compare("fretlogic", Qt::CaseInsensitive) != 0) {
        c_->newProject();
        c_->importAudio(path);
        return;
    }
    QString err;
    if (!c_->openProject(path, &err)) QMessageBox::critical(this, tr("Could not open project"), err);
    timeline_->setDuration(c_->durationS());
    timeline_->fitAll();
}

void MainWindow::openFromCommandLine(const QString& path) { openPath(path); }

void MainWindow::importAudio() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Audio"), lastDir(),
                                                      tr("Audio files (*.wav *.flac *.mp3);;All files (*)"));
    if (path.isEmpty()) return;
    rememberDir(path);
    c_->importAudio(path);
}

void MainWindow::importMidi(QString path, bool ask) {
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Import MIDI"), lastDir(),
                                            tr("MIDI files (*.mid *.midi *.smf);;All files (*)"));
        if (path.isEmpty()) return;
    }
    rememberDir(path);
    MidiSong song;
    try {
        song = readMidi(QFileInfo(path).filesystemFilePath());
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Import MIDI"), tr("Cannot read %1:\n%2").arg(QFileInfo(path).fileName(), e.what()));
        return;
    }
    if (song.notes.empty()) {
        QMessageBox::information(this, tr("Import MIDI"), tr("%1 has no notes.").arg(QFileInfo(path).fileName()));
        return;
    }
    const Project& cur = c_->project();
    const Tick bar = cur.tempoMap.timeSignature().ticksPerBar();
    const Tick playTick = std::max<Tick>(0, static_cast<Tick>(cur.tempoMap.secondsToTicks(c_->positionS())));
    const Tick atTick = playTick / bar * bar;
    MidiImportDialog dlg(song, QFileInfo(path).fileName(), cur.instrument, !cur.notes.empty(), c_->hasAudio(), atTick,
                         static_cast<int>(atTick / bar) + 1, this);
    if (ask && dlg.exec() != QDialog::Accepted) return;
    const MidiImportOptions opt = dlg.options();
    const std::string title = song.title.empty() ? QFileInfo(path).completeBaseName().toStdString() : song.title;
    MidiImportReport report;
    const double audioS = c_->hasAudio() ? c_->audioDurationS() : 0.0;
    if (!c_->edit(tr("Import MIDI"), [&](Project& p) {
            report = fl::importMidi(p, song, opt, audioS);
            if (opt.replace && p.title == "Untitled" && !title.empty()) p.title = title;
        }))
        return;
    c_->select(IdSet(report.ids.begin(), report.ids.end()), report.ids.empty() ? std::string() : report.ids.front());
    pane_->setView(TabPane::PianoRoll);
    timeline_->fitAll();
    QStringList extra;
    if (report.folded) extra << tr("%n moved by octaves", nullptr, report.folded);
    if (report.skippedRange) extra << tr("%n outside the guitar left out", nullptr, report.skippedRange);
    if (report.thinned) extra << tr("%n left out of big chords", nullptr, report.thinned);
    if (report.merged) extra << tr("%n doubled merged", nullptr, report.merged);
    if (report.stringsFromChannels) extra << tr("strings from the file");
    QString msg = tr("Imported %n note(s) from %1", nullptr, static_cast<int>(report.ids.size()))
                      .arg(QFileInfo(path).fileName());
    if (!extra.isEmpty()) msg += QStringLiteral(" (") + extra.join(QStringLiteral(", ")) + QStringLiteral(")");
    statusBar()->showMessage(msg, 10000);
}

void MainWindow::record() {
    if (c_->analysisRunning()) return;
    const bool hadAudio = c_->hasAudio();
    if (!hadAudio && !confirmDiscard()) return;
    c_->pause();
    RecordDialog dlg(c_, this);
    if (dlg.exec() != QDialog::Accepted) return;
    if (dlg.placement() != RecordDialog::Placement::NewProject) {
        // Onto the timeline of this project: a new lane, or over the recording.
        c_->addRecordedTake(dlg.takePath(), dlg.startS(),
                            dlg.placement() == RecordDialog::Placement::Overwrite ? TakeMode::Overwrite : TakeMode::Layer,
                            dlg.analyzeAfter());
        return;
    }
    if (hadAudio && !confirmDiscard()) {
        statusBar()->showMessage(tr("The take is kept in %1").arg(QDir::toNativeSeparators(dlg.takePath())), 10000);
        return;
    }
    // A take starts a new project with the same instrument and settings.
    const Project old = c_->project();
    if (old.audio || !old.notes.empty()) {
        c_->newProject();
        c_->edit(tr("Recording settings"), [&](Project& p) {
            p.instrument = old.instrument;
            p.settings = old.settings;
        });
    }
    rememberDir(dlg.takePath());
    c_->importAudio(dlg.takePath(), dlg.analyzeAfter());
}

void MainWindow::relinkAudio() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Locate Audio File"), lastDir(),
                                                      tr("Audio files (*.wav *.flac *.mp3);;All files (*)"));
    if (path.isEmpty()) return;
    QString err;
    if (!c_->relinkAudio(path, &err)) QMessageBox::warning(this, tr("Relink failed"), err);
}

void MainWindow::exportPdf() {
    const auto measures = buildMeasures(c_->project().notes, c_->project().tempoMap.timeSignature());
    const int bars = std::max<int>(1, static_cast<int>(measures.size()));
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Export PDF"));
    auto* v = new QVBoxLayout(&dlg);
    auto* all = new QRadioButton(tr("Whole song (%1 bars)").arg(bars));
    auto* range = new QRadioButton(tr("Bars"));
    all->setChecked(true);
    auto* from = new QSpinBox;
    auto* to = new QSpinBox;
    from->setRange(1, bars);
    to->setRange(1, bars);
    to->setValue(bars);
    if (const auto& loop = c_->loopRange()) {
        const Tick bt = c_->project().tempoMap.timeSignature().ticksPerBar();
        from->setValue(static_cast<int>(c_->project().tempoMap.secondsToTicks(loop->first) / bt) + 1);
        to->setValue(std::min(bars, static_cast<int>(c_->project().tempoMap.secondsToTicks(loop->second - 1e-3) / bt) + 1));
        range->setChecked(true);
    }
    auto* row = new QHBoxLayout;
    row->addWidget(range);
    row->addWidget(from);
    row->addWidget(new QLabel(tr("to")));
    row->addWidget(to);
    row->addStretch(1);
    v->addWidget(all);
    v->addLayout(row);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    if (dlg.exec() != QDialog::Accepted) return;
    PdfOptions opt;
    if (range->isChecked()) {
        opt.firstBar = std::min(from->value(), to->value()) - 1;
        opt.lastBar = std::max(from->value(), to->value()) - 1;
    }
    const QString base = c_->filePath() ? QString::fromStdWString(c_->filePath()->stem().wstring())
                                        : QString::fromStdString(c_->project().title);
    const QString path = QFileDialog::getSaveFileName(this, tr("Export PDF"), QDir(lastDir()).filePath(base + ".pdf"),
                                                      tr("PDF document (*.pdf)"));
    if (path.isEmpty()) return;
    rememberDir(path);
    QString err;
    if (!c_->exportPdf(path, opt, &err)) QMessageBox::critical(this, tr("Export failed"), err);
}

void MainWindow::exportMidi() {
    const QString base = c_->filePath() ? QString::fromStdWString(c_->filePath()->stem().wstring())
                                        : QString::fromStdString(c_->project().title);
    const QString path = QFileDialog::getSaveFileName(this, tr("Export MIDI"), QDir(lastDir()).filePath(base + ".mid"),
                                                      tr("Standard MIDI file (*.mid)"));
    if (path.isEmpty()) return;
    rememberDir(path);
    QString err;
    if (!c_->exportMidi(path, &err)) QMessageBox::critical(this, tr("Export failed"), err);
}

void MainWindow::offerRecovery() {
    const auto entries = c_->pendingRecoveries();
    if (entries.empty()) return;
    const RecoveryEntry& e = entries.front();
    QMessageBox box(this);
    box.setWindowTitle(tr("Recover unsaved work?"));
    box.setIcon(QMessageBox::Question);
    box.setText(tr("FretLogic did not shut down normally. Unsaved work on “%1” was autosaved %2.")
                    .arg(QString::fromStdString(e.title), QString::fromStdString(e.savedAt)));
    box.setInformativeText(entries.size() > 1 ? tr("%1 more autosave(s) are also available.").arg(entries.size() - 1)
                                              : QString());
    auto* recover = box.addButton(tr("Recover"), QMessageBox::AcceptRole);
    auto* discard = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
    box.addButton(tr("Later"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == recover) {
        QString err;
        if (!c_->recover(e, &err)) QMessageBox::warning(this, tr("Recovery failed"), err);
        timeline_->setDuration(c_->durationS());
        timeline_->fitAll();
    } else if (box.clickedButton() == discard) {
        c_->discardRecovery(e);
    }
}

// ------------------------------------------------------------------ help

void MainWindow::shortcuts() {
    QMessageBox::information(
        this, tr("Keyboard Shortcuts"),
        tr("<table><tr><td valign=top><table cellspacing=3>"
           "<tr><td colspan=2><b>Playback</b></td></tr>"
           "<tr><td><b>Space</b></td><td>Play / pause</td></tr>"
           "<tr><td><b>Shift+Space</b></td><td>Stop</td></tr>"
           "<tr><td><b>Ctrl+L</b></td><td>Loop on/off</td></tr>"
           "<tr><td><b>Ctrl+K</b></td><td>Metronome</td></tr>"
           "<tr><td><b>Ctrl+1…4</b></td><td>Hear original / tab / both / A-B</td></tr>"
           "<tr><td><b>F3 / Shift+F3</b></td><td>Next / previous doubtful or hard note</td></tr>"
           "<tr><td><b>Ctrl+F3</b></td><td>Compare the selected note (recording, then tab)</td></tr>"
           "<tr><td colspan=2><br><b>Editing (all views)</b></td></tr>"
           "<tr><td><b>Ctrl+Z / Ctrl+Y</b></td><td>Undo / redo</td></tr>"
           "<tr><td><b>Ctrl+C / X / V</b></td><td>Copy / cut / paste</td></tr>"
           "<tr><td><b>Ctrl+D</b></td><td>Duplicate the selection right after itself</td></tr>"
           "<tr><td><b>Ctrl+A</b></td><td>Select all</td></tr>"
           "<tr><td><b>Ctrl+drag</b></td><td>Select with a rectangle (Ctrl+Shift adds)</td></tr>"
           "<tr><td><b>H / / / B / N / R</b></td><td>Hammer-on/pull-off, slide, bend, harmonic, let ring</td></tr>"
           "<tr><td><b>+ / − / .</b></td><td>Longer / shorter / dotted</td></tr>"
           "<tr><td><b>S / J / L</b></td><td>Split / merge (join) / lock position</td></tr>"
           "<tr><td><b>Del</b></td><td>Delete</td></tr>"
           "<tr><td><b>Enter</b></td><td>Play from the selected note</td></tr>"
           "<tr><td><b>Home / End</b></td><td>First / last note</td></tr>"
           "<tr><td><b>Alt+wheel on a note</b></td><td>Velocity (the whole selection if the note is selected)</td></tr>"
           "</table></td><td width=24></td><td valign=top><table cellspacing=3>"
           "<tr><td colspan=2><b>Tab (Timeline and Page)</b></td></tr>"
           "<tr><td><b>0–9</b></td><td>Set fret (two digits quickly for 10+); adds a note at the caret</td></tr>"
           "<tr><td><b>← →</b></td><td>Previous / next note (or move the caret)</td></tr>"
           "<tr><td><b>↑ ↓</b></td><td>Move between strings</td></tr>"
           "<tr><td><b>Ctrl+↑/↓</b></td><td>Same pitch on another string</td></tr>"
           "<tr><td><b>Shift+↑/↓</b></td><td>Transpose a semitone</td></tr>"
           "<tr><td><b>Alt+← →</b></td><td>Move notes by one grid step</td></tr>"
           "<tr><td><b>Double-click</b></td><td>Add a note</td></tr>"
           "<tr><td colspan=2><br><b>Piano roll</b></td></tr>"
           "<tr><td><b>Click / drag</b></td><td>Add a note (it gets the last length used) / move it</td></tr>"
           "<tr><td><b>Shift+drag</b></td><td>Copy the note</td></tr>"
           "<tr><td><b>↑ ↓ (Shift)</b></td><td>Transpose a semitone (an octave)</td></tr>"
           "<tr><td><b>← →</b></td><td>Move by one snap step</td></tr>"
           "<tr><td><b>Alt while dragging</b></td><td>No snapping</td></tr>"
           "<tr><td><b>Ctrl+Shift+I</b></td><td>Import a MIDI file (or drop a .mid on the window)</td></tr>"
           "<tr><td><b>Shift+wheel</b></td><td>Scroll the pitches</td></tr>"
           "<tr><td><b>Alt+wheel on the keys</b></td><td>Taller / shorter keys (Ctrl+Alt+wheel anywhere)</td></tr>"
           "<tr><td><b>F7</b></td><td>Expanded piano roll (over the waveform); again to restore</td></tr>"
           "<tr><td colspan=2><br><b>Waveform and views</b></td></tr>"
           "<tr><td><b>Right-drag</b></td><td>Mark the loop range</td></tr>"
           "<tr><td><b>Middle-drag</b></td><td>Pan</td></tr>"
           "<tr><td><b>Drag the 1 tag</b></td><td>Move bar 1 (the downbeat) in the ruler</td></tr>"
           "<tr><td><b>S / M / Del</b></td><td>Split / mute / delete the clip</td></tr>"
           "<tr><td><b>Ctrl+wheel</b></td><td>Zoom</td></tr>"
           "</table></td></tr></table>"));
}

void MainWindow::about() {
    QMessageBox box(this);
    box.setWindowTitle(tr("About FretLogic"));
    box.setIconPixmap(QPixmap::fromImage(appIconImage(72)));
    box.setText(tr("<h3>FretLogic %1</h3><p>Guitar transcription and tablature studio.</p>").arg(FL_VERSION));
    box.setInformativeText(
        tr("<p>Note transcription uses the Basic Pitch model (Spotify, Apache License 2.0) via ONNX Runtime (MIT).</p>"
           "<p>Built with Qt %1 (LGPL v3), miniaudio, miniz, pocketfft. See THIRD_PARTY_NOTICES.txt for licenses.</p>"
           "<p>Audio output: %2</p>")
            .arg(qVersion(), c_->audioDeviceDescription()));
    box.exec();
}

// ------------------------------------------------------------------ events

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!confirmDiscard()) {
        e->ignore();
        return;
    }
    c_->stop();
    c_->markShutdownClean();
    QSettings s;
    s.setValue("window/geometry", saveGeometry());
    s.setValue("window/state", saveState());
    if (pane_->expanded() && splitBeforeExpand_.size() == 2) split_->setSizes(splitBeforeExpand_);  // reopen unexpanded
    s.setValue("window/editorSplit", split_->saveState());
    e->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* e) {
    const auto urls = e->mimeData()->urls();
    if (urls.isEmpty()) return;
    const QString path = urls.front().toLocalFile();
    if (path.isEmpty()) return;
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "fretlogic") {
        if (confirmDiscard()) openPath(path);
    } else if (suffix == "mid" || suffix == "midi" || suffix == "smf") {
        e->acceptProposedAction();
        QTimer::singleShot(0, this, [this, path] { importMidi(path); });  // the dialog after the drop
        return;
    } else {
        c_->importAudio(path);
    }
    e->acceptProposedAction();
}

}  // namespace fl::ui
