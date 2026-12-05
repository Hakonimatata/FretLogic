#pragma once
// Native project format: .fretlogic
//
// A ZIP package:
//   manifest.json   format id, format version, app version, timestamps
//   project.json    instrument, tempo map, settings, analysis info,
//                   detected notes (raw measurements) and tab notes (with edits)
//   audio/<name>    the original recording, only when embedded
//
// Saving is atomic (QSaveFile: written to a temporary file, then renamed), so
// a crash during save never damages the previous version. Reading validates
// every field and reports problems as ProjectFileError instead of crashing.
// Older format versions are migrated on load; newer ones are refused.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/project.h"

namespace fl {

constexpr int kProjectFormatVersion = 1;
inline const char* kProjectExtension = ".fretlogic";

class ProjectFileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct ProjectPackage {
    Project project;
    std::vector<uint8_t> embeddedAudio;  // file bytes when project.audio->embedded
};

// Throws ProjectFileError. If project.audio is embedded, embeddedAudio must hold
// the bytes of the original file.
void writeProjectFile(const std::filesystem::path& file, ProjectPackage package, const std::string& appVersion);
ProjectPackage readProjectFile(const std::filesystem::path& file);

// JSON (de)serialisation of the project, exposed for tests and migrations.
std::string projectToJson(const Project& p);
Project projectFromJson(const std::string& json, int formatVersion);

// Where the external audio file is expected: relative to the project file first,
// then the absolute path recorded at save time. nullopt if neither exists.
std::optional<std::filesystem::path> resolveAudioPath(const Project& p, const std::filesystem::path& projectFile);
// A recorded take: stored path relative to the project file, then the absolute path.
std::optional<std::filesystem::path> resolveTakePath(const AudioTake& t, const std::filesystem::path& projectFile);

// Store the audio reference relative to the project file when possible.
void relinkAudioPaths(Project& p, const std::filesystem::path& projectFile);

std::vector<uint8_t> readFileBytes(const std::filesystem::path& file);  // throws ProjectFileError
std::string sha256File(const std::filesystem::path& file);              // hex; empty on failure

}  // namespace fl
