#include "guitar/fingering.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "guitar/fretboard.h"

namespace fl {

FingeringWeights weightsFor(FingeringPreset preset, int targetPosition) {
    FingeringWeights w;
    switch (preset) {
        case FingeringPreset::Easiest:
            break;
        case FingeringPreset::MinimumMovement:
            w.handMovement = 2.5;
            w.height = 0.08;  // staying in position matters more than where
            w.positionShift = 1.2;
            w.openString = 0.1;
            break;
        case FingeringPreset::Beginner:
            w.stretch = 3.0;
            w.height = 0.9;  // above the default 0.6: stays lowest on the neck
            w.openString = 0.8;
            w.fingers = 0.3;
            w.maxSpan = 3;
            break;
        case FingeringPreset::Advanced:
            w.stretch = 0.4;
            w.height = 0.02;
            w.openString = 0.05;
            w.handMovement = 1.4;
            w.maxSpan = 6;
            break;
        case FingeringPreset::NearPosition:
            w.target = 0.6;
            w.targetPosition = targetPosition;
            w.height = 0.0;
            w.openString = 0.05;
            break;
    }
    return w;
}

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr int kOpenHandMax = 15;

struct Event {
    std::vector<size_t> idx;  // note indices
    Tick start = 0, end = 0;
    double timeS = 0;
    int melody = -1;  // index in idx of the melody note (top note of a 1-2 note event), or -1
};

struct State {
    std::vector<FretPosition> pos;  // aligned with Event::idx
    int hand = 1;                   // index finger fret (capo-relative); free when allOpen
    bool allOpen = true;
    double cost = 0.0;              // static cost
    double meanString = 0.0;
    std::vector<char> dropped;      // aligned with pos: dropped to make an unplayable chord playable
};

std::vector<Event> groupEvents(const std::vector<TabNote>& notes) {
    std::vector<Event> events;
    for (size_t i = 0; i < notes.size(); ++i) {
        if (events.empty() || notes[i].startTick != events.back().start) {
            events.push_back({{}, notes[i].startTick, notes[i].endTick(), notes[i].onsetS});
        }
        events.back().idx.push_back(i);
        events.back().end = std::max(events.back().end, notes[i].endTick());
    }
    for (Event& e : events) {
        if (e.idx.size() > 2) continue;
        e.melody = 0;
        for (size_t k = 1; k < e.idx.size(); ++k)
            if (notes[e.idx[k]].pitch > notes[e.idx[static_cast<size_t>(e.melody)]].pitch) e.melody = static_cast<int>(k);
    }
    return events;
}

// Fingers needed with the index finger at `hand`; returns -1 if impossible.
int fingersNeeded(const std::vector<FretPosition>& pos, int hand) {
    std::map<int, int> perFret;
    for (const auto& p : pos)
        if (p.fret > 0) perFret[p.fret]++;
    int fingers = 0;
    for (const auto& [fret, count] : perFret) {
        if (fret < hand || fret > hand + 4) return -1;
        fingers += (fret == hand && count > 1) ? 1 : count;  // barre with index finger
    }
    return fingers <= 4 ? fingers : -1;
}

std::vector<State> statesFor(const Event& ev, const std::vector<TabNote>& notes, const Instrument& inst,
                             const FingeringWeights& w) {
    std::vector<int> pitches;
    for (size_t i : ev.idx) pitches.push_back(notes[i].pitch);
    std::vector<std::vector<FretPosition>> combos = chordCandidates(pitches, inst, w.maxSpan);
    // Locked notes keep their position.
    combos.erase(std::remove_if(combos.begin(), combos.end(),
                                [&](const std::vector<FretPosition>& c) {
                                    for (size_t k = 0; k < ev.idx.size(); ++k) {
                                        const TabNote& n = notes[ev.idx[k]];
                                        if (n.locked && c[k] != n.position) return true;
                                    }
                                    return false;
                                }),
                 combos.end());
    std::vector<State> states;
    if (combos.empty()) {
        // Unplayable as detected (more notes than strings, more than four fingers, an
        // impossible stretch). Usually one note is a false extra (an overtone or an octave
        // of the bass): drop the least confident unlocked notes until the rest can be
        // played, finger those, and park the dropped notes on free strings. The result
        // marks them (FingeringResult::dropped) so the caller can lower their confidence.
        std::vector<size_t> byConf;  // positions in ev.idx, least confident unlocked first
        for (size_t k = 0; k < ev.idx.size(); ++k)
            if (!notes[ev.idx[k]].locked) byConf.push_back(k);
        std::stable_sort(byConf.begin(), byConf.end(), [&](size_t a, size_t b) {
            return notes[ev.idx[a]].confidence < notes[ev.idx[b]].confidence;
        });
        for (size_t drop = 1; drop < ev.idx.size() && drop <= byConf.size(); ++drop) {
            std::vector<char> dropped(ev.idx.size(), 0);
            for (size_t d = 0; d < drop; ++d) dropped[byConf[d]] = 1;
            Event sub = ev;
            sub.idx.clear();
            sub.melody = -1;
            for (size_t k = 0; k < ev.idx.size(); ++k)
                if (!dropped[k]) sub.idx.push_back(ev.idx[k]);
            std::vector<State> kept = statesFor(sub, notes, inst, w);
            if (kept.empty() || kept.front().cost >= 50.0 || !kept.front().dropped.empty()) continue;  // not yet
            for (State& ks : kept) {
                State s = ks;
                s.pos.clear();
                std::vector<bool> used(static_cast<size_t>(inst.stringCount()) + 1, false);
                for (const auto& p : ks.pos) used[static_cast<size_t>(p.string)] = true;
                size_t j = 0;
                for (size_t k = 0; k < ev.idx.size(); ++k) {
                    if (!dropped[k]) {
                        s.pos.push_back(ks.pos[j++]);
                        continue;
                    }
                    // A free string if there is one, the lowest fret otherwise.
                    const auto cand = candidatePositions(notes[ev.idx[k]].pitch, inst);
                    if (cand.empty()) return {};
                    FretPosition best = cand.front();
                    bool bestFree = false;
                    for (const auto& q : cand) {
                        const bool free = !used[static_cast<size_t>(q.string)];
                        if ((free && !bestFree) || (free == bestFree && q.fret < best.fret)) {
                            best = q;
                            bestFree = free;
                        }
                    }
                    used[static_cast<size_t>(best.string)] = true;
                    s.pos.push_back(best);
                }
                s.dropped = dropped;
                s.cost += 6.0 * static_cast<double>(drop);
                states.push_back(std::move(s));
            }
            return states;
        }
        // Nothing helps (e.g. only locked notes): the old per-note fallback.
        std::vector<FretPosition> c;
        int lo = 1000;
        for (size_t i : ev.idx) {
            const TabNote& n = notes[i];
            FretPosition p = n.position;
            if (!n.locked || !inst.isValid(p) || inst.pitchAt(p) != n.pitch) {
                const auto cand = candidatePositions(n.pitch, inst);
                if (cand.empty()) return {};
                p = cand.front();
                for (const auto& q : cand)
                    if (q.fret < p.fret) p = q;
            }
            if (p.fret > 0) lo = std::min(lo, p.fret);
            c.push_back(p);
        }
        double sSum = 0;
        for (const auto& p : c) sSum += p.string;
        State s{c, lo == 1000 ? 1 : lo, lo == 1000, 50.0, sSum / static_cast<double>(c.size()), {}};
        states.push_back(std::move(s));
        return states;
    }
    const int topHand = std::max(1, inst.maxRelativeFret() - 3);
    // The melody note of a thin event (one or two notes): its top note, when on a treble string.
    int melodyK = -1;
    if (ev.idx.size() <= 2) {
        melodyK = 0;
        for (size_t k = 1; k < ev.idx.size(); ++k)
            if (notes[ev.idx[k]].pitch > notes[ev.idx[static_cast<size_t>(melodyK)]].pitch) melodyK = static_cast<int>(k);
    }
    for (auto& c : combos) {
        int lo = 1000, hi = -1;
        double open = 0;
        double sSum = 0;
        for (const auto& p : c) {
            sSum += p.string;
            if (p.fret == 0) {
                open += ((&p - c.data()) == melodyK && p.string <= 3) ? w.melodyOpenFactor : 1.0;
            } else {
                lo = std::min(lo, p.fret);
                hi = std::max(hi, p.fret);
            }
        }
        const double openShare = open / static_cast<double>(c.size());
        const double meanString = sSum / static_cast<double>(c.size());
        if (hi < 0) {  // only open strings: the hand is free
            for (int h = 1; h <= std::min(kOpenHandMax, topHand); ++h) {
                State s{c, h, true, 0.0, meanString};
                s.cost = -w.openString * openShare + w.target * std::abs(h - w.targetPosition) / 5.0;
                // A lone open treble string while the hand stays high: a different colour in the
                // middle of a melody that lies further up the neck.
                if (c.size() == 1 && c[0].string <= 3)
                    s.cost += w.openInMelody * std::clamp((h - 3) / 3.0, 0.0, 1.0);
                states.push_back(std::move(s));
            }
            continue;
        }
        const int span = hi - lo;
        auto addState = [&](int h, int fingers, double stretchFrets) {
            const int absHand = h + inst.capo;
            State s{c, h, false, 0.0, meanString};
            s.cost = w.stretch * stretchFrets * stretchFrets + w.fingers * fingers +
                     w.height * std::max(0, h - 1) - w.openString * openShare +  // capo-relative: a player
                                                                                   // thinks from the capo
                     w.target * std::abs(h - w.targetPosition) / 5.0;
            if (absHand > 15) s.cost += w.height * 2.0 * (absHand - 15);  // cramped upper frets
            states.push_back(std::move(s));
        };
        if (span <= 3) {
            // One finger per fret: the index finger can sit anywhere that covers the shape.
            for (int h = std::max(1, hi - 3); h <= lo; ++h) {
                const int fingers = fingersNeeded(c, h);
                if (fingers >= 0) addState(h, fingers, 0.0);
            }
        } else if (span <= w.maxSpan) {
            // Stretched shape anchored at the lowest fretted note.
            int fingers = fingersNeeded(c, lo);
            int fretted = 0;
            for (const auto& p : c) fretted += p.fret > 0;
            if (fingers < 0) {
                if (fretted > 4) continue;
                fingers = fretted;
            }
            addState(lo, fingers, static_cast<double>(span - 3));
        }
    }
    return states;
}

double transitionCost(const State& a, const Event& ea, const State& b, const Event& eb, const Instrument& inst,
                      const FingeringWeights& w, const std::vector<TabNote>& notes) {
    const double da = fretDistanceMm(a.hand + inst.capo, inst.scaleLengthMm);
    const double db = fretDistanceMm(b.hand + inst.capo, inst.scaleLengthMm);
    const double shiftFrets = std::abs(db - da) / 30.0;  // ~30 mm per fret in the lower positions
    const double dt = std::max(0.03, eb.timeS - ea.timeS);
    const double urgency = 1.0 + 0.15 / dt;
    double c = 0.0;
    const bool handFree = a.allOpen || b.allOpen;  // hand can relocate during open strings
    c += w.handMovement * shiftFrets * urgency * (handFree ? 0.3 : 1.0);
    if (a.hand != b.hand && !handFree) c += w.positionShift;
    c += w.climb * std::max(0, b.hand - a.hand);  // going up the neck costs once per position
    // A stepwise melody stays on its string (or the next one): only legato bound notes to a
    // string before, so a step could jump across the neck for free.
    if (w.melodyString > 0 && ea.melody >= 0 && eb.melody >= 0 && eb.timeS - ea.timeS < 0.6) {
        const int pa = notes[ea.idx[static_cast<size_t>(ea.melody)]].pitch;
        const int pb = notes[eb.idx[static_cast<size_t>(eb.melody)]].pitch;
        if (pa != pb && std::abs(pa - pb) <= 5)
            c += w.melodyString * std::abs(a.pos[static_cast<size_t>(ea.melody)].string -
                                           b.pos[static_cast<size_t>(eb.melody)].string);
    }
    c += w.stringJump * std::abs(a.meanString - b.meanString);
    // Hammer-on, pull-off and slide continue on the string of the previous note.
    for (size_t k = 0; k < b.pos.size(); ++k) {
        const TabNote& n = notes[eb.idx[k]];
        if (!isLegato(n.technique)) continue;
        bool sameString = false;
        for (const auto& p : a.pos)
            if (p.string == b.pos[k].string) sameString = true;
        if (!sameString) c += w.legatoString;
    }
    // A string that should still be ringing gets cut by the next note.
    for (size_t k = 0; k < a.pos.size(); ++k) {
        if (notes[ea.idx[k]].endTick() <= eb.start) continue;
        for (const auto& p : b.pos)
            if (p.string == a.pos[k].string && !isLegato(notes[eb.idx[&p - b.pos.data()]].technique))
                c += w.ringingConflict;
    }
    return c;
}

FingeringResult viterbi(const std::vector<TabNote>& notes, const Instrument& inst, const FingeringWeights& w,
                        const std::vector<Event>& events) {
    FingeringResult r;
    r.positions.resize(notes.size());
    r.handPositions.assign(notes.size(), 0);
    r.dropped.assign(notes.size(), 0);
    if (events.empty()) {
        r.feasible = true;
        return r;
    }
    std::vector<std::vector<State>> states(events.size());
    std::vector<std::vector<double>> cost(events.size());
    std::vector<std::vector<int>> back(events.size());
    for (size_t e = 0; e < events.size(); ++e) {
        states[e] = statesFor(events[e], notes, inst, w);
        if (states[e].empty()) return r;  // unplayable event
        cost[e].assign(states[e].size(), kInf);
        back[e].assign(states[e].size(), -1);
    }
    for (size_t s = 0; s < states[0].size(); ++s) cost[0][s] = states[0][s].cost;
    for (size_t e = 1; e < events.size(); ++e) {
        for (size_t s = 0; s < states[e].size(); ++s) {
            double best = kInf;
            int arg = -1;
            for (size_t p = 0; p < states[e - 1].size(); ++p) {
                if (cost[e - 1][p] == kInf) continue;
                const double c = cost[e - 1][p] +
                                 transitionCost(states[e - 1][p], events[e - 1], states[e][s], events[e], inst, w, notes);
                if (c < best) {
                    best = c;
                    arg = static_cast<int>(p);
                }
            }
            cost[e][s] = best + states[e][s].cost;
            back[e][s] = arg;
        }
    }
    const auto& last = cost.back();
    size_t bestS = static_cast<size_t>(std::min_element(last.begin(), last.end()) - last.begin());
    if (last[bestS] == kInf) return r;
    r.feasible = true;
    r.totalCost = last[bestS];
    long s = static_cast<long>(bestS);
    for (size_t e = events.size(); e-- > 0;) {
        const State& st = states[e][static_cast<size_t>(s)];
        for (size_t k = 0; k < events[e].idx.size(); ++k) {
            r.positions[events[e].idx[k]] = st.pos[k];
            r.handPositions[events[e].idx[k]] = st.hand;
            if (!st.dropped.empty() && st.dropped[k]) r.dropped[events[e].idx[k]] = 1;
        }
        s = back[e][static_cast<size_t>(s)];
    }
    return r;
}

}  // namespace

FingeringResult optimizeFingering(const std::vector<TabNote>& notes, const Instrument& inst, const FingeringWeights& w) {
    return viterbi(notes, inst, w, groupEvents(notes));
}

std::vector<AlternativePosition> alternativesForNote(const std::vector<TabNote>& notes, size_t index,
                                                     const Instrument& inst, const FingeringWeights& w) {
    std::vector<AlternativePosition> out;
    if (index >= notes.size()) return out;
    std::vector<TabNote> work = notes;
    work[index].locked = false;
    const FingeringResult best = optimizeFingering(work, inst, w);
    for (const FretPosition& c : candidatePositions(notes[index].pitch, inst)) {
        work[index].position = c;
        work[index].locked = true;
        const FingeringResult r = optimizeFingering(work, inst, w);
        if (!r.feasible) continue;
        out.push_back({c, best.feasible ? r.totalCost - best.totalCost : 0.0, false});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.costDelta < b.costDelta; });
    if (!out.empty()) out.front().optimal = true;
    return out;
}

std::vector<CapoSuggestion> suggestCapo(const std::vector<TabNote>& notes, const Instrument& inst,
                                        const FingeringWeights& w, int maxCapo) {
    std::vector<CapoSuggestion> out;
    for (int capo = 0; capo <= maxCapo && capo < inst.fretCount - 4; ++capo) {
        Instrument i = inst;
        i.capo = capo;
        std::vector<TabNote> work = notes;
        for (auto& n : work) n.locked = false;
        CapoSuggestion s;
        s.capo = capo;
        const FingeringResult r = optimizeFingering(work, i, w);
        s.allPlayable = r.feasible;
        if (!r.feasible) continue;
        int open = 0;
        for (const auto& p : r.positions) open += p.fret == 0;
        s.costPerNote = notes.empty() ? 0.0 : r.totalCost / static_cast<double>(notes.size());
        s.openStringShare = notes.empty() ? 0.0 : static_cast<double>(open) / static_cast<double>(notes.size());
        out.push_back(s);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.costPerNote < b.costPerNote; });
    return out;
}

std::vector<InstrumentGuess> guessInstrument(const std::vector<TabNote>& notes, const Instrument& inst,
                                             const FingeringWeights& w, const InstrumentGuessSettings& s) {
    std::vector<InstrumentGuess> out;
    if (notes.empty()) return out;
    for (const Tuning& t : presetTunings()) {
        if (t.stringCount() != inst.stringCount()) continue;
        Instrument i = inst;
        i.tuning = t;
        i.capo = 0;
        for (const CapoSuggestion& c : suggestCapo(notes, i, w, s.maxCapo)) {
            InstrumentGuess g;
            g.tuning = t;
            g.capo = c.capo;
            g.costPerNote = c.costPerNote;
            g.openStringShare = c.openStringShare;
            g.score = c.costPerNote + (t.openPitches == standardTuning().openPitches ? 0.0 : s.nonStandardPenalty) +
                      s.capoPenalty * c.capo;
            out.push_back(g);
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.score < b.score; });
    return out;
}

}  // namespace fl

namespace fl {

std::optional<InstrumentGuess> suggestInstrument(const std::vector<TabNote>& notes, const Instrument& inst,
                                                 const FingeringWeights& w, double margin,
                                                 const InstrumentGuessSettings& s) {
    if (notes.size() < 12) return std::nullopt;  // too little to judge
    const std::vector<InstrumentGuess> list = guessInstrument(notes, inst, w, s);
    if (list.empty()) return std::nullopt;
    const InstrumentGuess& best = list.front();
    auto isCurrent = [&](const InstrumentGuess& g) {
        return g.tuning.openPitches == inst.tuning.openPitches && g.capo == inst.capo;
    };
    if (isCurrent(best)) return std::nullopt;
    for (const InstrumentGuess& g : list)
        if (isCurrent(g)) return g.score - best.score >= margin ? std::optional(best) : std::nullopt;
    return std::nullopt;  // the current instrument is not among the candidates (custom tuning, high capo)
}

}  // namespace fl
