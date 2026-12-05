#include <catch_amalgamated.hpp>
#include <fstream>
#include <set>

#include "app/editing.h"
#include "export/midi_export.h"
#include "export/pdf_export.h"
#include "test_helpers.h"

using namespace fl;

namespace {
Project song(int bars) {
    Project p;
    p.title = "Export test";
    p.tempoMap = TempoMap::constant(100, bars * 2.4 + 2);
    const int pattern[][2] = {{6, 0}, {4, 2}, {3, 2}, {2, 0}, {1, 3}, {2, 1}, {3, 0}, {5, 3}};
    for (int b = 0; b < bars; ++b) {
        const Tick bar = b * 4 * kPPQ;
        if (b % 4 == 3) {  // a chord + rest bar
            addNote(p, bar, 5, 3, 2 * kPPQ);
            addNote(p, bar, 4, 2, 2 * kPPQ);
            addNote(p, bar, 2, 1, 2 * kPPQ);
            continue;
        }
        for (int i = 0; i < 8; ++i) addNote(p, bar + i * kPPQ / 2, pattern[i][0], pattern[i][1], kPPQ / 2);
    }
    return p;
}
uint32_t be32(const std::vector<uint8_t>& b, size_t at) {
    return (uint32_t(b[at]) << 24) | (uint32_t(b[at + 1]) << 16) | (uint32_t(b[at + 2]) << 8) | b[at + 3];
}
}  // namespace

TEST_CASE("MIDI export: valid SMF with one channel per string") {
    Project p = song(2);
    auto bytes = buildMidiFile(p);
    REQUIRE(bytes.size() > 50);
    CHECK(std::string(bytes.begin(), bytes.begin() + 4) == "MThd");
    CHECK(be32(bytes, 4) == 6);
    CHECK(bytes[9] == 1);    // format 1
    CHECK(bytes[11] == 2);   // tracks
    CHECK(((bytes[12] << 8) | bytes[13]) == kPPQ);
    // Walk the chunks
    size_t at = 14;
    int tracks = 0, noteOns = 0;
    std::set<int> channels;
    while (at < bytes.size()) {
        REQUIRE(std::string(bytes.begin() + static_cast<long>(at), bytes.begin() + static_cast<long>(at) + 4) == "MTrk");
        const uint32_t len = be32(bytes, at + 4);
        const size_t end = at + 8 + len;
        REQUIRE(end <= bytes.size());
        CHECK(bytes[end - 3] == 0xFF);  // end of track
        CHECK(bytes[end - 2] == 0x2F);
        for (size_t i = at + 8; i + 2 < end; ++i)
            if ((bytes[i] & 0xF0) == 0x90 && bytes[i + 2] > 0 && bytes[i + 1] < 128 && tracks == 1) {
                ++noteOns;
                channels.insert(bytes[i] & 0x0F);
            }
        at = end;
        ++tracks;
    }
    CHECK(tracks == 2);
    CHECK(noteOns >= static_cast<int>(p.notes.size()));
    CHECK(channels.size() >= 4);
    auto dir = fltest::tempDir("midi");
    exportMidi(p, dir / "x.mid");
    CHECK(std::filesystem::file_size(dir / "x.mid") == bytes.size());
}

TEST_CASE("PDF export: paginated vector document") {
    auto dir = fltest::tempDir("pdf");
    Project small = song(3);
    small.instrument.capo = 2;
    PdfOptions opt;
    opt.appVersion = "test";
    PdfResult r = exportPdf(small, dir / "small.pdf", opt);
    CHECK(r.pages == 1);
    CHECK(r.bars == 3);
    std::ifstream f(dir / "small.pdf", std::ios::binary);
    std::string head(5, '\0');
    f.read(head.data(), 5);
    CHECK(head == "%PDF-");

    Project big = song(80);
    PdfResult rb = exportPdf(big, dir / "big.pdf", opt);
    CHECK(rb.pages >= 2);
    CHECK(rb.systems >= 10);
    CHECK(rb.bars == 80);

    PdfOptions range = opt;
    range.firstBar = 4;
    range.lastBar = 7;
    PdfResult rr = exportPdf(big, dir / "range.pdf", range);
    CHECK(rr.bars == 4);
    CHECK(rr.pages == 1);
    CHECK_THROWS(exportPdf(big, dir / "nope" / "x" / "y.pdf", opt));
}
