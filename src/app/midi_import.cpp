#include "app/midi_import.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>

#include "app/editing.h"
#include "core/paths.h"
#include "guitar/fretboard.h"

namespace fl {

namespace {

class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), end_(data + size) {}
    bool atEnd() const { return p_ >= end_; }
    size_t left() const { return static_cast<size_t>(end_ - p_); }
    uint8_t u8() {
        if (p_ >= end_) throw std::runtime_error("The MIDI file ends too early");
        return *p_++;
    }
    uint8_t peek() const {
        if (p_ >= end_) throw std::runtime_error("The MIDI file ends too early");
        return *p_;
    }
    uint32_t be(int bytes) {
        uint32_t v = 0;
        for (int i = 0; i < bytes; ++i) v = (v << 8) | u8();
        return v;
    }
    uint32_t varlen() {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const uint8_t b = u8();
            v = (v << 7) | (b & 0x7F);
            if (!(b & 0x80)) return v;
        }
        throw std::runtime_error("Invalid variable-length number in the MIDI file");
    }
    std::string text(size_t n) {
        n = std::min(n, left());
        std::string s(reinterpret_cast<const char*>(p_), n);
        p_ += n;
        return s;
    }
    void skip(size_t n) { p_ += std::min(n, left()); }
    const uint8_t* pos() const { return p_; }

private:
    const uint8_t* p_;
    const uint8_t* end_;
};

std::string trimmed(std::string s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) <= ' ' || s.back() == '\0')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && static_cast<unsigned char>(s[i]) <= ' ') ++i;
    return s.substr(i);
}

struct Open {
    int64_t raw;
    double velocity;
};

}  // namespace

Tick MidiSong::endTick() const {
    Tick end = 0;
    for (const MidiNote& n : notes) end = std::max(end, n.start + n.duration);
    return end;
}

TempoMap MidiSong::tempoMap(double minDurationS) const {
    const Tick endT = endTick() + timeSignature.ticksPerBar();
    std::vector<double> beats;
    double t = 0.0;
    size_t seg = 0;
    for (Tick tick = 0;; tick += kPPQ) {
        beats.push_back(t);
        if (beats.size() >= 2 && tick >= endT && t >= minDurationS) break;
        if (beats.size() > 400000) break;  // 50+ hours: a broken file
        // Advance one quarter through the tempo changes inside it.
        Tick from = tick;
        const Tick to = tick + kPPQ;
        while (from < to) {
            while (seg + 1 < tempos.size() && tempos[seg + 1].first <= from) ++seg;
            const Tick segEnd = seg + 1 < tempos.size() ? std::min(to, tempos[seg + 1].first) : to;
            t += static_cast<double>(segEnd - from) / kPPQ * tempos[seg].second * 1e-6;
            from = segEnd;
        }
    }
    return TempoMap(std::move(beats), timeSignature);
}

MidiSong parseMidi(const std::vector<uint8_t>& bytes) {
    Reader r(bytes.data(), bytes.size());
    if (bytes.size() < 14 || r.text(4) != "MThd") throw std::runtime_error("Not a Standard MIDI File");
    const uint32_t hlen = r.be(4);
    if (hlen < 6) throw std::runtime_error("Invalid MIDI header");
    const int format = static_cast<int>(r.be(2));
    const int trackCount = static_cast<int>(r.be(2));
    const uint32_t division = r.be(2);
    r.skip(hlen - 6);
    if (format > 2) throw std::runtime_error("Unsupported MIDI format " + std::to_string(format));
    if (division == 0) throw std::runtime_error("Invalid MIDI time division");

    // Raw file ticks -> FretLogic ticks. SMPTE time is placed on a 120 BPM grid.
    const bool smpte = (division & 0x8000) != 0;
    double rawPerQuarter = static_cast<double>(division);
    if (smpte) {
        const int fps = -static_cast<int8_t>(division >> 8);
        const int tpf = static_cast<int>(division & 0xFF);
        if (fps <= 0 || tpf <= 0) throw std::runtime_error("Invalid SMPTE time division");
        rawPerQuarter = fps * tpf * 0.5;  // half a second per quarter at 120 BPM
    }
    auto toTick = [&](int64_t raw) { return static_cast<Tick>(std::llround(static_cast<double>(raw) * kPPQ / rawPerQuarter)); };

    MidiSong song;
    std::map<Tick, double> tempos;
    Tick tsTick = -1;
    int chunk = 0;
    while (!r.atEnd() && r.left() >= 8 && chunk < trackCount + 64) {
        const std::string id = r.text(4);
        const uint32_t len = r.be(4);
        if (id != "MTrk") {  // unknown chunks are skipped, as the specification asks
            r.skip(len);
            ++chunk;
            continue;
        }
        const size_t avail = std::min<size_t>(len, r.left());
        Reader t(r.pos(), avail);
        r.skip(avail);
        ++chunk;

        const int trackIndex = static_cast<int>(song.tracks.size());
        MidiTrack track;
        std::map<int, std::deque<Open>> open;  // channel << 8 | pitch
        int64_t raw = 0;
        uint8_t status = 0;
        auto noteOff = [&](int ch, int pitch) {
            auto it = open.find(ch << 8 | pitch);
            if (it == open.end() || it->second.empty()) return;
            const Open o = it->second.front();
            it->second.pop_front();
            MidiNote n;
            n.track = trackIndex;
            n.channel = ch;
            n.pitch = pitch;
            n.velocity = o.velocity;
            n.start = toTick(o.raw);
            n.duration = std::max<Tick>(1, toTick(raw) - n.start);
            song.notes.push_back(n);
            ++track.noteCount;
            track.lowPitch = std::min(track.lowPitch, pitch);
            track.highPitch = std::max(track.highPitch, pitch);
            track.channels.insert(ch);
        };
        try {
            while (!t.atEnd()) {
                raw += t.varlen();
                uint8_t b = t.peek();
                if (b & 0x80) {
                    t.u8();
                } else {
                    if (!status) throw std::runtime_error("Running status without a status byte");
                    b = status;  // running status: the data byte is still unread
                }
                if (b == 0xFF) {
                    const uint8_t type = t.u8();
                    const uint32_t mlen = t.varlen();
                    if (type == 0x2F) break;
                    if (type == 0x03 && track.name.empty()) {
                        track.name = trimmed(t.text(mlen));
                    } else if (type == 0x04 && track.instrument.empty()) {
                        track.instrument = trimmed(t.text(mlen));
                    } else if (type == 0x51 && mlen == 3) {
                        const double us = t.be(3);
                        if (us > 0 && !smpte) tempos[toTick(raw)] = us;
                    } else if (type == 0x58 && mlen >= 2) {
                        const int num = t.u8();
                        const int dd = t.u8();
                        t.skip(mlen - 2);
                        const Tick at = toTick(raw);
                        if (tsTick < 0 || at < tsTick) {
                            TimeSignature ts{num, dd < 6 ? 1 << dd : 64};
                            try {
                                ts.validate();
                                song.timeSignature = ts;
                                song.hasTimeSignature = true;
                                tsTick = at;
                            } catch (const std::invalid_argument&) {
                            }
                        }
                    } else {
                        t.skip(mlen);
                    }
                    status = 0;
                    continue;
                }
                if (b == 0xF0 || b == 0xF7) {
                    t.skip(t.varlen());
                    status = 0;
                    continue;
                }
                if (b >= 0xF8 || (b > 0xF0 && b < 0xF7)) continue;  // system messages without data here
                status = b;
                const int kind = b & 0xF0, ch = b & 0x0F;
                const int d1 = t.u8() & 0x7F;
                const int d2 = (kind == 0xC0 || kind == 0xD0) ? 0 : (t.u8() & 0x7F);
                if (kind == 0x90 && d2 > 0) {
                    open[ch << 8 | d1].push_back({raw, d2 / 127.0});
                } else if (kind == 0x80 || kind == 0x90) {
                    noteOff(ch, d1);
                } else if (kind == 0xC0 && track.program < 0) {
                    track.program = d1;
                }
            }
        } catch (const std::runtime_error&) {
            // A truncated track: keep what was read.
        }
        // Notes still sounding at the end of the track end there.
        for (auto& [key, q] : open)
            while (!q.empty()) noteOff(key >> 8, key & 0xFF);
        track.drums = track.noteCount > 0 && track.channels == std::set<int>{9};
        if (track.noteCount == 0) {
            track.lowPitch = track.highPitch = 0;
        }
        song.tracks.push_back(std::move(track));
    }
    if (song.tracks.empty()) throw std::runtime_error("The MIDI file has no tracks");

    if (!song.tracks.front().name.empty() && (song.tracks.front().noteCount == 0 || format == 0))
        song.title = song.tracks.front().name;
    song.tempos.assign(tempos.begin(), tempos.end());
    if (song.tempos.empty() || song.tempos.front().first > 0) song.tempos.insert(song.tempos.begin(), {0, 500000.0});
    std::stable_sort(song.notes.begin(), song.notes.end(), [](const MidiNote& a, const MidiNote& b) {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });
    return song;
}

MidiSong readMidi(const std::filesystem::path& file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open " + pathToUtf8(file));
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return parseMidi(bytes);
}

MidiImportReport importMidi(Project& p, const MidiSong& song, const MidiImportOptions& options,
                            double recordingDurationS) {
    MidiImportReport report;
    std::vector<MidiNote> notes;
    for (const MidiNote& n : song.notes) {
        const bool chosen = options.tracks.empty()
                                ? !song.tracks[static_cast<size_t>(n.track)].drums
                                : options.tracks.count(n.track) > 0;
        if (chosen) notes.push_back(n);
    }
    if (notes.empty()) throw EditError("The chosen MIDI tracks have no notes");

    const Instrument& inst = p.instrument;
    const int strings = inst.stringCount();

    // FretLogic's own export: one channel per string (channel = string - 1).
    if (options.keepStrings) {
        std::set<int> used;
        bool ok = true;
        for (const MidiNote& n : notes) {
            used.insert(n.channel);
            const FretPosition pos{n.channel + 1, n.pitch - inst.effectiveOpenPitch(std::min(n.channel + 1, strings))};
            if (n.channel >= strings || !inst.isValid(pos) || inst.pitchAt(pos) != n.pitch) {
                ok = false;
                break;
            }
        }
        report.stringsFromChannels = ok && used.size() >= 2;
    }

    // Pitches the guitar cannot play: fold by octaves, or leave out.
    if (!report.stringsFromChannels) {
        const int lo = inst.lowestPitch(), hi = inst.highestPitch();
        std::vector<MidiNote> kept;
        for (MidiNote n : notes) {
            if (n.pitch < lo || n.pitch > hi) {
                if (!options.foldOctaves) {
                    ++report.skippedRange;
                    continue;
                }
                while (n.pitch < lo) n.pitch += 12;
                while (n.pitch > hi) n.pitch -= 12;
                if (n.pitch < lo) {  // a range narrower than an octave
                    ++report.skippedRange;
                    continue;
                }
                ++report.folded;
            }
            kept.push_back(n);
        }
        notes = std::move(kept);
    }

    // The same pitch can only sound once: merge notes that start together and end a note
    // where the next one of its pitch starts.
    std::stable_sort(notes.begin(), notes.end(), [](const MidiNote& a, const MidiNote& b) {
        return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start;
    });
    {
        std::vector<MidiNote> out;
        for (const MidiNote& n : notes) {
            if (!out.empty() && out.back().pitch == n.pitch && n.start < out.back().start + out.back().duration) {
                MidiNote& prev = out.back();
                if (n.start == prev.start) {
                    prev.duration = std::max(prev.duration, n.duration);
                    prev.velocity = std::max(prev.velocity, n.velocity);
                    ++report.merged;
                    continue;
                }
                prev.duration = n.start - prev.start;
            }
            out.push_back(n);
        }
        notes = std::move(out);
    }

    // No more notes at once than the guitar has strings: a chord keeps its top and bottom,
    // then its loudest notes; a held note is cut short when a new chord needs its string.
    std::stable_sort(notes.begin(), notes.end(), [](const MidiNote& a, const MidiNote& b) {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });
    if (!report.stringsFromChannels) {
        std::vector<MidiNote> out;
        for (size_t i = 0; i < notes.size();) {
            size_t j = i;
            while (j < notes.size() && notes[j].start == notes[i].start) ++j;
            std::vector<MidiNote> chord(notes.begin() + static_cast<long>(i), notes.begin() + static_cast<long>(j));
            if (static_cast<int>(chord.size()) > strings) {
                std::vector<MidiNote> keep{chord.front(), chord.back()};
                std::vector<MidiNote> inner(chord.begin() + 1, chord.end() - 1);
                std::stable_sort(inner.begin(), inner.end(),
                                 [](const MidiNote& a, const MidiNote& b) { return a.velocity > b.velocity; });
                for (const MidiNote& n : inner)
                    if (static_cast<int>(keep.size()) < strings) keep.push_back(n);
                report.thinned += static_cast<int>(chord.size() - keep.size());
                chord = std::move(keep);
            }
            const Tick t = notes[i].start;
            std::vector<MidiNote*> sounding;
            for (MidiNote& o : out)
                if (o.start + o.duration > t) sounding.push_back(&o);
            std::sort(sounding.begin(), sounding.end(), [](const MidiNote* a, const MidiNote* b) {
                return a->start + a->duration < b->start + b->duration;
            });
            const int excess = static_cast<int>(sounding.size() + chord.size()) - strings;
            for (int k = 0; k < excess && k < static_cast<int>(sounding.size()); ++k)
                sounding[static_cast<size_t>(k)]->duration = t - sounding[static_cast<size_t>(k)]->start;
            out.insert(out.end(), chord.begin(), chord.end());
            i = j;
        }
        notes = std::move(out);
    }

    if (options.replace) {
        p.notes.clear();
        if (options.useTempo) {
            p.tempoMap = song.tempoMap(recordingDurationS);
            p.tempoFromAnalysis = false;
        }
    }
    const Tick offset = std::max<Tick>(0, options.atTick);
    for (const MidiNote& m : notes) {
        TabNote n;
        n.id = newId();
        n.pitch = m.pitch;
        if (report.stringsFromChannels) {
            n.position = {m.channel + 1, m.pitch - inst.effectiveOpenPitch(m.channel + 1)};
            n.locked = true;
        } else {
            n.position = candidatePositions(m.pitch, inst).front();  // until the fingering below
        }
        n.startTick = offset + m.start;
        n.durationTicks = std::max<Tick>(1, m.duration);
        n.onsetS = p.tempoMap.ticksToSeconds(static_cast<double>(n.startTick));
        n.durationS = std::max(0.01, p.tempoMap.ticksToSeconds(static_cast<double>(n.endTick())) - n.onsetS);
        n.velocity = std::clamp(m.velocity, 0.05, 1.0);
        n.confidence = 1.0;
        n.source = NoteSource::Added;
        report.ids.push_back(n.id);
        p.notes.push_back(n);
    }
    reoptimizeFingering(p);
    return report;
}

}  // namespace fl
