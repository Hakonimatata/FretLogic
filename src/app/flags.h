#pragma once
// Numbered flags in the ruler (core/project.h: Flag): places in the song to play from, like
// markers in a DAW. Flag 1 is always bar 1 (the downbeat) and moves with it; the flags the
// user puts down are numbered 2, 3, ... and keep their number (a new flag takes the lowest
// free one), so Shift+number always plays from the same place. Pure functions on a Project;
// the GUI calls them inside Controller::edit so every change can be undone.

#include <optional>
#include <string>
#include <vector>

#include "core/project.h"

namespace fl {

constexpr int kMaxFlag = 99;

// The lowest free number from 2, or 0 when all are taken.
int nextFlagNumber(const Project& p);
// Puts a flag at timeS (clamped to >= 0) and returns its number. A flag already within
// 10 ms of timeS is returned instead of adding a second one. Throws EditError when every
// number is taken.
int addFlag(Project& p, double timeS, const std::string& name = {});
// False when there is no such flag (flag 1 moves with bar 1: app/editing.h setDownbeat).
bool moveFlag(Project& p, int number, double timeS);
bool removeFlag(Project& p, int number);
bool renameFlag(Project& p, int number, const std::string& name);
const Flag* findFlag(const Project& p, int number);
// Where flag `number` is: flag 1 is bar 1; nullopt when there is no such flag.
std::optional<double> flagTime(const Project& p, int number);
// Every flag, bar 1 included (as number 1), in time order.
std::vector<Flag> allFlags(const Project& p);

}  // namespace fl
