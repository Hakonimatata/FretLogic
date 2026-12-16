#include "tab/repeats.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <tuple>

namespace fl {

std::string barPrintKey(const Measure& m, const std::vector<TabNote>& notes) {
    std::string key;
    for (const RhythmEvent& e : m.events) {
        key += std::to_string(e.start - m.start) + ':' + std::to_string(e.duration) + ':' + std::to_string(e.value.base) +
               (e.value.dotted ? "d" : "") + (e.value.triplet ? "t" : "") + (e.rest ? "r" : "") + '[';
        std::vector<std::string> chord;
        for (size_t ni : e.notes) {
            if (ni >= notes.size()) continue;
            const TabNote& n = notes[ni];
            chord.push_back(std::to_string(n.position.string) + '/' + std::to_string(n.position.fret) + '/' +
                            std::to_string(static_cast<int>(n.technique)) + '/' + std::to_string(n.bendSemitones) +
                            (n.letRing ? "L" : ""));
        }
        std::sort(chord.begin(), chord.end());
        for (const std::string& c : chord) key += c + ',';
        key += ']';
    }
    return key;
}

namespace {

// The notes of a bar as (16th position, string, fret[, technique]) keys with their indices.
std::vector<std::pair<std::string, size_t>> noteKeys(const Measure& m, const std::vector<TabNote>& notes, bool technique) {
    std::vector<std::pair<std::string, size_t>> keys;
    const Tick sixteenth = kPPQ / 4;
    for (const RhythmEvent& e : m.events)
        for (size_t ni : e.notes) {
            if (ni >= notes.size()) continue;
            const TabNote& n = notes[ni];
            const long pos = static_cast<long>(std::lround(static_cast<double>(e.start - m.start) / sixteenth));
            std::string k = std::to_string(pos) + '/' + std::to_string(n.position.string) + '/' + std::to_string(n.position.fret);
            if (technique) k += '/' + std::to_string(static_cast<int>(n.technique)) + '/' + std::to_string(n.bendSemitones);
            keys.emplace_back(std::move(k), ni);
        }
    std::sort(keys.begin(), keys.end());
    return keys;
}

// The entries of a that b lacks (a multiset difference by key).
std::vector<size_t> missingIn(const std::vector<std::pair<std::string, size_t>>& a,
                              const std::vector<std::pair<std::string, size_t>>& b) {
    std::vector<size_t> out;
    size_t j = 0;
    for (const auto& [key, idx] : a) {
        while (j < b.size() && b[j].first < key) ++j;
        if (j < b.size() && b[j].first == key) ++j;
        else out.push_back(idx);
    }
    return out;
}

}  // namespace

int barNoteDifference(const Measure& a, const Measure& b, const std::vector<TabNote>& notes) {
    const auto ka = noteKeys(a, notes, false), kb = noteKeys(b, notes, false);
    return static_cast<int>(std::max(missingIn(ka, kb).size(), missingIn(kb, ka).size()));
}

BarDifference barDifference(const Measure& a, const Measure& b, const std::vector<TabNote>& notes) {
    const auto ka = noteKeys(a, notes, true), kb = noteKeys(b, notes, true);
    return {missingIn(ka, kb), missingIn(kb, ka)};
}

namespace {

// Which bars count as alike, with the answers cached (the fold search asks for the same
// pairs many times).
class BarMatcher {
public:
    BarMatcher(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first, int last, int tolerance)
        : measures_(measures), notes_(notes), tolerance_(tolerance), n_(measures.size()) {
        keyId_.assign(n_, -1);
        empty_.assign(n_, true);
        noteCount_.assign(n_, 0);
        std::map<std::string, int> ids;
        for (int m = first; m <= last; ++m) {
            const auto mi = static_cast<size_t>(m);
            keyId_[mi] = ids.emplace(barPrintKey(measures[mi], notes), static_cast<int>(ids.size())).first->second;
            for (const RhythmEvent& e : measures[mi].events) {
                if (!e.rest && !e.notes.empty()) empty_[mi] = false;
                noteCount_[mi] += static_cast<int>(e.notes.size());
            }
        }
        if (tolerance_ > 0) memo_.assign(n_ * n_, -1);
    }

    bool exact(int a, int b) const { return keyId_[static_cast<size_t>(a)] == keyId_[static_cast<size_t>(b)]; }
    bool empty(int a) const { return empty_[static_cast<size_t>(a)]; }

    bool same(int a, int b) const {
        if (exact(a, b)) return true;
        if (tolerance_ <= 0 || empty(a) || empty(b)) return false;
        signed char& m = memo_[static_cast<size_t>(a) * n_ + static_cast<size_t>(b)];
        if (m < 0) {
            const int diff = barNoteDifference(measures_[static_cast<size_t>(a)], measures_[static_cast<size_t>(b)], notes_);
            // Only another technique or note value: alike enough. Other notes: bars of three
            // notes or more, at most `tolerance` notes apart.
            const bool fewNotes = noteCount_[static_cast<size_t>(a)] < 3 || noteCount_[static_cast<size_t>(b)] < 3;
            m = diff == 0 || (!fewNotes && diff <= tolerance_) ? 1 : 0;
        }
        return m == 1;
    }

    bool sameRun(int a, int b, int len) const {
        for (int k = 0; k < len; ++k)
            if (!same(a + k, b + k)) return false;
        return true;
    }

    bool allEmpty(int a, int len) const {
        for (int k = 0; k < len; ++k)
            if (!empty(a + k)) return false;
        return true;
    }

private:
    const std::vector<Measure>& measures_;
    const std::vector<TabNote>& notes_;
    int tolerance_;
    size_t n_;
    std::vector<int> keyId_;
    std::vector<bool> empty_;
    std::vector<int> noteCount_;
    mutable std::vector<signed char> memo_;
};

// A passage of `len` bars from `start`, played `times` times in a row; with an ending, twice
// with other last `ending` bars (first and second endings).
struct Fold {
    int start = 0, len = 0, times = 0, ending = 0;
    int saving = 0;  // bars not printed
    int span() const { return ending > 0 ? 2 * len : times * len; }
    int common() const { return len - ending; }
};

std::vector<Fold> findFolds(const BarMatcher& bm, int first, int last, const RepeatOptions& o) {
    std::vector<Fold> cands;
    const int minLen = std::max(1, o.minBlockBars);
    for (int i = first; i <= last; ++i)
        for (int len = minLen; len <= o.maxBlockBars && i + 2 * len - 1 <= last; ++len) {
            if (!bm.allEmpty(i, len)) {
                int times = 1;
                while (i + (times + 1) * len - 1 <= last && bm.sameRun(i, i + times * len, len)) ++times;
                // Fewer passes too: a later fold may need the last of them.
                for (int t = 2; t <= times; ++t) cands.push_back({i, len, t, 0, len * (t - 1)});
            }
            // Played again with other last bars: first and second endings.
            for (int e = 1; e <= o.maxEndingBars; ++e) {
                const int common = len - e;
                if (common < minLen || e > common) break;
                if (bm.allEmpty(i, common)) continue;
                if (bm.sameRun(i, i + len, common) && !bm.same(i + common, i + len + common))
                    cands.push_back({i, len, 2, e, common});
            }
        }
    // The folds that save the most first; then the longer passage, without endings, earlier.
    std::sort(cands.begin(), cands.end(), [](const Fold& a, const Fold& b) {
        return std::make_tuple(-a.saving, -a.len, a.ending, a.start) < std::make_tuple(-b.saving, -b.len, b.ending, b.start);
    });
    std::vector<bool> used(static_cast<size_t>(last + 1), false);
    std::vector<Fold> chosen;
    for (const Fold& f : cands) {
        bool free = true;
        for (int b = f.start; b < f.start + f.span() && free; ++b) free = !used[static_cast<size_t>(b)];
        if (!free) continue;
        for (int b = f.start; b < f.start + f.span(); ++b) used[static_cast<size_t>(b)] = true;
        chosen.push_back(f);
    }
    std::sort(chosen.begin(), chosen.end(), [](const Fold& a, const Fold& b) { return a.start < b.start; });
    return chosen;
}

// A run of bars [start, start+len) that plays the earlier bars [source, source+len) again.
struct Section {
    int start = 0, len = 0, source = 0;
};

// Sections that come back later: runs of bars printed on their own (`plain`) that repeat
// earlier bars printed with their notes (`shown`), the longest first from the left.
std::vector<Section> findSections(const BarMatcher& bm, int first, int last, const std::vector<bool>& plain,
                                  const std::vector<bool>& shown, int minLen) {
    std::vector<Section> out;
    std::vector<bool> taken(plain.size(), false);  // a later section: not a source
    auto at = [](const std::vector<bool>& v, int b) { return v[static_cast<size_t>(b)]; };
    for (int j = first; j <= last;) {
        Section best;
        if (at(plain, j) && !bm.empty(j))
            for (int s = first; s + minLen - 1 < j; ++s) {
                int len = 0;
                while (j + len <= last && s + len < j && at(plain, j + len) && at(shown, s + len) && !at(taken, s + len) &&
                       bm.same(j + len, s + len))
                    ++len;
                while (len > 0 && bm.empty(j + len - 1)) --len;  // no trailing empty bars
                if (len >= minLen && len > best.len) best = {j, len, s};
            }
        if (best.len == 0) {
            ++j;
            continue;
        }
        for (int k = 0; k < best.len; ++k) taken[static_cast<size_t>(j + k)] = true;
        out.push_back(best);
        j += best.len;
    }
    return out;
}

}  // namespace

std::vector<PrintedBar> printedBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first,
                                    int last, const RepeatOptions& o) {
    std::vector<PrintedBar> out;
    last = std::min(last, static_cast<int>(measures.size()) - 1);
    first = std::max(first, 0);
    if (last < first) return out;
    auto single = [](int m) {
        PrintedBar b;
        b.measure = m;
        b.plays = {m};
        return b;
    };
    if (!o.condense) {
        for (int m = first; m <= last; ++m) out.push_back(single(m));
        return out;
    }
    const BarMatcher bm(measures, notes, first, last, o.tolerance);
    const std::vector<Fold> folds = findFolds(bm, first, last, o);

    // Bars printed on their own, and bars printed with their notes (sources for sections).
    const auto n = static_cast<size_t>(last + 1);
    std::vector<bool> plain(n, true), shown(n, true);
    std::vector<int> foldAt(n, -1);
    for (size_t f = 0; f < folds.size(); ++f) {
        const Fold& fd = folds[f];
        foldAt[static_cast<size_t>(fd.start)] = static_cast<int>(f);
        for (int b = fd.start; b < fd.start + fd.span(); ++b) {
            plain[static_cast<size_t>(b)] = false;
            const int pass = (b - fd.start) / fd.len, k = (b - fd.start) % fd.len;
            shown[static_cast<size_t>(b)] = pass == 0 || (fd.ending > 0 && k >= fd.common());
        }
    }
    std::vector<int> sectionAt(n, -1), sameAs(n, -1);
    std::vector<Section> sections;
    if (o.earlier != EarlierSections::WriteOut) {
        sections = findSections(bm, first, last, plain, shown, std::max(1, o.minSectionBars));
        for (size_t s = 0; s < sections.size(); ++s) {
            sectionAt[static_cast<size_t>(sections[s].start)] = static_cast<int>(s);
            for (int k = 0; k < sections[s].len; ++k) sameAs[static_cast<size_t>(sections[s].start + k)] = sections[s].source + k;
        }
    }

    for (int i = first; i <= last;) {
        const auto ii = static_cast<size_t>(i);
        if (foldAt[ii] >= 0) {
            const Fold& f = folds[static_cast<size_t>(foldAt[ii])];
            const bool volta = f.ending > 0;
            bool varies = false;  // a folded pass is only nearly alike (tolerance)
            for (int t = 1; t < f.times; ++t)
                for (int k = 0; k < f.common(); ++k) varies |= !bm.exact(i + k, i + t * f.len + k);
            for (int k = 0; k < f.len; ++k) {
                PrintedBar b = single(i + k);
                b.plays.clear();
                b.varies = varies;
                b.repeatStart = k == 0;
                // The passes it stands for; a first ending is played once.
                const bool firstEnding = volta && k >= f.common();
                for (int t = 0; t < (firstEnding ? 1 : f.times); ++t) b.plays.push_back(i + k + t * f.len);
                if (firstEnding) b.ending = 1;
                if (k == f.len - 1) {
                    b.repeatEnd = true;
                    b.times = f.times;
                }
                out.push_back(b);
            }
            for (int k = f.common(); volta && k < f.len; ++k) {
                PrintedBar second = single(i + f.len + k);
                second.ending = 2;
                out.push_back(second);
            }
            i += f.span();
        } else if (sectionAt[ii] >= 0 && o.earlier == EarlierSections::Refer) {
            const Section& s = sections[static_cast<size_t>(sectionAt[ii])];
            PrintedBar b = single(i);
            b.plays.clear();
            for (int k = 0; k < s.len; ++k) b.plays.push_back(i + k);
            b.referFirst = s.source;
            b.referLast = s.source + s.len - 1;
            out.push_back(b);
            i += s.len;
        } else {
            PrintedBar b = single(i);
            b.sameAs = sameAs[ii];
            out.push_back(b);
            ++i;
        }
    }
    return out;
}

std::vector<PrintedBar> printedBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes, int first,
                                    int last, bool condense, int tolerance, int maxBlockBars) {
    RepeatOptions o;
    o.condense = condense;
    o.tolerance = tolerance;
    o.maxBlockBars = maxBlockBars;
    return printedBars(measures, notes, first, last, o);
}

std::vector<NearlyAlikeBar> nearlyAlikeBars(const std::vector<Measure>& measures, const std::vector<TabNote>& notes,
                                            int first, int last, const RepeatOptions& options) {
    RepeatOptions o = options;
    o.condense = true;
    o.tolerance = std::max(2, options.tolerance);
    // Sections that come back later count when the page refers to them or marks them.
    if (o.earlier == EarlierSections::Refer) o.earlier = EarlierSections::Mark;
    const std::vector<PrintedBar> loose = printedBars(measures, notes, first, last, o);
    const BarMatcher exact(measures, notes, std::max(first, 0), std::min(last, static_cast<int>(measures.size()) - 1), 0);
    std::vector<NearlyAlikeBar> out;
    auto add = [&](int bar, int like) {
        if (exact.exact(bar, like)) return;
        out.push_back({bar, like,
                       barDifference(measures[static_cast<size_t>(bar)], measures[static_cast<size_t>(like)], notes)});
    };
    for (const PrintedBar& b : loose) {
        for (size_t t = 1; t < b.plays.size() && !b.isReference(); ++t) add(b.plays[t], b.plays[0]);
        if (b.sameAs >= 0) add(b.measure, b.sameAs);
    }
    std::sort(out.begin(), out.end(), [](const NearlyAlikeBar& a, const NearlyAlikeBar& b) { return a.bar < b.bar; });
    return out;
}

}  // namespace fl
