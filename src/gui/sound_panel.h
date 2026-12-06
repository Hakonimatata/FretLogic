#pragma once
// Right-panel sections for listening while you work:
// - Mix: a channel strip each for the recording, the tab and the metronome: a fader with a
//   live level meter, the level in dB, mute and solo. Clicking a name (or Alt+1/2/3) focuses
//   that track: only it is heard, until the same key again (Controller::focusTrack).
// - Guitar sound: the guitar that plays the tab, a picture of one note it plays with the
//   current tone (EnvelopeView: drag the Attack, Sustain or Release zone, click to hear),
//   and knobs for the tone (tone, attack, body, sustain, release) and the feel (variation,
//   dynamics, detune, strum, timing).
// - Reverb: a small plug-in (ReverbModule) with a power switch, room presets, the decay
//   display and knobs.
// Changes are heard right away (the tab track is re-rendered shortly after the last change).

#include <QWidget>
#include <functional>
#include <string>
#include <vector>

#include "playback/sound.h"

class QComboBox;
class QFormLayout;
class QGridLayout;
class QLabel;
class QHBoxLayout;
class QSlider;
class QTimer;
class QPushButton;
class QToolButton;

namespace fl::ui {

class ChannelFader;
class Controller;
class EnvelopeView;
class Knob;
class PowerButton;
class ReverbView;

class SoundPanel : public QWidget {
    Q_OBJECT
public:
    explicit SoundPanel(Controller* c, QWidget* parent = nullptr);

private:
    struct Control {
        Knob* knob;
        std::function<double&(SoundSettings&)> field;
        // Knob position <-> setting (identity unless the knob works on another scale).
        std::function<double(double)> toKnob, fromKnob;
    };
    struct Strip {
        std::string track;
        ChannelFader* fader;
        QLabel* db;
        QPushButton* name;
        QToolButton* mute;
        QToolButton* solo;
    };
    void addTrack(QGridLayout* g, int row, const QString& label, const std::string& track, int role, const QString& key,
                  const QString& tip);
    void updateMeters();
    Knob* addKnob(QHBoxLayout* row, const QString& name, double lo, double hi,
                  std::function<double&(SoundSettings&)> field, std::function<QString(double)> format,
                  const QString& tip, std::function<double(double)> toKnob = {},
                  std::function<double(double)> fromKnob = {});
    void refresh(bool animate);
    void apply();
    void updatePresetBoxes(const SoundSettings& s);
    void updateEnvelopeLabels(const SoundSettings& s);
    void requestEnvelope();
    Controller* c_;
    std::vector<Strip> strips_;
    QTimer* meterTimer_;
    QComboBox* profile_;
    QComboBox* tonePreset_;
    QComboBox* reverbPreset_;
    PowerButton* power_;
    EnvelopeView* envelope_;
    ReverbView* reverbView_;
    Knob* attack_ = nullptr;
    Knob* sustain_ = nullptr;
    Knob* release_ = nullptr;
    std::vector<Control> controls_;
    std::vector<QWidget*> reverbParts_;  // dimmed while the reverb is off
    QTimer* envelopeDebounce_;
    SoundSettings rendered_;     // the settings of the note on display (or on its way)
    bool envelopePending_ = false;
    unsigned envelopeGen_ = 0;
    double lastMix_ = 0.18;      // Amount to restore when the reverb is switched back on
    bool updating_ = false;
    // Timeline lanes (channels) under the tracks, when there is more than one: volume,
    // mute and reference only per lane. Rebuilt when lanes come or go or are renamed.
    struct LaneStrip {
        int lane;
        QPushButton* name;
        ChannelFader* fader;
        QLabel* db;
        QToolButton* mute;
        QToolButton* ref;
    };
    void syncLanes();
    QWidget* lanesBox_;
    QGridLayout* lanesGrid_;
    std::vector<LaneStrip> laneStrips_;
    std::string lanesSig_;
    QTimer* laneGainTimer_;  // fader drags apply (and remix) at most every 120 ms
    int pendingLane_ = -1;
    double pendingGain_ = 1.0;
};

}  // namespace fl::ui
