#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <stdexcept>

#include "core/notes.h"

namespace fl {

std::string newId() {
    static thread_local std::mt19937_64 rng{std::random_device{}() ^
                                            static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())};
    static std::atomic<uint32_t> counter{0};
    const uint64_t r = rng();
    char buf[24];
    std::snprintf(buf, sizeof buf, "%08x%04x", static_cast<unsigned>(r & 0xffffffffu),
                  static_cast<unsigned>((counter++ ^ (r >> 32)) & 0xffffu));
    return buf;
}

const char* toString(NoteSource s) {
    switch (s) {
        case NoteSource::Detected: return "detected";
        case NoteSource::Edited: return "edited";
        case NoteSource::Added: return "added";
    }
    return "detected";
}

NoteSource noteSourceFromString(const std::string& s) {
    if (s == "detected") return NoteSource::Detected;
    if (s == "edited") return NoteSource::Edited;
    if (s == "added") return NoteSource::Added;
    throw std::invalid_argument("Unknown note source: " + s);
}

const char* toString(Technique t) {
    switch (t) {
        case Technique::None: return "none";
        case Technique::HammerOn: return "hammer-on";
        case Technique::PullOff: return "pull-off";
        case Technique::Slide: return "slide";
        case Technique::Bend: return "bend";
        case Technique::Harmonic: return "harmonic";
    }
    return "none";
}

Technique techniqueFromString(const std::string& s) {
    for (Technique t : {Technique::None, Technique::HammerOn, Technique::PullOff, Technique::Slide, Technique::Bend,
                        Technique::Harmonic})
        if (s == toString(t)) return t;
    throw std::invalid_argument("Unknown technique: " + s);
}

}  // namespace fl
