#pragma once
// Pictures of the sound for the right panel's Guitar sound and Reverb sections.
//
// AmpEnvelopeView: the Serum-style amplitude envelope over one real note (see the class).
//
// ReverbView draws the reverb's response to a click: the dry click, the pre-delay gap,
// the tail on a dB scale (its height follows Amount), how fast the highs die (Damping) and
// the decay time; two circles in the corner show the stereo width.
//
// PluginModule is the faceplate around a group of the side panel (Mix, Guitar sound,
// Reverb): a small plug-in with screws and a brushed face, a slightly different grey per group so each is
// known at a glance. ReverbModule is the reverb's (a power switch and a preset display).

#include <QAbstractButton>
#include <QPointF>
#include <array>
#include <QFrame>
#include <QWidget>
#include <vector>

#include "playback/sound.h"

class QBoxLayout;
class QHBoxLayout;
class QVariantAnimation;

namespace fl::ui {

// AmpEnvelopeView: the amplitude envelope (ToneSettings::env*) drawn and dragged like Serum's,
// over one real note played by the chosen guitar with the current sound (held to the note-off
// line, then released). Points: the attack peak (drag: A), the end of the hold (H), the end of
// the decay (D across, S up and down) and the end of the release (R: the string's damping,
// ToneSettings::release). The round handles halfway along the attack and the decay bend those
// curves. Under the picture the five values, each dragged up or down; double-click a point or
// a value for its default. A click elsewhere plays the note.
class AmpEnvelopeView : public QWidget {
    Q_OBJECT
public:
    enum Part { None = -1, A = 0, H = 1, D = 2, S = 3, R = 4, AttackCurve = 5, DecayCurve = 6 };
    explicit AmpEnvelopeView(QWidget* parent = nullptr);
    void setTone(const ToneSettings& t);  // the env* fields and release; repaints
    const ToneSettings& tone() const { return tone_; }
    // How long the preview note should be held for these settings (to the end of the decay
    // and a little more), and the note itself (mono from the onset, held for `heldS`).
    static double heldFor(const ToneSettings& t);
    void setNote(std::vector<float> mono, int rate, double heldS, double releaseAtRender);
    bool hasNote() const { return !mono_.empty(); }
    const std::vector<float>& note() const { return mono_; }
    int rate() const { return rate_; }
    QPointF pointPos(Part part) const;  // where a point is drawn (smoke tests)
    QRectF valueRect(Part part) const;  // its value box under the picture
    QSize sizeHint() const override { return {240, 92}; }
    QSize minimumSizeHint() const override { return {180, 92}; }

signals:
    void edited(const ToneSettings& t);  // while dragging
    void auditionRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override { rebuildColumns(); }
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QRectF plotRect() const;
    double spanS() const;              // seconds across the picture (fitted; frozen while dragging)
    double xFor(double t) const;
    double yFor(double level) const;   // linear amplitude 0 ... 1
    double releaseS() const;           // the release shown: measured on the note, scaled by R
    Part partAt(QPointF pos) const;
    QString valueText(Part part) const;
    double position(Part part) const;  // 0 ... 1 along the part's range (for the value boxes)
    void setPosition(Part part, double pos);
    void resetPart(Part part);
    ToneSettings tone_;
    std::vector<float> mono_;
    std::vector<float> columns_;       // peak per pixel column, 0 ... 1
    int rate_ = 44100;
    double noteHeldS_ = 0.0;
    double measuredReleaseS_ = 0.4;    // note off to -40 dB on the rendered note
    double releaseAtRender_ = 1.0;
    double frozenSpan_ = 0.0;          // > 0 while dragging
    Part hover_ = None, drag_ = None;
    bool dragValue_ = false;           // dragging a value box (else a point in the picture)
    QPointF press_, last_;
    bool moved_ = false;
    void rebuildColumns();
};

class ReverbView : public QWidget {
    Q_OBJECT
public:
    explicit ReverbView(QWidget* parent = nullptr);
    void setSettings(const ReverbSettings& r);
    double decayS() const { return decayS_; }
    QSize sizeHint() const override { return {240, 66}; }
    QSize minimumSizeHint() const override { return {150, 66}; }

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

class PluginModule : public QFrame {
    Q_OBJECT
public:
    enum class Kind { Mix, Guitar, Effects, Reverb };
    explicit PluginModule(Kind kind, QWidget* parent = nullptr);
    Kind kind() const { return kind_; }
    // How much lighter (> 0) or darker (< 0) the module's faceplate is than the panel's: each group
    // gets its own neutral shade, so they are told apart without colours.
    static double shade(Kind k);
    // The module's header: its title over a small subtitle, then `lead` widgets
    // before the title (a power switch) if any. Returns the row: add controls at its right.
    static QHBoxLayout* addHeader(QBoxLayout* into, const QString& title, const QString& sub,
                                  QWidget* lead = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    Kind kind_;
};

class ReverbModule : public PluginModule {
    Q_OBJECT
public:
    explicit ReverbModule(QWidget* parent = nullptr) : PluginModule(Kind::Reverb, parent) {}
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
