#include "core/paths.h"
#include "export/midi_export.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>

namespace fl {

namespace {

void varlen(std::vector<uint8_t>& out, uint32_t v) {
    uint8_t buf[5];
    int n = 0;
    buf[n++] = v & 0x7F;
    while (v >>= 7) buf[n++] = static_cast<uint8_t>((v & 0x7F) | 0x80);
    while (n) out.push_back(buf[--n]);
}

void be32(std::vector<uint8_t>& out, uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(v >> s));
}

void be16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v >> 8));
    out.push_back(static_cast<uint8_t>(v));
}

struct Ev {
    Tick tick;
    int order;  // note-offs before note-ons at the same tick
    std::vector<uint8_t> data;
};

void writeTrack(std::vector<uint8_t>& file, std::vector<Ev> events) {
    std::stable_sort(events.begin(), events.end(), [](const Ev& a, const Ev& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.order < b.order;
    });
    std::vector<uint8_t> trk;
    Tick now = 0;
    for (const Ev& e : events) {
        varlen(trk, static_cast<uint32_t>(e.tick - now));
        trk.insert(trk.end(), e.data.begin(), e.data.end());
        now = e.tick;
    }
    trk.insert(trk.end(), {0x00, 0xFF, 0x2F, 0x00});
    file.insert(file.end(), {'M', 'T', 'r', 'k'});
    be32(file, static_cast<uint32_t>(trk.size()));
    file.insert(file.end(), trk.begin(), trk.end());
}

}  // namespace

std::vector<uint8_t> buildMidiFile(const Project& p) {
    std::vector<uint8_t> file{'M', 'T', 'h', 'd'};
    be32(file, 6);
    be16(file, 1);  // format 1
    be16(file, 2);  // two tracks
    be16(file, static_cast<uint16_t>(kPPQ));

    // Track 0: tempo per beat interval (variable tempo supported), time signature, name.
    std::vector<Ev> meta;
    const auto& ts = p.tempoMap.timeSignature();
    int dd = 0;
    for (int d = ts.denominator; d > 1; d >>= 1) ++dd;
    meta.push_back({0, 0, {0xFF, 0x58, 0x04, static_cast<uint8_t>(ts.numerator), static_cast<uint8_t>(dd), 24, 8}});
    std::vector<uint8_t> name{0xFF, 0x03};
    varlen(name, static_cast<uint32_t>(p.title.size()));
    name.insert(name.end(), p.title.begin(), p.title.end());
    meta.push_back({0, 0, name});
    const auto& beats = p.tempoMap.beatTimes();
    uint32_t lastTempo = 0;
    for (size_t i = 0; i + 1 < beats.size(); ++i) {
        const uint32_t usPerQuarter = static_cast<uint32_t>(std::lround((beats[i + 1] - beats[i]) * 1e6));
        if (usPerQuarter == lastTempo) continue;
        lastTempo = usPerQuarter;
        meta.push_back({static_cast<Tick>(i) * kPPQ, 1,
                        {0xFF, 0x51, 0x03, static_cast<uint8_t>(usPerQuarter >> 16),
                         static_cast<uint8_t>(usPerQuarter >> 8), static_cast<uint8_t>(usPerQuarter)}});
    }
    writeTrack(file, std::move(meta));

    // Track 1: guitar. GM program 25 (steel acoustic) on every string channel.
    std::vector<Ev> notes;
    for (int ch = 0; ch < std::min(16, p.instrument.stringCount()); ++ch)
        notes.push_back({0, 0, {static_cast<uint8_t>(0xC0 | ch), 25}});
    for (const TabNote& n : p.notes) {
        if (n.muted) continue;  // muted notes are left out
        const uint8_t ch = static_cast<uint8_t>(std::clamp(n.position.string - 1, 0, 15));
        const uint8_t key = static_cast<uint8_t>(std::clamp(n.pitch, 0, 127));
        const uint8_t vel = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(n.velocity * 127)), 1, 127));
        notes.push_back({n.startTick, 2, {static_cast<uint8_t>(0x90 | ch), key, vel}});
        notes.push_back({n.endTick(), 1, {static_cast<uint8_t>(0x80 | ch), key, 0}});
    }
    writeTrack(file, std::move(notes));
    return file;
}

void exportMidi(const Project& p, const std::filesystem::path& file) {
    const auto bytes = buildMidiFile(p);
    std::ofstream f(file, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot write " + pathToUtf8(file));
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!f) throw std::runtime_error("Failed writing " + pathToUtf8(file));
}

}  // namespace fl
