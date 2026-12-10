// FretLogic — application entry point.
#include <QApplication>
#include <QCommandLineParser>
#include <QDialog>
#include <map>
#include <QDir>
#include <QAction>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QStatusBar>
#include <QScrollArea>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QVariantAnimation>
#include "gui/column_splitter.h"

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#endif

#include "app/editing.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/main_window.h"
#include "gui/midi_import_dialog.h"
#include "gui/piano_roll.h"
#include "gui/recorder.h"
#include "gui/tab_editor.h"
#include "gui/waveform_view.h"

#include "gui/tab_pane.h"
#include "gui/page_view.h"
#include "gui/tab_view.h"
#include "gui/theme.h"
#include "gui/timeline.h"
#include "gui/knob.h"
#include "gui/sound_views.h"

namespace {

// Pop-up windows (dialogs, message boxes) are plain open/close windows: no minimize or
// maximize button anywhere. Qt flags before the window exists; on Windows the frame's
// min/max styles are also cleared when it shows (some dialogs get them from the system).
class DialogButtonsGuard : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() != QEvent::Polish && e->type() != QEvent::Show) return false;
        auto* d = qobject_cast<QDialog*>(o);
        if (!d || !d->isWindow()) return false;
        if (e->type() == QEvent::Polish) {
            if (!d->testAttribute(Qt::WA_WState_Created)) {
                const Qt::WindowFlags keep = d->windowFlags() & (Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
                d->setWindowFlags(keep | Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                                  Qt::WindowCloseButtonHint);
            }
            return false;
        }
#ifdef _WIN32
        auto hwnd = reinterpret_cast<HWND>(d->winId());
        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        const LONG_PTR want = style & ~static_cast<LONG_PTR>(WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
        if (want != style) {
            SetWindowLongPtrW(hwnd, GWL_STYLE, want);
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
#endif
        return false;
    }
};


// Developer smoke test: import a recording, optionally analyze, then save a
// screenshot of the main window and quit. Used by tools/smoke_test.sh.
void runSmokeTest(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& audio, bool analyze,
                  const QString& screenshot, const QString& saveTo, const QString& pdf, const QString& log,
                  bool guitarModel, const QString& layer) {
    auto finish = [&c, &w, screenshot, saveTo, pdf, log] {
        QTimer::singleShot(700, &w, [&c, &w, screenshot, saveTo, pdf, log] {
            QStringList report;
            report << QString("notes=%1 bpm=%2").arg(c.project().notes.size()).arg(c.project().tempoMap.averageBpm(), 0, 'f', 2);
            report << QString("model=%1").arg(QString::fromStdString(c.project().analysis.model));
            if (!c.project().notes.empty()) {
                const auto& n = c.project().notes[std::min<size_t>(6, c.project().notes.size() - 1)];
                c.select({n.id}, n.id);
            }
            if (!saveTo.isEmpty()) {
                QString err;
                report << QString("save=%1 %2").arg(c.saveProject(saveTo, &err)).arg(err);
            }
            if (!pdf.isEmpty()) {
                QString err;
                report << QString("pdf=%1 %2").arg(c.exportPdf(pdf, fl::PdfOptions{}, &err)).arg(err);
            }
            report << QString("audio=%1").arg(c.audioDeviceDescription());
            c.seek(0.0);
            c.play();
            QTimer::singleShot(1500, &w, [&c, &w, screenshot, log, report]() mutable {
                report << QString("playing=%1 position=%2").arg(c.isPlaying()).arg(c.positionS(), 0, 'f', 3);
                c.pause();
                auto done = [log, report] {
                    if (!log.isEmpty()) {
                        QFile f(log);
                        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
                    }
                    QApplication::exit(0);
                };
                if (screenshot.isEmpty()) return done();
                w.grab().save(screenshot);
                // Second screenshot: the page view on white paper (<name>_page.png).
                // The user's editor settings are restored afterwards.
                QSettings s;
                const QVariant paper = s.value("editor/paper"), page = s.value("editor/page");
                fl::ui::TabPane* pane = w.tabPane();
                pane->setPageMode(true);
                for (QAction* a : pane->findChildren<QAction*>())
                    if (a->text() == QObject::tr("White paper")) a->setChecked(true);
                QTimer::singleShot(600, &w, [&w, screenshot, paper, page, done] {
                    QFileInfo fi(screenshot);
                    w.grab().save(fi.dir().filePath(fi.completeBaseName() + "_page." + fi.suffix()));
                    QSettings s;
                    for (const auto& [key, value] : {std::pair{"editor/paper", paper}, std::pair{"editor/page", page}}) {
                        if (value.isValid()) s.setValue(key, value);
                        else s.remove(key);
                    }
                    done();
                });
            });
        });
    };
    QObject::connect(&c, &fl::ui::Controller::analysisFinished, &w, [finish](bool, const QString&) { finish(); });
    // With a layer: the record-onto-the-timeline flow first (a take on a new lane from 2 s,
    // trimmed to 6 s; the recording split at 6 s), then go on once it is mixed in.
    auto stage = std::make_shared<int>(0);
    QObject::connect(&c, &fl::ui::Controller::audioChanged, &w, [&c, analyze, finish, guitarModel, layer, stage] {
        if (!c.hasAudio() || *stage == 3) return;
        if (!layer.isEmpty() && *stage == 0) {
            *stage = 1;
            c.addRecordedTake(layer, 2.0, fl::TakeMode::Layer, false);
            c.trimClip(c.selectedClip(), 2.0, 8.0);
            c.seek(6.0);
            c.selectClip("main");
            c.splitClips();
            return;
        }
        if (*stage == 1 && c.clips().size() < 3) return;
        *stage = 3;
        if (guitarModel)
            c.edit("Note model", [](fl::Project& p) { p.settings.analysis.noteModel = fl::NoteModel::Guitar; });
        if (analyze) c.analyze();
        else finish();
    });
    c.importAudio(audio);
}

// Developer check of File > Import MIDI (--smoke-midi file.mid [project]): screenshots the
// import dialog (<png>_dialog.png), imports with its default choices, selects the first
// note and screenshots the window; the log gets the status message and the tab's state.
void runMidiSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& mid, const QString& png,
                  const QString& log) {
    QStringList report;
    try {
        const fl::MidiSong song = fl::readMidi(QFileInfo(mid).filesystemFilePath());
        const fl::Project& p = c.project();
        auto* dlg = new fl::ui::MidiImportDialog(song, QFileInfo(mid).fileName(), p.instrument, !p.notes.empty(),
                                                 c.hasAudio(), 0, 1, &w);
        dlg->show();
        QApplication::processEvents();
        if (!png.isEmpty()) dlg->grab().save(QString(png).replace(".png", "_dialog.png"));
        report << QString("tracks %1, notes in file %2, title '%3'")
                      .arg(song.tracks.size()).arg(song.notes.size()).arg(QString::fromStdString(song.title));
        delete dlg;
    } catch (const std::exception& e) {
        report << QString("read failed: %1").arg(e.what());
    }
    w.importMidi(mid, false);
    const fl::Project& p = c.project();
    report << "status: " + w.statusBar()->currentMessage();
    report << QString("tab notes %1, %2 BPM, %3, title '%4', view %5")
                  .arg(p.notes.size())
                  .arg(p.tempoMap.averageBpm(), 0, 'f', 1)
                  .arg(QString::fromStdString(p.tempoMap.timeSignature().toString()))
                  .arg(QString::fromStdString(p.title))
                  .arg(static_cast<int>(w.tabPane()->view()));
    if (!p.notes.empty()) c.select({p.notes.front().id}, p.notes.front().id);
    QFile f(log);
    if (!log.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join("\n").toUtf8() + "\n");
    (void)png;
}

// Developer check of the right panel's sound controls (--smoke-sound-dialog --smoke-log):
// mouse drags on knobs and on the envelope's Release zone, a double-click reset, the reverb
// power switch. The user's sound settings are put back at the end.
QStringList runSoundSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w) {
    using fl::ui::Knob;
    QStringList report;
    const fl::SoundSettings original = c.sound();
    auto send = [](QWidget* target, QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, pos, target->mapToGlobal(pos), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(target, &ev);
    };
    auto drag = [&](QWidget* target, QPointF a, QPointF delta) {
        send(target, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 6; ++i) send(target, QEvent::MouseMove, a + delta * (i / 6.0), Qt::NoButton, Qt::LeftButton);
        send(target, QEvent::MouseButtonRelease, a + delta, Qt::LeftButton, Qt::NoButton);
    };
    auto knob = [&](const QString& name) -> Knob* {
        for (Knob* k : w.findChildren<Knob*>())
            if (k->accessibleName() == name) return k;
        return nullptr;
    };
    QStringList names;
    for (Knob* k : w.findChildren<Knob*>()) names << k->accessibleName() + "=" + k->valueText();
    report << "knobs: " + names.join(", ");
    if (Knob* k = knob("Sustain")) {
        const double before = c.sound().tone.sustain;
        drag(k, QPointF(k->width() / 2.0, 20), QPointF(0, -40));
        report << QString("drag Sustain up 40 px: x%1 -> x%2").arg(before, 0, 'f', 2).arg(c.sound().tone.sustain, 0, 'f', 2);
        QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(k->width() / 2.0, 20), k->mapToGlobal(QPointF(k->width() / 2.0, 20)),
                        Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(k, &dbl);
        report << QString("double-click Sustain: x%1").arg(c.sound().tone.sustain, 0, 'f', 2);
    }
    if (auto* env = w.findChild<fl::ui::EnvelopeView*>()) {
        const double before = c.sound().tone.release;
        drag(env, QPointF(env->width() * 0.85, env->height() / 2.0), QPointF(0, -30));
        report << QString("drag Release zone up 30 px: x%1 -> x%2").arg(before, 0, 'f', 2).arg(c.sound().tone.release, 0, 'f', 2);
        report << QString("envelope note rendered: %1 samples").arg(env->note().size());
    }
    auto* rv = w.findChild<fl::ui::ReverbView*>();
    if (Knob* k = knob("Size"); k && rv) {
        const double before = rv->decayS();
        drag(k, QPointF(k->width() / 2.0, 20), QPointF(0, -60));
        report << QString("drag Size up 60 px: %1 -> %2, decay %3 s -> %4 s")
                      .arg(original.reverb.size, 0, 'f', 2)
                      .arg(c.sound().reverb.size, 0, 'f', 2)
                      .arg(before, 0, 'f', 2)
                      .arg(rv->decayS(), 0, 'f', 2);
    }
    if (auto* power = w.findChild<fl::ui::PowerButton*>()) {
        power->click();
        report << QString("power off: amount %1, decay %2 s").arg(c.sound().reverb.mix, 0, 'f', 2).arg(rv ? rv->decayS() : -1, 0, 'f', 2);
        power->click();
        report << QString("power on: amount %1").arg(c.sound().reverb.mix, 0, 'f', 2);
    }
    // Panel slide: frames delivered and the longest gap while the right panel slides out and in.
    if (auto* cols = w.findChild<fl::ui::ColumnSplitter*>()) {
        {  // let the window settle (restoring a maximised window, the audio loading)
            QEventLoop settle;
            QTimer::singleShot(1500, &settle, &QEventLoop::quit);
            settle.exec();
        }
        report << QString("before slide: window %1, splitter %2, sizes %3 %4 %5").arg(w.width()).arg(cols->width()).arg(cols->sizes()[0]).arg(cols->sizes()[1]).arg(cols->sizes()[2]);
        for (int step = 0; step < 4; ++step) {
            const bool hide = step % 2 == 0;
            const auto side = step < 2 ? fl::ui::ColumnSplitter::Right : fl::ui::ColumnSplitter::Left;
            cols->setCollapsed(side, hide);
            QCoreApplication::processEvents();  // the slide starts on the next turn of the event loop
            auto* anim = cols->findChild<QVariantAnimation*>("columnSlide", Qt::FindDirectChildrenOnly);
            if (!anim) continue;
            int frames = 0;
            qint64 maxGap = 0, last = 0;
            QElapsedTimer clock;
            clock.start();
            auto conn = QObject::connect(anim, &QVariantAnimation::valueChanged, [&] {
                const qint64 now = clock.nsecsElapsed() / 1000;
                if (frames++) maxGap = std::max(maxGap, now - last);
                if (frames == 5 && hide && step == 0) {
                    if (auto* wf = w.findChild<fl::ui::WaveformView*>()) report << QString("mid-slide: editor %1 px wide (splitter column %2)").arg(wf->width()).arg(cols->widget(1)->width());
                }
                last = now;
            });
            QEventLoop loop;
            QTimer::singleShot(anim->duration() + 120, &loop, &QEventLoop::quit);
            loop.exec();
            QObject::disconnect(conn);
            report << QString("%6 panel slide %1: %2 frames in %3 ms, longest gap %4 ms (%5)")
                          .arg(hide ? "out" : "in")
                          .arg(frames)
                          .arg(anim->duration())
                          .arg(maxGap / 1000.0, 0, 'f', 1)
                          .arg(cols->slideTiming())
                          .arg(step < 2 ? "right" : "left");
        }
    }
    c.setSound(original);
    report << QString("restored: %1").arg(c.sound() == original ? "yes" : "no");
    return report;
}

// Developer timing of heavy edits (--smoke-perf log.txt project): selects every note in the
// piano roll and drags them (each move event followed by a repaint, as on screen), then
// releases; the same for an edge resize; undo; and a repaint of each view. Writes the times.
void runPerfSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& log) {
    using fl::ui::TabPane;
    auto* pr = w.tabPane()->pianoRoll();
    QStringList report;
    QElapsedTimer t;
    auto send = [pr](QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, pos, pr->mapToGlobal(pos), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(pr, &ev);
    };
    auto flush = [] { QApplication::processEvents(QEventLoop::ExcludeUserInputEvents); };
    fl::IdSet all;
    for (const fl::TabNote& n : c.project().notes) all.insert(n.id);
    c.select(all, c.project().notes.empty() ? std::string() : c.project().notes.front().id);
    flush();
    report << QString("notes=%1 selected=%2 roll=%3x%4")
                  .arg(c.project().notes.size())
                  .arg(all.size())
                  .arg(pr->width())
                  .arg(pr->height());
    // A note under the mouse: its body (Move) and its right edge (Resize).
    QPointF body(-1, -1), edge(-1, -1);
    for (double y = pr->height() * 0.15; y < pr->height() * 0.85 && edge.x() < 0; y += 2)
        for (double x = pr->width() * 0.2; x < pr->width() * 0.8 && edge.x() < 0; x += 1) {
            send(QEvent::MouseMove, {x, y}, Qt::NoButton, Qt::NoButton);
            const Qt::CursorShape s = pr->cursor().shape();
            if (s == Qt::SizeAllCursor && body.x() < 0) body = {x, y};
            if (s == Qt::SizeHorCursor && body.x() >= 0 && std::abs(y - body.y()) < 1) edge = {x, y};
        }
    auto dragTimed = [&](QPointF from, const QString& what) {
        if (from.x() < 0) {
            report << what + ": no note found";
            return;
        }
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        double worst = 0, sum = 0;
        const int steps = 20;
        for (int i = 1; i <= steps; ++i) {
            t.start();
            send(QEvent::MouseMove, from + QPointF(4.0 * i, 0), Qt::NoButton, Qt::LeftButton);
            pr->repaint();
            const double ms = t.nsecsElapsed() / 1e6;
            worst = std::max(worst, ms);
            sum += ms;
        }
        t.start();
        send(QEvent::MouseButtonRelease, from + QPointF(4.0 * steps, 0), Qt::LeftButton, Qt::NoButton);
        const double edit = t.nsecsElapsed() / 1e6;
        flush();
        pr->repaint();
        const double total = t.nsecsElapsed() / 1e6;
        report << QString("%1: frame avg %2 ms, max %3 ms; release %4 ms (edit), %5 ms (with repaints)")
                      .arg(what)
                      .arg(sum / steps, 0, 'f', 1)
                      .arg(worst, 0, 'f', 1)
                      .arg(edit, 0, 'f', 1)
                      .arg(total, 0, 'f', 1);
        t.start();
        c.undo();
        flush();
        report << QString("  undo %1 ms").arg(t.nsecsElapsed() / 1e6, 0, 'f', 1);
        c.select(all, c.project().notes.front().id);
        flush();
    };
    dragTimed(body, "move all");
    dragTimed(edge, "resize all");
    for (auto [v, name] : {std::pair{TabPane::PianoRoll, "piano"}, std::pair{TabPane::TimelineView, "timeline"},
                           std::pair{TabPane::PageMode, "page"}}) {
        w.tabPane()->setView(v);
        flush();
        QWidget* view = v == TabPane::PianoRoll ? static_cast<QWidget*>(pr)
                        : v == TabPane::PageMode ? static_cast<QWidget*>(w.tabPane()->pageView())
                                                 : static_cast<QWidget*>(w.tabPane()->timelineView());
        view->repaint();
        t.start();
        for (int i = 0; i < 10; ++i) view->repaint();
        const double full = t.nsecsElapsed() / 1e7;
        // A playback tick: the strip around the playhead (what the views repaint while playing).
        const QRect strip(view->width() / 2, 0, 24, view->height());
        t.start();
        for (int i = 0; i < 10; ++i) view->repaint(strip);
        report << QString("repaint %1: %2 ms (24 px strip: %3 ms)").arg(name).arg(full, 0, 'f', 1).arg(t.nsecsElapsed() / 1e7, 0, 'f', 1);
    }
    w.tabPane()->setView(TabPane::PianoRoll);
    QFile f(log);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join("\n").toUtf8() + "\n");
}

// Developer check of the piano roll's mouse selection (--smoke-view piano --smoke-log):
// a Ctrl+drag rectangle with real mouse events (screenshot mid-drag), a Ctrl+click toggle,
// Ctrl+Shift+drag adding, Ctrl+D duplicating and undo. Writes what happened to the log.
void runPianoSelectionSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    QWidget* roll = w.tabPane()->pianoRoll();
    QStringList report;
    auto send = [roll](QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons,
                       Qt::KeyboardModifiers mods) {
        QMouseEvent ev(type, pos, roll->mapToGlobal(pos), button, buttons, mods);
        QApplication::sendEvent(roll, &ev);
    };
    auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods, const QString& shot) {
        send(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton, mods);
        for (int i = 1; i <= 8; ++i)
            send(QEvent::MouseMove, a + (b - a) * (i / 8.0), Qt::NoButton, Qt::LeftButton, mods);
        if (!shot.isEmpty()) {
            roll->repaint();
            w.grab().save(shot);
        }
        send(QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton, mods);
    };
    const double W = roll->width(), H = roll->height();
    const size_t notes0 = c.project().notes.size();
    report << QString("notes=%1 roll=%2x%3").arg(notes0).arg(W).arg(H);
    c.clearSelection();
    QString mid = png;
    mid.replace(".png", "_drag.png");
    drag({W * 0.30, H * 0.15}, {W * 0.45, H * 0.95}, Qt::ControlModifier, png.isEmpty() ? QString() : mid);
    const size_t sel1 = c.selection().size();
    report << QString("ctrl_drag_selected=%1").arg(sel1);
    // A plain Ctrl+drag elsewhere replaces the selection.
    drag({W * 0.70, H * 0.15}, {W * 0.75, H * 0.95}, Qt::ControlModifier, {});
    report << QString("ctrl_drag_replaces=%1").arg(c.selection().size());
    drag({W * 0.30, H * 0.15}, {W * 0.45, H * 0.95}, Qt::ControlModifier, {});
    // Ctrl+Shift+drag over another region adds to the selection.
    const size_t before = c.selection().size();
    drag({W * 0.55, H * 0.15}, {W * 0.65, H * 0.95}, Qt::ControlModifier | Qt::ShiftModifier, {});
    report << QString("ctrl_shift_drag_added=%1->%2").arg(before).arg(c.selection().size());
    // Ctrl+D duplicates, undo removes the copies.
    const size_t selected = c.selection().size();
    w.tabPane()->editor()->duplicateSelection();
    report << QString("duplicate=%1 notes (+%2 for %3 selected)")
                  .arg(c.project().notes.size())
                  .arg(c.project().notes.size() - notes0)
                  .arg(selected);
    c.undo();
    report << QString("after_undo=%1").arg(c.project().notes.size());
    // Shift+drag a note 30 px up: a copy at a higher pitch, the original stays.
    {
        auto* pr = w.tabPane()->pianoRoll();
        QString lastHint;
        auto conn = QObject::connect(pr, &fl::ui::PianoRollView::hint, [&lastHint](const QString& h) { lastHint = h; });
        QPointF at(-1, -1);
        for (double y = H * 0.5; y < H && at.x() < 0; y += 2)
            for (double x = W * 0.3; x < W * 0.7 && at.x() < 0; x += 2) {
                send(QEvent::MouseMove, {x, y}, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                if (lastHint.contains("on string")) at = QPointF(x, y);
            }
        QObject::disconnect(conn);
        c.clearSelection();
        const size_t n0 = c.project().notes.size();
        int pitch0 = -1, pitch1 = -1;
        if (at.x() >= 0) {
            send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
            if (const fl::TabNote* n = c.primaryTabNote()) pitch0 = n->pitch;
            for (int dy = 2; dy <= 30; dy += 2)
                send(QEvent::MouseMove, at - QPointF(0, dy), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            send(QEvent::MouseButtonRelease, at - QPointF(0, 30), Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
            if (const fl::TabNote* n = c.primaryTabNote()) pitch1 = n->pitch;
        }
        report << QString("shift_drag_copy: note at (%1,%2), notes %3 -> %4, pitch %5 -> copy %6")
                      .arg(at.x())
                      .arg(at.y())
                      .arg(n0)
                      .arg(c.project().notes.size())
                      .arg(pitch0)
                      .arg(pitch1);
        c.undo();
        report << QString("after_undo=%1").arg(c.project().notes.size());
    }
    // Drag the bar-1 tag in the waveform ruler 60 px to the right, then undo.
    for (QAction* a : w.actions())  // Duplicate scrolled to the copies: show the whole song again
        if (a->text().contains("Fit Song")) a->trigger();
    if (auto* wave = w.findChild<fl::ui::WaveformView*>()) {
        const double bar1 = c.project().tempoMap.ticksToSeconds(0.0);
        double x0 = -1;
        for (double x = 0; x < wave->width(); x += 1) {  // find the tag: the cursor changes over it
            QMouseEvent hover(QEvent::MouseMove, QPointF(x, 6), wave->mapToGlobal(QPointF(x, 6)), Qt::NoButton,
                              Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(wave, &hover);
            if (wave->toolTip().startsWith("Bar 1")) {
                x0 = x + 5;
                break;
            }
        }
        auto wsend = [wave](QEvent::Type type, QPointF pos, Qt::MouseButton b, Qt::MouseButtons bs) {
            QMouseEvent ev(type, pos, wave->mapToGlobal(pos), b, bs, Qt::NoModifier);
            QApplication::sendEvent(wave, &ev);
        };
        if (x0 >= 0) {
            wsend(QEvent::MouseButtonPress, {x0, 6}, Qt::LeftButton, Qt::LeftButton);
            for (int i = 1; i <= 6; ++i) wsend(QEvent::MouseMove, {x0 + 10 * i, 6}, Qt::NoButton, Qt::LeftButton);
            wsend(QEvent::MouseButtonRelease, {x0 + 60, 6}, Qt::LeftButton, Qt::NoButton);
        }
        const double moved = c.project().tempoMap.ticksToSeconds(0.0);
        c.undo();
        report << QString("bar1_drag: tag at x=%1, %2 s -> %3 s, undo -> %4 s")
                      .arg(x0)
                      .arg(bar1, 0, 'f', 3)
                      .arg(moved, 0, 'f', 3)
                      .arg(c.project().tempoMap.ticksToSeconds(0.0), 0, 'f', 3);
    }
    // Alt+wheel over a note: its velocity, 5 % a notch, the notches one undo step. Alt+wheel
    // on the keys: taller rows. Expand: the editor over the waveform's height.
    {
        auto* pr = w.tabPane()->pianoRoll();
        auto wheel = [pr](QPointF pos, int dy, Qt::KeyboardModifiers mods) {
            QWheelEvent ev(pos, pr->mapToGlobal(pos), QPoint(), QPoint(0, dy), Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QApplication::sendEvent(pr, &ev);
        };
        QString lastHint;
        auto conn = QObject::connect(pr, &fl::ui::PianoRollView::hint, [&lastHint](const QString& h) { lastHint = h; });
        QPointF at(-1, -1);
        for (double y = H * 0.3; y < H && at.x() < 0; y += 2)
            for (double x = W * 0.2; x < W * 0.8 && at.x() < 0; x += 2) {
                send(QEvent::MouseMove, {x, y}, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                if (lastHint.contains("on string")) at = QPointF(x, y);
            }
        c.clearSelection();
        std::string id;
        double v0 = -1, v1 = -1, vUndo = -1;
        if (at.x() >= 0) {
            send(QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);  // select it
            send(QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            if (const fl::TabNote* n = c.primaryTabNote()) {
                id = n->id;
                v0 = n->velocity;
            }
            c.clearSelection();
            for (int i = 0; i < 4; ++i) wheel(at, i < 3 ? -120 : 120, Qt::AltModifier);  // down, down, down, up
            if (const fl::TabNote* n = fl::findNote(c.project(), id)) v1 = n->velocity;
            if (!png.isEmpty()) {
                QString shot = png;
                pr->repaint();
                w.grab().save(shot.replace(".png", "_velocity.png"));
            }
            c.undo();
            if (const fl::TabNote* n = fl::findNote(c.project(), id)) vUndo = n->velocity;
        }
        QObject::disconnect(conn);
        report << QString("alt_wheel_velocity: note at (%1,%2) %3 -> %4 (expect -0.10), one undo -> %5")
                      .arg(at.x())
                      .arg(at.y())
                      .arg(v0, 0, 'f', 2)
                      .arg(v1, 0, 'f', 2)
                      .arg(vUndo, 0, 'f', 2);
        const double k0 = pr->keyHeight();
        wheel({10, H * 0.5}, 360, Qt::AltModifier);  // on the keyboard: taller keys
        const double k1 = pr->keyHeight();
        wheel({10, H * 0.5}, -360, Qt::AltModifier);
        report << QString("alt_wheel_keys: key height %1 -> %2 -> %3").arg(k0).arg(k1, 0, 'f', 1).arg(pr->keyHeight(), 0, 'f', 1);
        const int h0 = pr->height();
        w.tabPane()->setExpanded(true);
        QApplication::processEvents();
        const int h1 = pr->height();
        if (!png.isEmpty()) {
            QString shot = png;
            w.grab().save(shot.replace(".png", "_expanded.png"));
        }
        w.tabPane()->setExpanded(false);
        QApplication::processEvents();
        report << QString("expand: piano roll height %1 -> %2 -> %3").arg(h0).arg(h1).arg(pr->height());
    }
    // Round 8: a right-click deletes a note, Shift+right-click mutes it, and dragging the
    // end of one selected note lengthens every selected note.
    {
        auto* pr = w.tabPane()->pianoRoll();
        QString lastHint;
        auto conn = QObject::connect(pr, &fl::ui::PianoRollView::hint, [&lastHint](const QString& h) { lastHint = h; });
        QPointF at(-1, -1);
        for (double y = H * 0.3; y < H && at.x() < 0; y += 2)
            for (double x = W * 0.2; x < W * 0.8 && at.x() < 0; x += 2) {
                send(QEvent::MouseMove, {x, y}, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                if (lastHint.contains("on string")) at = QPointF(x, y);
            }
        QObject::disconnect(conn);
        if (at.x() >= 0) {
            const size_t n0 = c.project().notes.size();
            send(QEvent::MouseButtonPress, at, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
            send(QEvent::MouseButtonRelease, at, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
            const size_t n1 = c.project().notes.size();
            c.undo();
            report << QString("right_click_delete: notes %1 -> %2, undo -> %3").arg(n0).arg(n1).arg(c.project().notes.size());
            send(QEvent::MouseButtonPress, at, Qt::RightButton, Qt::RightButton, Qt::ShiftModifier);
            send(QEvent::MouseButtonRelease, at, Qt::RightButton, Qt::NoButton, Qt::ShiftModifier);
            int muted = 0;
            for (const fl::TabNote& n : c.project().notes) muted += n.muted ? 1 : 0;
            if (!png.isEmpty()) {
                QString shot = png;
                pr->repaint();
                w.grab().save(shot.replace(".png", "_muted.png"));
            }
            c.undo();
            report << QString("shift_right_click_mute: muted %1, sounding %2 of %3")
                          .arg(muted)
                          .arg(fl::soundingNotes(c.project()).size() + muted)
                          .arg(c.project().notes.size());
            // Select every note, then drag the hovered note's right edge 40 px to the right.
            fl::IdSet all;
            std::map<std::string, fl::Tick> len0;
            for (const fl::TabNote& n : c.project().notes) {
                all.insert(n.id);
                len0[n.id] = n.durationTicks;
            }
            c.select(all, *all.begin());
            double edge = -1;
            for (double x = at.x(); x < W && edge < 0; x += 1) {
                send(QEvent::MouseMove, {x, at.y()}, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                if (pr->cursor().shape() == Qt::SizeHorCursor) edge = x;
            }
            int longer = 0;
            if (edge >= 0) {
                const QPointF a(edge, at.y());
                send(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                for (int i = 1; i <= 8; ++i)
                    send(QEvent::MouseMove, a + QPointF(5 * i, 0), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                send(QEvent::MouseButtonRelease, a + QPointF(40, 0), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                for (const fl::TabNote& n : c.project().notes) longer += n.durationTicks > len0[n.id] ? 1 : 0;
                c.undo();
            }
            report << QString("multi_resize: edge at x=%1, %2 of %3 selected notes longer").arg(edge).arg(longer).arg(all.size());
        }
    }
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
}

// Records the regions a widget repaints (the playhead check of --smoke-view sections).
class PaintRecorder : public QObject {
public:
    using QObject::QObject;
    QRegion painted;
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() == QEvent::Paint) painted += static_cast<QPaintEvent*>(e)->region();
        return QObject::eventFilter(o, e);
    }
};

// Clip-by-clip transcription (bug report 2026-12-06): cut the recording where the user did
// (14.14 / 17.44 / 26.77 s), analyse the third clip first and then the first one, and log the
// tempo map, bar 1 and how far each note's grid position is from where it was played. Then the
// Timeline view's playhead at low zoom: seek in sub-pixel steps and check its old and new
// position were repainted. Screenshot of the timeline; the project is not saved.
void runSectionsSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    auto report = std::make_shared<QStringList>();
    c.pause();
    c.edit("Cut like the user", [](fl::Project& p) {
        for (double t : {14.141, 17.440, 26.772}) fl::splitAt(p, t);
    });
    auto clipAt = [&c](double t) {
        for (const fl::AudioClip& k : c.clips())
            if (t >= k.startS && t < k.endS()) return k.id;
        return std::string();
    };
    auto analyzeClip = [&c](const std::string& id) {
        fl::AnalysisScope s;
        s.kind = fl::AnalysisScope::Kind::Clip;
        s.clip = id;
        c.analyze(std::nullopt, s);
    };
    auto describe = [&c, report](const QString& step) {
        const fl::Project& p = c.project();
        const auto& b = p.tempoMap.beatTimes();
        double longest = 0;
        for (size_t i = 1; i < b.size() && b[i - 1] < c.durationS(); ++i) longest = std::max(longest, b[i] - b[i - 1]);
        double worst = 0;
        std::set<fl::Tick> ticks;
        int early = 0;
        for (const fl::TabNote& n : p.notes) {
            worst = std::max(worst, std::abs(p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick)) - n.onsetS));
            if (n.onsetS < 14.141) {
                ++early;
                ticks.insert(n.startTick);
            }
        }
        *report << QString("%1: %2 notes, %3 BPM %4, bar 1 at %5 s, longest beat %6 s, worst note offset %7 ms, "
                           "first clip %8 notes on %9 grid positions, tempo from sections=%10")
                       .arg(step)
                       .arg(p.notes.size())
                       .arg(p.tempoMap.averageBpm(), 0, 'f', 1)
                       .arg(p.tempoMap.timeSignature().toString().c_str())
                       .arg(p.tempoMap.firstBeat(), 0, 'f', 2)
                       .arg(longest, 0, 'f', 3)
                       .arg(std::lround(worst * 1000))
                       .arg(early)
                       .arg(ticks.size())
                       .arg(p.analysis.tempoFromSections);
    };
    auto finish = [&c, &w, png, log, report] {
        // The playhead at ~24 px/s: 0.24 px per 10 ms step.
        w.tabPane()->setView(fl::ui::TabPane::TimelineView);
        fl::ui::TimelineModel* tl = w.timelineModel();
        tl->setPixelsPerSecond(24.0, 0.0);
        tl->setScroll(0.0);
        auto* view = w.findChild<fl::ui::TabView*>();
        c.seek(10.0);
        QApplication::processEvents();
        view->repaint();
        auto* rec = new PaintRecorder(view);
        view->installEventFilter(rec);
        const double x0 = tl->xForTime(10.0);
        for (int i = 1; i <= 150; ++i) {
            c.seek(10.0 + 0.01 * i);
            QApplication::processEvents();
        }
        const double x1 = tl->xForTime(11.5);
        auto covered = [&](double x) {
            const QRect col(static_cast<int>(x) - 1, 0, 3, view->height());
            return rec->painted.intersected(col) == QRegion(col);
        };
        *report << QString("playhead 10.00 -> 11.50 s in 150 sub-pixel steps (x %1 -> %2): old column repainted=%3, "
                           "new column repainted=%4")
                       .arg(x0, 0, 'f', 1)
                       .arg(x1, 0, 'f', 1)
                       .arg(covered(x0))
                       .arg(covered(x1));
        view->removeEventFilter(rec);
        if (!png.isEmpty()) w.grab().save(png);
        if (!log.isEmpty()) {
            QFile f(log);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report->join('\n').toUtf8() + '\n');
        }
        QApplication::exit(0);
    };
    auto step = std::make_shared<int>(0);
    const std::string third = clipAt(20.0), first = clipAt(5.0);
    QObject::connect(&c, &fl::ui::Controller::analysisFinished, &w,
                     [&c, step, report, describe, analyzeClip, first, finish](bool ok, const QString& msg) {
                         *report << QString("analysis %1: %2").arg(ok ? "ok" : "FAILED", msg);
                         if (*step == 0) {
                             describe("after clip 3 (17.44-26.77)");
                             *step = 1;
                             QTimer::singleShot(0, &c, [analyzeClip, first] { analyzeClip(first); });
                         } else if (*step == 1) {
                             describe("after clip 1 (0-14.14)");
                             *step = 2;
                             QTimer::singleShot(0, &c, finish);
                         }
                     });
    analyzeClip(third);
}

// Recording into the timeline (Description.md "Runde 13"): a simulated input plays plucked
// notes in real time. Real mouse clicks arm and disarm lane 1 with its gutter ring and press
// the record button. The take starts at 2 s (an empty project: 0 s) after a one-bar count-in, records for about 5 s
// (screenshot <png>_live.png with the growing clip and the live notes), and then stops with
// the record button again. The log checks the new clip (lane, start, length), the live notes,
// and that one undo removes the take. The record settings are put back afterwards.
void runRecordSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    auto report = std::make_shared<QStringList>();
    fl::ui::Recorder* rec = c.recorder();
    auto* wave = w.findChild<fl::ui::WaveformView*>();
    QToolButton* button = w.findChild<QToolButton*>("recordButton");
    if (!wave || !button) {
        QApplication::exit(1);
        return;
    }
    auto click = [](QWidget* target, QPointF pos) {
        for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent ev(type, pos, target->mapToGlobal(pos), Qt::LeftButton,
                           type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(target, &ev);
        }
        QApplication::processEvents();
    };
    // Plucked notes (A2, C3, E3, A3, ... one every 0.5 s) with a few harmonics and a decay.
    const int rate = 44100;
    std::vector<float> input(static_cast<size_t>(rate * 20), 0.f);
    const int pitches[] = {45, 48, 52, 57, 55, 52, 48, 50};
    for (int k = 0; k < 40; ++k) {
        const double f = 440.0 * std::pow(2.0, (pitches[k % 8] - 69) / 12.0);
        const size_t start = static_cast<size_t>(rate * (1.0 + 0.5 * k));
        for (size_t i = 0; i < static_cast<size_t>(rate * 0.48) && start + i < input.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            const double env = std::exp(-t * 4.0) * std::min(1.0, t / 0.003);
            const double ph = 2.0 * 3.14159265358979 * f * t;
            const double v = std::sin(ph) + 0.5 * std::sin(2 * ph) + 0.25 * std::sin(3 * ph);
            input[start + i] += static_cast<float>(0.3 * env * v);
        }
    }
    rec->simulateInput(std::move(input), rate);
    const int savedCount = rec->countInBars();
    const bool savedAnalyze = rec->analyzeAfter();
    rec->setCountInBars(1);
    rec->setAnalyzeAfter(false);  // the take only (an analysis would take a while)
    auto restore = [rec, savedCount, savedAnalyze] {
        rec->setCountInBars(savedCount);
        rec->setAnalyzeAfter(savedAnalyze);
    };

    // The record button's menu (input, boost, meter, count-in, lane): <png>_menu.png.
    if (QMenu* menu = button->menu()) {
        QTimer::singleShot(600, &w, [menu, png] {
            if (!png.isEmpty()) menu->grab().save(QString(png).replace(".png", "_menu.png"));
            menu->close();
        });
        button->showMenu();  // runs until the timer closes it
        *report << QString("record menu shown and closed; monitoring level %1").arg(rec->level(), 0, 'f', 3);
    }

    const int lanesBefore = c.laneCount();
    const size_t clipsBefore = c.clips().size();
    // Arm lane 1 with its ring, click again to disarm; then arm a new lane (as the record panel's "Into" text explains).
    click(wave, wave->armCenter(0));
    *report << QString("ring click on lane 1: armed=%1").arg(rec->armedLane());
    click(wave, wave->armCenter(0));
    *report << QString("ring click again: armed=%1").arg(rec->armedLane());
    if (clipsBefore > 0) rec->armLane(c.laneCount());
    *report << QString("target: %1 (lane %2)").arg(rec->targetText()).arg(rec->targetLane() + 1);
    const int target = rec->targetLane();
    c.seek(2.0);
    const double wantStart = c.positionS();  // an empty project: 0 (the playhead stays in the song)
    // The main part of the button (its arrow opens the menu).
    click(button, QPointF(button->width() * 0.3, button->height() / 2.0));
    *report << QString("after the record click: state=%1 (1 = count-in), playing=%2")
                   .arg(static_cast<int>(rec->state()))
                   .arg(c.isPlaying());
    const auto& tm = c.project().tempoMap;
    const double countInS = 60.0 / std::max(1.0, tm.averageBpm()) * tm.timeSignature().numerator;
    const int liveAt = static_cast<int>((countInS + 4.0) * 1000);
    QTimer::singleShot(liveAt, &w, [&c, &w, rec, report, png] {
        const auto notes = rec->liveNotes();
        *report << QString("while recording: state=%1 (2 = recording), take %2 s, live notes %3, playhead %4 s")
                       .arg(static_cast<int>(rec->state()))
                       .arg(rec->takeLengthS(), 0, 'f', 2)
                       .arg(notes.size())
                       .arg(c.positionS(), 0, 'f', 2);
        QStringList first;
        for (size_t i = 0; i < std::min<size_t>(notes.size(), 6); ++i)
            first << QString("%1 s pitch %2").arg(notes[i].onsetS, 0, 'f', 2).arg(notes[i].pitch);
        *report << "first live notes: " + first.join(", ");
        if (!png.isEmpty()) w.grab().save(QString(png).replace(".png", "_live.png"));
    });
    QTimer::singleShot(liveAt + 1200, &w, [&c, &w, rec, report, png, log, button, click, target, lanesBefore,
                                           clipsBefore, restore, wantStart] {
        click(button, QPointF(button->width() * 0.3, button->height() / 2.0));
        *report << QString("after the second click: state=%1, playing=%2, playhead %3 s")
                       .arg(static_cast<int>(rec->state()))
                       .arg(c.isPlaying())
                       .arg(c.positionS(), 0, 'f', 2);
        const auto clips = c.clips();
        const fl::AudioClip* take = nullptr;
        for (const auto& clip : clips)
            if (clip.id == c.selectedClip()) take = &clip;
        bool ok = take && take->lane == target && std::abs(take->startS - wantStart) < 1e-6 && take->lengthS > 3.0;
        if (take)
            *report << QString("take clip: lane %1 (want %2), start %3 s, length %4 s; lanes %5 -> %6, clips %7 -> %8")
                           .arg(take->lane + 1)
                           .arg(target + 1)
                           .arg(take->startS, 0, 'f', 3)
                           .arg(take->lengthS, 0, 'f', 2)
                           .arg(lanesBefore)
                           .arg(c.laneCount())
                           .arg(clipsBefore)
                           .arg(clips.size());
        else
            *report << "FAILED: no take clip selected";
        *report << QString("undo text: %1").arg(c.undoText());
        if (!png.isEmpty()) w.grab().save(png);
        c.undo();
        const bool undone = c.clips().size() == clipsBefore && c.laneCount() == lanesBefore;
        *report << QString("after undo: clips %1, lanes %2 (%3)")
                       .arg(c.clips().size())
                       .arg(c.laneCount())
                       .arg(undone ? "removed" : "NOT removed");
        ok = ok && undone;
        *report << (ok ? "RESULT ok" : "RESULT FAILED");
        restore();
        if (!log.isEmpty()) {
            QFile f(log);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report->join('\n').toUtf8() + '\n');
        }
        QApplication::exit(ok ? 0 : 1);
    });
}

}  // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetCurrentProcessExplicitAppUserModelID(L"FretLogic.Studio");  // own taskbar identity
#endif
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    QApplication::setOrganizationName("FretLogic");
    QApplication::setApplicationName("FretLogic");
    QApplication::setApplicationVersion(FL_VERSION);
    QApplication::setWindowIcon(fl::ui::appIcon());
    fl::ui::applyTheme(app);
    app.installEventFilter(new DialogButtonsGuard(&app));

    QCommandLineParser cli;
    cli.setApplicationDescription("FretLogic — guitar transcription and tablature studio");
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addPositionalArgument("file", "Project (.fretlogic) or audio file to open");
    QCommandLineOption smokeImport("smoke-import", "Developer: import audio for a smoke test", "audio");
    QCommandLineOption smokeAnalyze("smoke-analyze", "Developer: analyze after importing");
    QCommandLineOption smokeShot("smoke-screenshot", "Developer: save a window screenshot and quit", "png");
    QCommandLineOption smokeSave("smoke-save", "Developer: save the project here before quitting", "fretlogic");
    QCommandLineOption smokePdf("smoke-pdf", "Developer: export a PDF", "pdf");
    QCommandLineOption smokeLog("smoke-log", "Developer: write a smoke-test report", "txt");
    QCommandLineOption smokeSize("smoke-size", "Developer: window size for the smoke test", "WxH");
    QCommandLineOption smokeSound("smoke-sound-dialog", "Developer: screenshot the window (sound panel) and quit", "png");
    QCommandLineOption smokeTheme("smoke-theme", "Developer: with --smoke-sound-dialog, switch to this theme first", "theme");
    QCommandLineOption smokeGuitar("smoke-guitar-model", "Developer: analyze with the guitar model");
    QCommandLineOption smokeRecord("smoke-record",
                                   "Developer: record a simulated take into the timeline (optional project argument), "
                                   "screenshot, undo and quit",
                                   "png");
    QCommandLineOption smokeLayer("smoke-layer", "Developer: add this WAV as a take on a new lane and split", "wav");
    QCommandLineOption smokeMidi("smoke-midi", "Developer: import this MIDI file (dialog defaults), screenshot and quit", "mid");
    QCommandLineOption smokeView("smoke-view",
                                 "Developer: open the file in this view (timeline, page or piano), save --smoke-screenshot and quit",
                                 "view");
    QCommandLineOption smokeLayout("smoke-layout",
                                   "Developer: page layout for this run, e.g. condense=1,marks=1,rows=4,rhythm=0,tol=1 "
                                   "(your settings are put back)",
                                   "spec");
    for (auto* o : {&smokeImport, &smokeAnalyze, &smokeShot, &smokeSave, &smokePdf, &smokeLog, &smokeSize, &smokeSound,
                    &smokeGuitar, &smokeRecord, &smokeLayer, &smokeView, &smokeMidi, &smokeTheme, &smokeLayout}) {
        o->setFlags(QCommandLineOption::HiddenFromHelp);
        cli.addOption(*o);
    }
    cli.process(app);
    if (cli.isSet(smokeLayout)) {
        // The page layout for this run only: the user's choices come back when it quits.
        const fl::ui::PageLayoutSettings saved = fl::ui::PageLayoutSettings::load();
        fl::ui::PageLayoutSettings l = saved;
        for (const QString& kv : cli.value(smokeLayout).split(',', Qt::SkipEmptyParts)) {
            const QString k = kv.section('=', 0, 0).trimmed();
            const int v = kv.section('=', 1, 1).toInt();
            if (k == "condense") l.condenseRepeats = v != 0;
            else if (k == "marks") l.markRepeats = v != 0;
            else if (k == "rows") l.barsPerRow = v;
            else if (k == "rhythm") l.rhythm = v != 0;
            else if (k == "tol") l.repeatTolerance = v;
        }
        l.save();
        QObject::connect(&app, &QCoreApplication::aboutToQuit, [saved] { saved.save(); });
    }

    fl::ui::Controller controller;
    fl::ui::MainWindow window(&controller);
    if (cli.isSet(smokeSize)) {
        const QStringList wh = cli.value(smokeSize).split(QLatin1Char('x'));
        if (wh.size() == 2) window.resize(wh[0].toInt(), wh[1].toInt());
    }
    window.show();

    if (cli.isSet(smokeRecord)) {
        const QString png = cli.value(smokeRecord), log = cli.value(smokeLog);
        const QString project =
            cli.positionalArguments().isEmpty() ? QString() : QDir::fromNativeSeparators(cli.positionalArguments().first());
        QTimer::singleShot(0, &window, [&window, &controller, png, log, project] {
            if (!project.isEmpty()) window.openFromCommandLine(project);
            // Wait for the audio to load and mix (the record button waits for nothing).
            QTimer::singleShot(2500, &window, [&window, &controller, png, log] { runRecordSmoke(controller, window, png, log); });
        });
    } else if (cli.isSet(smokeSound)) {
        // The sound controls live in the right panel: a shot of the whole window and one of the
        // right column (<png>_right.png). With --smoke-log, a knob drag and an envelope-zone drag
        // are sent as mouse events. With --smoke-theme NAME the theme is switched first (a shot
        // mid-fade as <png>_fade.png); the saved theme is put back afterwards.
        const QString png = cli.value(smokeSound), log = cli.value(smokeLog), theme = cli.value(smokeTheme);
        const QString savedTheme = QSettings().value("ui/theme").toString();
        // With a project argument: open it and select its tenth note (the Note card filled in).
        if (!cli.positionalArguments().isEmpty()) {
            const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
            QTimer::singleShot(0, &window, [&window, &controller, path] {
                window.openFromCommandLine(path);
                const auto& notes = controller.project().notes;
                if (notes.size() > 10) controller.select({notes[10].id}, notes[10].id);
            });
        }
        QTimer::singleShot(900, &window, [&window, &controller, png, log, theme, savedTheme] {
            const QString base = png.left(png.size() - 4);
            if (!theme.isEmpty()) {
                fl::ui::setTheme(*qApp, theme);
                QTimer::singleShot(110, &window, [&window, base] { window.grab().save(base + "_fade.png"); });
            }
            QTimer::singleShot(theme.isEmpty() ? 0 : 900, &window, [&window, &controller, png, log, base, theme, savedTheme] {
                QStringList lines;
                if (!log.isEmpty()) lines = runSoundSmoke(controller, window);
                QTimer::singleShot(700, &window, [&window, png, log, base, lines, theme, savedTheme] {
                    window.grab().save(png);
                    QScrollArea* right = nullptr;
                    for (QScrollArea* a : window.findChildren<QScrollArea*>("dockScroll"))
                        if (!right || a->mapTo(&window, QPoint()).x() > right->mapTo(&window, QPoint()).x()) right = a;
                    if (right) right->widget()->grab().save(base + "_right.png");
                    if (!log.isEmpty()) {
                        QFile f(log);
                        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(lines.join('\n').toUtf8() + "\n");
                    }
                    if (!theme.isEmpty()) {
                        if (savedTheme.isEmpty()) QSettings().remove("ui/theme");
                        else QSettings().setValue("ui/theme", savedTheme);
                    }
                    QApplication::quit();
                });
            });
        });
    } else if (cli.isSet(smokeImport)) {
        runSmokeTest(controller, window, cli.value(smokeImport), cli.isSet(smokeAnalyze), cli.value(smokeShot),
                     cli.value(smokeSave), cli.value(smokePdf), cli.value(smokeLog), cli.isSet(smokeGuitar), cli.value(smokeLayer));
    } else if (cli.isSet(smokeMidi)) {
        const QString mid = cli.value(smokeMidi), png = cli.value(smokeShot), log = cli.value(smokeLog);
        const QString project = cli.positionalArguments().isEmpty() ? QString() : QDir::fromNativeSeparators(cli.positionalArguments().first());
        QTimer::singleShot(0, &window, [&window, &controller, mid, png, log, project] {
            QSettings s;
            const QVariant saved = s.value("editor/view");
            if (!project.isEmpty()) window.openFromCommandLine(project);
            QTimer::singleShot(900, &window, [&window, &controller, mid, png, log, saved] {
                runMidiSmoke(controller, window, mid, png, log);
                QTimer::singleShot(700, &window, [&window, png, saved] {
                    if (!png.isEmpty()) window.grab().save(png);
                    QSettings s;
                    if (saved.isValid()) s.setValue("editor/view", saved);
                    else s.remove("editor/view");
                    QApplication::exit(0);
                });
            });
        });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "toolbar" && !cli.positionalArguments().isEmpty()) {
        // One row of buttons and note tools that follow the selection (Description.md "Runde 14"
        // and the GUI clean-up): checks that the main toolbar is gone and the window's buttons sit
        // in the transport bar, that the editor bar shows a hint and no note tools without a
        // selection (screenshot out.png), that Ctrl+L does nothing then, that a real click on a
        // note brings the tools in without moving anything to their left (out_selected.png),
        // that Quick legato works on the selection, and that the bar fits a 1280 px window
        // (out_narrow.png). Not saved.
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, png, log] {
            window.openFromCommandLine(path);
            QTimer::singleShot(1500, &window, [&window, &controller, png, log] {
                QStringList report;
                auto shot = [png](QWidget* w, const QString& suffix) {
                    if (png.isEmpty()) return;
                    QString name = png;
                    name.insert(name.lastIndexOf('.'), suffix);
                    w->grab().save(name);
                };
                controller.pause();
                window.tabPane()->setView(fl::ui::TabPane::TimelineView);
                controller.clearSelection();
                QApplication::processEvents();
                auto button = [&window](const QString& text) -> QToolButton* {
                    for (QToolButton* b : window.findChildren<QToolButton*>())
                        if (b->defaultAction() && b->defaultAction()->text() == text) return b;
                    return nullptr;
                };
                auto action = [&window](const QString& text) -> QAction* {
                    for (QAction* a : window.findChildren<QAction*>())
                        if (a->text() == text) return a;
                    return nullptr;
                };
                auto visible = [button](const QString& text) {
                    QToolButton* b = button(text);
                    return b && b->isVisible();
                };
                QLabel* noteHint = nullptr;
                for (QLabel* l : window.tabPane()->findChildren<QLabel*>())
                    if (l->text().startsWith("Select notes for")) noteHint = l;
                QToolButton* expand = button("Expand editor");
                QWidget* transport = window.findChild<QWidget*>("transport");
                QToolButton* exportButton = window.findChild<QToolButton*>("exportButton");
                const bool inTransport = exportButton && transport && transport->isAncestorOf(exportButton) &&
                                         button("&Undo") && transport->isAncestorOf(button("&Undo"));
                report << QString("main toolbar gone=%1, export/undo in the transport bar=%2, export enabled=%3")
                              .arg(window.findChild<QWidget*>("mainToolbar") == nullptr)
                              .arg(inTransport)
                              .arg(exportButton && exportButton->isEnabled());
                const int expandX = expand ? expand->mapTo(&window, QPoint(0, 0)).x() : -1;
                report << QString("no selection: hint shown=%1, note tools shown=%2 (hammer %3, legato %4, delete %5)")
                              .arg(noteHint && noteHint->isVisible())
                              .arg(visible("Hammer-on / pull-off") || visible("Quick legato") || visible("Delete"))
                              .arg(visible("Hammer-on / pull-off"))
                              .arg(visible("Quick legato"))
                              .arg(visible("Delete"));
                shot(&window, "");
                const QString undoBefore = controller.undoText();
                if (QAction* legato = action("Quick &Legato")) legato->trigger();
                QApplication::processEvents();
                report << QString("Ctrl+L with nothing selected: undo unchanged=%1, status \"%2\"")
                              .arg(controller.undoText() == undoBefore)
                              .arg(window.statusBar()->currentMessage());
                // A real click on the first note drawn well inside the timeline tab.
                auto* view = window.findChild<fl::ui::TabView*>();
                QPointF at(-1, -1);
                for (const fl::TabNote& n : controller.project().notes) {
                    const QRectF r = view->noteRect(n);
                    if (r.left() > 120 && r.right() < view->width() - 40 && r.top() > 0 && r.bottom() < view->height()) {
                        at = r.center();
                        break;
                    }
                }
                auto click = [view](QPointF pos) {
                    QMouseEvent press(QEvent::MouseButtonPress, pos, view->mapToGlobal(pos), Qt::LeftButton, Qt::LeftButton,
                                      Qt::NoModifier);
                    QApplication::sendEvent(view, &press);
                    QMouseEvent release(QEvent::MouseButtonRelease, pos, view->mapToGlobal(pos), Qt::LeftButton,
                                        Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(view, &release);
                    QApplication::processEvents();
                };
                if (at.x() >= 0) click(at);
                QTimer::singleShot(300, &window, [&window, &controller, report, shot, visible, noteHint, expand, expandX,
                                                  action, view, png, log]() mutable {
                    const int expandXAfter = expand ? expand->mapTo(&window, QPoint(0, 0)).x() : -2;
                    report << QString("click a note: selected=%1, hint shown=%2, note tools shown=%3 (hammer %4, legato "
                                      "%5, delete %6), expand button x %7 -> %8 (unmoved=%9)")
                                  .arg(controller.selection().size())
                                  .arg(noteHint && noteHint->isVisible())
                                  .arg(visible("Hammer-on / pull-off") && visible("Quick legato") && visible("Delete"))
                                  .arg(visible("Hammer-on / pull-off"))
                                  .arg(visible("Quick legato"))
                                  .arg(visible("Delete"))
                                  .arg(expandX)
                                  .arg(expandXAfter)
                                  .arg(expandX == expandXAfter);
                    shot(&window, "_selected");
                    // Quick legato on a selection of the first bars' notes.
                    window.tabPane()->editor()->selectAll();
                    QApplication::processEvents();
                    const size_t selected = controller.selection().size();
                    if (QAction* legato = action("Quick &Legato")) legato->trigger();
                    QApplication::processEvents();
                    report << QString("Ctrl+L on %1 selected notes: undo=\"%2\", status \"%3\"")
                                  .arg(selected)
                                  .arg(controller.undoText())
                                  .arg(window.statusBar()->currentMessage());
                    if (controller.undoText() == "Quick legato") controller.undo();
                    controller.clearSelection();
                    // A smaller window: does the one row still fit?
                    window.showNormal();
                    window.resize(1280, 800);
                    QTimer::singleShot(400, &window, [&window, report, shot, png, log]() mutable {
                        QWidget* transport = window.findChild<QWidget*>("transport");
                        auto* exportButton = window.findChild<QToolButton*>("exportButton");
                        report << QString("1280 px window (got %1 px): transport bar %2 px wide, needs at least %3 px (fits=%4), "
                                          "compact (Export shows its icon only)=%5")
                                      .arg(window.width())
                                      .arg(transport->width())
                                      .arg(transport->minimumSizeHint().width())
                                      .arg(transport->width() >= transport->minimumSizeHint().width())
                                      .arg(exportButton && exportButton->toolButtonStyle() == Qt::ToolButtonIconOnly);
                        shot(&window, "_narrow");
                        if (!log.isEmpty()) {
                            QFile f(log);
                            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
                        }
                        QApplication::exit(0);
                    });
                });
            });
        });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "clips" && !cli.positionalArguments().isEmpty()) {
        // Clips never overlap on a lane (Description.md "Runde 12"): open the project, cut the
        // recording into A [0, 10] and B [14, end], then drag with real mouse events (Alt: no
        // snap): A's right edge +6 s (stops at 14), undo, B's header -2 s (free, 12) and -5 s
        // more (stops flush at 10). Logs each result and screenshots the timeline; not saved.
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, png, log] {
            window.openFromCommandLine(path);
            QTimer::singleShot(1500, &window, [&window, &controller, png, log] {
                QStringList report;
                controller.pause();
                controller.edit("Prepare clips", [](fl::Project& p) {
                    fl::splitAt(p, 10.0);
                    fl::splitAt(p, 14.0);
                    std::erase_if(p.clips, [](const fl::AudioClip& c) { return std::abs(c.startS - 10.0) < 1e-6; });
                });
                std::string a, b;
                for (const fl::AudioClip& c : controller.clips()) (c.startS < 1e-6 ? a : b) = c.id;
                auto* view = window.findChild<fl::ui::WaveformView*>();
                fl::ui::TimelineModel* tl = window.timelineModel();
                tl->setScroll(0.0);
                tl->zoom((view->width() - tl->leftMargin() - 20) / 30.0 / tl->pixelsPerSecond(), 0.0);
                tl->setScroll(0.0);
                QApplication::processEvents();
                const double headerY = 22 + 6;  // lane 0's clip header (kRulerH = 22)
                auto drag = [view, tl](double fromT, double toT, double y, Qt::MouseButton button = Qt::LeftButton) {
                    const QPointF from(tl->xForTime(fromT), y), to(tl->xForTime(toT), y);
                    auto send = [view, button](QEvent::Type type, QPointF pos, Qt::MouseButtons buttons) {
                        QMouseEvent ev(type, pos, view->mapToGlobal(pos), button, buttons, Qt::AltModifier);
                        QApplication::sendEvent(view, &ev);
                    };
                    send(QEvent::MouseButtonPress, from, button);
                    for (int i = 1; i <= 10; ++i) send(QEvent::MouseMove, from + (to - from) * (i / 10.0), button);
                    send(QEvent::MouseButtonRelease, to, Qt::NoButton);
                    QApplication::processEvents();
                };
                auto clip = [&controller](const std::string& id) {
                    for (const fl::AudioClip& c : controller.clips())
                        if (c.id == id) return c;
                    return fl::AudioClip{};
                };
                report << QString("A=[%1, %2] B=[%3, %4]").arg(clip(a).startS).arg(clip(a).endS()).arg(clip(b).startS).arg(clip(b).endS(), 0, 'f', 1);
                drag(10.0, 16.0, 60.0);  // A's right edge (below the header: the edge zone counts on the whole height)
                report << QString("trim A right edge to 16 -> A ends at %1 (expected 14)").arg(clip(a).endS(), 0, 'f', 3);
                controller.undo();
                drag(15.0, 13.0, headerY);
                report << QString("move B by -2 s -> B starts at %1 (expected 12)").arg(clip(b).startS, 0, 'f', 3);
                drag(13.0, 8.0, headerY);
                report << QString("move B by -5 s more -> B starts at %1 (expected 10, flush with A)").arg(clip(b).startS, 0, 'f', 3);
                // The loop range: a right-drag marks 20-25 s (drawn over the clips), then its right
                // edge is dragged with the left button to 27 s.
                drag(20.0, 25.0, 120.0, Qt::RightButton);
                auto loopText = [&controller] {
                    const auto& r = controller.loopRange();
                    return r ? QString("[%1, %2]").arg(r->first, 0, 'f', 2).arg(r->second, 0, 'f', 2) : QString("none");
                };
                report << QString("right-drag 20 -> 25 -> loop %1 (expected [20.00, 25.00])").arg(loopText());
                drag(25.0, 27.0, 120.0);
                report << QString("drag the loop's right edge to 27 -> loop %1 (expected [20.00, 27.00])").arg(loopText());
                drag(20.0, 18.0, 120.0);
                report << QString("drag the loop's left edge to 18 -> loop %1 (expected [18.00, 27.00])").arg(loopText());
                report << QString("undo=%1").arg(controller.undoText());
                if (!png.isEmpty()) window.grab().save(png);
                if (!log.isEmpty()) {
                    QFile f(log);
                    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
                }
                QApplication::exit(0);
            });
        });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "lanes" && cli.isSet(smokeLayer) &&
               !cli.positionalArguments().isEmpty()) {
        // Lanes as channels (Description.md "Runde 11"): open the project, import --smoke-layer as
        // a reference lane, set its volume, analyse 10–20 s of that lane only, then screenshot
        // the timeline and log the notes per lane. The project file is not saved.
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString wav = cli.value(smokeLayer), png = cli.value(smokeShot), log = cli.value(smokeLog);
        auto report = std::make_shared<QStringList>();
        auto stage = std::make_shared<int>(0);
        auto perLane = [&controller] {
            std::map<int, int> n;
            for (const auto& note : controller.project().notes) ++n[note.sourceLane];
            QStringList s;
            for (auto [lane, count] : n) s << QString("lane%1=%2").arg(lane).arg(count);
            return s.join(' ');
        };
        const QVariant savedView = QSettings().value("editor/view");
        auto finishLanes = [&window, png, log, report, savedView] {
            QTimer::singleShot(800, &window, [&window, png, log, report, savedView] {
                if (!png.isEmpty()) window.grab().save(png);
                if (!log.isEmpty()) {
                    QFile f(log);
                    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report->join('\n').toUtf8() + '\n');
                }
                QSettings s;
                if (savedView.isValid()) s.setValue("editor/view", savedView);
                else s.remove("editor/view");
                QApplication::exit(0);
            });
        };
        QObject::connect(&controller, &fl::ui::Controller::audioChanged, &window, [&controller, stage, report, perLane] {
            if (*stage != 1 || controller.laneCount() < 2) return;
            *stage = 2;
            *report << QString("lanes=%1 lane1=%2 reference=%3")
                           .arg(controller.laneCount())
                           .arg(controller.laneName(1))
                           .arg(controller.laneSettings(1).reference);
            fl::AnalysisScope mix;
            *report << QString("mixScopeClips=%1 (reference lane left out)").arg(fl::scopeClips(controller.project(), mix).size());
            controller.setLaneGain(1, 0.5);
            *report << QString("lane1 gain=%1").arg(controller.laneSettings(1).gain);
            *report << QString("before: notes=%1 %2").arg(controller.project().notes.size()).arg(perLane());
            controller.setLoopRange(std::make_pair(10.0, 20.0));
            controller.selectLane(1);
            *report << QString("button=%1").arg(controller.selectionScopeText());
            QTimer::singleShot(400, &controller, [&controller] { controller.analyzeSelection(); });
        });
        QObject::connect(&controller, &fl::ui::Controller::analysisFinished, &window,
                         [&controller, &window, report, perLane, finishLanes](bool ok, const QString& msg) {
                             *report << QString("analysis ok=%1 %2").arg(ok).arg(msg);
                             *report << QString("after: notes=%1 %2").arg(controller.project().notes.size()).arg(perLane());
                             *report << QString("undo=%1").arg(controller.undoText());
                             controller.pause();
                             window.timelineModel()->setScroll(9.5);  // show the analysed section (10–20 s)
                             finishLanes();
                         });
        QTimer::singleShot(0, &window, [&window, &controller, path, wav, stage] {
            window.openFromCommandLine(path);
            window.tabPane()->setView(fl::ui::TabPane::TimelineView);
            QTimer::singleShot(1500, &window, [&controller, wav, stage] {
                *stage = 1;
                controller.importAudioLane(wav, true);
            });
        });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "sections" && !cli.positionalArguments().isEmpty()) {
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, png, log] {
            window.openFromCommandLine(path);
            QTimer::singleShot(1500, &window, [&window, &controller, png, log] { runSectionsSmoke(controller, window, png, log); });
        });
    } else if (cli.isSet(smokeView) && !cli.positionalArguments().isEmpty()) {
        // Screenshot one view of a project without touching the user's saved view.
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString name = cli.value(smokeView), png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, name, png, log] {
            QSettings s;
            const QVariant saved = s.value("editor/view");
            window.openFromCommandLine(path);
            using fl::ui::TabPane;
            window.tabPane()->setView(name == "page" ? TabPane::PageMode
                                      : name == "piano" || name == "perf" ? TabPane::PianoRoll
                                                        : TabPane::TimelineView);
            QTimer::singleShot(900, &window, [&window, &controller, png, saved, name, log] {
                if (name == "perf" && !log.isEmpty()) runPerfSmoke(controller, window, log);
                else if (name == "piano" && !log.isEmpty()) runPianoSelectionSmoke(controller, window, png, log);
                if (!png.isEmpty()) window.grab().save(png);
                QSettings s;
                if (saved.isValid()) s.setValue("editor/view", saved);
                else s.remove("editor/view");
                QApplication::exit(0);
            });
        });
    } else if (!cli.positionalArguments().isEmpty()) {
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        QTimer::singleShot(0, &window, [&window, path] { window.openFromCommandLine(path); });
    } else {
        QTimer::singleShot(300, &window, [&window] { window.offerRecovery(); });
    }
    return app.exec();
}
