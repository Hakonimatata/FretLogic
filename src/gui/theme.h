#pragma once
// Visual design tokens, the selectable colour themes and the application style sheet.

#include <QColor>
#include <QFont>
#include <QObject>
#include <QString>
#include <QStringList>

#include "gui/palette.h"

class QAbstractButton;
class QAction;
class QApplication;
class QWheelEvent;
class QWidget;

namespace fl::ui {

// The current theme, with the accent chosen for it.
const Palette& colors();
// Built-in themes in menu order.
QStringList themeNames();
// A built-in theme with its own accent (unknown names: the first theme).
const Palette& themePalette(const QString& name);
// The accent you chose for a theme (invalid: none, the theme's own) and the theme with it.
QColor savedAccent(const QString& themeName);
Palette themeWithAccent(const QString& name);
// Switches the current theme (unknown names fall back to the first) with the accent chosen
// for it, saves it as a preference and re-applies the style sheet, icons and repaints all windows.
void setTheme(QApplication& app, const QString& name);
// The current theme's accent (saved for that theme; invalid or the theme's own: back to it).
void setAccent(QApplication& app, const QColor& accent);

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
