// FretLogic — application entry point.
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QAction>
#include <QFile>
#include <QFileInfo>
#include <QMouseEvent>
#include <QSettings>
#include <QTimer>
#include <QWheelEvent>
#include <QStatusBar>

#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#endif

#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/main_window.h"
#include "gui/midi_import_dialog.h"
#include "gui/piano_roll.h"
#include "gui/record_dialog.h"
#include "gui/tab_editor.h"
#include "gui/waveform_view.h"
#include "gui/sound_dialog.h"
#include "gui/tab_pane.h"
#include "gui/theme.h"

namespace {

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
    if (!log.isEmpty()) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(report.join('\n').toUtf8() + '\n');
    }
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
    QCommandLineOption smokeSound("smoke-sound-dialog", "Developer: screenshot the Sound window and quit", "png");
    QCommandLineOption smokeGuitar("smoke-guitar-model", "Developer: analyze with the guitar model");
    QCommandLineOption smokeRecord("smoke-record", "Developer: record 3 s with live notes, screenshot and quit", "png");
    QCommandLineOption smokeLayer("smoke-layer", "Developer: add this WAV as a take on a new lane and split", "wav");
    QCommandLineOption smokeMidi("smoke-midi", "Developer: import this MIDI file (dialog defaults), screenshot and quit", "mid");
    QCommandLineOption smokeView("smoke-view",
                                 "Developer: open the file in this view (timeline, page or piano), save --smoke-screenshot and quit",
                                 "view");
    for (auto* o : {&smokeImport, &smokeAnalyze, &smokeShot, &smokeSave, &smokePdf, &smokeLog, &smokeSize, &smokeSound,
                    &smokeGuitar, &smokeRecord, &smokeLayer, &smokeView, &smokeMidi}) {
        o->setFlags(QCommandLineOption::HiddenFromHelp);
        cli.addOption(*o);
    }
    cli.process(app);

    fl::ui::Controller controller;
    fl::ui::MainWindow window(&controller);
    if (cli.isSet(smokeSize)) {
        const QStringList wh = cli.value(smokeSize).split(QLatin1Char('x'));
        if (wh.size() == 2) window.resize(wh[0].toInt(), wh[1].toInt());
    }
    window.show();

    if (cli.isSet(smokeRecord)) {
        auto* dlg = new fl::ui::RecordDialog(&controller, &window);
        dlg->runSmokeTest(3.0, cli.value(smokeRecord), cli.value(smokeLog));
    } else if (cli.isSet(smokeSound)) {
        auto* dlg = new fl::ui::SoundDialog(&controller, &window);
        dlg->show();
        const QString png = cli.value(smokeSound);
        QTimer::singleShot(600, dlg, [dlg, png] {
            dlg->grab().save(png);
            QApplication::quit();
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
                                      : name == "piano" ? TabPane::PianoRoll
                                                        : TabPane::TimelineView);
            QTimer::singleShot(900, &window, [&window, &controller, png, saved, name, log] {
                if (name == "piano" && !log.isEmpty()) runPianoSelectionSmoke(controller, window, png, log);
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
