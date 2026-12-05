#include "core/paths.h"
#include "project/autosave.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <fstream>

#include "core/notes.h"

namespace fl {

AutosaveStore::AutosaveStore(std::filesystem::path directory) : dir_(std::move(directory)), sessionId_(newId()) {}

std::filesystem::path AutosaveStore::defaultDirectory() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return std::filesystem::path(base.toStdWString()) / "autosave";
}

void AutosaveStore::save(const ProjectPackage& pkg, const std::string& originalPath, const std::string& appVersion) {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    const auto file = dir_ / (sessionId_ + kProjectExtension);
    writeProjectFile(file, pkg, appVersion);
    const QJsonObject meta{{"title", QString::fromStdString(pkg.project.title)},
                           {"originalPath", QString::fromStdString(originalPath)},
                           {"savedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    QSaveFile f(QString::fromStdWString((dir_ / (sessionId_ + ".json")).wstring()));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(meta).toJson());
        f.commit();
    }
}

void AutosaveStore::discard() {
    std::error_code ec;
    std::filesystem::remove(dir_ / (sessionId_ + kProjectExtension), ec);
    std::filesystem::remove(dir_ / (sessionId_ + ".json"), ec);
}

std::vector<RecoveryEntry> AutosaveStore::pendingRecoveries() const {
    std::vector<RecoveryEntry> out;
    std::error_code ec;
    if (!std::filesystem::exists(dir_, ec)) return out;
    for (const auto& e : std::filesystem::directory_iterator(dir_, ec)) {
        if (e.path().extension() != kProjectExtension) continue;
        if (pathToUtf8(e.path().stem()) == sessionId_) continue;
        RecoveryEntry r;
        r.autosaveFile = e.path();
        std::ifstream meta(std::filesystem::path(e.path()).replace_extension(".json"), std::ios::binary);
        if (meta) {
            const std::string s((std::istreambuf_iterator<char>(meta)), std::istreambuf_iterator<char>());
            const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(s)).object();
            r.title = o.value("title").toString().toStdString();
            r.originalPath = o.value("originalPath").toString().toStdString();
            r.savedAt = o.value("savedAt").toString().toStdString();
        }
        out.push_back(r);
    }
    return out;
}

void AutosaveStore::remove(const RecoveryEntry& e) {
    std::error_code ec;
    std::filesystem::remove(e.autosaveFile, ec);
    std::filesystem::remove(std::filesystem::path(e.autosaveFile).replace_extension(".json"), ec);
}

}  // namespace fl
