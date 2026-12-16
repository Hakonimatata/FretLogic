#include "core/paths.h"
#include "project/project_file.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <fstream>

#include "miniz.h"

namespace fl {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }
std::string ss(const QJsonValue& v) { return v.toString().toStdString(); }

[[noreturn]] void fail(const std::string& what) { throw ProjectFileError(what); }

QJsonObject requireObject(const QJsonObject& o, const char* key) {
    const QJsonValue v = o.value(key);
    if (!v.isObject()) fail(std::string("Missing or invalid '") + key + "'");
    return v.toObject();
}

QJsonArray requireArray(const QJsonObject& o, const char* key) {
    const QJsonValue v = o.value(key);
    if (!v.isArray()) fail(std::string("Missing or invalid '") + key + "'");
    return v.toArray();
}

double requireNumber(const QJsonObject& o, const char* key) {
    const QJsonValue v = o.value(key);
    if (!v.isDouble()) fail(std::string("Missing or invalid number '") + key + "'");
    return v.toDouble();
}

int requireInt(const QJsonObject& o, const char* key) { return static_cast<int>(std::llround(requireNumber(o, key))); }

// ------------------------------------------------------------------ to JSON

QJsonObject instrumentToJson(const Instrument& i) {
    QJsonArray pitches;
    for (int p : i.tuning.openPitches) pitches.append(p);
    return {{"name", qs(i.name)},
            {"tuning", QJsonObject{{"name", qs(i.tuning.name)}, {"openPitches", pitches}}},
            {"fretCount", i.fretCount},
            {"capo", i.capo},
            {"scaleLengthMm", i.scaleLengthMm}};
}

QJsonObject tempoToJson(const TempoMap& t, bool fromAnalysis) {
    QJsonArray beats;
    for (double b : t.beatTimes()) beats.append(b);
    return {{"beats", beats},
            {"timeSignature", QJsonObject{{"numerator", t.timeSignature().numerator},
                                          {"denominator", t.timeSignature().denominator}}},
            {"fromAnalysis", fromAnalysis}};
}

QJsonObject settingsToJson(const ProjectSettings& s) {
    const auto& a = s.analysis;
    return {{"grid", toString(s.grid)},
            {"fingering", toString(s.fingering)},
            {"targetPosition", s.targetPosition},
            {"analysis", QJsonObject{{"mode", a.mode == AnalysisMode::Monophonic ? "monophonic" : "polyphonic"},
                                     {"onsetThreshold", a.onsetThreshold},
                                     {"frameThreshold", a.frameThreshold},
                                     {"minNoteMs", a.minNoteMs},
                                     {"estimateTempo", a.estimateTempo},
                                     {"detectTechniques", a.detectTechniques},
                                     {"noteModel", a.noteModel == NoteModel::Guitar ? "guitar" : "basic-pitch"}}},
            {"minConfidence", s.minConfidence}};
}

QJsonObject noteToJson(const TabNote& n) {
    QJsonObject o{{"id", qs(n.id)},           {"pitch", n.pitch},
            {"string", n.position.string}, {"fret", n.position.fret},
            {"startTick", static_cast<double>(n.startTick)},
            {"durationTicks", static_cast<double>(n.durationTicks)},
            {"onsetS", n.onsetS},       {"durationS", n.durationS},
            {"velocity", n.velocity},   {"confidence", n.confidence},
            {"source", toString(n.source)}, {"detectedId", qs(n.detectedId)},
            {"locked", n.locked}};
    if (n.technique != Technique::None) o["technique"] = toString(n.technique);
    if (n.bendSemitones) o["bendSemitones"] = n.bendSemitones;
    if (n.letRing) o["letRing"] = true;
    if (n.muted) o["muted"] = true;
    if (n.sourceLane >= 0) o["sourceLane"] = n.sourceLane;
    return o;
}

QJsonObject detectedToJson(const DetectedNote& d) {
    QJsonArray alts;
    for (int p : d.alternativePitches) alts.append(p);
    return {{"id", qs(d.id)},
            {"onsetS", d.onsetS},
            {"offsetS", d.offsetS},
            {"pitch", d.pitch},
            {"confidence", d.confidence},
            {"amplitude", d.amplitude},
            {"onsetStrength", d.onsetStrength},
            {"alternativePitches", alts},
            {"pluck", d.pluck},
            {"velocity", d.velocity},
            {"technique", toString(d.technique)},
            {"fromPitch", d.fromPitch}};
}

QJsonObject projectObject(const Project& p) {
    QJsonObject o;
    o["title"] = qs(p.title);
    o["createdAt"] = qs(p.createdAt);
    o["modifiedAt"] = qs(p.modifiedAt);
    o["instrument"] = instrumentToJson(p.instrument);
    o["tempo"] = tempoToJson(p.tempoMap, p.tempoFromAnalysis);
    o["settings"] = settingsToJson(p.settings);
    QJsonObject an{{"analyzed", p.analysis.analyzed},
                   {"model", qs(p.analysis.model)},
                   {"analyzedAt", qs(p.analysis.analyzedAt)},
                   {"estimatedBpm", p.analysis.estimatedBpm},
                   {"tempoConfidence", p.analysis.tempoConfidence}};
    if (p.analysis.range) an["range"] = QJsonArray{p.analysis.range->first, p.analysis.range->second};
    an["tempoFromSections"] = p.analysis.tempoFromSections;
    QJsonArray tracked;
    for (double b : p.analysis.trackedBeats) tracked.append(b);
    an["trackedBeats"] = tracked;
    o["analysis"] = an;
    if (p.audio) {
        const auto& a = *p.audio;
        o["audio"] = QJsonObject{{"path", qs(a.path)},         {"absolutePath", qs(a.absolutePath)},
                                 {"sampleRate", a.sampleRate}, {"channels", a.channels},
                                 {"durationS", a.durationS},   {"embedded", a.embedded},
                                 {"sha256", qs(a.sha256)}};
    } else {
        o["audio"] = QJsonValue::Null;
    }
    if (!p.takes.empty()) {
        QJsonArray takes;
        for (const AudioTake& t : p.takes)
            takes.append(QJsonObject{{"id", qs(t.id)},
                                     {"path", qs(t.ref.path)},
                                     {"absolutePath", qs(t.ref.absolutePath)},
                                     {"sampleRate", t.ref.sampleRate},
                                     {"channels", t.ref.channels},
                                     {"durationS", t.ref.durationS}});
        o["takes"] = takes;
    }
    if (p.clipsEdited) o["clipsEdited"] = true;
    if (!p.lanes.empty()) {
        QJsonArray lanes;
        for (const LaneSettings& l : p.lanes)
            lanes.append(QJsonObject{{"name", qs(l.name)}, {"gain", l.gain}, {"muted", l.muted}, {"reference", l.reference}});
        o["lanes"] = lanes;
    }
    if (!p.flags.empty()) {
        QJsonArray flags;
        for (const Flag& f : p.flags) {
            QJsonObject fo{{"number", f.number}, {"timeS", f.timeS}};
            if (!f.name.empty()) fo["name"] = qs(f.name);
            flags.append(fo);
        }
        o["flags"] = flags;
    }
    if (!p.clips.empty()) {
        QJsonArray clips;
        for (const AudioClip& c : p.clips) {
            QJsonObject co{{"id", qs(c.id)},           {"take", qs(c.take)},     {"startS", c.startS},
                           {"sourceStartS", c.sourceStartS}, {"lengthS", c.lengthS}, {"lane", c.lane},
                           {"muted", c.muted},          {"gain", c.gain}};
            if (!c.warp.empty()) {
                QJsonArray warp;
                for (const WarpMarker& m : c.warp) warp.append(QJsonArray{m.sourceS, m.timeS});
                co["warp"] = warp;
            }
            clips.append(co);
        }
        o["clips"] = clips;
    }
    QJsonArray det, notes;
    for (const auto& d : p.detectedNotes) det.append(detectedToJson(d));
    for (const auto& n : p.notes) notes.append(noteToJson(n));
    o["detectedNotes"] = det;
    o["notes"] = notes;
    return o;
}

// ------------------------------------------------------------------ from JSON

Project projectFromObject(const QJsonObject& o) {
    Project p;
    p.title = ss(o.value("title"));
    if (p.title.empty()) p.title = "Untitled";
    p.createdAt = ss(o.value("createdAt"));
    p.modifiedAt = ss(o.value("modifiedAt"));

    const QJsonObject inst = requireObject(o, "instrument");
    const QJsonObject tun = requireObject(inst, "tuning");
    Tuning tuning;
    tuning.name = ss(tun.value("name"));
    for (const auto& v : requireArray(tun, "openPitches")) {
        const int pitch = v.toInt(-1);
        if (pitch < 0 || pitch > 127) fail("Invalid open-string pitch");
        tuning.openPitches.push_back(pitch);
    }
    p.instrument.name = ss(inst.value("name"));
    p.instrument.tuning = tuning;
    p.instrument.fretCount = requireInt(inst, "fretCount");
    p.instrument.capo = requireInt(inst, "capo");
    p.instrument.scaleLengthMm = inst.value("scaleLengthMm").toDouble(648.0);
    try {
        p.instrument.validate();
    } catch (const std::exception& e) {
        fail(std::string("Invalid instrument: ") + e.what());
    }

    const QJsonObject tempo = requireObject(o, "tempo");
    std::vector<double> beats;
    for (const auto& v : requireArray(tempo, "beats")) beats.push_back(v.toDouble());
    const QJsonObject tsj = requireObject(tempo, "timeSignature");
    try {
        p.tempoMap = TempoMap(beats, TimeSignature{requireInt(tsj, "numerator"), requireInt(tsj, "denominator")});
    } catch (const std::invalid_argument& e) {
        fail(std::string("Invalid tempo map: ") + e.what());
    }
    p.tempoFromAnalysis = tempo.value("fromAnalysis").toBool();

    const QJsonObject st = requireObject(o, "settings");
    try {
        p.settings.grid = subdivisionFromString(ss(st.value("grid")));
        p.settings.fingering = fingeringPresetFromString(ss(st.value("fingering")));
    } catch (const std::invalid_argument& e) {
        fail(e.what());
    }
    p.settings.targetPosition = st.value("targetPosition").toInt(5);
    const QJsonObject an = st.value("analysis").toObject();
    p.settings.analysis.mode = an.value("mode").toString() == "monophonic" ? AnalysisMode::Monophonic : AnalysisMode::Polyphonic;
    p.settings.analysis.onsetThreshold = an.value("onsetThreshold").toDouble(0.6);
    p.settings.analysis.frameThreshold = an.value("frameThreshold").toDouble(0.4);
    p.settings.analysis.minNoteMs = an.value("minNoteMs").toDouble(70);
    p.settings.analysis.estimateTempo = an.value("estimateTempo").toBool(true);
    p.settings.analysis.detectTechniques = an.value("detectTechniques").toBool(true);
    if (an.contains("noteModel"))
        p.settings.analysis.noteModel = an.value("noteModel").toString() == "guitar" ? NoteModel::Guitar : NoteModel::BasicPitch;
    p.settings.minConfidence = std::clamp(st.value("minConfidence").toDouble(0.0), 0.0, 1.0);

    const QJsonObject info = o.value("analysis").toObject();
    p.analysis.analyzed = info.value("analyzed").toBool();
    p.analysis.model = ss(info.value("model"));
    p.analysis.analyzedAt = ss(info.value("analyzedAt"));
    p.analysis.estimatedBpm = info.value("estimatedBpm").toDouble();
    p.analysis.tempoConfidence = info.value("tempoConfidence").toDouble();
    if (info.value("range").isArray()) {
        const QJsonArray r = info.value("range").toArray();
        if (r.size() == 2) p.analysis.range = std::make_pair(r[0].toDouble(), r[1].toDouble());
    }
    for (const auto& b : info.value("trackedBeats").toArray()) p.analysis.trackedBeats.push_back(b.toDouble());
    // Older files: an analysed tempo whose last analysis was a section came from sections.
    p.analysis.tempoFromSections = info.contains("tempoFromSections")
                                       ? info.value("tempoFromSections").toBool()
                                       : p.analysis.range.has_value();

    if (o.value("audio").isObject()) {
        const QJsonObject a = o.value("audio").toObject();
        AudioReference ref;
        ref.path = ss(a.value("path"));
        ref.absolutePath = ss(a.value("absolutePath"));
        ref.sampleRate = a.value("sampleRate").toInt();
        ref.channels = a.value("channels").toInt();
        ref.durationS = a.value("durationS").toDouble();
        ref.embedded = a.value("embedded").toBool();
        ref.sha256 = ss(a.value("sha256"));
        if (ref.path.empty()) fail("Audio reference without a path");
        p.audio = ref;
    }
    for (const auto& v : o.value("takes").toArray()) {
        const QJsonObject t = v.toObject();
        AudioTake take;
        take.id = ss(t.value("id"));
        take.ref.path = ss(t.value("path"));
        take.ref.absolutePath = ss(t.value("absolutePath"));
        take.ref.sampleRate = t.value("sampleRate").toInt();
        take.ref.channels = t.value("channels").toInt();
        take.ref.durationS = t.value("durationS").toDouble();
        if (take.id.empty() || take.ref.path.empty()) fail("Take without an id or a path");
        p.takes.push_back(take);
    }
    for (const auto& v : o.value("lanes").toArray()) {
        const QJsonObject l = v.toObject();
        LaneSettings s;
        s.name = ss(l.value("name"));
        s.gain = std::clamp(l.value("gain").toDouble(1.0), 0.0, 4.0);
        s.muted = l.value("muted").toBool();
        s.reference = l.value("reference").toBool();
        if (p.lanes.size() < 64) p.lanes.push_back(s);
    }
    for (const auto& v : o.value("flags").toArray()) {
        const QJsonObject fo = v.toObject();
        Flag f;
        f.number = fo.value("number").toInt();
        f.timeS = std::max(0.0, fo.value("timeS").toDouble());
        f.name = ss(fo.value("name"));
        const bool taken = std::any_of(p.flags.begin(), p.flags.end(), [&](const Flag& g) { return g.number == f.number; });
        if (f.number >= 2 && f.number <= 99 && !taken) p.flags.push_back(f);
    }
    p.clipsEdited = o.value("clipsEdited").toBool() || o.value("clips").toArray().size() > 0;
    for (const auto& v : o.value("clips").toArray()) {
        const QJsonObject c = v.toObject();
        AudioClip clip;
        clip.id = ss(c.value("id"));
        clip.take = ss(c.value("take"));
        clip.startS = c.value("startS").toDouble();
        clip.sourceStartS = std::max(0.0, c.value("sourceStartS").toDouble());
        clip.lengthS = std::max(0.0, c.value("lengthS").toDouble());
        clip.lane = std::clamp(c.value("lane").toInt(), 0, 63);
        clip.muted = c.value("muted").toBool();
        clip.gain = std::clamp(c.value("gain").toDouble(1.0), 0.0, 16.0);  // as setClipGain (+24 dB)
        for (const auto& w : c.value("warp").toArray()) {  // [sourceS, timeS], in order
            const QJsonArray a = w.toArray();
            const WarpMarker m{a.at(0).toDouble(), a.at(1).toDouble()};
            const bool after = clip.warp.empty() || (m.sourceS > clip.warp.back().sourceS && m.timeS > clip.warp.back().timeS);
            if (a.size() == 2 && m.sourceS > 0.0 && m.timeS > 0.0 && after) clip.warp.push_back(m);
        }
        if (clip.id.empty()) fail("Clip without an id");
        p.clips.push_back(clip);
    }

    for (const auto& v : requireArray(o, "detectedNotes")) {
        const QJsonObject d = v.toObject();
        DetectedNote n;
        n.id = ss(d.value("id"));
        n.onsetS = requireNumber(d, "onsetS");
        n.offsetS = requireNumber(d, "offsetS");
        n.pitch = requireInt(d, "pitch");
        n.confidence = std::clamp(d.value("confidence").toDouble(), 0.0, 1.0);
        n.amplitude = d.value("amplitude").toDouble();
        n.onsetStrength = d.value("onsetStrength").toDouble();
        for (const auto& alt : d.value("alternativePitches").toArray()) n.alternativePitches.push_back(alt.toInt());
        n.pluck = d.value("pluck").toDouble();
        n.velocity = std::clamp(d.value("velocity").toDouble(), 0.0, 1.0);
        n.fromPitch = d.value("fromPitch").toInt();
        try {
            n.technique = techniqueFromString(d.value("technique").toString("none").toStdString());
        } catch (const std::invalid_argument& e) {
            fail(e.what());
        }
        if (n.id.empty() || n.offsetS < n.onsetS) fail("Invalid detected note");
        p.detectedNotes.push_back(std::move(n));
    }
    for (const auto& v : requireArray(o, "notes")) {
        const QJsonObject j = v.toObject();
        TabNote n;
        n.id = ss(j.value("id"));
        n.pitch = requireInt(j, "pitch");
        n.position = {requireInt(j, "string"), requireInt(j, "fret")};
        n.startTick = static_cast<Tick>(std::llround(requireNumber(j, "startTick")));
        n.durationTicks = static_cast<Tick>(std::llround(requireNumber(j, "durationTicks")));
        n.onsetS = requireNumber(j, "onsetS");
        n.durationS = requireNumber(j, "durationS");
        n.velocity = j.value("velocity").toDouble(0.8);
        n.confidence = j.value("confidence").toDouble(1.0);
        try {
            n.source = noteSourceFromString(ss(j.value("source")));
        } catch (const std::invalid_argument& e) {
            fail(e.what());
        }
        n.detectedId = ss(j.value("detectedId"));
        n.locked = j.value("locked").toBool();
        try {
            n.technique = techniqueFromString(j.value("technique").toString("none").toStdString());
        } catch (const std::invalid_argument& e) {
            fail(e.what());
        }
        n.bendSemitones = std::clamp(j.value("bendSemitones").toInt(0), 0, 3);
        n.letRing = j.value("letRing").toBool();
        n.muted = j.value("muted").toBool();
        n.sourceLane = std::clamp(j.value("sourceLane").toInt(-1), -1, 63);
        if (n.id.empty() || n.durationTicks <= 0 || n.startTick < 0) fail("Invalid note timing");
        if (!p.instrument.isValid(n.position) || p.instrument.pitchAt(n.position) != n.pitch)
            fail("Note " + n.id + " has a string/fret that does not match its pitch");
        p.notes.push_back(std::move(n));
    }
    return p;
}

// Migrations: each step upgrades the JSON object by one format version.
// Version 1 is the first released format; future steps are added here.
QJsonObject migrate(QJsonObject o, int fromVersion) {
    for (int v = fromVersion; v < kProjectFormatVersion; ++v) {
        switch (v) {
            default: fail("No migration from project format version " + std::to_string(v));
        }
    }
    return o;
}

std::string nowIso() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
}

}  // namespace

std::string projectToJson(const Project& p) {
    return QJsonDocument(projectObject(p)).toJson(QJsonDocument::Indented).toStdString();
}

Project projectFromJson(const std::string& json, int formatVersion) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(json), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        fail("project.json is not valid JSON: " + err.errorString().toStdString());
    if (formatVersion > kProjectFormatVersion)
        fail("This project was created by a newer version of FretLogic (format " + std::to_string(formatVersion) + ")");
    if (formatVersion < 1) fail("Unknown project format version");
    return projectFromObject(migrate(doc.object(), formatVersion));
}

std::vector<uint8_t> readFileBytes(const std::filesystem::path& file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) fail("Cannot read " + pathToUtf8(file));
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::string sha256File(const std::filesystem::path& file) {
    QFile f(QString::fromStdWString(file.wstring()));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return {};
    return h.result().toHex().toStdString();
}

namespace {
void relinkReference(AudioReference& a, const std::filesystem::path& projectFile) {
    std::filesystem::path abs = a.absolutePath.empty() ? utf8ToPath(a.path) : utf8ToPath(a.absolutePath);
    if (abs.is_relative()) abs = std::filesystem::absolute(projectFile.parent_path() / abs);
    a.absolutePath = pathToUtf8(abs.lexically_normal());
    std::error_code ec;
    const auto rel = std::filesystem::relative(abs, std::filesystem::absolute(projectFile).parent_path(), ec);
    a.path = (!ec && !rel.empty()) ? genericPathToUtf8(rel) : genericPathToUtf8(abs);
}
}  // namespace

void relinkAudioPaths(Project& p, const std::filesystem::path& projectFile) {
    for (AudioTake& t : p.takes) relinkReference(t.ref, projectFile);
    if (!p.audio || p.audio->embedded) return;
    relinkReference(*p.audio, projectFile);
}

std::optional<std::filesystem::path> resolveTakePath(const AudioTake& t, const std::filesystem::path& projectFile) {
    std::error_code ec;
    const std::filesystem::path stored = utf8ToPath(t.ref.path);
    const auto candidate = stored.is_absolute() || projectFile.empty() ? stored : projectFile.parent_path() / stored;
    if (std::filesystem::exists(candidate, ec)) return candidate.lexically_normal();
    if (!t.ref.absolutePath.empty() && std::filesystem::exists(utf8ToPath(t.ref.absolutePath), ec))
        return utf8ToPath(t.ref.absolutePath);
    return std::nullopt;
}

std::optional<std::filesystem::path> resolveAudioPath(const Project& p, const std::filesystem::path& projectFile) {
    if (!p.audio || p.audio->embedded) return std::nullopt;
    std::error_code ec;
    const std::filesystem::path stored = utf8ToPath(p.audio->path);
    const auto candidate = stored.is_absolute() ? stored : projectFile.parent_path() / stored;
    if (std::filesystem::exists(candidate, ec)) return candidate.lexically_normal();
    if (!p.audio->absolutePath.empty() && std::filesystem::exists(utf8ToPath(p.audio->absolutePath), ec))
        return utf8ToPath(p.audio->absolutePath);
    return std::nullopt;
}

void writeProjectFile(const std::filesystem::path& file, ProjectPackage pkg, const std::string& appVersion) {
    Project& p = pkg.project;
    if (p.createdAt.empty()) p.createdAt = nowIso();
    p.modifiedAt = nowIso();
    relinkAudioPaths(p, file);
    std::string audioEntry;
    if (p.audio && p.audio->embedded) {
        if (pkg.embeddedAudio.empty()) fail("Embedded audio requested but no audio data available");
        audioEntry = "audio/" + pathToUtf8(utf8ToPath(p.audio->absolutePath.empty() ? p.audio->path : p.audio->absolutePath)
                                                      .filename());
        p.audio->path = audioEntry;
    }
    const QJsonObject manifest{{"format", "fretlogic"},
                               {"formatVersion", kProjectFormatVersion},
                               {"appVersion", qs(appVersion)},
                               {"createdAt", qs(p.createdAt)},
                               {"modifiedAt", qs(p.modifiedAt)}};
    const QByteArray manifestJson = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    const std::string projectJson = projectToJson(p);

    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 1 << 16)) fail("Could not create project archive");
    bool ok = mz_zip_writer_add_mem(&zip, "manifest.json", manifestJson.constData(),
                                    static_cast<size_t>(manifestJson.size()), MZ_BEST_COMPRESSION) &&
              mz_zip_writer_add_mem(&zip, "project.json", projectJson.data(), projectJson.size(), MZ_BEST_COMPRESSION);
    if (ok && !audioEntry.empty())
        ok = mz_zip_writer_add_mem(&zip, audioEntry.c_str(), pkg.embeddedAudio.data(), pkg.embeddedAudio.size(),
                                   MZ_NO_COMPRESSION);
    void* buf = nullptr;
    size_t size = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&zip, &buf, &size);
    if (!ok) {
        mz_zip_writer_end(&zip);
        fail("Could not write project archive");
    }
    QSaveFile out(QString::fromStdWString(file.wstring()));
    if (!out.open(QIODevice::WriteOnly)) {
        mz_zip_writer_end(&zip);
        fail("Cannot write " + pathToUtf8(file) + ": " + out.errorString().toStdString());
    }
    const qint64 written = out.write(static_cast<const char*>(buf), static_cast<qint64>(size));
    mz_zip_writer_end(&zip);
    if (written != static_cast<qint64>(size) || !out.commit())
        fail("Saving failed: " + out.errorString().toStdString() + " (the previous version is unchanged)");
}

ProjectPackage readProjectFile(const std::filesystem::path& file) {
    const std::vector<uint8_t> bytes = readFileBytes(file);
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, bytes.data(), bytes.size(), 0))
        fail(pathToUtf8(file.filename()) + " is not a FretLogic project (damaged or wrong file type)");
    auto extract = [&](const char* name, std::string& out) {
        size_t size = 0;
        void* data = mz_zip_reader_extract_file_to_heap(&zip, name, &size, 0);
        if (!data) return false;
        out.assign(static_cast<const char*>(data), size);
        mz_free(data);
        return true;
    };
    std::string manifestJson, projectJson;
    if (!extract("manifest.json", manifestJson) || !extract("project.json", projectJson)) {
        mz_zip_reader_end(&zip);
        fail("The project file is incomplete (missing manifest or project data)");
    }
    const QJsonObject manifest = QJsonDocument::fromJson(QByteArray::fromStdString(manifestJson)).object();
    if (manifest.value("format").toString() != "fretlogic") {
        mz_zip_reader_end(&zip);
        fail("Not a FretLogic project");
    }
    const int version = manifest.value("formatVersion").toInt(-1);
    ProjectPackage pkg;
    try {
        pkg.project = projectFromJson(projectJson, version);
    } catch (...) {
        mz_zip_reader_end(&zip);
        throw;
    }
    if (pkg.project.audio && pkg.project.audio->embedded) {
        size_t size = 0;
        void* data = mz_zip_reader_extract_file_to_heap(&zip, pkg.project.audio->path.c_str(), &size, 0);
        if (!data) {
            mz_zip_reader_end(&zip);
            fail("Embedded audio is missing from the project file");
        }
        pkg.embeddedAudio.assign(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        mz_free(data);
    }
    mz_zip_reader_end(&zip);
    return pkg;
}

}  // namespace fl
