#include "app/edit_history.h"

#include <stdexcept>

namespace fl {

// entries_[i].state holds the project *before* edit i while i < index_ (undoable),
// and the project *after* edit i once it has been undone (redoable).

void EditHistory::record(std::string label, Project before, std::string mergeKey) {
    if (!mergeKey.empty() && index_ > 0 && index_ == entries_.size() && cleanIndex_ != static_cast<long>(index_) &&
        entries_[index_ - 1].mergeKey == mergeKey)
        return;  // the earlier entry already holds the state before the whole gesture
    entries_.resize(index_);
    if (cleanIndex_ > static_cast<long>(index_)) cleanIndex_ = -1;  // clean state no longer reachable
    entries_.push_back({std::move(label), std::move(before), std::move(mergeKey)});
    ++index_;
    if (entries_.size() > limit_) {
        entries_.erase(entries_.begin());
        --index_;
        --cleanIndex_;
    }
}

std::string EditHistory::undoLabel() const { return canUndo() ? entries_[index_ - 1].label : std::string(); }
std::string EditHistory::redoLabel() const { return canRedo() ? entries_[index_].label : std::string(); }

Project EditHistory::undo(Project current) {
    if (!canUndo()) throw std::logic_error("Nothing to undo");
    --index_;
    entries_[index_].mergeKey.clear();  // a gesture never continues across an undo
    Project before = std::move(entries_[index_].state);
    entries_[index_].state = std::move(current);
    return before;
}

Project EditHistory::redo(Project current) {
    if (!canRedo()) throw std::logic_error("Nothing to redo");
    Project after = std::move(entries_[index_].state);
    entries_[index_].state = std::move(current);
    ++index_;
    return after;
}

void EditHistory::clear() {
    entries_.clear();
    index_ = 0;
    cleanIndex_ = 0;
}

}  // namespace fl
