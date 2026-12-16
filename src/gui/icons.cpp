#include "gui/icons.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QWidget>
#include <cmath>

#include "gui/theme.h"

namespace fl::ui {

namespace {

void drawGlyph(QPainter& p, const QString& name, double s, const QColor& fg) {
    // Coordinates in a 24x24 design grid.
    p.scale(s / 24.0, s / 24.0);
    QPen pen(fg, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const QColor accent = colors().accent;
    if (name == "play") {
        p.setBrush(fg);
        p.drawPolygon(QPolygonF({{8, 5}, {19, 12}, {8, 19}}));
    } else if (name == "pause") {
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(6.5, 5, 4, 14), 1, 1);
        p.drawRoundedRect(QRectF(13.5, 5, 4, 14), 1, 1);
    } else if (name == "stop") {
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(6.5, 6.5, 11, 11), 1.5, 1.5);
    } else if (name == "loop") {
        QPainterPath path;
        path.moveTo(5, 13);
        path.lineTo(5, 10);
        path.quadTo(5, 7, 8, 7);
        path.lineTo(18, 7);
        path.moveTo(19, 11);
        path.lineTo(19, 14);
        path.quadTo(19, 17, 16, 17);
        path.lineTo(6, 17);
        p.drawPath(path);
        p.drawPolyline(QPolygonF({{15, 4}, {18, 7}, {15, 10}}));
        p.drawPolyline(QPolygonF({{9, 14}, {6, 17}, {9, 20}}));
    } else if (name == "metronome") {
        p.drawPolygon(QPolygonF({{9, 4}, {15, 4}, {19, 20}, {5, 20}}));
        p.drawLine(QPointF(12, 16), QPointF(17, 7));
        p.drawLine(QPointF(7, 16), QPointF(17, 16));
    } else if (name == "new") {
        p.drawPolyline(QPolygonF({{14, 3.5}, {6, 3.5}, {6, 20.5}, {18, 20.5}, {18, 7.5}, {14, 3.5}, {14, 7.5}, {18, 7.5}}));
        p.drawLine(QPointF(12, 11), QPointF(12, 17));
        p.drawLine(QPointF(9, 14), QPointF(15, 14));
    } else if (name == "open") {
        p.drawPolyline(QPolygonF({{3.5, 18}, {3.5, 5.5}, {9, 5.5}, {11, 7.5}, {18.5, 7.5}, {18.5, 10}}));
        p.drawPolygon(QPolygonF({{3.5, 18.5}, {6.5, 10.5}, {21, 10.5}, {18, 18.5}}));
    } else if (name == "save") {
        p.drawRoundedRect(QRectF(4, 4, 16, 16), 2, 2);
        p.drawRect(QRectF(8, 4, 8, 5));
        p.drawRect(QRectF(7, 13, 10, 7));
    } else if (name == "import") {
        p.drawLine(QPointF(12, 3.5), QPointF(12, 14));
        p.drawPolyline(QPolygonF({{8, 10}, {12, 14}, {16, 10}}));
        p.drawPolyline(QPolygonF({{4, 14}, {4, 20}, {20, 20}, {20, 14}}));
    } else if (name == "analyze") {
        // A pick with a sound wave in it: the guitar is listened to (no sparkle).
        QPainterPath pick;
        pick.moveTo(12, 21);
        pick.cubicTo(8, 16.5, 4.5, 12, 4.5, 8);
        pick.cubicTo(4.5, 4.8, 7.8, 3.2, 12, 3.2);
        pick.cubicTo(16.2, 3.2, 19.5, 4.8, 19.5, 8);
        pick.cubicTo(19.5, 12, 16, 16.5, 12, 21);
        pick.closeSubpath();
        p.drawPath(pick);
        p.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({{7.3, 9.4}, {9, 7.1}, {10.8, 11.8}, {12.7, 6.4}, {14.5, 10.6}, {15.9, 9}, {17, 9.4}}));
    } else if (name == "undo" || name == "redo") {
        if (name == "redo") {
            p.translate(24, 0);
            p.scale(-1, 1);
        }
        QPainterPath path;
        path.moveTo(5, 10);
        path.lineTo(15, 10);
        path.cubicTo(22, 10, 22, 19, 15, 19);
        path.lineTo(10, 19);
        p.drawPath(path);
        p.drawPolyline(QPolygonF({{9, 6}, {5, 10}, {9, 14}}));
    } else if (name == "pdf" || name == "midi") {
        p.drawPolyline(QPolygonF({{14, 3.5}, {6, 3.5}, {6, 20.5}, {18, 20.5}, {18, 7.5}, {14, 3.5}, {14, 7.5}, {18, 7.5}}));
        if (name == "pdf") {
            for (int i = 0; i < 3; ++i) p.drawLine(QPointF(8.5, 11 + i * 2.5), QPointF(15.5, 11 + i * 2.5));
        } else {
            p.setBrush(fg);
            p.drawEllipse(QPointF(10, 16), 1.6, 1.3);
            p.drawEllipse(QPointF(14.5, 15), 1.6, 1.3);
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(QPolygonF({{11.5, 16}, {11.5, 10}, {16, 9}, {16, 15}}));
        }
    } else if (name == "video") {
        // A film camera: the body and the lens cone, a play triangle on the body.
        p.drawRoundedRect(QRectF(3.5, 7, 12.5, 10), 2, 2);
        p.drawPolygon(QPolygonF({{16, 10.5}, {20.5, 8}, {20.5, 16}, {16, 13.5}}));
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF({{8, 9.6}, {12.5, 12}, {8, 14.4}}));
    } else if (name == "zoom-in" || name == "zoom-out") {
        p.drawEllipse(QPointF(10.5, 10.5), 6, 6);
        p.drawLine(QPointF(15, 15), QPointF(20, 20));
        p.drawLine(QPointF(7.5, 10.5), QPointF(13.5, 10.5));
        if (name == "zoom-in") p.drawLine(QPointF(10.5, 7.5), QPointF(10.5, 13.5));
    } else if (name == "rows-taller" || name == "rows-shorter") {
        // Piano-roll key height: two key rows, arrows pushing them apart or together.
        p.drawLine(QPointF(4, 9.5), QPointF(14, 9.5));
        p.drawLine(QPointF(4, 14.5), QPointF(14, 14.5));
        if (name == "rows-taller") {
            p.drawLine(QPointF(18.5, 4), QPointF(18.5, 20));
            p.drawPolyline(QPolygonF({{16, 6.5}, {18.5, 4}, {21, 6.5}}));
            p.drawPolyline(QPolygonF({{16, 17.5}, {18.5, 20}, {21, 17.5}}));
        } else {
            p.drawLine(QPointF(18.5, 3.5), QPointF(18.5, 9));
            p.drawLine(QPointF(18.5, 15), QPointF(18.5, 20.5));
            p.drawPolyline(QPolygonF({{16, 6.5}, {18.5, 9}, {21, 6.5}}));
            p.drawPolyline(QPolygonF({{16, 17.5}, {18.5, 15}, {21, 17.5}}));
        }
    } else if (name == "velocity") {
        // Velocity lane: stems with round heads at different heights (FL Studio's event editor).
        const double xs[] = {5, 10, 15, 20}, ys[] = {12, 6, 15, 9};
        p.drawLine(QPointF(3, 20.5), QPointF(22, 20.5));
        for (int i = 0; i < 4; ++i) {
            p.drawLine(QPointF(xs[i], 20.5), QPointF(xs[i], ys[i]));
            p.setBrush(fg);
            p.drawEllipse(QPointF(xs[i], ys[i]), 1.8, 1.8);
            p.setBrush(Qt::NoBrush);
        }
    } else if (name == "return") {
        // Return to start on stop: an arrow curving back to a start line.
        p.drawLine(QPointF(5, 5), QPointF(5, 19));
        QPainterPath arc;
        arc.moveTo(19, 16);
        arc.cubicTo(19, 7, 12, 6.5, 9.5, 10.5);
        p.drawPath(arc);
        p.drawPolyline(QPolygonF({{9, 6.5}, {9.2, 10.8}, {13.2, 11.2}}));
    } else if (name == "panel-left" || name == "panel-right") {
        p.drawRoundedRect(QRectF(3.5, 5, 17, 14), 2, 2);
        const double x = name == "panel-left" ? 9 : 15;
        p.drawLine(QPointF(x, 5), QPointF(x, 19));
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        p.drawRect(name == "panel-left" ? QRectF(3.5, 5, 5.5, 14) : QRectF(15, 5, 5.5, 14));
    } else if (name == "expand") {
        // Maximise the editor: corners pushed outwards.
        p.drawPolyline(QPolygonF({{4, 9}, {4, 4}, {9, 4}}));
        p.drawPolyline(QPolygonF({{15, 4}, {20, 4}, {20, 9}}));
        p.drawPolyline(QPolygonF({{20, 15}, {20, 20}, {15, 20}}));
        p.drawPolyline(QPolygonF({{9, 20}, {4, 20}, {4, 15}}));
        p.drawLine(QPointF(12, 7.5), QPointF(12, 16.5));
        p.drawPolyline(QPolygonF({{9.5, 10}, {12, 7.5}, {14.5, 10}}));
    } else if (name == "fit") {
        p.drawPolyline(QPolygonF({{4, 9}, {4, 4}, {9, 4}}));
        p.drawPolyline(QPolygonF({{15, 4}, {20, 4}, {20, 9}}));
        p.drawPolyline(QPolygonF({{20, 15}, {20, 20}, {15, 20}}));
        p.drawPolyline(QPolygonF({{9, 20}, {4, 20}, {4, 15}}));
    } else if (name == "follow") {
        // Follow the playhead: the playhead with its cap, an arrow pulling the view along.
        p.drawLine(QPointF(13, 14), QPointF(20, 14));
        p.drawPolyline(QPolygonF({{17, 11}, {20, 14}, {17, 17}}));
        p.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(9, 7), QPointF(9, 21));
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawPolygon(QPolygonF({{5.8, 3.2}, {12.2, 3.2}, {9, 7.6}}));
        p.setBrush(Qt::NoBrush);
    } else if (name == "lock") {
        p.drawRoundedRect(QRectF(5.5, 11, 13, 9), 1.5, 1.5);
        QPainterPath arc;
        arc.moveTo(8.5, 11);
        arc.lineTo(8.5, 8);
        arc.arcTo(QRectF(8.5, 4.5, 7, 7), 180, -180);
        arc.lineTo(15.5, 11);
        p.drawPath(arc);
    } else if (name == "cancel") {
        p.drawEllipse(QPointF(12, 12), 8, 8);
        p.drawLine(QPointF(9, 9), QPointF(15, 15));
        p.drawLine(QPointF(15, 9), QPointF(9, 15));
    } else if (name == "chevron-right") {
        p.drawPolyline(QPolygonF({{10, 7}, {15, 12}, {10, 17}}));
    } else if (name == "chevron-down") {
        p.drawPolyline(QPolygonF({{7, 10}, {12, 15}, {17, 10}}));
    } else if (name == "page") {  // A4 sheet with staff lines
        p.drawPolyline(QPolygonF({{15, 3.5}, {6, 3.5}, {6, 20.5}, {18, 20.5}, {18, 6.5}, {15, 3.5}, {15, 6.5}, {18, 6.5}}));
        QPen thin(fg, 1.1);
        p.setPen(thin);
        for (double y : {10.0, 12.5, 15.0, 17.5}) p.drawLine(QPointF(8.5, y), QPointF(15.5, y));
    } else if (name == "timeline") {  // horizontal strip with notes
        p.drawRoundedRect(QRectF(3, 7, 18, 10), 1.5, 1.5);
        QPen thin(fg, 1.1);
        p.setPen(thin);
        for (double y : {10.3, 13.7}) p.drawLine(QPointF(3, y), QPointF(21, y));
        p.setPen(QPen(accent, 1.7));
        p.drawLine(QPointF(14, 4.5), QPointF(14, 19.5));
    } else if (name == "pianoroll") {  // keys on the left, note bars on rows
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 1.5, 1.5);
        p.setPen(QPen(fg, 1.1));
        p.drawLine(QPointF(8, 4), QPointF(8, 20));
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        p.drawRect(QRectF(3, 7, 3.5, 2));
        p.drawRect(QRectF(3, 13, 3.5, 2));
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(10, 6.5, 6, 3), 1, 1);
        p.drawRoundedRect(QRectF(13, 11, 6, 3), 1, 1);
        p.drawRoundedRect(QRectF(10, 15.5, 4, 3), 1, 1);
    } else if (name == "paper") {  // light page (sun-like page corner)
        p.setBrush(fg);
        p.drawPolygon(QPolygonF({{6, 3.5}, {15, 3.5}, {18, 6.5}, {18, 20.5}, {6, 20.5}}));
    } else if (name == "hammer" || name == "pull" || name == "harmonic-text") {
        QFont f("Segoe UI");
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(0, 7, 24, 16), Qt::AlignCenter, name == "hammer" ? "H" : name == "pull" ? "P" : "<>");
        QPainterPath arc;
        arc.moveTo(5, 8);
        arc.quadTo(12, 1.5, 19, 8);
        p.drawPath(arc);
    } else if (name == "slide") {
        p.drawLine(QPointF(6, 18), QPointF(18, 6));
        QFont f("Segoe UI");
        f.setPixelSize(8);
        p.setFont(f);
        p.drawText(QRectF(1, 1, 10, 10), Qt::AlignCenter, "5");
        p.drawText(QRectF(13, 13, 10, 10), Qt::AlignCenter, "7");
    } else if (name == "bend") {
        QPainterPath path;
        path.moveTo(5, 20);
        path.quadTo(16, 20, 16, 6);
        p.drawPath(path);
        p.drawPolyline(QPolygonF({{12.5, 9}, {16, 5}, {19.5, 9}}));
    } else if (name == "harmonic") {
        p.drawPolygon(QPolygonF({{12, 4}, {20, 12}, {12, 20}, {4, 12}}));
    } else if (name == "letring") {
        // Let ring: a note with a dashed tail that stops (no text: it is unreadable at 16 px).
        p.save();
        p.translate(6, 15);
        p.rotate(-20);
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        p.drawEllipse(QPointF(0, 0), 2.8, 2.1);
        p.restore();
        QPen dash(fg, 1.7, Qt::CustomDashLine, Qt::FlatCap);
        dash.setDashPattern({2.2 / 1.7, 2.2 / 1.7});
        p.setPen(dash);
        p.drawLine(QPointF(10, 15), QPointF(19, 15));
        p.setPen(pen);
        p.drawLine(QPointF(20.5, 11), QPointF(20.5, 19));
        QPainterPath ring;
        ring.moveTo(4, 9.3);
        ring.quadTo(6, 7.1, 8, 9.3);
        p.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(ring);
    } else if (name == "legato") {
        // Quick legato: three piano-roll notes, each reaching the start of the next.
        p.drawRoundedRect(QRectF(3, 15, 6, 4), 1, 1);
        p.drawRoundedRect(QRectF(9, 10, 6, 4), 1, 1);
        p.drawRoundedRect(QRectF(15, 5, 6, 4), 1, 1);
        p.drawLine(QPointF(9, 13), QPointF(9, 19));
        p.drawLine(QPointF(15, 8), QPointF(15, 14));
    } else if (name == "alike") {
        // Select Alike: two bars with the same notes at the same places.
        p.drawRoundedRect(QRectF(2.5, 5, 8.5, 14), 1.5, 1.5);
        p.drawRoundedRect(QRectF(13, 5, 8.5, 14), 1.5, 1.5);
        p.setPen(QPen(fg, 1.0));
        for (double x : {2.5, 13.0})
            for (double y : {10.0, 14.0}) p.drawLine(QPointF(x, y), QPointF(x + 8.5, y));
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        for (const QPointF& c : {QPointF(5.6, 10), QPointF(8.2, 14), QPointF(16.1, 10), QPointF(18.7, 14)})
            p.drawEllipse(c, 1.8, 1.8);
        p.setBrush(Qt::NoBrush);
    } else if (name == "warp") {
        // Warp: an elastic between two pins, squeezed left of the marker and stretched right.
        p.drawLine(QPointF(3.5, 6), QPointF(3.5, 19));
        p.drawLine(QPointF(20.5, 6), QPointF(20.5, 19));
        p.drawPolyline(QPolygonF({{3.5, 13}, {4.6, 11}, {5.7, 15}, {6.8, 11}, {7.9, 15}, {9, 13}}));
        p.drawPolyline(QPolygonF({{9, 13}, {11.9, 11}, {14.8, 15}, {17.7, 11}, {20.5, 13}}));
        p.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(9, 7.5), QPointF(9, 19));
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawPolygon(QPolygonF({{6.5, 3.8}, {11.5, 3.8}, {9, 7.5}}));
        p.setBrush(Qt::NoBrush);
    } else if (name == "compact") {
        // Compact: repeat signs around a short staff (|: :|).
        for (double y : {7.0, 12.0, 17.0}) p.drawLine(QPointF(8.5, y), QPointF(15.5, y));
        p.drawLine(QPointF(3.5, 5), QPointF(3.5, 19));
        p.drawLine(QPointF(20.5, 5), QPointF(20.5, 19));
        p.setBrush(fg);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(2.6, 5, 1.8, 14));
        p.drawRect(QRectF(19.6, 5, 1.8, 14));
        for (double y : {9.5, 14.5}) {
            p.drawEllipse(QPointF(6.6, y), 1.1, 1.1);
            p.drawEllipse(QPointF(17.4, y), 1.1, 1.1);
        }
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
    } else if (name == "delete") {
        p.drawLine(QPointF(5, 7), QPointF(19, 7));
        p.drawPolyline(QPolygonF({{7, 7}, {8, 20}, {16, 20}, {17, 7}}));
        p.drawPolyline(QPolygonF({{9.5, 7}, {9.5, 4}, {14.5, 4}, {14.5, 7}}));
    } else if (name == "chord") {  // add note above: stacked numbers
        QFont f("Segoe UI");
        f.setPixelSize(9);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(4, 2, 16, 10), Qt::AlignCenter, "3");
        p.drawText(QRectF(4, 12, 16, 10), Qt::AlignCenter, "2");
    } else if (name == "record") {
        // A red dot with a soft highlight and a thin halo; fg only decides disabled vs. live.
        const bool live = fg != colors().textFaint;
        const QColor red = live ? colors().record : fg;
        QColor halo = red;
        halo.setAlpha(live ? 80 : 60);
        p.setPen(QPen(halo, 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(12, 12), 8.6, 8.6);
        QRadialGradient g(QPointF(10.2, 9.8), 8.5);
        g.setColorAt(0, live ? red.lighter(135) : red);
        g.setColorAt(1, live ? red.darker(112) : red);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(QPointF(12, 12), 6.2, 6.2);
    } else if (name == "scissors") {
        p.drawEllipse(QPointF(7, 17), 2.6, 2.6);
        p.drawEllipse(QPointF(17, 17), 2.6, 2.6);
        p.drawLine(QPointF(8.8, 15.1), QPointF(16.5, 4));
        p.drawLine(QPointF(15.2, 15.1), QPointF(7.5, 4));
    } else if (name == "layers") {
        // Clips on lanes (a DAW playlist), the middle one in the accent.
        p.drawRoundedRect(QRectF(3, 3.8, 11, 4.4), 1.2, 1.2);
        p.drawRoundedRect(QRectF(5, 15.8, 9, 4.4), 1.2, 1.2);
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(9, 9.8, 12, 4.4), 1.2, 1.2);
        p.setBrush(Qt::NoBrush);
    } else if (name == "song") {
        // The project: a guitar headstock with three pegs a side and the nut in the accent.
        QPainterPath head;
        head.moveTo(9.5, 21.5);
        head.lineTo(9.5, 14);
        head.lineTo(7.2, 4.8);
        head.quadTo(12, 2.4, 16.8, 4.8);
        head.lineTo(14.5, 14);
        head.lineTo(14.5, 21.5);
        p.drawPath(head);
        p.drawLine(QPointF(7.4, 6.5), QPointF(5, 6.5));
        p.drawLine(QPointF(7.9, 9.5), QPointF(5.5, 9.5));
        p.drawLine(QPointF(8.6, 12.5), QPointF(6.2, 12.5));
        p.drawLine(QPointF(16.6, 6.5), QPointF(19, 6.5));
        p.drawLine(QPointF(16.1, 9.5), QPointF(18.5, 9.5));
        p.drawLine(QPointF(15.4, 12.5), QPointF(17.8, 12.5));
        p.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(9.3, 14.6), QPointF(14.7, 14.6));
    } else if (name == "transcribe") {
        // Sound becomes tab: a wave landing on three strings with two fretted notes.
        p.drawPolyline(QPolygonF({{2.5, 12}, {4, 8}, {5.5, 16}, {7, 9.5}, {8.5, 13.5}, {9.5, 12}}));
        p.setPen(QPen(fg, 1.0));
        for (double y : {7.0, 12.0, 17.0}) p.drawLine(QPointF(11, y), QPointF(21.5, y));
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawEllipse(QPointF(14, 7), 2, 2);
        p.drawEllipse(QPointF(18.5, 12), 2, 2);
        p.setBrush(Qt::NoBrush);
    } else if (name == "tuning") {
        // A tuning machine from above: the string round its post, the gear housing and the wing.
        p.drawRoundedRect(QRectF(10.5, 9.2, 4.2, 5.6), 1, 1);
        p.drawLine(QPointF(14.7, 12), QPointF(16.2, 12));
        p.drawRoundedRect(QRectF(16.2, 6, 5, 12), 2.5, 2.5);
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        p.drawEllipse(QPointF(7.6, 12), 2.2, 2.2);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(2, 7.5), QPointF(6.2, 10.6));
    } else if (name == "tempo") {
        // A metronome: the pyramid case on its foot, the pendulum swung out with its weight.
        p.drawPolygon(QPolygonF({{9.5, 3.5}, {14.5, 3.5}, {18.5, 18.5}, {5.5, 18.5}}));
        p.drawLine(QPointF(4, 20.5), QPointF(20, 20.5));
        p.drawLine(QPointF(12, 15), QPointF(18.5, 5.5));
        p.setBrush(fg);
        p.drawEllipse(QPointF(12, 15), 1.3, 1.3);
        p.save();
        p.translate(16.2, 8.9);
        p.rotate(-56);
        p.drawRect(QRectF(-1.6, -1.1, 3.2, 2.2));
        p.restore();
        p.setBrush(Qt::NoBrush);
    } else if (name == "fingering") {
        // A chord box: four strings, three frets and two finger dots.
        p.drawRect(QRectF(5.5, 4.5, 13, 15));
        p.drawLine(QPointF(9.8, 4.5), QPointF(9.8, 19.5));
        p.drawLine(QPointF(14.2, 4.5), QPointF(14.2, 19.5));
        p.drawLine(QPointF(5.5, 9.5), QPointF(18.5, 9.5));
        p.drawLine(QPointF(5.5, 14.5), QPointF(18.5, 14.5));
        p.setBrush(fg);
        p.drawEllipse(QPointF(9.8, 7), 1.9, 1.9);
        p.drawEllipse(QPointF(14.2, 12), 1.9, 1.9);
        p.setBrush(Qt::NoBrush);
    } else if (name == "confidence") {
        // A sure and an unsure note on a string: a whole ring and a dashed one.
        p.drawLine(QPointF(2.5, 12), QPointF(3.9, 12));
        p.drawLine(QPointF(11.1, 12), QPointF(12.9, 12));
        p.drawLine(QPointF(20.1, 12), QPointF(21.5, 12));
        p.drawEllipse(QPointF(7.5, 12), 3.6, 3.6);
        QPen dash(fg, 1.7, Qt::CustomDashLine, Qt::FlatCap);
        dash.setDashPattern({2.1 / 1.7, 1.9 / 1.7});
        p.setPen(dash);
        p.drawEllipse(QPointF(16.5, 12), 3.6, 3.6);
    } else if (name == "mute") {
        p.drawPolygon(QPolygonF({{4, 9.5}, {8, 9.5}, {12.5, 5.5}, {12.5, 18.5}, {8, 14.5}, {4, 14.5}}));
        p.drawLine(QPointF(15.5, 9.5), QPointF(20.5, 14.5));
        p.drawLine(QPointF(20.5, 9.5), QPointF(15.5, 14.5));
    }
}

QPixmap glyph(const QString& name, int size, const QColor& fg) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    drawGlyph(p, name, size, fg);
    return pm;
}

}  // namespace

QIcon icon(const QString& name) {
    QIcon ic;
    const Palette& c = colors();
    for (int size : {16, 20, 24, 32, 48}) {
        ic.addPixmap(glyph(name, size, c.text), QIcon::Normal, QIcon::Off);
        ic.addPixmap(glyph(name, size, c.accent), QIcon::Normal, QIcon::On);
        ic.addPixmap(glyph(name, size, c.textFaint), QIcon::Disabled, QIcon::Off);
        ic.addPixmap(glyph(name, size, c.accent), QIcon::Active, QIcon::On);
    }
    return ic;
}

namespace {
constexpr const char* kIconProperty = "flIcon";
}

void setIcon(QAction* action, const QString& name) {
    action->setProperty(kIconProperty, name);
    action->setIcon(icon(name));
}

void setIcon(QAbstractButton* button, const QString& name) {
    button->setProperty(kIconProperty, name);
    button->setIcon(icon(name));
}

void refreshIcons() {
    for (QWidget* w : QApplication::allWidgets()) {
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            const QString n = b->property(kIconProperty).toString();
            if (!n.isEmpty()) b->setIcon(icon(n));
        }
        for (QAction* a : w->actions()) {
            const QString n = a->property(kIconProperty).toString();
            if (!n.isEmpty()) a->setIcon(icon(n));
        }
    }
}

QImage appIconImage(int size) {
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const double s = size / 64.0;
    p.scale(s, s);
    // A round charcoal body, lighter at the top.
    QLinearGradient bg(0, 2, 0, 62);
    bg.setColorAt(0, QColor(0x2d, 0x2d, 0x31));
    bg.setColorAt(1, QColor(0x17, 0x17, 0x1a));
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawEllipse(QPointF(32, 32), 30, 30);
    // Four strings and a fret behind the letter; thicker in the small sizes so they still show.
    const double thin = size >= 32 ? 1.0 : 1.7;
    const double widths[] = {1.6, 1.4, 1.2, 1.0};
    for (int i = 0; i < 4; ++i) {
        p.setPen(QPen(QColor(0x8e, 0x8e, 0x95), widths[i] * thin, Qt::SolidLine, Qt::RoundCap));
        const double x = 22 + i * 7;
        p.drawLine(QPointF(x, 16), QPointF(x, 50));
    }
    p.setPen(QPen(QColor(0x45, 0x45, 0x4b), 1.6 * thin, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(17, 43), QPointF(47, 43));
    // The F in coral, the brand colour (the same in every theme; Charcoal's own accent).
    const QColor coral(0xff, 0x6b, 0x57);
    p.setPen(QPen(coral, size >= 32 ? 5.6 : 6.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath f;
    f.moveTo(45, 16.5);
    f.lineTo(20, 16.5);
    f.lineTo(20, 48);
    f.moveTo(20, 31.5);
    f.lineTo(37, 31.5);
    p.setBrush(Qt::NoBrush);
    p.drawPath(f);
    return img;
}

QIcon appIcon() {
    QIcon ic;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) ic.addPixmap(QPixmap::fromImage(appIconImage(s)));
    return ic;
}

}  // namespace fl::ui
