#include "tab/rhythm.h"

#include <algorithm>

namespace fl {

Tick NoteValue::ticks() const {
    Tick t = kPPQ * 4 / base;
    if (dotted) t = t * 3 / 2;
    if (triplet) t = t * 2 / 3;
    return t;
}

NoteValue noteValueFor(Tick ticks) {
    NoteValue best{32, false, false};
    Tick bestTicks = 0;
    for (int base : {1, 2, 4, 8, 16, 32}) {
        for (int variant = 0; variant < 3; ++variant) {
            NoteValue v{base, variant == 1, variant == 2};
            if (v.dotted && base == 32) continue;
            const Tick t = v.ticks();
            if (t <= ticks && t > bestTicks) {
                best = v;
                bestTicks = t;
            }
        }
    }
    return best;
}

namespace {

void addRests(std::vector<RhythmEvent>& out, Tick from, Tick to, Tick beatTicks) {
    Tick t = from;
    while (t < to) {
        // Do not cross the next beat boundary unless starting on a beat.
        Tick limit = to - t;
        const Tick toBeat = beatTicks - (t % beatTicks);
        if (toBeat != beatTicks) limit = std::min(limit, toBeat);
        const NoteValue v = noteValueFor(limit);
        const Tick d = std::max<Tick>(v.ticks(), 1);
        out.push_back({t, d, v, true, {}, -1});
        t += d;
    }
}

}  // namespace

std::vector<Measure> buildMeasures(const std::vector<TabNote>& notes, const TimeSignature& ts, Tick minEnd) {
    const Tick bar = ts.ticksPerBar();
    const Tick beat = (ts.denominator == 8 && ts.numerator % 3 == 0) ? kPPQ * 3 / 2 : ts.ticksPerBeat();
    Tick end = minEnd;
    for (const auto& n : notes) end = std::max(end, n.endTick());
    const int barCount = std::max<int>(1, static_cast<int>((end + bar - 1) / bar));
    std::vector<Measure> measures(static_cast<size_t>(barCount));
    for (int m = 0; m < barCount; ++m) {
        measures[static_cast<size_t>(m)].index = m;
        measures[static_cast<size_t>(m)].start = m * bar;
        measures[static_cast<size_t>(m)].end = (m + 1) * bar;
    }

    // Chord events by start tick.
    struct Chord {
        Tick start, duration;
        std::vector<size_t> idx;
    };
    std::vector<Chord> chords;
    for (size_t i = 0; i < notes.size(); ++i) {
        if (chords.empty() || chords.back().start != notes[i].startTick) chords.push_back({notes[i].startTick, 0, {}});
        chords.back().idx.push_back(i);
        chords.back().duration = std::max(chords.back().duration, notes[i].durationTicks);
    }

    int groupId = 0;
    for (Measure& m : measures) {
        Tick cursor = m.start;
        for (size_t c = 0; c < chords.size(); ++c) {
            const Chord& ch = chords[c];
            if (ch.start < m.start || ch.start >= m.end) continue;
            if (ch.start > cursor) addRests(m.events, cursor, ch.start, beat);
            Tick limit = std::min(ch.duration, m.end - ch.start);
            if (c + 1 < chords.size()) limit = std::min(limit, chords[c + 1].start - ch.start);
            const NoteValue v = noteValueFor(std::max<Tick>(limit, 1));
            m.events.push_back({ch.start, v.ticks(), v, false, ch.idx, -1});
            cursor = ch.start + std::max<Tick>(v.ticks(), 1);
        }
        if (cursor < m.end) addRests(m.events, cursor, m.end, beat);

        // Beam eighths and shorter within the same beat.
        for (size_t i = 0; i < m.events.size(); ++i) {
            RhythmEvent& e = m.events[i];
            if (e.rest || e.value.base < 8) continue;
            const Tick beatIndex = (e.start - m.start) / beat;
            if (i > 0) {
                const RhythmEvent& p = m.events[i - 1];
                if (!p.rest && p.value.base >= 8 && (p.start - m.start) / beat == beatIndex && p.beamGroup >= 0) {
                    e.beamGroup = p.beamGroup;
                    continue;
                }
            }
            e.beamGroup = groupId++;
        }
    }
    return measures;
}

}  // namespace fl
