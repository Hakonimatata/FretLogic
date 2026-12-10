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
class ColumnSplitter;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    TabPane* tabPane() const { return pane_; }
    TimelineModel* timelineModel() const { return timeline_; }  // smoke tests
    explicit MainWindow(Controller* controller, QWidget* parent = nullptr);
    void openFromCommandLine(const QString& path);
    void offerRecovery();
    // File > Import MIDI… (ask = false: the dialog's default choices, for the smoke test).
    void importMidi(QString path = {}, bool ask = true);

protected:
    void closeEvent(QCloseEvent*) override;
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
    void about();
    void shortcuts();
    QString lastDir() const;
    void rememberDir(const QString& file);

    Controller* c_;
    TimelineModel* timeline_;
    WaveformView* waveform_;
    TabPane* pane_;
    TransportBar* transport_;
    QToolButton* exportButton_ = nullptr;  // Export ▾ (PDF, MIDI) in the transport bar
    QScrollBar* hscroll_;
    QSplitter* split_;        // waveform (top) over the tab editor
    QWidget* audioPane_;
    QList<int> splitBeforeExpand_;
    bool splitDraggedOpen_ = false;
    QLabel* busy_;
    QLabel* device_;
    QMenu* recentMenu_ = nullptr;
    bool followPlayhead_ = true;
    bool updatingScroll_ = false;

    QAction *legatoAct_ = nullptr;
    QAction *newAct_, *openAct_, *saveAct_, *saveAsAct_, *importAct_, *importMidiAct_, *recordAct_, *relinkAct_, *importRefAct_, *embedAct_, *exportPdfAct_, *exportMidiAct_;
    QAction *undoAct_, *redoAct_, *cutAct_, *copyAct_, *pasteAct_, *deleteAct_, *selectAllAct_, *splitAct_, *mergeAct_,
        *lockAct_, *duplicateAct_;
    QAction *analyzeAct_, *analyzeLoopAct_, *cancelAct_;
    QAction *playAct_, *stopAct_, *loopAct_, *metronomeAct_, *modeActs_[4];
    QAction *zoomInAct_, *zoomOutAct_, *fitAct_, *followAct_;
    QAction* expandRollAct_ = nullptr;  // F7: the piano roll over the whole editor height
    QAction *leftPanelAct_ = nullptr, *rightPanelAct_ = nullptr;
    ColumnSplitter* columns_ = nullptr;  // left panel | editor | right panel
};

}  // namespace fl::ui
