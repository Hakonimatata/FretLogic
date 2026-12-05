#pragma once
// Vector icons drawn with QPainter (no third-party icon fonts, crisp at any DPI).

#include <QIcon>
#include <QImage>
#include <QString>

class QAbstractButton;
class QAction;

namespace fl::ui {

// Names: new, open, save, import, record, analyze, undo, redo, pdf, midi, play, pause, stop,
// loop, metronome, zoom-in, zoom-out, fit, follow, lock, cancel, scissors, layers, mute
QIcon icon(const QString& name);
// Set a themed icon and remember its name, so refreshIcons() can redraw it after a theme change.
void setIcon(QAction* action, const QString& name);
void setIcon(QAbstractButton* button, const QString& name);
// Redraws every icon set with setIcon() in the current theme's colours.
void refreshIcons();

// The FretLogic logo: a fretboard with an amber fingering path.
QImage appIconImage(int size);
QIcon appIcon();

}  // namespace fl::ui
