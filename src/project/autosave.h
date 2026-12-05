#pragma once
// Automatic saving and crash recovery.
//
// While a project has unsaved changes it is periodically written to the
// per-user autosave folder. A clean exit removes the autosave; if one exists at
// start-up, the previous session ended unexpectedly and the user is offered a
// recovery.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project/project_file.h"

namespace fl {

struct RecoveryEntry {
    std::filesystem::path autosaveFile;
    std::string title;
    std::string originalPath;  // empty if never saved
    std::string savedAt;
};

class AutosaveStore {
public:
    explicit AutosaveStore(std::filesystem::path directory);
    static std::filesystem::path defaultDirectory();

    // Writes the current state for this session. Throws ProjectFileError.
    void save(const ProjectPackage& pkg, const std::string& originalPath, const std::string& appVersion);
    void discard();  // remove this session's autosave
    std::vector<RecoveryEntry> pendingRecoveries() const;  // from earlier sessions
    static void remove(const RecoveryEntry& e);

private:
    std::filesystem::path dir_;
    std::string sessionId_;
};

}  // namespace fl
