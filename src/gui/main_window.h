#pragma once

#include <QMainWindow>

class QAction;
class QLabel;
class QMenu;
class QScrollBar;
class QSplitter;
class QToolButton;
class QWidget;

namespace fl::ui {

class Controller;
class TimelineModel;
class WaveformView;
class TabPane;
class TransportBar;
class ProjectBar;
class SoundOverlay;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    TabPane* tabPane() const { return pane_; }
    TimelineModel* timelineModel() const { return timeline_; }  // smoke tests
    WaveformView* waveformView() const { return waveform_; }    // smoke tests
    QWidget* audioPane() const { return audioPane_; }            // smoke tests
    explicit MainWindow(Controller* controller, QWidget* parent = nullptr);
    void openFromCommandLine(const QString& path);
    void offerRecovery();
    // File > Import MIDI… (ask = false: the dialog's default choices, for the smoke test).
    void importMidi(QString path = {}, bool ask = true);

protected:
    void closeEvent(QCloseEvent*) override;
    // Shift+1 ... 9 (play from a flag) by the key's digit, whatever the keyboard layout makes of
    // it (Shift+2 is " on a Norwegian keyboard), when no shortcut took it.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    void buildActions();
    void buildMenus();
    void buildToolbar();  // the window's buttons, in the transport bar (no main toolbar)
    void buildDocks();  // the side panels (collapsible columns, not dock widgets)
    QMenu* createPopupMenu() override { return nullptr; }  // no "hide toolbar" right-click menu
    void updateTitle();
    void updateActions();
    void updateScrollBar();
    void rebuildRecentMenu();
    bool confirmDiscard();
    bool save();
    bool saveAs();
    void open();
    void openPath(const QString& path);
    void importAudio(bool reference = false);
    void record();
    void relinkAudio();
    void exportPdf();
    void exportMidi();
    void exportVideo();
    void about();
    void shortcuts();
    QString lastDir() const;
    void rememberDir(const QString& file);

    Controller* c_;
    TimelineModel* timeline_;
    WaveformView* waveform_;
    bool clipTarget() const;  // Ctrl+C / X / D go to the selected audio clip
    TabPane* pane_;
    TransportBar* transport_;
    ProjectBar* projectBar_;  // the song's settings, import, Analyze, undo and export (the top row)
    QToolButton* exportButton_ = nullptr;  // Export ▾ (PDF, MIDI) in the transport bar
    QScrollBar* hscroll_;
    QSplitter* split_;        // waveform (top) over the tab editor
    QWidget* audioPane_;
    QList<int> splitBeforeExpand_;
    bool splitDraggedOpen_ = false;
    // Expanded with no recording: the lanes are hidden (only the transport bar shows). They come
    // back when the editor is restored, audio arrives or a lane is armed for recording.
    bool lanesHidden_ = false;
    void showLanes();
    QLabel* busy_;
    QLabel* device_;
    QMenu* recentMenu_ = nullptr;
    bool followPlayhead_ = true;
    bool updatingScroll_ = false;

    QAction *legatoAct_ = nullptr;
    QAction *newAct_, *openAct_, *saveAct_, *saveAsAct_, *importAct_, *importMidiAct_, *recordAct_, *relinkAct_, *importRefAct_, *embedAct_, *exportPdfAct_, *exportMidiAct_, *exportVideoAct_;
    QAction *undoAct_, *redoAct_, *cutAct_, *copyAct_, *pasteAct_, *deleteAct_, *selectAllAct_, *splitAct_, *mergeAct_,
        *lockAct_, *duplicateAct_, *selectAlikeAct_ = nullptr, *highlightAlikeAct_ = nullptr;
    QAction *analyzeAct_, *analyzeLoopAct_, *cancelAct_;
    QAction *playAct_, *stopAct_, *loopAct_, *metronomeAct_, *modeActs_[4];
    QAction *zoomInAct_, *zoomOutAct_, *fitAct_, *followAct_;
    QAction* expandRollAct_ = nullptr;  // F7: the piano roll over the whole editor height
    QAction* panelAct_ = nullptr;     // the sound panel (an overlay from the right edge) in or out
    SoundOverlay* sound_ = nullptr;
};

}  // namespace fl::ui
