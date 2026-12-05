#pragma once
// Slim transport bar on top of the waveform: play/stop/loop, position and tempo, playback
// source (Original / Tab / Both / A-B), metronome, speed, a Mix popup (per-track volume
// with mute/solo, metronome volume) and the Sound window (guitar, tone and reverb).

#include <QFrame>
#include <string>

class QComboBox;
class QLabel;
class QToolButton;

namespace fl::ui {

class Controller;

class TransportBar : public QFrame {
    Q_OBJECT
public:
    explicit TransportBar(Controller* c, QWidget* parent = nullptr);

private:
    void refresh();
    void updatePosition(double s);
    QWidget* trackStrip(const QString& label, const std::string& track, const QString& tip);
    Controller* c_;
    QToolButton* play_;
    QToolButton* loop_;
    QToolButton* metronome_;
    QToolButton* sound_;
    QLabel* bars_;
    QLabel* time_;
    QLabel* tempo_;
    QToolButton* modes_[4];
    QComboBox* speed_;
    QLabel* hearing_;
    class SoundDialog* soundDialog_ = nullptr;
};

}  // namespace fl::ui
