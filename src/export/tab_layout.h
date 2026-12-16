#pragma once
// Page layout and engraving of tablature on A4 pages.
//
// One implementation serves both the PDF export and the on-screen page view, so
// the page view shows exactly what will be printed. Layout units are millimetres
// on an A4 page (210 x 297). Painting scales them to any device.
//
// Engraving follows common printed-tab conventions: six lines with a TAB clef,
// fret numbers knocked out of the lines, stems/beams/flags below the staff,
// bar numbers, h/p slurs with a letter, slide lines, bend arrows ("full", "1/2"),
// natural harmonics as <12> and "let ring" with a dashed extender. With condenseRepeats,
// bars that print alike are written once between repeat signs (tab/repeats.h).

#include <QColor>
#include <functional>
#include <optional>
#include <vector>

#include "core/project.h"
#include "tab/repeats.h"
#include "tab/rhythm.h"

class QPainter;

namespace fl {

struct LayoutOptions {
    int firstBar = 0;  // 0-based, inclusive
    int lastBar = -1;  // inclusive; -1 = last bar
    bool header = true;
    bool condenseRepeats = false;  // Compact: |: :| for passages that repeat (tab/repeats.h)
    int repeatTolerance = 0;       // notes a folded bar may differ in (0 = exactly alike)
    // Compact: a section that comes back later is written out, marked "= bars 9-12", or
    // replaced by a short "play bars 9-12" bar.
    EarlierSections earlierSections = EarlierSections::Mark;
    bool alikeTags = false;        // Compact on screen: find the bars that almost repeat (alikeTags())
    int barsPerRow = 0;            // bars in each row (system); 0 = as many as fit (flowing)
    bool rhythm = true;            // note values (stems, beams, rests) under the staff; off: fret numbers only
    Tick minEndTick = 0;           // the bars reach at least this far (a take being recorded)
};

struct EngraveStyle {
    QColor paper{255, 255, 255};
    QColor ink{0, 0, 0};
    QColor staff{70, 70, 70};
    QColor muted{90, 90, 90};
    QColor faint{120, 120, 120};
    QColor pageBorder{0, 0, 0, 0};          // transparent = no border
    std::function<QColor(const TabNote&)> noteInk;        // default: ink
    std::function<QColor(const TabNote&)> noteHighlight;  // box behind the number; transparent = none
};

class TabLayout {
public:
    static constexpr double kPageW = 210.0, kPageH = 297.0;

    // notes: the notes to engrave (any order; typically visibleNotes(project)).
    TabLayout(const Project& project, std::vector<TabNote> notes, const LayoutOptions& options = {});

    int pageCount() const { return static_cast<int>(pages_.size()); }
    int barCount() const { return static_cast<int>(measureIdx_.size()); }  // printed bars
    Tick endTick() const { return measures_.empty() ? 0 : measures_.back().end; }  // where the last bar ends
    int songBarCount() const { return lastBar_ - firstBar_ + 1; }        // bars of the range played
    const std::vector<PrintedBar>& printed() const { return printed_; }
    int systemCount() const { return static_cast<int>(systems_.size()); }
    const std::vector<TabNote>& notes() const { return notes_; }

    // Paints one page with its top-left at the painter origin; pxPerMm scales mm to device units.
    void paintPage(QPainter& p, int page, double pxPerMm, const EngraveStyle& style) const;

    struct NoteBox {
        size_t note = 0;  // index into notes()
        int page = 0;
        double x = 0, y = 0;  // centre (mm)
        double w = 0;         // width of the number (mm)
    };
    const std::vector<NoteBox>& noteBoxes() const { return boxes_; }

    struct PagePos {
        int page = 0;
        double x = 0, y = 0;         // mm
        double top = 0, bottom = 0;  // staff top/bottom of the system (mm)
    };
    // Where a musical position lies on the pages (interpolated between events). With condensed
    // repeats a bar of a later pass lies in the printed bar it repeats, so the playhead goes
    // back to the repeat sign.
    std::optional<PagePos> position(double ticks, int string = 1) const;
    // The position in the printed bars: ticks of a later pass of a condensed repeat are moved
    // to the bar that is printed for it (unchanged otherwise).
    double printedTicks(double ticks) const;

    // Sections written out again (EarlierSections::Mark), one mark per run in a row: the bars
    // x0..x1 play the earlier bars ofFirst..ofLast (0-based song bars) again. Printed.
    struct SectionMark {
        int page = 0;
        double x0 = 0, x1 = 0, top = 0;  // mm, the staff top of the row
        int ofFirst = 0, ofLast = 0;
    };
    const std::vector<SectionMark>& sectionMarks() const { return marks_; }

    // Compact on screen (alikeTags): a bar that almost repeats an earlier one, so it does not
    // fold. The tag sits over the bar's top right corner; the differing notes are indices into
    // notes() (in the bar and in the bar it is like).
    struct AlikeTag {
        int bar = 0, like = 0;  // 0-based song bars
        int page = 0;
        double x = 0, y = 0;  // mm: the tag's right end, above the staff
        std::vector<size_t> differs, differsInLike;
        int count = 0;        // notes that differ (0: only a technique or a note value)
    };
    const std::vector<AlikeTag>& alikeTags() const { return tags_; }
    // Musical position (ticks, not snapped) and string under a point on a page.
    std::optional<std::pair<double, int>> hit(int page, double xMm, double yMm, double* rowEndTicks = nullptr) const;

    double lineSpacing() const { return kLine; }

private:
    static constexpr double kLine = 2.4;  // string spacing (mm)

    struct LaidEvent {
        size_t event = 0;  // index in the measure
        double x = 0;      // stem/number centre
    };
    struct LaidMeasure {
        size_t measure = 0;  // index into measures_
        PrintedBar bar;      // repeat signs and endings
        double x0 = 0, x1 = 0;
        std::vector<LaidEvent> events;
    };
    struct System {
        int page = 0;
        double top = 0;  // staff top (mm)
        double x0 = 0, xEnd = 0, contentX = 0;
        bool showTimeSig = false;
        bool last = false;
        std::vector<LaidMeasure> measures;
    };
    struct Page {
        std::vector<size_t> systems;
    };

    void layout(const LayoutOptions& o);
    double staffH() const { return kLine * (strings_ - 1); }

    Project meta_;  // title, instrument and tempo of the engraved project
    std::vector<TabNote> notes_;
    std::vector<Measure> measures_;
    std::vector<size_t> measureIdx_;
    std::vector<PrintedBar> printed_;  // parallel to measureIdx_
    std::vector<System> systems_;
    std::vector<Page> pages_;
    std::vector<NoteBox> boxes_;
    std::vector<std::pair<int, int>> laidOf_;  // per song bar: (system, bar in it) where it is printed
    std::vector<SectionMark> marks_;
    std::vector<AlikeTag> tags_;
    std::vector<int> numbered_;  // song bars that get their number printed (a section refers to them)
    int strings_ = 6;
    int firstBar_ = 0, lastBar_ = 0;
    bool header_ = true;
    bool rhythm_ = true;
    double rhythmDepth_ = 9.0;  // room under the staff: stems and beams, or a small gap without them
};

}  // namespace fl
