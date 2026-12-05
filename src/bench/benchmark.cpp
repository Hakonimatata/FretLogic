#include "bench/benchmark.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cstdio>
#include <map>
#include <sstream>

#include "core/paths.h"

namespace fl {

int BenchmarkReference::notes() const {
    int n = 0;
    for (const auto& e : events)
        for (const auto& r : e.notes) n += r.tied ? 0 : 1;
    return n;
}

BenchmarkReference loadReference(const std::filesystem::path& file) {
    QFile f(QString::fromStdString(pathToUtf8(file)));
    if (!f.open(QIODevice::ReadOnly)) throw BenchmarkError("Cannot open " + pathToUtf8(file));
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (doc.isNull()) throw BenchmarkError("Invalid JSON in " + pathToUtf8(file) + ": " + err.errorString().toStdString());
    const QJsonObject o = doc.object();
    BenchmarkReference ref;
    ref.title = o.value("title").toString().toStdString();
    std::string names;
    for (const auto& v : o.value("tuning").toArray()) names += v.toString().toStdString() + " ";
    try {
        ref.instrument.tuning = Tuning::fromNames("Reference", names);
        ref.instrument.capo = o.value("capo").toInt(0);
        ref.instrument.validate();
    } catch (const std::exception& e) {
        throw BenchmarkError(std::string("Invalid instrument: ") + e.what());
    }
    const QJsonArray ts = o.value("time_signature").toArray();
    if (ts.size() == 2) ref.timeSignature = {ts[0].toInt(4), ts[1].toInt(4)};
    ref.media = (file.parent_path() / utf8ToPath(o.value("media").toString().toStdString())).lexically_normal();
    ref.durationS = o.value("duration_s").toDouble();
    const QJsonArray clip = o.value("clip_s").toArray();
    if (clip.size() == 2) {
        ref.clipStartS = clip[0].toDouble();
        ref.clipEndS = clip[1].toDouble();
        if (ref.clipStartS < 0 || (ref.clipEndS > 0 && ref.clipEndS <= ref.clipStartS))
            throw BenchmarkError("Invalid clip_s");
    }

    std::map<int, std::vector<RefEvent>> bars;
    const QJsonObject b = o.value("bars").toObject();
    for (auto it = b.begin(); it != b.end(); ++it) {
        const int bar = it.key().toInt();
        for (const auto& ev : it.value().toArray()) {
            RefEvent e;
            e.bar = bar;
            std::istringstream in(ev.toString().toStdString());
            std::string tok;
            while (in >> tok) {
                RefNote n;
                char tech = 0;
                if (!tok.empty() && std::isalpha(static_cast<unsigned char>(tok.back()))) {
                    tech = tok.back();
                    tok.pop_back();
                }
                const auto colon = tok.find(':');
                if (colon == std::string::npos) throw BenchmarkError("Bad note '" + tok + "' in bar " + std::to_string(bar));
                n.position = {std::stoi(tok.substr(0, colon)), std::stoi(tok.substr(colon + 1))};
                if (!ref.instrument.isValid(n.position))
                    throw BenchmarkError("Invalid position '" + tok + "' in bar " + std::to_string(bar));
                n.pitch = ref.instrument.pitchAt(n.position);
                if (tech == 'h') n.technique = Technique::HammerOn;
                else if (tech == 'p') n.technique = Technique::PullOff;
                else if (tech == 's') n.technique = Technique::Slide;
                else if (tech == 'r') n.tied = true;
                e.notes.push_back(n);
            }
            bars[bar].push_back(std::move(e));
        }
    }
    const QJsonObject rh = o.value("rhythm").toObject();
    ref.hasRhythm = !rh.isEmpty();
    for (auto it = rh.begin(); it != rh.end(); ++it) {
        auto bar = bars.find(it.key().toInt());
        const QJsonArray d = it.value().toArray();
        if (bar == bars.end() || static_cast<size_t>(d.size()) != bar->second.size())
            throw BenchmarkError("rhythm of bar " + it.key().toStdString() + " does not match its events");
        for (qsizetype k = 0; k < d.size(); ++k) bar->second[static_cast<size_t>(k)].beats = d[k].toDouble();
    }
    double beat = 0.0;
    for (const auto& v : o.value("play_order").toArray()) {
        auto it = bars.find(v.toInt());
        if (it == bars.end()) throw BenchmarkError("play_order refers to missing bar " + std::to_string(v.toInt()));
        for (auto e : it->second) {
            if (ref.hasRhythm) {
                if (e.beats < 0) throw BenchmarkError("bar " + std::to_string(e.bar) + " has no rhythm");
                e.startBeat = beat;
                beat += e.beats;
            }
            ref.events.push_back(e);
        }
    }
    if (ref.events.empty()) throw BenchmarkError("Reference has no events");
    return ref;
}

namespace {

struct PredEvent {
    std::vector<size_t> idx;  // into the filtered note list
};

int shared(const std::vector<int>& a, const std::vector<int>& b) {
    // multiset intersection of sorted pitch lists
    int n = 0;
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {
            ++n;
            ++i;
            ++j;
        } else if (a[i] < b[j]) {
            ++i;
        } else {
            ++j;
        }
    }
    return n;
}

}  // namespace

BenchmarkScore scoreTab(const BenchmarkReference& ref, const std::vector<TabNote>& input, double minConfidence) {
    BenchmarkScore s;
    s.noteMatched.assign(input.size(), false);
    s.matchedEvent.assign(input.size(), -1);
    s.matchedRef.assign(input.size(), -1);
    std::vector<size_t> order;
    for (size_t i = 0; i < input.size(); ++i)
        if (input[i].confidence >= minConfidence) order.push_back(i);
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return input[a].startTick < input[b].startTick; });
    std::vector<PredEvent> pred;
    for (size_t k = 0; k < order.size(); ++k) {
        if (pred.empty() || input[order[k]].startTick != input[pred.back().idx.front()].startTick) pred.push_back({});
        pred.back().idx.push_back(order[k]);
    }

    // Reference pitch sets (tied notes are not played again, so not expected).
    std::vector<std::vector<int>> rp(ref.events.size()), pp(pred.size());
    for (size_t i = 0; i < ref.events.size(); ++i) {
        for (const auto& n : ref.events[i].notes)
            if (!n.tied) rp[i].push_back(n.pitch);
        std::sort(rp[i].begin(), rp[i].end());
    }
    for (size_t j = 0; j < pred.size(); ++j) {
        for (size_t k : pred[j].idx) pp[j].push_back(input[k].pitch);
        std::sort(pp[j].begin(), pp[j].end());
    }

    const size_t R = rp.size(), P = pp.size();
    constexpr double kGap = 0.15;
    std::vector<double> D((R + 1) * (P + 1), 0.0);
    std::vector<char> B((R + 1) * (P + 1), 0);
    auto at = [&](size_t i, size_t j) -> size_t { return i * (P + 1) + j; };
    for (size_t i = 1; i <= R; ++i) {
        D[at(i, 0)] = D[at(i - 1, 0)] - kGap;
        B[at(i, 0)] = 1;
    }
    for (size_t j = 1; j <= P; ++j) {
        D[at(0, j)] = D[at(0, j - 1)] - kGap;
        B[at(0, j)] = 2;
    }
    for (size_t i = 1; i <= R; ++i)
        for (size_t j = 1; j <= P; ++j) {
            const int m = shared(rp[i - 1], pp[j - 1]);
            double best = D[at(i - 1, j - 1)] + (m > 0 ? m : -0.5);
            char arg = 0;
            if (D[at(i - 1, j)] - kGap > best) {
                best = D[at(i - 1, j)] - kGap;
                arg = 1;
            }
            if (D[at(i, j - 1)] - kGap > best) {
                best = D[at(i, j - 1)] - kGap;
                arg = 2;
            }
            D[at(i, j)] = best;
            B[at(i, j)] = arg;
        }

    for (const auto& e : ref.events)
        for (const auto& n : e.notes)
            if (!n.tied) {
                ++s.refNotes;
                if (isLegato(n.technique)) ++s.refLegato;
            }
    s.predNotes = static_cast<int>(order.size());
    for (size_t k : order)
        if (isLegato(input[k].technique)) ++s.predLegato;
    s.refEvents = static_cast<int>(R);
    s.predEvents = static_cast<int>(P);

    int matchedRefLegato = 0, matchedPredLegato = 0;
    size_t i = R, j = P;
    while (i > 0 || j > 0) {
        const char arg = (i > 0 && j > 0) ? B[at(i, j)] : (i > 0 ? 1 : 2);
        if (arg == 0) {
            const RefEvent& re = ref.events[i - 1];
            std::vector<bool> used(re.notes.size(), false);
            s.eventPairs.emplace_back(static_cast<int>(i - 1), static_cast<int>(j - 1));
            for (size_t k : pred[j - 1].idx) {
                const TabNote& n = input[k];
                for (size_t r = 0; r < re.notes.size(); ++r) {
                    const RefNote& rn = re.notes[r];
                    if (used[r] || rn.tied || rn.pitch != n.pitch) continue;
                    used[r] = true;
                    s.noteMatched[k] = true;
                    s.matchedEvent[k] = static_cast<int>(i - 1);
                    s.matchedRef[k] = static_cast<int>(r);
                    ++s.matchedNotes;
                    if (rn.position == n.position) ++s.positionMatches;
                    const bool rl = isLegato(rn.technique), pl = isLegato(n.technique);
                    if (rl) ++matchedRefLegato;
                    if (pl) ++matchedPredLegato;
                    if (rl && pl) ++s.legatoHits;
                    break;
                }
            }
            --i;
            --j;
        } else if (arg == 1) {
            --i;
        } else {
            --j;
        }
    }
    s.precision = s.predNotes ? static_cast<double>(s.matchedNotes) / s.predNotes : 0.0;
    s.recall = s.refNotes ? static_cast<double>(s.matchedNotes) / s.refNotes : 0.0;
    s.f1 = s.precision + s.recall > 0 ? 2 * s.precision * s.recall / (s.precision + s.recall) : 0.0;
    s.positionAccuracy = s.matchedNotes ? static_cast<double>(s.positionMatches) / s.matchedNotes : 0.0;
    s.legatoPrecision = matchedPredLegato ? static_cast<double>(s.legatoHits) / matchedPredLegato : 0.0;
    s.legatoRecall = matchedRefLegato ? static_cast<double>(s.legatoHits) / matchedRefLegato : 0.0;

    std::sort(s.eventPairs.begin(), s.eventPairs.end());
    if (ref.hasRhythm) {
        std::vector<std::pair<double, double>> pos;  // (written beat, generated beat) per aligned non-grace event
        for (const auto& [r, p] : s.eventPairs)
            if (ref.events[static_cast<size_t>(r)].beats > 0)
                pos.emplace_back(ref.events[static_cast<size_t>(r)].startBeat,
                                 static_cast<double>(input[pred[static_cast<size_t>(p)].idx.front()].startTick) / kPPQ);
        for (double scale : {1.0, 0.5, 2.0}) {
            int hits = 0;
            for (size_t k = 1; k < pos.size(); ++k)
                if (std::abs(scale * (pos[k].second - pos[k - 1].second) - (pos[k].first - pos[k - 1].first)) < 0.124)
                    ++hits;
            if (hits > s.rhythmHits) {
                s.rhythmHits = hits;
                s.rhythmScale = scale;
            }
        }
        s.rhythmPairs = pos.size() > 1 ? static_cast<int>(pos.size()) - 1 : 0;
        s.rhythmAccuracy = s.rhythmPairs ? static_cast<double>(s.rhythmHits) / s.rhythmPairs : 0.0;
    }
    return s;
}

std::string formatScore(const BenchmarkScore& s) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "notes F1 %.3f (P %.3f, R %.3f; %d matched / %d predicted / %d reference)\n"
                  "events: %d predicted / %d reference\n"
                  "string/fret agreement on matched notes: %.3f (%d)\n"
                  "legato (h/p/slide): P %.3f, R %.3f (%d hits, %d predicted, %d in reference)",
                  s.f1, s.precision, s.recall, s.matchedNotes, s.predNotes, s.refNotes, s.predEvents, s.refEvents,
                  s.positionAccuracy, s.positionMatches, s.legatoPrecision, s.legatoRecall, s.legatoHits, s.predLegato,
                  s.refLegato);
    std::string out = buf;
    if (s.rhythmPairs) {
        std::snprintf(buf, sizeof buf, "\nrhythm: %.3f of %d note-to-note distances as written (tempo x%g)",
                      s.rhythmAccuracy, s.rhythmPairs, s.rhythmScale);
        out += buf;
    }
    return out;
}

}  // namespace fl
