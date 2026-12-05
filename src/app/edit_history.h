#pragma once
// Undo/redo as project snapshots. At the scale of a transcription (thousands of
// notes) a snapshot per command is cheap, and it makes every operation
// undoable by construction, including re-analysis and re-optimisation.

#include <string>
#include <vector>

#include "core/project.h"

namespace fl {

class EditHistory {
public:
    explicit EditHistory(size_t limit = 200) : limit_(limit) {}

    // Record a completed edit: `before` is the state prior to the edit. A non-empty
    // mergeKey equal to the last edit's (with nothing undone or saved in between) folds
    // this edit into that one, so one gesture (scrolling a note's velocity) is one undo step.
    void record(std::string label, Project before, std::string mergeKey = {});
    bool canUndo() const { return index_ > 0; }
    bool canRedo() const { return index_ < entries_.size(); }
    std::string undoLabel() const;
    std::string redoLabel() const;
    // Undo: pass the current state, get the state to restore.
    Project undo(Project current);
    Project redo(Project current);
    void clear();

    void markClean() { cleanIndex_ = static_cast<long>(index_); }
    bool isClean() const { return cleanIndex_ == static_cast<long>(index_); }

private:
    struct Entry {
        std::string label;
        Project state;  // the "other" state: before (undo side) or after (redo side)
        std::string mergeKey;
    };
    std::vector<Entry> entries_;
    size_t index_ = 0;
    size_t limit_;
    long cleanIndex_ = 0;
};

}  // namespace fl
