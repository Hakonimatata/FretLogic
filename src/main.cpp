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
#include <QEnterEvent>
#include <QScreen>
#include <QScrollBar>
#include <QStackedWidget>
#include <QEventLoop>
#include <QVariantAnimation>
#include "gui/sound_overlay.h"
#include <QKeyEvent>
#include <QRegularExpression>
#include "app/flags.h"
#include "app/clips.h"
#include <QContextMenuEvent>

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#endif

#include "app/editing.h"
#include "core/pitch.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/inspector.h"
#include "gui/layout_panel.h"
#include "gui/main_window.h"
#include "gui/midi_import_dialog.h"
#include "gui/piano_roll.h"
#include "gui/recorder.h"
#include "gui/tab_editor.h"
#include "gui/waveform_view.h"

#include "gui/tab_pane.h"
#include "gui/page_view.h"
#include "export/tab_layout.h"
#include "gui/project_bar.h"
#include <QPushButton>
#include <QPainter>
#include <QSplitter>
#include "gui/tab_view.h"
#include "gui/theme.h"
#include "gui/theme_dialog.h"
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

// Developer check of the side panel's sound controls (--smoke-sound-dialog --smoke-log):
// mouse drags on knobs and on the envelope's points, curve and values, double-click resets, the reverb
// power switch. The user's sound settings are put back at the end.
QStringList runSoundSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png) {
    using fl::ui::Knob;
    QStringList report;
    const fl::SoundSettings original = c.sound();
    // The sound panel is an overlay: open it, with the (simulated) mouse inside, so it stays.
    if (auto* overlay = w.findChild<fl::ui::SoundOverlay*>()) {
        overlay->setCursorSource([overlay] { return overlay->sheet()->mapToGlobal(QPoint(20, 20)); });
        overlay->setOpen(true);
        QEventLoop settle;
        QTimer::singleShot(450, &settle, &QEventLoop::quit);
        settle.exec();
    }
    auto send = [](QWidget* target, QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent ev(type, pos, target->mapToGlobal(pos), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(target, &ev);
    };
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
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
    if (Knob* k = knob("Ring")) {
        const double before = c.sound().tone.sustain;
        drag(k, QPointF(k->width() / 2.0, 20), QPointF(0, -40));
        report << QString("drag Ring up 40 px: x%1 -> x%2").arg(before, 0, 'f', 2).arg(c.sound().tone.sustain, 0, 'f', 2);
        QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(k->width() / 2.0, 20), k->mapToGlobal(QPointF(k->width() / 2.0, 20)),
                        Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(k, &dbl);
        report << QString("double-click Ring: x%1").arg(c.sound().tone.sustain, 0, 'f', 2);
    }
    // The envelope (Serum-style): drag the decay point down (S), the attack point right (A),
    // bend the decay, drag the A value box, then double-click the points back to the defaults.
    if (auto* env = w.findChild<fl::ui::AmpEnvelopeView*>()) {
        using EV = fl::ui::AmpEnvelopeView;
        for (int i = 0; i < 40 && !env->hasNote(); ++i) wait(50);
        const fl::ToneSettings t0 = c.sound().tone;
        drag(env, env->pointPos(EV::D), QPointF(0, 30));
        const fl::ToneSettings t1 = c.sound().tone;
        report << QString("envelope: drag D point down 30 px: S %1 -> %2 %, D %3 -> %4 ms")
                      .arg(t0.envSustain * 100, 0, 'f', 0).arg(t1.envSustain * 100, 0, 'f', 0)
                      .arg(t0.envDecayMs, 0, 'f', 0).arg(t1.envDecayMs, 0, 'f', 0);
        drag(env, env->pointPos(EV::A), QPointF(25, 0));
        report << QString("envelope: drag A point right 25 px: A %1 -> %2 ms").arg(t1.envAttackMs, 0, 'f', 0).arg(c.sound().tone.envAttackMs, 0, 'f', 0);
        drag(env, env->pointPos(EV::DecayCurve), QPointF(0, -20));
        report << QString("envelope: bend the decay up 20 px: curve %1").arg(c.sound().tone.envDecayCurve, 0, 'f', 2);
        const double a0 = c.sound().tone.envAttackMs;
        drag(env, env->valueRect(EV::A).center(), QPointF(0, -20));
        report << QString("envelope: drag the A value up 20 px: %1 -> %2 ms").arg(a0, 0, 'f', 0).arg(c.sound().tone.envAttackMs, 0, 'f', 0);
        const double r0 = c.sound().tone.release;
        drag(env, env->pointPos(EV::R), QPointF(-20, 0));
        report << QString("envelope: drag R point left 20 px: release x%1 -> x%2").arg(r0, 0, 'f', 2).arg(c.sound().tone.release, 0, 'f', 2);
        for (int i = 0; i < 60; ++i) wait(50);  // the note under the curve is rendered again
        env->repaint();
        env->grab().save(QString(png).insert(png.lastIndexOf('.'), "_envelope"));
        auto dbl = [&](QPointF at) {
            QMouseEvent e(QEvent::MouseButtonDblClick, at, env->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(env, &e);
        };
        dbl(env->pointPos(EV::DecayCurve));
        dbl(env->pointPos(EV::D));
        dbl(env->pointPos(EV::A));
        dbl(env->pointPos(EV::R));
        const fl::ToneSettings t2 = c.sound().tone;
        report << QString("envelope: double-clicks -> A %1 ms, D %2 ms, S %3 %, curve %4, release x%5, active=%6")
                      .arg(t2.envAttackMs, 0, 'f', 0).arg(t2.envDecayMs, 0, 'f', 0).arg(t2.envSustain * 100, 0, 'f', 0)
                      .arg(t2.envDecayCurve, 0, 'f', 2).arg(t2.release, 0, 'f', 2).arg(t2.envelopeActive());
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
    if (auto* power = w.findChild<fl::ui::PowerButton*>("reverbPower")) {
        power->click();
        report << QString("power off: amount %1, decay %2 s").arg(c.sound().reverb.mix, 0, 'f', 2).arg(rv ? rv->decayS() : -1, 0, 'f', 2);
        power->click();
        report << QString("power on: amount %1").arg(c.sound().reverb.mix, 0, 'f', 2);
    }
    // Effects: show the Chorus pedal and switch it on with real clicks, then a preset, then off.
    {
        QToolButton* chorusChip = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>("fxChip"))
            if (b->text() == QObject::tr("Chorus")) chorusChip = b;
        if (chorusChip) {
            auto clickAt = [](QWidget* t) {
                const QPointF p(t->width() / 2.0, t->height() / 2.0);
                QMouseEvent press(QEvent::MouseButtonPress, p, t->mapToGlobal(p), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease, p, t->mapToGlobal(p), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(t, &press);
                QApplication::sendEvent(t, &release);
                QApplication::processEvents();
            };
            const bool before = c.sound().effects.chorus;
            clickAt(chorusChip);
            fl::ui::PowerButton* fxPower = nullptr;
            for (fl::ui::PowerButton* p : w.findChildren<fl::ui::PowerButton*>())
                if (p->objectName() != "reverbPower" && p->isVisible()) fxPower = p;
            if (fxPower) clickAt(fxPower);
            report << QString("effects: Chorus chip shown=%1, power clicked -> chorus %2 -> %3, chip lit=%4")
                          .arg(chorusChip->isChecked())
                          .arg(before)
                          .arg(c.sound().effects.chorus)
                          .arg(chorusChip->property("fxOn").toBool());
            if (auto* fxModule = chorusChip->parentWidget()) {
                fxModule->repaint();
                QString name = QString(png).insert(png.lastIndexOf('.'), "_effects");
                fxModule->grab().save(name);
            }
            fl::SoundSettings s = c.sound();
            s.effects = fl::effectPresets()[6].settings;  // Dream: vibrato, chorus and delay
            c.setSound(s);
            report << QString("preset %1: vibrato %2, chorus %3, delay %4 (sync %5)")
                          .arg(QString::fromStdString(fl::effectPresets()[6].name))
                          .arg(c.sound().effects.vibrato)
                          .arg(c.sound().effects.chorus)
                          .arg(c.sound().effects.delay)
                          .arg(c.sound().effects.delaySync);
        } else {
            report << "effects: no Chorus chip";
        }
    }
    // Panel slide: frames delivered, the longest gap and the set-up time (the two pictures)
    // while the sound sheet slides in and out.
    if (auto* overlay = w.findChild<fl::ui::SoundOverlay*>()) {
        {  // let the window settle (restoring a maximised window, the audio loading)
            QEventLoop settle;
            QTimer::singleShot(1500, &settle, &QEventLoop::quit);
            settle.exec();
        }
        for (bool open : {false, true}) {  // out and in again (the window shots show it open)
            if (overlay->isOpen() == open) continue;
            QElapsedTimer setup;
            setup.start();
            overlay->setOpen(open);
            const double setupMs = setup.nsecsElapsed() / 1e6;
            auto* anim = overlay->animation();
            int frames = 0;
            qint64 maxGap = 0, last = 0;
            QElapsedTimer clock;
            clock.start();
            auto conn = QObject::connect(anim, &QVariantAnimation::valueChanged, [&] {
                const qint64 now = clock.nsecsElapsed() / 1000;
                if (frames++) maxGap = std::max(maxGap, now - last);
                last = now;
            });
            QEventLoop loop;
            QTimer::singleShot(anim->duration() + 120, &loop, &QEventLoop::quit);
            loop.exec();
            QObject::disconnect(conn);
            report << QString("sound panel slide %1: %2 frames in %3 ms, longest gap %4 ms, set-up %5 ms (%6)")
                          .arg(open ? "in" : "out")
                          .arg(frames)
                          .arg(anim->duration())
                          .arg(maxGap / 1000.0, 0, 'f', 1)
                          .arg(setupMs, 0, 'f', 1)
                          .arg(overlay->slideTiming());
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

// Developer check of round 15 (--smoke-view panels --smoke-screenshot out.png --smoke-log log.txt
// project): the project bar's settings popups (real clicks; out_tuning.png, the Transcription
// popup growing with Advanced), mute as a button, the note bar under the editor (its height
// with and without a note) and its Positions button (drawn in the timeline and the page, a click
// on one moves the note; Esc and A), the thin "+" row while a clip is dragged and its growing into a
// lane when the clip is held over it (out_newlane.png), and a first note drawn in an empty
// project's piano roll keeping the view still. Not saved.
void runPanelsSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    auto report = std::make_shared<QStringList>();
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto shot = [png](QWidget* widget, const QString& suffix) {
        if (png.isEmpty()) return;
        QString name = png;
        name.insert(name.lastIndexOf('.'), suffix);
        widget->grab().save(name);
    };
    auto mouse = [](QWidget* target, QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons,
                    Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QMouseEvent ev(type, pos, target->mapToGlobal(pos), button, buttons, mods);
        QApplication::sendEvent(target, &ev);
    };
    auto click = [&](QWidget* target, QPointF pos) {
        mouse(target, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
        mouse(target, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
        QApplication::processEvents();
    };
    c.pause();
    // ---- The sound panel: an overlay from the right edge. The mouse rests on the edge (a
    // simulated cursor: the real one is not moved), the sheet slides in over the window, the
    // editor behind stays where it is; leaving the sheet slides it out.
    auto* overlay = w.findChild<fl::ui::SoundOverlay*>();
    QPoint cursor;
    if (overlay) {
        overlay->setCursorSource([&cursor] { return cursor; });
        QWidget* edge = overlay->edgeStrip();
        QWidget* sheet = overlay->sheet();
        const QRect editor0 = w.tabPane()->geometry();
        const QPointF local(2, edge->height() / 2.0);
        cursor = edge->mapToGlobal(local.toPoint());
        QEnterEvent enter(local, local, QPointF(cursor));
        QApplication::sendEvent(edge, &enter);
        int frames = 0;
        qint64 maxGap = 0, last = 0;
        QElapsedTimer clock;
        clock.start();
        auto conn = QObject::connect(overlay->animation(), &QVariantAnimation::valueChanged, [&] {
            const qint64 now = clock.nsecsElapsed() / 1000;
            if (frames++) maxGap = std::max(maxGap, now - last);
            last = now;
        });
        wait(800);
        QObject::disconnect(conn);
        auto* scroll = sheet->findChild<QScrollArea*>("dockScroll");
        *report << QString("edge hover: open=%1, slide %2 frames, longest gap %3 ms; sheet %4x%5 at x %6 (window %7); "
                           "content %8 px tall, scroll bar shown=%9; editor moved=%10")
                       .arg(overlay->isOpen())
                       .arg(frames)
                       .arg(maxGap / 1000.0, 0, 'f', 1)
                       .arg(sheet->width())
                       .arg(sheet->height())
                       .arg(sheet->x())
                       .arg(w.width())
                       .arg(scroll && scroll->widget() ? scroll->widget()->sizeHint().height() : -1)
                       .arg(scroll && scroll->verticalScrollBar()->isVisible())
                       .arg(w.tabPane()->geometry() != editor0);
        shot(&w, "");
        shot(sheet, "_modules");
        cursor = sheet->mapToGlobal(QPoint(sheet->width() / 2, sheet->height() / 2));
        wait(200);
        cursor = w.mapToGlobal(QPoint(w.width() / 3, w.height() / 2));  // out of the sheet
        wait(600);
        *report << QString("mouse left the sheet: open=%1, shade shown=%2").arg(overlay->isOpen()).arg(overlay->shade()->isVisible());
        overlay->setOpen(true);  // the panel button: stays while the mouse has not been in it
        wait(90);
        shot(&w, "_slide");  // mid-slide (this slide is not timed: the shot takes a while)
        wait(600);
        const bool stays = overlay->isOpen();
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(w.tabPane(), &esc);
        wait(400);
        *report << QString("panel button: open with the mouse elsewhere=%1; Esc -> open=%2").arg(stays).arg(overlay->isOpen());
        overlay->setOpen(true);
        cursor = sheet->mapToGlobal(QPoint(sheet->width() / 2, sheet->height() / 2));
        wait(400);
    }
    // ---- The project bar: one side panel, the settings as popups.
    auto* bar = w.findChild<fl::ui::ProjectBar*>();
    *report << QString("project bar=%1").arg(bar != nullptr);
    if (bar) {
        for (const QString& name : {QStringLiteral("song"), QStringLiteral("transcribe"), QStringLiteral("tuning"),
                                    QStringLiteral("tempo"), QStringLiteral("fingering"), QStringLiteral("confidence")}) {
            QToolButton* b = bar->settingsButton(name);
            fl::ui::SettingsPopup* pop = b ? bar->popupOf(b) : nullptr;
            if (!b || !pop) {
                *report << QString("%1: button missing").arg(name);
                continue;
            }
            click(b, QPointF(b->width() / 2.0, b->height() / 2.0));
            wait(200);
            *report << QString("%1 \"%2\": popup shown=%3 (%4x%5), button lit=%6")
                           .arg(name, b->text())
                           .arg(pop->isVisible())
                           .arg(pop->width())
                           .arg(pop->height())
                           .arg(b->isChecked());
            if (name == "tuning") shot(pop, "_tuning");
            if (name == "transcribe") {
                if (auto* an = bar->findChild<QToolButton*>("analyzeScope"))
                    *report << QString("  opened by the arrow beside \"%1\": popup left %2, button left %3 (under it=%4)")
                                   .arg(an->text())
                                   .arg(pop->x())
                                   .arg(an->mapToGlobal(QPoint(0, 0)).x())
                                   .arg(std::abs(pop->x() - an->mapToGlobal(QPoint(0, 0)).x()) <= 2);
                if (QWidget* top = b->window()) shot(top, "_analyzemenu");
                QPushButton* advanced = nullptr;
                for (QPushButton* p : pop->findChildren<QPushButton*>())
                    if (p->text() == QObject::tr("Advanced settings")) advanced = p;
                const int h0 = pop->height();
                if (advanced) click(advanced, QPointF(advanced->width() / 2.0, advanced->height() / 2.0));
                wait(400);
                *report << QString("  Advanced settings: popup %1 -> %2 px tall").arg(h0).arg(pop->height());
                shot(pop, "_transcription");
                if (advanced) click(advanced, QPointF(advanced->width() / 2.0, advanced->height() / 2.0));
                wait(300);
            }
            pop->hide();
            QApplication::processEvents();
            *report << QString("  closed: button lit=%1").arg(b->isChecked());
        }
    }
    // ---- Mute is a button: a click mutes the recording, another unmutes it.
    if (auto* mute = w.findChild<QToolButton*>("muteButton")) {
        click(mute, QPointF(mute->width() / 2.0, mute->height() / 2.0));
        const bool muted = mute->isChecked();
        click(mute, QPointF(mute->width() / 2.0, mute->height() / 2.0));
        *report << QString("mute button %1x%2: click -> on=%3, again -> on=%4").arg(mute->width()).arg(mute->height()).arg(muted).arg(mute->isChecked());
    }
    if (overlay) {
        overlay->setOpen(false);
        // The cursor flicked onto the window's last pixel column: no enter event reaches the
        // edge strip, the edge check opens the sheet on its own. Then Esc with the cursor still
        // there must not open it again until the cursor has left the edge.
        cursor = w.mapToGlobal(QPoint(w.width() / 3, w.height() / 2));
        wait(400);
        QWidget* edge = overlay->edgeStrip();
        if (!png.isEmpty()) {
            QString name = png;
            name.insert(name.lastIndexOf('.'), "_edgebar");
            w.grab(QRect(edge->mapTo(&w, QPoint(edge->width() - 120, 0)), QSize(120, edge->height()))).save(name);
        }
        const QPoint last = edge->mapToGlobal(QPoint(edge->width() - 1, edge->height() / 2));
        const QScreen* screen = w.screen();
        const bool touches = screen && screen->geometry().right() - last.x() <= 2;
        cursor = last;
        wait(400);
        const bool flicked = overlay->isOpen();
        QKeyEvent escEdge(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(w.tabPane(), &escEdge);
        wait(500);
        const bool reopened = overlay->isOpen();
        *report << QString("edge strip %1 px, bar shown; cursor on the last pixel (no enter event): open=%2 "
                           "(app active=%3); Esc there -> open again=%4; one pixel past the window in zone=%5 "
                           "(window touches the screen edge=%6)")
                       .arg(edge->width())
                       .arg(flicked)
                       .arg(QGuiApplication::applicationState() == Qt::ApplicationActive)
                       .arg(reopened)
                       .arg(overlay->inEdgeZone(last + QPoint(1, 0)))
                       .arg(touches);
        cursor = w.mapToGlobal(QPoint(w.width() / 3, w.height() / 2));
        overlay->setOpen(false);
        wait(400);
    }
    // ---- The note bar under the editor: one fixed line, and the Positions button that shows the
    // other strings a note can be played on right in the tab (click one to move the note).
    if (auto* pane = w.tabPane(); pane && pane->noteBar() && !c.project().notes.empty()) {
        fl::ui::Inspector* noteBar = pane->noteBar();
        fl::ui::TabEditor* ed = pane->editor();
        fl::ui::TabView* tv = pane->timelineView();
        pane->setView(fl::ui::TabPane::TimelineView);
        c.clearSelection();
        wait(200);
        const int barH0 = noteBar->height(), viewH0 = tv->height();
        // A note with at least two other positions (first 80 notes).
        std::string id;
        for (size_t i = 0; i < std::min<size_t>(80, c.project().notes.size()) && id.empty(); ++i) {
            const fl::TabNote& n = c.project().notes[i];
            c.select({n.id}, n.id);
            ed->setShowPositions(true);
            if (ed->positionChoices().size() >= 2) id = n.id;
            ed->setShowPositions(false);
        }
        c.clearSelection();
        if (const fl::TabNote* n = id.empty() ? nullptr : fl::findNote(c.project(), id)) {
            const fl::FretPosition before = n->position;
            fl::ui::TimelineModel* tl = w.timelineModel();
            tl->setScroll(std::max(0.0, c.project().tempoMap.ticksToSeconds(static_cast<double>(n->startTick)) - 2.0));
            wait(150);
            click(tv, tv->noteRect(*n).center());  // a real click selects it
            wait(150);
            *report << QString("note bar: %1 px with no note, %2 px with %3 selected (editor %4 -> %5 px, still=%6)")
                           .arg(barH0)
                           .arg(noteBar->height())
                           .arg(QString::fromStdString(fl::noteName(n->pitch)))
                           .arg(viewH0)
                           .arg(tv->height())
                           .arg(barH0 == noteBar->height() && viewH0 == tv->height());
            shot(noteBar, "_notebar");
            QToolButton* pb = noteBar->positionsButton();
            click(pb, QPointF(pb->width() / 2.0, pb->height() / 2.0));
            wait(150);
            const auto boxes = tv->positionBoxes();
            *report << QString("Positions button: on=%1, \"%2\", %3 positions drawn in the timeline (note on string %4 fret %5)")
                           .arg(ed->showPositions())
                           .arg(pb->text())
                           .arg(boxes.size())
                           .arg(before.string)
                           .arg(before.fret);
            shot(&w, "_positions");
            if (!boxes.empty()) {
                // Hover the first one, then click it: the note moves there.
                const fl::ui::TabView::PositionBox target = boxes.front();
                mouse(tv, QEvent::MouseMove, target.rect.center(), Qt::NoButton, Qt::NoButton);
                tv->repaint();
                shot(tv, "_positions_hover");
                click(tv, target.rect.center());
                wait(150);
                const fl::TabNote* m = fl::findNote(c.project(), id);
                *report << QString("clicked string %1 fret %2: the note is now on string %3 fret %4 (locked=%5), undo \"%6\", "
                                   "still selected=%7, positions now %8 (the old place among them=%9)")
                               .arg(target.choice.position.string)
                               .arg(target.choice.position.fret)
                               .arg(m ? m->position.string : -1)
                               .arg(m ? m->position.fret : -1)
                               .arg(m && m->locked)
                               .arg(c.undoText())
                               .arg(c.selection().count(id) > 0)
                               .arg(ed->positionChoices().size())
                               .arg(std::any_of(ed->positionChoices().begin(), ed->positionChoices().end(),
                                                [&](const auto& ch) { return ch.position == before; }));
                c.undo();
            }
            // The same in the page view.
            pane->setView(fl::ui::TabPane::PageMode);
            wait(500);
            if (fl::ui::PageView* pv = pane->pageView()) {
                const auto pboxes = pv->positionBoxes();
                *report << QString("page view: %1 positions drawn").arg(pboxes.size());
                if (!pboxes.empty()) {
                    QRectF area = pboxes.front().rect;
                    for (const auto& b : pboxes) area |= b.rect;
                    pv->grab(area.adjusted(-140, -60, 140, 60).toAlignedRect()).save(QString(png).insert(png.lastIndexOf('.'), "_positions_page"));
                }
            }
            pane->setView(fl::ui::TabPane::TimelineView);
            wait(300);
            tv->setFocus();
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(tv, &esc);
            *report << QString("Esc: positions on=%1, note still selected=%2").arg(ed->showPositions()).arg(c.selection().count(id) > 0);
            QKeyEvent a(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a");
            QApplication::sendEvent(tv, &a);
            *report << QString("A: positions on=%1").arg(ed->showPositions());
            ed->setShowPositions(false);
            c.clearSelection();
        } else {
            *report << "no note with two other positions in the first 80";
        }
    }
    // ---- Dragging a clip: a thin "+" row, which grows into a lane when the clip is held over it.
    if (auto* wf = w.findChild<fl::ui::WaveformView*>(); wf && !c.clips().empty()) {
        fl::ui::TimelineModel* tl = w.timelineModel();
        tl->setScroll(0.0);
        QApplication::processEvents();
        const double laneH0 = wf->laneRowHeight();
        const QPointF grab(tl->xForTime(std::min(4.0, c.clips().front().endS() / 2)), 22 + 5);
        mouse(wf, QEvent::MouseButtonPress, grab, Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        for (int i = 1; i <= 4; ++i)
            mouse(wf, QEvent::MouseMove, grab + QPointF(6.0 * i, 0), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        wait(300);
        *report << QString("clip drag along its lane: lanes %1 -> %2 px tall, the + row %3 px")
                       .arg(laneH0, 0, 'f', 1)
                       .arg(wf->laneRowHeight(), 0, 'f', 1)
                       .arg(wf->extraRowHeight(), 0, 'f', 1);
        const QPointF bottom(grab.x() + 24, wf->height() - 4);
        for (int i = 1; i <= 6; ++i)
            mouse(wf, QEvent::MouseMove, grab + QPointF(24, 0) + (bottom - grab - QPointF(24, 0)) * (i / 6.0), Qt::NoButton,
                  Qt::LeftButton, Qt::AltModifier);
        wait(350);
        *report << QString("held over the + row: it grew to %1 px (lanes now %2 px)")
                       .arg(wf->extraRowHeight(), 0, 'f', 1)
                       .arg(wf->laneRowHeight(), 0, 'f', 1);
        shot(&w, "_newlane");
        for (int i = 1; i <= 6; ++i)
            mouse(wf, QEvent::MouseMove, bottom + (grab - bottom) * (i / 6.0), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        mouse(wf, QEvent::MouseButtonRelease, grab, Qt::LeftButton, Qt::NoButton, Qt::AltModifier);
        wait(300);
        *report << QString("back and dropped where it was: + row %1 px, lanes %2, undo \"%3\"")
                       .arg(wf->extraRowHeight(), 0, 'f', 1)
                       .arg(c.laneCount())
                       .arg(c.undoText());
    }
    // ---- A first note in an empty project's piano roll: the view stays where it is.
    c.newProject();
    w.tabPane()->setView(fl::ui::TabPane::PianoRoll);
    wait(400);
    if (auto* roll = w.tabPane()->pianoRoll()) {
        const int top0 = roll->topVisiblePitch();
        click(roll, QPointF(roll->width() * 0.45, roll->height() * 0.35));
        wait(200);
        const int top1 = roll->topVisiblePitch();
        click(roll, QPointF(roll->width() * 0.6, roll->height() * 0.5));
        wait(200);
        *report << QString("empty project, piano roll: notes %1, top row pitch %2 -> %3 after the first note (still=%4), %5 after "
                           "the second")
                       .arg(c.project().notes.size())
                       .arg(top0)
                       .arg(top1)
                       .arg(top0 == top1)
                       .arg(roll->topVisiblePitch());
        // FL Studio drawing: a drag after the click moves the new note and keeps the last
        // length; Shift+drag sets the length instead.
        auto selected = [&c]() -> const fl::TabNote* {
            return c.selection().size() == 1 ? fl::findNote(c.project(), *c.selection().begin()) : nullptr;
        };
        auto drawDrag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods, const QString& midShot = {}) {
            mouse(roll, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton, mods);
            for (int i = 1; i <= 8; ++i)
                mouse(roll, QEvent::MouseMove, a + (b - a) * (i / 8.0), Qt::NoButton, Qt::LeftButton, mods);
            if (!midShot.isEmpty()) {
                roll->repaint();
                shot(roll, midShot);  // the note under the mouse, before the release
            }
            mouse(roll, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton, mods);
            wait(150);
        };
        const fl::TabNote* before = selected();
        const fl::Tick lastLen = before ? before->durationTicks : -1;
        const QPointF a(roll->width() * 0.3, roll->height() * 0.62), b = a + QPointF(90, -40);
        const int pitchAtPress = roll->pitchAt(a.y());
        drawDrag(a, b, Qt::NoModifier, "_drawdrag");
        if (const fl::TabNote* n = selected())
            *report << QString("plain drag from empty space: notes %1, length %2 (last %3, kept=%4), pitch %5 -> %6 "
                               "(moved=%7), start x %8 -> %9")
                           .arg(c.project().notes.size())
                           .arg(n->durationTicks)
                           .arg(lastLen)
                           .arg(n->durationTicks == lastLen)
                           .arg(pitchAtPress)
                           .arg(n->pitch)
                           .arg(n->pitch != pitchAtPress)
                           .arg(a.x())
                           .arg(roll->xAtTick(n->startTick), 0, 'f', 0);
        const QPointF s(roll->width() * 0.2, roll->height() * 0.72);
        drawDrag(s, s + QPointF(160, 0), Qt::ShiftModifier);
        if (const fl::TabNote* n = selected())
            *report << QString("Shift+drag from empty space: notes %1, length %2 (longer than %3: %4), end x %5 (mouse %6)")
                           .arg(c.project().notes.size())
                           .arg(n->durationTicks)
                           .arg(lastLen)
                           .arg(n->durationTicks > lastLen)
                           .arg(roll->xAtTick(n->endTick()), 0, 'f', 0)
                           .arg(s.x() + 160, 0, 'f', 0);
        // A right-click on empty space clears the selection and deletes nothing.
        const size_t notesBefore = c.project().notes.size(), selBefore = c.selection().size();
        const QPointF empty(roll->width() * 0.9, roll->height() * 0.2);
        mouse(roll, QEvent::MouseButtonPress, empty, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
        mouse(roll, QEvent::MouseButtonRelease, empty, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
        wait(100);
        *report << QString("right-click on empty space: selected %1 -> %2, notes %3 -> %4")
                       .arg(selBefore)
                       .arg(c.selection().size())
                       .arg(notesBefore)
                       .arg(c.project().notes.size());
    }
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report->join('\n').toUtf8() + '\n');
    }
    QApplication::exit(0);
}

// Developer check of round 19 (--smoke-view round19 --smoke-screenshot out.png --smoke-log log.txt
// project): how soon a sound change is heard (the tab track's quick part from the playhead, then
// the whole), the page keeping its scroll position when you leave it and come back (with and
// without a selected note), the page on its desk in the dark and on white paper (out_page.png,
// out_paper.png) and the preset save and delete buttons (out_presets.png). Your sound is put
// back; nothing is saved.
void runRound19Smoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    QStringList report;
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto shot = [png](QWidget* widget, const QString& suffix) {
        if (png.isEmpty()) return;
        QString name = png;
        name.insert(name.lastIndexOf('.'), suffix);
        widget->grab().save(name);
    };
    // Waits until the tab track changes (or `ms` pass); returns the milliseconds it took, -1 if not.
    auto untilTabUpdate = [&c](int from, int ms) {
        QElapsedTimer t;
        t.start();
        while (c.tabUpdates() == from && t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 5);
        return c.tabUpdates() == from ? -1 : static_cast<int>(t.elapsed());
    };
    auto untilIdle = [&c](int ms) {
        QElapsedTimer t;
        t.start();
        while ((c.tabRendering() || t.elapsed() < 50) && t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 5);
        return static_cast<int>(t.elapsed());
    };
    const fl::SoundSettings original = c.sound();
    untilIdle(15000);

    // ---- a sound change: heard from the playhead first, then the whole song
    c.seek(30.0);
    {
        fl::SoundSettings s = original;
        s.effects.chorus = !s.effects.chorus;
        int n = c.tabUpdates();
        QElapsedTimer t;
        t.start();
        c.setSound(s);
        const int quick = untilTabUpdate(n, 5000);
        n = c.tabUpdates();
        const int whole = untilTabUpdate(n, 15000);
        report << QString("effect change (chorus): heard from the playhead after %1 ms, the whole song after %2 ms")
                      .arg(quick).arg(whole < 0 ? -1 : static_cast<int>(t.elapsed()));
        untilIdle(15000);
        s.tone.tone = original.tone.tone > 0.5 ? original.tone.tone - 0.4 : original.tone.tone + 0.4;
        n = c.tabUpdates();
        t.restart();
        c.setSound(s);
        const int quickTone = untilTabUpdate(n, 5000);
        n = c.tabUpdates();
        const int wholeTone = untilTabUpdate(n, 15000);
        report << QString("tone change: heard from the playhead after %1 ms, the whole song after %2 ms")
                      .arg(quickTone).arg(wholeTone < 0 ? -1 : static_cast<int>(t.elapsed()));
        untilIdle(15000);
        // A knob turned for a second: a change every 30 ms.
        n = c.tabUpdates();
        t.restart();
        int firstHeard = -1;
        for (int i = 0; i < 33; ++i) {
            s.effects.chorusDepth = 0.2 + 0.02 * i;
            c.setSound(s);
            wait(30);
            if (firstHeard < 0 && c.tabUpdates() != n) firstHeard = static_cast<int>(t.elapsed());
        }
        const int during = c.tabUpdates() - n;
        wait(400);  // the whole song starts 300 ms after the last change
        untilIdle(15000);
        report << QString("a knob turned for 1 s (33 changes): first heard after %1 ms, %2 updates while turning, "
                          "%3 in all")
                      .arg(firstHeard).arg(during).arg(c.tabUpdates() - n);
    }
    c.setSound(original);
    untilIdle(15000);

    // ---- the page keeps its place
    fl::ui::TabPane* pane = w.tabPane();
    pane->setView(fl::ui::TabPane::PageMode);
    wait(500);
    QScrollArea* scroll = nullptr;
    for (QWidget* p = pane->pageView()->parentWidget(); p && !scroll; p = p->parentWidget()) scroll = qobject_cast<QScrollArea*>(p);
    if (scroll) {
        QScrollBar* bar = scroll->verticalScrollBar();
        c.seek(0.0);
        bar->setValue(bar->maximum() / 3);
        wait(100);
        QStringList seen{QString::number(bar->value())};
        for (int round = 0; round < 3; ++round) {
            pane->setView(round == 1 ? fl::ui::TabPane::PianoRoll : fl::ui::TabPane::TimelineView);
            wait(350);
            pane->setView(fl::ui::TabPane::PageMode);
            wait(350);
            seen << QString::number(bar->value());
        }
        report << QString("page scroll when leaving and coming back 3 times: %1 (max %2)").arg(seen.join(" -> ")).arg(bar->maximum());
        // With a note selected: click one on the page in view.
        fl::ui::PageView* page = pane->pageView();
        // Real clicks across the visible page until one lands on a note.
        const int before = bar->value();
        for (int y = scroll->viewport()->height() / 2; y < scroll->viewport()->height() - 20 && c.selection().empty(); y += 3)
            for (int x = 60; x < scroll->viewport()->width() - 60 && c.selection().empty(); x += 5) {
                const QPoint at = page->mapFrom(scroll->viewport(), QPoint(x, y));
                QMouseEvent press(QEvent::MouseButtonPress, at, page->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease, at, page->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(page, &press);
                QApplication::sendEvent(page, &release);
            }
        wait(200);
        if (!c.selection().empty()) {
            report << QString("clicking a note moved the page %1 -> %2").arg(before).arg(bar->value());
            QStringList sel{QString::number(bar->value())};
            for (int round = 0; round < 3; ++round) {
                pane->setView(fl::ui::TabPane::TimelineView);
                wait(350);
                pane->setView(fl::ui::TabPane::PageMode);
                wait(350);
                sel << QString::number(bar->value());
            }
            report << QString("with a note selected (%1 selected): %2").arg(c.selection().size()).arg(sel.join(" -> "));
            c.clearSelection();
        } else {
            report << "no note found on the page to select";
        }
        bar->setValue(0);
        wait(150);
        shot(scroll, "_page");
        QAction* paper = nullptr;
        for (QAction* a : pane->findChildren<QAction*>())
            if (a->text() == QObject::tr("White paper")) paper = a;
        const bool wasPaper = paper && paper->isChecked();
        if (paper) paper->setChecked(true);
        wait(150);
        shot(scroll, "_paper");
        if (paper) paper->setChecked(wasPaper);
        wait(100);
    } else {
        report << "page scroll area not found";
    }

    // ---- the preset buttons
    if (auto* overlay = w.findChild<fl::ui::SoundOverlay*>()) {
        overlay->setOpen(true);
        wait(450);
        QStringList buttons;
        for (QToolButton* b : overlay->sheet()->findChildren<QToolButton*>("presetButton"))
            buttons << QString("%1(enabled=%2 unsaved=%3)")
                           .arg(b->toolTip().section(' ', 0, 1))
                           .arg(b->isEnabled())
                           .arg(b->property("unsaved").toBool());
        report << QString("preset buttons: %1").arg(buttons.join(", "));
        shot(overlay->sheet(), "_presets");
        overlay->setOpen(false);
        wait(300);
    }
    c.setSound(original);
    pane->setView(fl::ui::TabPane::TimelineView);

    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
    QApplication::exit(0);
}

// Developer check of round 18 (--smoke-view round18 --smoke-screenshot out.png --smoke-log log.txt
// project): numbered flags (Alt+T at the playhead, a real mouse drag of a flag in the ruler,
// Shift+2 through the window's shortcuts plays from flag 2; out_flags.png), a video of four
// seconds with the tab's sound (out.mp4 beside the screenshot; check it with ffmpeg), the delay
// modes in the Effects module (out_delay.png), and expanding the editor in a project without a
// recording, which hides the lanes (out_expanded.png). The flags are undone; not saved.
void runRound18Smoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    QStringList report;
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto shot = [png](QWidget* widget, const QString& suffix) {
        if (png.isEmpty()) return;
        QString name = png;
        name.insert(name.lastIndexOf('.'), suffix);
        widget->grab().save(name);
    };
    auto trigger = [&w](const QKeySequence& key) {
        for (QAction* a : w.findChildren<QAction*>())
            if (a->shortcut() == key && a->isEnabled()) {
                a->trigger();
                return true;
            }
        return false;
    };
    // ---- flags
    fl::ui::WaveformView* wave = w.waveformView();
    fl::ui::TimelineModel* tl = w.timelineModel();
    tl->setScroll(0);
    wait(100);
    c.seek(4.0);
    const bool alt1 = trigger(QKeySequence(Qt::ALT | Qt::Key_T));
    c.seek(9.0);
    trigger(QKeySequence(Qt::ALT | Qt::Key_T));
    wait(150);
    report << QString("Alt+T twice (found=%1): flags %2").arg(alt1).arg(c.project().flags.size());
    for (const fl::Flag& f : c.project().flags) report << QString("  flag %1 at %2 s").arg(f.number).arg(f.timeS, 0, 'f', 2);
    // Drag flag 2's tag 60 px right with the mouse (snapped to the grid).
    if (const fl::Flag* f2 = fl::findFlag(c.project(), 2)) {
        const double before = f2->timeS;
        const QPointF a(tl->xForTime(before) + 5, 6), b = a + QPointF(60, 0);
        auto send = [wave](QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent ev(type, pos, wave->mapToGlobal(pos), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(wave, &ev);
        };
        send(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 6; ++i) send(QEvent::MouseMove, a + (b - a) * (i / 6.0), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
        report << QString("drag flag 2 by 60 px: %1 s -> %2 s").arg(before, 0, 'f', 2).arg(fl::findFlag(c.project(), 2)->timeS, 0, 'f', 2);
    }
    // Shift+2 as a real key press through Qt's shortcut handling.
    c.seek(0.5);
    w.activateWindow();
    wait(100);
    QKeyEvent sk(QEvent::ShortcutOverride, Qt::Key_2, Qt::ShiftModifier, QStringLiteral("2"));
    QKeyEvent kp(QEvent::KeyPress, Qt::Key_2, Qt::ShiftModifier, QStringLiteral("2"));
    QWidget* focus = QApplication::focusWidget() ? QApplication::focusWidget() : &w;
    const bool overridden = QApplication::sendEvent(focus, &sk) && sk.isAccepted();
    bool viaShortcut = false;
    if (!overridden) viaShortcut = trigger(QKeySequence(Qt::SHIFT | Qt::Key_2));
    if (!viaShortcut) QApplication::sendEvent(focus, &kp);
    wait(250);
    const double flag2 = fl::flagTime(c.project(), 2).value_or(-1);
    report << QString("Shift+2 (focus %1, overridden=%2): playing=%3, position %4 s (flag 2 at %5 s)")
                  .arg(focus->metaObject()->className())
                  .arg(overridden)
                  .arg(c.isPlaying())
                  .arg(c.positionS(), 0, 'f', 2)
                  .arg(flag2, 0, 'f', 2);
    c.pause();
    // Shift+3 on a Norwegian keyboard: Qt sees "#" (no shortcut matches); the window knows the
    // digit key from the native key code.
    c.seek(0.5);
    wait(100);
    {
        QKeyEvent hash(QEvent::KeyPress, Qt::Key_NumberSign, Qt::ShiftModifier, 0x04, '3', 0, QStringLiteral("#"));
        QApplication::sendEvent(QApplication::focusWidget() ? QApplication::focusWidget() : &w, &hash);
        wait(250);
        report << QString("Shift+3 as \"#\" (native key 3): playing=%1, position %2 s (flag 3 at %3 s)")
                      .arg(c.isPlaying())
                      .arg(c.positionS(), 0, 'f', 2)
                      .arg(fl::flagTime(c.project(), 3).value_or(-1), 0, 'f', 2);
        c.pause();
    }
    wave->repaint();
    shot(wave, "_flags");
    if (auto* roll = w.findChild<fl::ui::PianoRollView*>(); roll && roll->isVisible()) shot(roll, "_rollflags");

    // ---- delay modes: the Effects module with the delay on, each mode in turn
    {
        const fl::SoundSettings original = c.sound();
        fl::SoundSettings s = original;
        s.effects.delay = true;
        for (int mode = 0; mode < 4; ++mode) {
            s.effects.delayMode = mode;
            c.setSound(s);
            wait(50);
        }
        s.effects.delayMode = 2;
        c.setSound(s);
        QToolButton* delayChip = nullptr;
        for (QToolButton* b : w.findChildren<QToolButton*>("fxChip"))
            if (b->text() == QObject::tr("Delay")) delayChip = b;
        if (auto* overlay = w.findChild<fl::ui::SoundOverlay*>()) {
            overlay->setCursorSource([overlay] { return overlay->sheet()->mapToGlobal(QPoint(20, 20)); });
            overlay->setOpen(true);
            wait(450);
            if (delayChip) {
                delayChip->click();
                wait(100);
                shot(delayChip->parentWidget(), "_delay");
            }
            shot(overlay->sheet(), "_panel");
            report << QString("sound panel: content %1 px tall, sheet %2 x %3 px")
                          .arg(overlay->sheet()->findChild<QWidget*>("dockContent") ? overlay->sheet()->findChild<QWidget*>("dockContent")->height() : -1)
                          .arg(overlay->sheet()->width()).arg(overlay->sheet()->height());
            overlay->setOpen(false);
            wait(300);
        }
        c.setSound(original);
    }

    // ---- video: four seconds with the tab's sound
    if (!png.isEmpty()) {
        fl::ui::Controller::VideoRequest req;
        req.path = QString(png).replace(QRegularExpression("\\.png$"), ".mp4");
        req.sound = c.hasAudio() ? fl::ui::Controller::VideoSound::Both : fl::ui::Controller::VideoSound::Tab;
        req.width = 1280;
        req.height = 720;
        req.range = std::make_pair(2.0, 6.0);
        bool finished = false, ok = false;
        QString message;
        double lastProgress = 0;
        QElapsedTimer timer;
        timer.start();
        c.exportVideo(req, &w, [&](double f) { lastProgress = f; }, [&](bool k, const QString& m) {
            finished = true;
            ok = k;
            message = m;
        });
        for (int i = 0; i < 1200 && !finished; ++i) wait(100);
        report << QString("video %1: ok=%2 %3, progress %4, %5 KB in %6 s")
                      .arg(QFileInfo(req.path).fileName())
                      .arg(ok)
                      .arg(message)
                      .arg(lastProgress, 0, 'f', 2)
                      .arg(QFileInfo(req.path).size() / 1024)
                      .arg(timer.elapsed() / 1000.0, 0, 'f', 1);
    }
    // Undo the flags.
    while (!c.project().flags.empty() && c.canUndo()) c.undo();
    report << QString("flags after undo: %1").arg(c.project().flags.size());

    // ---- expand in a song with no recording: the lanes go, only the transport bar stays
    c.newProject();
    c.edit("smoke notes", [](fl::Project& p) {
        for (int i = 0; i < 8; ++i) fl::addNote(p, i * fl::kPPQ, 1 + i % 3, i % 5, fl::kPPQ);
    });
    wait(300);
    fl::ui::TabPane* pane = w.tabPane();
    pane->setView(fl::ui::TabPane::PianoRoll);
    const int paneH0 = w.audioPane()->height();
    pane->setExpanded(true);
    wait(600);
    report << QString("expand with no recording: lanes visible=%1, audio pane %2 -> %3 px (transport bar %4 px)")
                  .arg(wave->isVisible())
                  .arg(paneH0)
                  .arg(w.audioPane()->height())
                  .arg(w.audioPane()->findChild<QFrame*>() ? w.audioPane()->sizeHint().height() : -1);
    shot(&w, "_expanded");
    pane->setExpanded(false);
    wait(500);
    report << QString("restore: lanes visible=%1, audio pane %2 px").arg(wave->isVisible()).arg(w.audioPane()->height());

    QFile f(log);
    if (!log.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join("\n").toUtf8() + "\n");
    QApplication::exit(0);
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
            if (wave->toolTip().startsWith("Flag 1")) {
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
        for (QElapsedTimer t; !t.isValid() || t.elapsed() < 500;) {  // the expand is animated
            if (!t.isValid()) t.start();
            QApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        const int h1 = pr->height();
        if (!png.isEmpty()) {
            QString shot = png;
            w.grab().save(shot.replace(".png", "_expanded.png"));
        }
        w.tabPane()->setExpanded(false);
        for (QElapsedTimer t; !t.isValid() || t.elapsed() < 500;) {
            if (!t.isValid()) t.start();
            QApplication::processEvents(QEventLoop::AllEvents, 20);
        }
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

// Round 20 in a new project, with real mouse and key events: notes added in the Timeline
// (double-click, a digit at the caret) and in the Page view get the last length used (+ and .
// change it), and Ctrl+Right/Left steps the selected note along the grid (an off-grid note
// snaps to the next line). Screenshots: <png> (the page) and <png>_timeline.png. The project is
// not saved. RESULT ok or FAILED in the log, exit code 1 on failure.
void runRound20Smoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    using fl::Tick;
    QStringList report;
    bool ok = true;
    auto check = [&](bool cond, const QString& what) {
        report << QString(cond ? "ok      " : "FAILED  ") + what;
        ok = ok && cond;
    };
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto mouse = [](QWidget* t, QEvent::Type type, QPointF pos, Qt::MouseButton b, Qt::MouseButtons bs) {
        QMouseEvent ev(type, pos, t->mapToGlobal(pos), b, bs, Qt::NoModifier);
        QApplication::sendEvent(t, &ev);
    };
    auto click = [&](QWidget* t, QPointF pos) {
        mouse(t, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
        mouse(t, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
        QApplication::processEvents();
    };
    auto doubleClick = [&](QWidget* t, QPointF pos) {
        click(t, pos);
        mouse(t, QEvent::MouseButtonDblClick, pos, Qt::LeftButton, Qt::LeftButton);
        mouse(t, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
        QApplication::processEvents();
    };
    auto key = [](QWidget* t, int k, Qt::KeyboardModifiers mods = Qt::NoModifier, const QString& text = {}) {
        QKeyEvent press(QEvent::KeyPress, k, mods, text);
        QApplication::sendEvent(t, &press);
        QKeyEvent release(QEvent::KeyRelease, k, mods, text);
        QApplication::sendEvent(t, &release);
        QApplication::processEvents();
    };
    auto selected = [&c]() -> const fl::TabNote* {
        return c.selection().size() == 1 ? fl::findNote(c.project(), *c.selection().begin()) : nullptr;
    };
    auto name = [](Tick t) { return fl::ui::TabEditor::lengthName(t); };

    c.newProject();
    fl::ui::TabPane* pane = w.tabPane();
    fl::ui::TabEditor* ed = pane->editor();
    pane->setView(fl::ui::TabPane::TimelineView);
    wait(400);
    fl::ui::TabView* tab = pane->timelineView();
    const Tick grid = fl::gridTicks(c.project().settings.grid);
    const Tick first = std::max(grid, fl::kPPQ / 4);
    report << QString("grid %1 ticks (%2)").arg(grid).arg(name(grid));

    // ---- The length is remembered
    const QPointF at1(tab->width() * 0.2, 40);  // string 1 lies at the top of the staff
    doubleClick(tab, at1);
    const fl::TabNote* n = selected();
    check(n && n->durationTicks == first, QString("double-click adds a note: %1").arg(n ? name(n->durationTicks) : "none"));
    const std::string id1 = n ? n->id : std::string();
    key(tab, Qt::Key_Plus, Qt::NoModifier, "+");
    n = fl::findNote(c.project(), id1);
    check(n && n->durationTicks == 2 * first, QString("+ makes it longer: %1").arg(n ? name(n->durationTicks) : "none"));
    doubleClick(tab, QPointF(tab->width() * 0.45, 40));
    n = selected();
    check(n && n->id != id1 && n->durationTicks == 2 * first,
          QString("the next double-click gets the same length: %1").arg(n ? name(n->durationTicks) : "none"));
    key(tab, Qt::Key_Period, Qt::NoModifier, ".");
    n = selected();
    const Tick dotted = 3 * first;
    check(n && n->durationTicks == dotted, QString(". dots it: %1").arg(n ? name(n->durationTicks) : "none"));
    c.clearSelection();
    ed->setCaret(n ? n->endTick() + 2 * fl::kPPQ : 8 * fl::kPPQ, 3);
    key(tab, Qt::Key_5, Qt::NoModifier, "5");
    n = selected();
    check(n && n->position.string == 3 && n->position.fret == 5 && n->durationTicks == dotted,
          QString("a digit at the caret adds a note with it: %1").arg(n ? name(n->durationTicks) : "none"));

    // ---- Ctrl+Right/Left along the grid
    click(tab, at1);
    n = selected();
    check(n && n->id == id1, "a click selects the first note");
    if (n) {
        const Tick s0 = n->startTick;
        key(tab, Qt::Key_Right, Qt::ControlModifier);
        const Tick s1 = fl::findNote(c.project(), id1)->startTick;
        check(s1 == (s0 / grid + 1) * grid, QString("Ctrl+Right: %1 -> %2 ticks (the next grid line)").arg(s0).arg(s1));
        check(c.undoText().contains("Move note"), "undo: \"" + c.undoText() + "\"");
        key(tab, Qt::Key_Left, Qt::ControlModifier);
        key(tab, Qt::Key_Left, Qt::ControlModifier);
        const Tick s2 = fl::findNote(c.project(), id1)->startTick;
        check(s2 == s1 - 2 * grid, QString("Ctrl+Left twice: %1 ticks").arg(s2));
        check(c.selection().size() == 1 && c.primaryNote() == id1, "the note stays selected");
        key(tab, Qt::Key_Right, Qt::AltModifier);
        check(fl::findNote(c.project(), id1)->startTick == s2 + grid, "Alt+Right still moves it one step");
        key(tab, Qt::Key_Right);
        check(c.primaryNote() != id1, "plain Right still goes to the next note");
    }
    tab->repaint();
    tab->grab().save(png.left(png.size() - 4) + "_timeline.png");

    // ---- Page view: same editor, same remembered length
    pane->setView(fl::ui::TabPane::PageMode);
    wait(500);
    fl::ui::PageView* page = pane->pageView();
    c.clearSelection();
    Tick lastEnd = 0;
    for (const fl::TabNote& x : c.project().notes) lastEnd = std::max(lastEnd, x.endTick());
    ed->setCaret(lastEnd + fl::kPPQ + 7, 2);  // off the grid on purpose
    key(page, Qt::Key_7, Qt::NoModifier, "7");
    n = selected();
    check(n && n->durationTicks == dotted, QString("Page: a digit adds a note with the last length: %1").arg(n ? name(n->durationTicks) : "none"));
    if (n) {
        const std::string id = n->id;
        const Tick s0 = n->startTick;
        key(page, Qt::Key_Right, Qt::ControlModifier);
        const Tick s1 = fl::findNote(c.project(), id)->startTick;
        check(s1 > s0 && s1 % grid == 0, QString("Page: Ctrl+Right snaps an off-grid note to the next line: %1 -> %2").arg(s0).arg(s1));
        key(page, Qt::Key_Left, Qt::ControlModifier);
        const Tick s2 = fl::findNote(c.project(), id)->startTick;
        check(s2 == s1 - grid, QString("Page: Ctrl+Left: %1").arg(s2));
    }
    wait(300);
    page->grab().save(png);
    report << QString("notes: %1").arg(c.project().notes.size());
    report << (ok ? "RESULT ok" : "RESULT FAILED");
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
    QApplication::exit(ok ? 0 : 1);
}

// Compact and Select Alike in a new project shaped like "Bloom": a 16-bar passage played twice
// with a new 2-bar ending, one bar of the second pass with an extra note, and the start coming
// back at the end; a 2-3 hammer-on on string 5 in bars 3, 19 and 35. With real mouse and key
// events: the Compact button, the "almost repeats" tag (hover, click, Make Bar 22 Like Bar 6),
// the three choices for a section that comes back, Select Alike, a slide and a fret typed on
// all places at once, and Highlight Alike. Screenshots: <png> (compact page, made alike),
// <png>_tag.png (the tag under the mouse), <png>_refer.png ("play bars 1-4"). Your page layout
// and Highlight Alike are put back. RESULT ok or FAILED in the log, exit code 1 on failure.
void runCompactSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    using fl::Tick;
    QStringList report;
    bool ok = true;
    auto check = [&](bool cond, const QString& what) {
        report << QString(cond ? "ok      " : "FAILED  ") + what;
        ok = ok && cond;
    };
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto mouse = [](QWidget* t, QEvent::Type type, QPointF pos, Qt::MouseButton b, Qt::MouseButtons bs,
                    Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QMouseEvent ev(type, pos, t->mapToGlobal(pos), b, bs, mods);
        QApplication::sendEvent(t, &ev);
    };
    auto click = [&](QWidget* t, QPointF pos, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        mouse(t, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton, mods);
        mouse(t, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton, mods);
        QApplication::processEvents();
    };
    auto key = [](QWidget* t, int k, Qt::KeyboardModifiers mods = Qt::NoModifier, const QString& text = {}) {
        QKeyEvent press(QEvent::KeyPress, k, mods, text);
        QApplication::sendEvent(t, &press);
        QKeyEvent release(QEvent::KeyRelease, k, mods, text);
        QApplication::sendEvent(t, &release);
        QApplication::processEvents();
    };
    auto action = [&w](const QString& text) -> QAction* {
        for (QAction* a : w.findChildren<QAction*>())
            if (a->text() == text) return a;
        return nullptr;
    };
    const QString base = png.left(png.size() - 4);
    const fl::ui::PageLayoutSettings savedLayout = fl::ui::PageLayoutSettings::load();
    fl::ui::PageLayoutSettings layout = savedLayout;
    layout.condenseRepeats = false;
    layout.earlierSections = 1;
    layout.barsPerRow = 4;
    layout.save();

    // ---- The song
    c.newProject();
    std::string hammer2[3], hammer3[3];
    c.edit("Smoke song", [&](fl::Project& p) {
        const Tick bar = 4 * fl::kPPQ;
        auto uniqueBar = [&](int b, int id) {  // four notes no other id shares
            const int string = 1 + id / 17, k = id % 17;
            for (int i = 0; i < 4; ++i) fl::addNote(p, b * bar + i * fl::kPPQ, string, (k + 4 * i) % 17, fl::kPPQ);
        };
        for (int b = 0; b < 14; ++b) {
            uniqueBar(b, b);
            uniqueBar(16 + b, b);
        }
        uniqueBar(14, 14);
        uniqueBar(15, 15);
        uniqueBar(30, 16);
        uniqueBar(31, 17);
        for (int b = 0; b < 4; ++b) uniqueBar(32 + b, b);
        fl::addNote(p, 21 * bar + 2 * fl::kPPQ, 3, 5, fl::kPPQ);  // bar 22: one note more than bar 6
        int k = 0;
        for (int b : {2, 18, 34}) {
            hammer2[k] = fl::addNote(p, b * bar, 5, 2, fl::kPPQ / 2);
            hammer3[k] = fl::addNote(p, b * bar + fl::kPPQ / 2, 5, 3, fl::kPPQ / 2);
            fl::setTechnique(p, {hammer3[k]}, fl::Technique::HammerOn);
            ++k;
        }
    });
    c.clearSelection();
    fl::ui::TabPane* pane = w.tabPane();
    fl::ui::TabEditor* ed = pane->editor();
    const bool savedAlike = ed->showAlike();
    ed->setShowAlike(false);
    pane->setView(fl::ui::TabPane::PageMode);
    pane->layoutChanged();
    wait(500);
    fl::ui::PageView* page = pane->pageView();
    check(page->layout() && page->layout()->barCount() == 36, QString("written out: %1 bars").arg(page->layout()->barCount()));

    // ---- Compact: the toolbar button
    QToolButton* compact = nullptr;
    for (QToolButton* b : pane->findChildren<QToolButton*>())
        if (b->text() == "Compact" && b->isVisible()) compact = b;
    check(compact != nullptr, "the Compact button is in the page view's toolbar");
    if (compact) click(compact, QPointF(compact->width() / 2.0, compact->height() / 2.0));
    wait(200);
    const fl::TabLayout* lay = page->layout();
    check(fl::ui::PageLayoutSettings::load().condenseRepeats, "Compact is on");
    check(lay && lay->alikeTags().size() == 1, QString("one bar almost repeats: %1 tag(s)").arg(lay ? lay->alikeTags().size() : 0));
    if (lay && lay->alikeTags().size() == 1) {
        const auto& tag = lay->alikeTags()[0];
        check(tag.bar == 21 && tag.like == 5 && tag.count == 1,
              QString("the tag: bar %1 is almost bar %2, %3 note(s) differ").arg(tag.bar + 1).arg(tag.like + 1).arg(tag.count));
        const QRectF r = page->alikeTagRect(0);
        mouse(page, QEvent::MouseMove, r.center(), Qt::NoButton, Qt::NoButton);
        page->repaint();
        page->grab().save(base + "_tag.png");
        check(page->toolTip().contains("almost repeats bar 6"), "hovering the tag explains it");
        // The click opens a menu: choose "Make Bar 22 Like Bar 6" in it.
        bool chosen = false;
        QTimer::singleShot(300, &w, [&chosen] {
            if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                for (QAction* a : menu->actions())
                    if (a->text() == "Make Bar 22 Like Bar 6") {
                        a->trigger();
                        chosen = true;
                    }
                menu->close();
            }
        });
        click(page, r.center());
        wait(400);
        check(chosen, "the tag's menu offers Make Bar 22 Like Bar 6");
        check(c.undoText().contains("Make bar 22 like bar 6"), "undo: \"" + c.undoText() + "\"");
    }
    lay = page->layout();
    // 32 bars fold to 14 + 2 + 2; bars 33-36 play bars 1-4 again (marked).
    check(lay && lay->barCount() == 22, QString("made alike, the whole passage folds: 36 bars -> %1 printed").arg(lay ? lay->barCount() : 0));
    check(lay && lay->alikeTags().empty(), "no tag is left");
    check(lay && !lay->sectionMarks().empty() && lay->sectionMarks().front().ofFirst == 0 && lay->sectionMarks().back().ofLast == 3,
          QString("bars 33-36 are marked \"= bars 1-4\" (%1 mark(s): one per row)").arg(lay ? lay->sectionMarks().size() : 0));
    page->repaint();
    page->grab().save(png);

    // ---- A section that comes back, chosen in the Layout panel: point back, then print in full
    QToolButton* layoutButton = pane->findChild<QToolButton*>("layoutButton");
    check(layoutButton && layoutButton->isVisible(), "Layout is in the page view's toolbar");
    fl::ui::LayoutPanel* panel = layoutButton && layoutButton->menu() ? layoutButton->menu()->findChild<fl::ui::LayoutPanel*>() : nullptr;
    check(panel != nullptr, "the Layout menu is a panel");
    if (layoutButton && panel) {
        bool shown = false, stayedOpen = false;
        QTimer::singleShot(300, &w, [&] {
            QMenu* menu = layoutButton->menu();
            shown = menu->isVisible();
            QWidget* pointBack = panel->returnChoice()->card(2);
            click(pointBack, QPointF(pointBack->width() / 2.0, pointBack->height() / 2.0));
            wait(150);
            stayedOpen = menu->isVisible();
            menu->grab().save(base + "_layout.png");
            menu->close();
        });
        click(layoutButton, QPointF(layoutButton->width() / 2.0, layoutButton->height() / 2.0));
        wait(700);
        check(shown, "clicking Layout opens the panel");
        check(stayedOpen, "choosing a card keeps the panel open (the page changes behind it)");
    }
    check(fl::ui::PageLayoutSettings::load().earlierSections == 2, "the \"Point back to it\" card is chosen");
    lay = page->layout();
    check(lay && lay->barCount() == 19, QString("point back: %1 printed (\"play bars 1-4\")").arg(lay ? lay->barCount() : 0));
    page->repaint();
    page->grab().save(base + "_refer.png");
    if (panel) {
        panel->sync();
        QWidget* full = panel->returnChoice()->card(0);
        click(full, QPointF(full->width() / 2.0, full->height() / 2.0));
    }
    lay = page->layout();
    check(lay && lay->barCount() == 22 && lay->sectionMarks().empty(), "print in full: no label");
    layout = fl::ui::PageLayoutSettings::load();
    layout.earlierSections = 1;
    layout.save();
    pane->layoutChanged();

    // ---- Select Alike: the 2-3 hammer-on in bar 3, then in every place
    const QRectF n2 = page->noteRect(hammer2[0]), n3 = page->noteRect(hammer3[0]);
    check(!n2.isEmpty() && !n3.isEmpty(), "the hammer-on in bar 3 is on the page");
    click(page, n2.center());
    click(page, n3.center(), Qt::ShiftModifier);
    check(c.selection().size() == 2, QString("click and Shift+click select the 2 and the 3: %1").arg(c.selection().size()));
    QAction* highlight = action("&Highlight Alike");
    check(highlight != nullptr, "Edit > Highlight Alike exists");
    if (highlight) highlight->trigger();
    check(ed->alikeHighlight().size() == 4, QString("Highlight Alike outlines the other places: %1 notes").arg(ed->alikeHighlight().size()));
    QAction* selectAlike = action("Select Ali&ke");
    check(selectAlike && selectAlike->shortcut() == QKeySequence("Ctrl+Shift+A"), "Edit > Select Alike (Ctrl+Shift+A)");
    if (selectAlike) selectAlike->trigger();
    check(c.selection().size() == 6, QString("Select Alike: %1 notes in 3 places").arg(c.selection().size()));
    key(page, Qt::Key_Slash, Qt::NoModifier, "/");
    bool slides = true, headsPlain = true;
    for (int k = 0; k < 3; ++k) {
        slides = slides && fl::findNote(c.project(), hammer3[k])->technique == fl::Technique::Slide;
        headsPlain = headsPlain && fl::findNote(c.project(), hammer2[k])->technique == fl::Technique::None;
    }
    check(slides, "/ makes the 3 a slide in all three places");
    check(headsPlain, "the 2s stay plain (also bar 35's, though bar 34 is not between)");
    key(page, Qt::Key_4, Qt::NoModifier, "4");
    bool frets = true;
    for (int k = 0; k < 3; ++k) frets = frets && fl::findNote(c.project(), hammer3[k])->position.fret == 4;
    check(frets, "typing 4 on the 3 changes the same note in every place");
    check(fl::findNote(c.project(), hammer2[0])->position.fret == 2, "the 2s keep their fret");
    c.undo();
    check(fl::findNote(c.project(), hammer3[1])->position.fret == 3, "one Ctrl+Z puts every place back");
    wait(200);

    ed->setShowAlike(savedAlike);
    savedLayout.save();
    report << (ok ? "RESULT ok" : "RESULT FAILED");
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
    QApplication::exit(ok ? 0 : 1);
}

// Plucked notes for a simulated input: A2, C3, E3, A3, ... one every 0.5 s from 0.25 s, with a
// few harmonics and a decay (44.1 kHz mono).
std::vector<float> pluckedInput(double seconds) {
    const int rate = 44100;
    std::vector<float> input(static_cast<size_t>(rate * seconds), 0.f);
    const int pitches[] = {45, 48, 52, 57, 55, 52, 48, 50};
    for (int k = 0; 0.25 + 0.5 * k < seconds; ++k) {
        const double f = 440.0 * std::pow(2.0, (pitches[k % 8] - 69) / 12.0);
        const size_t start = static_cast<size_t>(rate * (0.25 + 0.5 * k));
        for (size_t i = 0; i < static_cast<size_t>(rate * 0.48) && start + i < input.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            const double env = std::exp(-t * 4.0) * std::min(1.0, t / 0.003);
            const double ph = 2.0 * 3.14159265358979 * f * t;
            input[start + i] += static_cast<float>(0.3 * env * (std::sin(ph) + 0.5 * std::sin(2 * ph) + 0.25 * std::sin(3 * ph)));
        }
    }
    return input;
}

// The lane switches, as in FL Studio's playlist, with real mouse events in a new project with
// three lanes: a click on lane 2's green switch mutes it and a second click unmutes it; a drag
// from lane 1's switch down over lanes 2 and 3 mutes all three in one undo step (<png>_drag.png
// mid-drag: the switches show what the drag will do); a right-click on lane 3's switch solos
// it and Ctrl+click brings every lane back. Screenshot <png> (lane 3 soloed). Then, zoomed
// in, a double-click adds a warp marker and the view must keep its zoom and scroll after the
// re-mix; a click selects lane 2's clip, Edit › Copy, Duplicate (Ctrl+D: right after it)
// and Paste (Ctrl+V: at the playhead, after what is in the way) make copies with the same
// audio (<png>_clips.png). RESULT ok or FAILED in the log, exit code 1 on failure.
void runLaneMuteSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    using namespace fl::ui;
    QStringList report;
    bool ok = true;
    auto check = [&](bool cond, const QString& what) {
        report << QString(cond ? "ok      " : "FAILED  ") + what;
        ok = ok && cond;
    };
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto mouse = [](QWidget* t, QEvent::Type type, QPointF pos, Qt::MouseButton b, Qt::MouseButtons bs,
                    Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QMouseEvent ev(type, pos, t->mapToGlobal(pos), b, bs, mods);
        QApplication::sendEvent(t, &ev);
        QApplication::processEvents();
    };
    auto click = [&](QWidget* t, QPointF pos, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        mouse(t, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton, mods);
        mouse(t, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton, mods);
    };
    auto muted = [&c](int lane) { return c.laneSettings(lane).muted; };
    const QString base = png.left(png.size() - 4);

    c.newProject();
    const std::vector<float> input = pluckedInput(4.0);
    for (int lane = 0; lane < 3; ++lane) {
        auto data = std::make_shared<fl::AudioData>();
        data->channels = 1;
        data->sampleRate = 44100;
        data->interleaved = input;
        c.addRecordedTake(data, QDir::temp().filePath(QString("fl_smoke_lane%1.wav").arg(lane)), 0.0, lane, false);
    }
    w.tabPane()->setView(TabPane::TimelineView);
    wait(500);
    auto* wave = w.findChild<WaveformView*>();
    check(wave && wave->isVisible(), "the waveform panel is shown");
    check(c.laneCount() == 3, QString("three lanes: %1").arg(c.laneCount()));
    if (!wave || c.laneCount() != 3) {
        report << "RESULT FAILED";
    } else {
        // A click mutes, a second click unmutes.
        click(wave, wave->muteCenter(1));
        check(muted(1) && !muted(0) && !muted(2), "a click on lane 2's switch mutes lane 2 only");
        check(c.undoText() == "Mute lane", "undo: \"" + c.undoText() + "\"");
        click(wave, wave->muteCenter(1));
        check(!muted(1), "a second click unmutes it");

        // A drag down over the switches mutes them all, in one undo step.
        mouse(wave, QEvent::MouseButtonPress, wave->muteCenter(0), Qt::LeftButton, Qt::LeftButton);
        mouse(wave, QEvent::MouseMove, wave->muteCenter(1), Qt::NoButton, Qt::LeftButton);
        mouse(wave, QEvent::MouseMove, wave->muteCenter(2), Qt::NoButton, Qt::LeftButton);
        wave->repaint();
        wave->grab().save(base + "_drag.png");
        check(!muted(0) && !muted(2), "while dragging nothing is changed yet (only shown)");
        mouse(wave, QEvent::MouseButtonRelease, wave->muteCenter(2), Qt::LeftButton, Qt::NoButton);
        check(muted(0) && muted(1) && muted(2), "the drag over three switches mutes all three");
        check(c.undoText() == "Mute 3 lanes", "undo: \"" + c.undoText() + "\"");
        c.undo();
        check(!muted(0) && !muted(1) && !muted(2), "one Ctrl+Z hears them all again");

        // Right-click solos; Ctrl+click on the soloed lane brings every lane back.
        {
            const QPoint at = wave->muteCenter(2).toPoint();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, wave->mapToGlobal(at));
            QApplication::sendEvent(wave, &ev);
            QApplication::processEvents();
        }
        check(muted(0) && muted(1) && !muted(2), "a right-click on lane 3's switch solos it");
        check(fl::laneSoloed(c.project(), 2), "lane 3 is soloed");
        wave->repaint();
        wave->grab().save(png);
        click(wave, wave->muteCenter(2), Qt::ControlModifier);
        check(!muted(0) && !muted(1) && !muted(2), "Ctrl+click on the soloed switch: every lane heard again");

        // The playhead snaps to the project grid in the ruler (Alt: free).
        {
            const fl::TempoMap& tm = c.project().tempoMap;
            const double rawS = 1.13;
            const QPointF r(w.timelineModel()->xForTime(rawS), 6.0);
            click(wave, r);
            const fl::Tick g = fl::gridTicks(c.project().settings.grid);
            const double tk = tm.secondsToTicks(c.positionS());
            check(std::abs(tk - std::round(tk / g) * g) < 0.5 && std::abs(c.positionS() - rawS) > 1e-3,
                  QString("a click in the waveform ruler puts the playhead on the grid (%1 s)").arg(c.positionS(), 0, 'f', 3));
            click(wave, r, Qt::AltModifier);
            check(std::abs(c.positionS() - rawS) < 0.01, QString("with Alt it goes where the mouse is (%1 s)").arg(c.positionS(), 0, 'f', 3));
        }

        // A warp marker keeps the view where it is (the re-mix used to fit the whole song).
        TimelineModel* tl = w.timelineModel();
        tl->zoom(4.0, 1.0);
        QApplication::processEvents();
        const double pps = tl->pixelsPerSecond(), scroll = tl->scrollS();
        auto clipOn = [&c](int lane) {
            for (const fl::AudioClip& k : c.clips())
                if (k.lane == lane) return k;
            return fl::AudioClip{};
        };
        const fl::AudioClip lane0 = clipOn(0);
        QRectF box = wave->clipBox(lane0);
        const QPointF at(std::min(box.right() - 20, wave->width() - 40.0), box.center().y() + 8);
        click(wave, at);
        mouse(wave, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
        mouse(wave, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
        const fl::AudioClip warped = clipOn(0);
        check(warped.warp.size() == 1, QString("a double-click adds a warp marker: %1").arg(warped.warp.size()));
        wait(1500);  // the re-mix
        check(std::abs(tl->pixelsPerSecond() - pps) < 1e-6 && std::abs(tl->scrollS() - scroll) < 1e-6,
              QString("the view keeps its zoom and scroll: %1 px/s at %2 s (was %3 at %4)")
                  .arg(tl->pixelsPerSecond()).arg(tl->scrollS()).arg(pps).arg(scroll));
        c.undo();
        wait(300);

        // Copy, duplicate and paste a clip with the Edit actions (Ctrl+C, Ctrl+D, Ctrl+V).
        tl->fitAll();
        QApplication::processEvents();
        auto action = [&w](const QString& text) -> QAction* {
            for (QAction* a : w.findChildren<QAction*>())
                if (a->text() == text) return a;
            return nullptr;
        };
        const fl::AudioClip lane1 = clipOn(1);
        box = wave->clipBox(lane1);
        click(wave, QPointF(box.left() + 30, box.center().y() + 8));
        check(c.selectedClip() == lane1.id, "a click selects lane 2's clip");
        // Focus comes with a real click in an active window; a smoke run may not be active.
        report << QString("info    the waveform has the focus: %1 (no notes are selected, so the clip is the target either way)")
                      .arg(wave->hasFocus() ? "yes" : "no");
        QAction* copy = action("&Copy");
        QAction* dup = action("D&uplicate");
        QAction* paste = action("&Paste");
        check(copy && dup && paste && copy->isEnabled() && dup->isEnabled(), "Copy and Duplicate are enabled for the clip");
        const size_t before = c.clips().size();
        if (copy && dup && paste) {
            copy->trigger();
            check(paste->isEnabled(), "Paste is enabled after copying the clip");
            dup->trigger();
            check(c.clips().size() == before + 1, "Duplicate adds a clip");
            const fl::AudioClip* d = fl::findClip(c.project(), c.selectedClip());
            check(d && d->lane == 1 && std::abs(d->startS - lane1.endS()) < 1e-6 && d->take == lane1.take,
                  QString("the copy is right after it on lane 2 (%1 s), the same audio").arg(d ? d->startS : -1));
            check(c.undoText() == "Duplicate clip", "undo: \"" + c.undoText() + "\"");
            c.seek(1.0);
            paste->trigger();
            const fl::AudioClip* pc = fl::findClip(c.project(), c.selectedClip());
            check(c.clips().size() == before + 2, "Paste adds a clip");
            check(pc && pc->lane == 1 && std::abs(pc->startS - 2 * lane1.lengthS) < 1e-6,
                  QString("pasted at the playhead's lane, after the two clips there (%1 s)").arg(pc ? pc->startS : -1));
            check(c.undoText() == "Paste clip", "undo: \"" + c.undoText() + "\"");
            tl->fitAll();
            wait(800);
            wave->repaint();
            wave->grab().save(base + "_clips.png");
            c.undo();
            c.undo();
            check(c.clips().size() == before, "two Ctrl+Z take both copies away");
        }
        report << (ok ? "RESULT ok" : "RESULT FAILED");
    }
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
    QApplication::exit(ok ? 0 : 1);
}

// The piano roll's Shift+drag where two notes meet (FL Studio), with real mouse events in a new
// project: a note ending on beat 3 and one starting there; Shift on the edge between them
// shows the split cursor, a Shift+drag to beat 4 moves the meeting point (the first note
// ends there, the second starts there and keeps its end; <png>_drag.png mid-drag), one undo
// step; Shift+drag on a note's middle still copies it. Screenshot <png>. RESULT ok or FAILED in
// the log, exit code 1 on failure.
void runJunctionSmoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    using namespace fl::ui;
    using fl::kPPQ;
    QStringList report;
    bool ok = true;
    auto check = [&](bool cond, const QString& what) {
        report << QString(cond ? "ok      " : "FAILED  ") + what;
        ok = ok && cond;
    };
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto mouse = [](QWidget* t, QEvent::Type type, QPointF pos, Qt::MouseButton b, Qt::MouseButtons bs,
                    Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QMouseEvent ev(type, pos, t->mapToGlobal(pos), b, bs, mods);
        QApplication::sendEvent(t, &ev);
        QApplication::processEvents();
    };
    const QString base = png.left(png.size() - 4);
    c.newProject();
    TabPane* pane = w.tabPane();
    pane->setView(TabPane::PianoRoll);
    wait(400);
    auto* roll = w.findChild<PianoRollView*>();
    if (!roll) {
        report << "FAILED  no piano roll" << "RESULT FAILED";
    } else {
        const int mid = (roll->topVisiblePitch() + roll->bottomVisiblePitch()) / 2;
        std::string a, b;
        c.edit("Smoke notes", [&](fl::Project& p) {
            a = fl::addPitchNote(p, 0, mid, 2 * kPPQ);
            b = fl::addPitchNote(p, 2 * kPPQ, mid + 2, 2 * kPPQ);
        });
        c.clearSelection();
        wait(1000);  // a cold start: let the view settle (scroll, layout) before measuring
        const fl::TabNote* nb = fl::findNote(c.project(), b);
        const QRectF bb = roll->noteBox(*nb);
        const double jx = roll->xAtTick(2 * kPPQ);
        check(bb.width() > 30, QString("the notes are wide enough to grab (%1 px)").arg(bb.width()));
        const QPointF at(jx + 1, bb.center().y());
        mouse(roll, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, Qt::ShiftModifier);
        check(roll->cursor().shape() == Qt::SplitHCursor, "Shift over the meeting point: the split cursor");
        mouse(roll, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
        const QPointF to(roll->xAtTick(3 * kPPQ), bb.center().y());  // measured after the press
        mouse(roll, QEvent::MouseMove, (at + to) / 2, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        mouse(roll, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        roll->repaint();
        roll->grab().save(base + "_drag.png");
        check(fl::findNote(c.project(), a)->endTick() == 2 * kPPQ, "while dragging nothing is changed yet (only drawn)");
        mouse(roll, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
        const fl::TabNote* na = fl::findNote(c.project(), a);
        nb = fl::findNote(c.project(), b);
        check(na && na->endTick() == 3 * kPPQ, QString("the first note ends at beat 4 (tick %1)").arg(na ? na->endTick() : -1));
        check(nb && nb->startTick == 3 * kPPQ && nb->endTick() == 4 * kPPQ,
              QString("the second starts there and keeps its end (%1-%2)").arg(nb ? nb->startTick : -1).arg(nb ? nb->endTick() : -1));
        check(c.project().notes.size() == 2, "no note was copied");
        check(c.undoText() == "Move where notes meet", "undo: \"" + c.undoText() + "\"");
        roll->repaint();
        roll->grab().save(png);
        c.undo();
        check(fl::findNote(c.project(), a)->endTick() == 2 * kPPQ && fl::findNote(c.project(), b)->startTick == 2 * kPPQ,
              "one Ctrl+Z puts the meeting point back");
        // Shift+drag on the middle of a note still copies it.
        const QRectF ab = roll->noteBox(*fl::findNote(c.project(), a));
        const QPointF body = ab.center();
        mouse(roll, QEvent::MouseButtonPress, body, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
        mouse(roll, QEvent::MouseMove, body + QPointF(0, -roll->noteBox(*fl::findNote(c.project(), a)).height() * 4), Qt::NoButton,
              Qt::LeftButton, Qt::ShiftModifier);
        mouse(roll, QEvent::MouseButtonRelease, body + QPointF(0, -ab.height() * 4), Qt::LeftButton, Qt::NoButton,
              Qt::ShiftModifier);
        check(c.project().notes.size() == 3, QString("Shift+drag on a note's middle still copies it (%1 notes)").arg(c.project().notes.size()));

        // The playhead snaps to the grid in the ruler (Alt: free).
        const fl::TempoMap& tm = c.project().tempoMap;
        const double raw = tm.ticksToSeconds(2.0 * kPPQ + 0.37 * kPPQ);
        const QPointF ruler(roll->xAtTick(static_cast<fl::Tick>(2 * kPPQ + 0.37 * kPPQ)), 6.0);
        mouse(roll, QEvent::MouseButtonPress, ruler, Qt::LeftButton, Qt::LeftButton);
        mouse(roll, QEvent::MouseButtonRelease, ruler, Qt::LeftButton, Qt::NoButton);
        const double snappedTicks = tm.secondsToTicks(c.positionS());
        const double step = kPPQ / 4.0;  // the grid is at least as fine as 1/16 in a new project
        check(std::abs(snappedTicks - std::round(snappedTicks / (kPPQ / 32.0)) * (kPPQ / 32.0)) < 0.5 &&
                  std::abs(c.positionS() - raw) > 1e-3 && std::abs(snappedTicks - (2 * kPPQ + 0.37 * kPPQ)) <= step,
              QString("a click in the ruler puts the playhead on the grid (tick %1, the mouse at %2)")
                  .arg(snappedTicks, 0, 'f', 1).arg(2 * kPPQ + 0.37 * kPPQ, 0, 'f', 1));
        mouse(roll, QEvent::MouseButtonPress, ruler, Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        mouse(roll, QEvent::MouseButtonRelease, ruler, Qt::LeftButton, Qt::NoButton, Qt::AltModifier);
        check(std::abs(c.positionS() - raw) < 0.01, QString("with Alt it goes where the mouse is (%1 s, mouse %2 s)")
                                                       .arg(c.positionS(), 0, 'f', 3).arg(raw, 0, 'f', 3));
        report << (ok ? "RESULT ok" : "RESULT FAILED");
    }
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
    QApplication::exit(ok ? 0 : 1);
}

// Round 21 in a new project, with a simulated input and real mouse events (Description.md
// "Runde 21"):
//  1. no range: a take recorded in the Page view - the page grows with it, so the live notes
//     sit in their own bars (not piled at the end); it shrinks back afterwards;
//  2. a marked range with the loop on, the playhead outside it: the take starts at the range
//     and every pass becomes a clip on its own lane (the last full one heard); the piano roll
//     shows the live notes; afterwards the faded notes wait while the "Transcribing" band
//     runs, and go when the notes come;
//  3. the loop off: the take stops by itself at the range's end;
//  4. warp markers on that take: three double-clicks, the middle one dragged with Alt (the
//     speeds on each side shown), one undo step; a double-click on a marker removes it.
// Screenshots: <png>_page.png, <png>_roll.png, <png>_transcribing.png, <png>_warp.png and <png>.
// The record settings are put back. RESULT ok or FAILED in the log, exit code 1 on failure.
void runRound21Smoke(fl::ui::Controller& c, fl::ui::MainWindow& w, const QString& png, const QString& log) {
    using namespace fl::ui;
    QStringList report;
    bool ok = true;
    auto check = [&](bool cond, const QString& what) {
        report << QString(cond ? "ok      " : "FAILED  ") + what;
        ok = ok && cond;
    };
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto waitFor = [&](const std::function<bool()>& cond, int timeoutMs) {
        QElapsedTimer t;
        t.start();
        while (!cond() && t.elapsed() < timeoutMs) wait(40);
        return cond();
    };
    auto mouse = [](QWidget* t, QEvent::Type type, QPointF pos, Qt::MouseButton b, Qt::MouseButtons bs,
                    Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QMouseEvent ev(type, pos, t->mapToGlobal(pos), b, bs, mods);
        QApplication::sendEvent(t, &ev);
    };
    auto click = [&](QWidget* t, QPointF pos) {
        mouse(t, QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton);
        mouse(t, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
        QApplication::processEvents();
    };
    auto doubleClick = [&](QWidget* t, QPointF pos) {
        click(t, pos);
        mouse(t, QEvent::MouseButtonDblClick, pos, Qt::LeftButton, Qt::LeftButton);
        mouse(t, QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton);
        QApplication::processEvents();
    };
    const QString base = png.left(png.size() - 4);
    Recorder* rec = c.recorder();
    auto* wave = w.findChild<WaveformView*>();
    QToolButton* button = w.findChild<QToolButton*>("recordButton");
    TabPane* pane = w.tabPane();
    TimelineModel* tl = w.timelineModel();
    if (!wave || !button || !pane || !tl) {
        QApplication::exit(1);
        return;
    }
    const int savedCount = rec->countInBars();
    const bool savedAnalyze = rec->analyzeAfter();
    rec->setCountInBars(0);
    auto record = [&] { click(button, QPointF(button->width() * 0.3, button->height() / 2.0)); };
    const auto& tm = [&c]() -> const fl::TempoMap& { return c.project().tempoMap; };

    // ---- 1. the page grows while a take is recorded
    c.setLoopRange(std::nullopt);
    c.seek(0.0);
    pane->setView(TabPane::PageMode);
    wait(300);
    PageView* page = pane->pageView();
    const fl::Tick pageEndBefore = page->layout() ? page->layout()->endTick() : 0;
    rec->setAnalyzeAfter(false);
    rec->simulateInput(pluckedInput(14.0), 44100);
    record();
    check(waitFor([&] { return rec->state() == Recorder::State::Recording; }, 3000), "1: recording");
    wait(7000);
    {
        const auto live = rec->liveNotes();
        const fl::Tick at = static_cast<fl::Tick>(tm().secondsToTicks(c.transportPositionS()));
        const fl::Tick end = page->layout() ? page->layout()->endTick() : 0;
        check(end >= at, QString("1: the page reaches the take (bars to tick %1, the song at %2; %3 before)").arg(end).arg(at).arg(pageEndBefore));
        std::set<std::pair<int, int>> places;  // page and x (0.1 mm) of each live note
        for (const fl::LiveNote& n : live)
            if (const auto pos = page->layout()->position(static_cast<fl::Tick>(tm().secondsToTicks(n.onsetS)), n.position.string))
                places.insert({pos->page, static_cast<int>(pos->x * 10 + pos->top * 1000)});
        check(live.size() >= 6 && places.size() >= live.size() * 2 / 3,
              QString("1: %1 live notes in %2 different places (not piled at the end)").arg(live.size()).arg(places.size()));
        page->repaint();
        w.grab().save(base + "_page.png");
    }
    record();
    check(waitFor([&] { return !rec->active(); }, 3000), "1: stopped");
    c.undo();
    wait(300);
    check(page->layout() && page->layout()->endTick() <= std::max<fl::Tick>(pageEndBefore, tm().timeSignature().ticksPerBar()),
          QString("1: the page is back to its own length after the take (%1)").arg(page->layout() ? page->layout()->endTick() : -1));

    // ---- 2. a marked range, the loop on: the take starts at the range, one lane per pass
    pane->setView(TabPane::PianoRoll);
    c.setLoopRange(std::make_pair(2.0, 6.0));
    c.setLoopEnabled(true);
    c.seek(0.5);
    rec->setAnalyzeAfter(true);
    rec->simulateInput(pluckedInput(14.0), 44100);
    record();
    check(waitFor([&] { return rec->state() == Recorder::State::Recording; }, 3000), "2: recording");
    wait(500);
    check(std::abs(rec->takeStartS() - 2.0) < 1e-9, QString("2: the take starts at the range (%1 s), not at the playhead (0.5 s)").arg(rec->takeStartS()));
    const double ph = c.transportPositionS();
    check(ph >= 2.0 && ph < 6.0, QString("2: the playhead runs in the range (%1 s)").arg(ph, 0, 'f', 2));
    check(waitFor([&] { return rec->pass() >= 2; }, 12000), "2: the loop went round twice (pass 3 recording)");
    wait(1300);
    {
        const auto live = rec->liveNotes();
        bool inRange = !live.empty();
        for (const fl::LiveNote& n : live) inRange = inRange && n.onsetS >= 2.0 - 1e-6 && n.onsetS < 6.0;
        check(inRange, QString("2: %1 live notes of this pass, all in the range").arg(live.size()));
        PianoRollView* roll = pane->pianoRoll();
        bool inView = true;
        for (const fl::LiveNote& n : live) inView = inView && n.pitch <= roll->topVisiblePitch() && n.pitch >= roll->bottomVisiblePitch();
        check(inView, QString("2: the piano roll shows them (rows %1-%2)").arg(roll->bottomVisiblePitch()).arg(roll->topVisiblePitch()));
        pane->pianoRoll()->repaint();
        w.grab().save(base + "_roll.png");
    }
    const size_t clipsBefore = c.clips().size();
    record();
    check(waitFor([&] { return !rec->active(); }, 3000), "2: stopped");
    {
        std::vector<fl::AudioClip> passes;
        for (const fl::AudioClip& x : c.clips())
            if (std::abs(x.startS - 2.0) < 1e-6) passes.push_back(x);
        std::set<int> lanes;
        int heard = 0;
        for (const fl::AudioClip& x : passes) {
            lanes.insert(x.lane);
            heard += !x.muted;
        }
        check(passes.size() == 3 && lanes.size() == 3 && heard == 1 && clipsBefore == 0,
              QString("2: %1 passes on %2 lanes, %3 heard").arg(passes.size()).arg(lanes.size()).arg(heard));
        check(c.undoText().contains("loop", Qt::CaseInsensitive), "2: one undo step: " + c.undoText());
        check(!rec->pendingNotes().empty(), QString("2: %1 faded notes wait for the transcription").arg(rec->pendingNotes().size()));
    }
    check(waitFor([&] { return c.analysisRunning(); }, 10000), "2: the take is transcribed");
    if (c.analysisRunning()) {
        const auto span = c.analysisSpan();
        check(span.first >= 2.0 - 1e-6 && span.second <= 6.0 + 1e-6,
              QString("2: the band covers the heard pass (%1-%2 s)").arg(span.first, 0, 'f', 2).arg(span.second, 0, 'f', 2));
        wait(700);
        w.grab().save(base + "_transcribing.png");
    }
    check(waitFor([&] { return !c.analysisRunning(); }, 120000), "2: transcription done");
    wait(200);
    check(rec->pendingNotes().empty(), "2: the faded notes went with the transcription");
    int transcribed = 0;
    for (const fl::TabNote& n : c.project().notes) transcribed += n.onsetS >= 2.0 && n.onsetS < 6.0;
    check(transcribed > 0, QString("2: %1 notes transcribed in the range").arg(transcribed));

    // ---- 3. the loop off: the take ends with the range
    c.setLoopRange(std::make_pair(2.0, 5.0));
    c.setLoopEnabled(false);
    c.seek(0.0);
    rec->setAnalyzeAfter(false);
    rec->armLane(c.laneCount());  // a new lane
    rec->simulateInput(pluckedInput(10.0), 44100);
    record();
    check(waitFor([&] { return rec->state() == Recorder::State::Recording; }, 3000), "3: recording");
    check(waitFor([&] { return !rec->active(); }, 8000), "3: stopped by itself at the range's end");
    const fl::AudioClip* take = nullptr;
    for (const fl::AudioClip& x : c.project().clips)
        if (x.id == c.selectedClip()) take = &x;
    check(take && std::abs(take->startS - 2.0) < 1e-6 && std::abs(take->lengthS - 3.0) < 0.06,
          take ? QString("3: the take is 2.00-%1 s").arg(take->endS(), 0, 'f', 2) : QString("3: no take"));
    rec->armLane(rec->armedLane());  // disarm

    // ---- 4. warp markers with the mouse
    if (take) {
        const fl::AudioClip clip = *take;
        tl->setPixelsPerSecond(160, 0.0);
        tl->setScroll(1.0);
        wait(200);
        const QRectF box = wave->clipBox(clip);
        const double y = box.bottom() - 6;
        auto x = [&](double t) { return tl->xForTime(t); };
        for (double t : {2.5, 4.5, 3.5}) doubleClick(wave, QPointF(x(t), y));
        auto now = [&]() -> fl::AudioClip {
            for (const fl::AudioClip& k : c.project().clips)
                if (k.id == clip.id) return k;
            return {};
        };
        check(now().warp.size() == 3, QString("4: three warp markers by double-click (%1)").arg(now().warp.size()));
        const QPointF from(x(3.5), y), to(x(3.8), y);
        mouse(wave, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        for (int i = 1; i <= 6; ++i)
            mouse(wave, QEvent::MouseMove, from + (to - from) * (i / 6.0), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        wave->repaint();
        wave->grab().save(base + "_warp.png");
        mouse(wave, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, Qt::AltModifier);
        QApplication::processEvents();
        const fl::AudioClip warped = now();
        const bool moved = warped.warp.size() == 3 && std::abs(warped.startS + warped.warp[1].timeS - 3.8) < 0.02 &&
                           std::abs(warped.warp[1].sourceS - 1.5) < 0.02;
        check(moved, QString("4: the middle marker dragged to %1 s, still on the audio at 1.50 s of the take")
                         .arg(warped.warp.size() == 3 ? warped.startS + warped.warp[1].timeS : -1, 0, 'f', 3));
        check(c.undoText() == "Warp clip", "4: one undo step: " + c.undoText());
        doubleClick(wave, QPointF(x(4.5), y));
        check(now().warp.size() == 2, "4: a double-click on a marker removes it");
        c.undo();
        check(now().warp.size() == 3, "4: undo brings it back");
        wait(300);
    }
    w.grab().save(png);

    rec->setCountInBars(savedCount);
    rec->setAnalyzeAfter(savedAnalyze);
    c.setLoopRange(std::nullopt);
    report << (ok ? "RESULT ok" : "RESULT FAILED");
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
    QApplication::exit(ok ? 0 : 1);
}

// View > Theme and accent colour: opens the dialog from its menu action and clicks theme
// pictures and accent swatches with real mouse events. Checks that the window follows, that
// each theme remembers its own accent, that the theme's own swatch forgets the choice again,
// and that light themes offer their deeper shades. Screenshots: <png> (the window in Graphite
// with a green accent), <png>_dialog.png (the dialog then), <png>_light.png (Daylight in violet).
// Your theme and accent choices are put back. RESULT ok or FAILED in the log, exit code 1 on failure.
void runThemeSmoke(fl::ui::MainWindow& window, const QString& png, const QString& log) {
    fl::ui::MainWindow* const win = &window;
    using namespace fl::ui;
    const QString base = png.left(png.size() - 4);
    QSettings settings;
    const QVariant savedTheme = settings.value("ui/theme");
    std::map<QString, QVariant> savedAccents;
    settings.beginGroup("ui/accent");
    for (const QString& k : settings.childKeys()) savedAccents[k] = settings.value(k);
    settings.endGroup();
    settings.remove("ui/accent");  // every theme starts with its own accent

    auto report = std::make_shared<QStringList>();
    auto ok = std::make_shared<bool>(true);
    auto check = [report, ok](bool cond, const QString& what) {
        *report << QString(cond ? "ok      " : "FAILED  ") + what;
        *ok = *ok && cond;
    };
    auto finish = [report, ok, log, savedTheme, savedAccents] {
        QSettings s;
        s.remove("ui/accent");
        for (const auto& [k, v] : savedAccents) s.setValue("ui/accent/" + k, v);
        if (savedTheme.isValid()) s.setValue("ui/theme", savedTheme);
        else s.remove("ui/theme");
        *report << (*ok ? "RESULT ok" : "RESULT FAILED");
        if (!log.isEmpty()) {
            QFile f(log);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report->join('\n').toUtf8() + '\n');
        }
        QApplication::exit(*ok ? 0 : 1);
    };

    QAction* action = win->findChild<QAction*>("themeAction");
    check(action != nullptr, "View menu has 'Theme and accent colour...'");
    if (!action) return finish();
    action->trigger();
    QApplication::processEvents();
    auto* dialog = win->findChild<ThemeDialog*>();
    check(dialog && dialog->isVisible(), "the dialog opens");
    if (!dialog) return finish();
    dialog->move(win->geometry().right() - dialog->width() - 40, win->geometry().top() + 80);

    auto click = [dialog](const QString& name) {
        auto* target = dialog->findChild<QWidget*>(name);
        if (!target) return false;
        const QPointF pos = QRectF(target->rect()).center();
        for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent ev(type, pos, target->mapToGlobal(pos), Qt::LeftButton,
                           type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(target, &ev);
        }
        QApplication::processEvents();
        return true;
    };
    auto choice = [](const QString& theme, const QString& hue) {
        for (const AccentChoice& c : accentChoices(themePalette(theme)))
            if (c.name == hue) return c.color;
        return QColor();
    };
    auto swatchCount = [dialog] {
        int n = 0;
        for (QWidget* sw : dialog->findChildren<QWidget*>())
            if (sw->objectName().startsWith("accentSwatch:") && sw->isVisible()) ++n;
        return n;
    };

    // Each step runs after the previous one's 320 ms crossfade.
    auto steps = std::make_shared<std::vector<std::function<void()>>>();
    steps->push_back([=] {
        check(click("themeCard:Graphite") && colors().name == "Graphite", "a click on the Graphite picture switches to Graphite");
        check(colors().accent == themePalette("Graphite").accent, "Graphite has its own accent (blue)");
        check(swatchCount() == 11, QString("accent swatches shown: %1 (10 hues + custom)").arg(swatchCount()));
    });
    steps->push_back([=] {
        const QColor green = choice("Graphite", "Green");
        check(click("accentSwatch:Green") && colors().accent.rgb() == green.rgb(), "a click on Green makes it the accent " + green.name());
        check(qApp->styleSheet().contains(green.name()), "the style sheet uses it");
        check(QSettings().value("ui/accent/Graphite").toString() == green.name(), "it is saved for Graphite");
        check(contrastRatio(colors().onAccent, colors().accent) >= 4.5,
              QString("text on the accent: %1, contrast %2").arg(colors().onAccent.name()).arg(contrastRatio(colors().onAccent, colors().accent), 0, 'f', 1));
    });
    steps->push_back([=] {
        win->grab().save(png);
        dialog->grab().save(base + "_dialog.png");
        check(click("themeCard:Daylight") && colors().name == "Daylight", "a click on Daylight switches theme");
        check(colors().accent == themePalette("Daylight").accent, "Daylight keeps its own accent (the green was Graphite's)");
    });
    steps->push_back([=] {
        const QColor violet = choice("Daylight", "Violet");
        check(violet.lightnessF() < choice("Graphite", "Violet").lightnessF(), "a light theme offers a deeper violet than a dark one");
        check(click("accentSwatch:Violet") && colors().accent.rgb() == violet.rgb(), "Violet on Daylight: " + violet.name());
        check(colors().handleHover.rgb() == violet.rgb(), "the slider handle follows it (light theme)");
    });
    steps->push_back([=] {
        win->grab().save(base + "_light.png");
        check(click("themeCard:Graphite") && colors().accent.rgb() == choice("Graphite", "Green").rgb(),
              "back in Graphite: its green is remembered");
    });
    steps->push_back([=] {
        check(click("accentSwatch:Blue") && colors().accent == themePalette("Graphite").accent,
              "a click on the theme's own swatch (Blue) restores the original accent");
        check(!QSettings().contains("ui/accent/Graphite"), "and forgets the choice");
    });
    steps->push_back([=] {
        check(click("themeCard:Charcoal") && colors().name == "Charcoal", "a click on Charcoal switches to it");
        check(colors().accent == QColor(0xff, 0x6b, 0x57), "Charcoal's accent is the app icon's coral #ff6b57");
        check(swatchCount() == 12, QString("accent swatches shown: %1 (its own coral, 10 hues, custom)").arg(swatchCount()));
        check(contrastRatio(colors().onAccent, colors().accent) >= 4.5,
              QString("text on the coral: contrast %1").arg(contrastRatio(colors().onAccent, colors().accent), 0, 'f', 1));
    });
    steps->push_back([=] {
        win->grab().save(base + "_charcoal.png");
        dialog->grab().save(base + "_charcoal_dialog.png");
    });
    steps->push_back(finish);
    auto run = std::make_shared<std::function<void(size_t)>>();
    *run = [steps, run](size_t i) {
        (*steps)[i]();
        if (i + 1 < steps->size()) QTimer::singleShot(500, [run, i] { (*run)(i + 1); });
    };
    QTimer::singleShot(300, [run] { (*run)(0); });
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
                                   "Developer: page layout for this run, e.g. condense=1,earlier=2,rows=4,rhythm=0 "
                                   "(your settings are put back)",
                                   "spec");
    QCommandLineOption smokeIcons("smoke-icons", "Developer: draw every toolbar icon (16, 24, 48 px) and the app icon to this PNG and quit",
                                  "png");
    for (auto* o : {&smokeImport, &smokeAnalyze, &smokeShot, &smokeSave, &smokePdf, &smokeLog, &smokeSize, &smokeSound,
                    &smokeGuitar, &smokeRecord, &smokeLayer, &smokeView, &smokeMidi, &smokeTheme, &smokeLayout, &smokeIcons}) {
        o->setFlags(QCommandLineOption::HiddenFromHelp);
        cli.addOption(*o);
    }
    cli.process(app);
    if (cli.isSet(smokeIcons)) {
        // An icon sheet: each glyph at 16, 24 and 48 px on the panel colour, then the app icon.
        const QStringList names = {"play", "pause", "stop", "loop", "metronome", "record", "new", "open", "save", "import",
                                   "analyze", "transcribe", "undo", "redo", "pdf", "midi", "video", "zoom-in", "zoom-out",
                                   "fit", "follow", "expand", "lock", "page", "timeline", "pianoroll", "paper", "hammer",
                                   "pull", "slide", "bend", "harmonic", "letring", "legato", "alike", "warp", "compact",
                                   "delete", "chord", "scissors", "layers", "song", "tuning", "tempo", "fingering",
                                   "confidence", "mute", "velocity", "return"};
        const int cols = 7, cellW = 150, cellH = 84;
        const int rows = (static_cast<int>(names.size()) + cols - 1) / cols;
        QImage sheet(cols * cellW, rows * cellH + 150, QImage::Format_ARGB32_Premultiplied);
        sheet.fill(fl::ui::colors().panel);
        QPainter p(&sheet);
        p.setPen(fl::ui::colors().textMuted);
        p.setFont(fl::ui::uiFont(8));
        for (int i = 0; i < names.size(); ++i) {
            const int x = (i % cols) * cellW + 10, y = (i / cols) * cellH + 8;
            const QIcon ic = fl::ui::icon(names[i]);
            p.drawPixmap(x, y + 32, ic.pixmap(16, 16));
            p.drawPixmap(x + 24, y + 28, ic.pixmap(24, 24));
            p.drawPixmap(x + 56, y + 4, ic.pixmap(48, 48));
            p.drawText(QRect(x, y + 56, cellW - 12, 16), Qt::AlignLeft, names[i]);
        }
        int ax = 10;
        for (int s : {16, 24, 32, 48, 64, 128}) {
            p.drawImage(ax, rows * cellH + 10 + (128 - s), fl::ui::appIconImage(s));
            ax += s + 16;
        }
        p.end();
        return sheet.save(cli.value(smokeIcons)) ? 0 : 1;
    }
    if (cli.isSet(smokeLayout)) {
        // The page layout for this run only: the user's choices come back when it quits.
        const fl::ui::PageLayoutSettings saved = fl::ui::PageLayoutSettings::load();
        fl::ui::PageLayoutSettings l = saved;
        for (const QString& kv : cli.value(smokeLayout).split(',', Qt::SkipEmptyParts)) {
            const QString k = kv.section('=', 0, 0).trimmed();
            const int v = kv.section('=', 1, 1).toInt();
            if (k == "condense") l.condenseRepeats = v != 0;
            else if (k == "rows") l.barsPerRow = v;
            else if (k == "rhythm") l.rhythm = v != 0;
            else if (k == "earlier") l.earlierSections = v;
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
        // The sound controls live in the side panel: a shot of the whole window and one of the
        // side column (<png>_side.png). With --smoke-log, a knob drag and an envelope-zone drag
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
                if (!log.isEmpty()) lines = runSoundSmoke(controller, window, png);
                QTimer::singleShot(700, &window, [&window, png, log, base, lines, theme, savedTheme] {
                    window.grab().save(png);
                    QScrollArea* side = window.findChild<QScrollArea*>("dockScroll");
                    if (side) side->widget()->grab().save(base + "_side.png");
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
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "round20") {
        // Round 20: remembered note length, Ctrl+Left/Right along the grid (runRound20Smoke).
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(600, &window, [&window, &controller, png, log] { runRound20Smoke(controller, window, png, log); });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "round21") {
        // Round 21: loop recording, the page growing live, the transcribing band, warp markers.
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(600, &window, [&window, &controller, png, log] { runRound21Smoke(controller, window, png, log); });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "junction") {
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(600, &window, [&window, &controller, png, log] { runJunctionSmoke(controller, window, png, log); });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "lanemute") {
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(600, &window, [&window, &controller, png, log] { runLaneMuteSmoke(controller, window, png, log); });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "compact") {
        // Compact and Select Alike in a new project (runCompactSmoke).
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(600, &window, [&window, &controller, png, log] { runCompactSmoke(controller, window, png, log); });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "theme") {
        // The theme dialog: theme pictures and accent swatches clicked (runThemeSmoke).
        const QString path = cli.positionalArguments().isEmpty() ? QString()
                                                                 : QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, path, png, log] {
            if (!path.isEmpty()) window.openFromCommandLine(path);
            QTimer::singleShot(path.isEmpty() ? 300 : 2000, &window, [&window, png, log] { runThemeSmoke(window, png, log); });
        });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "round19" && !cli.positionalArguments().isEmpty()) {
        // Round 19: quick sound changes, the page keeping its place, the page shadow, preset buttons.
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, png, log] {
            window.openFromCommandLine(path);
            QTimer::singleShot(2500, &window, [&window, &controller, png, log] { runRound19Smoke(controller, window, png, log); });
        });
    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "round18" && !cli.positionalArguments().isEmpty()) {
        // Round 18: flags, delay modes, a video, expanding without a recording (runRound18Smoke).
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, png, log] {
            window.openFromCommandLine(path);
            QTimer::singleShot(2500, &window, [&window, &controller, png, log] { runRound18Smoke(controller, window, png, log); });
        });

    } else if (cli.isSet(smokeView) && cli.value(smokeView) == "panels" && !cli.positionalArguments().isEmpty()) {
        // Round 15: the project bar's popups, mute, the Note height bar, the "+" row while a
        // clip is dragged and a first piano-roll note (runPanelsSmoke).
        const QString path = QDir::fromNativeSeparators(cli.positionalArguments().first());
        const QString png = cli.value(smokeShot), log = cli.value(smokeLog);
        QTimer::singleShot(0, &window, [&window, &controller, path, png, log] {
            window.openFromCommandLine(path);
            QTimer::singleShot(1800, &window, [&window, &controller, png, log] { runPanelsSmoke(controller, window, png, log); });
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
                QWidget* transport = window.findChild<QWidget*>("projectBar");
                QToolButton* exportButton = window.findChild<QToolButton*>("exportButton");
                const bool inTransport = exportButton && transport && transport->isAncestorOf(exportButton) &&
                                         button("&Undo") && transport->isAncestorOf(button("&Undo"));
                report << QString("main toolbar gone=%1, export/undo in the project bar=%2, export enabled=%3")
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
                        QWidget* transport = window.findChild<QWidget*>("projectBar");
                        auto* exportButton = window.findChild<QToolButton*>("exportButton");
                        report << QString("1280 px window (got %1 px): project bar %2 px wide, needs at least %3 px (fits=%4), "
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
