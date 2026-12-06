#pragma once
// Pictures of the sound for the right panel's Guitar sound and Reverb sections.
//
// EnvelopeView draws one real note played by the chosen guitar with the current tone (a
// held A3, then released): the waveform on a time axis in three zones, Attack (the first
// 100 ms, stretched so the pluck is visible), Sustain (while the note is held) and Release
// (after the note ends), on a dB scale (0 dB = the loudest moment, down to kFloorDb). A clean
// line traced over it shows the envelope: onset, attack peak, the held level, note off and
// the end of the release. Dragging inside a zone turns that zone's knob; a click plays the note.
//
// ReverbView draws the reverb's response to a click: the dry click, the pre-delay gap,
// the tail on a dB scale (its height follows Amount), how fast the highs die (Damping) and
// the decay time; two circles in the corner show the stereo width.
//
// ReverbModule is the faceplate around the reverb controls: a small plug-in with screws,
// a power switch and a preset display.

#include <QAbstractButton>
#include <QPointF>
#include <array>
#include <QFrame>
#include <QWidget>
#include <vector>

#include "playback/sound.h"

class QVariantAnimation;

namespace fl::ui {

class EnvelopeView : public QWidget {
    Q_OBJECT
public:
    enum Zone { None = -1, Attack = 0, Sustain = 1, Release = 2 };
    static constexpr double kAttackS = 0.10;   // width of the Attack zone in seconds
    static constexpr double kHeldS = 1.6;      // how long the preview note is held
    static constexpr double kReleaseS = 1.2;   // shown after the note ends
    static constexpr double kFloorDb = -48.0;  // bottom of the level scale (0 dB = the loudest moment)

    explicit EnvelopeView(QWidget* parent = nullptr);
    // A newly rendered note (mono, from the onset); the picture morphs to it.
    void setNote(std::vector<float> mono, int rate);
    void setZoneValues(const QString& attack, const QString& sustain, const QString& release);
    bool hasNote() const { return !mono_.empty(); }
    const std::vector<float>& note() const { return mono_; }
    int rate() const { return rate_; }
    QSize sizeHint() const override { return {240, 92}; }
    QSize minimumSizeHint() const override { return {150, 92}; }

signals:
    void zoneDragged(int zone, double fraction);  // fraction of the knob's range
    void auditionRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QRectF plotRect() const;
    double xForTime(double t) const;
    Zone zoneAt(double x) const;
    std::vector<float> columns(int n) const;  // peak per pixel column, 0 ... 1 (dB scale, see kFloorDb)
    // The clean envelope line drawn over the note: onset, attack peak, end of the attack zone,
    // note off, end of the release. x = seconds, y = level 0 ... 1 on the same dB scale.
    std::array<QPointF, 5> fitLine() const;
    std::array<QPointF, 5> line_{}, lineFrom_{};
    bool hasLine_ = false;
    void rebuild(bool animate);
    std::vector<float> mono_;
    int rate_ = 44100;
    std::vector<float> from_, to_;  // morph between column sets
    double morph_ = 1.0;
    QVariantAnimation* anim_ = nullptr;
    QString values_[3];
    Zone hover_ = None;
    Zone drag_ = None;
    QPoint press_, last_;
    bool moved_ = false;
};

class ReverbView : public QWidget {
    Q_OBJECT
public:
    explicit ReverbView(QWidget* parent = nullptr);
    void setSettings(const ReverbSettings& r);
    double decayS() const { return decayS_; }
    QSize sizeHint() const override { return {240, 84}; }
    QSize minimumSizeHint() const override { return {150, 84}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void compute();
    ReverbSettings r_;
    bool first_ = true;
    double decayS_ = 0.0;
    double dryDb_ = 0.0;
    // Envelopes in dB, one value per 10 ms from 0 to kSpanS.
    std::vector<float> full_, highs_, fromFull_, fromHighs_;
    double morph_ = 1.0;
    double width_ = 0.9, fromWidth_ = 0.9;
    QVariantAnimation* anim_ = nullptr;
};

// The reverb's on/off switch: a lit LED on a small round button.
class PowerButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit PowerButton(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {22, 22}; }

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    bool hover_ = false;
};

class ReverbModule : public QFrame {
    Q_OBJECT
public:
    explicit ReverbModule(QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;
};

// A mixer channel's fader with its level meter in the groove (Mix section). The position
// follows a square law (gain = 1.25 * pos^2: 0 dB sits at 89 %), the meter uses the same
// scale, so a peak at the cap means the track plays at full scale.
// Drag or click to set, double-click: 0 dB, arrows and wheel when it has focus (Shift: fine).
class ChannelFader : public QWidget {
    Q_OBJECT
public:
    static constexpr double kMaxGain = 1.25;
    explicit ChannelFader(QWidget* parent = nullptr);
    void setGain(double gain);  // no signal
    double gain() const { return gain_; }
    enum class Role { Recording, Tab, Metronome };  // the meter colour, taken from the theme
    void setRole(Role r);
    void setLane(int lane) { lane_ = lane; update(); }  // a timeline lane: its colour (theme laneColor)
    // A new meter reading (peak since the last one); the bar falls back smoothly.
    void pushLevel(float peak);
    bool metering() const { return level_ > 1e-4 || hold_ > 1e-4; }
    void setAudible(bool on);  // dims the meter colour while muted / not heard
    QSize sizeHint() const override { return {150, 22}; }
    QSize minimumSizeHint() const override { return {70, 22}; }
    static double posForGain(double g);
    static double gainForPos(double p);

signals:
    void gainChanged(double gain);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QRectF groove() const;
    double posAtX(double x) const;
    void setPos(double pos);
    double gain_ = 1.0;
    double level_ = 0.0, hold_ = 0.0;  // meter (position units 0 ... 1) and its peak hold
    int holdFrames_ = 0;
    Role role_ = Role::Tab;
    int lane_ = -1;
    QColor color() const;
    bool audible_ = true, hover_ = false, dragging_ = false;
    double grabOffset_ = 0.0;
};

}  // namespace fl::ui
