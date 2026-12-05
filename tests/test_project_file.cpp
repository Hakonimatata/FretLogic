#include <catch_amalgamated.hpp>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <fstream>

#include "app/editing.h"
#include "audio/audio_file.h"
#include "core/paths.h"
#include "miniz.h"
#include "project/autosave.h"
#include "project/project_file.h"
#include "test_helpers.h"

using namespace fl;

namespace {
Project richProject() {
    Project p;
    p.title = "Test song \u00e6\u00f8\u00e5";
    p.instrument = Instrument{};
    p.instrument.capo = 2;
    p.tempoMap = TempoMap({0.1, 0.6, 1.1, 1.62, 2.1, 2.6}, TimeSignature{3, 4});
    p.tempoFromAnalysis = true;
    p.settings.grid = Subdivision::EighthTriplet;
    p.settings.fingering = FingeringPreset::NearPosition;
    p.settings.targetPosition = 7;
    p.settings.analysis.mode = AnalysisMode::Polyphonic;
    p.analysis.analyzed = true;
    p.analysis.model = "basic-pitch";
    p.analysis.estimatedBpm = 118.5;
    p.analysis.range = std::make_pair(0.5, 2.0);
    DetectedNote d;
    d.id = "d1";
    d.onsetS = 0.1;
    d.offsetS = 0.5;
    d.pitch = 66;
    d.confidence = 0.7;
    d.alternativePitches = {54};
    p.detectedNotes.push_back(d);
    addNote(p, 0, 1, 0, kPPQ);
    const std::string id = addNote(p, kPPQ, 3, 4, kPPQ / 2);
    findNote(p, id)->velocity = 0.42;
    findNote(p, id)->detectedId = "d1";
    findNote(p, id)->source = NoteSource::Edited;
    findNote(p, id)->locked = false;
    return p;
}

void writeZip(const std::filesystem::path& file, const std::string& manifest, const std::string& project) {
    mz_zip_archive zip{};
    REQUIRE(mz_zip_writer_init_heap(&zip, 0, 0));
    mz_zip_writer_add_mem(&zip, "manifest.json", manifest.data(), manifest.size(), 0);
    if (!project.empty()) mz_zip_writer_add_mem(&zip, "project.json", project.data(), project.size(), 0);
    void* buf = nullptr;
    size_t size = 0;
    REQUIRE(mz_zip_writer_finalize_heap_archive(&zip, &buf, &size));
    std::ofstream(file, std::ios::binary).write(static_cast<const char*>(buf), static_cast<std::streamsize>(size));
    mz_zip_writer_end(&zip);
}
}  // namespace

TEST_CASE("project JSON round-trip is lossless") {
    Project p = richProject();
    Project q = projectFromJson(projectToJson(p), kProjectFormatVersion);
    CHECK(q == p);
}

TEST_CASE("save and reopen with an external audio reference (non-ASCII path)") {
    auto dir = fltest::tempDir("project") / utf8ToPath("m\u00e5ling \u00f8ving");
    std::filesystem::create_directories(dir / "audio");
    const auto wav = dir / "audio" / utf8ToPath("gitar \u00e6.wav");
    writeWav16(wav, std::vector<float>(4410, 0.1f), 1, 44100);
    Project p = richProject();
    p.audio = AudioReference{pathToUtf8(wav), pathToUtf8(wav), 44100, 1, 0.1, false, sha256File(wav)};
    const auto file = dir / utf8ToPath("l\u00e5t.fretlogic");
    writeProjectFile(file, {p, {}}, "test");
    ProjectPackage back = readProjectFile(file);
    REQUIRE(back.project.audio);
    CHECK(back.project.audio->path == "audio/gitar \u00e6.wav");  // relative to the project
    auto resolved = resolveAudioPath(back.project, file);
    REQUIRE(resolved);
    CHECK(std::filesystem::equivalent(*resolved, wav));
    CHECK(back.project.notes == p.notes);
    CHECK(back.project.tempoMap == p.tempoMap);
    CHECK(back.project.title == p.title);
    CHECK_FALSE(back.project.createdAt.empty());
    // Moving project + audio together keeps the link.
    const auto moved = fltest::tempDir("project_moved") / "elsewhere";
    std::filesystem::copy(dir, moved, std::filesystem::copy_options::recursive);
    auto pkg2 = readProjectFile(moved / utf8ToPath("l\u00e5t.fretlogic"));
    auto r2 = resolveAudioPath(pkg2.project, moved / utf8ToPath("l\u00e5t.fretlogic"));
    REQUIRE(r2);
    CHECK(std::filesystem::equivalent(*r2, moved / "audio" / utf8ToPath("gitar \u00e6.wav")));
}

TEST_CASE("embedded audio is stored inside the package") {
    auto dir = fltest::tempDir("embedded");
    const auto wav = dir / "take.wav";
    writeWav16(wav, std::vector<float>(2000, 0.2f), 1, 22050);
    Project p = richProject();
    p.audio = AudioReference{pathToUtf8(wav), pathToUtf8(wav), 22050, 1, 0.09, true, ""};
    const auto bytes = readFileBytes(wav);
    writeProjectFile(dir / "e.fretlogic", {p, bytes}, "test");
    std::filesystem::remove(wav);
    ProjectPackage back = readProjectFile(dir / "e.fretlogic");
    REQUIRE(back.project.audio);
    CHECK(back.project.audio->embedded);
    CHECK(back.embeddedAudio == bytes);
    AudioData a = decodeAudioMemory(back.embeddedAudio.data(), back.embeddedAudio.size());
    CHECK(a.frames() == 2000);
    CHECK_THROWS_AS(writeProjectFile(dir / "f.fretlogic", {p, {}}, "test"), ProjectFileError);
}

TEST_CASE("damaged, foreign and newer files are rejected with clear errors") {
    auto dir = fltest::tempDir("bad");
    std::ofstream(dir / "junk.fretlogic") << "not a zip";
    CHECK_THROWS_AS(readProjectFile(dir / "junk.fretlogic"), ProjectFileError);
    CHECK_THROWS_AS(readProjectFile(dir / "missing.fretlogic"), ProjectFileError);
    writeZip(dir / "nomani.fretlogic", R"({"format":"other","formatVersion":1})", "{}");
    CHECK_THROWS_AS(readProjectFile(dir / "nomani.fretlogic"), ProjectFileError);
    writeZip(dir / "noproj.fretlogic", R"({"format":"fretlogic","formatVersion":1})", "");
    CHECK_THROWS_AS(readProjectFile(dir / "noproj.fretlogic"), ProjectFileError);
    const std::string good = projectToJson(richProject());
    writeZip(dir / "newer.fretlogic", R"({"format":"fretlogic","formatVersion":99})", good);
    try {
        readProjectFile(dir / "newer.fretlogic");
        FAIL("expected an error");
    } catch (const ProjectFileError& e) {
        CHECK(std::string(e.what()).find("newer version") != std::string::npos);
    }
    // A note whose fret does not match its pitch.
    QJsonObject root = QJsonDocument::fromJson(QByteArray::fromStdString(good)).object();
    QJsonArray tabNotes = root.value("notes").toArray();
    REQUIRE(tabNotes.size() == 2);
    QJsonObject first = tabNotes[0].toObject();
    first["pitch"] = first["pitch"].toInt() + 1;
    tabNotes[0] = first;
    root["notes"] = tabNotes;
    const std::string bad = QJsonDocument(root).toJson().toStdString();
    writeZip(dir / "inconsistent.fretlogic", R"({"format":"fretlogic","formatVersion":1})", bad);
    CHECK_THROWS_AS(readProjectFile(dir / "inconsistent.fretlogic"), ProjectFileError);
    writeZip(dir / "badjson.fretlogic", R"({"format":"fretlogic","formatVersion":1})", "{ nope");
    CHECK_THROWS_AS(readProjectFile(dir / "badjson.fretlogic"), ProjectFileError);
}

TEST_CASE("saving over an existing file is atomic and keeps the old file on error") {
    auto dir = fltest::tempDir("atomic");
    Project p = richProject();
    writeProjectFile(dir / "a.fretlogic", {p, {}}, "test");
    p.title = "Second";
    writeProjectFile(dir / "a.fretlogic", {p, {}}, "test");
    CHECK(readProjectFile(dir / "a.fretlogic").project.title == "Second");
    CHECK_THROWS(writeProjectFile(dir / "no_such_dir" / "x" / "a.fretlogic", {p, {}}, "test"));
}

TEST_CASE("autosave and recovery") {
    auto dir = fltest::tempDir("autosave");
    {
        AutosaveStore crashed(dir);
        crashed.save({richProject(), {}}, "C:/music/song.fretlogic", "test");
    }
    AutosaveStore now(dir);
    now.save({richProject(), {}}, "", "test");
    auto pending = now.pendingRecoveries();
    REQUIRE(pending.size() == 1);  // only the other session
    CHECK(pending[0].title == richProject().title);
    CHECK(pending[0].originalPath == "C:/music/song.fretlogic");
    CHECK(readProjectFile(pending[0].autosaveFile).project.notes.size() == 2);
    AutosaveStore::remove(pending[0]);
    CHECK(now.pendingRecoveries().empty());
    now.discard();
    AutosaveStore later(dir);
    CHECK(later.pendingRecoveries().empty());
}
