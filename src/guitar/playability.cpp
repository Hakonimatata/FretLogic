#include "guitar/playability.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>

#include "guitar/fretboard.h"

namespace fl {

const char* describe(PlayIssue issue) {
    switch (issue) {
        case PlayIssue::None: return "";
        case PlayIssue::SameString: return "Two notes on one string at the same time";
        case PlayIssue::TooManyFingers: return "The chord needs more than four fingers";
        case PlayIssue::Stretch: return "Wide stretch";
        case PlayIssue::FastJump: return "Fast jump along the neck";
        case PlayIssue::LegatoString: return "Hammer-on, pull-off or slide onto another string";
    }
    return "";
}

namespace {

std::string format(const char* fmt, double a, double b = 0.0) {
    char buf[96];
    std::snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}

void raise(NoteDifficulty& d, double v, PlayIssue issue, const std::string& detail) {
    if (v <= d.difficulty) return;
    d.difficulty = std::min(1.0, v);
    d.issue = issue;
    d.detail = detail;
}

}  // namespace

std::vector<NoteDifficulty> assessPlayability(const std::vector<TabNote>& notes, const Instrument& inst) {
    std::vector<NoteDifficulty> out(notes.size());
    std::vector<size_t> order(notes.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return notes[a].startTick < notes[b].startTick; });

    int hand = -1;              // index-finger fret, -1 = not placed yet
    double lastFrettedS = 0.0;  // onset of the last event with a fretted note
    std::vector<size_t> prevEvent;
    for (size_t i = 0; i < order.size();) {
        std::vector<size_t> ev;
        const Tick start = notes[order[i]].startTick;
        while (i < order.size() && notes[order[i]].startTick == start) ev.push_back(order[i++]);
        double t = notes[ev.front()].onsetS;
        for (size_t k : ev) t = std::min(t, notes[k].onsetS);

        // Two notes on one string.
        std::map<int, std::vector<size_t>> byString;
        for (size_t k : ev) byString[notes[k].position.string].push_back(k);
        for (const auto& [s, ks] : byString)
            if (ks.size() > 1)
                for (size_t k : ks)
                    raise(out[k], 1.0, PlayIssue::SameString, format("%.0f notes on string %.0f", double(ks.size()), s));

        int lo = 1000, hi = -1;
        std::map<int, int> perFret;
        for (size_t k : ev) {
            const int f = notes[k].position.fret;
            if (f <= 0) continue;
            lo = std::min(lo, f);
            hi = std::max(hi, f);
            perFret[f]++;
        }
        if (hi > 0) {
            // Fingers: the index finger may bar the lowest fret; every other fretted note needs its own.
            int fingers = 0;
            for (const auto& [f, count] : perFret) fingers += (f == lo) ? 1 : count;
            if (fingers > 4)
                for (size_t k : ev)
                    if (notes[k].position.fret > 0)
                        raise(out[k], 1.0, PlayIssue::TooManyFingers, format("%.0f fingers", fingers));
            // Stretch. High on the neck the frets are closer, so one fret more is fine.
            const int span = hi - lo;
            const int effective = span - (lo + inst.capo >= 7 ? 1 : 0);
            if (effective >= 4) {
                const double v = effective == 4 ? 0.3 : effective == 5 ? 0.6 : 1.0;
                for (size_t k : ev)
                    if (notes[k].position.fret > 0)
                        raise(out[k], v, PlayIssue::Stretch, format("a stretch over %.0f frets", span + 1.0));
            }
            // Hand movement: the hand covers [hand, hand + 3] and moves only when it must.
            int newHand = hand;
            if (hand < 0) newHand = lo;
            else if (lo < hand) newHand = lo;
            else if (hi > hand + 3) newHand = std::max(lo, hi - 3);
            if (hand >= 0 && newHand != hand) {
                const double mm = std::abs(fretDistanceMm(newHand + inst.capo, inst.scaleLengthMm) -
                                           fretDistanceMm(hand + inst.capo, inst.scaleLengthMm));
                const double frets = mm / 30.0;  // ~30 mm per fret in the lower positions
                const double dt = std::max(0.03, t - lastFrettedS);
                const double speed = frets / dt;
                if (std::abs(newHand - hand) >= 3 && speed > 10.0) {  // 2 frets: a stretch will do
                    const double v = std::clamp((speed - 10.0) / 20.0, 0.0, 1.0);
                    for (size_t k : ev)
                        if (notes[k].position.fret > 0)
                            raise(out[k], v, PlayIssue::FastJump,
                                  format("a %.0f-fret jump in %.2f s", std::abs(newHand - hand), dt));
                }
            }
            hand = newHand;
            lastFrettedS = t;
        }

        // Legato continues on the string of the previous note.
        for (size_t k : ev) {
            if (!isLegato(notes[k].technique) || prevEvent.empty()) continue;
            bool same = false;
            for (size_t p : prevEvent)
                if (notes[p].position.string == notes[k].position.string) same = true;
            if (!same) raise(out[k], 0.6, PlayIssue::LegatoString, "the previous note is on another string");
        }
        prevEvent = std::move(ev);
    }
    return out;
}

}  // namespace fl
