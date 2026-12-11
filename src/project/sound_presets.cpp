#include "project/sound_presets.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <algorithm>

namespace fl {

namespace {

int partsOf(PresetKind kind) { return kind == PresetKind::Sound ? kSoundAll : kSoundEffects; }

QString storeKey(PresetKind kind) {
    return kind == PresetKind::Sound ? QStringLiteral("presets/sound") : QStringLiteral("presets/effects");
}

QJsonObject readStore(PresetKind kind) {
    QSettings s;
    return QJsonDocument::fromJson(s.value(storeKey(kind)).toString().toUtf8()).object();
}

void writeStore(PresetKind kind, const QJsonObject& o) {
    QSettings s;
    s.setValue(storeKey(kind), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

}  // namespace

QString presetToJson(const UserPreset& p, PresetKind kind) {
    QJsonObject values;
    for (const auto& [key, v] : soundValues(p.settings, partsOf(kind))) values[QString::fromStdString(key)] = v;
    QJsonObject o{{"values", values}};
    if (kind == PresetKind::Sound) o["voice"] = p.voice;
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

std::optional<UserPreset> presetFromJson(const QString& name, const QString& json, PresetKind kind,
                                         const SoundSettings& base) {
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) return std::nullopt;
    const QJsonObject o = doc.object();
    const QJsonObject values = o.value("values").toObject();
    if (values.isEmpty()) return std::nullopt;
    UserPreset p;
    p.name = name;
    p.voice = o.value("voice").toString();
    // What the preset does not cover is reset to the defaults (a whole sound) or kept (the
    // effect chain changes only the effects).
    p.settings = base;
    if (kind == PresetKind::Sound) {
        const int profile = base.profile;
        p.settings = SoundSettings{};
        p.settings.profile = profile;
    } else {
        p.settings.effects = EffectSettings{};
    }
    std::vector<std::pair<std::string, double>> kv;
    for (auto it = values.begin(); it != values.end(); ++it)
        if (it.value().isDouble() || it.value().isBool())
            kv.emplace_back(it.key().toStdString(), it.value().isBool() ? (it.value().toBool() ? 1.0 : 0.0) : it.value().toDouble());
    setSoundValues(p.settings, kv, partsOf(kind));
    return p;
}

QStringList userPresetNames(PresetKind kind) {
    QStringList names = readStore(kind).keys();
    std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) {
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });
    return names;
}

std::optional<UserPreset> loadUserPreset(PresetKind kind, const QString& name, const SoundSettings& base) {
    const QJsonObject store = readStore(kind);
    if (!store.contains(name)) return std::nullopt;
    const QJsonDocument doc(store.value(name).toObject());
    return presetFromJson(name, QString::fromUtf8(doc.toJson(QJsonDocument::Compact)), kind, base);
}

void saveUserPreset(PresetKind kind, const UserPreset& p) {
    QJsonObject store = readStore(kind);
    store[p.name] = QJsonDocument::fromJson(presetToJson(p, kind).toUtf8()).object();
    writeStore(kind, store);
}

void removeUserPreset(PresetKind kind, const QString& name) {
    QJsonObject store = readStore(kind);
    store.remove(name);
    writeStore(kind, store);
}

}  // namespace fl
