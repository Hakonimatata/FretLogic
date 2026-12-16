#include "gui/main_window.h"

#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
#include <QDialogButtonBox>
#include <QToolButton>
#include <QDragEnterEvent>
#include <QKeyEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <cmath>

#include "app/editing.h"
#include "app/flags.h"
#include "core/pitch.h"
#include "export/tab_layout.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/layout_panel.h"
#include "gui/motion.h"
#include "gui/midi_import_dialog.h"
#include "gui/panels.h"
#include "gui/page_view.h"
#include "gui/recorder.h"
#include "gui/sound_overlay.h"
#include "gui/sound_panel.h"
#include "gui/tab_editor.h"
#include "gui/tab_pane.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/transport_bar.h"
#include "gui/project_bar.h"
#include "gui/sound_views.h"
#include "gui/theme_dialog.h"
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
    timeline_ = new TimelineModel(this);

    // Central editor: waveform over tab, sharing one time axis.
    auto* central = new QWidget;
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    // The top row: the song's settings (popups), the timeline's audio tools, undo and export.
    projectBar_ = new ProjectBar(c_);
    connect(projectBar_, &ProjectBar::importRequested, this, [this] { importAudio(false); });
    v->addWidget(projectBar_);
    auto* split = new QSplitter(Qt::Vertical);
    split_ = split;
    // A 5 px handle that is easy to grab, drawn as a thin line that lights up on hover.
    split->setObjectName("editorSplit");
    split->setHandleWidth(5);
    split->setChildrenCollapsible(false);  // styled by the theme (theme.cpp)
    waveform_ = new WaveformView(c_, timeline_);
    pane_ = new TabPane(c_, timeline_);
    // The playback controls sit as a slim bar on top of the audio they play.
    auto* audioPane = new QWidget;
    audioPane_ = audioPane;
    auto* av = new QVBoxLayout(audioPane);
    av->setContentsMargins(0, 0, 0, 0);
    av->setSpacing(0);
    auto* transport = transport_ = new TransportBar(c_);
    av->addWidget(transport);
    av->addWidget(waveform_, 1);
    split->addWidget(audioPane);
    split->addWidget(pane_);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    split->setSizes({210, 300});
    // Expand: the editor takes the waveform's height (the waveform keeps a strip); dragging
    // the handle down again ends it. With no recording (a song written in the editor) the
    // lanes go completely and only the transport bar stays (showLanes brings them back).
    connect(pane_, &TabPane::expandToggled, this, [this](bool on) {
        const QList<int> sizes = split_->sizes();
        const int total = sizes.value(0) + sizes.value(1);
        if (on) {
            splitBeforeExpand_ = sizes;
            const bool hide = !c_->hasAudio() && !c_->recorder()->active() && !(c_->recorder()->armedLane() >= 0);
            const int strip = hide ? transport_->sizeHint().height() : audioPane_->minimumSizeHint().height();
            if (hide) {
                // The lanes fold away as the splitter animates (their minimum height is lifted
                // meanwhile), and are hidden once they are out of sight.
                lanesHidden_ = true;
                waveform_->setMinimumHeight(1);
                motion::animateSizes(split_, {strip + 1, std::max(0, total - strip - 1)});
                QTimer::singleShot(motion::duration(220) + 30, this, [this, strip] {
                    if (!lanesHidden_ || !pane_->expanded()) return;
                    waveform_->hide();
                    waveform_->setMinimumHeight(0);
                    const QList<int> s = split_->sizes();
                    split_->setSizes({strip, s.value(0) + s.value(1) - strip});
                });
            } else {
                motion::animateSizes(split_, {strip, std::max(0, total - strip)});
            }
        } else {
            showLanes();
            if (!splitDraggedOpen_ && splitBeforeExpand_.size() == 2) motion::animateSizes(split_, splitBeforeExpand_);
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
    // Hidden lanes come back (as the expanded strip) once there is something to show in them.
    auto lanesNeeded = [this] {
        if (lanesHidden_ && (c_->hasAudio() || c_->recorder()->active() || c_->recorder()->armedLane() >= 0)) showLanes();
    };
    connect(c_, &Controller::audioChanged, this, lanesNeeded);
    connect(c_->recorder(), &Recorder::stateChanged, this, lanesNeeded);
    connect(c_->recorder(), &Recorder::armChanged, this, lanesNeeded);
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
        if (suggest->isHidden() == s.has_value()) motion::reveal(suggest, s.has_value());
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
    buildDocks();
    buildToolbar();
    if (QMenu* view = menuBar()->findChild<QMenu*>("viewMenu")) {
        view->addSeparator();
        // The themes as pictures and the accent colours as swatches; every click applies at once.
        QAction* theme = view->addAction(tr("&Theme and accent colour..."));
        theme->setObjectName("themeAction");
        connect(theme, &QAction::triggered, this, [this] {
            if (auto* open = findChild<ThemeDialog*>()) {
                open->raise();
                open->activateWindow();
                return;
            }
            auto* dialog = new ThemeDialog(this);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->show();
        });
        QAction* anim = view->addAction(tr("&Animations"));
        anim->setCheckable(true);
        anim->setChecked(motion::enabled());
        anim->setToolTip(tr("Soft transitions: panels sliding, views and themes fading, knobs gliding. "
                            "Off: every change is immediate."));
        connect(anim, &QAction::toggled, this, [](bool on) {
            motion::setEnabled(on);
            applyMotionEffects();
        });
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
        updateActions();
    });
    connect(c_, &Controller::audioLoaded, this, [this] {  // new audio only, not a re-mix
        timeline_->setDuration(c_->durationS());
        timeline_->fitAll();
    });
    connect(c_, &Controller::selectionChanged, this, &MainWindow::updateActions);
    connect(c_, &Controller::clipSelectionChanged, this, &MainWindow::updateActions);
    connect(c_, &Controller::clipboardChanged, this, &MainWindow::updateActions);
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
    qApp->installEventFilter(this);  // Shift+digit for the flags (eventFilter)
}

void MainWindow::showLanes() {
    if (!lanesHidden_) return;
    lanesHidden_ = false;
    waveform_->setMinimumHeight(0);
    waveform_->show();
    if (pane_->expanded()) {  // still expanded: the usual strip of lanes
        const QList<int> s = split_->sizes();
        const int strip = audioPane_->minimumSizeHint().height();
        motion::animateSizes(split_, {strip, std::max(0, s.value(0) + s.value(1) - strip)});
    }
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
    recordAct_ = act(tr("&Record"), "record", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] { record(); });
    recordAct_->setToolTip(tr("Record from the playhead into the armed lane (or a new lane), with a count-in and live notes.\n"
                              "Again, Space or Stop: keep the take. Esc: discard it. The record button's arrow has the input settings."));
    {
        // Esc while recording throws the take away (only then: Esc means other things elsewhere).
        auto* discard = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        discard->setEnabled(false);
        connect(discard, &QShortcut::activated, this, [this] { c_->recorder()->stop(false); });
        connect(c_->recorder(), &Recorder::stateChanged, this, [this, discard] {
            const bool on = c_->recorder()->active();
            discard->setEnabled(on);
            recordAct_->setText(on ? tr("Stop &Recording") : tr("&Record"));
        });
    }
    importAct_->setToolTip(tr("Put an audio file in the timeline (a new lane when there is audio already).\n"
                              "Then analyze all of it, a clip, a lane or a section you cut out."));
    importRefAct_ = act(tr("Import Audio as Re&ference…"), "", QKeySequence(), [this] { importAudio(true); });
    importRefAct_->setToolTip(tr("Add an audio file on its own lane to listen along with. It is left out when the\n"
                                 "recording is analysed (you can still analyse that lane on its own)."));
    relinkAct_ = act(tr("&Relink Audio…"), "", QKeySequence(), [this] { relinkAudio(); });
    embedAct_ = act(tr("S&tore Audio in Project"), "", QKeySequence(), [this] { c_->setEmbedAudio(embedAct_->isChecked()); });
    embedAct_->setCheckable(true);
    embedAct_->setToolTip(tr("Off: the project references the audio file next to it (small project files).\n"
                             "On: the audio is copied into the .fretlogic file (portable, larger)."));
    exportPdfAct_ = act(tr("Export &PDF…"), "pdf", QKeySequence(Qt::CTRL | Qt::Key_P), [this] { exportPdf(); });
    exportMidiAct_ = act(tr("Export &MIDI…"), "midi", QKeySequence(), [this] { exportMidi(); });
    exportVideoAct_ = act(tr("Export &Video…"), "video", QKeySequence(), [this] { exportVideo(); });
    exportVideoAct_->setToolTip(tr("A video of the tab playing with the recording or the tab's own sound (MP4)"));

    undoAct_ = act(tr("&Undo"), "undo", QKeySequence::Undo, [this] { c_->undo(); });
    redoAct_ = act(tr("&Redo"), "redo", QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { c_->redo(); });
    redoAct_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    // Cut, copy, paste and duplicate act on the selected audio clip when the waveform has the
    // focus (or no notes are selected), else on the notes.
    cutAct_ = act(tr("Cu&t"), "", QKeySequence::Cut, [this] {
        if (clipTarget()) c_->cutClip(c_->selectedClip());
        else pane_->editor()->cut();
    });
    copyAct_ = act(tr("&Copy"), "", QKeySequence::Copy, [this] {
        if (clipTarget()) c_->copyClip(c_->selectedClip());
        else c_->copySelection();
    });
    pasteAct_ = act(tr("&Paste"), "", QKeySequence::Paste, [this] {
        // A clip goes to the playhead on the selected lane (else the lane it was copied from).
        if (c_->canPasteClip() && (waveform_->hasFocus() || c_->lastCopyWasClip() || !c_->canPaste()))
            c_->pasteClip(c_->positionS(), c_->selectedLane() >= 0 ? c_->selectedLane() : c_->clipClipboardLane());
        else pane_->paste();
    });
    duplicateAct_ = act(tr("D&uplicate"), "", QKeySequence(Qt::CTRL | Qt::Key_D), [this] {
        if (clipTarget()) c_->duplicateClip(c_->selectedClip());
        else pane_->editor()->duplicateSelection();
    });
    duplicateAct_->setToolTip(tr("Copy the selected notes to right after themselves (Ctrl+D)"));
    deleteAct_ = act(tr("&Delete Notes"), "", QKeySequence(), [this] { pane_->editor()->deleteSelection(); });
    selectAllAct_ = act(tr("Select &All"), "", QKeySequence::SelectAll, [this] { pane_->editor()->selectAll(); });
    splitAct_ = act(tr("&Split Note\tS"), "", QKeySequence(), [this] { pane_->editor()->splitSelection(); });
    mergeAct_ = act(tr("&Merge Notes\tJ"), "", QKeySequence(), [this] { pane_->editor()->mergeSelection(); });
    legatoAct_ = act(tr("Quick &Legato"), "legato", QKeySequence(Qt::CTRL | Qt::Key_L), [this] { pane_->editor()->legato(); });
    legatoAct_->setToolTip(tr("Each selected note lasts until the next one starts (as in FL Studio)"));
    lockAct_ = act(tr("&Lock/Unlock Position\tL"), "lock", QKeySequence(), [this] { pane_->editor()->toggleLock(); });
    selectAlikeAct_ = act(tr("Select Ali&ke"), "alike", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A),
                          [this] { pane_->editor()->selectAlike(); });
    selectAlikeAct_->setToolTip(tr("Every bar with the selected notes at the same place in the bar joins the selection"));
    highlightAlikeAct_ = act(tr("&Highlight Alike"), "", QKeySequence(), [this] {
        pane_->editor()->setShowAlike(highlightAlikeAct_->isChecked());
    });
    highlightAlikeAct_->setCheckable(true);
    highlightAlikeAct_->setToolTip(tr("While notes are selected, the same notes at the same place in other bars are outlined"));

    analyzeAct_ = act(tr("&Analyze Recording"), "analyze", QKeySequence(Qt::CTRL | Qt::Key_R), [this] { c_->analyze(); });
    analyzeLoopAct_ = act(tr("Analyze &Selection"), "", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R),
                          [this] { c_->analyzeSelection(); });
    analyzeLoopAct_->setToolTip(tr("The loop range in the selected lane, else the selected clip or lane"));
    cancelAct_ = act(tr("&Cancel Analysis"), "cancel", QKeySequence(), [this] { c_->cancelAnalysis(); });

    playAct_ = act(tr("&Play / Pause"), "play", QKeySequence(Qt::Key_Space), [this] { c_->togglePlay(); });
    stopAct_ = act(tr("&Stop"), "stop", QKeySequence(Qt::SHIFT | Qt::Key_Space), [this] { c_->stop(); });
    loopAct_ = act(tr("&Loop"), "loop", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), [this] { c_->setLoopEnabled(!c_->loopEnabled()); });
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
                     [this] { pane_->zoomIn(); });
    zoomInAct_->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)});
    zoomOutAct_ = act(tr("Zoom &Out"), "zoom-out", QKeySequence(Qt::CTRL | Qt::Key_Minus),
                      [this] { pane_->zoomOut(); });
    fitAct_ = act(tr("&Fit"), "fit", QKeySequence(Qt::CTRL | Qt::Key_0), [this] { pane_->fit(); });
    // Zoom follows the editor view: the time axis (waveform, timeline, piano roll) or the page.
    zoomInAct_->setToolTip(tr("Zoom in (Ctrl++): the time axis in Timeline and Piano Roll, the page in Page"));
    zoomOutAct_->setToolTip(tr("Zoom out (Ctrl+-): the time axis in Timeline and Piano Roll, the page in Page"));
    fitAct_->setToolTip(tr("Fit (Ctrl+0): the whole song in Timeline and Piano Roll, the page width in Page"));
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
    file->addAction(importRefAct_);
    file->addAction(importMidiAct_);
    file->addAction(recordAct_);
    file->addAction(relinkAct_);
    file->addAction(embedAct_);
    file->addSeparator();
    file->addAction(exportPdfAct_);
    file->addAction(exportMidiAct_);
    file->addAction(exportVideoAct_);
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
    edit->addAction(legatoAct_);
    edit->addAction(lockAct_);
    edit->addSeparator();
    edit->addAction(selectAlikeAct_);
    edit->addAction(highlightAlikeAct_);
    connect(edit, &QMenu::aboutToShow, this, [this] { highlightAlikeAct_->setChecked(pane_->editor()->showAlike()); });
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
    QAction* returnAct = play->addAction(tr("&Return to Start on Stop"));
    returnAct->setCheckable(true);
    returnAct->setChecked(c_->returnToStart());
    returnAct->setToolTip(tr("Space stops and puts the playhead back where playback started"));
    connect(returnAct, &QAction::toggled, c_, &Controller::setReturnToStart);
    connect(c_, &Controller::playbackSettingsChanged, returnAct, [this, returnAct] {
        if (returnAct->isChecked() != c_->returnToStart()) returnAct->setChecked(c_->returnToStart());
    });
    play->addSeparator();
    // Flags (app/flags.h): Alt+T puts one at the playhead (FL Studio's time marker key),
    // Shift+1 ... 9 plays from flag 1 ... 9 (flag 1 is bar 1).
    QAction* addFlag = play->addAction(tr("Add &Flag at Playhead"), this, [this] { c_->addFlag(); });
    addFlag->setShortcut(QKeySequence(Qt::ALT | Qt::Key_T));
    addFlag->setShortcutContext(Qt::WindowShortcut);
    addFlag->setToolTip(tr("A numbered flag in the ruler; Shift+its number plays from there"));
    addAction(addFlag);
    QMenu* flagMenu = play->addMenu(tr("Play from F&lag"));
    for (int n = 1; n <= 9; ++n) {
        QAction* a = flagMenu->addAction(n == 1 ? tr("Flag 1 (Bar 1)") : tr("Flag %1").arg(n), this,
                                         [this, n] { c_->playFromFlag(n); });
        a->setShortcut(QKeySequence(Qt::SHIFT | (Qt::Key_0 + n)));
        a->setShortcutContext(Qt::WindowShortcut);
        addAction(a);
    }
    connect(flagMenu, &QMenu::aboutToShow, this, [this, flagMenu] {
        const auto acts = flagMenu->actions();
        for (int n = 1; n <= 9 && n <= acts.size(); ++n) {
            const Flag* f = findFlag(c_->project(), n);
            acts[n - 1]->setEnabled(n == 1 || f);
            if (f) acts[n - 1]->setText(f->name.empty() ? tr("Flag %1").arg(n) : tr("Flag %1: %2").arg(n).arg(QString::fromStdString(f->name)));
        }
    });
    play->addSeparator();
    for (QAction* a : modeActs_) play->addAction(a);
    // Mix hotkeys: Alt+1/2/3 focus a track (hear only it; again = all), Alt+Shift+1/2/3 mute it,
    // Alt+0 everything back. The same tracks as the Mix strips in the right panel.
    QMenu* mixMenu = play->addMenu(tr("Mi&x"));
    const std::string mixTracks[3] = {track::kOriginal, track::kTab, track::kMetronome};
    const QString mixNames[3] = {tr("Recording"), tr("Tab"), tr("Metronome")};
    for (int i = 0; i < 3; ++i) {
        const std::string t = mixTracks[i];
        QAction* focus = mixMenu->addAction(tr("Focus %1").arg(mixNames[i]));
        focus->setShortcut(QKeySequence(Qt::ALT | (Qt::Key_1 + i)));
        focus->setShortcutContext(Qt::WindowShortcut);
        focus->setToolTip(tr("Hear only this track; the same key again hears every track"));
        connect(focus, &QAction::triggered, this, [this, t] { c_->focusTrack(t); });
        addAction(focus);
    }
    mixMenu->addSeparator();
    for (int i = 0; i < 3; ++i) {
        const std::string t = mixTracks[i];
        QAction* mute = mixMenu->addAction(tr("Mute %1").arg(mixNames[i]));
        mute->setShortcut(QKeySequence(Qt::ALT | Qt::SHIFT | (Qt::Key_1 + i)));
        mute->setShortcutContext(Qt::WindowShortcut);
        connect(mute, &QAction::triggered, this, [this, t] { c_->toggleTrackMuted(t); });
        addAction(mute);
    }
    mixMenu->addSeparator();
    QAction* allOn = mixMenu->addAction(tr("All Tracks On (No Mute, No Solo)"));
    allOn->setShortcut(QKeySequence(Qt::ALT | Qt::Key_0));
    allOn->setShortcutContext(Qt::WindowShortcut);
    connect(allOn, &QAction::triggered, this, [this] { c_->resetMix(); });
    addAction(allOn);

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
    view->addSeparator();  // Left Panel / Right Panel follow (buildDocks)
    view->setObjectName("viewMenu");

    QMenu* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&Keyboard Shortcuts"), this, &MainWindow::shortcuts);
    help->addAction(tr("&About FretLogic"), this, &MainWindow::about);
}

void MainWindow::buildToolbar() {
    // One row for everything: the window's few buttons join the transport bar (New, Open
    // and Save are in the File menu, Import and Analyze are the bar's own buttons, and zoom
    // is in the editor toolbar). Export is one button with a menu.
    exportButton_ = new QToolButton;
    exportButton_->setObjectName("exportButton");  // no menu indicator (theme.cpp): the text has its own arrow
    ui::setIcon(exportButton_, "pdf");
    exportButton_->setIconSize(QSize(18, 18));
    exportButton_->setText(tr("Export ▾"));
    exportButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    exportButton_->setAutoRaise(true);
    exportButton_->setPopupMode(QToolButton::InstantPopup);
    exportButton_->setToolTip(tr("Export the tab as PDF (Ctrl+P), as a MIDI file or as a video"));
    auto* exportMenu = new QMenu(exportButton_);
    exportMenu->addAction(exportPdfAct_);
    exportMenu->addAction(exportMidiAct_);
    exportMenu->addAction(exportVideoAct_);
    exportButton_->setMenu(exportMenu);
    auto iconButton = [](QAction* a) {
        auto* b = new QToolButton;
        b->setDefaultAction(a);  // the tooltip follows the action ("Undo Trim clip")
        b->setIconSize(QSize(18, 18));
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        return b;
    };
    projectBar_->addWindowButtons(panelAct_, {iconButton(undoAct_), iconButton(redoAct_), exportButton_});
    transport_->addPlaybackButtons({followAct_});
}

void MainWindow::buildDocks() {
    // The sound modules (Mix, Guitar sound, Effects, Reverb) are an overlay that slides in
    // from the right edge (SoundOverlay): the mouse against the window's right edge, the
    // panel button or View > Sound Panel. Nothing behind it moves. The song's settings are
    // popups in the project bar; the selected note is on one line under the tab editor.
    auto* side = new QWidget;
    auto* sv = new QVBoxLayout(side);
    sv->setContentsMargins(8, 8, 8, 8);
    sv->setSpacing(8);
    sv->addWidget(new SoundPanel(c_));
    sv->addStretch(1);
    sound_ = new SoundOverlay(side, this);

    panelAct_ = new QAction(tr("&Sound Panel"), this);
    ui::setIcon(panelAct_, "panel-right");
    panelAct_->setCheckable(true);
    panelAct_->setShortcut(QKeySequence(Qt::Key_F9));
    panelAct_->setToolTip(tr("Sound panel: mix, guitar sound, effects and reverb (F9, or move the mouse to the "
                             "window's right edge)"));
    connect(panelAct_, &QAction::triggered, this, [this](bool on) { sound_->setOpen(on); });
    connect(sound_, &SoundOverlay::openChanged, panelAct_, &QAction::setChecked);
    if (QMenu* view = menuBar()->findChild<QMenu*>("viewMenu")) view->addAction(panelAct_);
}

// ------------------------------------------------------------------ state

void MainWindow::updateTitle() {
    setWindowTitle(QString("%1%2 — FretLogic").arg(c_->displayName(), c_->isDirty() ? "*" : ""));
    setWindowModified(c_->isDirty());
}

bool MainWindow::clipTarget() const {
    return !c_->selectedClip().empty() && (waveform_->hasFocus() || c_->selection().empty());
}

void MainWindow::updateActions() {
    const bool sel = !c_->selection().empty();
    undoAct_->setEnabled(c_->canUndo());
    undoAct_->setText(c_->canUndo() ? tr("&Undo %1").arg(c_->undoText()) : tr("&Undo"));
    redoAct_->setEnabled(c_->canRedo());
    redoAct_->setText(c_->canRedo() ? tr("&Redo %1").arg(c_->redoText()) : tr("&Redo"));
    for (QAction* a : {deleteAct_, splitAct_, lockAct_}) a->setEnabled(sel);
    const bool clip = !c_->selectedClip().empty();
    for (QAction* a : {cutAct_, copyAct_, duplicateAct_}) a->setEnabled(sel || clip);
    mergeAct_->setEnabled(c_->selection().size() >= 2);
    pasteAct_->setEnabled(c_->canPaste() || c_->canPasteClip());
    const bool running = c_->analysisRunning();
    analyzeAct_->setEnabled(c_->hasAudio() && !running);
    recordAct_->setEnabled(!running);
    analyzeLoopAct_->setEnabled(c_->hasAudio() && !running && c_->selectionScopeText() != tr("Analyze Recording"));
    analyzeLoopAct_->setText(c_->selectionScopeText() != tr("Analyze Recording") ? c_->selectionScopeText()
                                                                                  : tr("Analyze &Selection"));
    cancelAct_->setEnabled(running);
    relinkAct_->setEnabled(c_->project().audio.has_value());
    embedAct_->setEnabled(c_->project().audio.has_value());
    embedAct_->setChecked(c_->project().audio && c_->project().audio->embedded);
    const bool hasNotes = !c_->project().notes.empty();
    exportPdfAct_->setEnabled(hasNotes);
    exportMidiAct_->setEnabled(hasNotes);
    exportVideoAct_->setEnabled(hasNotes);
    if (exportButton_) exportButton_->setEnabled(hasNotes);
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

void MainWindow::importAudio(bool reference) {
    const QString path =
        QFileDialog::getOpenFileName(this, reference ? tr("Import Audio as Reference") : tr("Import Audio"), lastDir(),
                                     tr("Audio files (*.wav *.flac *.mp3);;All files (*)"));
    if (path.isEmpty()) return;
    rememberDir(path);
    // Into the timeline: the recording of an empty project, else a new lane (nothing is replaced).
    c_->importAudioLane(path, reference);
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
    // Recording goes straight into the timeline (Description.md "Runde 13"): from the playhead,
    // into the armed lane (or a new one). Again: stop and keep the take.
    Recorder* r = c_->recorder();
    if (!r->active() && c_->analysisRunning()) return;
    r->toggle();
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
    // Compact: passages played again are written once between |: :| (tab/repeats.h).
    auto* condense = new QCheckBox(tr("Compact: write passages that are played again once, with repeat signs"));
    condense->setToolTip(tr("A passage played again right away is written once between |: and :| (\"3x\" for more\n"
                            "passes); one that comes back with other last bars gets 1. and 2. endings. The longest\n"
                            "passages are folded first. Only bars that are exactly alike fold."));
    // The page view's layout settings: the PDF prints what the page view shows.
    const PageLayoutSettings pageLayout = PageLayoutSettings::load();
    condense->setChecked(pageLayout.condenseRepeats);
    // A section that comes back later: the same cards as the Layout menu over the page view.
    auto* earlierLabel = new QLabel(tr("A section that comes back later in the song:"));
    earlierLabel->setObjectName("muted");
    auto* earlier = new ReturnChoice;
    earlier->setValue(pageLayout.earlierSections);
    auto* condenseInfo = new QLabel;
    condenseInfo->setObjectName("muted");
    auto* tolRow = new QVBoxLayout;
    tolRow->setContentsMargins(22, 0, 0, 0);
    tolRow->setSpacing(5);
    tolRow->addWidget(earlierLabel);
    tolRow->addWidget(earlier);
    tolRow->addWidget(condenseInfo);
    v->addWidget(condense);
    v->addLayout(tolRow);
    // Bars per row and note values.
    auto* perRow = new QComboBox;
    perRow->addItem(tr("As many as fit (flowing)"), 0);
    for (int n : {2, 3, 4, 5, 6, 8}) perRow->addItem(tr("%1 bars").arg(n), n);
    perRow->setCurrentIndex(std::max(0, perRow->findData(pageLayout.barsPerRow)));
    auto* perRowRow = new QHBoxLayout;
    perRowRow->addWidget(new QLabel(tr("Bars per row")));
    perRowRow->addWidget(perRow);
    perRowRow->addStretch(1);
    v->addLayout(perRowRow);
    auto* rhythm = new QCheckBox(tr("Show note values (stems, beams and rests under the tab)"));
    rhythm->setChecked(pageLayout.rhythm);
    v->addWidget(rhythm);
    auto barsChosen = [=] {
        LayoutOptions lo;
        if (range->isChecked()) {
            lo.firstBar = std::min(from->value(), to->value()) - 1;
            lo.lastBar = std::max(from->value(), to->value()) - 1;
        }
        return lo;
    };
    auto updateInfo = [this, condense, earlier, earlierLabel, condenseInfo, barsChosen] {
        LayoutOptions lo = barsChosen();
        lo.condenseRepeats = true;
        lo.earlierSections = static_cast<EarlierSections>(earlier->value());
        const TabLayout folded(c_->project(), soundingNotes(c_->project()), lo);
        const int song = folded.songBarCount(), printed = folded.barCount();
        condenseInfo->setText(printed < song ? tr("%1 bars → %2 printed").arg(song).arg(printed)
                                             : tr("nothing is played again"));
        condenseInfo->setEnabled(condense->isChecked());
        earlier->setEnabled(condense->isChecked());
        earlierLabel->setEnabled(condense->isChecked());
    };
    connect(condense, &QCheckBox::toggled, &dlg, updateInfo);
    connect(earlier, &ReturnChoice::changed, &dlg, updateInfo);
    connect(range, &QRadioButton::toggled, &dlg, updateInfo);
    connect(from, &QSpinBox::valueChanged, &dlg, updateInfo);
    connect(to, &QSpinBox::valueChanged, &dlg, updateInfo);
    updateInfo();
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
    opt.condenseRepeats = condense->isChecked();
    opt.earlierSections = static_cast<EarlierSections>(earlier->value());
    opt.barsPerRow = perRow->currentData().toInt();
    opt.rhythm = rhythm->isChecked();
    PageLayoutSettings saved = pageLayout;
    saved.condenseRepeats = opt.condenseRepeats;
    saved.earlierSections = earlier->value();
    saved.barsPerRow = opt.barsPerRow;
    saved.rhythm = opt.rhythm;
    saved.save();
    pane_->layoutChanged();  // the page view and its Compact button follow the choices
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

void MainWindow::exportVideo() {
    if (c_->videoExportRunning()) {
        statusBar()->showMessage(tr("A video is already being made"), 3000);
        return;
    }
    QSettings s;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Export Video"));
    auto* form = new QFormLayout(&dlg);
    // The sound: the recording (when there is one), the tab as FretLogic plays it, or both.
    auto* soundBox = new QWidget;
    auto* sv = new QVBoxLayout(soundBox);
    sv->setContentsMargins(0, 0, 0, 0);
    auto* rec = new QRadioButton(tr("The recording (the original sound)"));
    auto* tab = new QRadioButton(tr("The tab, played by FretLogic (the guitar sound and effects you chose)"));
    auto* both = new QRadioButton(tr("Both, as you hear them (the Mix volumes)"));
    for (QRadioButton* b : {rec, tab, both}) sv->addWidget(b);
    const bool audio = c_->hasAudio();
    rec->setEnabled(audio);
    both->setEnabled(audio);
    const int saved = s.value("export/videoSound", audio ? 0 : 1).toInt();
    (saved == 0 && audio ? rec : saved == 2 && audio ? both : tab)->setChecked(true);
    if (!audio) rec->setToolTip(tr("This song has no recording"));
    form->addRow(tr("Sound:"), soundBox);
    auto* size = new QComboBox;
    size->addItem(tr("1080p (1920 × 1080)"), 1080);
    size->addItem(tr("720p (1280 × 720)"), 720);
    size->setCurrentIndex(s.value("export/videoHeight", 1080).toInt() == 720 ? 1 : 0);
    form->addRow(tr("Size:"), size);
    auto* range = new QComboBox;
    range->addItem(tr("The whole song"));
    range->addItem(tr("The loop range"));
    range->setEnabled(c_->loopRange().has_value());
    if (c_->loopRange() && c_->loopEnabled()) range->setCurrentIndex(1);
    form->addRow(tr("Part:"), range);
    auto* note = new QLabel(tr("The tab scrolls with the music, the notes light up as they sound. Saved as MP4\n"
                               "(H.264 video, AAC sound), made by Windows' own encoder."));
    note->setObjectName("muted");
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export…"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    if (dlg.exec() != QDialog::Accepted) return;

    Controller::VideoRequest req;
    req.sound = rec->isChecked() ? Controller::VideoSound::Recording
                : both->isChecked() ? Controller::VideoSound::Both
                                    : Controller::VideoSound::Tab;
    req.height = size->currentData().toInt();
    req.width = req.height == 720 ? 1280 : 1920;
    if (range->currentIndex() == 1 && c_->loopRange()) req.range = c_->loopRange();
    s.setValue("export/videoSound", rec->isChecked() ? 0 : both->isChecked() ? 2 : 1);
    s.setValue("export/videoHeight", req.height);
    const QString base = c_->filePath() ? QString::fromStdWString(c_->filePath()->stem().wstring())
                                        : QString::fromStdString(c_->project().title);
    req.path = QFileDialog::getSaveFileName(this, tr("Export Video"), QDir(lastDir()).filePath(base + ".mp4"),
                                            tr("MP4 video (*.mp4)"));
    if (req.path.isEmpty()) return;
    rememberDir(req.path);

    auto* progress = new QProgressDialog(tr("Making the video…"), tr("Cancel"), 0, 1000, this);
    progress->setWindowTitle(tr("Export Video"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setValue(0);
    connect(progress, &QProgressDialog::canceled, c_, &Controller::cancelVideoExport);
    const QString path = req.path;
    c_->exportVideo(
        req, progress, [progress](double f) { progress->setValue(static_cast<int>(f * 1000)); },
        [this, progress, path](bool ok, const QString& message) {
            progress->deleteLater();
            if (!ok && message != tr("Cancelled")) QMessageBox::critical(this, tr("Export failed"), message);
            else if (ok) statusBar()->showMessage(tr("Exported video: %1").arg(QFileInfo(path).fileName()), 6000);
        });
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
           "<tr><td><b>Ctrl+Shift+L</b></td><td>Loop on/off</td></tr>"
           "<tr><td><b>Ctrl+L</b></td><td>Quick legato: each selected note lasts until the next one</td></tr>"
           "<tr><td><b>Ctrl+K</b></td><td>Metronome</td></tr>"
           "<tr><td><b>Ctrl+1…4</b></td><td>Hear original / tab / both / A-B</td></tr>"
           "<tr><td><b>Alt+1 / 2 / 3</b></td><td>Focus the recording / tab / metronome (hear only it; again = all)</td></tr>"
           "<tr><td><b>Alt+Shift+1 / 2 / 3</b></td><td>Mute the recording / tab / metronome</td></tr>"
           "<tr><td><b>Alt+0</b></td><td>All tracks on (no mute, no solo)</td></tr>"
           "<tr><td><b>F3 / Shift+F3</b></td><td>Next / previous doubtful or hard note</td></tr>"
           "<tr><td><b>Ctrl+F3</b></td><td>Compare the selected note (recording, then tab)</td></tr>"
           "<tr><td colspan=2><br><b>Editing (all views)</b></td></tr>"
           "<tr><td><b>Ctrl+Z / Ctrl+Y</b></td><td>Undo / redo</td></tr>"
           "<tr><td><b>Ctrl+C / X / V</b></td><td>Copy / cut / paste (the selected audio clip when the waveform has the focus)</td></tr>"
           "<tr><td><b>Ctrl+D</b></td><td>Duplicate the selection (or the selected audio clip) right after itself</td></tr>"
           "<tr><td><b>Ctrl+A</b></td><td>Select all</td></tr>"
           "<tr><td><b>Ctrl+Shift+A</b></td><td>Select alike: the same notes at the same place in other bars</td></tr>"
           "<tr><td><b>Ctrl+drag</b></td><td>Select with a rectangle (Ctrl+Shift adds)</td></tr>"
           "<tr><td><b>H / / / B / N / R</b></td><td>Hammer-on/pull-off, slide, bend, harmonic, let ring</td></tr>"
           "<tr><td><b>+ / − / .</b></td><td>Longer / shorter / dotted</td></tr>"
           "<tr><td><b>S / J / L</b></td><td>Split / merge (join) / lock position</td></tr>"
           "<tr><td><b>Del</b></td><td>Delete</td></tr>"
           "<tr><td><b>Enter</b></td><td>Play from the selected note</td></tr>"
           "<tr><td><b>Space</b></td><td>Play / stop (back to where playback started; Playback menu)</td></tr>"
           "<tr><td><b>Home / End</b></td><td>First / last note</td></tr>"
           "<tr><td><b>Alt+wheel on a note</b></td><td>Velocity (the whole selection if the note is selected)</td></tr>"
           "</table></td><td width=24></td><td valign=top><table cellspacing=3>"
           "<tr><td colspan=2><b>Tab (Timeline and Page)</b></td></tr>"
           "<tr><td><b>0–9</b></td><td>Set fret (two digits quickly for 10+); adds a note at the caret</td></tr>"
           "<tr><td><b>← →</b></td><td>Previous / next note (or move the caret)</td></tr>"
           "<tr><td><b>↑ ↓</b></td><td>Move between strings</td></tr>"
           "<tr><td><b>Ctrl+↑/↓</b></td><td>Same pitch on another string</td></tr>"
           "<tr><td><b>Shift+↑/↓</b></td><td>Transpose a semitone</td></tr>"
           "<tr><td><b>Ctrl+← →</b></td><td>Move the selected notes along the grid (Alt too)</td></tr>"
           "<tr><td><b>Double-click</b></td><td>Add a note (the last length you used)</td></tr>"
           "<tr><td colspan=2><br><b>Piano roll</b></td></tr>"
           "<tr><td><b>Click / drag</b></td><td>Add a note (it gets the last length used) / move it</td></tr>"
           "<tr><td><b>Shift+drag</b></td><td>On empty space: draw a note and set its length; on a note: copy it</td></tr>"
           "<tr><td><b>Right-click / right-drag</b></td><td>Delete the notes clicked or swiped over; on empty space: clear the selection</td></tr>"
           "<tr><td><b>Shift+right-click / drag</b></td><td>Mute or unmute (grey: not played or exported); M in every view</td></tr>"
           "<tr><td><b>Drag a note's edge</b></td><td>Length (every selected note gets the same change)</td></tr>"
           "<tr><td><b>Drag in the Vel lane</b></td><td>Draw velocities (the selection only, if any)</td></tr>"
           "<tr><td><b>Below the tuning</b></td><td>Drawing a note there switches to a tuning that reaches it</td></tr>"
           "<tr><td><b>↑ ↓ (Shift)</b></td><td>Transpose a semitone (an octave)</td></tr>"
           "<tr><td><b>← →</b></td><td>Move by one snap step</td></tr>"
           "<tr><td><b>Alt while dragging</b></td><td>No snapping</td></tr>"
           "<tr><td><b>Ctrl+Shift+I</b></td><td>Import a MIDI file (or drop a .mid on the window)</td></tr>"
           "<tr><td><b>Shift+wheel</b></td><td>Scroll the pitches</td></tr>"
           "<tr><td><b>Alt+wheel on the keys</b></td><td>Taller / shorter keys (Ctrl+Alt+wheel anywhere)</td></tr>"
           "<tr><td><b>F7</b></td><td>Expanded piano roll (over the waveform); again to restore</td></tr>"
           "<tr><td><b>F9</b></td><td>Sound panel (or the mouse against the window's right edge); Esc closes it</td></tr>"
           "<tr><td colspan=2><br><b>Waveform and views</b></td></tr>"
           "<tr><td><b>Right-drag</b></td><td>Mark the loop range</td></tr>"
           "<tr><td><b>Middle-drag</b></td><td>Pan</td></tr>"
           "<tr><td><b>Drag the 1 tag</b></td><td>Move bar 1 (the downbeat) in the ruler</td></tr>"
           "<tr><td><b>Alt+T</b></td><td>Put a numbered flag at the playhead (drag it; right-click: rename, delete)</td></tr>"
           "<tr><td><b>Shift+1 … 9</b></td><td>Play from flag 1 … 9 (flag 1 is bar 1)</td></tr>"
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
        tr("<p>Notes are heard by Xavier Riley's guitar transcription model (MIT; Riley, Edwards &amp; Dixon, "
           "ICASSP 2024, trained on the GAPS dataset; architecture by Qiuqiang Kong) and Spotify's Basic Pitch "
           "model (Apache License 2.0), run with ONNX Runtime (MIT).</p>"
           "<p>Sampled guitars: GeneralUser GS by S. Christian Collins.</p>"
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
        c_->importAudioLane(path, false);  // a new lane when the project has audio already
    }
    e->acceptProposedAction();
}

}  // namespace fl::ui

namespace fl::ui {

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress && isActiveWindow()) {
        auto* k = static_cast<QKeyEvent*>(event);
        const quint32 vk = k->nativeVirtualKey();
        const bool digit = vk >= '1' && vk <= '9';  // Windows virtual keys of the digit row
        if (digit && (k->modifiers() & ~Qt::KeypadModifier) == Qt::ShiftModifier && !k->isAutoRepeat()) {
            QWidget* f = QApplication::focusWidget();
            const bool typing = f && (f->inherits("QLineEdit") || f->inherits("QTextEdit") || f->inherits("QPlainTextEdit") ||
                                      f->inherits("QAbstractSpinBox") || (f->inherits("QComboBox") && static_cast<QComboBox*>(f)->isEditable()));
            if (!typing && f && f->window() == this) {
                c_->playFromFlag(static_cast<int>(vk - '0'));
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

}  // namespace fl::ui
