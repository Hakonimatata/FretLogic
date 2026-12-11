#include "app/flags.h"

#include <algorithm>
#include <cmath>

#include "app/editing.h"

namespace fl {

namespace {

Flag* findMutable(Project& p, int number) {
    for (Flag& f : p.flags)
        if (f.number == number) return &f;
    return nullptr;
}

void sortFlags(Project& p) {
    std::stable_sort(p.flags.begin(), p.flags.end(), [](const Flag& a, const Flag& b) { return a.number < b.number; });
}

}  // namespace

int nextFlagNumber(const Project& p) {
    for (int n = 2; n <= kMaxFlag; ++n)
        if (!findFlag(p, n)) return n;
    return 0;
}

int addFlag(Project& p, double timeS, const std::string& name) {
    timeS = std::max(0.0, timeS);
    for (const Flag& f : p.flags)
        if (std::abs(f.timeS - timeS) < 0.01) return f.number;
    const int n = nextFlagNumber(p);
    if (n == 0) throw EditError("Every flag number is taken (2 to " + std::to_string(kMaxFlag) + ")");
    p.flags.push_back({n, timeS, name});
    sortFlags(p);
    return n;
}

bool moveFlag(Project& p, int number, double timeS) {
    Flag* f = findMutable(p, number);
    if (!f) return false;
    f->timeS = std::max(0.0, timeS);
    return true;
}

bool removeFlag(Project& p, int number) {
    const auto it = std::find_if(p.flags.begin(), p.flags.end(), [&](const Flag& f) { return f.number == number; });
    if (it == p.flags.end()) return false;
    p.flags.erase(it);
    return true;
}

bool renameFlag(Project& p, int number, const std::string& name) {
    Flag* f = findMutable(p, number);
    if (!f) return false;
    f->name = name;
    return true;
}

const Flag* findFlag(const Project& p, int number) {
    for (const Flag& f : p.flags)
        if (f.number == number) return &f;
    return nullptr;
}

std::optional<double> flagTime(const Project& p, int number) {
    if (number == 1) return std::max(0.0, p.tempoMap.ticksToSeconds(0.0));
    if (const Flag* f = findFlag(p, number)) return f->timeS;
    return std::nullopt;
}

std::vector<Flag> allFlags(const Project& p) {
    std::vector<Flag> out;
    out.push_back({1, *flagTime(p, 1), {}});
    out.insert(out.end(), p.flags.begin(), p.flags.end());
    std::stable_sort(out.begin(), out.end(), [](const Flag& a, const Flag& b) { return a.timeS < b.timeS; });
    return out;
}

}  // namespace fl
