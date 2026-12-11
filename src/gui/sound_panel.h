#pragma once
// Right-panel sections for listening while you work:
// - Mix: a channel strip each for the recording, the tab and the metronome: a fader with a
//   live level meter and the level in dB (no mute or solo: the transport bar's source buttons
//   do that). Clicking a name (or Alt+1/2/3) focuses that track: only it is heard, until the
//   same key again (Controller::focusTrack).
// - Guitar sound: the guitar that plays the tab, a picture of one note it plays with the
//   current sound under its amplitude envelope (AmpEnvelopeView: Serum-style points, curves and
//   values; click to hear), and knobs for the tone (tone, pick, body, ring) and the feel
//   (variation, dynamics, detune, strum, timing).
// - Effects: pedals with their own switches (the delay has four stereo modes), presets and
//   the user's saved effect chains. A row at the top picks or saves whole sound presets.
// - Reverb: a small plug-in (ReverbModule) with a power switch, room presets, the decay
//   display and knobs.
// Changes are heard right away (the tab track is re-rendered shortly after the last change).

#include <QWidget>
#include <functional>
#include <string>
#include <vector>

#include "playback/sound.h"
#include "project/sound_presets.h"

class QBoxLayout;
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
class AmpEnvelopeView;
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
    // Effects: a chip per pedal (lit when it is on; a click shows its controls), its power
    // switch, the preset box, and the delay's note-value sync.
    struct FxUnit {
        QToolButton* chip;
        PowerButton* power;
        std::function<bool&(SoundSettings&)> on;
    };
    std::vector<FxUnit> fx_;
    QComboBox* effectPreset_ = nullptr;
    // The user's presets (project/sound_presets.h): whole sounds in the row at the top, effect
    // chains after the built-in effect presets; cached, rebuilt when one is saved or deleted.
    QComboBox* soundPreset_ = nullptr;
    std::vector<UserPreset> userSounds_, userEffects_;
    void rebuildUserPresets();
    // Save and delete buttons for your own presets, after the preset box in `row`.
    void addPresetButtons(QBoxLayout* row, PresetKind kind);
    void updatePresetButtons();
    QString selectedUserPreset(PresetKind kind) const;  // the user preset in the box, or empty
    QToolButton *saveSound_ = nullptr, *deleteSound_ = nullptr, *saveFx_ = nullptr, *deleteFx_ = nullptr;
    QComboBox* delaySync_ = nullptr;
    QComboBox* delayMode_ = nullptr;
    Knob* delayOffset_ = nullptr;
    Knob* delayTime_ = nullptr;
    void refreshEffects(const SoundSettings& s);
    PowerButton* power_;
    AmpEnvelopeView* envelope_;
    ReverbView* reverbView_;
    Knob* attack_ = nullptr;
    Knob* sustain_ = nullptr;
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
