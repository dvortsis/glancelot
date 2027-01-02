#pragma once
#include "../app/make_folder.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <vector>

// D3: when this program lost the graphics card, for the next one. Closing Glancelot and opening it again must not shorten the
// pause that a failing card gets. The file holds times only. Without it, or if it is damaged, nothing was lost.
namespace glancelot::render {

// `steady` runs on until the computer restarts. After that it may look like a moment ago, and only `wall` shows that it isn't.
struct Loss { qint64 steady{}, wall{}; };

inline QString lossesFile() { // in settingsDirectory(), a function that not every program with a canvas has
    auto folder=qEnvironmentVariable("GLANCELOT_CONFIG_DIR");
    if (folder.isEmpty()) folder=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return folder.isEmpty() ? QString() : QDir(folder).filePath(QStringLiteral("graphics-losses.txt"));
}
inline std::vector<Loss> readLosses(const QString& path,size_t most) {
    constexpr qint64 kLargest=1024;
    std::vector<Loss> found;
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) return found;
    const auto bytes=file.read(kLargest+1);
    if (bytes.size()>kLargest) return found;
    for (const auto& line : bytes.split('\n')) {
        if (line.isEmpty()) continue;
        const auto parts=line.split(' ');
        bool first=false, second=false; Loss loss;
        if (parts.size()==2) { loss.steady=parts[0].toLongLong(&first); loss.wall=parts[1].toLongLong(&second); }
        if (!first || !second || loss.steady<0 || loss.wall<0 || found.size()==most || (!found.empty() && loss.steady<found.back().steady)) return {};
        found.push_back(loss);
    }
    return found;
}
inline void writeLosses(const QString& path,const std::vector<Loss>& losses) { // a failure changes nothing
    if (path.isEmpty() || !makeFolder(QFileInfo(path).path())) return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return;
    for (const auto& loss : losses) file.write(QByteArray::number(loss.steady)+' '+QByteArray::number(loss.wall)+'\n');
    file.commit();
}
}
