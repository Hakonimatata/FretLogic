#pragma once
// Small, quiet GUI animations shared by the windows: a cross-fade when a view or the theme
// changes, a splitter gliding to new sizes, a section folding open or shut. All of them
// respect View > Animations (saved as ui/animations, on by default); off, every change is
// immediate.

#include <QEasingCurve>
#include <QList>

class QSplitter;
class QWidget;

namespace fl::ui::motion {

bool enabled();
void setEnabled(bool on);
// `ms` when animations are on, else 0 (callers skip the animation).
int duration(int ms);

// Lays a snapshot of `w` over it and fades the snapshot out, so whatever `w` shows next
// appears through it. Call just before changing `w` (switching a page, a theme).
void crossfade(QWidget* w, int ms = 170);
// Glides the splitter's sizes to `to`.
void animateSizes(QSplitter* s, const QList<int>& to, int ms = 220);
// Folds `w` open (show = true) or shut by animating its maximum height; hidden at the end
// when shutting.
void reveal(QWidget* w, bool show, int ms = 200);

}  // namespace fl::ui::motion
