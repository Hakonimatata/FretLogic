#pragma once
// Slim transport bar on top of the waveform: play/stop/loop, position and tempo, playback
// source (Original / Tab / Both / A-B), return to start, metronome and speed. Volumes and the
// guitar sound are in the right panel (SoundPanel).

#include <QFrame>
#include <string>

class QComboBox;
class QLabel;
class QTimer;
class QToolButton;

namespace fl::ui {

class Controller;

class TransportBar : public QFrame {
    Q_OBJECT
public:
    explicit TransportBar(Controller* c, QWidget* parent = nullptr);

signals:
    void importRequested();  // the Import button (the window owns the file dialog)

private:
    void refresh();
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
