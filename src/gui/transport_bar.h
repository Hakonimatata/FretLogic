#pragma once
// Slim transport bar on top of the waveform: play/stop/loop, position and tempo, playback
// source (Original / Tab / Both / A-B), return to start, metronome and speed. Volumes and the
// guitar sound are in the right panel (SoundPanel). It also holds the window's own buttons (panels,
// follow playhead, undo, redo, export): there is no separate main toolbar.

#include <QFrame>
#include <QList>
#include <string>

class QAction;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QTimer;
class QToolButton;

namespace fl::ui {

class Controller;

class TransportBar : public QFrame {
    Q_OBJECT
public:
    explicit TransportBar(Controller* c, QWidget* parent = nullptr);
    // The window has no toolbar of its own: its few buttons live in this bar. The panel
    // buttons go at the ends (next to the panel they slide), `playback` after the return
    // button, and `trailing` at the right end, before the right panel button.
    void addWindowButtons(QAction* leftPanel, QAction* rightPanel, const QList<QAction*>& playback,
                          const QList<QWidget*>& trailing);

signals:
    void importRequested();  // the Import button (the window owns the file dialog)

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    // Compact when the row does not fit: the text buttons (Analyze, Export) show only their
    // icon and the clock time hides (the bar.beat position stays). Back when there is room.
    void updateCompact();
    void makeCompactable(QToolButton* b);
    QList<QToolButton*> compactables_;
    bool compact_ = false;
    void refresh();
    QHBoxLayout* layout_;
    void updatePosition(double s);
    void updateLoading();  // the loading ring on the play button
    void refreshRecord();  // the record button: lit while recording, its tooltip says where
    QToolButton* record_ = nullptr;
    QTimer* spin_ = nullptr;
    int spinAngle_ = 0;
    bool showingSpinner_ = false;
    Controller* c_;
    QToolButton* play_;
    QToolButton* loop_;
    QToolButton* metronome_;
    QToolButton* return_;
    QLabel* bars_;
    QLabel* time_;
    QLabel* tempo_;
    QToolButton* modes_[4];
    QComboBox* speed_;
    QToolButton* split_;
    QToolButton* analyze_;
};

}  // namespace fl::ui
