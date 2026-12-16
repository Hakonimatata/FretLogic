#include "export/tab_layout.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPaintDevice>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "core/pitch.h"

namespace fl {

namespace {

// Layout constants in millimetres.
constexpr double kMarginX = 15.0, kMarginTop = 14.0, kMarginBottom = 16.0;
constexpr double kRhythmDepth = 9.0;  // stems/beams below the staff
constexpr double kAbove = 5.0;        // room above the staff for bends, h/p letters, let ring
constexpr double kSystemGap = 6.0;
constexpr double kClefW = 8.0;
constexpr double kTimeSigW = 5.0;
constexpr double kHeaderH = 30.0;
constexpr double kFooterH = 8.0;
constexpr double kMeasurePad = 2.6;
constexpr double kRepeatSignW = 2.4;  // a repeat sign inside a bar (|: or :|)
constexpr double kReferenceW = 26.0;   // a "play bars 9-12" bar

double eventWidth(const RhythmEvent& e) {
    const double beats = static_cast<double>(e.duration) / static_cast<double>(kPPQ);
    return 3.2 + 6.0 * std::pow(std::max(beats, 0.125), 0.6);
}

// Drawing helper in millimetres for any paint device.
class Engraver {
public:
    Engraver(QPainter& p, double pxPerMm) : p_(p), k_(pxPerMm) {
        const QPaintDevice* d = p.device();
        dpi_ = d ? d->logicalDpiY() : 96.0;
    }
    double u(double mm) const { return mm * k_; }
    QPointF pt(double x, double y) const { return {u(x), u(y)}; }
    QPainter& painter() { return p_; }

    // A font whose size in points refers to the printed page, at any zoom.
    QFont font(double pt, bool bold = false, bool italic = false) const {
        QFont f("Arial");
        f.setPointSizeF(std::max(0.5, pt * 25.4 / 72.0 * k_ * 72.0 / dpi_));
        f.setBold(bold);
        f.setItalic(italic);
        return f;
    }

    void line(double x0, double y0, double x1, double y1, double w, const QColor& c, Qt::PenStyle style = Qt::SolidLine) {
        QPen pen(c, u(w));
        pen.setCapStyle(Qt::FlatCap);
        pen.setStyle(style);
        p_.setPen(pen);
        p_.drawLine(pt(x0, y0), pt(x1, y1));
    }

    // Returns the text width in mm.
    double text(double x, double y, const QString& s, const QFont& f, Qt::Alignment align, const QColor& c,
                const QColor* knockout = nullptr, const QColor* highlight = nullptr) {
        p_.setFont(f);
        const QFontMetricsF fm(f, p_.device());
        const double w = fm.horizontalAdvance(s), h = fm.ascent() - fm.descent() * 0.2;
        double px = u(x), py = u(y);
        if (align & Qt::AlignHCenter) px -= w / 2;
        if (align & Qt::AlignRight) px -= w;
        if (align & Qt::AlignVCenter) py += h / 2;
        const QRectF box(px - u(0.35), py - h - u(0.1), w + u(0.7), h + u(0.3));
        if (highlight && highlight->alpha() > 0) {
            p_.setPen(Qt::NoPen);
            p_.setBrush(*highlight);
            p_.drawRoundedRect(box.adjusted(-u(0.25), -u(0.2), u(0.25), u(0.2)), u(0.5), u(0.5));
        } else if (knockout) {
            p_.fillRect(box, *knockout);
        }
        p_.setPen(c);
        p_.drawText(QPointF(px, py), s);
        return w / k_;
    }

    void rect(double x, double y, double w, double h, const QColor& c) { p_.fillRect(QRectF(u(x), u(y), u(w), u(h)), c); }

    void path(const QPainterPath& path, double w, const QColor& c, bool fill = false) {
        QPen pen(c, u(w));
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        p_.setPen(pen);
        p_.setBrush(fill ? QBrush(c) : QBrush(Qt::NoBrush));
        p_.drawPath(path);
    }

    QPainterPath mmPath(std::initializer_list<std::pair<double, double>> pts) const {
        QPainterPath path;
        bool first = true;
        for (const auto& [x, y] : pts) {
            if (first) path.moveTo(pt(x, y));
            else path.lineTo(pt(x, y));
            first = false;
        }
        return path;
    }

    void dot(double x, double y, double r, const QColor& c) {
        QPainterPath d;
        d.addEllipse(pt(x, y), u(r), u(r));
        path(d, 0.05, c, true);
    }

private:
    QPainter& p_;
    double k_;
    double dpi_;
};

void drawRest(Engraver& g, double x, double staffTop, int strings, const NoteValue& v, const QColor& ink) {
    const double line = 2.4;
    const double mid = staffTop + line * (strings - 1) / 2.0;
    switch (v.base) {
        case 1: g.rect(x - 1.3, mid - line * 0.5, 2.6, 0.9, ink); break;
        case 2: g.rect(x - 1.3, mid - 0.9, 2.6, 0.9, ink); break;
        case 4:
            g.path(g.mmPath({{x - 0.4, mid - 2.6}, {x + 0.7, mid - 1.3}, {x - 0.5, mid - 0.2}, {x + 0.6, mid + 1.0},
                             {x - 0.5, mid + 1.0}, {x + 0.2, mid + 2.4}}),
                   0.35, ink);
            break;
        default: {
            const int flags = v.base == 8 ? 1 : v.base == 16 ? 2 : 3;
            g.line(x + 0.9, mid - 1.6, x - 0.3, mid + 2.2, 0.28, ink);
            for (int i = 0; i < flags; ++i) {
                const double y = mid - 1.6 + i * 1.1;
                g.dot(x - 0.6 - i * 0.3, y, 0.45, ink);
                g.line(x - 0.6 - i * 0.3, y, x + 0.9 - i * 0.35, y - 0.1, 0.25, ink);
            }
        }
    }
    if (v.dotted) g.dot(x + 1.9, mid - 0.4, 0.3, ink);
}

}  // namespace

TabLayout::TabLayout(const Project& project, std::vector<TabNote> notes, const LayoutOptions& options)
    : notes_(std::move(notes)) {
    std::stable_sort(notes_.begin(), notes_.end(), [](const TabNote& a, const TabNote& b) {
        return a.startTick != b.startTick ? a.startTick < b.startTick : a.position.string < b.position.string;
    });
    // Keep only what the engraving needs (title, instrument, tempo).
    meta_.title = project.title;
    meta_.instrument = project.instrument;
    meta_.tempoMap = project.tempoMap;
    strings_ = project.instrument.stringCount();
    header_ = options.header;
    layout(options);
}

void TabLayout::layout(const LayoutOptions& o) {
    const TimeSignature ts = meta_.tempoMap.timeSignature();
    measures_ = buildMeasures(notes_, ts, o.minEndTick);
    lastBar_ = o.lastBar < 0 ? static_cast<int>(measures_.size()) - 1
                             : std::min(o.lastBar, static_cast<int>(measures_.size()) - 1);
    firstBar_ = std::clamp(o.firstBar, 0, std::max(0, lastBar_));
    RepeatOptions ro;
    ro.condense = o.condenseRepeats;
    ro.tolerance = o.repeatTolerance;
    ro.earlier = o.earlierSections;
    if (lastBar_ >= firstBar_) printed_ = printedBars(measures_, notes_, firstBar_, lastBar_, ro);
    for (const PrintedBar& b : printed_) measureIdx_.push_back(static_cast<size_t>(b.measure));
    if (measureIdx_.empty()) return;

    rhythm_ = o.rhythm;
    rhythmDepth_ = rhythm_ ? kRhythmDepth : 2.5;  // without note values the rows sit closer
    const double systemH = kAbove + staffH() + rhythmDepth_ + kSystemGap;
    const double contentW = kPageW - 2 * kMarginX;
    // Room for the repeat signs (thick and thin line with two dots) inside the bar.
    auto signPad = [](const PrintedBar& b) { return (b.repeatStart ? kRepeatSignW : 0.0) + (b.repeatEnd ? kRepeatSignW : 0.0); };
    std::vector<double> minWidth(measureIdx_.size(), 0.0);
    for (size_t k = 0; k < measureIdx_.size(); ++k) {
        double w = kMeasurePad;
        for (const auto& e : measures_[measureIdx_[k]].events) w += eventWidth(e);
        minWidth[k] = printed_[k].isReference() ? kReferenceW : std::max(w, 14.0) + signPad(printed_[k]);
    }
    // Systems: fill lines with measures, then justify.
    for (size_t i = 0; i < measureIdx_.size();) {
        System s;
        s.showTimeSig = systems_.empty();
        const double avail = contentW - kClefW - (s.showTimeSig ? kTimeSigW : 0.0);
        double used = 0;
        std::vector<size_t> ks;  // positions in measureIdx_
        // A fixed number of bars per row, or as many as fit (flowing).
        const int perRow = std::max(0, o.barsPerRow);
        while (i < measureIdx_.size() &&
               (ks.empty() || (perRow > 0 ? static_cast<int>(ks.size()) < perRow : used + minWidth[i] <= avail))) {
            used += minWidth[i];
            ks.push_back(i);
            ++i;
        }
        s.last = i >= measureIdx_.size();
        double scale = avail / used;
        if (perRow > 0) {
            // Fixed bars per row: every row fills the width (bars squeezed if need be); a short
            // last row keeps the width its bars would have in a full row.
            if (static_cast<int>(ks.size()) < perRow) scale *= static_cast<double>(ks.size()) / perRow;
        } else {
            if (s.last && scale > 1.5) scale = 1.0;  // do not stretch a short final line
            scale = std::max(scale, 0.5);
        }
        s.x0 = kMarginX;
        s.contentX = s.x0 + kClefW + (s.showTimeSig ? kTimeSigW : 0.0);
        double x = s.contentX;
        for (size_t k : ks) {
            const size_t m = measureIdx_[k];
            LaidMeasure lm;
            lm.measure = m;
            lm.bar = printed_[k];
            lm.x0 = x;
            const double mw = minWidth[k] * scale;
            lm.x1 = x + mw;
            const double startPad = lm.bar.repeatStart ? kRepeatSignW : 0.0;
            double minW = kMeasurePad;
            for (const auto& e : measures_[m].events) minW += eventWidth(e);
            const double inner = (mw - kMeasurePad - signPad(lm.bar)) / std::max(1e-6, minW - kMeasurePad);
            double ex = x + kMeasurePad + startPad;
            for (size_t ei = 0; ei < measures_[m].events.size() && !lm.bar.isReference(); ++ei) {
                lm.events.push_back({ei, ex + 1.6});
                ex += eventWidth(measures_[m].events[ei]) * inner;
            }
            s.measures.push_back(std::move(lm));
            x += mw;
        }
        s.xEnd = x;
        systems_.push_back(std::move(s));
    }
    // Pages
    pages_.emplace_back();
    double y = kMarginTop + (header_ ? kHeaderH : 6.0);
    for (size_t si = 0; si < systems_.size(); ++si) {
        if (y + systemH > kPageH - kMarginBottom - kFooterH && !pages_.back().systems.empty()) {
            pages_.emplace_back();
            y = kMarginTop + 6.0;
        }
        systems_[si].page = static_cast<int>(pages_.size()) - 1;
        systems_[si].top = y + kAbove;
        pages_.back().systems.push_back(si);
        y += systemH;
    }
    // Note boxes for hit testing
    for (const System& s : systems_)
        for (const LaidMeasure& lm : s.measures)
            for (const LaidEvent& le : lm.events) {
                const RhythmEvent& e = measures_[lm.measure].events[le.event];
                if (e.rest) continue;
                for (size_t ni : e.notes) {
                    const TabNote& n = notes_[ni];
                    const double w = n.technique == Technique::Harmonic ? 3.4 : (n.position.fret >= 10 ? 2.6 : 1.6);
                    boxes_.push_back({ni, s.page, le.x, s.top + (n.position.string - 1) * kLine, w});
                }
            }
    // Where each bar of the song is printed (a later pass of a repeat: in the bar it repeats).
    laidOf_.assign(measures_.size(), {-1, -1});
    for (size_t si = 0; si < systems_.size(); ++si)
        for (size_t mi = 0; mi < systems_[si].measures.size(); ++mi)
            for (int m : systems_[si].measures[mi].bar.plays)
                if (m >= 0 && static_cast<size_t>(m) < measures_.size())
                    laidOf_[static_cast<size_t>(m)] = {static_cast<int>(si), static_cast<int>(mi)};

    // Sections written out again (EarlierSections::Mark): one mark per run of bars in a row
    // that play earlier bars in order.
    for (const System& s : systems_) {
        SectionMark cur;
        bool open = false;
        for (const LaidMeasure& lm : s.measures) {
            const int of = lm.bar.sameAs;
            if (of >= 0 && open && of == cur.ofLast + 1) {
                cur.x1 = lm.x1;
                cur.ofLast = of;
                continue;
            }
            if (open) marks_.push_back(cur);
            open = of >= 0;
            if (open) cur = SectionMark{s.page, lm.x0, lm.x1, s.top, of, of};
        }
        if (open) marks_.push_back(cur);
    }
    // The bars a section points to get their number, so "bars 9-12" is quick to find.
    for (const PrintedBar& b : printed_)
        if (b.isReference()) numbered_.push_back(b.referFirst);
    for (const SectionMark& m : marks_) numbered_.push_back(m.ofFirst);
    std::sort(numbered_.begin(), numbered_.end());
    numbered_.erase(std::unique(numbered_.begin(), numbered_.end()), numbered_.end());

    // Bars that almost repeat (screen only): a tag over the later bar.
    if (o.condenseRepeats && o.alikeTags) {
        for (const NearlyAlikeBar& nb : nearlyAlikeBars(measures_, notes_, firstBar_, lastBar_, ro)) {
            if (nb.bar < 0 || static_cast<size_t>(nb.bar) >= laidOf_.size()) continue;
            const auto [si, mi] = laidOf_[static_cast<size_t>(nb.bar)];
            if (si < 0) continue;
            const System& s = systems_[static_cast<size_t>(si)];
            const LaidMeasure& lm = s.measures[static_cast<size_t>(mi)];
            if (static_cast<int>(lm.measure) != nb.bar || lm.bar.isReference()) continue;  // not printed as itself
            AlikeTag t;
            t.bar = nb.bar;
            t.like = nb.like;
            t.page = s.page;
            t.x = lm.x1 - 0.6;
            t.y = s.top - kAbove + 0.4;
            t.differs = nb.difference.onlyA;
            t.differsInLike = nb.difference.onlyB;
            t.count = nb.difference.count();
            tags_.push_back(std::move(t));
        }
    }
}

double TabLayout::printedTicks(double ticks) const {
    if (measures_.empty() || laidOf_.empty()) return ticks;
    // The song bar holding the position (past the end: the last bar).
    size_t sm = measures_.size() - 1;
    for (size_t i = 0; i < measures_.size(); ++i)
        if (ticks < static_cast<double>(measures_[i].end)) {
            sm = i;
            break;
        }
    if (ticks < static_cast<double>(measures_[sm].start)) return ticks;
    const auto [si, mi] = laidOf_[sm];
    if (si < 0) return ticks;
    const LaidMeasure& laid = systems_[static_cast<size_t>(si)].measures[static_cast<size_t>(mi)];
    if (laid.bar.isReference()) return ticks;  // a "play bars 9-12" bar: the song's own bars
    const size_t pm = laid.measure;
    if (pm == sm) return ticks;
    return ticks - static_cast<double>(measures_[sm].start) + static_cast<double>(measures_[pm].start);
}

std::optional<TabLayout::PagePos> TabLayout::position(double songTicks, int string) const {
    const double ticks = printedTicks(songTicks);
    for (const System& s : systems_)
        for (const LaidMeasure& lm : s.measures) {
            const Measure& m = measures_[lm.measure];
            const bool lastOfAll = &s == &systems_.back() && &lm == &s.measures.back();
            if (lm.bar.isReference()) {
                // The bars it stands for go evenly across it.
                const double t0 = static_cast<double>(measures_[static_cast<size_t>(lm.bar.plays.front())].start);
                const double t1 = static_cast<double>(measures_[static_cast<size_t>(lm.bar.plays.back())].end);
                if (ticks < t0 || (ticks >= t1 && !lastOfAll)) continue;
                const double f = std::clamp((ticks - t0) / std::max(1.0, t1 - t0), 0.0, 1.0);
                return PagePos{s.page, lm.x0 + 0.8 + f * (lm.x1 - lm.x0 - 1.6),
                               s.top + (std::clamp(string, 1, strings_) - 1) * kLine, s.top, s.top + staffH()};
            }
            if (ticks < static_cast<double>(m.start) || (ticks >= static_cast<double>(m.end) && !lastOfAll)) continue;
            // Anchors: measure start, each event, measure end.
            std::vector<std::pair<double, double>> a;
            a.emplace_back(static_cast<double>(m.start), lm.x0 + 0.8);
            for (const LaidEvent& le : lm.events) a.emplace_back(static_cast<double>(m.events[le.event].start), le.x);
            a.emplace_back(static_cast<double>(m.end), lm.x1);
            double x = a.back().second;
            for (size_t i = 0; i + 1 < a.size(); ++i)
                if (ticks >= a[i].first && ticks <= a[i + 1].first) {
                    const double span = a[i + 1].first - a[i].first;
                    const double f = span > 0 ? (ticks - a[i].first) / span : 0.0;
                    x = a[i].second + f * (a[i + 1].second - a[i].second);
                    break;
                }
            return PagePos{s.page, x, s.top + (std::clamp(string, 1, strings_) - 1) * kLine, s.top, s.top + staffH()};
        }
    return std::nullopt;
}

std::optional<std::pair<double, int>> TabLayout::hit(int page, double xMm, double yMm, double* rowEndTicks) const {
    // The row (system) nearest to the point on this page: clicks between rows, in the
    // margin left of a row or past its end still land in a row, so the caret is never
    // lost. Only the header area above the first row and the empty page below the last
    // row (more than a row gap away) miss.
    const System* best = nullptr;
    double bestDist = 1e9;
    for (const System& s : systems_) {
        if (s.page != page || s.measures.empty()) continue;
        const double top = s.top - kAbove, bottom = s.top + staffH() + rhythmDepth_;
        const double d = yMm < top ? top - yMm : yMm > bottom ? yMm - bottom : 0.0;
        if (d < bestDist) {
            bestDist = d;
            best = &s;
        }
    }
    if (!best || bestDist > kAbove + rhythmDepth_) return std::nullopt;
    const System& s = *best;
    const int string = std::clamp(static_cast<int>(std::lround((yMm - s.top) / kLine)) + 1, 1, strings_);
    if (rowEndTicks) {
        const LaidMeasure& endBar = s.measures.back();
        const size_t endM = endBar.bar.isReference() ? static_cast<size_t>(endBar.bar.plays.back()) : endBar.measure;
        *rowEndTicks = static_cast<double>(measures_[endM].end);
    }
    for (const LaidMeasure& lm : s.measures) {
        if (xMm < lm.x0 && &lm != &s.measures.front()) continue;
        if (xMm > lm.x1 && &lm != &s.measures.back()) continue;
        const Measure& m = measures_[lm.measure];
        if (lm.bar.isReference()) {
            const double t0 = static_cast<double>(measures_[static_cast<size_t>(lm.bar.plays.front())].start);
            const double t1 = static_cast<double>(measures_[static_cast<size_t>(lm.bar.plays.back())].end);
            const double f = std::clamp((xMm - lm.x0 - 0.8) / std::max(1.0, lm.x1 - lm.x0 - 1.6), 0.0, 1.0);
            return std::make_pair(t0 + f * (t1 - t0), string);
        }
        std::vector<std::pair<double, double>> a;  // (x, ticks)
        a.emplace_back(lm.x0 + 0.8, static_cast<double>(m.start));
        for (const LaidEvent& le : lm.events) a.emplace_back(le.x, static_cast<double>(m.events[le.event].start));
        a.emplace_back(lm.x1, static_cast<double>(m.end));
        const double x = std::clamp(xMm, a.front().first, a.back().first);
        for (size_t i = 0; i + 1 < a.size(); ++i)
            if (x >= a[i].first && x <= a[i + 1].first) {
                const double span = a[i + 1].first - a[i].first;
                const double f = span > 0 ? (x - a[i].first) / span : 0.0;
                return std::make_pair(a[i].second + f * (a[i + 1].second - a[i].second), string);
            }
    }
    return std::nullopt;
}

void TabLayout::paintPage(QPainter& painter, int pg, double pxPerMm, const EngraveStyle& st) const {
    Engraver g(painter, pxPerMm);
    g.rect(0, 0, kPageW, kPageH, st.paper);
    if (st.pageBorder.alpha() > 0) {
        painter.setPen(QPen(st.pageBorder, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(0, 0, g.u(kPageW), g.u(kPageH)));
    }
    if (pg < 0 || pg >= pageCount()) return;
    const Project& project = meta_;
    const TimeSignature ts = project.tempoMap.timeSignature();
    const QFont fretFont = g.font(7.2, true), smallFont = g.font(6.5), tinyFont = g.font(5.6, false, true),
                clefFont = g.font(8.5, true), sigFont = g.font(13, true);
    const QString title = QString::fromStdString(project.title);
    std::string tuningNames;
    for (auto it = project.instrument.tuning.openPitches.rbegin(); it != project.instrument.tuning.openPitches.rend(); ++it)
        tuningNames += pitchClassName(*it) + " ";

    if (header_ && pg == 0) {
        const double sy = kMarginTop;
        g.text(kPageW / 2, sy + 8, title, g.font(18, true), Qt::AlignHCenter, st.ink);
        QString sub = QString("Tuning: %1").arg(QString::fromStdString(tuningNames).trimmed());
        if (project.instrument.capo) sub += QString("    Capo: fret %1").arg(project.instrument.capo);
        sub += QString::fromUtf8("    ♩ = %1    %2")
                   .arg(std::lround(project.tempoMap.averageBpm()))
                   .arg(QString::fromStdString(ts.toString()));
        if (firstBar_ > 0 || lastBar_ < static_cast<int>(measures_.size()) - 1)
            sub += QString::fromUtf8("    Bars %1–%2").arg(firstBar_ + 1).arg(lastBar_ + 1);
        g.text(kPageW / 2, sy + 16, sub, g.font(9), Qt::AlignHCenter, st.muted);
        if (barCount() < songBarCount()) {
            const bool varies = std::any_of(printed_.begin(), printed_.end(), [](const PrintedBar& b) { return b.varies; });
            QString note = QString("%1 bars, repeats written once").arg(songBarCount());
            if (varies) note += QString::fromUtf8(" (≈: the repeat differs a little from what is written)");
            g.text(kMarginX, sy + 23, note, g.font(7), Qt::AlignLeft, st.faint);
        }
        g.text(kPageW - kMarginX, sy + 23, "Transcribed with FretLogic", g.font(7), Qt::AlignRight, st.faint);
    } else {
        g.text(kMarginX, kMarginTop + 2, title, g.font(8), Qt::AlignLeft, st.faint);
    }

    auto inkOf = [&](const TabNote& n) { return st.noteInk ? st.noteInk(n) : st.ink; };
    auto highlightOf = [&](const TabNote& n) { return st.noteHighlight ? st.noteHighlight(n) : QColor(0, 0, 0, 0); };

    for (size_t si : pages_[static_cast<size_t>(pg)].systems) {
        const System& s = systems_[si];
        const double top = s.top, bottom = top + staffH();
        for (int l = 0; l < strings_; ++l) g.line(s.x0, top + l * kLine, s.xEnd, top + l * kLine, 0.13, st.staff);
        g.line(s.x0, top, s.x0, bottom, 0.25, st.ink);
        const char* clef[] = {"T", "A", "B"};
        for (int i = 0; i < 3; ++i)
            g.text(s.x0 + kClefW / 2, top + staffH() * (0.18 + 0.32 * i), clef[i], clefFont,
                   Qt::AlignHCenter | Qt::AlignVCenter, st.ink);
        if (s.showTimeSig) {
            const double x = s.x0 + kClefW + kTimeSigW / 2;
            g.text(x, top + staffH() * 0.28, QString::number(ts.numerator), sigFont, Qt::AlignHCenter | Qt::AlignVCenter, st.ink);
            g.text(x, top + staffH() * 0.75, QString::number(ts.denominator), sigFont, Qt::AlignHCenter | Qt::AlignVCenter, st.ink);
        }
        if (!s.measures.empty())
            g.text(s.x0, top - 2.2, QString::number(measures_[s.measures.front().measure].index + 1), smallFont,
                   Qt::AlignLeft, st.muted);

        for (const LaidMeasure& lm : s.measures) {
            const Measure& m = measures_[lm.measure];
            // A bar a section refers to: its number over it (the first bar of a row has one).
            const bool numbered = std::binary_search(numbered_.begin(), numbered_.end(), static_cast<int>(lm.measure));
            if (numbered && &lm != &s.measures.front())
                g.text(lm.x0 + 0.4, top - 2.2, QString::number(m.index + 1), smallFont, Qt::AlignLeft, st.muted);
            if (lm.bar.isReference()) {
                // "Play bars 9-12": a short bar standing for a section that came before.
                const QString bars = lm.bar.referFirst == lm.bar.referLast
                                         ? QString("Play bar %1").arg(lm.bar.referFirst + 1)
                                         : QString::fromUtf8("Play bars %1–%2").arg(lm.bar.referFirst + 1).arg(lm.bar.referLast + 1);
                const double cy = top + staffH() / 2;
                g.rect(lm.x0 + 0.8, cy - kLine, lm.x1 - lm.x0 - 1.6, 2 * kLine, st.paper);
                g.text((lm.x0 + lm.x1) / 2, cy, bars, g.font(6.5, true), Qt::AlignHCenter | Qt::AlignVCenter, st.ink);
                const int count = static_cast<int>(lm.bar.plays.size());
                g.text((lm.x0 + lm.x1) / 2, bottom + 2.6, QString("(%1 bars)").arg(count), tinyFont, Qt::AlignHCenter,
                       st.muted);
                g.line(lm.x1, top, lm.x1, bottom, 0.22, st.ink);
                continue;
            }
            std::vector<double> stemX(m.events.size());
            for (const LaidEvent& le : lm.events) {
                const RhythmEvent& e = m.events[le.event];
                const double cx = le.x;
                stemX[le.event] = cx;
                if (e.rest) {
                    if (rhythm_) drawRest(g, cx, top, strings_, e.value, st.ink);
                    continue;
                }
                for (size_t ni : e.notes) {
                    const TabNote& n = notes_[ni];
                    const double ny = top + (n.position.string - 1) * kLine;
                    QString label = QString::number(n.position.fret);
                    if (n.technique == Technique::Harmonic) label = "<" + label + ">";
                    const QColor hl = highlightOf(n);
                    g.text(cx, ny, label, fretFont, Qt::AlignHCenter | Qt::AlignVCenter, inkOf(n), &st.paper, &hl);
                }
                if (!rhythm_) continue;  // fret numbers only
                const double stemTop = bottom + 1.6;
                const double stemBottom = bottom + (e.value.base >= 2 ? kRhythmDepth - 1.5 : 0);
                if (e.value.base == 2) g.line(cx, stemTop, cx, stemTop + (stemBottom - stemTop) * 0.5, 0.2, st.ink);
                else if (e.value.base >= 4) g.line(cx, stemTop, cx, stemBottom, 0.2, st.ink);
                if (e.value.dotted) g.dot(cx + 1.0, stemBottom - 1.0, 0.3, st.ink);
                const bool beamed = e.beamGroup >= 0 &&
                                    ((le.event > 0 && m.events[le.event - 1].beamGroup == e.beamGroup) ||
                                     (le.event + 1 < m.events.size() && m.events[le.event + 1].beamGroup == e.beamGroup));
                if (e.value.base >= 8 && !beamed) {
                    const int flags = e.value.base == 8 ? 1 : e.value.base == 16 ? 2 : 3;
                    for (int f = 0; f < flags; ++f)
                        g.line(cx, stemBottom - f * 1.0, cx + 1.4, stemBottom - f * 1.0 - 1.3, 0.3, st.ink);
                }
            }
            // Beams
            for (size_t ei = 0; rhythm_ && ei < m.events.size(); ++ei) {
                const RhythmEvent& e = m.events[ei];
                if (e.beamGroup < 0 || e.rest) continue;
                size_t ej = ei;
                while (ej + 1 < m.events.size() && m.events[ej + 1].beamGroup == e.beamGroup) ++ej;
                if (ej > ei) {
                    const double yb = bottom + kRhythmDepth - 1.5;
                    g.line(stemX[ei] - 0.1, yb, stemX[ej] + 0.1, yb, 0.55, st.ink);
                    for (size_t q = ei; q <= ej; ++q) {
                        const int level = m.events[q].value.base >= 32 ? 3 : m.events[q].value.base >= 16 ? 2 : 1;
                        for (int l = 2; l <= level; ++l) {
                            const double yl = yb - (l - 1) * 1.0;
                            const bool nextToo = q < ej && (m.events[q + 1].value.base >= (l == 2 ? 16 : 32));
                            if (nextToo) g.line(stemX[q] - 0.1, yl, stemX[q + 1] + 0.1, yl, 0.55, st.ink);
                            else if (!(q > ei && m.events[q - 1].value.base >= (l == 2 ? 16 : 32)))
                                g.line(stemX[q], yl, stemX[q] + (q < ej ? 1.6 : -1.6), yl, 0.55, st.ink);
                        }
                    }
                    if (e.value.triplet)
                        g.text((stemX[ei] + stemX[ej]) / 2, yb + 2.4, "3", smallFont, Qt::AlignHCenter | Qt::AlignVCenter, st.ink);
                    ei = ej;
                } else if (e.value.triplet) {
                    g.text(stemX[ei], bottom + kRhythmDepth + 0.9, "3", smallFont, Qt::AlignHCenter | Qt::AlignVCenter, st.ink);
                }
            }
            // Repeat signs: a thick and a thin line with two dots in the middle spaces.
            const double dotA = top + staffH() / 2 - kLine, dotB = top + staffH() / 2 + kLine;
            if (lm.bar.repeatStart) {
                g.line(lm.x0 + 0.35, top, lm.x0 + 0.35, bottom, 0.6, st.ink);
                g.line(lm.x0 + 1.15, top, lm.x0 + 1.15, bottom, 0.2, st.ink);
                g.dot(lm.x0 + 1.9, dotA + kLine / 2, 0.38, st.ink);
                g.dot(lm.x0 + 1.9, dotB - kLine / 2, 0.38, st.ink);
            }
            if (lm.bar.repeatEnd) {
                g.dot(lm.x1 - 1.9, dotA + kLine / 2, 0.38, st.ink);
                g.dot(lm.x1 - 1.9, dotB - kLine / 2, 0.38, st.ink);
                g.line(lm.x1 - 1.15, top, lm.x1 - 1.15, bottom, 0.2, st.ink);
                g.line(lm.x1 - 0.35, top, lm.x1 - 0.35, bottom, 0.6, st.ink);
                if (lm.bar.times > 2 || lm.bar.varies) {
                    QString label = lm.bar.times > 2 ? QString("%1x").arg(lm.bar.times) : QString();
                    if (lm.bar.varies) label = QString::fromUtf8("≈ ") + (label.isEmpty() ? QString("2x") : label);
                    g.text(lm.x1 - 0.2, top - 1.6, label, smallFont, Qt::AlignRight, st.ink);
                }
            } else {
                g.line(lm.x1, top, lm.x1, bottom, 0.22, st.ink);
            }
            // First and second endings: a bracket over the bar with its number.
            // An ending of several bars has one bracket over them all (per row).
            if (lm.bar.ending > 0) {
                const bool starts = &lm == &s.measures.front() || (&lm - 1)->bar.ending != lm.bar.ending;
                const bool ends = &lm == &s.measures.back() || (&lm + 1)->bar.ending != lm.bar.ending;
                const double y = top - kAbove + 0.9;
                const double xa = starts ? lm.x0 + 0.4 : lm.x0, xb = ends ? lm.x1 - 0.6 : lm.x1;
                g.line(xa, y, xb, y, 0.18, st.ink);
                if (starts) {
                    g.line(xa, y, xa, y + 2.2, 0.18, st.ink);
                    g.text(lm.x0 + 1.0, y + 2.3, QString("%1.").arg(lm.bar.ending), smallFont, Qt::AlignLeft, st.ink);
                }
                if (lm.bar.ending == 1 && ends) g.line(xb, y, xb, y + 2.2, 0.18, st.ink);
            }
        }
        if (s.last && !(!s.measures.empty() && s.measures.back().bar.repeatEnd)) {
            g.line(s.xEnd - 0.9, top, s.xEnd - 0.9, bottom, 0.2, st.ink);
            g.line(s.xEnd - 0.2, top, s.xEnd - 0.2, bottom, 0.6, st.ink);
        }
    }

    // Sections written out again: a thin bracket over them, "= bars 9-12".
    for (const SectionMark& mk : marks_) {
        if (mk.page != pg) continue;
        const double y = mk.top - kAbove + 0.9;
        g.line(mk.x0 + 0.4, y, mk.x1 - 0.6, y, 0.15, st.faint, Qt::DashLine);
        g.line(mk.x0 + 0.4, y, mk.x0 + 0.4, y + 1.6, 0.15, st.faint);
        g.line(mk.x1 - 0.6, y, mk.x1 - 0.6, y + 1.6, 0.15, st.faint);
        const QString bars = mk.ofFirst == mk.ofLast ? QString("= bar %1").arg(mk.ofFirst + 1)
                                                     : QString::fromUtf8("= bars %1–%2").arg(mk.ofFirst + 1).arg(mk.ofLast + 1);
        g.text(mk.x0 + 1.0, y + 2.3, bars, smallFont, Qt::AlignLeft, st.muted, &st.paper);
    }

    // ---- techniques (drawn after all numbers so they sit on top)
    std::vector<int> boxOf(notes_.size(), -1);
    for (size_t b = 0; b < boxes_.size(); ++b) boxOf[boxes_[b].note] = static_cast<int>(b);
    auto systemOf = [&](const NoteBox& b) -> const System* {
        for (const System& s : systems_)
            if (s.page == b.page && b.y >= s.top - 0.1 && b.y <= s.top + staffH() + 0.1) return &s;
        return nullptr;
    };
    for (const NoteBox& b : boxes_) {
        if (b.page != pg) continue;
        const TabNote& n = notes_[b.note];
        const System* sys = systemOf(b);
        if (!sys) continue;
        if (isLegato(n.technique)) {
            // Previous note on the same string.
            const NoteBox* prev = nullptr;
            for (size_t k = b.note; k-- > 0;)
                if (notes_[k].position.string == n.position.string && notes_[k].startTick < n.startTick) {
                    if (boxOf[k] >= 0) prev = &boxes_[static_cast<size_t>(boxOf[k])];
                    break;
                }
            const bool sameSystem = prev && prev->page == b.page && systemOf(*prev) == sys;
            const double x0 = sameSystem ? prev->x + prev->w / 2 + 0.25 : std::max(sys->contentX, b.x - 5.0);
            const double x1 = b.x - b.w / 2 - 0.25;
            if (n.technique == Technique::Slide) {
                const int prevPitch = sameSystem ? notes_[prev->note].pitch : n.pitch - 1;
                const double dy = n.pitch > prevPitch ? -0.55 : 0.55;
                g.line(x0, b.y - dy, x1, b.y + dy, 0.22, st.ink);
            } else {
                const double y = b.y - 1.35;
                QPainterPath arc;
                arc.moveTo(g.pt(x0 - 0.2, y));
                arc.quadTo(g.pt((x0 + x1) / 2, y - 1.5), g.pt(x1 + 0.2, y));
                g.path(arc, 0.18, st.ink);
                g.text((x0 + x1) / 2, y - 1.8, n.technique == Technique::HammerOn ? "H" : "P", tinyFont,
                       Qt::AlignHCenter, st.ink);
            }
        } else if (n.technique == Technique::Bend) {
            const double x = b.x + b.w / 2 + 0.3;
            const double yTop = sys->top - 3.2;
            QPainterPath curve;
            curve.moveTo(g.pt(x, b.y));
            curve.quadTo(g.pt(x + 2.2, b.y), g.pt(x + 2.2, yTop + 0.6));
            g.path(curve, 0.2, st.ink);
            g.path(g.mmPath({{x + 1.5, yTop + 1.3}, {x + 2.2, yTop}, {x + 2.9, yTop + 1.3}}), 0.2, st.ink, true);
            const QString amount = n.bendSemitones >= 2 ? "full" : QString::fromUtf8("½");
            g.text(x + 2.2, yTop - 0.4, amount, tinyFont, Qt::AlignHCenter, st.ink);
        }
        if (n.letRing) {
            const double y = sys->top - 2.6;
            const double w = g.text(b.x - 0.8, y, "let ring", tinyFont, Qt::AlignLeft, st.ink);
            // Dashed extender over the note's duration, within the system.
            const auto end = position(static_cast<double>(n.endTick()), n.position.string);
            double xe = sys->xEnd;
            if (end && end->page == b.page && std::abs(end->top - sys->top) < 0.1) xe = std::min(xe, end->x);
            const double xs = b.x - 0.8 + w + 0.6;
            if (xe > xs + 1.0) {
                g.line(xs, y - 0.6, xe, y - 0.6, 0.15, st.ink, Qt::DashLine);
                g.line(xe, y - 0.6, xe, y + 0.4, 0.15, st.ink);
            }
        }
    }

    g.text(kPageW / 2, kPageH - kMarginBottom + 4,
           QString::fromUtf8("%1  —  Page %2 of %3").arg(title).arg(pg + 1).arg(pages_.size()), g.font(7),
           Qt::AlignHCenter, st.faint);
}

}  // namespace fl
