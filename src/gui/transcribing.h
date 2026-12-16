#pragma once
// The indicator while notes are transcribed (Description.md "Runde 21"): the part of the
// timeline being listened to gets a soft accent wash, filled further as the work goes on,
// with a light sweeping across it, and a small pill with a spinner and the percentage.
// Shared by the waveform, the tab and the piano roll; the page shows only the pill. With
// View > Animations off nothing moves (the wash and the pill stay).

#include <QPointF>
#include <QRectF>
#include <functional>

class QPainter;
class QWidget;

namespace fl::ui {

class Controller;
class TimelineModel;

// band: the analysed span in the view (full height); fraction 0 ... 1; phaseS: seconds since
// the analysis began (Controller::analysisPhaseS, 0 when animations are off).
void paintTranscribing(QPainter& p, const QRectF& band, double fraction, double phaseS);
// The pill, centred on `center` (callers put it over the visible part of the band, near
// its top). Returns the rectangle it took.
QRectF paintTranscribingPill(QPainter& p, QPointF center, double fraction, double phaseS);
// How wide the pill is (for repainting it).
QRectF transcribingPillRect(QPointF center);
// Where the pill goes: over the middle of what `view` shows of the band, near its top.
QPointF transcribingPillCenter(const QRectF& band, const QRectF& view);

// The views laid out along the song (waveform, tab, piano roll): the analysed span in
// `area` (its full height, clipped to it); empty when no analysis runs.
QRectF transcribingBand(const Controller& c, const TimelineModel& tl, const QRectF& area);
// The band (with the moving sweep only when `sweep`: a cheap view) and the pill.
void paintTranscribingIn(QPainter& p, const Controller& c, const TimelineModel& tl, const QRectF& area, bool sweep);
// Repaints for the indicator: the pill (and, with sweep, the band) 25 times a second, the
// band as the work goes on, the whole view when it begins and ends. area() is asked anew.
void followTranscribing(QWidget* w, const Controller* c, const TimelineModel* tl, std::function<QRectF()> area,
                        bool sweep);

}  // namespace fl::ui
