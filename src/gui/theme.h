#pragma once
// Visual design tokens, the selectable colour themes and the application style sheet.

#include <QColor>
#include <QFont>
#include <QObject>
#include <QString>
#include <QStringList>

class QAbstractButton;
class QAction;
class QApplication;
class QWheelEvent;
class QWidget;

namespace fl::ui {

struct Palette {
    QString name = "Studio";
    bool dark = true;
    QColor window{0x15, 0x17, 0x1b};      // deepest background
    QColor panel{0x1b, 0x1e, 0x23};       // docks / side panels
    QColor surface{0x20, 0x24, 0x2a};     // editors / canvases
    QColor raised{0x29, 0x2e, 0x35};      // buttons, inputs
    QColor raisedHover{0x33, 0x39, 0x42};
    QColor border{0x2f, 0x34, 0x3c};
    QColor borderStrong{0x40, 0x47, 0x51};
    QColor borderHover{0x4d, 0x55, 0x60};
    QColor text{0xd9, 0xdd, 0xe3};
    QColor textMuted{0x8b, 0x94, 0xa1};
    QColor textFaint{0x5d, 0x65, 0x70};
    QColor accent{0xe8, 0xa3, 0x3d};      // playhead, selection, the fingering path
    QColor accentSoft{0xe8, 0xa3, 0x3d, 0x40};
    QColor accentHover{0xf0, 0xb2, 0x57};
    QColor accentPressed{0xd3, 0x92, 0x32};
    QColor onAccent{0x15, 0x17, 0x1b};    // text on an accent background
    QColor info{0x5b, 0xa8, 0xc9};        // loop range, locked notes
    QColor edited{0x7c, 0xc0, 0xdd};      // notes you entered or edited
    QColor playingBg{0x5a, 0x3f, 0x18};   // note under the playhead
    QColor waveform{0x6c, 0x8c, 0xb8};
    QColor waveformDim{0x54, 0x6c, 0x8f};
    QColor staffLine{0x4a, 0x51, 0x5c};
    QColor barLine{0x6a, 0x72, 0x7e};
    QColor beatLine{0x2c, 0x31, 0x38};
    QColor lowConfidence{0xd9, 0x6a, 0x4a};
    QColor midConfidence{0xd8, 0xb0, 0x5a};
    QColor success{0x6c, 0xb8, 0x7a};
    QColor record{0xe5, 0x48, 0x4d};      // the record button and recording clips
    QColor handleHover{0xff, 0xff, 0xff}; // slider handle under the mouse
    QColor backdrop{0x3a, 0x3e, 0x45};    // behind white paper pages
};

// The current theme.
const Palette& colors();
// Built-in themes in menu order; the first is the default.
QStringList themeNames();
const Palette& themePalette(const QString& name);
// Switches the current theme (unknown names fall back to the default), saves it as a
// preference and re-applies the style sheet, icons and repaints all windows.
void setTheme(QApplication& app, const QString& name);

void applyTheme(QApplication& app);  // loads the saved theme; also installs the wheel guard
void styleTitleBar(QWidget* w);  // the window's title bar in the theme's colours (Windows 11)
// Qt's popup effects (menus fold out, tooltips fade) on or off with View > Animations.
void applyMotionEffects();
// Combo boxes, spin boxes and sliders ignore the mouse wheel unless focused.
void installWheelGuard(QApplication& app);
// Call after handling an Alt+wheel: a synthetic mouse move, so releasing Alt does not put the
// menu bar into keyboard mode (QMenuBar forgets a pressed Alt on mouse events, not on wheels).
void endAltWheel(QWidget* w, const QWheelEvent* e);
QFont uiFont(double pointSize = 9.0, bool bold = false);
QFont tabFont(double pointSize = 9.5);  // fret numbers
// Colour of a detected note by confidence: green (sure) - amber - red (doubtful).
QColor confidenceColor(double confidence);
// The colour of a timeline lane (channel): its stripe in the waveform gutter and the faint
// tint of the notes analysed from it. Lane 0 (the recording) is the waveform colour.
QColor laneColor(int lane);
// `base` with a faint wash of the colour of the lane a note was analysed from (lane < 1: base).
QColor laneTint(const QColor& base, int lane, double amount = 0.35);

// Emits changed() after setTheme(), for widgets that cache colours in style sheets.
class ThemeNotifier : public QObject {
    Q_OBJECT
public:
    static ThemeNotifier& instance();
signals:
    void changed();
};

}  // namespace fl::ui
