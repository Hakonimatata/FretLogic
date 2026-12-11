#pragma once
// The user's own sound presets, saved with the application settings (not in a project):
// - Sound presets: the whole sound (guitar, tone, envelope, effects, reverb), picked at the
//   top of the sound panel.
// - Effect chains: only the effects, listed after the built-in ones in the Effects box.
// A preset is stored as JSON: {"voice": "<guitar name>", "values": {"<key>": number, ...}}
// with the keys of playback/sound.h soundFields(), so presets saved by an older version
// still load (missing values keep the defaults).

#include <QString>
#include <QStringList>
#include <optional>

#include "playback/sound.h"

namespace fl {

enum class PresetKind { Sound, Effects };

struct UserPreset {
    QString name;
    QString voice;  // the guitar's name (Sound presets); empty for effect chains
    SoundSettings settings;
};

// JSON for one preset (the parts PresetKind covers), and back on top of `base` (the
// guitar is left to the caller, which knows the voice list).
QString presetToJson(const UserPreset& p, PresetKind kind);
std::optional<UserPreset> presetFromJson(const QString& name, const QString& json, PresetKind kind,
                                         const SoundSettings& base);

// The store (QSettings "presets/sound" and "presets/effects": one JSON object by name).
QStringList userPresetNames(PresetKind kind);  // sorted, case-insensitive
std::optional<UserPreset> loadUserPreset(PresetKind kind, const QString& name, const SoundSettings& base);
void saveUserPreset(PresetKind kind, const UserPreset& p);  // replaces one with the same name
void removeUserPreset(PresetKind kind, const QString& name);

}  // namespace fl
