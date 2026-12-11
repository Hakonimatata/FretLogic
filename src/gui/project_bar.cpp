#include "gui/project_bar.h"

#include <QAction>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QPropertyAnimation>
#include <QScreen>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/motion.h"
#include "gui/panels.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {

QToolButton* barButton(const QString& iconName, const QString& tip) {
    auto* b = new QToolButton;
    setIcon(b, iconName);
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);  // Space keeps playing and pausing
    return b;
}

QToolButton* actionButton(QAction* a) {
    auto* b = new QToolButton;
    b->setDefaultAction(a);  // the tooltip follows the action ("Undo Trim clip")
    b->setIconSize(QSize(18, 18));
    b->setAutoRaise(true);
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

QFrame* vline() {
    auto* f = new QFrame;
    f->setFixedWidth(1);
    f->setObjectName("vline");  // coloured by the theme
    return f;
}

}  // namespace

// ------------------------------------------------------------------ SettingsPopup

SettingsPopup::SettingsPopup(QWidget* page, QToolButton* anchor)
    : QFrame(anchor->window(), Qt::Popup), anchor_(anchor) {
    setObjectName("settingsPopup");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_NoMouseReplay);  // a click on the button that opened it only closes it
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSizeConstraint(QLayout::SetFixedSize);  // follows the page (Advanced folding open)
    page->setParent(this);
    v->addWidget(page);
    page->show();
}

void SettingsPopup::popup() {
    adjustSize();
    const QWidget* under = alignTo_ ? alignTo_ : anchor_;
    QPoint at = under->mapToGlobal(QPoint(0, under->height() + 3));
    if (const QScreen* s = under->screen()) {
        const QRect area = s->availableGeometry();
        at.setX(std::clamp(at.x(), area.left(), std::max(area.left(), area.right() - width())));
        if (at.y() + height() > area.bottom()) at.setY(std::max(area.top(), area.bottom() - height()));
    }
    move(at);
    const int ms = motion::duration(120);
    if (ms <= 0) {
        setWindowOpacity(1.0);
        show();
        return;
    }
    setWindowOpacity(0.0);
    show();
    auto* fade = new QPropertyAnimation(this, "windowOpacity", this);
    fade->setDuration(ms);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void SettingsPopup::hideEvent(QHideEvent* e) {
    QFrame::hideEvent(e);
    emit closed();
}

// ------------------------------------------------------------------ ProjectBar

ProjectBar::ProjectBar(Controller* c, QWidget* parent) : QFrame(parent), c_(c) {
    setObjectName("projectBar");
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(8, 3, 8, 3);
    layout_->setSpacing(4);

    // The settings pages (the former left panel); the panels themselves stay hidden.
    settings_ = new ProjectPanel(c_, this);
    TempoPanel* tempo = settings_->tempoPanel();
    song_ = addSettings("song", tr("Untitled"), tr("The song: its title, where it is saved and the recording"),
                        settings_->page(ProjectPanel::ProjectPage));
    layout_->addWidget(vline());
    tuning_ = addSettings("tuning", tr("Tuning"), tr("Tuning, capo and neck; FretLogic can suggest them from the notes"),
                          settings_->page(ProjectPanel::TuningPage));
    addSettings("tempo", tr("Tempo"), tr("Tempo (also tap tempo), timing, meter, grid and bar 1"), tempo->tempoPage());
    addSettings("fingering", tr("Fingering"), tr("Fingering style and position; re-optimize or unlock the fingering"),
                tempo->fingeringPage());
    addSettings("confidence", tr("Confidence"), tr("Note confidence: hide (and delete) the notes the analysis doubts"),
                settings_->page(ProjectPanel::ConfidencePage));
    layout_->addWidget(vline());

    // Timeline audio: import into the timeline, split clips, analyse what is selected.
    auto* import = barButton("import", tr("Import audio into the timeline (Ctrl+I) — a new lane when there is audio "
                                          "already.\nThen analyse all of it, a clip, a lane or a section you cut out."));
    connect(import, &QToolButton::clicked, this, &ProjectBar::importRequested);
    layout_->addWidget(import);
    split_ = barButton("scissors", tr("Split the clips under the playhead (S in the waveform).\n"
                                      "Only the selected lane, when one is selected."));
    connect(split_, &QToolButton::clicked, c_, [this] { c_->splitClips(); });
    layout_->addWidget(split_);
    analyze_ = barButton("analyze", QString());
    analyze_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    analyze_->setObjectName("analyzeScope");
    connect(analyze_, &QToolButton::clicked, c_, [this] { c_->analyzeSelection(); });
    // The arrow beside Analyze opens the transcription settings (chords or single notes, the note
    // model, techniques, tempo, the advanced thresholds) right under the button.
    analyzeMenu_ = barButton("chevron-down", tr("Transcription settings: chords or single notes, the note model, techniques,\n"
                                                "tempo and the advanced thresholds"));
    analyzeMenu_->setIconSize(QSize(12, 18));
    analyzeMenu_->setProperty("settingsName", "transcribe");
    analyzeMenu_->setCheckable(true);  // lit while its popup is open
    auto* transcription = new SettingsPopup(settings_->page(ProjectPanel::TranscriptionPage), analyzeMenu_);
    transcription->setAlignTo(analyze_);
    connect(analyzeMenu_, &QToolButton::clicked, this, [this, transcription] {
        analyzeMenu_->setChecked(true);
        transcription->popup();
    });
    connect(transcription, &SettingsPopup::closed, analyzeMenu_, [this] { analyzeMenu_->setChecked(false); });
    settingsButtons_.append(analyzeMenu_);
    popups_.append(transcription);
    auto* analyzePair = new QHBoxLayout;  // the arrow sits right against the button
    analyzePair->setSpacing(0);
    analyzePair->addWidget(analyze_);
    analyzePair->addWidget(analyzeMenu_);
    layout_->addLayout(analyzePair);
    makeCompactable(analyze_);
    layout_->addStretch(1);

    for (auto sig : {&Controller::projectChanged, &Controller::audioChanged, &Controller::clipSelectionChanged,
                     &Controller::analysisStarted, &Controller::fileChanged, &Controller::playbackSettingsChanged})
        connect(c_, sig, this, &ProjectBar::refresh);
    connect(c_, &Controller::analysisFinished, this, &ProjectBar::refresh);
    refresh();
}

QToolButton* ProjectBar::addSettings(const QString& icon, const QString& text, const QString& tip, QWidget* page) {
    auto* b = barButton(icon, tip);
    b->setObjectName("settingsButton");
    b->setProperty("settingsName", icon);  // not "icon": that is the button's own property
    b->setText(text);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setCheckable(true);  // lit while its popup is open
    auto* pop = new SettingsPopup(page, b);
    connect(b, &QToolButton::clicked, this, [b, pop] {
        b->setChecked(true);
        pop->popup();
    });
    connect(pop, &SettingsPopup::closed, b, [b] { b->setChecked(false); });
    layout_->addWidget(b);
    settingsButtons_.append(b);
    popups_.append(pop);
    makeCompactable(b);
    return b;
}

void ProjectBar::addWindowButtons(QAction* panel, const QList<QWidget*>& trailing) {
    for (QWidget* w : trailing) {
        layout_->addWidget(w);
        if (auto* b = qobject_cast<QToolButton*>(w); b && b->toolButtonStyle() == Qt::ToolButtonTextBesideIcon)
            makeCompactable(b);
    }
    layout_->addWidget(vline());
    layout_->addWidget(actionButton(panel));
    updateCompact();
}

QToolButton* ProjectBar::settingsButton(const QString& icon) const {
    for (QToolButton* b : settingsButtons_)
        if (b->property("settingsName").toString() == icon) return b;
    return nullptr;
}

SettingsPopup* ProjectBar::popupOf(QToolButton* b) const {
    const int i = static_cast<int>(settingsButtons_.indexOf(b));
    return i >= 0 ? popups_.value(i) : nullptr;
}

void ProjectBar::makeCompactable(QToolButton* b) {
    compactables_.append(b);
    // An explicit minimum lets the layout squeeze the button to its icon, so the window can
    // get narrower than the full row; updateCompact then drops the text.
    b->setMinimumWidth(b->iconSize().width() + 14);
    b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void ProjectBar::resizeEvent(QResizeEvent* e) {
    QFrame::resizeEvent(e);
    updateCompact();
}

void ProjectBar::updateCompact() {
    // The width the full row would need (measured from the compact one when compact).
    int full = layout_->sizeHint().width();
    if (compact_) {
        const QFontMetrics fm(font());
        for (QToolButton* b : compactables_) full += fm.horizontalAdvance(b->text()) + 8;
    }
    const bool want = full > width();
    if (want == compact_) return;
    compact_ = want;
    for (QToolButton* b : compactables_) b->setToolButtonStyle(want ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
}

void ProjectBar::refresh() {
    const Project& p = c_->project();
    // The song button carries the title; the tuning button the tuning and capo.
    QString title = QString::fromStdString(p.title).trimmed();
    if (title.isEmpty()) title = tr("Untitled");
    song_->setText(fontMetrics().elidedText(title, Qt::ElideRight, 180));
    song_->setToolTip(tr("%1 — the song: its title, where it is saved and the recording").arg(title));
    const Instrument& inst = p.instrument;
    QString tuning = QString::fromStdString(inst.tuning.name.empty() ? inst.tuning.describe() : inst.tuning.name);
    if (inst.capo > 0) tuning += tr(" · capo %1").arg(inst.capo);
    tuning_->setText(tuning);
    tuning_->setToolTip(tr("%1 (%2) — tuning, capo and neck; FretLogic can suggest them from the notes")
                            .arg(tuning, QString::fromStdString(inst.tuning.describe())));
    const bool has = c_->hasAudio();
    split_->setEnabled(has);
    analyze_->setEnabled(has && !c_->analysisRunning());
    analyze_->setText(c_->selectionScopeText());
    analyze_->setToolTip(tr("%1 — select a clip or a lane (click its name at the left), or right-drag a loop range\n"
                            "to analyse only that. Nothing selected: the whole recording.")
                             .arg(c_->selectionScopeText()));
    updateCompact();
}

}  // namespace fl::ui
